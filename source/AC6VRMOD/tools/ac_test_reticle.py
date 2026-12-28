"""Read-only AC TEST verification for the stationary, centered trainer reticle.

Only aggregate coordinates, counts and full-frame keys leave this module.
No inference of world positions, actor identity or permission to suppress HUD.
"""
import argparse
import csv
import json
import math
from pathlib import Path
import re
import runpy
import struct
import sys

HUD = runpy.run_path(str(Path(__file__).with_name("ac_test_hud_draws.py")))
WIDTH, HEIGHT = 1920, 1080
SIZE = WIDTH * HEIGHT
HEADER = struct.Struct("<8s7Iqq13f")
KINDS = {"pair": ("94", "95"), "group": ("9495", "96")}
NAMES = {"94": "outer_arcs", "95": "inner_arcs_and_dot",
         "9495": "both_arcs_and_dot", "96": "four_ticks"}
CHECKS = ("resetSeen eventHistoryInvalid inRenderPass openQueries streamOutputMask "
          "readOnlyRanges legacyStages readOnlyDS observedChecksPass replayAllowed blockers").split()


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def key(points):
    """FNV-1a64 on exactly 2,073,600 row-major bytes, 0 or 1, no padding.

    Skipping a run of k zero bytes multiplies the current value by prime**k
    modulo 2**64. Only the nonzero positions need to be retained.
    """
    prime, mod = 1099511628211, 1 << 64
    h, cursor = 14695981039346656037, 0
    for i in sorted(points):
        require(cursor <= i < SIZE, "invalid or duplicate position")
        h = ((h * pow(prime, i-cursor, mod) % mod) ^ 1) * prime % mod
        cursor = i + 1
    return f"{h * pow(prime, SIZE-cursor, mod) % mod:016x}"


def bounds(points):
    x = [p % WIDTH for p in points]
    return (min(x), min(points)//WIDTH, max(x)+1, max(points)//WIDTH+1)


def summary(points):
    return dict(mask=key(points), changed=len(points), box=bounds(points))


def components(points):
    todo = set(points)
    while todo:
        group = [todo.pop()]
        for i in group:
            for dy in (-WIDTH, 0, WIDTH):
                for dx in (-1, 0, 1):
                    j = i + dx + dy
                    if j in todo:
                        todo.remove(j)
                        group.append(j)
        yield set(group)


def classify(outer, inner):
    """Classify final-plane components independently of measured draw keys."""
    require(0 < len(outer) < 2048 and 0 < len(inner) < 2048 and not outer & inner,
            "missing, overlapping or excessive reticle coverage")
    outside = list(components(outer))
    inside = list(components(inner))
    require(len(outside) == 2 and len(inside) == 9, "unexpected component count")
    dots, arcs, ticks = [], [], []
    for part in inside:
        x, y, u, v = bounds(part)
        small, large = sorted((u-x, v-y))
        if large <= 4:
            dots.append(part)
        elif small <= 4 and 9 <= large <= 14:
            ticks.append(part)
        elif 16 <= small <= large <= 24:
            arcs.append(part)
        else:
            raise ValueError("unrecognized inner shape")
    require((len(dots), len(arcs), len(ticks)) == (1, 4, 4), "ambiguous inner shapes")
    left, top, right, bottom = bounds(dots[0])
    cx, cy = (left+right)/2, (top+bottom)/2
    require(abs(cx-960) <= 4 and abs(cy-548) <= 4, "not the centered trainer")
    def quadrant(part):
        x, y, u, v = bounds(part)
        return (int(x >= right)-int(u <= left), int(y >= bottom)-int(v <= top))
    require({quadrant(a) for a in arcs} == {(-1,-1), (-1,1), (1,-1), (1,1)},
            "inner arcs not in four quadrants")
    require({quadrant(t) for t in ticks} == {(-1,0), (1,0), (0,-1), (0,1)},
            "ticks not on four axes")
    require({quadrant(a) for a in outside} == {(-1,0), (1,0)}, "outer arc positions")
    for part in outside:
        x, y, u, v = bounds(part)
        require(10 <= u-x <= 20 and 70 <= v-y <= 82, "outer arc dimensions")
    ring = dots[0].union(*arcs)
    marks = set().union(*ticks)
    return {"94": summary(outer), "95": summary(ring), "9495": summary(outer | ring),
            "96": summary(marks)}


def read_hud(path):
    require(sys.byteorder == "little" and path.stat().st_size == HEADER.size + 8*SIZE,
            "expected complete little-endian AC6DSP01 file")
    with path.open("rb") as f:
        header = f.read(HEADER.size)
        require(len(header) == HEADER.size, "incomplete header")
        magic, w, h, fmt, core, present, reads, writes, qpc, freq, *camera = HEADER.unpack(header)
        require((magic, w, h, fmt, present, reads, writes) == (b"AC6DSP01", WIDTH, HEIGHT, 28, 61, 1, 1)
                and min(core, qpc, freq) > 0 and all(map(math.isfinite, camera))
                and 0.1 < camera[-1] < 3.14, "invalid HUD header")
        black = memoryview(f.read(4*SIZE)).cast("I")
        white = memoryview(f.read(4*SIZE)).cast("I")
        require(len(black) == len(white) == SIZE and not f.read(1), "incomplete HUD planes")
    # Original absolute pixel offsets throughout. Other red widgets, including
    # the compass, do not belong to the centered stationary diagnostic.
    outer, inner = set(), set()
    for y in range(425, 661):
        for i in range(y*WIDTH+800, y*WIDTH+1120):
            a = black[i]
            red = a & 255
            if red and not a & 0xffff00 and white[i] == 0xffffffff:
                if a >> 24 == 0:
                    outer.add(i)
                elif a >> 24 == red:
                    inner.add(i)
    return core, qpc, camera, classify(outer, inner)


def parse_measurement(text, core, command):
    lines = [line.split("AC TEST HUD ", 1)[1] for line in text.splitlines()
             if re.search(r"AC TEST HUD (?:pair|group)\b", line)]
    require(len(lines) == 1 and "AC TEST HUD delta rejected" not in text,
            "missing, rejected or duplicated measurement")
    kind = lines[0].split(" ")[0]
    require(kind in KINDS, "unexpected measurement type")
    pattern = rf"{kind} core={core} present=61 list={command} width=1920 height=1080"
    for n in KINDS[kind]:
        pattern += (rf" mask{n}=([0-9a-f]{{16}}) changed{n}=([0-9]+) rgb{n}=([0-9]+)"
                    rf" alpha{n}=([0-9]+) box{n}=([0-9]+),([0-9]+),([0-9]+),([0-9]+)")
    match = re.fullmatch(pattern, lines[0])
    require(match, "incomplete measurement or frame/list mismatch")
    values = iter(match.groups())
    result = {}
    for n in KINDS[kind]:
        mask = next(values)
        count, rgb, alpha, x, y, u, v = [int(next(values)) for _ in range(7)]
        require(max(rgb, alpha) <= count <= rgb+alpha, "impossible channel counts")
        require((count > 0 and 0 <= x < u <= WIDTH and 0 <= y < v <= HEIGHT
                 and count <= (u-x)*(v-y)) or (count == 0 and not any((x,y,u,v))),
                "impossible changed bounds")
        result[n] = dict(mask=mask, changed=count, rgb=rgb, alpha=alpha, box=(x,y,u,v))
    return kind, result


def sequence(rows, last):
    require(len(rows) == 130 and len({r["list"] for r in rows}) == 1, "mixed or missing HUD lists")
    start = int(rows[93]["ordinal"])
    for rank in range(94, last+1):
        row = rows[rank-1]
        require(int(row["ordinal"]) == start+rank-94 and HUD["shape"](row) == HUD["PROFILE"][rank-1]
                and row["depthEnable"] == row["stencilEnable"] == row["psoDepthWrite"] == "0"
                and row["base"] == row["firstInstance"] == row["vb1"] == row["cbLimit"] == "0"
                and row["rt0WriteMask"] == "15" and row["dsv"] == rows[93]["dsv"]
                and row["vsCB01"] == ("sm4-5:64:0" if rank == 97 else "sm4-5:1536:0")
                and row["psCB01"] == "sm4-5:0:0", f"draw {rank} mismatch")
        slots = [s for s in row["constantChanges"].split(";") if ":b0.0=" in s]
        require(len(slots) == 1, f"ambiguous b0 at {rank}")
        slot = re.fullmatch(r"\d+:b0\.0=(\d+)@(\d+):observed:64:0:([0-9a-f]{8}(?::[0-9a-f]{8}){3})",
                            slots[0])
        require(slot and int(slot[1]) > 0 and int(slot[2]) % 256 == 0, f"invalid b0 at {rank}")
        # #97 varies in the first half. Its stable suffix is only useful
        # together with the 12-byte layout and four ordered boundaries.
        if rank == 97:
            require(slot[3].endswith(":00e488a7:4992f7e0"), "wrong closing boundary")
        else:
            prefix = "f992757f" if rank == 94 else "12f13318"
            require(slot[3].startswith(prefix + ":9ba69aa8:"), f"wrong b0 at {rank}")


def eligibility_group(folder, text, core, qpc):
    rec = re.findall(r"AC TEST HUD eligibility prior=(\d+) core=(\d+) rows=(\d+) dropped=0 saved=1", text)
    require(len(rec) == 1 and int(rec[0][0]) == core, "missing eligibility publication")
    _, frame, count = map(int, rec[0])
    path = folder/f"hud-eligibility-{frame}.tsv"
    require(core < frame <= core+300 and path.stat().st_size <= 8*1024*1024, "invalid follow-up")
    with path.open(encoding="ascii", newline="") as f:
        match = re.fullmatch(r"# coreFrame=(\d+)\tqpc=(\d+)\tpresent=(\d+)\tmatched=0\trows=(\d+)"
                             r"\tdropped=0\tback=(\d+)", f.readline().rstrip("\r\n"))
        require(match, "invalid eligibility metadata")
        actual, tick, present, length, back = map(int, match.groups())
        require(actual == frame and tick > qpc and present == 61+frame-core and length == count,
                "eligibility timestamp mismatch")
        stream = csv.DictReader(f, delimiter="\t", quoting=csv.QUOTE_NONE, strict=True)
        require(stream.fieldnames == HUD["HEADER"]+HUD["EXTRA"]+CHECKS, "invalid eligibility schema")
        rows = list(stream)
    require(0 < len(rows) == count <= 1024 and all(None not in r and None not in r.values()
            and r["replayAllowed"] == "0" for r in rows), "incomplete or unsafe eligibility")
    order = [(int(r["list"]), int(r["ordinal"])) for r in rows]
    require(all(a < b for a,b in zip(order, order[1:])), "unordered eligibility")
    # Follow the actual composition chain. Object numbers are local to each frame.
    finals = [r for r in rows if r["rt"] == str(back)]
    require(len(finals) == 1 and finals[0]["back"] == "1"
            and finals[0]["ps"] == "GXSimple_BlendUI_SDR2SDR_F.ppo.pdb",
            "invalid follow-up compositor")
    post = HUD["source"](finals[0], 1, 28)
    layers = [r for r in rows if r["rt"] == post]
    require(len(layers) == 1, "ambiguous follow-up HUD source")
    target = HUD["source"](layers[0], 0, 28)
    group = [r for r in rows if r["rt"] == target]
    require(group and rows.index(group[-1]) < rows.index(layers[0]) < rows.index(finals[0]),
            "invalid eligibility composition order")
    return frame, group


def follow_up(folder, text, core, qpc, last):
    frame, group = eligibility_group(folder, text, core, qpc)
    sequence(group, last)
    for rank in range(94, last+1):
        row = group[rank-1]
        require([row[k] for k in CHECKS[:8]] == list("10000111")
                and row["observedChecksPass"] == ("0" if rank == 96 else "1")
                and row["blockers"] == ("predication-unknown|view-lifetime-unverified|rt-not-leased"
                                         + ("|shape" if rank == 96 else "")), "unsafe boundary history")
    return frame


def analyze(folder):
    folder = Path(folder)
    core, qpc, camera, predicted = read_hud(folder/"display.ac6hud")
    meta, rows = HUD["load"](folder/f"hud-passes-{core}.tsv")
    require(meta["qpc"] == qpc and meta["matched"] == 1 and rows and len(rows[0]) == 81
            and HUD["select"](meta, rows), "unverified matched HUD stream")
    group = [r for _, r in HUD["ui_writers"](meta, rows)]
    command = int(group[93]["list"])
    log = folder/"AC6VR.log"
    require(log.stat().st_size <= 32*1024*1024, "oversize log")
    text = log.read_text(encoding="utf-8-sig", errors="replace")
    require(re.findall(r"AC TEST directory created: (\S+)", text) == [folder.name]
            and re.findall(r"AC TEST matched dual HUD core=(\d+) present=61 qpc=(\d+)", text)
            == [(str(core), str(qpc))]
            and "AC TEST display: saved" in text, "session or QPC mismatch")
    kind, measured = parse_measurement(text, core, command)
    last = 96 if kind == "pair" else 97
    sequence(group, last)
    later = follow_up(folder, text, core, qpc, last)
    with (folder/"manual-camera.tsv").open(encoding="ascii", newline="") as f:
        cameras = [r for r in csv.DictReader(f, delimiter="\t") if r["coreFrame"] == str(core)]
    require(len(cameras) == 1, "missing or duplicated camera")
    cam = cameras[0]
    fields = "rx ry rz ux uy uz fx fy fz px py pz verticalRad".split()
    require(cam["qpc"] == str(qpc) and cam["valid"] == cam["reads"] == cam["writes"] == "1"
            and all(math.isclose(float(cam[k]), v, rel_tol=1e-6, abs_tol=1e-6)
                    for k,v in zip(fields, camera)), "camera mismatch")
    for n, item in measured.items():
        item["support_match"] = all(item[k] == v for k,v in predicted[n].items())
    return dict(core=core, qpc=qpc, command_list=command, follow_up=later, kind=kind,
                predicted=predicted, measured=measured, components=NAMES,
                verified=all(item["support_match"] for item in measured.values()))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("session", type=Path)
    args = parser.parse_args()
    try:
        result = analyze(args.session)
    except (OSError, ValueError, IndexError, KeyError, TypeError, csv.Error, struct.error) as error:
        parser.error(str(error))
    print(json.dumps(result, indent=2))
    return 0 if result["verified"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
