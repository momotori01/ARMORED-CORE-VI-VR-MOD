"""Reconstruct isolated gauge surfaces from #23..30. Never suppress a live HUD."""
from array import array
import argparse
import json
from pathlib import Path
import runpy
import struct
import sys

T = runpy.run_path(str(Path(__file__).with_name("ac_test_gauge_stages.py")))
L = runpy.run_path(str(Path(__file__).with_name("ac_test_gauge_layers.py")))
R, B, F, require = T["R"], T["B"], T["F"], T["require"]
WHITE, CLEAR = 0xffffffff, (0, 0xffffffff)
RANKS = {"EN": (23, 25), "label": (26, 27), "AP": (28, 30)}
SIZE = R["SIZE"]


def isolate(history):
    layers = {name: {} for name in RANKS}
    for i, events in history.items():
        prior = CLEAR
        for name, (lo, hi) in RANKS.items():
            part = [e for e in events if lo <= e[0] <= hi]
            if not part:
                continue
            require(part[0][1] == prior, "unrelated prior ink or missing step")
            a, wa = prior
            b, wb = prior = part[-1][2]
            u, v = wa >> 24, wb >> 24
            # #30 can overlap the soft fringe of #26. It must be an
            # attenuating edge only, never an already lit foreground.
            require(not a and not b >> 24 and wa == u*0x01010101 and
                    (u == 255 or (name == "AP" and u >= 252 and not b and wb == v*0x01010101)),
                    "unresolved overlap")
            src = b | ((255-L["ratio"](v, u)) << 24)
            require(src and L["error"](L["over"](src, wa), wb) <= 1, "non-affine colour")
            layers[name][i] = src
    require(not (layers["EN"].keys() & (layers["label"].keys() | layers["AP"].keys())),
            "EN not independent")
    return layers


def replay(history, layers, read):
    unknown, errors = [], []
    for i, events in history.items():
        black, white = CLEAR
        for name in RANKS:
            value = layers[name].get(i, 0)
            black = L["over"](value, black)
            white = L["over"](value, white)
        expected, lit = events[-1][2]
        require(expected == black, "incorrect black replay")
        errors.append(L["error"](lit, white))
        if (expected, lit) != read(i):
            require(i in layers["AP"] and i not in layers["label"], "uncontained later change")
            unknown.append(i)
    require(errors and max(errors) <= 1, "wrong composition")
    return set(unknown), max(errors)


def simulate_clear(history, layers, display, blocked):
    # Isolated CPU copies only. Leave the complete AP pair in place if
    # any later command still owns a pixel. No rectangular clearing.
    restored = array("I", display)
    moved = set(layers["EN"]) if blocked else set(history)
    for i in moved:
        before, after = history[i][0][1], history[i][-1][2]
        require((restored[i], restored[SIZE+i]) == after, "would erase another draw")
        restored[i], restored[SIZE+i] = before
    changed = {i for i in range(SIZE)
               if restored[i] != display[i] or restored[SIZE+i] != display[SIZE+i]}
    require(changed == moved and not changed & blocked, "unexpected removal")
    return len(changed), SIZE-len(changed)


def write_fixture(layers, out):
    # Dedicated isolated WARP planes, built only from the command deltas.
    en = R["bounds"](layers["EN"])
    ap = R["bounds"](layers["label"].keys() | layers["AP"].keys())
    out.mkdir(exist_ok=True)
    with (out/"instruments.bin").open("wb") as target:
        for name, points in layers.items():
            tile = array("I", [0])*(640*640)
            x, y, u, v = en if name == "EN" else ap
            require(u-x <= 638 and v-y <= 62, "unsupported diagnostic dimensions")
            for i, value in points.items():
                col = (640-(u-x))//2+i%1920-x
                row = (64-(v-y))//2+i//1920-y
                tile[640*row+col] = value
            tile.tofile(target)


def audit(folder, out=None):
    receipt = T["audit"](folder)
    F["audit"](folder)  # same full-geometry, colour and frame checks as the solid reference
    info = B["audit"](folder)
    require((receipt["frame"], receipt["qpc"]) == (info["frame"], info["qpc"]), "mixed event receipt")
    packet = folder/"gauge-stages.ac6probe"
    require(packet.stat().st_size <= T["HEADER"].size+T["CAPACITY"]*T["EVENT"].size, "oversize stages")
    history, ranks = T["decode"](packet.read_bytes(), info)
    body = (folder/"display.ac6hud").read_bytes()
    hdr = R["HEADER"].unpack_from(body)
    require((hdr[4], hdr[8]) == (info["frame"], info["qpc"]) and
            len(body) == R["HEADER"].size+8*SIZE, "wrong final stamp")
    display = memoryview(body)[R["HEADER"].size:].cast("I")
    log = (folder/"AC6VR.log").read_text(encoding="utf-8-sig", errors="replace")
    read = lambda i: (display[i], display[SIZE+i])
    masks, prior, later = T["aggregate"](history, B["BAND"].findall(log), read)
    require(not prior and later == receipt["later_changes"], "unexpected intervening surface")
    # Identify black-visible parts from the stage boundary, not from final
    # colour sampling at unowned pixels.
    assigned = T["roles"](masks, lambda i: history[i][-1][2][0])
    layers = isolate(history)
    label = {i for i, role in assigned.items() if role == "AP_label"}
    require(label == {i for i, value in layers["label"].items() if value & 0xffffff}, "mixed label")
    for name in ("AP", "EN"):
        wanted = {i for i, role in assigned.items() if role.startswith(name+"_") and role != "AP_label"}
        require(wanted == {i for i, value in layers[name].items() if value & 0xffffff}, "mixed gauge")
    blocked, maximum = replay(history, layers, read)
    moved, retained = simulate_clear(history, layers, display, blocked)
    if out:
        write_fixture(layers, out)
    return dict(frame=info["frame"], qpc=info["qpc"], independent={name: R["summary"](cells)
                for name, cells in layers.items()}, label_bar_overlap=len(layers["label"].keys() & layers["AP"].keys()),
                events=receipt["events"], unique=len(history), later_changes=len(blocked),
                later_mask=R["key"](blocked), max_error=maximum, simulated_source_change=moved,
                simulated_source_retained=retained, ap_source_kept=bool(blocked),
                stages=T["incidence"](ranks, assigned), AP=None, EN=None, ACS=None, live=False, suppress=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(audit(args.folder, args.out), indent=2))
    except (OSError, ValueError, TypeError, KeyError, IndexError, struct.error) as exc:
        print(json.dumps(dict(live=False, suppress=False, error=str(exc))))
        sys.exit(2)
