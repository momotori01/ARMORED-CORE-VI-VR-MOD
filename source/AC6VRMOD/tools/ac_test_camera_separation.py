"""AC TEST planning only. Replay saved positions and poses, never inject input or select a live camera."""
import argparse
import csv
import json
import math
from pathlib import Path
import sys

sys.path.insert(0,str(Path(__file__).resolve().parent))
import ac_test_marker_alignment as m
import ac_test_view_span as span
from ac_test_actor_branches import rigid,B4,B5,require

# Two 1-px hypothetical uncertainties plus the distance between the two
# observed P offsets. This is a planning criterion, never a certification.
MARGIN=2.+math.hypot(.25,1/3)


def disjoint(a,b):
    require(a and b and all(len(x)==2 and all(map(math.isfinite,x)) for x in [*a,*b]),"empty/nonfinite")
    return min(math.dist(x,y) for x in a for y in b)


def distance_sets(cameras,points):
    """Hold geometry at k fixed. Vary only which original view projects it."""
    pixels=[]
    depths=[]
    for camera in cameras:
        xy=[]
        for point in points:
            if m.dot(m.sub(point,camera[9:12]),camera[6:9])<=.001:
                return None
            uv,z=m.project(camera,point)
            if not (0<=uv[0]<1920 and 0<=uv[1]<1080):
                return None
            xy.append(uv)
            depths.append(z)
        pixels.append(xy)
    before,after,outer=(disjoint(pixels[i],pixels[j]) for i,j in ((0,1),(1,2),(0,2)))
    return dict(previous=before,next=after,outer=outer,min_gap=min(before,after,outer),
                separates=min(before,after,outer)>MARGIN,depth=depths[len(points)],
                xy=pixels[1][0],prior_xy=pixels[0][0],next_xy=pixels[2][0])


def geometry(folder,refs):
    bind=m.bind_spine(folder)
    def read(name):
        with (folder/name).open("r",encoding="ascii",newline="") as f:
            yield from csv.DictReader(f,delimiter="\t")
    players={}
    trainers={}
    for r in read("core-actors.tsv"):
        if r["model"]=="8070" and r["valid"]==r["paired"]=="1" and r["reason"]=="b4":
            k=int(r["coreFrame"])
            require(k not in players,"duplicate player sample")
            players[k]=r["sample"]
        elif (r["model"]=="1010" and r["valid"]==r["paired"]==r["gbuffer"]=="1" and
              r["reason"]=="b4" and int(r["validB4"])>0):
            k=int(r["coreFrame"])
            require(k not in trainers,"duplicate trainer draw")
            trainers[k]=r
    result={}
    for row in read("core-actors-b5.tsv"):
        k=int(row["coreFrame"])
        if not (row["model"]=="1010" and row["slot"]==row["index"]=="13" and
                row["status"]=="rigid" and row["paired"]==row["hypothesisOnly"]=="1" and
                players.get(k)==row["sample"]):
            continue
        require(k not in result and k in trainers and trainers[k]["sample"]==row["sample"]
                and trainers[k]["lod"]==row["lod"] and
                math.dist(rigid(row,B4),rigid(trainers[k],B4))<.001,"inconsistent trainer sample")
        points=[]
        for name,fields in (("b4",B4),("b5_slot13",B5)):
            transform=rigid(row,fields)
            for r in refs:
                require(r["session"]!=folder.name and not r["seat"],"self reference")
                local=m.add(bind,r["anchors"][name]["local_delta"])
                points.append(m.add(transform[:3],m.world(m.axes(transform[3:]),local)))
        result[k]=points
    return result


def timed(rows,target):
    # SeatHudWindow is a one-shot: arm at first seated Present, sample on next.
    require(4000<=target<=8899,"outside existing window")
    previous=None
    for k,r in sorted(rows.items()):
        if previous is not None and (k!=previous+1 or r["qpc"]<=rows[previous]["qpc"] or
                                     r["ms"]<rows[previous]["ms"]):
            return None
        previous=k
        if r["ms"]<target:
            continue
        nxt=rows.get(k+1)
        if (r["ms"]-target>100 or not nxt or not 0<=nxt["ms"]-r["ms"]<=100 or
                nxt["ms"]>=9000 or nxt["qpc"]<=r["qpc"]):
            return None
        return k+1
    return None


def baseline(rows,k):
    # Camera-only potential, with no imputation of a missing actor position.
    if not k or any(t not in rows for t in (k-1,k,k+1)):
        return None
    trio=[rows[t] for t in (k-1,k,k+1)]
    if not all(a["qpc"]<b["qpc"] and 0<=b["ms"]-a["ms"]<=100 for a,b in zip(trio,trio[1:])):
        return None
    return min(abs(r["pose"][9]-trio[1]["pose"][9]) for r in (trio[0],trio[2]))


def inspect(folder):
    folder=Path(folder).resolve()
    moving=(folder/"seat-views.tsv").is_file()
    paths=[folder/f for f in ("core-actors.tsv","core-actors-b5.tsv","manual-camera.tsv","core-joints.txt")]
    if moving:
        paths.extend(folder/f for f in ("seat-views.tsv","view-timing.tsv"))
        paths.extend(folder/f for f in ("AC6VR.log","seat-probe.tsv","core-actor-timing.tsv"))
        if (folder/"scene-audit.tsv").is_file():
            paths.append(folder/"scene-audit.tsv")
    def stamps():
        return [(s.st_size,s.st_mtime_ns) for s in (p.stat() for p in paths)]
    start=stamps()
    refs=[m.inspect(folder.parent/n) for n in (m.A,m.B)]
    points=geometry(folder,refs)
    values={}
    last=0
    for row in m.HUD["read_rows"](folder/"manual-camera.tsv"):
        k=int(row["coreFrame"])
        require(k>last,"duplicate camera")
        last=k
        if row["valid"]==row["reads"]==row["writes"]=="1":
            values[k]=dict(ms=int(row["ms"]),qpc=int(row["qpc"]),pose=[float(row[x]) for x in span.CAM])
    rows={}
    if moving:
        validation=span.inspect(folder)
        require(validation["input_intervals"]>0,"no seat interval")
        for row in m.HUD["read_rows"](folder/"seat-views.tsv"):
            k=int(row["coreFrame"])
            if k in validation["rejected"] or k not in values:
                continue
            require(int(row["qpc"])==values[k]["qpc"] and int(row["source"])==k-1 and
                    k-1 in values and int(row["sourceQpc"])==values[k-1]["qpc"],"stale receipt")
            rows[k]=dict(values[k],pose=list(map(float,row["original"].split(","))),
                         ordered=row["ordered"]=="1")
        require(rows,"no accepted original camera")
    else:
        rows=values
    eligible={}
    for k in sorted(points.keys() & rows.keys()):
        if k-1 not in rows or k+1 not in rows or (moving and
                (not rows[k]["ordered"] or not 5000<=rows[k]["ms"]<9000)):
            continue
        tri=[rows[t] for t in (k-1,k,k+1)]
        if any(not (a["qpc"]<b["qpc"] and 0<=b["ms"]-a["ms"]<=100)
               for a,b in zip(tri,tri[1:])):
            continue
        cameras=[r["pose"] for r in tri]
        for c in cameras:
            span.E["valid_pose"](c)
        item=distance_sets(cameras,points[k])
        if item:
            c=cameras[1]
            item.update(frame=k,ms=tri[1]["ms"],position=c[9:12],
                        yaw=math.degrees(math.atan2(c[6],-c[8])),
                        pitch=math.degrees(math.asin(max(-1,min(1,c[7])))))
            eligible[k]=item
    result=dict(session=folder.name,source="pre_write" if moving else "manual_readback",
                threshold=MARGIN,compared=len(eligible),separated=sum(x["separates"] for x in eligible.values()),
                analysis_only=True,eligible_for_projection=False,camera_proven=False,live_publish=False)
    if eligible:
        result.update(best=max(eligible.values(),key=lambda x:x["min_gap"]),
                      depth_range=[fn(x["depth"] for x in eligible.values()) for fn in (min,max)])
        chosen=[x for x in eligible.values() if x["separates"]]
        if chosen:
            result["depth_examples"]=[fn(chosen,key=lambda x:x["depth"]) for fn in (min,max)]
    if moving:
        result["timers"]={}
        for target in (5100,5110,5120,5125,5130,5140,5150,5200,5700,5890,5900,5910,5920,5930,
                       6000,6800,7400,7690,7700,7710,7720,8300):
            k=timed(rows,target)
            result["timers"][target]=dict(frame=k,sample_ms=rows[k]["ms"] if k else None,
                paired=k in points,gap=eligible.get(k,{}).get("min_gap"),min_dx=baseline(rows,k))
        result["maximum_lateral"]=max((abs(r["pose"][9]) for r in rows.values()),default=None)
        result["last_pair_ms"]=max((rows[k]["ms"] for k in points.keys() & rows.keys()),default=None)
    require(start==stamps(),"recording changed")
    return result,eligible


if __name__=="__main__":
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument("folder",type=Path)
    args=cli.parse_args()
    try:
        print(json.dumps(inspect(args.folder)[0],indent=2,allow_nan=False))
    except (ValueError,OSError,TypeError,KeyError,IndexError,csv.Error) as e:
        cli.error(str(e))
