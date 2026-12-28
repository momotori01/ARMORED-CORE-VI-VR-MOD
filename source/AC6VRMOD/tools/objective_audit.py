"""Read command TSVs plus the fixed display header, never sample a pixel or emit a mask."""
from pathlib import Path
from collections import Counter, defaultdict
from hashlib import sha256
import argparse
import csv
import json
import re
import runpy

HERE = Path(__file__).resolve().parent
DIST = runpy.run_path(str(HERE / "ac_test_distance_probe.py"))
HUD = DIST["HUD"]
require = DIST["require"]
CONTROL_RANKS = [i for i in range(1, len(HUD["PROFILE"])+1) if i not in HUD["ADDED"]]
CONTROL = [HUD["PROFILE"][i-1] for i in CONTROL_RANKS]
B0 = re.compile(r"0:b0\.0=([1-9]\d*)@(\d+):observed:64:0:((?:[a-f0-9]{8}:){3}[a-f0-9]{8})")
ERRORS = (KeyError, ValueError, TypeError, IndexError, OSError, csv.Error)
FIELDS = "capture frame qpc profile rank list ordinal target pso atlas form geometry b0 peer state".split()


def witness(row):
    """GPU state only. A binding does not imply sampling or explain the primitive."""
    slots = HUD["slots"](row)
    rid, shape, root, sub = slots[0, 0]
    require(len(slots) == 4 and rid > 0 and (shape, root, sub) == ((2048, 2048, 61), 2, 0),
            "other_binding")
    require(all(slots[n, 0][0] and slots[n, 0][2:] == (2,n) for n in range(4)), "descriptor")
    keys = "instances base firstInstance blend cbLimit vsCB01 psCB01 psoDepthWrite psoStencilMaskWrite"
    require([row[k] for k in keys.split()] == "1 0 0 1 0 sm4-5:64:0 sm4-5:0:0 0 0".split(),
            "pipeline")
    extra = HUD["extra"](row)
    require(extra and extra["rt0WriteMask"] == 15 and all(extra[k] == 0 for k in
            ("stencilEnable", "depthEnable", "psoStencilOpWrite", "psoStencilCompareRead")),
            "unverified_color")
    b0 = [v for v in row["constantChanges"].split(";") if ":b0.0=" in v]
    m = B0.fullmatch(b0[0]) if len(b0) == 1 else None
    require(m and int(m[2]) % 256 == 0, "constant_unavailable")
    require(int(row["count"]) > 0 and int(row["count"]) % 6 == 0, "other_count")
    return rid, m[3]


def classify(meta, rows, stamp):
    require(meta["matched"] == 1 and meta["present"] == 61 and
            (meta["coreFrame"], meta["qpc"]) == stamp, "not_synchronized")
    group = [r for _, r in HUD["ui_writers"](meta, rows)]
    forms = [HUD["shape"](r) for r in group]
    profile = "other"
    if forms == CONTROL and len({r["dsv"] for r in group}) == 1:
        profile = "112_shape"
    elif HUD["select"](meta, rows):
        profile = "130_verified"
    distance = False
    if len(group) == 130 and "rt0WriteMask" in group[0]:
        try:
            distance = DIST["candidate"](group)["rank"] == 111
        except ERRORS:
            pass
    results = {}
    # A third occurrence makes a pair ambiguous even if that draw is later
    # excluded as an enemy widget or held for missing pipeline evidence.
    occurrences = Counter()
    for i, (form, row) in enumerate(zip(forms, group), 1):
        if not form.startswith("T"):
            continue
        for cb in row["constantChanges"].split(";"):
            match = B0.fullmatch(cb)
            if match:
                occurrences[match[3]] += 1
        item = results[i] = dict(frame=stamp[0], qpc=stamp[1], profile=profile, rank=i,
            list=row["list"], ordinal=int(row["ordinal"]), target=row["rt"], pso=row["pso"],
            form=form, geometry=row["geometry"], peer="", atlas="", b0="", state="unpaired")
        try:
            item["atlas"], item["b0"] = witness(row)
        except ERRORS as e:
            item["state"] = "held_" + (str(e) if type(e) is ValueError else "invalid")
        if distance and i == 111:
            item["state"] = "excluded_distance_signature"
        elif profile == "130_verified" and i in HUD["WINDOW"]:
            item["state"] = "excluded_enemy_window"
        elif profile == "other":
            item["state"] = "held_profile"
    # Only align pairs if the entire per-frame state signature occurs exactly twice.
    buckets = defaultdict(list)
    for i, a in results.items():
        if a["state"] == "unpaired" and occurrences[a["b0"]] == 2:
            buckets[a["b0"]].append(i)
    for ranks in buckets.values():
        if len(ranks) != 2 or ranks[1] != ranks[0]+1:
            continue
        a, b = [results[i] for i in ranks]
        same = "list target pso atlas form".split()
        if b["ordinal"] == a["ordinal"]+1 and all(a[k] == b[k] for k in same):
            a["peer"], b["peer"] = ranks[1], ranks[0]
            a["state"] = b["state"] = "paired_unknown"
    return dict(profile=profile, writes=len(group), distance_signature=distance,
                forms_delta=[i for i, (a,b) in enumerate(zip(forms, HUD["PROFILE"]), 1)
                             if a != b] if len(group)==130 else [],
                uv=len(results), geometry=dict(Counter(r["geometry"] for r in group)),
                pairs=sum(v["state"]=="paired_unknown" for v in results.values())//2), list(results.values())


def audit_file(path):
    if not 0 < path.stat().st_size <= 8*1024*1024:
        return dict(file=path.parent.name + "/" + path.name, status="rejected", reason="size"), []
    raw = path.read_bytes()
    head, columns, _ = (raw.split(b"\n", 2)+[b"", b""])[:3]
    report = dict(file=path.parent.name + "/" + path.name, sha256=sha256(raw).hexdigest(),
                  columns=len(columns.split(b"\t")))
    if path.name.startswith("hud-eligibility-"):
        return dict(report, status="followup_only"), []
    if b"\tmatched=1\t" not in head:
        return dict(report, status="unmatched"), []
    if report["columns"] not in (61,81):
        return dict(report, status="other_schema"), []
    try:
        meta, rows = HUD["load"](path)
        require(path.read_bytes() == raw, "changed_during_read")
        stamp = DIST["display_stamp"](path.parent/"display.ac6hud")
        data, entries = classify(meta, rows, stamp)
        # Negative control only. Verify the saved sparse probe against the same
        # command and time stamp, without opening or cropping either HUD image.
        probe = path.parent/"distance.ac6probe"
        if data["distance_signature"] and probe.is_file():
            try:
                require(probe.stat().st_size <= DIST["HEADER"].size + 4096*DIST["PAIR"].size,
                        "oversize probe")
                cmd = DIST["candidate"]([r for _,r in HUD["ui_writers"](meta,rows)])
                blob = probe.read_bytes()
                verified = DIST["decode"](blob, *stamp, cmd)
                data["distance_probe"] = dict(changes=len(verified),
                    mask=f'{DIST["HEADER"].unpack_from(blob)[-1]:016x}')
            except ERRORS:
                data["distance_probe"] = "invalid"
    except ERRORS as e:
        return dict(report, status="rejected", reason=str(e)), []
    for r in entries:
        r["capture"] = path.parent.name
    return dict(report, status="observed", frame=stamp[0], qpc=stamp[1], **data), entries


def compare(reports, records):
    # Use complete 81-column captures with the established layouts as controls.
    valid = [f for f in reports if f.get("profile") in {"112_shape","130_verified"}
             and f["columns"]==81]
    populations = Counter(f["profile"] for f in valid)
    signatures = defaultdict(list)
    for r in records:
        if r["state"] == "paired_unknown" and r["rank"] < r["peer"]:
            signatures[r["b0"]].append(r)
    result = []
    for sig, group in sorted(signatures.items()):
        counts = Counter(a["profile"] for a in group)
        support = {p: sorted({(a["rank"],a["peer"]) for a in group if a["profile"]==p})
                   for p in counts}
        # Match the actual control pair after removal of the verified 18 draws.
        # Two different pair positions can share the same count or b0 digest.
        ranks = {CONTROL_RANKS[r["rank"]-1] if r["profile"] == "112_shape"
                 else r["rank"] for r in group}
        forms = sorted({a["form"] for a in group})
        same = len(populations) == 2 and counts == populations and len(ranks) == len(forms) == 1
        result.append(dict(b0=sig, ranks=support, observations=counts,
                           forms=forms, both_complete=same))
    # Surface departures from the control captures even when the HUD stream
    # changed. Never assign the identity of a control pair to these commands.
    baseline = {r["b0"]:r["forms"] for r in result if r["both_complete"]}
    deviations = []
    for r in records:
        if r["state"] != "held_profile" or not r["b0"]:
            continue
        if r["form"] not in baseline.get(r["b0"], ()):
            deviations.append(dict(capture=r["capture"],frame=r["frame"],rank=r["rank"],
                form=r["form"],control_forms=baseline.get(r["b0"],[]),b0=r["b0"]))
    return dict(populations=populations, stable_pairs=len(baseline),
                comparisons=result, held_deviations=deviations)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", "-o", required=True, type=Path,
                        help="new or empty output directory outside input captures")
    parser.add_argument("folders", nargs="+", type=Path, help="AC TEST recording directories")
    args = parser.parse_args(argv)
    output = args.output.resolve()
    folders = sorted({f.resolve() for f in args.folders})
    if len({f.name for f in folders}) != len(folders):
        parser.error("ambiguous capture directory names")
    paths = []
    for folder in folders:
        if output == folder or folder in output.parents:
            parser.error("output must be outside capture directories")
        captures = sorted(p for p in folder.glob("hud-*.tsv") if p.is_file()
                          and re.fullmatch(r"hud-(passes|eligibility)-\d+\.tsv",p.name))
        if not captures:
            parser.error(f"no HUD records in {folder}")
        paths.extend(captures)
    if output.exists() and (not output.is_dir() or any(output.iterdir())):
        parser.error("output directory is not empty")
    reports, records = [], []
    for p in paths:
        report, entries = audit_file(p)
        reports.append(report)
        records.extend(entries)
    summary = dict(files=len(paths), status=Counter(f["status"] for f in reports),
                   profiles=Counter(f["profile"] for f in reports if "profile" in f),
                   uv_states=Counter(r["state"] for r in records),
                   uv_geometry=Counter(r["geometry"] for r in records),
                   confirmed_objective_draws=[], confirmed_world_goals=[], transfer_allowed=False)
    payload = dict(summary=summary, **compare(reports,records), captures=reports)
    output.mkdir(parents=True, exist_ok=True)
    with (output/"commands.tsv").open("x", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=FIELDS, delimiter="\t", lineterminator="\n")
        writer.writeheader()
        writer.writerows(records)
    with (output/"audit.json").open("x", encoding="utf-8", newline="\n") as stream:
        json.dump(payload, stream, ensure_ascii=False, indent=2)
        stream.write("\n")
    print(json.dumps(summary), "stable_pairs",payload["stable_pairs"])


if __name__ == "__main__":
    main()
