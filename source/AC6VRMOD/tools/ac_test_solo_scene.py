"""Read-only OPERATION no-trainer static capture, with --control for legacy native runs.

Require both the reviewed input sequence without trainer commands and absence
of trainer draws. A preloaded 1010 upload alone says nothing about visibility.
AC TEST only. Never identifies an owner, publishes a target, or approves XR.
"""
import argparse
import csv
import json
import math
from pathlib import Path
import re
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ac_test_actor_branches as b
from ac_test_actor_branches import require
import ac_test_pose_continuity as continuity
import ac_test_scene_audit as scene
import ac_test_static_seat as static
import ac_test_timing_join as timing

identity, mount, movement = continuity.identity, continuity.mount, scene.movement
VERBS = "UP OPERATION UP AC_TEST AC_TEST_SELECT_YES AC_TEST_CONFIRM".split()


def route(folder):
    frame = identity.session(folder)
    text = (folder/"AC6VR.log").read_text(encoding="utf8", errors="replace")
    accepted = re.findall(r"AC TEST recording accepted on image (\d+) frame ", text)
    require(len(accepted)==1 and "AC TEST OPERATION route," in text and
            not any(key in text for key in ("AC TEST moving seat frame=", "AC TEST mount ",
                                             "AC TEST strafe trial ")), "wrong route or moving test")
    require((folder/"auto-ac-test.lock").read_text().strip()==folder.name.split("-")[-1] and
            (folder/"ac-test.start.used").is_file(), "not an automatic recording")
    paths = sorted(folder.glob("inspect-*.req.used"))
    require(0 < len(paths) == int(accepted[0])-1 < 40, "wrong command count")
    verbs = []
    for i,p in enumerate(paths,1):
        require(re.fullmatch(rf"inspect-{i:03}-\d+\.req\.used", p.name) and
                0 < p.stat().st_size < 256, "missing or duplicate command")
        words = p.read_text(encoding="ascii").split()
        require(words and all(w.isdecimal() for w in words[1:]), "invalid command")
        if words[0]!="CAPTURE":
            verbs.append(words[0])
    require(verbs==VERBS, "trainer or unsupported route")
    return frame


def uploads(folder, accepted, last):
    d = identity.draws
    known, garage, player, other = identity.generations(
        list(d.table(folder/"core-copy.csv")), list(d.table(folder/"core-bounds.csv")))
    frames = []
    previous = 0
    with (folder/"core-draw.csv").open("rb") as f:
        for draw in d.samples(f, closed=True):
            _, k, _ = draw.stamp
            require(k > previous, "draw sequence")
            previous = k
            if k<=accepted:
                continue
            seen, _ = identity.sparse(draw, known)
            require(not seen or seen=={8070:player}, "foreign mesh or trainer draw after acceptance")
            if seen and k<=last:
                frames.append(k)
    require(len(frames)>=2, "insufficient sampled draws")
    return player, frames


def seat_copy(record, view, previous_qpc, native):
    require(all(int(record[key])==view[key] for key in ("coreFrame","qpc","frequency","intervalId",
            "writeQpc","readQpc","clean")) and int(record["sourceQpc"])==previous_qpc and
            int(record["source"])==view["coreFrame"]-1 and record["flat"]=="1", "mixed seat interval")
    # Solo draw was deliberately recorded ONLY on scene-audit.tsv.
    require(not any(int(record[k]) for k in ("generation","ticket","submission","bindQpc",
            "beginQpc","endQpc","submitQpc","ordered","mode")) and
            not record["draw"] and not record["lens"], "unexpected paired draw")
    original = scene.vector(record["original"],13)
    require(max(movement.compare(original, native))<=.001 and
            all(abs(float(record[key].split(",")[-1])-.7853982)<.001
                for key in ("original","readback")), "unexpected native optics")


def transition(rows, frame):
    def view(r):
        return dict(frame=r["frame"], sequence=r.get("read_sequence"), reason=r["reason"],
                    matches=r["matches"], errors=r.get("errors",{}),
                    view_inverse=r.get("view_reciprocal",False),
                    projection_inverse=r.get("projection_reciprocal",False))
    require(all(k in rows for k in (frame-1,frame,frame+1)), "missing transition sample")
    return [view(rows[k]) for k in (frame-1,frame,frame+1)]


def audit(folder, control=False):
    def stamp():
        paths = sorted(p for p in folder.iterdir() if p.suffix in
                       {".tsv",".log",".csv",".used",".lock",".ac6hud"} or p.name=="core-joints.txt")
        return [(p.name,s.st_size,s.st_mtime_ns,s.st_ino) for p in paths for s in (p.stat(),)]
    start = stamp()
    accepted = route(folder)
    base,_,events = static.timeline(folder,control)
    require(base>accepted, "bad combat boundary")
    cameras, applied, optical = static.camera_check(folder,base,events,control,not control)
    generation, sparse = uploads(folder,accepted,max(cameras))
    result = dict(session=folder.name, mode="solo-native" if control else "solo-static",
                  sparse_8070=len(sparse), sparse_1010=0, generation=generation,
                  optical=optical, owner_known=False, camera_proven=False, xr_authorized=False,
                  marker_authorized=False, live_publish=False)
    if control:
        require(not any((folder/f).exists() for f in ("scene-audit.tsv","seat-views.tsv",
                "core-actors.tsv","pose-access.tsv")), "not a legacy control")
        require(start==stamp(),"changed control")
        return result
    joined = timing.audit(folder, target_camera=True)
    dense = b.audit(folder)
    scene_stats, observations = scene.audit(folder)
    frames = set(range(base+2,max(cameras)+1))
    views,_,_ = timing.read_views(folder/"view-timing.tsv", timing.cameras(folder/"manual-camera.tsv"), True)
    actors = dict(b.groups(folder/"core-actors.tsv", b.ACTORS))
    slots = dict(b.groups(folder/"core-actors-b5.tsv", b.BRANCHES))
    times = movement.indexed(timing.read(folder/"core-actor-timing.tsv",timing.ACTOR),"coreFrame")
    probes = movement.indexed(movement.table(folder/"seat-probe.tsv"), "frame")
    commands = movement.indexed(movement.table(folder/"seat-views.tsv"), "coreFrame")
    draw = movement.indexed(observations, "frame")
    require(set(times)==set(actors)==set(slots)==set(draw)==frames and
            set(commands)==set(applied) and joined["joined_draws"]==len(frames) and
            dense["complete_frames"]=={"8070":len(frames)} and
            not dense["paired_complete_frames"], "missing or mixed intervals")
    eye = mount.bind(folder/"core-joints.txt")[0]
    distances = []
    for k in sorted(frames):
        require(len(actors[k])==1 and times[k]["model"]=="8070" and times[k]["paired"]=="0"
                and not draw[k]["paired"], f"unexpected trainer F{k}")
        continuity.solo_sample(actors[k][0],slots[k],(generation,2),None)
        root = mount.basis(slots[k][0], b.B4)
        probe = movement.pose(probes[k])
        error, axis = movement.compare((mount.point(root, eye),*root[1:]),probe)
        require(max(error,axis)<=.0001, f"B4 disagreement F{k}")
        distances.append(1000*error)
        if k in commands:
            seat_copy(commands[k],views[k],int(cameras[k-1]["qpc"]),movement.pose(cameras[base]))
    restored = max(applied)+1
    result.update(b4_mm=movement.stats(distances), scene=scene_stats,
                  first_seat=transition(draw,min(applied)), restored=transition(draw,restored))
    require(start==stamp(), "changed capture")
    return result


if __name__=="__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder",type=Path)
    parser.add_argument("--control",action="store_true")
    args = parser.parse_args()
    try:
        print(json.dumps(audit(args.folder,args.control),allow_nan=False,indent=2))
    except (ValueError, KeyError, OSError, StopIteration, csv.Error, struct.error) as exc:
        parser.error(str(exc))
