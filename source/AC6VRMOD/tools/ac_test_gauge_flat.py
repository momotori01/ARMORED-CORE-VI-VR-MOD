"""Build a single-frame, offline-only WARP fixture with the unmodified source HUD."""
from array import array
import argparse
import csv
import json
from pathlib import Path
import runpy
import struct
import sys
import tempfile

J = runpy.run_path(str(Path(__file__).with_name("ac_test_gauge_joint.py")))
B, R, require = J["B"], J["R"], J["require"]
PACK = struct.Struct("<8sIqI")


def snapshot(folder):
    return {p.name: (s.st_ino, s.st_size, s.st_mtime_ns)
            for pattern in ("AC6VR.log", "gauge-joint.ac6probe", "display.ac6hud", "hud-*.tsv")
            for p in folder.glob(pattern) for s in [p.stat()]}


def export(folder, target):
    require(folder.resolve() not in target.resolve().parents and target.suffix == ".bin",
            "use a separate offline fixture directory")
    original = snapshot(folder)
    with tempfile.TemporaryDirectory(dir=target.parent) as scratch:
        report = J["audit"](folder, Path(scratch))
        tiles = (Path(scratch)/"instruments.bin").read_bytes()
    info = B["audit"](folder)
    stamp = info["frame"], info["qpc"], info["command_list"]
    require(stamp[:2] == (report["frame"], report["qpc"]) and len(tiles) == 3*640*640*4, "mixed fixture")
    history, _ = J["decode"]((folder/"gauge-joint.ac6probe").read_bytes(), stamp)
    points = array("I", sorted(history))
    require(len(points) == report["moved_on_cpu_copy"] and points.itemsize == 4 and
            sys.byteorder == "little" and stamp[0] and stamp[1] > 0, "unsupported probe")
    display = (folder/"display.ac6hud").read_bytes()
    header = R["HEADER"].unpack_from(display)
    require(stamp[:2] == (header[4], header[8]) and len(display) == R["HEADER"].size + R["SIZE"]*8,
            "stale HUD")
    require(original == snapshot(folder), "capture changed")
    with target.open("xb") as stream:
        stream.write(PACK.pack(b"AC6GQ001", *stamp[:2], len(points)))
        stream.write(tiles)
        stream.write(memoryview(display)[R["HEADER"].size:])
        points.tofile(stream)
    return dict(frame=stamp[0], qpc=stamp[1], support=len(points), live=False, suppress=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("fixture", type=Path, help="new local .bin file outside the recording")
    args = parser.parse_args()
    try:
        print(json.dumps(export(args.folder, args.fixture)))
    except (OSError, ValueError, KeyError, TypeError, IndexError, struct.error, csv.Error) as exc:
        print(json.dumps(dict(suppress=False, live=False, error=str(exc))))
        sys.exit(2)
