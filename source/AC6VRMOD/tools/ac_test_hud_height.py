"""One measured trainer capture at a time. No offsets, inferred depth or live approval."""
import argparse
import csv
import json
import math
from pathlib import Path
import struct
import sys

sys.path.insert(0,str(Path(__file__).resolve().parent))
import ac_test_native_ray as ray

m, require = ray.marker, ray.require
JOINTS = ("BD_Root","Spine1","Neck","Head","L_ArmJoint","R_ArmJoint")


def bind_points(path):
    rows = [r.split()[1:] for r in path.read_text("ascii").splitlines() if r.startswith("1010 ")]
    values = list(map(float,m.single(rows,"trainer joints")))
    require(len(values)==18 and all(math.isfinite(x) and abs(x)<20 for x in values),"invalid bind")
    # Same local-to-draw handedness as ac_test_marker_alignment.bind_spine.
    points = [values[i:i+3] for i in range(0,18,3)]
    return {name:[-x,y,-z] for name,(x,y,z) in zip(JOINTS,points,strict=True)}


def measure(camera, marker, point):
    """Intersect the observed ray with the plane through each landmark normal to camera forward."""
    require(len(marker)==2 and 0<=marker[0]<1920 and 0<=marker[1]<1080 and len(point)==3 and
            all(map(math.isfinite,point)), "invalid source observation")
    ray.span.E["valid_pose"](camera)
    pixel,z=m.project(camera,point)
    hit=ray.unproject(camera,marker,[0.,0.],z)
    x=hit["point"]
    projected,depth=m.project(camera,x)
    require(math.dist(marker,projected)<.001 and abs(depth-z)<.0001,"failed camera roundtrip")
    diff=m.sub(x,point)
    # Signed Y derivative per vertical pixel, with the horizontal coordinate and depth held fixed.
    slope=-camera[4]*z/m.optics(camera)
    return dict(anchor=point, anchor_px=pixel, depth=z, at_depth=x,
                ray_minus_anchor=diff, distance=math.dist(x,point), dY_per_pixel=slope)


def sources(folder,h):
    k=h["frame"]
    if not h["seat"]:
        return {k:h["camera"]}
    require((folder/"seat-views.tsv").is_file(),"no original-camera receipt")
    rows=ray.vp.scene.movement.indexed(ray.vp.scene.movement.table(folder/"seat-views.tsv"),"coreFrame")
    trio=ray.adjacent(rows,k,ray.span.inspect(folder),h["qpc"])
    require(math.dist(list(map(float,rows[k]["readback"].split(","))),h["camera"])<.0001,
            "unmatched seat camera")
    cameras={}
    for row in trio:
        c=list(map(float,row["original"].split(",")))
        ray.span.E["valid_pose"](c)
        cameras[int(row["coreFrame"])]=c
    return cameras


def audit(folder):
    folder=folder.resolve()
    def stamp():
        return {p.name:(s.st_size,s.st_mtime_ns,s.st_ino) for p in folder.iterdir()
                if p.is_file() for s in (p.stat(),)}
    before=stamp()
    h=m.inspect(folder)
    k=h["frame"]
    cams=sources(folder,h)
    c=cams[k]
    require(all(abs(camera[-1]-c[-1])<.0001 for camera in cams.values()),"camera cut")
    def row(file,key):
        return m.single([r for r in m.HUD["read_rows"](folder/file) if int(r[key])==k],file)
    ref=row("seat-probe.tsv","frame")
    camera=row("manual-camera.tsv","coreFrame")
    require(int(ref["qpc"])==int(camera["qpc"])==h["qpc"] and
            ref["valid"]==ref["unitsPerMetre"]==camera["valid"]==camera["reads"]==camera["writes"]=="1"
            and ref["model"]=="8070" and ref["ownerKnown"]==ref["xrTime"]=="0" and
            math.dist([float(camera[key]) for key in ray.span.CAM],h["camera"])<.0001,
            "wrong scale, pose, or capture stamp")
    with (folder/"display.ac6hud").open("rb") as f:
        schema=m.HUD["RET"]["HEADER"]
        hz=schema.unpack(f.read(schema.size))[9]
    require(hz>0,"bad frequency")
    if h["seat"]:
        require(int(row("seat-views.tsv","coreFrame")["frequency"])==hz, "mixed camera clock")
    b4,b5,actor=m.actors(folder,k,h["qpc"],hz)
    require(actor==h["actor"],"actor changed")
    bind=bind_points(folder/"core-joints.txt")
    # Only slot 13 is evidenced here. Never use it as the animation of every joint.
    world={name:m.add(b4[:3],m.world(m.axes(b4[3:]),p)) for name,p in bind.items()}
    skin=m.add(b5[:3],m.world(m.axes(b5[3:]),bind["Spine1"]))
    require(math.dist(world["Spine1"],h["anchors"]["b4"]["point"])<1e-6 and
            math.dist(skin,h["anchors"]["b5_slot13"]["point"])<1e-6, "bind frame mismatch")
    center=h["marker"]
    def evaluate(p):
        return measure(c,center,p)
    rigid={name:evaluate(p) for name,p in world.items()}
    candidate=evaluate(skin)
    a,b=rigid["Spine1"],candidate
    require(before==stamp(),"changing session")
    return dict(session=h["session"],frame=k,qpc=h["qpc"],marker=center,actor=actor,
                source="pre_override_output" if h["seat"] else "native_display_header",
                camera=c, b4_bind=rigid,b5_slot13_spine_hypothesis=candidate,
                transform_origins=dict(b4=evaluate(b4[:3]),b5_slot13=evaluate(b5[:3])),
                depth_choice_y_difference=abs(a["at_depth"][1]-b["at_depth"][1]),
                opposite_y_signs=a["ray_minus_anchor"][1]*b["ray_minus_anchor"][1]<0,
                camera_timing_check={f:measure(cam,center,skin)["at_depth"] for f,cam in cams.items()},
                analysis_only=True,depth_measured_from_hud=False,source_camera_proven=False,
                target_identity_verified=False,projection_authorized=False,live_publish=False)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder",type=Path)
    args=parser.parse_args()
    try:
        print(json.dumps(audit(args.folder),allow_nan=False,indent=2))
    except (ValueError,KeyError,IndexError,StopIteration,struct.error,csv.Error,OSError) as exc:
        parser.error(str(exc))
