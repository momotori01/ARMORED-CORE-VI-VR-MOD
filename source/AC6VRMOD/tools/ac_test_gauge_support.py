"""Inspect the command positions only. Never extract colours from the final HUD."""
import argparse
import json
from pathlib import Path
import runpy
import struct
import sys

G = runpy.run_path(str(Path(__file__).with_name("ac_test_gauge_text.py")))
R, require = G["RET"], G["require"]


def evidence(folder):
    info = G["audit"](folder)
    (a, b, c, d) = info["samples"]
    require(not a["changed"] and a["mask"] == R["key"]([]) and b["changed"] and
            b["changed"] == b["alpha"] and b["runs"] == 1, "unknown backdrop")
    require(c["changed"] and c["rgb"] == c["changed"] and not c["alpha"] and
            d["changed"] == d["alpha"] and c["runs"] == 5 and
            all(c[k] == d[k] for k in ("mask", "changed", "box", "runs")), "not a shared five-part mask")
    body = (folder/"display.ac6hud").read_bytes()
    hdr = R["HEADER"].unpack_from(body)
    require((hdr[4], hdr[8]) == (info["frame"], info["qpc"]) and
            len(body) == R["HEADER"].size+8*R["SIZE"], "wrong final HUD stamp")
    surface = memoryview(body)[R["HEADER"].size:].cast("I")
    black, white = surface[:R["SIZE"]], surface[R["SIZE"]:]
    # Work from whole connected components, not a rectangular cut-out.
    # Candidate envelopes veto unrelated pixels after grouping the whole frame.
    ink = {i for i, v in enumerate(black) if v}
    require(0 < len(ink) <= 250000, "dense HUD")
    x, y, u, v = c["box"]
    glyphs = []
    for part in R["components"](ink):
        left, top, right, bottom = R["bounds"](part)
        if x <= left < right <= u and y <= top < bottom <= v:
            glyphs.append((left, right, part))
    glyphs.sort(key=lambda item: item[0])
    require(len(glyphs) == 5 and all(glyphs[j-1][1] < glyphs[j][0] for j in range(1, 5)), "ambiguous components")
    points = set().union(*(item[2] for item in glyphs))
    require(R["summary"](points) == {k: c[k] for k in ("mask", "changed", "box")}, "different final mark")
    left, top, right, bottom = b["box"]
    require(left <= x < u <= right and top <= y < v <= bottom, "outside backdrop")
    final_changes = {i for i, item in enumerate(white)
                     if item != 0xffffffff and left <= i % 1920 < right and top <= i // 1920 < bottom}
    return dict(frame=info["frame"], qpc=info["qpc"], verified_positions=True,
                glyphs=[R["summary"](part) for _, _, part in glyphs],
                text=c, backdrop=b, white_final_count=len(final_changes),
                same_backdrop_mask=R["key"](final_changes) == b["mask"], AP=None,
                values_verified=False, transferable=False, suppress=False), points


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    args = parser.parse_args()
    try:
        report, _ = evidence(args.folder)
        print(json.dumps(report, indent=2))
    except (OSError, ValueError, TypeError, KeyError, IndexError, struct.error) as exc:
        print(json.dumps(dict(verified_positions=False, suppress=False, error=str(exc))))
        sys.exit(2)
