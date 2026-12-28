"""AC TEST #31/32 command diagnostics. Never infer AP, ACS, EN or damage."""
import argparse
import csv
import json
from pathlib import Path
import re
import runpy
import sys

D = runpy.run_path(str(Path(__file__).with_name("ac_test_distance_probe.py")))
HUD, RET, require = D["HUD"], D["RET"], D["require"]
RECEIPT = re.compile(
    r"AC TEST gauge candidate core=(\d+) qpc=(\d+) present=61 list=(\d+) "
    r"rank=(31|32) white=([01]) mask=([0-9a-f]{16}) changed=(\d+) rgb=(\d+) alpha=(\d+) "
    r"box=(\d+),(\d+),(\d+),(\d+) runs=(\d+) value=unknown removed=0\r?$", re.M)


def gauge_profile(group):
    require(len(group) in (112, 130) and len({r["list"] for r in group}) == 1, "incomplete command list")
    if len(group) == 130:
        return
    shapes = "B30x4 C60 D6 P87! B2760 D6 P87! B360 T6 T6 B108 D6 T6 T6 D6 D6 T6 T6 D6".split()
    anchor = group[30]
    for rank, (r, shape) in enumerate(zip(group[93:], shapes), 94):
        require(HUD["shape"](r) == shape and int(r["ordinal"]) == int(anchor["ordinal"])+rank-31
                and r["rt"] == anchor["rt"] and r["dsv"] == anchor["dsv"]
                and r["psoDepthWrite"] == r["depthEnable"] == r["base"] == r["firstInstance"] == r["vb1"] == "0"
                and int(r["stencilEnable"]) == int(96 <= rank <= 101)
                and int(r["rt0WriteMask"]) == (0 if rank in (96, 97, 99, 100) else 15), "unknown 112-command tail")
        if rank > 95:
            continue
        (cb,) = [s for s in r["constantChanges"].split(";") if ":b0.0=" in s]
        suffix = ("50688:observed:64:0:69691905:8f225226:1554e33f:89774e0d" if rank == 94 else
                  "51712:observed:64:0:431f7594:59c5a208:c7eb2cf1:03eb17f5")
        require(r["vsCB01"] == "sm4-5:1536:0" and re.fullmatch(r"0:b0\.0=[1-9]\d*@" + suffix, cb),
                "unknown solo transform")


def gauge_follow_up(folder, log, frame, qpc, writes):
    if writes == 130:
        # Keep the previous full follow-up checks, including reticle eligibility.
        later = RET["follow_up"](folder, log, frame, qpc, 97)
        observed, group = RET["eligibility_group"](folder, log, frame, qpc)
        require(observed == later, "unstable eligibility")
    else:
        later, group = RET["eligibility_group"](folder, log, frame, qpc)
    require(len(group) == writes, "HUD profile changed during capture")
    return later, group


def candidates(group, follow=False):
    gauge_profile(group)
    a, b, end = group[30:33]
    require(a["pso"] == b["pso"] != end["pso"], "wrong text pair")
    buffers = set()
    for i, row in enumerate((a, b, end)):
        require(row["rt"] == a["rt"] and row["dsv"] == a["dsv"] and
                int(row["ordinal"]) == int(a["ordinal"])+i, "noncontiguous commands")
        require(HUD["shape"](row) == ("T30" if i < 2 else "B312") and
                row["base"] == row["firstInstance"] == row["vb1"] == row["cbLimit"] == "0",
                "unexpected geometry")
        require(row["vsCB01"] == ("sm4-5:64:0" if i < 2 else "sm4-5:1536:0") and
                row["psCB01"] == "sm4-5:0:0" and row["rt0WriteMask"] == "15" and
                row["psoDepthWrite"] == row["depthEnable"] == row["stencilEnable"] == "0", "state")
        HUD["texture_key"](row)
        atlas, size, _, _ = HUD["slots"](row)[0, 0]
        if i < 2:
            require(size == (2048, 2048, 61) and atlas == HUD["slots"](a)[0, 0][0], "font atlas")
        else:
            require(size == (128, 160, 28), "closing texture")
        (cb,) = [v for v in row["constantChanges"].split(";") if ":b0.0=" in v]
        sig = "09f95e25:3eb0a35d:40c1b7d2" if i < 2 else r"1be9ece7:[0-9a-f]{8}:[0-9a-f]{8}"
        match = re.fullmatch(rf"0:b0\.0=([1-9]\d*)@{16384+i*512}:observed:64:0:69691905:" + sig, cb)
        require(match, "unexpected transform or offset")
        buffers.add(match[1])
        if follow:
            require([row[k] for k in RET["CHECKS"][:10]] == list("1000011110"), "unsafe history")
    require(len(buffers) == 1, "different constant buffers")
    return dict(command_list=int(a["list"]), first_ordinal=int(a["ordinal"]),
                geometry=a["geometry"], candidates=[31, 32])


def measurements(text, frame, qpc, command):
    entries = {}
    require(text.count("AC TEST gauge candidate ") == 4, "missing or extra receipts")
    for match in RECEIPT.findall(text):
        core, stamp, serial, rank, white = map(int, match[:5])
        changed, rgb, alpha, x, y, right, bottom, runs = map(int, match[6:])
        key = rank, white
        require((core, stamp, serial) == (frame, qpc, command) and key not in entries,
                "mixed or repeated receipt")
        require(max(rgb, alpha) <= changed <= rgb+alpha and 0 <= runs <= 960, "impossible counts")
        if changed:
            require(0 <= x < right <= 1920 and 0 <= y < bottom <= 1080 and
                    changed <= (right-x)*(bottom-y) and runs, "bad change extent")
        else:
            require((x, y, right, bottom) == (0, 0, 0, 0), "extent without pixels")
        entries[key] = dict(rank=rank, white=bool(white), mask=match[5], changed=changed,
                            rgb=rgb, alpha=alpha, box=(x, y, right, bottom), runs=runs)
    require(len(entries) == 4, "missing measurements")
    for rank in (31, 32):
        black, white = entries[rank, 0], entries[rank, 1]
        require(black["runs"] == white["runs"] <= black["changed"]+white["changed"],
                "inconsistent column union")
    return [entries[k] for k in sorted(entries)]


def audit(folder, survey=False):
    frame, qpc = D["display_stamp"](folder/"display.ac6hud")
    meta, rows = HUD["load"](folder/f"hud-passes-{frame}.tsv")
    require(meta["qpc"] == qpc and meta["present"] == 61, "stale commands")
    group = [r for _, r in HUD["ui_writers"](meta, rows)]
    cmd = candidates(group)
    result = dict(frame=frame, qpc=qpc, writes=len(group), **cmd, measured=False, AP=None, ACS=None, EN=None,
                  suppression=False, damage_event=False)
    if survey:
        return result
    path = folder/"AC6VR.log"
    require(path.stat().st_size <= 32*1024*1024, "oversize log")
    log = path.read_text(encoding="utf-8-sig", errors="replace")
    later, follow = gauge_follow_up(folder, log, frame, qpc, len(group))
    witness = candidates(follow, True)
    samples = measurements(log, frame, qpc, cmd["command_list"])
    result.update(measured=True, followup_frame=later, witness=witness, samples=samples)
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--survey", action="store_true", help="Check command shapes only")
    args = parser.parse_args()
    try:
        print(json.dumps(audit(args.folder, args.survey), indent=2))
    except (OSError, ValueError, TypeError, KeyError, IndexError, csv.Error) as exc:
        print(json.dumps(dict(measured=False, suppression=False, error=str(exc))))
        sys.exit(2)
