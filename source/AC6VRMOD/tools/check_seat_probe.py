"""Replay archived AC TEST rigid pose hypotheses in the standalone seat_probe test.

python -I tools/check_seat_probe.py <seat_probe.exe> <new-output-folder> <capture> [...]
No inferred owner or XR timeline. Every position is in the capture's own world units.
"""
import argparse
import csv
import json
from pathlib import Path
import subprocess
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ac_test_pose_timing as timing
from model_extract_session import Session
from verify_registration import fit, seat_version


def replay(exe, out, folder):
    times, cameras, _, _ = timing.manual(folder)
    world = Session(folder)
    candidates = timing.groups(folder, "core-candidates", 51)
    relatives = timing.groups(folder, "scene-relative", 27)
    provenance = timing.groups(folder, "scene-unverified", 27)
    stamps = {int(r["coreFrame"]): int(r["qpc"]) for r in timing.tsv(folder, "manual-camera")}
    destination = out/folder.name
    destination.mkdir()
    fixture = destination/"seat-input.txt"
    rigs, expected, timing_checks = {}, {}, []
    sign = np.array([-1., 1., -1.])
    with fixture.open("x", encoding="ascii") as stream:
        for k in times:
            record = [k, stamps[k], int(k in cameras)]
            if k in cameras:
                pos, axes, focal = cameras[k]
                record.extend([*pos, *axes.ravel(), 2*np.arctan(timing.SIZE[1]/(2*focal))])
            if k not in cameras or k not in candidates:
                print(*record, 0, file=stream)
                continue
            sample, model, uv = candidates[k]
            file = folder/f"core-points-{model}.bin"
            if world.hits.get((sample, k)) != model or not file.is_file():
                print(*record, 0, file=stream)
                continue
            if model not in rigs:
                actual, _, joints, _, _ = world.rig(file)
                if actual != model:
                    raise ValueError("wrong rig")
                rigs[model] = joints, fit(joints, model, version=seat_version(folder))*sign
            joints, points = rigs[model]
            try:
                rotation, offset, error = timing.recover(points, uv[:6], cameras[k])
            except (ValueError, np.linalg.LinAlgError):
                print(*record, 0, file=stream)
                continue
            # Inverse FLVER seat convention, once only. Candidate is already in seat axes.
            basis = rotation.T*sign[:, None]
            anchors = points@rotation.T+offset
            expected[k] = model, basis, anchors, error
            print(*record, model, *joints.ravel(), *anchors[1], *basis.ravel(), *anchors[0],
                  *anchors[2:].ravel(), file=stream)
            if (k in relatives and k in provenance and
                    relatives[k][:2] == provenance[k][:2] == (sample, model)):
                try:
                    timing_checks.append(timing.compare(anchors, offset[1], relatives[k][2], cameras, k))
                except ValueError:
                    pass  # Retain the rigid fit, not a synthetic neighbouring camera.
    if not expected:
        raise ValueError("no measured rigid candidate")
    subprocess.run([str(exe), fixture.name], cwd=destination, check=True)
    with (destination/"seat-probe.tsv").open(encoding="ascii") as src:
        rows = list(csv.DictReader(src, delimiter="\t"))
    if [int(r["frame"]) for r in rows] != list(times):
        raise ValueError("draw order changed")
    errors, widths, references = [], [], 0
    for row in rows:
        k = int(row["frame"])
        if (None in row or None in row.values() or int(row["qpc"]) != stamps[k]
                or int(row["valid"]) != int(k in expected) or row["ownerKnown"] != "0"
                or row["xrTime"] != "0" or float(row["unitsPerMetre"]) != 1):
            raise ValueError(f"invalid provenance at {k}")
        if k not in expected:
            if any(row[a] for a in ("px", "lpx", "rpx", "refPx")):
                raise ValueError("invented missing pose")
            continue
        def vector(prefix):
            return np.array([float(row[prefix+c]) for c in "xyz"])
        model, basis, anchors, _ = expected[k]
        if int(row["model"]) != model:
            raise ValueError("model mismatch")
        left, right = vector("lp"), vector("rp")
        axes = np.array([vector(a) for a in ("r", "u", "f")])
        distances = [np.linalg.norm(vector("p")-anchors[0]), np.linalg.norm((left+right)/2-anchors[0]),
                     np.linalg.norm(right-left-.064*basis[0])]
        if not np.allclose(axes, basis, atol=1e-6, rtol=0) or not max(distances) <= .0001:
            raise ValueError(f"seat/IPD mismatch at {k}")
        errors.append(max(distances))
        widths.append(np.linalg.norm(anchors[4]-anchors[5]))
        if k-1 in cameras:
            if (int(row["refFrame"]) != k-1 or int(row["refQpc"]) != stamps[k-1]
                    or not np.allclose(vector("refP"), cameras[k-1][0], atol=.0001, rtol=0)):
                raise ValueError("wrong preceding camera")
            references += 1
        elif int(row["refFrame"]) or row["refPx"]:
            raise ValueError("bridged camera gap")
    result = dict(frames=len(rows), rigid=len(expected), reference=references, scene_pairs=len(timing_checks),
                  camera_rms_px_median={key:float(np.median([r[key] for r in timing_checks]))
                                        for key in ("prev", "same", "next") if timing_checks},
                  max_error_world_units=max(errors), shoulder_world_units=[min(widths), max(widths)],
                  assumed_units_per_metre=1, reference_ipd_mm=64, owner_verified=False, xr_measured=False)
    text = json.dumps(result, indent=2, allow_nan=False)
    (destination/"report.json").write_text(text+"\n", encoding="utf-8")
    print(folder.name, text)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("capture", nargs="+", type=Path)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=False)
    for source in args.capture:
        replay(args.exe.resolve(strict=True), args.out.resolve(), source.resolve(strict=True))
