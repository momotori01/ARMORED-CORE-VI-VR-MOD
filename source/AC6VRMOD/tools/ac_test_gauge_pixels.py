"""Offline command diagnosis. Do not use this data to suppress or move HUD."""
import argparse
import json
from pathlib import Path
import runpy
import struct
import sys

G = runpy.run_path(str(Path(__file__).with_name("ac_test_gauge_text.py")))
R, require = G["RET"], G["require"]
HEADER, CELL = struct.Struct("<8s6Iq"), struct.Struct("<7I")


def decode(blob, report):
    require(HEADER.size < len(blob) <= HEADER.size+8192*CELL.size, "packet length")
    magic, frame, present, serial, width, height, count, qpc = HEADER.unpack_from(blob)
    require((magic, frame, present, serial, width, height, qpc) ==
            (b"AC6GAU01", report["frame"], 61, report["command_list"], 1920, 1080, report["qpc"]),
            "mixed gauge command stamp")
    require(len(blob) == HEADER.size+CELL.size*count, "truncated packet")
    sets = [set() for _ in range(4)]
    rgb, alpha = [0]*4, [0]*4
    cells = {}
    previous = -1
    for i, a, b, c, wa, wb, wc in CELL.iter_unpack(memoryview(blob)[HEADER.size:]):
        require(previous < i < R["SIZE"], "out-of-order or repeated position")
        previous = i
        diffs = a ^ b, wa ^ wb, b ^ c, wb ^ wc
        require(any(diffs), "unchanged position")
        for j, diff in enumerate(diffs):
            if diff:
                sets[j].add(i)
                rgb[j] += bool(diff & 0xffffff)
                alpha[j] += bool(diff >> 24)
        cells[i] = (a, b, c, wa, wb, wc)
    require(len(report["samples"]) == 4, "incomplete receipt")
    for j, observed in enumerate(report["samples"]):
        positions = sets[j]
        cols = {p % width for p in sets[j] | sets[j ^ 1]}
        runs = sum(x-1 not in cols for x in cols)
        require((observed["rank"], observed["white"]) == (31+j//2, bool(j % 2)), "wrong command order")
        box = R["bounds"](positions) if positions else (0, 0, 0, 0)
        require((len(positions), R["key"](positions), rgb[j], alpha[j], box, runs) ==
                tuple(observed[k] for k in ("changed", "mask", "rgb", "alpha", "box", "runs")),
                "draw receipt mismatch")
    return cells, sets[0] | sets[1], sets[2] | sets[3]


def summary(cells, shadow, face, read):
    before = after = max_error = 0
    for i, (a, b, c, wa, wb, wc) in cells.items():
        before += (a, wa) != (0, 0xffffffff)
        after += (c, wc) != read(i)
        for k in (0, 8, 16):
            value = min(255, ((c >> k) & 255)+(wc >> 24))
            max_error = max(max_error, abs(value-((wc >> k) & 255)))
    return dict(union=len(cells), underlay=len(shadow), letters=len(face), overlap=len(shadow & face),
                underlay_only=len(shadow-face), face_only=len(face-shadow),
                prior_ink=before, later_change=after, endpoint_error=max_error,
                AP=None, transferable=False, suppress=False)


def audit(folder):
    report = G["audit"](folder)
    path = folder/"gauge-text.ac6probe"
    require(path.stat().st_size <= HEADER.size+8192*CELL.size, "oversize packet")
    cells, shadow, face = decode(path.read_bytes(), report)
    log = (folder/"AC6VR.log").read_text(encoding="utf-8-sig", errors="replace")
    receipt = (f'AC TEST gauge pixels core={report["frame"]} qpc={report["qpc"]} '
               f'list={report["command_list"]} cells={len(cells)} saved=1 removed=0')
    require(log.count("AC TEST gauge pixels core=") == 1 and log.count(receipt) == 1, "missing publication")
    body = (folder/"display.ac6hud").read_bytes()
    header = R["HEADER"].unpack_from(body)
    require((header[4], header[8]) == (report["frame"], report["qpc"]) and
            len(body) == R["HEADER"].size+8*R["SIZE"], "wrong final stamp")
    display = memoryview(body)[R["HEADER"].size:].cast("I")
    result = summary(cells, shadow, face, lambda i: (display[i], display[i+R["SIZE"]]))
    result.update(frame=report["frame"], qpc=report["qpc"])
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(audit(args.folder), indent=2))
    except (OSError, ValueError, TypeError, KeyError, IndexError, struct.error) as exc:
        print(json.dumps(dict(transferable=False, suppress=False, error=str(exc))))
        sys.exit(2)
