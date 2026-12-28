"""Compare independently verified gauge captures. Never combine pixels across recordings."""
import argparse
import csv
import json
from pathlib import Path
import runpy
import struct
import sys

J = runpy.run_path(str(Path(__file__).with_name("ac_test_gauge_joint.py")))
I, T, L, B, P, G, require = (J[k] for k in ("I", "T", "L", "B", "P", "G", "require"))


def snapshot(folder):
    return {p.name: (s.st_ino, s.st_size, s.st_mtime_ns)
            for pattern in ("AC6VR.log", "auto-ac-test-summary.json", "gauge-*.ac6probe", "display.ac6hud", "hud-*.tsv")
            for p in folder.glob(pattern) for s in [p.stat()]}


def compare(stage, observed):
    require(stage and observed, "missing command")
    overlap = stage.keys() & observed.keys()
    missing = len(stage)-len(overlap)
    extra = len(observed)-len(overlap)
    changed = sum(stage[i] != observed[i] for i in overlap)
    return dict(reference=len(stage), identical=len(overlap)-changed,
                before_or_after_changed=changed, missing=missing, extra=extra,
                exact=not (missing or extra or changed))


def collapse(history, ranks):
    # The old profile captured three passes for EN. Use only the measured
    # endpoints of that sequence to compare with the later single interval.
    out = {}
    for i, events in history.items():
        intervals = [e for e in events if 23 <= e[0] <= 25]
        if intervals and intervals[0][1] != intervals[-1][2]:
            out[i] = intervals[0][1], intervals[-1][2]
    return {23: out, **{n: ranks[n] for n in range(26, 31)}}


def digit_commands(cells):
    result = {31: {}, 32: {}}
    for i, (a, b, c, wa, wb, wc) in cells.items():
        for n, before, after in ((31, (a, wa), (b, wb)), (32, (b, wb), (c, wc))):
            if before != after:
                result[n][i] = before, after
    return result


def load(folder, kind):
    header = folder/"auto-ac-test-summary.json"
    require(header.stat().st_size < 1 << 20, "invalid launcher summary size")
    summary = json.loads(header.read_text(encoding="utf-8-sig"))
    require(summary["session"] == folder.name and summary["launcher_exited"] is True and
            folder.name.endswith("-"+str(summary["pid"])) and "AC6VR.log" in summary["logs"],
            "unconfirmed launcher close")
    if kind == "joint":
        report = J["audit"](folder)
        proof = B["audit"](folder)
        stamp = proof["frame"], proof["qpc"], proof["command_list"]
        _, ranks = J["decode"]((folder/"gauge-joint.ac6probe").read_bytes(), stamp)
    elif kind == "stages":
        report = I["audit"](folder)
        proof = B["audit"](folder)
        ranks = collapse(*T["decode"]((folder/"gauge-stages.ac6probe").read_bytes(), proof))
    elif kind == "digits":
        report = L["audit"](folder)
        proof = G["audit"](folder)
        cells, _, _ = P["decode"]((folder/"gauge-text.ac6probe").read_bytes(), proof)
        ranks = digit_commands(cells)
    else:
        raise ValueError("unknown profile")
    require((report["frame"], report["qpc"]) == (proof["frame"], proof["qpc"]), "stamp changed")
    return dict(session=folder.name, kind=kind, frame=proof["frame"], qpc=proof["qpc"],
                command_list=proof["command_list"]), ranks


def audit(joint, references):
    paths = [joint]+[p for p, _ in references]
    require(references and len({p.resolve() for p in paths}) == len(paths), "duplicate recording")
    stamps = [snapshot(p) for p in paths]
    focal, ranks = load(joint, "joint")
    evidence = []
    clocks = {focal["qpc"]}
    seen = set()
    for folder, kind in references:
        source, old = load(folder, kind)
        require(source["qpc"] not in clocks, "duplicate command time")
        clocks.add(source["qpc"])
        inspected = {("23-25" if n == 23 else str(n)): compare(previous, ranks[n])
                     for n, previous in old.items()}
        exact = all(row["exact"] for row in inspected.values())
        evidence.append(dict(source=source, comparisons=inspected, exact=exact))
        seen.update(old)
    require(stamps == [snapshot(p) for p in paths], "recording changed during comparison")
    return dict(candidate=focal, evidence=evidence, exact=all(r["exact"] for r in evidence),
                all_intervals_checked=seen == set(J["RANKS"]), AP=None, ACS=None, EN=None, live=False,
                suppress=False, damage_event=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("joint", type=Path)
    for name in ("stages", "digits", "repeat"):
        parser.add_argument("--"+name, type=Path, action="append", default=[])
    args = parser.parse_args()
    refs = [(f, kind) for folders, kind in ((args.stages, "stages"), (args.digits, "digits"),
                                         (args.repeat, "joint")) for f in folders]
    try:
        report = audit(args.joint, refs)
        print(json.dumps(report, indent=2))
        if not report["exact"]:
            sys.exit(1)
    except (OSError, ValueError, TypeError, KeyError, IndexError, csv.Error, struct.error) as exc:
        print(json.dumps(dict(exact=False, live=False, suppress=False, error=str(exc))))
        sys.exit(2)
