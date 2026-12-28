"""Offline AC TEST inspection of individual private gauge commands, ranks 23..30."""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import runpy
import struct
import sys

F = runpy.run_path(str(Path(__file__).with_name("ac_test_gauge_fill.py")))
B, R, require = F["B"], F["R"], F["require"]
HEADER, EVENT = struct.Struct("<8s6Iq"), struct.Struct("<6I")
CAPACITY = 65536


def decode(blob, report):
    require(HEADER.size < len(blob) <= HEADER.size+EVENT.size*CAPACITY, "event packet size")
    magic, frame, present, serial, width, height, count, qpc = HEADER.unpack_from(blob)
    require((magic, frame, present, serial, width, height, qpc) ==
            (b"AC6GAS01", report["frame"], 61, report["command_list"], 1920, 1080, report["qpc"]),
            "mixed event stamp")
    require(len(blob) == HEADER.size+count*EVENT.size, "truncated event packet")
    by_index = defaultdict(list)
    by_rank = {n: {} for n in range(23, 31)}
    previous = (-1, -1)
    for index, rank, src, dst, ws, wd in EVENT.iter_unpack(memoryview(blob)[HEADER.size:]):
        require(index < R["SIZE"] and 23 <= rank <= 30 and (index, rank) > previous, "invalid order")
        require((src, ws) != (dst, wd), "unchanged event")
        history = by_index[index]
        if history:
            require(history[-1][2] == (src, ws), "broken colour continuity")
        history.append((rank, (src, ws), (dst, wd)))
        by_rank[rank][index] = ((src, ws), (dst, wd))
        previous = (index, rank)
    return by_index, by_rank


def aggregate(by_index, ranges, get):
    # The two measured boundary pairs must both be exactly reproducible.
    masks = [[set(), set()] for _ in range(2)]
    before = later = 0
    for index, history in by_index.items():
        prior, final = history[0][1], history[-1][2]
        before += prior != (0, 0xffffffff)
        later += final != get(index)
        middle = prior
        for rank, old, new in history:
            if rank >= 28:
                break
            middle = new
        for j, (src, dst) in enumerate(((prior, middle), (middle, final))):
            for channel in (0, 1):
                if src[channel] != dst[channel]:
                    masks[j][channel].add(index)
    require(len(ranges) == 2, "missing reference bands")
    for expected, receipt, (black, white) in zip(((23, 27), (28, 30)), ranges, masks):
        require(tuple(map(int, receipt[3:7])) == expected+(len(black), len(white)) and
                (R["key"](black), R["key"](white)) == receipt[7:9], "aggregate mask mismatch")
    return masks, before, later


def roles(masks, read):
    # Only a complete lit reference can supply identities. Missing masks,
    # dim edges, an empty bar and a changed label all stay unknown.
    assigned = {}
    for name, (black, _) in zip(("EN", "AP"), masks):
        parts = {}
        for part in R["components"](black):
            box = R["bounds"](part)
            require(box not in parts, "duplicate geometry")
            parts[box] = part
        F["inspect_fill"](name, parts, read, R["key"](black), len(black))
        for box, label in zip(F["PROFILES"][name], (name+"_left", name+"_bar", name+"_right", "AP_label")):
            for i in parts[box]:
                require(i not in assigned, "aliased band")
                assigned[i] = label
    return assigned


def incidence(by_rank, assigned):
    result = []
    for rank, items in by_rank.items():
        black = {i for i, (a, b) in items.items() if a[0] != b[0]}
        white = {i for i, (a, b) in items.items() if a[1] != b[1]}
        result.append(dict(rank=rank, union=len(items), white_only=len(white-black),
                           black=R["summary"](black) if black else None,
                           white=R["summary"](white) if white else None,
                           measured_black_parts=dict(Counter(assigned.get(i, "unknown") for i in black))))
    return result


def audit(folder):
    report = B["audit"](folder)
    packet = folder/"gauge-stages.ac6probe"
    require(packet.stat().st_size <= HEADER.size+CAPACITY*EVENT.size, "oversize packet")
    by_index, by_rank = decode(packet.read_bytes(), report)
    log = (folder/"AC6VR.log").read_text(encoding="utf-8-sig", errors="replace")
    totals = [len(events) for events in by_rank.values()]
    receipt = (f'AC TEST gauge stages core={report["frame"]} qpc={report["qpc"]} list={report["command_list"]} '
               f'events={sum(totals)} counts={",".join(map(str, totals))} saved=1 removed=0')
    require(log.count("AC TEST gauge stages core=") == 1 and log.count(receipt) == 1, "missing event receipt")
    body = (folder/"display.ac6hud").read_bytes()
    stamp = R["HEADER"].unpack_from(body)
    require((stamp[4], stamp[8]) == (report["frame"], report["qpc"]) and
            len(body) == R["HEADER"].size+8*R["SIZE"], "wrong final HUD")
    display = memoryview(body)[R["HEADER"].size:].cast("I")
    refs = B["BAND"].findall(log)
    require(all(tuple(map(int, row[:3])) == (report["frame"], report["qpc"], report["command_list"])
                for row in refs), "changed log")
    masks, before, later = aggregate(by_index, refs, lambda i: (display[i], display[i+R["SIZE"]]))
    assigned, reason = {}, None
    try:
        require(not later, "later draws modify event positions")
        F["audit"](folder)
        assigned = roles(masks, display.__getitem__)
    except ValueError as exc:
        reason = str(exc)
    return dict(frame=report["frame"], qpc=report["qpc"], events=sum(totals), unique_pixels=len(by_index),
                prior_ink=before, later_changes=later, reference_verified=bool(assigned), unknown_reason=reason,
                stages=incidence(by_rank, assigned), AP=None, EN=None, ACS=None, damage_event=False, suppression=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(audit(args.folder), indent=2))
    except (OSError, ValueError, TypeError, KeyError, IndexError, struct.error) as exc:
        print(json.dumps(dict(reference_verified=False, suppression=False, error=str(exc))))
        sys.exit(2)
