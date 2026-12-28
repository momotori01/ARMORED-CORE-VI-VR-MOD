"""Reconstruct #23..32 from one AC TEST command list. Offline WARP only."""
from collections import defaultdict
import argparse
import json
from pathlib import Path
import runpy
import struct
import sys

I = runpy.run_path(str(Path(__file__).with_name("ac_test_gauge_instruments.py")))
T, L, R, B, F, require = (I[k] for k in ("T", "L", "R", "B", "F", "require"))
G, P, HEADER, EVENT = B["G"], L["P"], T["HEADER"], T["EVENT"]
RANKS = (23, 26, 27, 28, 29, 30, 31, 32)
LIMIT = HEADER.size+T["CAPACITY"]*EVENT.size


def decode(raw, stamp):
    require(HEADER.size < len(raw) <= LIMIT, "invalid size")
    signature, frame, epoch, serial, width, height, count, qpc = HEADER.unpack_from(raw)
    require((frame, qpc, serial) == stamp and (signature, epoch, width, height) ==
            (b"AC6GAJ01", 61, 1920, 1080), "not a joint capture from this frame")
    require(len(raw) == HEADER.size+count*EVENT.size, "incomplete event stream")
    by_index = defaultdict(list)
    by_rank = {rank: {} for rank in RANKS}
    previous = (-1, -1)
    for i, n, a, b, wa, wb in EVENT.iter_unpack(memoryview(raw)[HEADER.size:]):
        require(i < R["SIZE"] and n in by_rank and (i, n) > previous, "rank or order")
        old, new = (a, wa), (b, wb)
        chain = by_index[i]
        require((chain[-1][2] if chain else I["CLEAR"]) == old and new != old,
                "unowned, missing or unchanged predecessor")
        chain.append((n, old, new))
        by_rank[n][i] = old, new
        previous = (i, n)
    return by_index, by_rank


def digits(stages):
    shade, face = stages[31], stages[32]
    require(0 < len(face) < len(shade) <= 8192 and face.keys() < shade.keys(), "invalid digit support")
    cells = {}
    for i, (a, b) in shade.items():
        middle, c = face.get(i, (b, b))
        require(middle == b, "digit continuity")
        cells[i] = (a[0], b[0], c[0], a[1], b[1], c[1])
    return cells


def merge(base, layers, cells):
    # The combined bar precedes the digit shadow. A shared attenuation edge
    # must match the exact preceding output of the AP bar on both backgrounds.
    shared = set(cells) & base.keys()
    require(shared <= layers["AP"].keys() and not (shared & layers["label"].keys()), "unexpected overlap")
    pair = {}
    for i, chain in base.items():
        if i in layers["EN"]:
            continue
        black, white = chain[-1][2]
        pair[i] = black | ((255-(white >> 24)) << 24)
    digit = {}
    for i, row in cells.items():
        prior = row[0], row[3]
        require(prior == (base[i][-1][2] if i in shared else I["CLEAR"]), "unmatched AP edge")
        digit[i] = L["split"](row)[2]
    # Same three atlas slots as the offline instruments WARP harness.
    return {"EN": layers["EN"], "label": pair, "AP": digit}, shared


def audit(folder, out=None):
    summary = B["audit"](folder)
    info = G["audit"](folder, survey=True)
    keys = "frame", "qpc", "command_list"
    stamp = tuple(summary[k] for k in keys)
    require(stamp == tuple(info[k] for k in keys) and summary["writes"] == info["writes"], "mixed samples")
    log = (folder/"AC6VR.log").read_text(encoding="utf-8-sig", errors="replace")
    later, witness = G["gauge_follow_up"](folder, log, *stamp[:2], info["writes"])
    require((later, G["candidates"](witness, True)["command_list"]) ==
            (summary["followup_frame"], summary["followup_list"]), "mixed follow-up")
    source = folder/"gauge-joint.ac6probe"
    require(source.stat().st_size <= LIMIT, "oversize joint capture")
    history, stages = decode(source.read_bytes(), stamp)
    counts = [len(stages[n]) for n in RANKS]
    receipt = (f"AC TEST gauge joint core={stamp[0]} qpc={stamp[1]} list={stamp[2]} "
               f'events={sum(counts)} counts={",".join(map(str, counts))} saved=1 removed=0')
    require(all(counts) and log.count("AC TEST gauge joint core=") == log.count(receipt) == 1,
            "missing or ambiguous evidence")
    body = (folder/"display.ac6hud").read_bytes()
    hdr = R["HEADER"].unpack_from(body)
    size = R["SIZE"]
    require(len(body) == R["HEADER"].size+8*size and (hdr[4], hdr[8]) == stamp[:2], "stale display")
    final = memoryview(body)[R["HEADER"].size:].cast("I")
    read = lambda i: (final[i], final[size+i])
    require(all(chain[-1][2] == read(i) for i, chain in history.items()), "later write")
    base = {i: [step for step in chain if step[0] < 31]
            for i, chain in history.items() if chain[0][0] < 31}
    refs = B["BAND"].findall(log)
    require(all(tuple(map(int, row[:3])) == stamp for row in refs), "stale band report")
    masks, before, changed = T["aggregate"](base, refs, read)
    require(not before, "unowned earlier contribution")
    F["audit"](folder)
    assigned = T["roles"](masks, lambda i: base[i][-1][2][0])
    layers = I["isolate"](base)
    for name in ("AP", "EN", "label"):
        wanted = {i for i, role in assigned.items()
                  if ("label" if role == "AP_label" else role.split("_")[0]) == name}
        require(wanted == {i for i, ink in layers[name].items() if ink & 0xffffff}, "mixed layer")
    blocked, first_error = I["replay"](base, layers, read)
    cells = digits(stages)
    shadow, face = set(stages[31]), set(stages[32])
    detail = L["rebuild"](cells, shadow, face, body, stamp[:2])
    merged, shared = merge(base, layers, cells)
    require(shared == blocked and len(shared) == changed == detail["prior"], "unexplained obstruction")
    unknown, second_error = I["replay"](history, merged, read)
    require(not unknown, "unknown contribution")
    moved, retained = I["simulate_clear"](history, merged, final, unknown)
    adjacent = {y*1920+x for x, y, _ in detail["unaffected_inside"]}
    owned = adjacent & layers["AP"].keys()
    if out:
        I["write_fixture"](merged, out)
    return dict(frame=stamp[0], qpc=stamp[1], counts=counts, events=sum(counts), overlap=len(shared),
                unrelated_changes=0, later_changes=0, max_endpoint_error=max(first_error, second_error),
                moved_on_cpu_copy=moved, retained_on_cpu_copy=retained, digits=detail["digits"],
                underlay=len(cells), inside_digits_owned_by_bar=len(owned),
                inside_digits_untouched=len(adjacent-history.keys()),
                fixture=["EN", "AP heading and bar", "AP numerals"], AP=None, EN=None, ACS=None,
                live=False, suppress=False)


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
