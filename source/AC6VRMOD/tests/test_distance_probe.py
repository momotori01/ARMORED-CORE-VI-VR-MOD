"""Offline read-only checks. Takes an existing survey capture, simulates no player input."""
from pathlib import Path
import runpy
import sys
import struct
from tempfile import TemporaryDirectory
from shutil import copyfile

api = runpy.run_path(str(Path(__file__).resolve().parents[1]/"tools"/"ac_test_distance_probe.py"))
audit, header, pair = (api[k] for k in ("audit", "HEADER", "PAIR"))
require, ret = api["require"], api["RET"]


def rejects(f):
    try:
        f()
    except (ValueError, OSError):
        return
    raise ValueError("accepted invalid recording")


def run(folder):
    survey = audit(folder, True)
    require(not survey["verified_probe"] and not survey["removed_from_hud"], "survey should be advisory")
    core, qpc = survey["frame"], survey["qpc"]
    command = survey["command"]
    serial = command["command_list"]
    # Manually defined pixels on a private stand-in, no HUD texture extraction.
    cells = [(10, 42, 10), (12, 0, 0xff00ffaa), (1930, 0, 0xff9010ac)]
    mask = ret["key"]([i for i, _, _ in cells])
    wire = header.pack(b"AC6DST01", core, 61, serial, 1920, 1080, 111, len(cells), qpc, int(mask,16))
    payload = b"".join(pair.pack(*r) for r in cells)
    parse = lambda blob: api["decode"](blob, core, qpc, command)
    require(parse(wire+payload) == cells, "valid diagnostic")
    for bad in (wire+payload[:-1], wire+payload+b"x", wire+payload[12:]+payload[:12],
                wire+pair.pack(10,10,10)+payload[12:],wire+payload[:12]*3):
        rejects(lambda:parse(bad))
    for off in (0,8,12,16,20,24,28,32,36,44):
        b = bytearray(wire+payload)
        b[off] ^= 1
        rejects(lambda:parse(b))
    with TemporaryDirectory() as tmp:
        local = Path(tmp)
        for name in ("display.ac6hud",f"hud-passes-{core}.tsv",f"hud-eligibility-{survey['followup_frame']}.tsv","AC6VR.log"):
            copyfile(folder/name, local/name)
        probe = local/"distance.ac6probe"
        if probe.exists():
            raise ValueError("unexpected fixture collision")
        probe.write_bytes(wire+payload)
        log = local/"AC6VR.log"
        with log.open("a",encoding="ascii") as stream:
            stream.write(f"\nAC TEST HUD distance core={core} present=61 list={serial} width=1920 height=1080 "
                         f"mask110=control mask111={mask} changed111=3 rgb111=3 alpha111=2 "
                         "box111=10,0,13,2 saved=1 removed=0\n")
        report = audit(local)
        require(report["verified_probe"] and report["nonzero_before"]==1 and
                report["later_changes"]==3 and not report["exclusive"] and
                not report["removed_from_hud"], "bad overlay evidence")
        with log.open("a",encoding="ascii") as stream:
            stream.write(log.read_text(encoding="utf-8").splitlines()[-1]+"\n")
        rejects(lambda:audit(local))
    print("PASS survey, diagnostic wire format, 15 bad packets, partial underlay, final disagreement and duplicate log")


if __name__ == "__main__":
    run(Path(sys.argv[1]))
