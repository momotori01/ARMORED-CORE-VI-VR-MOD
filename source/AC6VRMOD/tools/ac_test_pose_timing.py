"""Offline AC TEST check. Reconstruct one draw hypothesis, then vary only the camera.
Usage: python -I tools/ac_test_pose_timing.py offline/addons/ac-test-... [--archive]
Does not load images or write to the capture, game, or shared review index.
"""
import argparse
from collections import Counter
import csv
from datetime import datetime
import json
from pathlib import Path
import sys

import numpy as np
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from check_core_draws import samples
from garage_projection import pinhole
from model_extract_session import Session
from review_cores import font
from verify_registration import fit, rows, seat_version

SIZE = np.array([640., 360.])
OFFSETS = (("prev", -1), ("same", 0), ("next", 1))


def tsv(folder, name):
    with (folder / (name+".tsv")).open(encoding="utf-8-sig", newline="") as stream:
        return list(csv.DictReader(stream, delimiter="\t"))


def manual(folder):
    origin, = tsv(folder, "menu-origin")
    window, = tsv(folder, "manual-window")
    base, clock = int(origin["coreFrame"]), int(origin["clockMs"])
    first = base + int(window["frame"])
    start, stop = int(window["startMs"]), int(window["endMs"])
    duration = stop-start
    operation = duration == 30000
    # OPERATION starts on the accepting Present. Manual recordings have a
    # garage lead-in and their own later 180 s window.
    if (duration not in (30000, 180000) or base <= 0 or clock <= 0 or first < base or start < 0
            or (operation and (first != base or start != 0 or int(window["firstImage"]) != 1
                               or int(window["limit"]) != (duration-1)//800))
            or clock+start != int(window["startClockMs"])
            or clock+stop != int(window["endClockMs"])):
        raise ValueError("inconsistent manual window")
    times, cameras, ticks = {}, {}, {}
    last, ms, qpc = -1, -1, -1
    for r in tsv(folder, "manual-camera"):
        k, t, q = (int(r[key]) for key in ("coreFrame", "ms", "qpc"))
        if k < base or k <= last or k != base+int(r["frame"]) or t < ms or q <= max(0,qpc):
            raise ValueError("mixed or unordered camera frames")
        last, ms, qpc = k, t, q
        if k < first or not start <= t < stop:
            continue
        times[k], ticks[k] = t-start, q
        if (r["valid"], r["reads"], r["writes"]) != ("1", "1", "1"):
            continue
        data = np.array([float(r[a+b]) for a in "pruf" for b in "xyz"]).reshape(4, 3)
        axes, fov = data[1:], float(r["verticalRad"])
        if (not np.isfinite(data).all() or not .1 < fov < 3.14 or np.linalg.det(axes) <= .997
                or np.max(np.abs(axes @ axes.T - np.eye(3))) >= .002):
            raise ValueError(f"invalid camera at {k}")
        cameras[k] = data[0], axes, SIZE[1]/(2*np.tan(fov/2))
    if not times or (operation and first not in times) or (first in times and times[first] != 0):
        raise ValueError("missing or inconsistent window")
    gaps = [dict(after=a, before=b, from_ms=times[a], to_ms=times[b], missing=b-a-1)
            for a, b in zip(times, list(times)[1:]) if b > a+1]
    previews = {}
    if (folder/"manual-frames.tsv").exists():
        for r in tsv(folder, "manual-frames"):
            k = int(r["coreFrame"])
            if k in times and (int(r["qpc"]), int(r["ms"]), base+int(r["frame"])) == (
                    ticks[k], times[k]+start, k):
                if k in previews:
                    raise ValueError("duplicate preview")
                previews[k] = int(r["image"])
    return times, cameras, previews, dict(start_ms=start, end_ms=stop, duration_ms=duration, first_frame=first,
        last_recorded_frame=max(times), first_recorded_ms=min(times.values()),
        last_recorded_ms=max(times.values()), camera_rows=len(times), valid_camera=len(cameras),
        gaps=gaps, missing_between_records=sum(g["missing"] for g in gaps))


def groups(folder, name, width):
    path = folder/(name+".txt")
    if not path.exists() or not path.stat().st_size:
        return {}
    result = {}
    for row in rows(path, width):
        sample, k, model = map(int, row[:3])
        if k in result or min(sample, k, model) < 1 or tuple(row[:3]) != (sample, k, model):
            raise ValueError(f"ambiguous {name} frame {k}")
        result[k] = (sample, model, row[3:].reshape(-1, 2))
    return result


def projection(x, focal):
    if not np.isfinite(x).all() or np.min(x[:, 2]) <= .0001:
        raise ValueError("nonpositive_depth")
    return x[:, :2]/x[:, 2:]*[focal, -focal]/SIZE+.5


def rms(delta):
    return float(np.sqrt(np.mean(np.sum(delta**2, axis=1))))


def recover(points, target, camera):
    """Initial projective fit, then least squares with the recorded fixed vertical FOV."""
    pos, axes, focal = camera
    if (target == -1).all(axis=1).any():
        raise ValueError("missing_anchor")
    rotation, trans, _, _ = pinhole(points, target, SIZE)
    pixels = (target-.5)*SIZE*[1, -1]
    for _ in range(5):
        local = points @ rotation.T
        jac, diff = [], []
        for (a, b, c), (x, y, z), desired in zip(local, local+trans, pixels):
            if z <= .0001:
                raise ValueError("nonpositive_depth")
            skew = np.array([[0, c, -b], [-c, 0, a], [b, -a, 0]])
            derivative = focal/z*np.array([[1, 0, -x/z], [0, 1, -y/z]])
            jac.extend(np.c_[derivative @ skew, derivative])
            diff.extend(desired - np.array([x, y])*focal/z)
        change, _, rank, _ = np.linalg.lstsq(jac, diff, rcond=None)
        if rank != 6:
            raise ValueError("underdetermined_pose")
        x, y, z = change[:3]
        step = np.array([[1, -z, y], [z, 1, -x], [-y, x, 1]])
        u, _, v = np.linalg.svd(step @ rotation)
        rotation = u @ v
        trans += change[3:]
    error = rms((projection(points @ rotation.T+trans, focal)-target)*SIZE)
    if np.linalg.det(rotation) <= 0 or not error <= .01:
        raise ValueError("fixed_fov_residual")
    return axes.T @ rotation, pos+trans @ axes, error


def azimuth(v):
    if np.hypot(v[0], v[2]) < 1.e-6:
        raise ValueError("vertical_direction")
    return float(np.degrees(np.arctan2(v[0], v[2])))


def compare(world, height, relative, cameras, k):
    if any(k+i not in cameras for _, i in OFFSETS):
        raise ValueError("missing_adjacent_camera")
    if (relative == -1).all(axis=1).any():
        raise ValueError("missing_scene_anchor")
    # b4 control: remove only the instance's vertical translation, never its rotation.
    both = np.vstack((world, world-[0, height, 0]))
    values = {}
    for tag, offset in OFFSETS:
        pos, axes, focal = cameras[k+offset]
        delta = (projection((both-pos) @ axes.T, focal)-relative)*SIZE
        values[tag] = rms(delta[:6])
        values[tag+"_no_y"] = rms(delta[6:])
    return values


def audit(folder):
    times, cameras, previews, window = manual(folder)
    session = Session(folder)
    draws = {}
    with (folder/"core-draw.csv").open("rb") as stream:
        for sample in samples(stream, closed=True):
            num, k, ms = sample.stamp
            if k in draws:
                raise ValueError("ambiguous draw frame")
            draws[k] = (num, ms)
    candidates = groups(folder, "core-candidates", 51)
    relative = groups(folder, "scene-relative", 27)
    unchecked = groups(folder, "scene-unverified", 27)
    rigs, records = {}, []
    for k in sorted(cameras.keys() & candidates.keys()):
        num, model, uv = candidates[k]
        row = dict(frame=k, elapsed_ms=times[k], sample=num, model=model,
                   preview=previews.get(k), status="ok")
        records.append(row)
        if session.hits.get((num, k)) != model:
            row["status"] = "unconfirmed_draw"
            continue
        row["draw_ms"] = draws[k][1]
        if model not in rigs:
            path = folder/f"core-points-{model}.bin"
            if path.is_file():
                actual, _, joints, _, _ = session.rig(path)
                if actual != model:
                    raise ValueError("ACP1 model mismatch")
                # Inverse of the seating coordinate conversion in recordPose.
                rigs[model] = fit(joints, model, version=seat_version(folder))*[-1, 1, -1]
        if model not in rigs:
            row["status"] = "missing_ACP1"
            continue
        points = rigs[model]
        try:
            rot, position, err = recover(points, uv[:6], cameras[k])
            heading = azimuth(-rot[:, 2])
            row.update(height=float(position[1]), yaw_deg=heading, refit_px=err)
            for tag, offset in OFFSETS:
                if k+offset in cameras:
                    direction = azimuth(cameras[k+offset][1][2])
                    row["yaw_delta_"+tag] = (heading-direction+180)%360-180
            if k not in relative:
                row["status"] = "missing_scene_relative"
                continue
            if k not in unchecked or relative[k][:2] != (num, model) or unchecked[k][:2] != (num, model):
                row["status"] = "missing_or_mismatched_scene_pair"
                continue
            scene = relative[k][2]
            # The unchecked file only verifies provenance. It is not a camera reference.
            row["paired"] = True
            row["on_screen"] = all(np.all((a >= 0) & (a <= 1)) for a in (uv[:6], scene[:6]))
            row.update(compare(points @ rot.T+position, position[1], scene, cameras, k))
        except (ValueError, np.linalg.LinAlgError) as error:
            row["status"] = str(error)
    def coverage(source):
        keys = sorted(cameras.keys() & source.keys())
        return dict(count=len(keys), start_ms=times[keys[0]] if keys else None,
                    end_ms=times[keys[-1]] if keys else None)
    meta = dict(session=folder.name, window=window, models=dict(Counter(r["model"] for r in records)),
                coverage={name:coverage(source) for name, source in [
                    ("draw", draws), ("candidates", candidates), ("relative", relative),
                    ("unchecked", unchecked), ("preview", previews)]},
                draw_without_camera=sum(min(times)<=k<=max(times) and k not in cameras for k in draws),
                status=dict(Counter(r["status"] for r in records)),
                paired=sum(bool(r.get("paired")) for r in records),
                on_screen=sum(bool(r.get("on_screen")) for r in records),
                pose_count=sum("height" in r for r in records),
                player_identified=False, spine_verified=False, live_use=False,
                method="640x360 pixels. Pose from b4 candidate at k with camera k. Fixed pose compared to "
                       "scene-relative at k with cameras k-1/k/k+1. No interpolation. "
                       "b4 Y in model units. Heading from +Z toward +X, yaw_delta = instance - camera.")
    accepted = [r for r in records if r["status"] == "ok"]
    def summarize(data):
        if not data:
            return dict(count=0)
        return dict(count=len(data), median_px={tag+suffix:float(np.median([r[tag+suffix] for r in data]))
                     for tag, _ in OFFSETS for suffix in ("", "_no_y")},
                    prev_best=sum(r["prev"] < min(r["same"], r["next"]) for r in data))
    meta.update(all_frames=summarize(accepted),
                visible_only=summarize([r for r in accepted if r["on_screen"]]),
                above_0_1=summarize([r for r in accepted if r["height"] > .1]))
    return meta, records


def chart(meta, records):
    bg, fg, dim = "#091620", "#ebf4fb", "#a6bece"
    colors = ["#65e4c4", "#ffbf63", "#d599ff"]
    image = Image.new("RGB", (3120, 2480), bg)
    d = ImageDraw.Draw(image)

    def label(x, y, message, color=fg, size=18, bold=False, anchor="lm"):
        d.text((2*x, 2*y), message, fill=color, font=font(size, bold=bold), anchor=anchor)

    w, summary, high = meta["window"], meta["all_frames"], meta["above_0_1"]
    duration = w["end_ms"]-w["start_ms"]
    def tx(ms):
        return 120+1400*ms/duration
    label(36, 42, "AC TEST　／　描画とカメラの時刻差", size=30, bold=True)
    model = "BD "+str(next(iter(meta["models"]))) if len(meta["models"]) == 1 else f'{len(meta["models"])} 機種'
    label(1524, 42, model+"　／　"+meta["session"], dim, 19, anchor="rm")
    label(36, 94, f'有効カメラ {w["valid_camera"]:,} 件　　姿勢候補 {meta["pose_count"]} 件　　'
          f'描画対照あり {meta["paired"]} 件　　前後が揃い比較可能 {summary["count"]} 件　　'
          f'うち6点が画面内 {meta["visible_only"]["count"]} 件', size=20)
    label(36, 145, "6点の投影誤差の中央値　　640 × 360 換算、各フレームの RMS（px）", dim, 19)
    for i, (tag, offset) in enumerate(OFFSETS):
        x = 36+500*i
        d.rounded_rectangle((2*x, 350, 2*(x+485), 598), radius=16, fill="#132b3b")
        label(x+17, 206, ["前のカメラ　−1", "同じ番号　0", "次のカメラ　＋1"][i], colors[i], 20, True)
        if summary["count"]:
            med = summary["median_px"]
            label(x+17, 264, f'{med[tag]:.3f}', colors[i], 32, True)
            label(x+198, 266, f'上下移動なし　{med[tag+"_no_y"]:.3f}', fg, 17)
        else:
            label(x+17, 264, "比較可能な組なし", dim)
    label(36, 342, "通常投影の誤差（px・対数目盛）", size=20, bold=True)
    label(1520, 342, f'前のカメラで誤差が最小　{summary.get("prev_best",0)} / {summary["count"]} 件'
          f'　　うち Y ＞ 0.1 の群では {high.get("prev_best",0)} / {high["count"]} 件',
          colors[0], 18, anchor="rm")
    heights = [r["height"] for r in records if "height" in r]
    bottom = 50*np.floor(min([0]+heights)/50+.0001)
    top = max(50, 50*np.ceil(max([0]+heights)/50))
    label(36, 638, "機体候補の上下移動（b4 の Y 並進・モデル単位）", size=20, bold=True)
    label(1520, 638, "水色は姿勢候補。灰色は描画側と比較できない候補", dim, 17, anchor="rm")
    label(36, 872, "方位差（度）　　機体候補の前方 − 前のカメラの前方", size=20, bold=True)
    label(1520, 872, "点は個別の記録。赤い帯はカメラの連番が途切れた区間", dim, 17, anchor="rm")

    def axes(y, height, ticks, log=False):
        def scale(v):
            return np.log10(max(.01, v)) if log else v
        low, high = scale(ticks[0]), scale(ticks[-1])
        def sy(v):
            return y+height*(1-np.clip((scale(v)-low)/(high-low), 0, 1))
        d.rectangle((240, 2*y, 3040, 2*(y+height)), fill="#102330")
        for gap in w["gaps"]:
            d.rectangle((2*tx(gap["from_ms"]), 2*y, 2*tx(gap["to_ms"]), 2*(y+height)), fill="#492d34")
        for t in range(0, duration//1000+1, 5 if duration==30000 else 15):
            x = tx(t*1000)
            d.line((2*x, 2*y, 2*x, 2*(y+height)), fill="#344755")
            label(x, y+height+22, str(t), dim, 15, anchor="mm")
        for tick in ticks:
            v = sy(tick)
            d.line((240, 2*v, 3040, 2*v), fill="#3b5566")
            label(102, v, f"{tick:g}", dim, 15, anchor="rm")
        return sy

    sy = axes(377, 195, [.01, .1, 1, 10, 100, 1000], True)
    start = meta["coverage"]["relative"]["start_ms"]
    if start is None or start >= duration*38/180:
        label(139, 424, "描画側の対照記録なし" if start is None else f"描画側の対照は {start/1000:.3f} 秒から", dim, 16)
    hy = axes(672, 133, np.linspace(bottom, top, 5))
    ay = axes(905, 136, [-180, -90, 0, 90, 180])
    def point(x, y, color, radius=5):
        d.ellipse((2*x-radius, 2*y-radius, 2*x+radius, 2*y+radius), fill=color)
    for r in records:
        x = tx(r["elapsed_ms"])
        if "height" in r:
            point(x, hy(r["height"]), "#80caf7" if r["status"] == "ok" else "#8999a5")
        if "yaw_delta_prev" in r:
            point(x, ay(r["yaw_delta_prev"]), "#80caf7" if r["status"] == "ok" else "#8999a5")
        if r["status"] == "ok":
            for i in (2, 1, 0):
                point(x, sy(r[OFFSETS[i][0]]), colors[i], 4)
    label(36, 1105, f'横軸は受付からの秒数。カメラ記録の欠測 {len(w["gaps"])} 区間・'
          f'{w["missing_between_records"]} フレーム。誤差は 0.01～1,000 px の表示範囲に制限。', dim)
    label(36, 1151, "同じ番号のカメラと6点から機体の姿勢候補を復元し、姿勢を固定して前後のカメラと比較。欠測は補間しない。", dim)
    label(36, 1198, "自機の個体識別と胴体の骨の回転は未確定。描画側の対照も診断用で、ライブ視点には使用しない。", colors[1], 19, True)
    return image.resize((1560, 1240), Image.Resampling.LANCZOS)


def self_test():
    from tempfile import TemporaryDirectory
    with TemporaryDirectory() as d:
        folder = Path(d)
        (folder/"menu-origin.tsv").write_text("coreFrame\tclockMs\n100\t9000\n")
        window = folder/"manual-window.tsv"
        header = "frame\tstartMs\tendMs\tstartClockMs\tendClockMs\tfirstImage\tlimit\n"
        (folder/"manual-camera.tsv").write_text(
            "frame\tms\tqpc\tcoreFrame\tvalid\treads\twrites\n"
            "0\t0\t1\t100\t0\t0\t0\n1\t1000\t2\t101\t0\t0\t0\n"
            "2\t29999\t3\t102\t0\t0\t0\n3\t30000\t4\t103\t0\t0\t0\n")
        window.write_text(header+"0\t0\t30000\t9000\t39000\t1\t37\n")
        assert manual(folder)[0] == {100:0,101:1000,102:29999}
        window.write_text(header+"1\t1000\t181000\t10000\t190000\t12\t225\n")
        assert manual(folder)[0] == {101:0,102:28999,103:29000}
        for bad in ("1\t1000\t31000\t10000\t40000\t1\t37", "0\t0\t30001\t9000\t39001\t1\t37"):
            window.write_text(header+bad+"\n")
            try:
                manual(folder)
            except ValueError:
                continue
            raise AssertionError("accepted inconsistent recording window")
    points = np.array([[0., 1., .1], [.02, .2, -.2], [-.1, 1.7, .2], [.1, 2., .3],
                       [1.8, 1.6, .6], [-1.8, 1.6, .5]])
    pos = np.array([1., 4., 24.])
    rot = np.array([[0., 0., 1.], [0., 1., 0.], [-1., 0., 0.]])
    world = points @ rot.T+pos
    cams = {k:(np.array([k*.2, 0., 0.]), np.eye(3), 420.) for k in range(3)}
    target = projection(world-cams[1][0], 420.)
    u, p, err = recover(points, np.round(target, 6), cams[1])
    np.testing.assert_allclose(p, pos, atol=.001)
    np.testing.assert_allclose(u, rot, atol=.001)
    assert err < .001
    both = np.vstack((world, world-[0., 4., 0.]))
    for j, (tag, _) in enumerate(OFFSETS):
        relative = projection(both-cams[j][0], 420.)
        metrics = compare(world, 4., relative, cams, 1)
        for t, _ in OFFSETS:
            for suffix in ("", "_no_y"):
                assert (metrics[t+suffix] < 1.e-8) == (tag == t)
    for broken, scene in [({1:cams[1], 2:cams[2]}, relative), (cams, np.full_like(relative, -1))]:
        try:
            compare(world, 4., scene, broken, 1)
        except ValueError:
            continue
        raise AssertionError("accepted missing sample")
    print("Synthetic pose, three camera offsets, Y control and missing samples OK")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path, nargs="?")
    parser.add_argument("--archive", action="store_true", help="new standalone review folder")
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    if args.self_test:
        self_test()
        if not args.folder:
            return
    if not args.folder:
        parser.error("provide a completed capture folder or --self-test")
    try:
        meta, records = audit(args.folder)
        stamp = datetime.now().strftime("%Y%m%d-%H%M%S-%f")
        out = ROOT/"build"/"model-extract"/("ac-test-pose-"+stamp)
        out.mkdir(parents=True)
        (out/"summary.json").write_text(json.dumps(meta, indent=2, allow_nan=False), encoding="utf-8")
        with (out/"frames.csv").open("x", newline="", encoding="utf-8") as stream:
            keys = list(dict.fromkeys(k for r in records for k in r))
            writer = csv.DictWriter(stream, fieldnames=keys or ["frame", "status"])
            writer.writeheader()
            writer.writerows(records)
        plot = out/"pose-timing.png"
        chart(meta, records).save(plot)
        with Image.open(plot) as image:
            image.verify()
        print(out)
        print("Unverified instance, not a live body pose.", meta["status"], meta["all_frames"])
        if not meta["all_frames"]["count"]:
            parser.error("no complete comparisons, see summary.json (archive skipped)")
        if args.archive:
            dest = ROOT/"確認画像"/(stamp+"_AC-TEST-camera-timing")
            dest.mkdir(parents=True)
            with (dest/plot.name).open("xb") as copy:
                copy.write(plot.read_bytes())
            if (dest/plot.name).read_bytes() != plot.read_bytes():
                raise OSError("review image copy mismatch")
            print(dest)
    except (ValueError, KeyError, TypeError, OSError, np.linalg.LinAlgError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
