"""Read-only 8070 layout and side silhouette audit. Never emits draw permissions or a mask."""
import argparse
import csv
from collections import Counter,defaultdict
import json
import math
from pathlib import Path
import sys
import numpy as np
from PIL import Image

sys.path.insert(0,str(Path(__file__).resolve().parent))
import core_visibility_audit as visibility
import core_part_links as links
import core_part_audit as parts
import ac_test_hud_draws as hud

require=links.require
CORE={key:i for key,(m,i) in visibility.patterns.items() if m==8070}
EXPECTED={"Gbuf":{0,1,2,3},"Velo":{0,1,2,3},"depth8192":{0,1,2,3},"pre":{0,1,3}}


def pass_key(r):
    require(links.ints(r,"modelHint ownerKnown incomplete partial uploadLinked suppressed targetKnown viewKnown")
            ==(8070,0,0,0,1,0,1,1),"unresolved visibility")
    n,w,h,fmt,z,d,df=links.ints(r,"rtCount rtW rtH rtFmt depthW depthH depthFmt")
    vs,ps=r["vs"],r["ps"]
    vp=tuple(float(r[k]) for k in ("vx","vy","vw","vh"))
    if (vs,ps,n,w,h,z,d,df)==("Dpt","unknown",0,0,0,8192,8192,53):
        require(all(math.isfinite(a) for a in vp) and min(vp[:2])>=0 and
                0<vp[2]==vp[3] and max(vp[:2])+vp[2]<=8192,"depth viewport")
        return "depth8192"
    require((w,h,z,d,df)==(1920,1080,1920,1080,19) and vp==(0,0,1920,1080),"wrong surface")
    if (vs,ps,n,fmt) in (("Dpt","unknown",5,24),("DptA","DptA",5,24)):
        return "pre"
    require((vs,ps,n,fmt) in (("Gbuf","Gbuf",5,24),("Velo","Velo",1,34)),"unknown pass")
    return vs


def family(draws,observed,generation):
    # Deliberately reject duplicate or additional views. Not a general renderer rule.
    groups=defaultdict(set)
    variants=set()
    selected={key:r for key,r in draws.items() if int(r["vb"])==generation}
    require(set(selected)==set(observed),"unjoined generation")
    for key,row in selected.items():
        vis=observed[key]
        part=CORE.get(links.shape(row))
        require(row["truncated"]=="0" and links.packed(row) and part is not None and vis["levelIndex"]=="0" and
                int(vis["generation"])==generation and int(vis["part"])==part and
                links.key(vis)==links.key(row)==key,"mixed draw")
        kind=pass_key(vis)
        require(part not in groups[kind],"duplicate pass")
        groups[kind].add(part)
        if kind=="pre":variants.add(vis["vs"])
    require(groups==EXPECTED and len(variants)==1,"incomplete or mixed 8070 profile")
    return variants.pop()


def layout(d):
    known=links.uploads(list(links.read(d,"core-copy.csv")),list(links.read(d,"core-bounds.csv")))
    b5=list(links.read(d,"core-actors-b5.tsv"))
    missing,_=visibility.pairing(d,b5)
    actors=defaultdict(lambda:defaultdict(list))
    for row in b5:
        actors[int(row["coreFrame"])][int(row["model"])].append(row)
    def grouped(name):
        data=defaultdict(dict)
        for r in links.read(d,name):
            k=links.key(r)
            if k[1] not in actors:continue
            require(k not in data[k[1]],"duplicate draw key")
            data[k[1]][k]=r
        return data
    draws,vis,other=map(grouped,("core-draw.csv","core-visibility.tsv","core-part-links.tsv"))
    count=Counter()
    pre=Counter()
    for f,rows in draws.items():
        if f in missing:
            count["unpaired_skipped"]+=1
            continue
        require(set(actors[f])=={8070,1010},"unpaired actor")
        for model,parts_at_frame in actors[f].items():
            refs={(int(x["generation"]),int(x["ticket"])) for x in parts_at_frame}
            require(len(refs)==1 and all(x["paired"]==x["hypothesisOnly"]=="1" and
                    x["ownerKnown"]=="0" for x in parts_at_frame),"ambiguous actor")
            g,t=refs.pop()
            require(g in known and known[g][0]==model and known[g][1]<f and t>0,"unlinked upload")
        root=actors[f][8070][0]
        g=int(root["generation"])
        require(len({k[0] for k in rows})==1 and all(r["truncated"]=="0" for r in rows.values()),
                "incomplete frame")
        selected={k:r for k,r in vis[f].items() if r["modelHint"]=="8070"}
        variant=family(rows,selected,g)
        for k,r in rows.items():
            if int(r["vb"])!=g:
                require(not (links.packed(r) and links.shape(r) in CORE),"ambiguous core elsewhere")
                count["non_core_draws"]+=1
        peers=defaultdict(list)
        for key,r in other[f].items():
            require(key in rows and key not in selected and r["ownerKnown"]==r["suppressed"]=="0" and
                    int(r["generation"])!=g and (r["generation"],r["offset"])==
                    (rows[key]["vb"],rows[key]["vb_offset"]),"part overlap")
            if r["validB4"]=="1" and r["incomplete"]=="0":
                peers[int(r["offset"])].append(r)
        # Other geometry can share an identical B4 transform and the same shader family.
        for row in peers.get(81808,[]):
            if max(abs(a-b) for a,b in zip(links.matrix(row),links.matrix(root,True)))<=.000002:
                count["other_with_same_b4"]+=1
        count["paired_frames"]+=1
        count["core_draws"]+=len(selected)
        count["other_parts"]+=len(other[f])
        pre[variant]+=1
    require(count["paired_frames"]>0,"no paired visibility")
    return dict(counts=count,prepass=pre)


def pass_lists(d):
    out=[]
    for path in sorted(d.glob("hud-passes-*.tsv")):
        meta,rows=hud.load(path)
        require(len(rows)==meta["rows"] and meta["dropped"]==0,"partial HUD list")
        matches=[]
        for row in rows:
            if row["kind"]!="indexed" or not row["vs"].startswith("P[ACParts]"):continue
            signature=links.ints(row,"off0 stride0 first count")
            if signature not in CORE:continue
            require(row["vb0"]==row["ib"] and int(row["vb0"])>0 and
                    links.ints(row,"instances indexSize ibOffset base firstInstance")== (1,2,0,0,0),
                    "unknown indexed draw")
            if "_Gbuf_" in row["vs"]:
                matches.append((CORE[signature],int(row["vb0"]),row["vs"]))
        require(sorted(x[0] for x in matches)==[0,1,2,3] and len({x[1] for x in matches})==1,
                "missing or ambiguous local G-buffer")
        out.append(dict(frame=meta["coreFrame"],qpc=meta["qpc"],matched=meta["matched"],
                        local_vb=matches[0][1],shader_by_part={a:c for a,b,c in matches},
                        generation_joined=False))
    return out


def edge_test(box,pose,eye,focal,edge):
    # Rigid bind hypothesis only. For a one-sided box these two inequalities
    # apply to every point in it, including convex combinations of vertices.
    points=(parts.corners(box)@pose[1:]+pose[0]-eye[0])@eye[1:].T
    x,y,z=points.T
    require(np.isfinite(points).all() and z.max()>0 and (x.min()>0 or x.max()<0),"not one-sided")
    side=0 if x.max()<0 else 1
    nearest=float(abs(x).min())
    far=float(z.max())
    below=max(0.,float(-y.min()))
    max_inward=320-focal*nearest/far
    # Conservative even for ±2 px around the measured image transition.
    samples=[]
    for v,u in edge[side]:
        lateral=320-u+2
        require(0<u<320 and 0<v<360,"bad silhouette")
        max_y=180+below*lateral/nearest
        samples.append(dict(y=v,inward=u,beyond_width=u-2>max_inward,
                            below_limit=v-2>max_y,lowest_possible_y=max_y))
    return dict(side=("left","right")[side],nearest_lateral_m=nearest,far_m=far,
                max_inward=max_inward,samples=samples)


def measured_edges(d,image,edges):
    # Check only the actual grayscale transition. Never count an interpolated edge alone.
    with Image.open(d/f"manual-{image:04}.ppm") as im:
        gray=np.asarray(im,dtype=float).mean(-1)
    results=[]
    for img,predicted in zip((gray,gray[:,::-1]),edges):
        samples=[]
        for v in (90,150,180,220,250,270,280,340,350):
            u=int(round(predicted[v]))
            contrast=img[v-1:v+2,u-2].mean()-img[v-1:v+2,u+1].mean()
            if contrast>=22:samples.append((v,u))
        results.append(samples)
    return results


def socket_overlap(d,root,pose,box):
    # B4 bind convention from core_training_pose. Inclusion is not a skin association.
    rows=[r.split()[1:] for r in (d/"core-joints.txt").read_text("ascii").splitlines()
          if r.startswith("8070 ")]
    require(len(rows)==1 and len(rows[0])==18,"missing bind points")
    raw=np.array(rows[0],dtype=float).reshape(6,3)
    require(np.isfinite(raw).all() and abs(raw).max()<20,"invalid bind points")
    joints=raw[4:]*np.array([-1.,1.,-1.])
    coords=(joints@root[1:]+root[0]-pose[0])@pose[1:].T
    return [name for name,point in zip(("L_ArmJoint","R_ArmJoint"),coords)
            if np.all((point>=box[0])&(point<=box[1]))]


def silhouettes(d):
    replay=parts.replay(d,cabin={})
    scene=parts.unique(parts.stream(d,"scene-audit.tsv"),lambda r:int(r["coreFrame"]))
    cams=parts.unique(parts.stream(d,"manual-camera.tsv"),lambda r:int(r["coreFrame"]))
    shots=parts.unique(parts.stream(d,"manual-frames.tsv"),lambda r:int(r["coreFrame"]))
    peers=parts.unique(parts.stream(d,"core-part-links.tsv"),parts.key)
    reports=[]
    by_frame={x["frame"]:x for x in replay["records"]}
    for f,shot in shots.items():
        if parts.camtype(cams[f])!="7.2606":continue
        edges=parts.edges(d,cams[f],shot)
        if edges is None:continue
        frame=by_frame.get(f)
        samples=measured_edges(d,int(shot["image"]),edges)
        proof=dict(frame=f,image=int(shot["image"]),qpc=int(shot["qpc"]),edge_samples=samples,
                   simultaneous_part_sample=frame is not None,shape_test=None)
        reports.append(proof)
        if not frame or not frame.get("exactImage") or not frame.get("lowContour"):continue
        proof["paired"]=frame["paired"]
        if not frame.get("passComplete") or frame["issues"]:continue
        shapes=frame["candidates"]
        if not all(i in shapes and "bindLocal" in shapes[i] for i in (152128,1064192,303728)):continue
        s=scene[f]
        require(s["qpc"]==cams[f]["qpc"] and int(s["source"])==f-1 and
                s["ordered"]=="1" and int(s["generation"])==shapes[303728]["generation"] and
                s["viewInverse"]==s["projectionInverse"]=="1" and s["stage"]=="5" and
                int(s["endQpc"])<int(s["writeQpc"])<int(s["readQpc"])<int(s["qpc"]),
                "wrong scene clock")
        prev=parts.matrix(cams[f-1])
        raw=np.array(list(map(float,s["inversePose"].split(",")))).reshape(4,3)
        eye=raw[[3,0,1,2]]
        require(np.max(abs(eye-prev))<.0001 and abs(float(s["focalY"])-1/math.tan(math.pi/8))<.0001,
                "camera mismatch")
        tests={}
        roots=[parts.matrix(r,"b4") for r in parts.stream(d,"core-actors-b5.tsv")
               if int(r["coreFrame"])==f and r["model"]=="8070" and r["slot"]=="8"]
        require(len(roots)==1,"missing root")
        for off in (152128,1064192):
            obj=shapes[off]
            pose=parts.matrix(peers[tuple(obj["draw"])])
            tests[off]=edge_test(
                np.asarray(obj["bindLocal"]),pose,eye,180*float(s["focalY"]),samples)
            tests[off]["bind_sockets_inside"]=socket_overlap(d,roots[0],pose,np.asarray(obj["bindLocal"]))
        proof.update(shape_test=tests,other_81808_draws=frame["observed"][81808]["rows"],
                     camera_in_core_box=shapes[303728]["bindOnly"]["eyeInBox"])
    return reports


def audit(d,solo=False):
    def stamp():
        return sorted((p.name,s.st_size,s.st_mtime_ns) for p in d.iterdir() if p.is_file() for s in [p.stat()])
    before=stamp()
    out=dict(session=d.name,owner_known=False,pixel_owner=None,suppression_authorized=False,
             live_publish=False,rigid_bind_only=True)
    if not solo:
        out.update(layout=layout(d),hud_layout=pass_lists(d))
    out["silhouettes"]=silhouettes(d)
    require(before==stamp(),"record changed")
    return out


if __name__=="__main__":
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument("session",type=Path)
    cli.add_argument("--geometry-only",action="store_true")
    args=cli.parse_args()
    try:
        print(json.dumps(audit(args.session,args.geometry_only),indent=2,allow_nan=False))
    except (OSError,ValueError,KeyError,csv.Error,StopIteration,IndexError) as exc:
        cli.error(str(exc))
