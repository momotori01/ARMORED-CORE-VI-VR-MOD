"""Offline distance boundary diagnosis only. Never authorizes a replay or a HUD edit."""
import argparse
import csv
import json
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ac_test_distance_probe as probe


def boundary(rows, follow):
    """Use rank in one compositor input, not command-list ordinal."""
    result = dict(writes=len(rows), draws=[], missing_b0=[])
    for rank, row in enumerate(rows[109:112], 110):
        entries = [c for c in row["constantChanges"].split(";") if ":b0.0=" in c]
        cb = re.fullmatch(r"\d+:b0\.0=(\d+)@(\d+):([a-z-]+):(\d+):\d+(?::[0-9a-f]{8})*",
                          entries[0]) if len(entries) == 1 else None
        draw = dict(rank=rank, ordinal=int(row["ordinal"]), command_list=int(row["list"]),
                    pso=int(row["pso"]), count=int(row["count"]),
                    status=cb[3] if cb else "missing-or-ambiguous")
        if cb:
            declared = int(row["vsCB01"].split(":")[1])
            draw.update(offset=int(cb[2]), observed_bytes=int(cb[4]), declared=declared,
                        declared_end=int(cb[2])+declared)
        if not cb or cb[3] != "observed" or int(cb[4]) != 64:
            result["missing_b0"].append(rank)
        result["draws"].append(draw)
    try:
        probe.candidate(rows, follow)
    except ValueError as exc:
        result["candidate_error"] = str(exc)
    else:
        result["candidate_error"] = None
    return result


def diagnose(folder):
    core, qpc = probe.display_stamp(folder/"display.ac6hud")
    path = folder/"AC6VR.log"
    probe.require(path.stat().st_size <= 32*1024*1024, "oversize log")
    log = path.read_text(encoding="utf-8-sig", errors="replace")
    probe.require(re.findall(r"AC TEST directory created: (\S+)", log) == [folder.name]
                  and re.findall(r"AC TEST matched dual HUD core=(\d+) present=61 qpc=(\d+)", log)
                  == [(str(core), str(qpc))] and "AC TEST display: saved" in log,
                  "unpaired session")
    probe.require(re.findall(r"AC TEST seat HUD sample core=(\d+) elapsed=\d+ source=(\d+) qpc=(\d+) accepted=1", log)
                  == [(str(core),str(core-1),str(qpc))], "seat sample mismatch")
    meta, rows = probe.HUD["load"](folder/f"hud-passes-{core}.tsv")
    probe.require(meta["qpc"] == qpc and meta["present"] == 61 and meta["matched"] == 1, "stale pass")
    group = [r for _,r in probe.HUD["ui_writers"](meta, rows)]
    later, follow = probe.RET["eligibility_group"](folder, log, core, qpc)
    with (folder/f"hud-eligibility-{later}.tsv").open(encoding="ascii", newline="") as f:
        meta2 = dict(pair.split("=") for pair in f.readline()[2:].rstrip().split("\t"))
        stream = list(csv.DictReader(f, delimiter="\t", quoting=csv.QUOTE_NONE, strict=True))
    # Explain extra list ordinals without trimming, moving or substituting any record.
    foreign = [int(r["ordinal"]) for r in stream if r["list"] == follow[0]["list"]
               and r["rt"] != follow[0]["rt"]]
    detail = dict(core=core, qpc=qpc, sample=boundary(group, False), followup_core=later,
                  followup_qpc=int(meta2["qpc"]), followup=boundary(follow, True),
                  other_target_ordinals=foreign,
                  delta_rejected="AC TEST HUD delta rejected" in log,
                  payload_present=(folder/"distance.ac6probe").is_file(),
                  diagnostic_only=True)
    # This is the existing, strict survey. Passing it still says nothing about a layer.
    try:
        probe.audit(folder, survey=True, log=log)
    except ValueError as exc:
        detail["survey_error"] = str(exc)
    else:
        detail["survey_error"] = None
    return detail


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    args = parser.parse_args()
    try:
        info = diagnose(args.folder)
    except (ValueError, KeyError, IndexError, OSError, csv.Error) as exc:
        parser.error(str(exc))
    print(json.dumps(info, indent=2))
    if info["survey_error"] or info["delta_rejected"] or not info["payload_present"]:
        sys.exit(1)
