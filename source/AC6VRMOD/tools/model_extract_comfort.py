"""Local comparison of the curved CAB03 lower edge on a verified BD8070 capture."""
import argparse
import json
from pathlib import Path
import struct
import sys

import numpy as np
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from archive_reviews import archive
from core_sections import matched
from model_extract import export, load_points
from model_extract_fit import band, evaluate, samples, sections
from review_cores import cockpit, font, AA
from verify_registration import fit, seat_version


def monitor_points(taper=False):
    # Sample both sides of the curved monitorRoom boundary in src/monitor.hpp.
    y = np.linspace(-.035, 1.62, 167)[:, None]
    inset = np.maximum(0., y-1.385)
    weight = np.clip((.45-y)/.21, 0., 1.) if taper else np.zeros_like(y)
    back = -.89+inset+.32*weight
    front = .7371+.27*.4894-.27*y-inset
    # Cluster Z near the rounded nose, where X changes with sqrt(front-Z).
    t = (1-np.cos(np.linspace(0, np.pi, 201)))*.5
    z = back+(front-back)*t
    curve = (.6029-.4647)/(.8634**2)
    waist = .6029-(.6029-.4647)*.25
    side = waist-curve*(z+.1263)**2-inset
    x = np.minimum(side, np.sqrt(np.maximum(0., front-z)/.29))
    x = np.minimum(x, .60-.245*weight)
    boundary = np.stack((x, np.broadcast_to(y, x.shape), z), axis=-1).reshape(-1, 3)
    rear = np.stack((x[:, :1]*np.linspace(-1, 1, 101), np.broadcast_to(y, (167,101)),
                     np.broadcast_to(back, (167,101))), axis=-1).reshape(-1, 3)
    return np.vstack((boundary, boundary*[-1, 1, 1], rear)) - [0, 1.05, -.28]


def parts():
    p = samples()
    # Check the moving lever group against CAB03 before splitting off the pedal group.
    with (ROOT / "offline/addons/cockpit.ac6mesh").open("rb") as stream:
        tag, n = struct.unpack("<8sI", stream.read(12))
        data = np.fromfile(stream, "<f4", count=9*n).reshape(-1, 3, 9)
    moving = np.isin(data[:, 0, 8], (1, 3, 12, 13, 14, 15))
    tri = cockpit()[2][0]
    raised = tri[:, :, 1].min(1) > -.65
    if (tag != b"AC6CAB03" or not np.array_equal(data[moving, :, 0], tri[raised, :, 0])
            or np.any(tri[~raised, :, 1] >= -.65)):
        raise ValueError("CAB03 control groups changed")
    controls = p.pop("controls")
    p["pedals"] = controls[controls[:, 1] < -.65]
    p["levers"] = controls[controls[:, 1] > -.65]
    p["curve"] = monitor_points()
    p["taper"] = monitor_points(True)
    return p


def extra_clearance(points):
    # Only constraints added by the proposal, not distances to the original shell.
    x, y, z = (points+[0, 1.05, -.28]).T
    w = np.clip((.45-y)/.21, 0., 1.)
    return float(np.minimum(z+.89-.32*w, .60-.245*w-abs(x))[w > 0].min())


def sheet(report, xyz, joints, eye, p):
    image = Image.new("RGB", (1600*AA, 1110*AA), "#0b161f")
    d = ImageDraw.Draw(image)
    white, dim, cyan, orange = "#e9f1f5", "#a3bccd", "#6cdec9", "#ff9875"

    def label(x, y, s, ink=white, size=18, bold=False):
        d.text((x*AA, y*AA), s, fill=ink, font=font(size, bold=bold), anchor="lm")

    current = report["bands"][0]["parts"]
    label(32, 40, "BD 8070　／　等倍の座席とモニター下部", size=30, bold=True)
    label(1035, 40, f"BD 8070　　実測 {len(xyz):,} 点　　フレーム {report['capture']['frame']}", dim)
    label(32, 90, "上から見た足元。上が機首。視点・座席・操作系を固定し、下部の側面と後端だけを変更。", dim, 20)
    origin = joints[0, 1]
    worst = np.array(current["curve"]["worst_xyz"])
    k = int(band(worst[1], origin))
    poly = sections(xyz, origin)[k]
    dots = xyz[band(xyz[:, 1], origin) == k]
    focus = np.array([0, eye[2]+.2])
    for col, key in enumerate(("curve", "taper")):
        left = 30+780*col
        d.rectangle((left*AA, 125*AA, (left+750)*AA, 620*AA), "#102533")
        label(left+18, 158, ("現行の曲面", "下部を絞る案")[col], size=22, bold=True)
        label(left+395, 158, f"高さ {origin+k*.1:.3f} ～ {origin+(k+1)*.1:.3f} m", dim)

        def px(xz):
            return np.rint(([left+375, 400]+(xz-focus)*[185, -185])*AA).astype(int)

        d.polygon(px(poly).ravel().tolist(), "#203c50", "#6695b5", 2*AA)
        for point in px(dots[:, [0, 2]]):
            d.ellipse([*(point-AA), *(point+AA)], "#91b6cd")
        for part, color in (("seat", "#ffce73"), ("pedals", "#e4f1f3")):
            points = p[part]+eye
            for point in px(points[band(points[:, 1], origin) == k][:, [0, 2]]):
                d.rectangle([*(point-2*AA), *(point+2*AA)], color)
        sample = p[key]+eye
        ring = sample[np.abs(sample[:, 1]-worst[1]) < 1.e-6]
        _, markers = evaluate({key:ring-eye}, eye, origin, {k:poly})
        for point, gap in zip(px(ring[:, [0, 2]]), markers[key][1]):
            d.ellipse([*(point-2*AA), *(point+2*AA)], cyan if gap >= 0 else orange)
        label(left+14, 588, f"曲面の全高での最大の張り出し　{-100*current[key]['min_margin']:.1f} cm", orange, 18, True)
    for x, word, ink in [(35, "青　コアの断面凸包", "#90b8d5"), (311, "黄　座席", "#ffce73"),
                         (505, "白　ペダル", white), (732, "緑　曲面の内側判定", cyan),
                         (1032, "橙　曲面の外側判定", orange)]:
        label(x, 653, word, ink)
    label(32, 705, "最小余裕   （cm）", size=21, bold=True)
    columns = [("seat", "座席"), ("levers", "操縦桿"), ("pedals", "ペダル"), ("console", "操作盤"),
               ("curve", "現行曲面"), ("taper", "下部変更案")]
    for i, (key, name) in enumerate(columns):
        x = 348+i*205
        label(x, 705, name, white, 20, True)
        low, high = report["range_cm"][key]
        for row, value in enumerate((report["common"]["parts"][key]["min_margin"]*100,
                                     current[key]["min_margin"]*100)):
            if row == 0 and key == "taper":
                continue
            label(x, 760+row*49, f"{value:+.1f}", cyan if value >= 0 else orange, 22, True)
        label(x, 858, f"{low:+.1f} ～ {high:+.1f}", dim, 17)
    label(32, 760, "共通位置")
    label(32, 809, "8070の現行位置")
    label(32, 858, "帯の起点を変えた範囲", dim)
    label(32, 931, "首は視点の上 %.1f cm、後ろ %.1f cm。肩の付け根は左右とも約 %.1f cm 後ろ。" %
          (100*(joints[2, 1]-eye[1]), 100*(eye[2]-joints[2, 2]), 100*(eye[2]-joints[4, 2])), white, 20)
    label(32, 987, "高さ10 cmごとの点群で判定。帯の起点を2.5 cmずつずらした4条件を比較。負の値は凸包の外側。", dim)
    label(32, 1033, "曲面は描画式の境界を数値化。足元以外の高さも集計。外装の窪み、内壁、可動時の干渉は未確認。", dim)
    return image.resize((1600, 1110), Image.Resampling.LANCZOS)


def run(path):
    model, xyz, joints, info = load_points(path)
    mid, bones, points, eye = matched(path)
    if (model != mid or model != 8070 or seat_version(path.parent) < 2
            or not np.array_equal(bones, joints) or not np.array_equal(points, xyz)):
        raise ValueError("need a matched BD8070 capture, seat revision 2 or later")
    p = parts()
    base = joints[0, 1]
    offsets = [0., .025, .05, .075]
    tables = [evaluate(p, eye, base+d, sections(xyz, base+d))[0] for d in offsets]
    common = evaluate(p, fit(joints)[0], base, sections(xyz, base))[0]
    ranges = {}
    for key in p:
        records = [table["parts"][key] for table in tables]
        if any(r["unknown"] for r in records+[common["parts"][key]]):
            raise ValueError("missing section data")
        values = [r["min_margin"]*100 for r in records]
        ranges[key] = [min(values), max(values)]
    clearance = {key:extra_clearance(p[key]) for key in ("seat","levers","pedals","console")
                 if p[key][:, 1].min() < -.60}
    report = dict(capture=info, common=common, bands=tables, offsets=offsets, range_cm=ranges,
                  added_plane_slack_m=clearance, collision_verified=False)
    image = sheet(report, xyz, joints, eye, p)
    out = export(model, xyz, joints, "ACP1 FIRST DRAW", info)
    (out/"comfort.json").write_text(json.dumps(report, indent=2, allow_nan=False)+"\n", encoding="utf-8")
    image.save(out/"bd8070-comfort.png")
    return out


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--archive", action="store_true")
    args = parser.parse_args()
    output = run(args.capture)
    print(output)
    if args.archive:
        archive([output/"bd8070-comfort.png", output/"seat-sections.png"], "BD 8070実測・等倍座席と曲面")
