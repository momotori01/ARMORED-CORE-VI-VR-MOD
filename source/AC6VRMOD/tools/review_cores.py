"""Local orthographic core fit review. Mesh sections pass through the seated eye."""
import argparse
import json
import os
from pathlib import Path
import struct
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from read_core import read_core
from fit_cores import STOCK

AXES = np.array([-1., 1., -1.])
SEAT_EYE = np.array([0., 1.05, -.28])
BG, GRID, RULE = "#091119", "#16242f", "#293f50"
TEXT, MUTED, CUT, CAB = "#f0f6fb", "#9fb6c6", "#aec9dc", "#57e4de"
SEAT, EYE, HEAD, ARM = "#f6b665", "#fff79c", "#ff8493", "#c49cff"
AA = 2
W, H, TOP = 1600, 478, 162
SIDE, FRONT = (208, 986), (986, W-28)


def cockpit():
    with (ROOT / "offline/addons/cockpit.ac6mesh").open("rb") as stream:
        tag, count = struct.unpack("<8sI", stream.read(12))
        if tag != b"AC6CAB03" or count % 3:
            raise ValueError("Expected AC6CAB03 triangle stream")
        data = np.fromfile(stream, "<f4", count=count*9).reshape(-1, 3, 9)
    faces = data[:, :, :3].astype(float)
    part = data[:, 0, 8].astype(int)
    # Match the six-degree neutral lever pose and the open footwell in cockpit.cpp.
    moving = np.isin(part, (1, 3, 12, 13, 14, 15))
    c, s = np.cos(np.pi/30), np.sin(np.pi/30)
    pivot = [.499, .155]
    faces[moving, :, 1:] = (faces[moving, :, 1:]-pivot) @ [[c, s], [-s, c]] + pivot
    x, y, z = faces.mean(1).T
    x = abs(x)
    rail = ((x>.134) & (x<.162)) | ((x>.219) & (x<.246))
    pedal = (part==0) & (x>.109) & (x<.274) & (y>.018) & (y<.28) & (z<.916) & ((z>.70) | (rail & (z>.30)))
    deck = (part==0) & (y>.45) & (y<.62) & (x>.28) & (x<.59) & (abs(z)<.47)
    # Cull the console's hidden skirt below the deck by triangle centre.
    controls = np.isin(part, (5, 6, 7)) & (y>.29) & (z<.915)
    return [(faces[select]-SEAT_EYE, colour) for select, colour in (
        (deck | controls, "#339eab"), (part==2, SEAT),
        (moving | pedal, "#78f6e8"))]


def monitor():
    # Conservative outer envelope for fitting. The curved monitor and
    # the inward bow of its front surface stay inside these planes.
    cheek = (.6029-.4647)/(.7371+.1263)
    corners = []
    for y in (-.035, 1.385, 1.62):
        inset = max(0, y-1.385)
        front = .7371 + .27*(.4894-y) - inset
        for z in (-.89+inset, -.1263, front):
            width = .6029 - inset - cheek*max(0, z+.1263)
            corners.extend([(-width, y, z), (width, y, z)])
    return np.array(corners)-SEAT_EYE


def section(faces, axis):
    """Segments of the mesh crossing the zero plane in eye-relative coordinates."""
    side = faces[:, :, axis] > 0
    cross = side.any(1) & ~side.all(1)
    a = faces[cross]
    b = a[:, [1, 2, 0]]
    edges = (a[:, :, axis] > 0) != (b[:, :, axis] > 0)
    p, q = a[edges], b[edges]
    t = p[:, axis]/(p[:, axis] - q[:, axis])
    return (p + t[:, None]*(q-p)).reshape(-1, 2, 3)


def core(entry):
    model = read_core(ROOT / entry["path"])
    eye = np.asarray(entry["eye"], float)
    if eye.shape != (3,) or not np.isfinite(eye).all():
        raise ValueError("Invalid eye position")
    faces = (model["vertices"]*AXES - eye)[model["faces"]]
    bones = {key: model["bones"][key]["position"]*AXES - eye
             for key in ("Head", "Neck", "L_ArmJoint", "R_ArmJoint") if key in model["bones"]}
    limits = np.vstack([faces.reshape(-1, 3), *bones.values(), monitor()])
    return int(entry["id"]), faces, bones, limits.min(0), limits.max(0)


def font(size, mono=False, bold=False):
    folder = Path(os.environ.get("WINDIR", "C:/Windows")) / "Fonts"
    name = ("consolab.ttf" if bold else "consola.ttf") if mono else ("meiryob.ttc" if bold else "meiryo.ttc")
    return ImageFont.truetype(str(folder / name), size*AA)


def shade(image, faces, colour, project, depth):
    # Painter's order is only for context. The bright intersections below
    # are evaluated against the original, unsorted 3D triangles.
    p = project(faces)
    normal = np.cross(faces[:, 1]-faces[:, 0], faces[:, 2]-faces[:, 0])
    norm = np.maximum(np.linalg.norm(normal, axis=1), 1e-12)
    light = (.54 + .46*abs(normal @ [.28, .89, .36])/norm)
    base = np.array(list(bytes.fromhex(colour[1:])))
    shades = (base[None, :]*light[:, None]).astype(np.uint8).tolist()
    draw = ImageDraw.Draw(image)
    order = np.argsort(depth(faces).mean(axis=1))
    xy = np.rint(p).astype(int).reshape(-1, 6).tolist()
    for index in order:
        draw.polygon(xy[index], fill=tuple(shades[index]))


def plate(models):
    scale = min(min((SIDE[1]-SIDE[0]-60)/(hi[2]-lo[2]), (FRONT[1]-FRONT[0]-60)/(hi[0]-lo[0]),
                    (H-64)/(hi[1]-lo[1])) for _, _, _, lo, hi in models)
    interior = cockpit()
    screen = monitor()
    image = Image.new("RGB", (AA*W, AA*(TOP+H*len(models)+68)), BG)
    draw = ImageDraw.Draw(image)
    title, body, note, number, code = font(32, bold=True), font(19, bold=True), font(16), font(34, True, True), font(18, True)

    def label(x, y, text, face=note, ink=MUTED):
        draw.text((x*AA, y*AA), text, font=face, fill=ink, anchor="lm")

    def line(x, y, xx, yy, colour=RULE, width=1):
        draw.line((x*AA, y*AA, xx*AA, yy*AA), colour, AA*width)

    label(30, 39, "コアと操縦席の位置関係", title, TEXT)
    label(493, 41, "着座時の目の位置を通る断面を外形に重ねて表示", body)
    label(1418-scale, 40, "共通縮尺", note)
    line(1507-scale, 40, 1507, 40, TEXT, 2)
    for x in (1507-scale, 1507):
        line(x, 34, x, 46, TEXT, 2)
    label(1520, 40, "1 m", code, TEXT)
    for x, colour, text in [(32, CUT, "コア断面"), (231, CAB, "モニター壁・操作盤・ペダル"),
                            (596, SEAT, "座席"), (758, EYE, "視点"), (928, HEAD, "頭部・首の接続点"),
                            (1264, ARM, "左右の腕の付け根")]:
        line(x, 89, x+23, 89, colour, 4)
        label(x+35, 89, text, body, colour)
    line(27, 114, W-28, 114)
    label(31, 139, "コア ID", body)
    label(SIDE[0]+20, 139, "左側面　　機首 →", body, TEXT)
    label(FRONT[0]+20, 139, "正面　　左図と同じ高さ", body, TEXT)

    for row, (ident, faces, bones, lo, hi) in enumerate(models):
        top = TOP+row*H
        line(27, top, W-28, top)
        label(31, top+57, f"{ident:04d}", number, TEXT)
        for i, (key, value) in enumerate([("全長", 2), ("全幅", 0), ("全高", 1)]):
            label(31, top+122+i*39, key)
            label(89, top+122+i*39, f"{np.ptp(faces[:, :, value]):.2f} m", code, TEXT)
        if "Head" in bones:
            label(31, top+H-132, "視点から頭部まで")
            for i, (key, value) in enumerate([("前方", 2), ("上方", 1)]):
                label(31, top+H-90+i*36, key)
                label(86, top+H-90+i*36, f"{bones['Head'][value]:+.2f} m", code, HEAD)
        for axis, (left, right) in ((0, SIDE), (2, FRONT)):
            h = 2-axis
            sign = 1 if axis==0 else -1
            origin = np.array([(left+right)/2-sign*scale*(hi[h]+lo[h])/2,
                               top+H/2+scale*(hi[1]+lo[1])/2])*AA

            def project(p):
                return origin + p[..., [h, 1]]*[sign*scale*AA, -scale*AA]

            line(left, top, left, top+H)
            for j in range(-20, 21):
                x, y = origin/AA + j*scale*.5
                if left+1<x<right-1:
                    line(x, top+1, x, top+H-1, RULE if j==0 else GRID)
                if top+1<y<top+H-1:
                    line(left+1, y, right-1, y, RULE if j==0 else GRID)
            shade(image, faces, "#465e73", project, lambda p: -sign*p[..., axis])
            for seg in project(section(faces, axis)):
                draw.line(seg.ravel().tolist(), CUT, AA)
            # The convex silhouette of the folded monitor, not a rectangular approximation.
            ids = [0, 4, 10, 16, 12, 6] if axis==0 else [0, 1, 7, 13, 12, 6]
            outline = project(screen[ids]).ravel().tolist()
            ImageDraw.Draw(image, "RGBA").polygon(outline, (1, 19, 29, 216))
            for group, colour in interior:
                shade(image, group, colour, project, lambda p: -sign*p[..., axis])
            draw.polygon(outline, outline=CAB, width=2*AA)
            if "Head" in bones and "Neck" in bones:
                draw.line(project(np.array([bones["Head"], bones["Neck"]])).ravel().tolist(), HEAD, 2*AA)
            points = [(np.zeros(3), EYE, 7, True)]
            for key, point in bones.items():
                points.append((point, HEAD if key in ("Head", "Neck") else ARM,
                               4 if key=="Neck" else 6, key=="Head"))
            for p, ink, radius, solid in points:
                x, y = project(p)
                r = AA*radius
                draw.ellipse((x-r-AA, y-r-AA, x+r+AA, y+r+AA), BG)
                draw.ellipse((x-r, y-r, x+r, y+r), ink if solid else BG, ink, width=2*AA)
                if ink==EYE and axis==0:
                    draw.line((x+r, y, x+r+scale*AA*.30, y), EYE, AA*2)
                if ink==ARM and axis==2:
                    label(x/AA-5, y/AA+21, "L" if p[0]<0 else "R", code, ARM)
    foot = TOP+len(models)*H
    line(27, foot, W-28, foot)
    label(31, foot+32, "寸法はコア単体の外形。目盛は 0.5 m 間隔。部品の干渉の判定には奥行き方向の検査が必要です。")
    return image.resize((W, image.height//AA), Image.Resampling.LANCZOS)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", type=Path, default=ROOT/"build/stock-fit.json")
    parser.add_argument("--output", type=Path, default=ROOT/"build/core-sections.png")
    parser.add_argument("--ids", type=int, nargs="+", help="Show 1–3 specific core IDs")
    args = parser.parse_args()
    data = json.loads(args.input.read_text(encoding="utf-8-sig"))
    lookup = {int(entry["id"]): entry for entry in data if int(entry["id"]) in STOCK}
    ids = args.ids or list(lookup)[:3]
    if not 1<=len(ids)<=3 or len(set(ids))!=len(ids) or not set(ids)<=lookup.keys():
        parser.error("Select one to three distinct core IDs")
    result = plate([core(lookup[i]) for i in ids])
    result.save(args.output)
    print("Reviewed core IDs", *ids)


if __name__ == "__main__":
    main()
