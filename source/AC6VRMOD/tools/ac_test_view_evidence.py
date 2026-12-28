"""AC TEST seat HUD only. Compare projection hypotheses, never select a live target or camera."""
import argparse
import csv
import json
import math
from pathlib import Path
import re
import runpy
import struct
import sys

M = runpy.run_path(str(Path(__file__).with_name("ac_test_marker_alignment.py")))
H = M["HUD"]
check, single = M["require"], M["single"]
FIELDS = ("coreFrame qpc frequency intervalId source sourceQpc writeQpc readQpc flat clean "
          "original readback generation ticket submission bindQpc beginQpc endQpc submitQpc ordered mode draw lens").split()


def vector(field, n):
    values = [float(v) for v in field.split(",")]
    check(len(values) == n and all(math.isfinite(x) and abs(x) < 1e7 for x in values), "invalid vector")
    return values


def valid_pose(pose):
    M["optics"](pose)
    r, u, f = M["axes"](pose)
    check(sum(f[i] * (r[i-2]*u[i-1] - r[i-1]*u[i-2]) for i in range(3)) > .998, "reflected pose")


def scene_pixel(draw, lens, point):
    x, y, z = [M["dot"](axis, M["sub"](point, draw[9:])) for axis in M["axes"](draw)]
    check(z > .001, "point behind scene")
    sx, sy, ox, oy = lens
    return [960*(1+ox+sx*x/z), 540*(1-oy-sy*y/z)]


def join(sample, hz, e, view, source, seat, actor):
    """Exactly one receipt per frame. QPC times are CPU events, not GPU completion times."""
    f, q = sample["frame"], sample["qpc"]
    check(list(e) == FIELDS and None not in e.values(), "invalid seat-views columns")
    n = {k: int(v) for k, v in e.items() if k not in ("original", "readback", "draw", "lens")}
    check(all(0 <= v < 2**64 for v in n.values()) and n["intervalId"] > 0 and hz > 0, "invalid stamps")
    check((n["coreFrame"], n["qpc"], n["frequency"], n["source"]) == (f, q, hz, f-1)
          and all(n[k] == int(view[k]) for k in ("coreFrame","qpc","frequency","intervalId","writeQpc","readQpc","clean"))
          and int(view["candidateFrame"]) == f and n["flat"] == int(view["flatValid"]) == 1
          and all(view[k] == "1" for k in ("intervalValid","candidateSameFrame","observedReads","observedWrites","reads","writes"))
          and view["switches"] == "0", "view interval mismatch")
    check(int(source["coreFrame"]) == int(seat["refFrame"]) == f-1 and int(seat["frame"]) == f
          and int(seat["qpc"]) == q and source["valid"] == seat["valid"] == "1"
          and 0 < n["sourceQpc"] == int(source["qpc"]) == int(seat["refQpc"]) <= int(view["beginQpc"]),
          "seat source mismatch")
    w, r = n["writeQpc"], n["readQpc"]
    check(int(view["beginQpc"]) <= w < r < q <= int(view["consumeQpc"]) <= int(view["poseBeginQpc"])
          <= int(view["poseEndQpc"]) and 0 < int(view["writeOrder"]) < int(view["readOrder"])
          and all(view[k[0].lower()+k[1:]] == view["last"+k] for k in ("WriteQpc","ReadQpc","WriteOrder","ReadOrder")),
          "invalid write/read sequence")
    check(n["clean"] in (0, 1) and int(view["unmatchedWrites"]) >= 0 and
          n["clean"] == (int(view["unmatchedWrites"]) == 0)
          and view["order"] == ("write-read" if n["clean"] else "ambiguous"), "conflicting callback counts")
    original, read = vector(e["original"], 13), vector(e["readback"], 13)
    valid_pose(original)
    valid_pose(read)
    check(len(sample["camera"]) == 13 and all(math.isclose(x,y,rel_tol=1e-6,abs_tol=1e-6)
          for x,y in zip(read, sample["camera"])), "HUD readback mismatch")
    held = [] if n["clean"] else ["unmatched-camera-writes"]
    result = dict(original=original, readback=read, clocks=n, held=held)
    if n["mode"] == 0:
        check(not e["draw"] and not e["lens"], "unexpected unverified optics")
        held.append("missing-b8-view")
        return result
    check(n["mode"] in (1,2) and n["ordered"] == 1 and actor and actor["model"] == "8070"
          and actor["lod"] == "full" and actor["valid"] == actor["paired"] == actor["b5Candidate"] == "1"
          and int(actor["qpcFrequency"]) == hz and int(actor["sample"]) == sample["actor"]["sample"]
          and all(0 < n[k] == int(actor[k]) for k in ("coreFrame","generation","ticket","submission","submitQpc")),
          "unpaired scene ticket")
    check(int(view["beginQpc"]) <= n["bindQpc"] <= n["beginQpc"] <= n["endQpc"]
          and int(view["beginQpc"]) <= int(actor["b4BindQpc"]) <= int(actor["b4BeginQpc"])
          <= int(actor["b4EndQpc"]) <= n["beginQpc"] <= n["endQpc"] <= int(actor["b5BeginQpc"])
          <= int(actor["b5EndQpc"]) <= n["submitQpc"] <= q
          and int(view["beginQpc"]) <= int(actor["b5BindQpc"]) <= int(actor["b4BeginQpc"]),
          "out-of-interval scene read")
    if r >= n["beginQpc"]:
        held.append("readback-not-before-scene-read")
    if n["mode"] == 2:
        held.append("camera-relative-b8-hypothesis")
    draw, lens = vector(e["draw"], 12), vector(e["lens"], 4)
    valid_pose(draw+[1])
    check(all(.1 < x < 100 for x in lens[:2]) and all(abs(x)<1 for x in lens[2:]), "invalid lens")
    result.update(draw=draw, lens=lens)
    return result


def distance_stamp(folder, text, t):
    """Bind a rank-111 diagnostic to the seat sample. No label position or target inferred."""
    check(not (folder/"reticle.ac6layer").exists() and not re.search(r"AC TEST HUD (?:pair|group) ",text),
          "conflicting reticle and distance evidence")
    frame,qpc = t["core"],t["qpc"]
    hud = H["HUD"]
    meta, rows = hud["load"](folder/f"hud-passes-{frame}.tsv")
    check(meta["qpc"] == qpc and meta["present"] == 61 and meta["matched"] == 1, "stale HUD commands")
    commands = [row for _,row in hud["ui_writers"](meta,rows)]
    check(len(commands) == 130, "unexpected HUD command count")
    r = commands[110]
    serial = int(r["list"])
    check((r["kind"],r["count"],r["stride0"],r["fmt"]) == ("indexed","24","20","28"),
          "unexpected rank 111")
    proof = dict(rank=111, command_list=serial, stamp_matched=False, label_identified=False)
    path = folder/"distance.ac6probe"
    # The camera comparison does not depend on glyph colour, location or semantics.
    # Only check the association. The separate distance audit owns glyph validation.
    lines = re.findall(r"AC TEST HUD distance ([^\r\n]*)",text)
    if not lines and not path.exists():
        check(text.count(f"AC TEST distance probe core={frame} ") == 1 and
              f"AC TEST distance probe core={frame} list={serial} rank=111 ordinal={r['ordinal']} pso={r['pso']} " in text,
              "missing distance witness")
        return proof
    line = single(lines,"distance log")
    check(line.startswith(f"core={frame} present=61 list={serial} width=1920 height=1080 ") and
          line.endswith(" removed=0"), "distance log mismatch")
    if line.endswith(" saved=0 removed=0") and not path.exists():
        return proof
    header = struct.Struct("<8s7IqQ")
    length = path.stat().st_size
    check(header.size < length <= header.size+4096*12, "invalid distance length")
    with path.open("rb") as f:
        magic,core,slot,command,w,h,rank,count,stamp,mask = header.unpack(f.read(header.size))
        payload = f.read(4096*12+1)
    check((magic,core,slot,command,w,h,rank,stamp)==(b"AC6DST01",frame,61,serial,1920,1080,111,qpc)
          and length==header.size+12*count and len(payload)==12*count
          and f" mask111={mask:016x} changed111={count} " in line
          and line.endswith(" saved=1 removed=0"), "distance receipt mismatch")
    indexes = [i for i,b,a in struct.iter_unpack("<III",payload) if b!=a]
    check(len(indexes)==count and indexes==sorted(set(indexes))
          and H["RET"]["key"](indexes)==f"{mask:016x}", "distance mask mismatch")
    proof["stamp_matched"] = True
    return proof


def inspect_sample(folder):
    text = H["read_log"](folder/"AC6VR.log",folder)
    if not ((folder/"distance.ac6probe").exists() or "AC TEST HUD distance " in text
            or "AC TEST distance probe " in text):
        return M["inspect"](folder)
    # Mode 3 intentionally has no reticle. Keep all common seat, dual and actor checks.
    t = H["timeline"](text)
    H["seat_join"](folder,t)
    cam = H["camera"](folder,t)
    check(text.count("AC TEST display: saved") == 1, "missing or duplicate publication")
    data = H["dual"](folder/"display.ac6hud",t,cam)
    _,_,_,_,core,_,_,_,qpc,hz,*camera = H["RET"]["HEADER"].unpack_from(data)
    proof = distance_stamp(folder,text,t)
    base,skin,actor = M["actors"](folder,core,qpc,hz)
    spine = M["bind_spine"](folder)
    anchors = {}
    for name,transform in (("b4",base),("b5_slot13",skin)):
        basis = M["axes"](transform[3:])
        point = M["add"](transform[:3],M["world"](basis,spine))
        anchors[name] = dict(point=point,basis=basis)
    return dict(session=folder.name,frame=core,qpc=qpc,seat=True,camera=camera,marker=None,
                actor=actor,anchors=anchors,distance=proof)


def compare(sample, receipt, references):
    """Use the two fixed, independent offsets. Never fit an offset on the target frame."""
    check(len(references) == 2 and {ref["session"] for ref in references} == {M["A"], M["B"]}
          and all(not ref["seat"] for ref in references) and sample["seat"], "incorrect references")
    marker = sample["marker"]
    predictions = []
    for ref in references:
        for key, anchor in sample["anchors"].items():
            delta = ref["anchors"][key]["local_delta"]
            point = M["add"](anchor["point"], M["world"](anchor["basis"], delta))
            fixed = ref["marker"]
            pixels = dict(fixed=fixed, original=M["project"](receipt["original"], point)[0],
                          readback=M["project"](receipt["readback"], point)[0])
            if "draw" in receipt:
                pixels["scene"] = scene_pixel(receipt["draw"], receipt["lens"], point)
            errors = None if marker is None else {k: math.dist(marker, v) for k, v in pixels.items()}
            predictions.append(dict(reference=ref["frame"], anchor=key, pixels=pixels, errors_px=errors,
                                    original_to_fixed_px=math.dist(pixels["original"],fixed),
                                    readback_minus_original_px=M["sub"](pixels["readback"],pixels["original"]),
                                    original_to_readback_px=math.dist(pixels["original"],pixels["readback"])))
    check(len(predictions)==4, "incomplete anchors")
    # 1 px is an offline comparison tolerance, not an identification threshold.
    separation = min(p["original_to_fixed_px"] for p in predictions)
    held = receipt["held"].copy()
    if marker is None:
        held.append("distance-mode-no-reticle")
        if not sample["distance"]["stamp_matched"]:
            held.append("no-distance-payload")
        if min(p["original_to_readback_px"] for p in predictions) <= 2:
            held.append("original-vs-readback-overlap")
    if separation <= 2:
        held.append("original-vs-fixed-overlap")
    if not sample["actor"]["owner_known"]:
        held.append("actor-owner-unknown")
    held.append("hud-camera-and-target-unproven")
    return dict(status="held", reasons=held, frame=sample["frame"], qpc=sample["qpc"], marker=marker,
                analysis_only=True, eligible_for_projection=False, receipt=receipt, predictions=predictions,
                distance=sample.get("distance"), consistent_within_1px=None if marker is None else
                                      [k for k in predictions[0]["pixels"] if
                                       all(p["errors_px"][k] <= 1 for p in predictions)])


def analyze(folder):
    sample = inspect_sample(folder)
    check(sample["seat"], "seat sample required")
    f = sample["frame"]
    def rows(file, field="coreFrame", offset=0):
        return [r for r in H["read_rows"](folder/file) if int(r[field]) == f+offset]
    if not (folder/"seat-views.tsv").is_file():
        reasons = ["missing-seat-views"]
        if sample["marker"] is None:
            reasons.append("distance-mode-no-reticle")
        return dict(status="held", reasons=reasons, frame=f, qpc=sample["qpc"],
                    analysis_only=True, eligible_for_projection=False)
    fmt = H["RET"]["HEADER"]
    with (folder/"display.ac6hud").open("rb") as stream:
        header = fmt.unpack(stream.read(fmt.size))
    check(header[4] == f and header[8] == sample["qpc"], "HUD stamp changed")
    scene = [r for r in rows("core-actor-timing.tsv") if r["model"]=="8070"]
    receipt = join(sample, header[9], single(rows("seat-views.tsv"),"views"),
                   single(rows("view-timing.tsv"),"camera clock"),
                   single(rows("manual-camera.tsv",offset=-1),"source"),
                   single(rows("seat-probe.tsv","frame"),"seat"), single(scene,"8070 clock") if scene else None)
    return compare(sample, receipt, [M["inspect"](folder.parent/M[k]) for k in ("A","B")])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("session", type=Path)
    args = parser.parse_args()
    try:
        report = analyze(args.session.resolve())
        print(json.dumps(report,allow_nan=False,indent=2))
        return 0 if "predictions" in report else 2
    except (ValueError,TypeError,OSError,csv.Error,KeyError,IndexError,ArithmeticError,struct.error) as e:
        print(json.dumps(dict(status="held", analysis_only=True,eligible_for_projection=False,reasons=[str(e)])))
        return 2


if __name__ == "__main__":
    sys.exit(main())
