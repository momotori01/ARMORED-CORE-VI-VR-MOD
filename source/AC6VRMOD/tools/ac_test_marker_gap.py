"""Offline veto test for a paired turn followed by missing trainer draws. No HUD output."""
import argparse
from collections import defaultdict, Counter
import csv
import json
import math
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ac_test_marker_turn as turn
from ac_test_marker_alignment import HUD, ACT, project, require, single
from ac_test_vp_projection import reconcile, project as scene_project, vp


def classify(stamp, pair, reticle, distance, visible=None):
    """These observations can veto reassignment. They cannot grant a world marker."""
    if pair != stamp or not stamp:
        reason = "ui_without_pair" if reticle and distance else "no_current_pair"
    elif visible is False:
        reason = "not_visible"
    elif not reticle:
        reason = "no_current_reticle"
    else:
        reason = "target_identity_unproven"
    return dict(reason=reason, preserve_native=True, suppress=False, transfer=False)


def image_flags(data):
    # Only the measured 640x360 AC TEST layout. Search red support, then
    # require both outer arcs, central ink and a separate high-contrast line.
    head = b"P6\n640 360\n255\n"
    require(data.startswith(head) and len(data)==len(head)+640*360*3, "preview format")
    def rgb(x,y):
        offset=len(head)+3*(640*y+x)
        return data[offset:offset+3]
    points=[]
    for y in range(170,195):
        for x in range(256,384):
            r,g,b=rgb(x,y)
            if r-max(g,b)>40:
                points.append((x,y))
    if not 45<=len(points)<=110:
        return None
    xs,ys=zip(*points)
    left,right=min(xs),max(xs)
    if not (37<=right-left<=41 and max(ys)-min(ys)>=22):
        return None
    x=(left+right+1)//2
    if not all(sum(a<=u-x<b for u,v in points)>=6 for a,b in ((-21,-13),(-12,12),(13,21))):
        return None
    # Contrast evidence only. Never infer a distance or OCR from a preview.
    counts=[sum(min(rgb(j,y))>160 for j in range(x-10,x+11)) for y in range(204,210)]
    contrast=[]
    for offset in (-8,-3,2,7):
        area=[min(rgb(j,y)) for y in range(204,210) for j in range(x+offset,x+offset+5)]
        contrast.append(max(area)-min(area))
    text=all(v>=3 for v in counts[2:5]) and max(*counts[:2],counts[-1])<=1 and min(contrast)>=70
    return dict(center_x=(left+right+1)/2, red_samples=len(xs), distance_like=text,
                light_counts=counts, min_contrast=min(contrast))


def trace(path, k, qpc, matched):
    with path.open(encoding="utf-8-sig") as f:
        meta=dict(item.split("=") for item in next(f).removeprefix("# ").split())
        rows=list(csv.DictReader(f,delimiter="\t",strict=True))
    require((int(meta["coreFrame"]),int(meta["qpc"]),int(meta["matched"]))==(k,qpc,matched)
            and len(rows)==int(meta["rows"]) and meta["dropped"]=="0", "HUD log mismatch")
    ranks=[94,95,96,110,111]
    group=[single([r for r in rows if r["ordinal"]==str(i) and r["w"]=="1920" and
                   r["h"]=="1080" and r["fmt"]=="28" and r["back"]=="0"],str(i)) for i in ranks]
    require(len({(r["list"],r["rt"]) for r in group})==1, "multiple HUD groups")
    result={}
    for i,r in zip(ranks,group):
        digest=re.search(r"b0\.0=\d+@\d+:observed:64:0:([a-f0-9:]+);",r["constantChanges"])
        require(digest and r["rt0WriteMask"]=="15","incomplete command evidence")
        result[i]=dict(shape=[r[key] for key in ("kind","pso","input","count","instances","stride0",
                       "topology","vsCB01","psCB01")], b0=digest[1])
    return result


def audit(folder):
    def state():
        return {p.name:(s.st_size,s.st_mtime_ns,s.st_ino) for p in folder.iterdir()
                if p.is_file() for s in [p.stat()]}
    initial=state()
    start=turn.audit(folder)
    require(start["trainer_matrix_verified"],"no trainer comparison at the reticle")
    first=start["frame"]
    def grouped(name):
        g=defaultdict(list)
        for r in HUD["read_rows"](folder/(name+".tsv")):
            g[int(r["coreFrame"])].append(r)
        return g
    def unique(name):
        return {k:single(v,name) for k,v in grouped(name).items()}
    actors=grouped("core-actors")
    timing=grouped("core-actor-timing")
    pairs=unique("actor-b8")
    last=min(k for k in pairs if k>first)
    require(first+1<last and last-first<=4096,"no bounded gap")
    views,scene,seats=map(unique,("view-timing","scene-audit","seat-views"))
    photos,cameras=map(unique,("manual-frames","manual-camera"))
    def body(k):
        row=single([r for r in actors[k] if r["model"]=="1010" and r["gbuffer"]=="1"],"trainer")
        require(row["paired"]==row["valid"]=="1" and row["sample"]==pairs[k]["sample"] and
                row["lod"]==pairs[k]["lod"],"unconfirmed endpoints")
        return ACT["rigid"](row,ACT["B4"])
    # A counterfactual only. Never pass a previous pose into the classifier.
    require(body(first)==body(last),"endpoint poses differ, no stationary comparison")
    point=start["candidates"]["b4"]["point"]
    checks=[]
    expected=first
    previous=None
    for ids,values in vp.records(folder/"scene-vp.bin"):
        k=ids["coreFrame"]
        if not first<=k<=last:
            continue
        v,row=views[k],scene[k]
        q=ids["qpc"]
        require(k==expected and vp.eligible(row) and row["orientation"]=="1" and
                int(v["qpc"])==q==int(cameras[k]["qpc"]) and v["intervalValid"]=="1" and
                ids["frequency"]==10000000 and (not previous or vp.adjacent(previous,ids)),
                f"incomplete Present F{k}")
        expected,previous=k+1,ids
        m=vp.check_sample(ids,values,row,v)
        require(vp.residual(m["VP"],dict((name,a) for name,a,_ in vp.hypotheses(m))["relative"])
                <=vp.FIT,"unsupported projection")
        paired=k in pairs
        if paired:
            b=turn.b8.parse(pairs[k])
            require(turn.b8.compare(b,ids,timing[k],int(v["beginQpc"]))["numeric_equal"],"endpoint B8")
        else:
            player=single(timing[k],"solo timing")
            actor=single(actors[k],"solo actor")
            require(actor["model"]==player["model"]=="8070" and actor["paired"]==player["paired"]=="0"
                    and player["valid"]=="1" and player["sample"]==actor["sample"] and
                    all(int(player[j])==ids[j] for j in ("generation","ticket","submission","submitQpc"))
                    and int(v["beginQpc"])<=ids["bindQpc"]<=int(player["b4BeginQpc"])
                    <=int(player["b4EndQpc"])<=ids["beginQpc"]<=ids["endQpc"]
                    <=int(player["b5BeginQpc"])<=int(player["b5EndQpc"])<=ids["submitQpc"]<=q,
                    f"not a solo draw F{k}")
        conditional=scene_project(reconcile(m)[0],point,start["marker"])["status"]
        yaw=math.degrees(math.atan2(m["IV"][8],-m["IV"][10]))
        photo=None
        if k in photos:
            r=photos[k]
            require(int(r["qpc"])==q and r["frame"]==cameras[k]["frame"] and
                    r["ms"]==cameras[k]["ms"],"wrong preview time")
            num=int(r["image"])
            photo=image_flags((folder/f"manual-{num:04d}.ppm").read_bytes())
            if photo and k in seats:
                receipt=seats[k]
                require(int(receipt["qpc"])==q and int(receipt["intervalId"])==ids["intervalId"] and
                        int(receipt["source"])==k-1 and int(receipt["sourceQpc"])==int(views[k-1]["qpc"]),
                        "wrong native receipt")
                pixel,_=project(turn.pose(receipt["original"],True),point)
                photo.update(if_stationary_native_x=pixel[0]/3,
                             x_error_if_stationary=photo["center_x"]-pixel[0]/3)
        stamp=(k,q)
        verdict=classify(stamp,stamp if paired else None,k==first or bool(photo),
                         bool(photo and photo["distance_like"]))
        checks.append(dict(frame=k,qpc=q,paired=paired,yaw_deg=yaw,if_stationary=conditional,
                           preview_index=int(photos[k]["image"]) if k in photos else None,photo=photo,**verdict))
    require(expected==last+1,"missing recovery")
    refs=trace(folder/f"hud-passes-{first}.tsv",first,start["qpc"],1)
    later={}
    for name in folder.glob("hud-eligibility-*.tsv"):
        k=int(name.stem.split("-")[-1])
        if first<k<last:
            rows=trace(name,k,int(views[k]["qpc"]),0)
            later[k]={i:dict(shape_equal=refs[i]["shape"]==rows[i]["shape"],
                             b0_digest_equal=refs[i]["b0"]==rows[i]["b0"]) for i in refs}
    require(initial==state(),"session changed")
    gap=checks[1:-1]
    return dict(session=folder.name,first=first,reacquired=last,solo_frames=len(gap),
                solo_ms=(checks[-1]["qpc"]-gap[0]["qpc"])/10000,
                preview_samples=sum(c["preview_index"] is not None for c in gap),
                both_observed=sum(c["reason"]=="ui_without_pair" for c in gap),
                if_stationary=Counter(c["if_stationary"] for c in gap),
                shape_comparison=later,analysis_only=True,target_verified=False,checks=checks)


if __name__=="__main__":
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument("folder",type=Path)
    arg=cli.parse_args()
    try:
        print(json.dumps(audit(arg.folder),indent=2,allow_nan=False))
    except (OSError,ValueError,TypeError,KeyError,IndexError,StopIteration,csv.Error) as e:
        cli.error(str(e))
