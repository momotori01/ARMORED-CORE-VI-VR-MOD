"""Offline pose for WARP controls. Never infers a target, draw view or XR time."""
import csv
import math
import struct

FIELDS = [m + d for m in "pruf" for d in "xyz"]
DISPLAY = FIELDS[3:] + FIELDS[:3] + ["verticalRad"]
HEADER = struct.Struct("<8s7Iqq13f")


def check(condition, message):
    if not condition:
        raise ValueError(message)


def row(path, key, frame):
    check(path.stat().st_size <= 16 << 20, "oversized pose table")
    with path.open(encoding="utf-8-sig", newline="") as f:
        hits = [r for r in csv.DictReader(f, delimiter="\t", strict=True) if int(r[key]) == frame]
    check(len(hits) == 1, "missing or duplicated " + path.name)
    return hits[0]


def bits(v):
    check(math.isfinite(float(v)), "invalid pose")
    return struct.unpack("<I", struct.pack("<f", float(v)))[0]


def verify(body, frame, qpc, source_qpc, command, current, camera, view):
    magic, w, h, fmt, core, slot, reads, writes, stamp, hz, *raw = HEADER.unpack_from(body)
    check((magic, w, h, fmt, core, slot, reads, writes, stamp) ==
          (b"AC6DSP01", 1920, 1080, 28, frame, 61, 1, 1, qpc) and hz > 0 and
          all(map(math.isfinite, raw)) and .1 < raw[-1] < 3.14, "display header mismatch")
    check(0 < source_qpc < qpc and int(command["qpc"]) == int(current["refQpc"]) == source_qpc
          and int(command["frame"]) == int(current["refFrame"]) == frame - 1 and
          int(current["frame"]) == int(camera["coreFrame"]) == frame and
          int(current["qpc"]) == int(camera["qpc"]) == qpc, "frame or QPC mismatch")
    check(all(r["model"] == "8070" and r["valid"] == "1" and r["xrTime"] == "0" and
              float(r["unitsPerMetre"]) == 1 for r in (command, current)) and
          camera["valid"] == camera["reads"] == camera["writes"] == "1", "invalid seat capture")
    packed = body[HEADER.size-52:HEADER.size]
    check(struct.pack("<13f", *(float(camera[k]) for k in DISPLAY)) == packed,
          "display and camera differ")
    result = dict(frame=frame, qpc=qpc, frequency=hz, source=frame-1, source_qpc=source_qpc,
                  ipd_mm_synthetic=64, vertical_rad=raw[-1], basis="display+manual-camera", target_verified=False,
                  draw_view_verified=False, warp_only=True)
    if view is not None:
        write, read = int(view["writeQpc"]), int(view["readQpc"])
        check(int(view["coreFrame"]) == frame and int(view["qpc"]) == qpc and
              int(view["source"]) == frame-1 and int(view["sourceQpc"]) == source_qpc and
              view["flat"] == "1" and int(view["frequency"]) == hz and
              source_qpc < write < read < qpc, "view interval mismatch")
        check(struct.pack("<13f", *map(float, view["readback"].split(","))) == packed,
              "seat view readback mismatch")
        result.update(write_qpc=write, read_qpc=read, basis="display+manual-camera+seat-views")
    # The command and its readback can have one adjacent binary32 position.
    # Never apply a tolerance to clocks, camera replicas or rotation.
    changes = {}
    for k in FIELDS:
        a, b = bits(command[k]), bits(camera[k])
        if a != b:
            check(view is not None and k in FIELDS[:3] and abs(a-b) == 1 and not changes,
                  "unsupported command readback difference")
            changes[k] = dict(command=f"{a:08x}", readback=f"{b:08x}", ulp=1)
    check(all(math.isfinite(float(command[p+k])) for p in "lr" for k in FIELDS),
          "invalid eye pose")
    result["position_delta"] = changes
    return result


def fixture(folder, body, frame, qpc, source_qpc):
    seat = row(folder/"seat-probe.tsv", "frame", frame-1)
    current = row(folder/"seat-probe.tsv", "frame", frame)
    camera = row(folder/"manual-camera.tsv", "coreFrame", frame)
    views = folder/"seat-views.tsv"
    view = row(views, "coreFrame", frame) if views.exists() else None
    evidence = verify(body, frame, qpc, source_qpc, seat, current, camera, view)
    # WARP compares the synthetic eyes with the original seat command's pair.
    poses = [[camera[k] for k in FIELDS]] + [[seat[p+k] for k in FIELDS] for p in "lr"]
    return evidence, poses
