"""Check the rank-111 command in one local AC TEST measurement. No HUD edits.

--survey validates draw signatures only; it never produces a layer.
The measured probe contains sparse black-before and black-after values.
A zero on black does not prove a transparent or exclusive contribution.
"""
import argparse
import csv
import json
import math
from pathlib import Path
import re
import runpy
import struct

RET = runpy.run_path(str(Path(__file__).with_name("ac_test_reticle.py")))
HUD, require = RET["HUD"], RET["require"]
HEADER = struct.Struct("<8s7IqQ")
PAIR = struct.Struct("<III")
SIG = ("69691905:8a2ccd36", "69691905:8a97f865", "bdda7618:69691905")
THIRD = {("4e176b8d","89c826d7","f047c725"), ("00910548","3a06d8b2","f047c725"),
         ("743c0a4b","c8b29e13","d6f029a0")}
FOURTH = {("8867cab7","a7ed6f29","91819477"), ("f7b4d277","6b939809","91819477"),
          ("2c0b8bf7","8cf7f589","91819477")}


def candidate(rows, follow=False):
    require(len(rows) == 130, "wrong number of HUD writes")
    first, text, last = rows[109:112]
    require(first["pso"] == last["pso"] != text["pso"] and int(text["pso"]) > 0, "wrong PSO")
    third, fourth = [], []
    for n, row in enumerate((first, text, last)):
        require(row["list"] == first["list"] and row["rt"] == first["rt"] and
                row["dsv"] == first["dsv"] and int(row["dsv"]) and
                int(row["ordinal"]) == int(first["ordinal"]) + n, "unrelated draws")
        fields = "kind w h fmt rtCount topology stride0 indexSize count instances base firstInstance"
        require([row[k] for k in fields.split()] ==
                f"indexed 1920 1080 28 1 4 {20 if n==1 else 16} 2 {(114,24,102)[n]} 1 0 0".split(),
                "shape")
        require(row["input"] == "SV_Position0@0:0:16;COLOR0@0:8:28;" +
                ("TEXCOORD0@0:12:16" if n == 1 else "COLOR1@0:12:28"), "input")
        require(row["vsCB01"] == ("sm4-5:64:0" if n == 1 else "sm4-5:1536:0")
                and row["psCB01"] == "sm4-5:0:0", "declarations")
        require([row[k] for k in ("depthEnable", "stencilEnable", "rt0WriteMask")] ==
                ["0", "0", "15"], "write mask")
        cb, = [v for v in row["constantChanges"].split(";") if ":b0.0=" in v]
        match = re.fullmatch(r"0:b0\.0=([1-9]\d*)@(\d+):observed:64:0:"+SIG[n]+r":([0-9a-f]{8}):([0-9a-f]{8})", cb)
        require(match and int(match[2]) % 256 == 0, "constant witness")
        third.append(match[3]); fourth.append(match[4])
        if follow:
            require([row[k] for k in RET["CHECKS"][:8]] == list("10000111") and
                    row["observedChecksPass"] == "1" and row["replayAllowed"] == "0", "unsafe history")
    require(tuple(third) in THIRD and tuple(fourth) in FOURTH, "unmatched distance constant tuple")
    slots = HUD["slots"](text)
    rid, shape, root, offset = slots[0, 0]
    require(len(slots) == 4 and rid and shape == (2048, 2048, 61) and root == 2 and offset == 0,
            "atlas mismatch")
    return dict(rank=111, ordinal=int(text["ordinal"]), command_list=int(text["list"]), pso=int(text["pso"]))


def decode(blob, core, qpc, command):
    require(HEADER.size < len(blob) <= HEADER.size+4096*PAIR.size, "probe length")
    magic, frame, present, serial, w, h, rank, count, stamp, mask = HEADER.unpack_from(blob)
    require((magic, frame, present, serial, w, h, rank, stamp) ==
            (b"AC6DST01", core, 61, command["command_list"], 1920, 1080, 111, qpc), "wrong stamp")
    require(len(blob) == HEADER.size+PAIR.size*count, "truncated or extended probe")
    cells = list(PAIR.iter_unpack(memoryview(blob)[HEADER.size:]))
    indexes = [i for i, b, c in cells if b != c]
    require(len(indexes) == count and indexes == sorted(set(indexes)), "probe order or no change")
    require(RET["key"](indexes) == f"{mask:016x}", "mask mismatch")
    return cells


def display_stamp(path):
    # Distance is a different set of HUD draws. Validate the display
    # metadata without classifying the reticle as a centered trainer.
    header = RET["HEADER"]
    require(path.stat().st_size == header.size+8*RET["SIZE"], "incomplete dual HUD")
    with path.open("rb") as stream:
        raw = stream.read(header.size)
    magic,w,h,fmt,core,present,reads,writes,qpc,hz,*camera = header.unpack(raw)
    require((magic,w,h,fmt,present,reads,writes)==(b"AC6DSP01",1920,1080,28,61,1,1)
            and min(core,qpc,hz)>0 and all(map(math.isfinite,camera))
            and .1<camera[-1]<3.14, "invalid distance display header")
    return core,qpc


def audit(folder, survey=False, *, log=None):
    core, qpc = display_stamp(folder/"display.ac6hud")
    meta, rows = HUD["load"](folder/f"hud-passes-{core}.tsv")
    require(meta["qpc"] == qpc and meta["present"] == 61, "stale frame")
    command = candidate([r for _, r in HUD["ui_writers"](meta, rows)])
    if log is None:
        require((folder/"AC6VR.log").stat().st_size <= 32*1024*1024, "oversize log")
        log = (folder/"AC6VR.log").read_text(encoding="utf-8-sig", errors="replace")
    later = RET["follow_up"](folder, log, core, qpc, 97)
    with (folder/f"hud-eligibility-{later}.tsv").open(encoding="ascii", newline="") as f:
        metadata = dict(field.split("=",1) for field in f.readline()[2:].rstrip().split("\t"))
        back = metadata["back"]
        follow = list(csv.DictReader(f, delimiter="\t"))
    for reg in (1, 0):
        item, = [r for r in follow if r["rt"] == back]
        back = str(HUD["source"](item, reg, 28))
    witness = candidate([r for r in follow if r["rt"] == back], True)
    result = dict(frame=core, qpc=qpc, command=command, followup_frame=later, witness=witness,
                  followup_qpc=int(metadata["qpc"]), followup_present=int(metadata["present"]),
                  verified_probe=False, exclusive=False, removed_from_hud=False)
    if survey:
        return result
    path = folder/"distance.ac6probe"
    require(path.stat().st_size <= HEADER.size + 4096*PAIR.size, "oversize probe")
    cells = decode(path.read_bytes(), core, qpc, command)
    summary = RET["summary"]([i for i, _, _ in cells])
    rgb = sum(bool((b^c) & 0xffffff) for _, b, c in cells)
    alpha = sum(bool((b^c) >> 24) for _, b, c in cells)
    proof = (f"mask111={summary['mask']} changed111={len(cells)} rgb111={rgb} alpha111={alpha} "
             f"box111={','.join(map(str, summary['box']))} saved=1 removed=0")
    prefix = f"AC TEST HUD distance core={core} present=61 list={command['command_list']} width=1920 height=1080 "
    require(len(re.findall(re.escape(prefix)+r"[^\r\n]+ "+re.escape(proof)+r"\r?$", log, re.M)) == 1,
            "missing or inconsistent distance witness")
    dual = (folder/"display.ac6hud").read_bytes()
    start = RET["HEADER"].size
    plane = 4*1920*1080
    require(len(dual) == start+2*plane, "bad HUD planes")
    def read(i, offset=0):
        return struct.unpack_from("<I", dual, start+offset+4*i)[0]
    mismatch = sum(c != read(i) for i, _, c in cells)
    before = sum(b != 0 for _, b, _ in cells)
    result.update(verified_probe=True, changes=summary, nonzero_before=before,
                  later_changes=mismatch, alpha_changes=alpha,
                  final_white_changed=sum(read(i, plane) != 0xffffffff for i, _, _ in cells))
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--survey", action="store_true")
    args = parser.parse_args()
    try:
        print(json.dumps(audit(args.folder, args.survey), indent=2))
    except (OSError, TypeError, ValueError, KeyError, IndexError, csv.Error, struct.error) as exc:
        parser.error(str(exc))
