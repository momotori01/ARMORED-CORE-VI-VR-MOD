"""Match AC TEST turn reticles against recorded projections, offline only."""
import argparse
import csv
import json
import math
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ac_test_vp_projection as matrix
import ac_test_actor_b8 as b8
from ac_test_marker_alignment import HUD, optics, project, require, single


def pose(row, camera=False):
    values = list(map(float, row.split(",")))
    require(len(values) == (13 if camera else 12), "camera shape")
    optics(values if camera else values+[1.])
    return values


def yaw(camera):
    return math.degrees(math.atan2(camera[6], -camera[8]))


def check_pair(audit, receipt, current, following):
    frame = audit["frame"]
    ids = audit["clocks"]
    require(int(receipt["coreFrame"]) == frame and int(receipt["qpc"]) == ids["qpc"]
            and int(receipt["source"]) == frame-1 and int(receipt["frequency"]) == ids["frequency"],
            "wrong seat receipt")
    read = pose(receipt["readback"], True)
    for k, row in ((frame, current), (frame+1, following)):
        n = audit["neighbors"].get(k)
        require(n and n["camera_matches"] == ["previous"] and n["source"] == k-1
                and (int(row["coreFrame"]), int(row["qpc"])) == (k, n["present"])
                and row["stage"] == "5", "adjacent matrix not verified")
        p = pose(row["inversePose"])
        require(math.dist(p[9:], n["position"]) < .0001 and abs(yaw(p)-n["yaw_deg"]) < .0001,
                "matrix receipt mismatch")
    require(math.dist(read[:12], pose(following["inversePose"])) < .0001,
            "current readback does not match next matrix")
    lag_ms = 1000*(int(following["qpc"])-ids["qpc"])/ids["frequency"]
    require(0 < lag_ms <= 100, "nonconsecutive clock")
    return read, lag_ms


def error(pixel, marker):
    return [x-y for x, y in zip(pixel, marker, strict=True)]


def compare(anchor, marker, native, read):
    aligned = anchor["relative"]["pixel"]
    original, _ = project(native, anchor["point"])
    rotated, _ = project(read, anchor["point"])
    require(math.dist(rotated, anchor["readback_pixel"]) < .001, "readback mismatch")
    return dict(point=anchor["point"], pixel=aligned, delta_px=error(aligned, marker),
                original_px=original, original_delta_px=error(original, marker),
                readback_px=rotated, readback_delta_px=error(rotated, marker),
                read_minus_scene_px=error(rotated, aligned),
                no_lens_shift_delta_px=error(anchor["without_lens_offset"], marker),
                relative_world_error_px=math.dist(aligned, anchor["world"]["pixel"]))


def trainer_projection(r, evidence, original, read):
    # The recorder stores 8070's payload and an exact comparison at 1010.
    # A missing comparison or even one different matrix leaves no usable
    # trainer VP. Do not substitute the next scene, readback or a pixel shift.
    require((evidence["session"], evidence["frame"], evidence["qpc"]) ==
            (r["session"], r["frame"], r["clocks"]["qpc"]), "mixed B8 recording")
    if evidence["status"] != "same":
        return {}
    pair = evidence["comparison"]
    require(pair and pair["numeric_equal"] and not pair["different"], "incomplete B8 equality")
    return {name: compare(data, r["marker"], original, read) for name, data in r["anchors"].items()}


def audit(folder):
    def stamp():
        return {p.name: (s.st_size, s.st_mtime_ns, s.st_ino) for p in folder.iterdir()
                if p.is_file() and p.suffix in {".tsv", ".ac6layer", ".ac6hud", ".bin", ".txt", ".log", ".json"}
                for s in (p.stat(),)}
    before = stamp()
    info = json.loads((folder/"auto-ac-test-summary.json").read_text(encoding="utf-8-sig"))
    require(info["launcher_exited"] is True and folder.name == info["session"] and
            folder.name.endswith("-"+str(info["pid"])), "unclosed session")
    r = matrix.audit(folder)
    frame, marker, ids = r["frame"], r["marker"], r["clocks"]

    def row(name, number):
        return single([x for x in HUD["read_rows"](folder/(name+".tsv"))
                       if int(x["coreFrame"]) == number], name)
    receipt = row("seat-views", frame)
    now = row("scene-audit", frame)
    after = row("scene-audit", frame+1)
    read, lag_ms = check_pair(r, receipt, now, after)
    original = pose(receipt["original"], True)
    evidence = b8.at_hud(folder, r)
    candidates = trainer_projection(r, evidence, original, read)
    actor = single([x for x in HUD["read_rows"](folder/"core-actor-timing.tsv")
                    if int(x["coreFrame"]) == frame and x["model"] == "1010"], "1010 clock")
    require(int(actor["sample"]) == r["actor"]["sample"] and int(actor["ticket"]) == r["actor"]["ticket"]
            and int(actor["generation"]) == r["actor"]["generation"], "mixed candidate")
    shots = [int(x["coreFrame"]) for x in HUD["read_rows"](folder/"manual-frames.tsv")
             if int(x["qpc"]) == ids["qpc"] and int(x["coreFrame"]) == frame]
    layer = HUD["LAYER"]["decode"]((folder/"reticle.ac6layer").read_bytes())
    HUD["LAYER"]["check_final"](layer, (folder/"display.ac6hud").read_bytes())
    require(layer.frame == frame and layer.qpc == ids["qpc"] and before == stamp(), "recording changed")
    return dict(session=folder.name, frame=frame, qpc=ids["qpc"], marker=marker,
                reticle_pixels=len(layer.pixels), manual_frames_at_stamp=len(shots),
                scene_yaw_deg=yaw(pose(now["inversePose"])), read_yaw_deg=yaw(read),
                next_scene_yaw_deg=yaw(pose(after["inversePose"])), next_after_ms=lag_ms,
                observed_offset_px=r["neighbors"][frame]["offset_px"], candidates=candidates,
                actor_b8=evidence, trainer_matrix_verified=bool(candidates),
                matrix_source="1010_equal_to_8070_all_six" if candidates else None,
                held_reason=None if candidates else evidence["status"],
                scene_submission=ids["submission"], candidate_submission=int(actor["submission"]),
                scene_copy_to_write_ms=r["camera"]["lead_ms"],
                camera_conflicts=r["actor"]["view_unmatched_writes"],
                same_submission=int(actor["submission"]) == ids["submission"],
                analysis_only=True, target_identity_verified=False, projection_authorized=False,
                scene_camera_proven=False, live=False)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("folders", nargs="+", type=Path)
    cli.add_argument("--require-trainer", action="store_true",
                     help="exit 2 unless all HUD stamps have verified trainer matrices")
    args = cli.parse_args()
    try:
        reports = [audit(folder) for folder in args.folders]
        require(len(set(r["session"] for r in reports)) == len(reports), "duplicate recording")
        print(json.dumps(reports, indent=2, allow_nan=False))
        if args.require_trainer and not all(r["trainer_matrix_verified"] for r in reports):
            sys.exit(2)
    except (KeyError, OSError, IndexError, ValueError, TypeError, struct.error, csv.Error) as exc:
        cli.error(str(exc))
