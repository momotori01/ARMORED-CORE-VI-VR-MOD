"""Compare paired trainer matrices at the measured turn HUD timestamp. Offline only."""
import argparse
from collections import Counter
import csv
import json
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from ac_test_marker_alignment import HUD, require, single
import ac_test_vp_projection as vp


FIELDS = ("sample coreFrame lod playerGeneration playerTicket playerSubmission playerBind playerBegin "
          "playerEnd playerStage playerExtended trainerGeneration trainerTicket trainerSubmission "
          "trainerBind trainerBegin trainerEnd trainerStage trainerExtended equalMask sameBytes status").split()
MATRICES = ("view", "inverseView", "projection", "inverseProjection", "viewProjection", "inverseViewProjection")


def parse(row):
    require(list(row) == FIELDS and None not in row.values(), "B8 columns")
    result = {}
    for k, v in row.items():
        if k in ("status", "lod"):
            result[k] = v
        else:
            require(0 < len(v) <= 20 and v.isascii() and v.isdigit() and int(v) < (1 << 64), "B8 "+k)
            result[k] = int(v)
    mask, same, status = (result[k] for k in ("equalMask", "sameBytes", "status"))
    require(result["coreFrame"] > 0 and result["sample"] > 0 and mask <= 63 and same <= 1, "B8 counters")
    require(status in ("same", "different", "clock", "incomplete", "actor", "lod") and
            (status == "same") == (mask == 63) and (status == "same" or same == 0) and
            (status in ("same", "different") or mask == 0), "B8 status")
    return result


def compare(r, ids, actors, begin):
    require(r["coreFrame"] == ids["coreFrame"] and r["lod"] in ("full", "medium", "low") and
            0 < begin < ids["qpc"] and r["status"] in ("same", "different"), "incomplete or mixed B8")
    require(len(actors) == 2 and r["playerGeneration"] != r["trainerGeneration"] and
            r["playerTicket"] != r["trainerTicket"], "duplicate actor evidence")
    for role, model in (("player", "8070"), ("trainer", "1010")):
        a = single([x for x in actors if x["model"] == model], role)
        require(a["paired"] == a["valid"] == a["b5Candidate"] == "1" and
                a["lod"] == ("full" if role == "player" else r["lod"]) and
                int(a["coreFrame"]) == r["coreFrame"] and int(a["sample"]) == r["sample"] and
                int(a["qpcFrequency"]) == ids["frequency"], "unconfirmed "+role)
        require(r[role+"Stage"] == 5 and r[role+"Extended"] == 2, "truncated "+role)
        for field in ("Generation", "Ticket", "Submission"):
            require(r[role+field] == int(a[field.lower()]) > 0, "actor "+field)
        submit = int(a["submitQpc"])
        if r[role+"Submission"] == ids["submission"]:
            require(submit == ids["submitQpc"], "inconsistent submission timestamp")
        require(begin <= r[role+"Bind"] <= r[role+"Begin"] <= r[role+"End"] <= submit <= ids["qpc"]
                and begin <= int(a["b4BindQpc"]) <= int(a["b4BeginQpc"]) <= int(a["b4EndQpc"])
                <= r[role+"Begin"], "B8 outside "+role+" interval")
        if role == "player":
            for field, source in (("Generation","generation"), ("Ticket","ticket"),
                                  ("Submission","submission"), ("Bind","bindQpc"),
                                  ("Begin","beginQpc"), ("End","endQpc")):
                require(r[role+field] == ids[source], "B8 does not match VP "+source)
            require(submit == ids["submitQpc"], "VP submission")
    return dict(numeric_equal=r["equalMask"] == 63, byte_equal=bool(r["sameBytes"]),
                different=[name for i, name in enumerate(MATRICES) if not (r["equalMask"] & (1 << i))],
                same_submission=r["playerSubmission"] == r["trainerSubmission"])


def audit(folder):
    def stamps():
        return [(f.name, s.st_size, s.st_mtime_ns, s.st_ino)
                for f in sorted(folder.iterdir()) if f.is_file()
                and f.suffix in {".tsv", ".log", ".ac6hud", ".ac6layer", ".txt", ".bin", ".json"}
                for s in [f.stat()]]
    first = stamps()
    info = json.loads((folder/"auto-ac-test-summary.json").read_text(encoding="utf-8-sig"))
    require(info["launcher_exited"] is True and info["session"] == folder.name and
            folder.name.endswith("-"+str(info["pid"])), "session is not closed")
    hud = vp.audit(folder)
    result = at_hud(folder, hud)
    require(first == stamps(), "session changed")
    return result


def at_hud(folder, hud):
    """Join inside the caller's closed-session snapshot, reusing its verified VP."""
    frame = hud["frame"]
    path = folder/"actor-b8.tsv"
    result = dict(session=folder.name, frame=frame, qpc=hud["hud_qpc"], status="not_recorded",
                  comparison=None, target_identity_verified=False, live=False, projection_authorized=False)
    if path.exists():
        rows = [parse(r) for r in HUD["read_rows"](path)]
        require(0 < len(rows) <= 4096 and all(a["coreFrame"] < b["coreFrame"] and
                a["sample"] < b["sample"] for a,b in zip(rows, rows[1:])), "duplicate or reordered matrix row")
        result["recorded_statuses"] = Counter(r["status"] for r in rows)
        x = next((r for r in rows if r["coreFrame"] == frame), None)
        result["status"] = x["status"] if x else "not_at_hud"
        if x and x["status"] in ("same", "different"):
            def at(name):
                return [r for r in HUD["read_rows"](folder/name) if int(r["coreFrame"]) == frame]
            view = single(at("view-timing.tsv"), "view interval")
            actors = at("core-actor-timing.tsv")
            ids = hud["clocks"]
            require(frame == ids["coreFrame"] and hud["hud_qpc"] == ids["qpc"] and
                    all(int(view[k]) == ids[k] for k in ("qpc", "frequency", "intervalId")) and
                    int(view["candidateFrame"]) == frame and view["candidateSameFrame"] == "1" and
                    view["intervalValid"] == "1", "B8 Present mismatch")
            require(x["sample"] == hud["actor"]["sample"] and x["lod"] == hud["actor"]["lod"] and
                    x["trainerTicket"] == hud["actor"]["ticket"] and
                    x["trainerGeneration"] == hud["actor"]["generation"], "HUD actor sample")
            begin = int(view["beginQpc"])
            result["comparison"] = compare(x, ids, actors, begin)
            # The regular G-buffer path reads B8 before B5. Trainer LOD
            # shortcuts read B8 after B5, still inside the same draw.
            for role, model in (("player", "8070"), ("trainer", "1010")):
                a = single([r for r in actors if r["model"] == model], role)
                b5_start, b5_end = int(a["b5BeginQpc"]), int(a["b5EndQpc"])
                require(begin <= int(a["b5BindQpc"]) <= int(a["b4BeginQpc"]) and
                        int(a["b4EndQpc"]) <= b5_start <= b5_end <= int(a["submitQpc"]) and
                        x[role+"Bind"] <= int(a["b4BeginQpc"]), role+" draw clock")
                if a["lod"] == "full":
                    require(x[role+"End"] <= b5_start, role+" B8 after B5")
                else:
                    require(b5_end <= x[role+"Begin"], role+" B8 before B5")
                result[role] = dict(model=model, lod=a["lod"], sample=x["sample"],
                                    generation=x[role+"Generation"], ticket=x[role+"Ticket"],
                                    submission=x[role+"Submission"], submit_qpc=int(a["submitQpc"]),
                                    bind_qpc=x[role+"Bind"], begin_qpc=x[role+"Begin"],
                                    end_qpc=x[role+"End"])
    return result


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("folder", type=Path)
    cli.add_argument("--require-comparison", action="store_true")
    args = cli.parse_args()
    try:
        output = audit(args.folder)
        print(json.dumps(output, indent=2))
        if args.require_comparison and output["comparison"] is None:
            sys.exit(2)
    except (OSError, ValueError, TypeError, KeyError, IndexError, csv.Error, struct.error) as exc:
        cli.error(str(exc))
