"""Check the ACP1 and ACS1 outputs of one completed garage measurement."""
import argparse
import csv
from datetime import datetime
import json
from pathlib import Path
import struct
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from archive_reviews import archive
from check_core_draws import samples
from model_extract_plates import plates
from model_extract import ASSEMBLY, OUTPUT, SIGN, catalog, inspect, load_points
from model_extract_comfort import parts
from model_extract_fit import evaluate, sections
from verify_registration import confirmed, fit, rows, seat_version

KEYS = ("seat", "levers", "pedals", "console", "curve")


def load_shell(path):
    """Read just the sorted referenced positions. There is no skeleton in ACS1."""
    limit = 40 + 65535*12
    with path.open("rb") as stream:
        raw = stream.read(limit+1)
    if not 40 <= len(raw) <= limit:
        raise ValueError("bad ACS1 size")
    tag, model, dst, sample, frame, vb, stop, indices, vertices, count = struct.unpack_from("<4s9I", raw)
    if (tag != b"ACS1" or model not in ASSEMBLY or path.name.lower() != f"core-shell-{model}.acs"
            or catalog().get((vb, stop, indices)) != model or not (dst and sample and frame)
            or not 0 <= stop-vb-vertices*44 < 16 or not 32 <= count <= min(vertices, indices, 65535)
            or len(raw) != 40+12*count):
        raise ValueError("invalid ACS1 metadata or length")
    xyz = np.frombuffer(raw, "<f4", offset=40).reshape(-1, 3).astype(float)
    if (not np.isfinite(xyz).all() or np.abs(xyz).max() >= 30 or np.ptp(xyz, axis=0).min() <= 0
            or not np.array_equal(np.unique(xyz, axis=0), xyz)):
        raise ValueError("invalid ACS1 coordinates, order or duplicates")
    info = dict(dst=dst, sample=sample, frame=frame, vb=vb, next=stop,
                indices=indices, vertices=vertices, pointCount=count)
    return model, xyz, info


def read_csv(path):
    with path.open(encoding="ascii", newline="") as stream:
        return list(csv.DictReader(stream))


class Session:
    """Cross-check the same completed draw, full upload and bounds for both formats."""
    def __init__(self, folder):
        self.folder = folder
        self.hits = confirmed(folder)
        with (folder/"core-draw.csv").open("rb") as stream:
            self.draws = {s.stamp[:2]: s for s in samples(stream, closed=True)
                          if not s.error and s.stamp[:2] in self.hits}
        self.copies = read_csv(folder/"core-copy.csv")
        self.bounds = read_csv(folder/"core-bounds.csv")

    def check(self, model, xyz, h):
        stamp = h["sample"], h["frame"]
        dst = h["dst"]
        if self.hits.get(stamp) != model or stamp not in self.draws:
            raise ValueError("ambiguous or missing model draw")
        draw = self.draws[stamp]
        # Both layout signatures must come from the specified destination.
        following = any(
                vb == ib == dst and key[1:3] == (2, 36) and not base and not offset
                and not start and instances == 1 and first*2 == h["next"] and first*2 < at
                for key, vb, at, ib, base, first, offset, instances, start, *_ in draw.bindings)
        if not following or not any(
                key[:3] == (h["indices"], 2, 44) and vb == dst == ib and at == h["vb"]
                and not base and not first and not offset and instances == 1 and not start
                for key, vb, at, ib, base, first, offset, instances, start, *_ in draw.bindings):
            raise ValueError("draw does not match transfer destination")
        copy, = [r for r in self.copies if int(r["dst"]) == dst and int(r["frame"]) <= h["frame"]]
        if (int(copy["frame"]) >= h["frame"] or int(copy["ms"]) > draw.stamp[2]
                or int(copy["dst_offset"]) or copy["src_heap"] != "2" or copy["truncated"] != "0"
                or not h["next"] <= int(copy["bytes"]) == int(copy["dst_size"])):
            raise ValueError("invalid or incomplete upload")
        b, = [r for r in self.bounds if r["dst"] == copy["dst"] and r["ms"] == copy["ms"]]
        lo, hi = np.array([[float(b[k+"_"+axis]) for axis in "xyz"] for k in ("min", "max")])
        raw = xyz*SIGN
        if (int(b["vb_offset"]) != h["vb"] or int(b["vertices"]) != h["vertices"]
                or not np.isfinite([lo, hi]).all() or np.any(lo > hi)
                or (raw < lo-1e-5).any() or (raw > hi+1e-5).any()):
            raise ValueError("invalid bounds or point outside upload")

    def rig(self, path):
        # As in core_sections.matched, never use an approximate or external skeleton.
        model, xyz, joints, h = load_points(path)
        if seat_version(self.folder) < 2 or np.abs(xyz).max() >= 30:
            raise ValueError("expected seat revision 2 or later and finite model coordinates")
        records = rows(self.folder/"core-joints.txt", 19)
        if not np.array_equal(records[records[:, 0] == model, 1:].astype("<f4"), joints.reshape(1, -1)):
            raise ValueError("need exactly one matching ACP1 skeleton")
        self.check(model, xyz, h)
        return model, xyz, joints, h, fit(joints, model, version=seat_version(self.folder))[0]

    def shell(self, path):
        model, xyz, h = load_shell(path)
        self.check(model, xyz, h)
        result = dict(id=model, name=ASSEMBLY[model], source="ACS1", capture=h,
                      axes="right up forward", units="model units", bytes=path.stat().st_size,
                      min=xyz.min(0).tolist(), max=xyz.max(0).tolist(), size=np.ptp(xyz, 0).tolist())
        return model, result, xyz


def placement(model, xyz, joints, info, eye, probes):
    result = inspect(model, xyz, joints, "ACP1 first draw")
    result.update(capture=info, bytes=112+12*len(xyz), bands=[], margin_cm={})
    origin = joints[0, 1]
    for delta in (0., .025, .050, .075):
        y = origin+delta
        table, marks = evaluate(probes, eye, y, sections(xyz, y))
        if delta == 0:
            primary = marks
        result["bands"].append(dict(offset=delta, parts=table["parts"]))
    for key in probes:
        line = [band["parts"][key] for band in result["bands"]]
        values = [r["min_margin"]*100 for r in line if not r["unknown"] and r["min_margin"] is not None]
        result["margin_cm"][key] = dict(base=None if line[0]["unknown"] else line[0]["min_margin"]*100,
                                        low=min(values, default=None), high=max(values, default=None),
                                        valid=len(values))
    return result, xyz, joints, eye, primary


def snapshot(folder):
    return {p.name: (p.stat().st_size, p.stat().st_mtime_ns)
            for pattern in ("core-*", "seat-version.txt") for p in folder.glob(pattern)}


def classification(model, data, shells, shell_only=False):
    if model in data:
        if model in shells and not np.array_equal(data[model][1], shells[model][1]):
            return "conflict"
        return "rig"
    if model in shells:
        return "shell"
    return "no_shell" if shell_only else "unverified"


def collect(folder, shell_only=False):
    initial = snapshot(folder)
    session = Session(folder)
    data, shells, rejected = {}, {}, {}
    probes = None
    errors = (ValueError, KeyError, OSError, TypeError, OverflowError, struct.error, csv.Error)
    for path in sorted(folder.glob("core-shell-*.acs")):
        try:
            model, result, xyz = session.shell(path)
            shells[model] = result, xyz
        except errors as exc:
            rejected[path.name] = str(exc)
    if not shell_only:
        for path in sorted(folder.glob("core-points-*.bin")):
            try:
                args = session.rig(path)
                if probes is None:
                    cabin = parts()
                    probes = {k: cabin[k] for k in KEYS}
                data[args[0]] = placement(*args, probes)
            except errors as exc:
                rejected[path.name] = str(exc)
    if snapshot(folder) != initial:
        raise ValueError("capture changed during review, wait until recording ends")
    summary = []
    for (vb, stop, count), m in catalog().items():
        seen = any(int(b["vb_offset"]) == vb and int(b["vertices"]) == (stop-vb)//44
                   for b in session.bounds)
        summary.append(dict(id=m, name=ASSEMBLY[m], layout=[vb, stop, count],
                            status=classification(m, data, shells, shell_only),
                            bounds=seen, draw=m in session.hits.values(),
                            acp1=None if shell_only else m in data, acs1=m in shells,
                            same_points=np.array_equal(data[m][1], shells[m][1])
                            if m in data and m in shells else None))
    report = dict(session=folder.name, shell_only=shell_only, catalog=summary, rejected=rejected,
                  status_counts={key: sum(r["status"] == key for r in summary)
                                 for key in ("rig", "shell", "conflict", "no_shell", "unverified")},
                  models=[r[0] for r in data.values()], shells=[r[0] for r in shells.values()])
    return report, data, shells, probes


def write_tables(out, report, data, shells):
    (out/"report.json").write_text(json.dumps(report, ensure_ascii=False, indent=2, allow_nan=False)+"\n",
                                   encoding="utf-8")
    if shells:
        with (out/"shells.csv").open("w", encoding="utf-8-sig", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["id","name","sample","frame","dst","points","width","height","depth"])
            for m, (r, xyz) in shells.items():
                h = r["capture"]
                writer.writerow([m, r["name"], h["sample"], h["frame"], h["dst"], len(xyz), *r["size"]])
    if data:
        with (out/"measurements.csv").open("w", encoding="utf-8-sig", newline="") as stream:
            writer = csv.writer(stream)
            keys = ("eye", "root", "spine", "neck", "head", "left", "right")
            writer.writerow(["id","name","sample","frame","dst","points"]
                            + [f"{k}_{a}_m" for k in keys for a in "xyz"]
                            + [f"{k}_margin_cm" for k in KEYS])
            for m, (r, xyz, j, e, _) in data.items():
                h = r["capture"]
                writer.writerow([m, r["name"], h["sample"], h["frame"], h["dst"], len(xyz), *e, *j.flat,
                                 *[r["margin_cm"][k]["base"] for k in KEYS]])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--shell-only", action="store_true", help="check only ACS1, without loading any joints")
    parser.add_argument("--archive", action="store_true", help="archive verified review sheets locally")
    args = parser.parse_args()
    try:
        report, data, shells, probes = collect(args.folder, args.shell_only)
        out = OUTPUT / f"session-{datetime.now():%Y%m%d-%H%M%S-%f}"
        out.mkdir(parents=True)
        write_tables(out, report, data, shells)
        print(out)
        count = "skipped" if args.shell_only else len(data)
        print(f"ACP1 {count}, ACS1 {len(shells)}, distinct {len(set(data)|set(shells))}/{len(ASSEMBLY)}")
        for name, why in report["rejected"].items():
            print(name, why, file=sys.stderr)
        if not data and not shells:
            parser.error("no verified captures for the selected formats")
        images = plates(out, report, data, shells, probes)
        if report["rejected"] or any(r["same_points"] is False for r in report["catalog"]):
            parser.error("rejected input or conflicting geometry, see report.json (archive skipped)")
        if args.archive:
            archive(images, "純正コア実測比較")
    except (ValueError, KeyError, OSError, csv.Error) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
