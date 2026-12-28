"""Inspect stationary AC TEST HUD command groups without sampling the display."""
import argparse
import csv
import json
from pathlib import Path
import re
import runpy
import sys

G = runpy.run_path(str(Path(__file__).with_name("ac_test_gauge_text.py")))
D, HUD, RET, require = G["D"], G["HUD"], G["RET"], G["require"]
KEYS = ("0973924b:e30f7d5b:eb42da8b", "8a97f865:ba77ddad:c748a693",
        "09d90a7a:ba89e920:6bce3416", "09f95e25:1e03b6b7:488931f0",
        "09f95e25:1e03b6b7:488931f0", "895ac3e5:0ec1ccd7:1769a409",
        "09d90a7a:d0a7d959:dbafcb91", "8a97f865:b744c9f9:ef987c9d",
        "09f95e25:3eb0a35d:40c1b7d2")
SHAPES = "B30 D6 D6 T12 T12 B30 D6 D6 T30".split()
BAND = re.compile(
    r"AC TEST gauge band core=(\d+) qpc=(\d+) present=61 list=(\d+) ranks=(\d+)-(\d+) "
    r"black=(\d+) white=(\d+) blackMask=([a-f0-9]{16}) whiteMask=([a-f0-9]{16}) "
    r"spans=(\d+) value=unknown removed=0\r?$", re.M)
SPAN = re.compile(
    r"AC TEST gauge span core=(\d+) qpc=(\d+) list=(\d+) first=(\d+) index=(\d+) "
    r"box=(\d+),(\d+),(\d+),(\d+)\r?$", re.M)


def candidate(rows, follow=False):
    G["gauge_profile"](rows)
    head = rows[22]
    buffers, textures, pipelines = set(), [], {}
    for i, r in enumerate(rows[22:31]):
        key = SHAPES[i]
        require(HUD["shape"](r) == key and int(r["ordinal"]) == int(head["ordinal"])+i and
                head["dsv"] == r["dsv"] and head["rt"] == r["rt"], "draw boundary")
        require(r["base"] == r["firstInstance"] == r["vb1"] == r["cbLimit"] == "0" and
                r["psCB01"] == "sm4-5:0:0" and r["vsCB01"] == ("sm4-5:2304:0" if key == "D6" else "sm4-5:64:0")
                and r["psoDepthWrite"] == r["depthEnable"] == r["stencilEnable"] == "0" and
                r["rt0WriteMask"] == "15" and (key != "D6" or r["first"] == "0"), "draw state")
        require(pipelines.setdefault(key[0], r["pso"]) == r["pso"], "pipeline changed")
        HUD["texture_key"](r)
        rid, size, _, _ = HUD["slots"](r)[0, 0]
        textures.append(rid)
        if key.startswith("T"):
            require(size == (2048, 2048, 61), "font atlas")
        else:
            widths = (640,) if i <= 2 else (384, 416) if i <= 6 else (416, 480)
            require(size[0] in widths and size[1:] == (64, 28), "band texture")
        (cb,) = [s for s in r["constantChanges"].split(";") if ":b0.0=" in s]
        match = re.fullmatch(rf"0:b0\.0=([1-9]\d*)@{12288+i*512}:observed:64:0:69691905:" + KEYS[i], cb)
        require(match, "constant profile")
        buffers.add(match[1])
        if follow:
            require([r[k] for k in RET["CHECKS"][:10]] == list("1000011110"), "unsafe history")
    require(len(buffers) == 1 and len(set(pipelines.values())) == 3 and
            textures[0] == textures[1] != textures[2] and
            textures[3] == textures[4] == textures[8] and
            textures[5] == textures[6] != textures[7], "resource identity")
    return int(head["list"])


def receipts(log, stamp):
    records, spans = BAND.findall(log), SPAN.findall(log)
    require(len(records) == log.count("AC TEST gauge band core=") == 2 and
            len(spans) == log.count("AC TEST gauge span core=") <= 128, "missing or extra records")
    groups = []
    for entry, ranks in zip(records, ((23, 27), (28, 30))):
        require(tuple(map(int, entry[:5])) == stamp+ranks, "stale or repeated band")
        black, white, n = map(int, (entry[5], entry[6], entry[9]))
        require(max(black, white) <= 1920*1080 and n <= 64, "count")
        boxes, area = [], 0
        for i in range(n):
            require(spans, "incomplete spans")
            item = tuple(map(int, spans.pop(0)))
            require(item[:5] == stamp+(ranks[0], i), "stale span")
            x, y, u, v = item[5:]
            require(x+64 <= u <= 1920 and y < v <= 1080, "span size")
            for a, b, c, d in boxes:
                require(u < a or x > c or v <= b or y >= d, "overlapping or touching spans")
                require((a, c, d) != (x, u, y), "unmerged runs")
            require(not boxes or (y, x) > (boxes[-1][1], boxes[-1][0]), "order")
            area += (u-x)*(v-y)
            boxes.append((x, y, u, v))
        require(area <= black+white, "more area than observed changes")
        groups.append(dict(ranks=ranks, black=black, white=white, spans=boxes))
    require(not spans, "unclaimed spans")
    return groups


def audit(folder, survey=False):
    frame, qpc = D["display_stamp"](folder/"display.ac6hud")
    meta, rows = HUD["load"](folder/f"hud-passes-{frame}.tsv")
    require(meta["qpc"] == qpc and meta["present"] == 61, "stale display")
    group = [r for _, r in HUD["ui_writers"](meta, rows)]
    serial = candidate(group)
    result = dict(frame=frame, qpc=qpc, writes=len(group), command_list=serial, measured=False,
                  AP=None, ACS=None, EN=None, suppression=False, damage_event=False)
    if survey:
        return result
    path = folder/"AC6VR.log"
    require(path.stat().st_size <= 32*1024*1024, "oversize log")
    log = path.read_text(encoding="utf-8-sig", errors="replace")
    later, follow = G["gauge_follow_up"](folder, log, frame, qpc, len(group))
    witness = candidate(follow, True)
    groups = receipts(log, (frame, qpc, serial))
    result.update(measured=True, followup_frame=later, followup_list=witness, groups=groups)
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--survey", action="store_true")
    args = parser.parse_args()
    try:
        print(json.dumps(audit(args.folder, args.survey), indent=2))
    except (OSError, ValueError, TypeError, KeyError, IndexError, csv.Error) as exc:
        print(json.dumps(dict(measured=False, suppression=False, error=str(exc))))
        sys.exit(2)
