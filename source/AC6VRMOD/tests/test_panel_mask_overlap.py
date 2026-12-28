"""Compare real overlay footprints with same-frame HUD command evidence only.

Usage: python -I -B tests/test_panel_mask_overlap.py coverage.tsv [recording ...]
coverage.tsv is stdout from tests/panel_mask_coverage.cpp. No image or mask output.
"""
import argparse
import json
from pathlib import Path
import runpy

TOOLS = Path(__file__).resolve().parents[1]/"tools"
J = runpy.run_path(str(TOOLS/"ac_test_gauge_joint.py"))
I, R, B, T, require = (J[k] for k in ("I", "R", "B", "T", "require"))
NAMES = ("AP-heading", "AP-bar", "ACS", "EN", "repair-scan", "weapons", "boost")
W, H = 1920, 1080
HEIGHTS = (360,450,576,648,720,1080,1440,2160)


def coverage(path):
    result = {}
    for line in path.read_text(encoding="ascii").splitlines():
        parts = line.split("\t")
        w,h,on,total = map(int,parts[:4])
        require(w*9 == h*16 and h in HEIGHTS and on in (0,1), "format")
        require(len(parts)==4+len(NAMES) and (h,on) not in result, "duplicate/missing region")
        boxes = [tuple(map(int,s.split(","))) for s in parts[4:]]
        area = 0
        for j,(x,y,u,v) in enumerate(boxes):
            require(0 <= x < u <= w and 0 <= y < v <= h, "outside")
            require(all(u <= a or c <= x or v <= b or d <= y for a,b,c,d in boxes[:j]),
                    "overlapping fixed regions")
            area += (u-x)*(v-y)
        require(total == area*on, "unexpected clear")
        result[h,on] = boxes,total
    require(len(result)==2*len(HEIGHTS), "incomplete coverage")
    for h in HEIGHTS:
        require(result[h,0][0]==result[h,1][0], "mismatched input")
    return result


def region_sets(boxes):
    return {name:{y*W+x for y in range(y0,y1) for x in range(x0,x1)}
            for name,(x0,y0,x1,y1) in zip(NAMES,boxes)}


def compare(regions, layers, eligible):
    # A layer can span multiple boxes or occupy previously untouched sites.
    fixed = set.union(*regions.values())
    return dict(command_layers={
        name:dict(points=len(points), per_region={k:len(points & cells) for k,cells in regions.items()},
                  outside_all=len(points-fixed)) for name,points in layers.items()},
        cpu_only_sites=len(eligible), shared=len(fixed & eligible),
        only_fixed=len(fixed-eligible), only_commands=len(eligible-fixed))


def gauge(folder, regions, joint):
    # Never combine gauge-text, gauge-stages or gauge-joint captures from different frames.
    report = (J if joint else I)["audit"](folder)
    b = B["audit"](folder)
    stamp = (b["frame"], b["qpc"], b["command_list"])
    require(stamp[:2]==(report["frame"],report["qpc"]), "mixed gauge receipt")
    blob = (folder/("gauge-joint.ac6probe" if joint else "gauge-stages.ac6probe")).read_bytes()
    if joint:
        history, stages = J["decode"](blob,stamp)
        base = {i:[event for event in chain if event[0]<31]
                for i,chain in history.items() if chain[0][0]<31}
    else:
        history, stages = T["decode"](blob,b)
        base = history
    layers = {k:set(v) for k,v in I["isolate"](base).items()}
    if joint:
        layers["digits"] = set(stages[31]) | set(stages[32])
    require(set.union(*layers.values())==history.keys(), "unexplained command support")
    data = (folder/"display.ac6hud").read_bytes()
    header = R["HEADER"].unpack_from(data)
    require((header[4],header[8])==stamp[:2] and len(data)==R["HEADER"].size+8*W*H, "display stamp")
    pixels = memoryview(data)[R["HEADER"].size:].cast("I")
    later = {i for i,chain in history.items() if chain[-1][2]!=(pixels[i],pixels[W*H+i])}
    require(len(later)==report["later_changes"] and later<=layers["AP"], "unexpected obstruction")
    eligible = layers["EN"] if later else set(history)
    require(len(eligible)==report["moved_on_cpu_copy" if joint else "simulated_source_change"],
            "scope disagrees with offline replay")
    # Inspect all endpoints, without cropping. Unattributed ink is not necessarily an enemy.
    ink = {i for i,(a,b) in enumerate(zip(pixels[:W*H],pixels[W*H:])) if (a,b)!=I["CLEAR"]}
    other = (ink-history.keys()) | later
    lit = {i for i in ink if pixels[i] & 0xffffff}
    fixed = set.union(*regions.values())
    result = compare(regions,layers,eligible)
    require(report["live"] is False and report["suppress"] is False, "expected offline data")
    # What would happen if the seven-box path ran before an isolated replay?
    # Count ink on black separately from white-only attenuation.
    result.update(shared_rgb_on_black=len(eligible & fixed & lit),
                  eligible_rgb_outside_fixed=len((eligible-fixed) & lit),
                  fixed_only_rgb_on_black=len((fixed-eligible) & lit),
                  only_fixed_in_ap_en=len((set.union(*(regions[k] for k in ("AP-heading","AP-bar","EN")))-eligible) & ink),
                  later_in_fixed_rgb=len(later & fixed & lit),
                  kind="joint" if joint else "bands",frame=stamp[0], qpc=stamp[1],
                  later=len(later), later_in_fixed=len(fixed & later),
                  retained_ink_by_region={k:len(v & other) for k,v in regions.items()},
                  fixed_only_with_ink=len((fixed-eligible)&ink),
                  eligible_outside_fixed_with_ink=len((eligible-fixed)&ink),
                  unchanged_in_cpu_replay=len(other), confirmed_for_live_transfer=False)
    require(not (other & eligible), "offline replay would erase unidentified ink")
    # Deliberately replay over an already populated endpoint, then over
    # the predecessor. Only count errors above the one-code replay tolerance.
    if joint:
        replay, _ = J["merge"](base,I["isolate"](base),J["digits"](stages))
    else:
        replay = {"EN": I["isolate"](base)["EN"]}
    over, error = I["L"]["over"], I["L"]["error"]
    duplicate = [0,0]
    for i in eligible:
        for endpoint, value in enumerate(history[i][-1][2]):
            original, repeated = history[i][0][1][endpoint], value
            for part in replay.values():
                if i in part:
                    original = over(part[i],original)
                    repeated = over(part[i],repeated)
            require(error(original,value)<=1, "single replay mismatch")
            duplicate[endpoint] += int(error(repeated,value)>1)
    result.update(duplicate_endpoint_errors=duplicate,
                  outside_fixed_changed_black=sum(pixels[i]!=0 for i in eligible-fixed))
    if joint:
        # Tamper only with an in-memory copy. Simulate unknown ink under the
        # first command, then a later marker over EN. Both must block replay.
        def reject(call):
            try:
                call()
            except ValueError:
                return
            raise AssertionError("foreign contribution accepted")
        bad = bytearray(blob)
        first = list(J["EVENT"].unpack_from(bad,J["HEADER"].size))
        first[2] ^= 1
        J["EVENT"].pack_into(bad,J["HEADER"].size,*first)
        reject(lambda: J["decode"](bad,stamp))
        reject(lambda: J["decode"](blob,(stamp[0],stamp[1]+1,stamp[2])))
        site = min(layers["EN"] & regions["EN"])
        def obstruct(i):
            return pixels[i] ^ int(i == site), pixels[W*H+i]
        reject(lambda: I["replay"](history,replay,obstruct))
        result["negative_checks"] = ["unknown_before","stale_clock","unknown_over_EN"]
    return result


def marker(folder, regions):
    # These are independent negative controls, never a spatial join across sessions.
    if (folder/"reticle.ac6layer").is_file():
        tool = runpy.run_path(str(TOOLS/"ac_test_reticle_layer.py"))
        layer,report = tool["inspect_session"](folder)
        require(report["verified"], "unverified reticle")
        kind,frame,points = "reticle",layer.frame,{i for i,_ in layer.pixels}
    elif (folder/"distance-110-white.ac6probe").is_file():
        tool = runpy.run_path(str(TOOLS/"ac_test_distance_dual.py"))
        report,vertices = tool["audit"](folder)
        require(report["warp_ready"], "unverified distance")
        kind,frame,points = "distance",report["frame"],set(vertices)
    else:
        raise ValueError("unsupported recording")
    return dict(kind=kind,frame=frame,points=len(points),
                fixed_hits={k:len(v & points) for k,v in regions.items()})


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("coverage",type=Path)
    p.add_argument("folders",type=Path,nargs="*")
    args = p.parse_args()
    modes = coverage(args.coverage)
    regions = region_sets(modes[1080,1][0])
    require(sum(map(len,regions.values())) == modes[1080,1][1], "bad projection")
    # A sentinel in each region is necessarily lost to full rectangular clearing.
    sites = {k:min(v) for k,v in regions.items()}
    require(len(set(sites.values()))==7, "ambiguous sentinel")
    checks = {}
    for folder in args.folders:
        require(folder.is_dir() and folder.name not in checks, "missing or ambiguous recording")
        if (folder/"gauge-joint.ac6probe").is_file():
            report = gauge(folder,regions,True)
        elif (folder/"gauge-stages.ac6probe").is_file():
            report = gauge(folder,regions,False)
        else:
            report = marker(folder,regions)
        checks[folder.name] = report
    print(json.dumps(dict(clear_sites_by_height={h:count for (h,on),(_,count) in modes.items() if on},
                          synthetic_sites_at_risk=sites, recordings=checks,
                          diagnostic_only=True), indent=2))


if __name__ == "__main__":
    main()
