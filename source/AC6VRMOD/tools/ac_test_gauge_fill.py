"""Read-only stationary AC TEST fill evidence. No AP value or damage inference."""
import argparse
import json
from pathlib import Path
import runpy
import struct
import sys

B = runpy.run_path(str(Path(__file__).with_name("ac_test_gauge_bands.py")))
R, require = B["RET"], B["require"]
# Observed F5244 connected components, including both ticks and the
# separate label drawn during the EN batch. Never copy the group as a bar.
PROFILES = {
    "AP": ((125, 891, 128, 901), (130, 893, 473, 899), (475, 891, 478, 901)),
    "EN": ((659, 915, 662, 928), (665, 917, 1257, 925), (1259, 915, 1262, 928),
           (126, 866, 163, 880)),
}


def inspect_fill(name, components, read, key, count):
    boxes = PROFILES[name]
    parts = [components.get(box) for box in boxes]
    require(all(parts), "missing reference ticks, fill or label")
    for box, part in zip(boxes[:3], parts[:3]):
        x, y, u, v = box
        require(R["bounds"](part) == box and len(part) == (u-x)*(v-y), "frame without solid interior")
    support = set().union(*parts)
    require(count == len(support) and R["key"](support) == key, "other or missing command pixels")
    if name == "EN":
        require(len(parts[-1]) == 322 and R["key"](parts[-1]) == "1d7f3f8d6ae580a9", "unknown label")
    # A dark interior with the same mask must not pass as a bright fill.
    # Reject shifted, coloured, partial and clipped states instead of treating
    # an unavailable measurement as zero, a previous value, or full.
    bright = 0
    for index in parts[1]:
        colour = read(index)
        rgb = [(colour >> shift) & 255 for shift in (0, 8, 16)]
        require(not (colour >> 24) and min(rgb) >= 80 and max(rgb)-min(rgb) <= 48, "dark or coloured interior")
        bright += min(rgb) >= 120
    require(bright*5 >= len(parts[1])*4, "low-intensity trail")
    x, y, u, v = boxes[1]
    return dict(lit_width=u-x, lit_height=v-y, lit_pixels=len(parts[1]), ticks=len(parts[0])+len(parts[2]),
                other_label=len(parts[3]) if name == "EN" else 0, changed=count,
                reference_solid=True, current=None, maximum=None, fraction=None)


def audit(folder):
    observed = B["audit"](folder)
    log = (folder/"AC6VR.log").read_text(encoding="utf-8-sig", errors="replace")
    receipts = B["BAND"].findall(log)
    require(len(receipts) == 2 and all(tuple(map(int, r[:3])) ==
            (observed["frame"], observed["qpc"], observed["command_list"]) for r in receipts), "log changed")
    body = (folder/"display.ac6hud").read_bytes()
    hdr = R["HEADER"].unpack_from(body)
    require((hdr[4], hdr[8]) == (observed["frame"], observed["qpc"]) and
            len(body) == R["HEADER"].size+8*R["SIZE"], "changed display")
    black = memoryview(body)[R["HEADER"].size:].cast("I")[:R["SIZE"]]
    ink = {i for i, value in enumerate(black) if value}
    require(0 < len(ink) <= 250000, "invalid occupancy")
    groups = {}
    expected = set(PROFILES["AP"]+PROFILES["EN"])
    for part in R["components"](ink):
        box = R["bounds"](part)
        if box in expected:
            require(box not in groups, "duplicate component bounds")
            groups[box] = part
    result = dict(frame=observed["frame"], qpc=observed["qpc"], ACS=None, damage_event=False, suppression=False)
    for name, receipt, group in zip(("EN", "AP"), receipts, observed["groups"]):
        x, y, u, v = PROFILES[name][1]
        require(all(any(l <= x < u <= r and t <= row < b for l, t, r, b in group["spans"])
                    for row in range(y, v)), "band and fill disagree")
        result[name] = inspect_fill(name, groups, black.__getitem__, receipt[7], group["black"])
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(audit(args.folder), indent=2))
    except (OSError, ValueError, TypeError, KeyError, IndexError, struct.error) as exc:
        print(json.dumps(dict(AP=None, EN=None, ACS=None, suppression=False, error=str(exc))))
        sys.exit(2)
