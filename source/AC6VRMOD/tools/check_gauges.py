"""Check cockpit.cpp HUD crops and LCD placement without rendering or local assets."""
import argparse
from itertools import combinations
from pathlib import Path
import re

SOURCE = Path(__file__).resolve().parents[1] / "src" / "cockpit.cpp"
HUD = (1916, 1080)
LEGEND = 107
EPS = 1e-6

# LCD UV and HUD pixels after removing the UI.jpg legend. L,T,R,B, +V down.
REFERENCE = {
    "AP":          ((.245, .035, .755, .222), (115, 846, 489, 885)),
    "AP bar":      ((.118, .240, .882, .317), (121, 888, 482, 904)),
    "ACS":         ((.145, .360, .956, .452), (742, 890, 1179, 908)),
    "EN":          ((.145, .496, .956, .592), (654, 910, 1268, 938)),
    "repair/scan": ((.022, .625, .296, .823), (115, 917, 486, 1003)),
    "weapons":     ((.477, .625, .978, .979), (1498, 907, 1806, 1016)),
    "boost":       ((.306, .676, .457, .772), (1292, 904, 1463, 932)),
    "objective":   ((.042, .837, .437, .981), (42, 150, 390, 212)),
}

NUMBER = r"([+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][+-]?\d+)?)[fF]?"
RECT = r"float4\(" + ",".join([NUMBER]*4) + r"\)"
CALL = re.compile(r"\bsection\(uv," + RECT + "," + RECT + r"\)")


def check_mapping(source):
    # Keep the reference pixels and the first/last texel centres in sync.
    code = re.sub(r"//[^\n]*|/\*.*?\*/", "", source, flags=re.S)
    compact = re.sub(r"\s+", "", code)
    mapping = (
        "float3section(float2uv,float4dest,float4bounds){"
        "float2at=(uv-dest.xy)/(dest.zw-dest.xy);"
        "if(any(at<0)||any(at>1))return0;"
        "if(bounds.y==907&&nativeGaugeGrid()){floatd=at.y-.5;"
        "at.y=.5+sign(d)*(min(abs(d)/.03,1.)*13.+max(abs(d)-.03,0.)*(41./.47))/108.;}"
        "if(bounds.y==917&&nativeGaugeGrid()){floaty=at.y;if(at.x<.39){"
        "at.y=(y<.045?y*(10./.045):y<.955?10.+(y-.045)*(67./.91):77.+(y-.955)*(8./.045))/85.;"
        "}else{at.y=(y<.550?y*(34./.550):y<.605?34.+(y-.550)*(19./.055):"
        "y<.974?53.+(y-.605)*(24./.369):77.+(y-.974)*(8./.026))/85.;}}"
        "if(bounds.y==150){uintw,h;instruments.GetDimensions(w,h);"
        "if((h==1080u&&(w==1916u||w==1920u))||nativeGaugeGrid()){floatd=at.y-.5;"
        "at.y=.5+sign(d)*(min(abs(d)/.415,1.)*17.5+max(abs(d)-.415,0.)*(13./.085))/61.;}}"
        "boolgauge=bounds.y==846||bounds.y==888||bounds.y==890||bounds.y==910;"
        "floatgrid=gauge&&nativeGaugeGrid()?1920.:1916.;"
        "float2src=lerp(bounds.xy+.5,bounds.zw-.5,at)/float2(grid,1080);"
        "float4stage=gaugeStage();"
        # Four looks round the same place, within the crop: evenly to all sides, none further than half of what the point covers.
        "uintw,h;"
        "instruments.GetDimensions(w,h);"
        "constfloat2at_=stage.xy+src*stage.zw,size=float2(w,h);"
        "float2x=ddx(at_),y=ddy(at_);"
        "constfloat2wide=max(float2(length(x*size),length(y*size)),1e-4);"
        "x*=min(max(wide.x-1,0),3)/wide.x;y*=min(max(wide.y-1,0),3)/wide.y;"
        "constfloat2low_=stage.xy+(bounds.xy+.5)/float2(grid,1080)*stage.zw,high_=stage.xy+(bounds.zw-.5)/float2(grid,1080)*stage.zw;"
        "float3sum=0;"
        "[unroll]for(inti=0;i<4;++i){"
        "constfloat2to=i==0?float2(.125,.375):i==1?float2(-.375,.125):i==2?float2(.375,-.125):float2(-.125,-.375);"
        "float3c=instruments.SampleLevel(surface,clamp(at_+x*to.x+y*to.y,low_,high_),0).rgb;"
    )
    # The 1920x1080 of the HUD in a picture of any shape (hud_stage.hpp): the whole picture when that is 16:9.
    if ("float4gaugeStage(){uintw,h;instruments.GetDimensions(w,h);returnhudStage(w,h);}"
            "boolnativeGaugeGrid(){uintw,h;instruments.GetDimensions(w,h);float4stage=hudStage(w,h);"
            "returnall(abs(float2(w,h)*stage.zw-float2(1920,1080))<.5);}" not in compact or
            "std::stringhead=hudStageShader;" not in compact):
        raise ValueError("unexpected stage of the gauges")
    if (
            "floatacsStep=nativeGaugeGrid()?.0811*(419./436.):.0811;" not in compact or
            "outer=float2(210.5,5.5)*texel;" not in compact or
            "floatenStep=nativeGaugeGrid()?.0811*(592./613.):.0811;" not in compact):
        raise ValueError("unexpected native gauge size or EN ticks")
    if mapping not in compact or "v.uv=st.xy;" not in compact or "gauges(v.uv)" not in compact:
        raise ValueError("unexpected LCD axes, clipping or HUD texel mapping")


def check_stage(source):
    compact = re.sub(r"\s+", "", source)
    if ("float4hudStage(floatw,floath){floatoff=w*9-h*16;"
            "float2size=off>h*.125?float2(h*16/(w*9),1):off<-h*.125?float2(1,w*9/(h*16)):float2(1,1);"
            "returnfloat4(.5-.5*size,size);}" not in compact):
        raise ValueError("unexpected hudStage()")

    def stage(w, h):   # the same formula
        off = w*9 - h*16
        size = (h*16/(w*9), 1) if off > h*.125 else (1, w*9/(h*16)) if off < -h*.125 else (1, 1)
        return (.5-.5*size[0], .5-.5*size[1], *size)

    for w, h in (HUD, (1920, 1080), (2560, 1440)):
        if stage(w, h) != (0, 0, 1, 1):
            raise ValueError(f"the gauges of a {w}x{h} picture are not where they were")
    for w, h in ((1920, 1200), (2560, 1080)):
        x, y, a, b = stage(w, h)
        if abs(a*w*9 - b*h*16) > 1e-6 or min(x, y) != 0 or abs(2*x+a-1) > 1e-9 or abs(2*y+b-1) > 1e-9:
            raise ValueError(f"no 16:9 stage in the middle of a {w}x{h} picture")


def parse(source):
    code = re.sub(r"//[^\n]*|/\*.*?\*/", "", source, flags=re.S)
    signature = re.search(r"\bfloat3\s+gauges\s*\(\s*float2\s+uv\s*\)\s*\{", code)
    if not signature:
        raise ValueError("missing gauges(float2 uv)")
    depth = 1
    for brace in re.finditer(r"[{}]", code[signature.end():]):
        depth += 1 if brace[0] == "{" else -1
        if not depth:
            break
    else:
        raise ValueError("unterminated gauges()")
    body = code[signature.end():signature.end()+brace.start()]
    # Keep token boundaries so 'return section(...)' also matches.
    expected = len(REFERENCE)
    total = len(re.findall(r"\bsection\s*\(", body))
    calls = CALL.findall(re.sub(r"\s*([(),])\s*", r"\1", body))
    if total != expected or len(calls) != expected:
        raise ValueError(f"expected {expected} section calls, found {total}, parsed {len(calls)}")
    return [(tuple(map(float, row[:4])), tuple(map(float, row[4:]))) for row in calls]


def check_rects(label, rectangles, size, gap):
    for name, (left, top, right, bottom) in rectangles:
        if not (0 <= left < right <= size[0] and 0 <= top < bottom <= size[1]):
            raise ValueError(f"{label} {name}: flipped, empty or outside {size}")
    for (a, p), (b, q) in combinations(rectangles, 2):
        dx = max(p[0], q[0]) - min(p[2], q[2])
        dy = max(p[1], q[1]) - min(p[3], q[3])
        if max(dx, dy) < gap - EPS:
            issue = "overlap" if max(dx, dy) < 0 else "insufficient gap"
            raise ValueError(f"{label} {issue}: {a} and {b}")


def check_frame(name, rect):
    # Conservative symmetric envelope of AC6CAB03 MainDisplay (part 6).
    # Its widest usable inset for a rectangle is at the top two corners.
    left, top, right, bottom = rect
    slope = min(1., max(0., (top - .0023) / (.254 - .0023)))
    inset = .2212 + (.0057 - .2212) * slope
    if min(top - .0023, .999 - bottom, left - inset, 1 - inset - right) < .015 - EPS:
        raise ValueError(f"{name} violates LCD trapezoid margin at {rect}")


def check_priority(panels):
    # Compare magnification per source pixel, not total area: bars are thin.
    def scale(name):
        x, y, r, b = panels[name]
        l0, t0, r0, b0 = REFERENCE[name][1]
        return (r-x)/(r0-l0-1), (b-y)/(b0-t0-1)

    objective = panels["objective"]
    if objective[1] < .75 or objective[1] <= panels["boost"][3]:
        raise ValueError("objective must be below boost in the bottom quarter")
    for name in ("AP", "AP bar", "ACS", "EN"):
        if panels[name][3] > .60 or any(a <= b for a, b in zip(scale(name), scale("objective"))):
            raise ValueError(f"{name} must be above and enlarged relative to objective")
    l,t,r,b = panels["weapons"]
    if t < .62 or r-l < .49 or b-t < .34 or t >= objective[1]:
        raise ValueError("weapon rows need clearance below EN and room for both reserves")
    if (panels["repair/scan"][3]-panels["repair/scan"][1])*.55/34 < .271/85:
        raise ValueError("repair count smaller than the original native scale")
    if (objective[3]-objective[1])*.83/35 < .208/61:
        raise ValueError("objective line smaller than the original native scale")


def check(calls):
    if len(calls) != len(REFERENCE):
        raise ValueError(f"expected {len(REFERENCE)} sections")
    names = {src: name for name, (_, src) in REFERENCE.items()}
    crops = [(names.get(src, str(src)), src) for _, src in calls]
    check_rects("HUD", crops, HUD, 2)
    panels = {}
    for dst, src in calls:
        if src not in names:
            raise ValueError(f"unexpected HUD crop {src} (check {LEGEND} px legend)")
        panels[names[src]] = dst
    check_rects("LCD", list(panels.items()), (1, 1), .010)
    for name, rect in panels.items():
        check_frame(name, rect)
    check_priority(panels)
    for name, rect in panels.items():
        expected = REFERENCE[name][0]
        if any(abs(a-b) > EPS for a, b in zip(rect, expected)):
            raise ValueError(f"{name} LCD UV {rect}, expected {expected}")
    return panels


def check_mission_guard(source, rects):
    # The reference line remains visible in the fitting tool only. It has
    # no exclusive pixels in a game capture and cannot be cleared from it.
    code = re.sub(r"//[^\n]*|/\*.*?\*/", "", source, flags=re.S)
    compact = re.sub(r"\s+", "", code)
    if "if(rightAxis.w>1.5)data+=section(uv,float4(.042,.837,.437,.981)," not in compact:
        raise ValueError("unverified mission text could reach the live LCD")
    if sorted(rects) != sorted(bounds for name, (_, bounds) in REFERENCE.items() if name != "objective"):
        raise ValueError("only ordinary instruments may clear the XR quad")


def self_test():
    # Exercise the new call syntax independently of the current shader file.
    def literal(rect):
        return "float4(" + ",".join(map(str, rect)) + ")"

    lines = [f"data += section(uv, {literal(dst)}, {literal(src)});"
             for dst, src in reversed(list(REFERENCE.values()))]

    def fixture(rows):
        return "float3 gauges(float2 uv){\n// section(ignored)\n" + "\n".join(rows) + "\n}"

    check(parse(fixture(lines)))
    ap, crop = REFERENCE["AP"]
    objective = REFERENCE["objective"][1]
    cases = [
        ("flipped", "AP", ap, (489, 846, 115, 885)),
        ("outside", "AP", ap, (-1, 846, 489, 885)),
        ("HUD overlap", "AP", ap, REFERENCE["AP bar"][1]),
        ("HUD insufficient gap", "AP", ap, (115, 846, 489, 887)),
        ("unexpected HUD crop", "objective", REFERENCE["objective"][0],
         (42, 136 + LEGEND, 390, 225 + LEGEND)),
        ("flipped", "AP", (.245, .222, .755, .035), crop),
        ("outside", "AP", (.245, .035, 1.01, .222), crop),
        ("LCD overlap", "AP", REFERENCE["AP bar"][0], crop),
        ("LCD insufficient gap", "AP", (.245, .035, .755, .235), crop),
        ("trapezoid", "AP", (.190, .035, .755, .222), crop),
        ("trapezoid", "AP", (.245, .035, .810, .222), crop),
        ("enlarged", "AP", (.34, .035, .66, .222), crop),
        ("bottom quarter", "objective", (.309, .624, .454, .663), objective),
        ("repair count", "repair/scan", (.022, .625, .296, .805), REFERENCE["repair/scan"][1]),
        ("objective line", "objective", (.065, .854, .410, .977), objective),
        ("weapon rows", "weapons", (.694, .688, .978, .959), REFERENCE["weapons"][1]),
        ("LCD UV", "AP", (.246, .035, .755, .222), crop),
    ]
    for error, name, dst, src in cases:
        try:
            check(list({**REFERENCE, name: (dst, src)}.values()))
        except ValueError as exc:
            if error in str(exc):
                continue
            raise
        raise AssertionError(f"missed regression: {error}")
    for rows in (lines[1:], lines + lines[:1], [lines[0].replace("uv,", "uv.yx,"), *lines[1:]]):
        try:
            parse(fixture(rows))
        except ValueError:
            continue
        raise AssertionError("missed missing, duplicate or malformed section")
    print(f"gauges self-test OK ({len(cases)+3} negative cases)")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    try:
        if args.self_test:
            self_test()
        source = SOURCE.read_text(encoding="utf-8")
        panels = check(parse(source))
        check_mapping(source)
        check_stage((SOURCE.parent / "hud_stage.hpp").read_text(encoding="utf-8"))
        mask = (SOURCE.parent / "panel_mask.hpp").read_text(encoding="utf-8")
        rects = [tuple(map(int, r)) for r in re.findall(r"\{(\d+),(\d+),(\d+),(\d+)\}", mask)]
        if ("k<4&&w==1920&&h==1080" not in re.sub(r"\s+", "", mask)
                or rects[:4] != [bounds for _, bounds in list(REFERENCE.values())[:4]]):
            raise ValueError("native gauge mask order or resolution mismatch")
        check_mission_guard(source, rects)
        if args.self_test:
            for bad, masks in ((source.replace("rightAxis.w>1.5", "rightAxis.w>.5"), rects),
                               (source, [*rects, REFERENCE["objective"][1]])):
                try:
                    check_mission_guard(bad, masks)
                except ValueError:
                    continue
                raise AssertionError("missed live objective duplication or removal")
            print("mission guard OK (2 negative cases)")
        for name, dst in panels.items():
            src = REFERENCE[name][1]
            uv = tuple(round(p / dim, 6) for p, dim in zip(src, HUD * 2))
            note = " (reference only)" if name == "objective" else ""
            print(f"{name:12} HUD {uv} -> LCD {dst}{note}")
        print(f"gauges OK ({len(panels)} sections)")
    except (OSError, ValueError) as exc:
        raise SystemExit(f"gauges FAIL: {exc}")
