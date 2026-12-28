"""Validate AC TEST shadow copies made on the matched camera callback.

No early pose is applied. Arrival order alone cannot establish ownership.
"""
from collections import Counter
from pathlib import Path
import csv
import json
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ac_test_pose_receipt as receipt
import ac_test_timing_join as clock
from ac_test_actor_branches import require

HEADER = "coreFrame writeQpc visits pairReadQpc mountReadQpc pairEqual mountEqual".split()


ROOT_FIELDS = "rootReadQpc rootGeneration rootTicket rootSubmit rootEqual".split()


def check(a, r, v, actor=None):

    require(a["coreFrame"] == r["coreFrame"] == v["coreFrame"], "frame mismatch")
    write = v["writeQpc"]
    require(a["visits"] in (0, 1) and
            a["writeQpc"] == (write if a["visits"] else 0), "write mismatch")
    pair = a["pairReadQpc"]
    upper = a["mountReadQpc"]
    require(not pair or (a["visits"] and pair == r["pairQpc"] < write), "late or foreign pair")
    require(not upper or (0 < pair <= upper == r["mountQpc"] < write), "late or foreign upper")
    require(a["pairEqual"] in (0, 1) and a["mountEqual"] in (0, 1), "bad equality flag")
    require(not a["pairEqual"] or (pair and r["finalPairMatch"]), "uncorroborated pair")
    require(not a["mountEqual"] or (upper and a["pairEqual"] and r["finalMountMatch"]),
            "uncorroborated mount")
    result = Counter(rows=1, unobserved=int(not a["visits"]))
    for name in ("pair", "mount"):
        copied = bool(a[name+"ReadQpc"])
        final = bool(a[name+"Equal"])
        early = 0 < r[name+"Qpc"] < write
        result[name+"_before_write"] = int(early)
        result[name+"_not_copied"] = int(early and not copied)
        result[name+"_copied_changed"] = int(copied and not final)
        result[name+"_copied_equal"] = int(final)
    if "rootReadQpc" in a:
        root = a["rootReadQpc"]
        matched = a["rootEqual"]
        require(matched in (0, 1) and (root or not any(a[k] for k in ROOT_FIELDS[1:])),
                "spurious root metadata")
        if root:
            require(a["visits"] and 0 < r["seatQpc"] <= root < write and
                    a["rootGeneration"] == r["seatGeneration"] > 0 and
                    min(a["rootTicket"], a["rootSubmit"]) > 0, "late or foreign root")
            if matched:
                require(r["finalSeatMatch"] and actor and actor["valid"] == 1 and
                        actor["coreFrame"] == a["coreFrame"] and actor["submitQpc"] <= root and
                        (actor["generation"], actor["ticket"], actor["submission"]) ==
                        (a["rootGeneration"], a["rootTicket"], a["rootSubmit"]),
                        "unconfirmed root")
        result["root_copied_equal"] = matched
        result["root_copied_changed"] = int(bool(root) and not matched)
        result["root_without_final_pair"] = int(matched and not r["finalPairMatch"])
        result["root_without_pair_copy"] = int(matched and not a["pairEqual"])
    return result


def audit(folder):
    def stamps():
        return [(s.st_size, s.st_mtime_ns, s.st_ino) for s in
                ((folder/p).stat() for p in (*clock.FILES, "pose-receipt.tsv", "pose-access.tsv"))]
    start = stamps()
    require(receipt.audit(folder)["mount_clock"], "expected mount-capable receipt")
    camera = clock.cameras(folder/"manual-camera.tsv")
    views, _, _ = clock.read_views(folder/"view-timing.tsv", camera)
    counts = Counter()
    active = Counter()
    pairs = clock.read(folder/"pose-receipt.tsv", receipt.MOUNT_HEADER)
    with (folder/"pose-access.tsv").open(encoding="ascii", newline="") as f:
        fields = next(csv.reader(f, delimiter="\t", strict=True), [])
    require(fields in (HEADER, HEADER+ROOT_FIELDS), "unknown access format")
    roots = {}
    if fields != HEADER:
        for h in clock.read(folder/"core-actor-timing.tsv", clock.ACTOR):
            if h["model"] != "8070":
                continue
            k = int(h["coreFrame"])
            require(k not in roots and h["lod"] == "full", "ambiguous root actor")
            roots[k] = clock.numbers(h, clock.ACTOR[:2]+clock.ACTOR[4:])
    access = clock.read(folder/"pose-access.tsv", fields)
    for a, r in zip(access, pairs, strict=True):
        k = int(a["coreFrame"])
        sample = check(clock.numbers(a, fields), clock.numbers(r, receipt.MOUNT_HEADER), views[k], roots.get(k))
        counts.update(sample)
        if 4000 <= camera[k]["ms"] < 9000:
            active.update(sample)
    require(counts["rows"] and start == stamps(), "empty or changing recording")
    return dict(total=dict(counts), window_4_9s=dict(active), owner_known=False, root_measured=fields != HEADER,
                applied_to_camera=False, retrospective_only=True)


if __name__ == "__main__":
    try:
        require(len(sys.argv) == 2, "expected one AC TEST folder")
        print(json.dumps(audit(Path(sys.argv[1]))))
    except (OSError, csv.Error, ValueError, KeyError) as exc:
        print(json.dumps(dict(status="invalid", reason=str(exc))))
        sys.exit(2)
