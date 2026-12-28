"""Offline audit of AC TEST MOUNT_SEAT. Fixed comparison, never owner or tracking proof."""
import argparse
from collections import Counter, defaultdict
import json
import math
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ac_test_actor_branches as branch
from ac_test_actor_branches import require
import ac_test_moving_seat as moving
from ac_test_static_seat import NATIVE, SEAT, timeline
import ac_test_timing_join as clock

TARGET = ((-.007, 9.424, .343), *SEAT[1:])
HEIGHTS = (9100, 9150, 9300, 9375, 9424)
PAN = (-.007, 8.655, .223)
EVENT = re.compile(r"AC TEST mount comparison frame=(\d+) elapsed=(\d+) from=(\d+) next=([01]) "
                   r"readFixed=([01]) state=([a-z-]+) refs=([012]) checks=(\d+) age=(\d+)$")
ACTIVE = {"settling", "fixed-verified", "fixed-unresolved"}
END = {"invalid-draw-or-pad", "discontinuity", "camera-mismatch", "verification-timeout",
       "mount-disagreement", "arm-failed", "expired"}


def parse(text):
    events = {}
    reason = restore = anchor = None
    preset = None
    for line in text.splitlines():
        if "AC TEST mount height_mm" in line:
            match = re.search(r"AC TEST mount height_mm=([0-9]{4})$", line)
            require(match and int(match[1]) in HEIGHTS and preset is None and
                    not events and not anchor, "invalid, late or duplicate preset")
            preset = int(match[1])
        if "AC TEST mount anchor " in line:
            found = re.search(r"AC TEST mount anchor frame=(\d+) z=([0-9.]+)( pad=relative)?$", line)
            require(found and not anchor and not reason and
                    all(e["state"] == "await-start" for e in events.values()), "duplicate or late anchor")
            anchor = int(found[1]), float(found[2]), bool(found[3])
        if "AC TEST mount comparison " in line:
            m = EVENT.search(line)
            require(m and not reason, "bad mount event or write after close")
            k, ms, src, arm, read, state, refs, checks, age = m.groups()
            k = int(k)
            require(not events or k == next(reversed(events)) + 1, "event order")
            events[k] = dict(ms=int(ms), src=int(src), arm=int(arm), read=int(read),
                             state=state, refs=int(refs), checks=int(checks), age=int(age))
        if "AC TEST mount closed " in line:
            m = re.search(r"AC TEST mount closed reason=([a-z-]+)$", line)
            require(m and not reason and events and m[1] in END and
                    events[next(reversed(events))]["state"] == m[1], "invalid close")
            reason = m[1]
        if "AC TEST mount native confirmed " in line:
            m = re.search(r"AC TEST mount native confirmed frame=(\d+)$", line)
            require(m and reason and not restore and int(m[1]) > next(reversed(events)), "bad restore")
            restore = int(m[1])
    require(reason and not re.search(r"AC TEST (?:moving seat|static seat|strafe trial) ", text),
            "missing close or mixed trial")
    if anchor:
        k, z, translated = anchor
        require(k == next((i for i, e in events.items() if e["state"] != "await-start"), None) and
                abs(z-27.173) <= .030, "bad native anchor")
        events[k]["nativeZ"] = z
        events[k]["translated"] = translated
    if preset is not None:
        events[next(iter(events))]["heightMm"] = preset
    return events, reason, restore


def bind(path):
    lines = [r.split()[1:] for r in path.read_text(encoding="ascii").splitlines()
             if r.split()[:1] == ["8070"]]
    require(len(lines) == 1 and len(lines[0]) == 18, "expected single BD8070 bind")
    nums = list(map(float, lines[0]))
    require(all(math.isfinite(v) and abs(v) < 20 for v in nums), "bad bind")
    root, spine, neck, _, left, right = [nums[i:i+3] for i in range(0, 18, 3)]
    eye = (0, min(root[1]+1.42, neck[1]-.56), min(root[2]+1.25, max(root[2]-.25, neck[2]+.04)))
    return eye, spine, left, right


def basis(row, fields):
    raw = branch.rigid(row, fields)
    return tuple(tuple(s*x for x in raw[i:i+3]) for i, s in ((0, 1), (3, -1), (6, 1), (9, -1)))


def point(matrix, p):
    return tuple(a + x*p[0] + y*p[1] + z*p[2] for a, x, y, z in zip(*matrix))


def shifted(p, dz):
    return (*p[:2], p[2]+dz)


def mount_target(dz, height=9424):
    require(height in HEIGHTS, "unknown optical preset")
    return (shifted((TARGET[0][0], height/1000, TARGET[0][2]), dz), *TARGET[1:])


def mounted(joints, slots, dz=0):
    eye, spine, left, right = joints
    upper = slots[8]
    q = point(upper, eye)
    pan = point(upper, (eye[0], eye[1]+.2808303-1.05, eye[2]+.12))
    gap = max(math.dist(point(upper, p), point(slots[i], p))
              for i, p in ((4, spine), (11, left), (13, right)))
    dx, axis = moving.compare((q, *upper[1:]), mount_target(dz))
    lower, cushion = math.dist(q, point(slots[4], eye)), math.dist(pan, shifted(PAN, dz))
    return dict(eye_mm=1000*dx, axis=axis, pan_mm=1000*cushion,
                lower_mm=1000*lower, independent_mm=1000*gap)


def geometry_ok(g):
    return (g["eye_mm"] <= 35 and g["axis"] <= .002 and g["pan_mm"] <= 35 and
            g["lower_mm"] <= 5 and g["independent_mm"] < 5)


def draw(k, joints, seat, actors, rows, times, v, dz=0):
    require({(a["model"], a["lod"]) for a in actors} ==
            {("8070", "full"), ("1010", "medium"), ("1010", "low")}, f"draw set F{k}")
    for a in actors:
        n = int(a["main"])
        require(a["valid"] == a["paired"] == "1" and a["main"] == a["other"] == a["validB4"] and
                n in {"full": (4,), "medium": (2,), "low": (1, 2)}[a["lod"]] and
                int(a["gbuffer"]) == int(a["lod"] != "low"), f"draw count F{k}")
        if a["model"] == "1010":
            require(math.dist(basis(a, branch.B4)[0], (0, 0, -164.488)) <= .05, f"trainer F{k}")
    require(len(rows) == 5 and set(times) == {"8070", "1010"}, f"missing pair F{k}")
    slots = {}
    keys = {}
    for r in rows:
        m = r["model"]
        a = times[m]
        require(r["paired"] == "1" and r["comparison"] in ("same-references", "other-unresolved")
                and r["index"] == r["slot"] and r["status"] == "rigid" and
                (int(r["generation"]), int(r["ticket"])) == (a["generation"], a["ticket"]) and
                v["beginQpc"] <= min(a["b4BindQpc"], a["b5BindQpc"]) and
                a["submitQpc"] <= v["poseEndQpc"], f"actor timing F{k}")
        keys[m] = (a["generation"], a["ticket"])
        if m == "8070":
            self_row = r
            slots[int(r["slot"])] = basis(r, branch.B5)
    root = basis(self_row, branch.B4)
    actual = (point(root, joints[0]), *root[1:])
    pos, axes = moving.compare(actual, seat)
    require(pos <= .0001 and axes <= .0001 and math.dist(seat[0], shifted(SEAT[0], dz)) <= .035 and
            moving.compare(seat, SEAT)[1] <= .001, f"seat or b4 mismatch F{k}")
    # Unknown selectors never contribute to a geometry check.
    g = mounted(joints, slots, dz) if self_row["comparison"] == "same-references" else None
    return keys, seat[0], g


def camera_read(p, fov, z=None, dz=0, height=9424):
    # No anchor line in older captures: retain the original 20 mm sphere.
    q = p[0] if z is None else (*p[0][:2], NATIVE[0][2])
    stable = z is None or (abs(z-27.173) <= .030 and abs(p[0][2]-27.173) <= .030 and
                           abs(p[0][2]-z) <= .001)
    native = (stable and abs(fov-.7853982) < .001 and math.dist(q, NATIVE[0]) <= .02 and
              math.dist(p[1], NATIVE[1]) <= .002 and math.dist(p[3], NATIVE[3]) <= .002)
    return native, max(moving.compare(p, mount_target(dz, height))) <= .0001


def replay(parsed, cameras, views, evidence, hz):
    events, reason, restore = parsed
    first, last = next(iter(events)), next(reversed(events))
    height = events[first].get("heightMm", 9424)
    require(height in HEIGHTS, "invalid comparison camera")
    require(first == min(k for k, c in cameras.items() if c["ms"] >= 2500), "missing first frame")
    checked = checks = settled = writes = 0
    z = None
    dz = 0
    previous = key = root = None
    fixed = []
    pending = None
    geometry, reads, crossings = [], [], []
    for k, e in events.items():
        ms, state = e["ms"], e["state"]
        c = cameras[k]
        require(ms == c["ms"] and 2500 <= ms and (state == "expired") == (ms >= 9000) and
                (k == last) == (state in END), f"event window F{k}")
        if state == "await-start":
            require(not (settled or e["arm"] or e["read"] or e["src"] or e["checks"] or e["age"]),
                    f"late wait F{k}")
            continue
        require(state in ACTIVE | END, f"unexpected state F{k}")
        if "nativeZ" in e:
            z = e["nativeZ"]
            dz = z-27.173 if e.get("translated") else 0
            require(not previous and not e["src"] and c.get("p") and
                    abs(c["p"][0][2]-z) <= .000002 and camera_read(c["p"], c["fov"], z)[0],
                    f"anchor camera mismatch F{k}")
        native, target = camera_read(c["p"], c["fov"], z, dz, height) if c.get("p") else (False, False)
        require(e["read"] == int(target), f"read flag F{k}")
        if e["src"]:
            src = e["src"]
            require(previous and previous["arm"] and src == k-1, f"missing command F{k}")
            v, before = views[k], views[src]
            require(before["ok"] and v["ok"] and v["qpc"] == c["qpc"] and
                    before["qpc"] == cameras[src]["qpc"] and
                    before["poseEndQpc"] < v["writeQpc"] < v["readQpc"] < v["qpc"],
                    f"target camera clock F{k}")
            # Write-hook tick isn't in the log. Present can be past the
            # deadline even when take() happened before it.
            until = min(9000, checked+500, previous["ms"]+81)
            if ms >= until:
                crossings.append(dict(frame=k, deadline=until, present=ms))
            if target:
                require(abs(c["fov"]-.7853982) < .001, f"fixed FOV F{k}")
                pos, axis = moving.compare(c["p"], mount_target(dz, height))
                fixed.append(k)
                reads.append(dict(frame=k, source=src, ms=ms, read_qpc=v["readQpc"],
                                  write_qpc=v["writeQpc"], pose_end_qpc=before["poseEndQpc"],
                                  pos_mm=1000*pos, axis=axis, source_ms=previous["ms"],
                                  receipt_to_write_ms=(v["writeQpc"]-before["poseEndQpc"])*1000/hz,
                                  write_to_read_us=(v["readQpc"]-v["writeQpc"])*1e6/hz))
        require(not target or e["src"], f"uncommanded target F{k}")
        if previous and previous["arm"] and not e["src"]:
            pending = k-1
        if state in ACTIVE or state == "arm-failed":
            require(c.get("p") and abs(c["fov"]-.7853982) < .001 and
                    ((not writes and native and not e["src"]) or
                     (writes and e["src"] and (target or (writes == 1 and native)))),
                    f"source/readback F{k}")
            require(not checked or ms-checked < 500, f"expired verification F{k}")
            keys, current, g = evidence(k, dz)
            require(e["refs"] == (2 if g else 1), f"selector evidence F{k}")
            if previous:
                require(0 <= ms-previous["ms"] <= 100 and keys == key and
                        math.dist(current, root) <= .004, f"discontinuity F{k}")
            key, root = keys, current
            settled += 1
            if g:
                require(geometry_ok(g), f"mount geometry F{k}")
                checked, checks = ms, checks+1
                geometry.append(g)
            ready = settled >= 32 and checks >= 8 and ms >= 4000 and (writes or g is not None)
            expected = ("fixed-verified" if g else "fixed-unresolved") if ready else "settling"
            if state == "arm-failed":
                require(ready and not e["arm"], f"unexpected arm failure F{k}")
            else:
                require(state == expected and bool(e["arm"]) == bool(ready), f"illegal command F{k}")
            writes += e["arm"]
        else:
            require(not e["arm"] and state == reason, f"terminal command F{k}")
            if state == "verification-timeout":
                require(checked and ms-checked >= 500, "premature timeout")
            if state == "mount-disagreement":
                _, _, g = evidence(k, dz)
                require(g and not geometry_ok(g), "unexplained disagreement")
        require(e["checks"] == checks and e["age"] == (ms-checked if checked else 0),
                f"verification counter F{k}")
        previous = e
    # A restore is credible only with an independent optical sample. Watch
    # the remaining camera stream for a fixed read leaking past close.
    restored = []
    for k, c in cameras.items():
        if k <= last or not c.get("p"):
            continue
        native, target = camera_read(c["p"], c["fov"], z, dz, height)
        require(not any(camera_read(c["p"], c["fov"], z, dz, mm)[1] for mm in HEIGHTS),
                f"target persisted after close F{k}")
        if native and c["ms"] < 10000:
            restored.append(k)
    if writes or restore or z is not None:
        require(restore == (restored[0] if restored else None), "native log and camera disagree")
    if restore:
        require(views[restore]["ok"] and views[restore]["qpc"] == cameras[restore]["qpc"],
                "native restore clock")
    complete = bool(reason == "expired" and len(fixed) >= 2 and restore and
                    fixed[-1] in (last, last-1) and len(moving.runs(fixed)) == 1 and
                    events[last]["ms"] - events[fixed[-1]]["ms"] <= 100)
    return dict(status="held_and_restored" if complete else "partial", reason=reason, close_frame=last,
                close_ms=events[last]["ms"], native_frame=restore, native_anchor_z=z,
                comparison_height_mm=height, physical_reference_mm=9424,
                native_ms=cameras[restore]["ms"] if restore else None,
                state_counts=dict(Counter(e["state"] for e in events.values())),
                pad_shift_mm=round(1000*dz, 6), commands=writes, unconsumed_source=pending, verified=checks, fixed_reads=len(fixed),
                runs=moving.runs(fixed), native_qpc=cameras[restore]["qpc"] if restore else None,
                held_ms=events[fixed[-1]]["ms"]-events[fixed[0]]["ms"] if fixed else 0,
                max_unresolved_age_ms=max((e["age"] for e in events.values() if e["arm"]), default=None),
                present_crossings=crossings, hook_tick_observed=False, owner_known=False,
                geometry={name:moving.stats([g[name] for g in geometry]) for name in geometry[0]} if geometry else {},
                observed={name:moving.stats([r[name] for r in reads]) for name in
                          ("pos_mm", "axis", "receipt_to_write_ms", "write_to_read_us")}, reads=reads)


def load_capture(folder):
    standard = clock.audit(folder)
    branch.audit(folder)
    require(standard["origin_ms"] == 0, "expected OPERATION")
    cameras = clock.cameras(folder/"manual-camera.tsv")
    for row in moving.table(folder/"manual-camera.tsv"):
        c = cameras[int(row["coreFrame"])]
        if c["valid"]:
            c.update(p=moving.pose(row), fov=float(row["verticalRad"]))
    views = {}
    prev = None
    for r in clock.read(folder/"view-timing.tsv", clock.VIEW):
        v = clock.numbers(r, clock.VIEW[:23]+clock.VIEW[24:])
        v["order"] = r["order"]
        k = v["coreFrame"]
        clock.check_view(v, cameras[k])
        v["ok"] = moving.allowed(v, prev)
        views[k] = prev = v
    joints = bind(folder/"core-joints.txt")
    actors = dict(branch.groups(folder/"core-actors.tsv", branch.ACTORS))
    rows = dict(branch.groups(folder/"core-actors-b5.tsv", branch.BRANCHES))
    seats = moving.indexed(moving.table(folder/"seat-probe.tsv"), "frame")
    timing = defaultdict(dict)
    for r in clock.read(folder/"core-actor-timing.tsv", clock.ACTOR):
        k = int(r["coreFrame"])
        if r["valid"] == r["paired"] == "1":
            require(r["model"] not in timing[k], f"duplicate timing F{k}")
            timing[k][r["model"]] = clock.numbers(r, clock.ACTOR[:2]+clock.ACTOR[4:])

    def evidence(k, dz=0):
        p = seats[k]
        require(p["valid"] == "1" and p["model"] == "8070" and p["ownerKnown"] == p["xrTime"] == "0"
                and float(p["unitsPerMetre"]) == 1 and int(p["qpc"]) == cameras[k]["qpc"]
                and int(p["refFrame"]) == k-1 and int(p["refQpc"]) == cameras[k-1]["qpc"],
                f"seat clock F{k}")
        return draw(k, joints, moving.pose(p), actors[k], rows[k], timing[k], views[k], dz)

    return cameras, views, evidence, standard["frequency"]


def audit(folder):
    def stamps():
        files = ("menu-origin.tsv", "core-joints.txt", "core-actors.tsv")
        return moving.stamps(folder), [(s.st_size, s.st_mtime_ns, s.st_ino)
                                       for s in ((folder/name).stat() for name in files)]
    start = stamps()
    timeline(folder, control=True)
    parsed = parse((folder/"AC6VR.log").read_text(encoding="utf8", errors="replace"))
    result = replay(parsed, *load_capture(folder))
    require(stamps() == start, "recording changed during audit")
    return result


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("recording", type=Path)
    cli.add_argument("--timeline", action="store_true")
    args = cli.parse_args()
    try:
        result = audit(args.recording)
    except (ValueError, KeyError, OSError, OverflowError) as exc:
        cli.error(str(exc))
    if not args.timeline:
        del result["reads"]
    print(json.dumps(result, indent=2, allow_nan=False))
    sys.exit(0 if result["status"] == "held_and_restored" else 1)
