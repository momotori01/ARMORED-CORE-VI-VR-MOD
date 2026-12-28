"""Offline seat hypothesis test. The HUD dots are measured, the 3-D points are hypotheses."""
import argparse
from datetime import datetime
import json
import math
import os
from pathlib import Path
import re
import runpy

M=runpy.run_path(str(Path(__file__).with_name("ac_test_marker_alignment.py")))
H=M["HUD"]
require=M["require"]
C="ac-test-20261222-042150-55632"


def row_cam(row):
    names="rx ry rz ux uy uz fx fy fz px py pz".split()
    require(row["valid"]=="1","invalid camera")
    cam=[float(row[k]) for k in names]
    if "verticalRad" in row:
        require(row["reads"]==row["writes"]=="1","wrong number of observations")
        cam.append(float(row["verticalRad"]))
        M["optics"](cam)
    return cam


def transition(folder,text,sample):
    pattern=r"AC TEST (?:moving|static) seat frame=(\d+) elapsed=(\d+) from=(\d+) next=(\d+) readAtSeat=(\d+)$"
    events=[tuple(map(int,m)) for m in re.findall(pattern,text,re.M) if int(m[0])<=sample["frame"]]
    require(events and events[0][2:]==(0,1,0) and events[-1][0]==sample["frame"],"no full transition")
    first=events[0][0]
    cameras=[r for r in H["read_rows"](folder/"manual-camera.tsv") if first<=int(r["coreFrame"])<=sample["frame"]]
    seats=[r for r in H["read_rows"](folder/"seat-probe.tsv") if first<=int(r["frame"])<=sample["frame"]]
    require(len(cameras)==len(seats)==len(events)==sample["frame"]-first+1,"missing transition frame")
    deltas=[]
    for i,(event,cam,seat) in enumerate(zip(events,cameras,seats)):
        k=first+i
        require(k==event[0]==int(cam["coreFrame"])==int(seat["frame"]) and cam["qpc"]==seat["qpc"]
                and event[1]==int(cam["ms"]) and seat["model"]=="8070","transition mismatch")
        if i:
            require(event[2:]==(k-1,1,1) and int(seat["refFrame"])==k-1 and
                    seat["refQpc"]==cameras[i-1]["qpc"] and int(cam["qpc"])>int(seat["refQpc"]),
                    "missing source")
            delta=math.dist(row_cam(cam)[:12],row_cam(seats[i-1]))
            require(delta<1e-4, "actual read differs from previous seat command")
            deltas.append(delta)
    before=row_cam(cameras[0])
    after=row_cam(cameras[-1])
    require(math.dist(after,sample["camera"])<1e-4,"camera was not recorded at seat")
    return dict(native_frame=first,first_seated=first+1,confirmed=len(deltas),
                max_input_difference=max(deltas),native_camera=before,
                camera_step=M["sub"](after[9:12],before[9:12]),
                distance=math.dist(after[9:12],before[9:12]),
                elapsed_after_switch_ms=events[-1][1]-events[1][1],
                strafe_events=[v for v in text.splitlines() if "AC TEST strafe trial" in v])


def markers(folder):
    layer=H["LAYER"]["decode"]((folder/"reticle.ac6layer").read_bytes())
    parts=list(H["RET"]["components"]({i for i,c in layer.pixels if c>>24}))
    def size(part):
        x,y,u,v=H["RET"]["bounds"](part)
        return max(u-x,v-y)
    dot=M["single"]([p for p in parts if size(p)<=4],"center dot")
    marks=set().union(*(p for p in parts if 9<=size(p)<=14))
    return {name:H["RET"]["summary"](p) for name,p in (("dot",dot),("ticks",marks),
            ("inner",set().union(*parts)-marks),("outer",{i for i,c in layer.pixels if not c>>24}))}


def evaluate(reference,sample,before):
    require(reference["session"]!=sample["session"] and not reference["seat"] and sample["seat"],
            "independent native and seat observations required")
    marker=sample["marker"]
    result=dict(fixed_hud_px=math.dist(reference["marker"],marker),
                delta_px=M["sub"](marker,reference["marker"]),models={})
    for key,c in sample["anchors"].items():
        # Predict from another session; never fit the target's HUD.
        only=reference["anchors"][key]["local_delta"]
        point=M["add"](c["point"],M["world"](c["basis"],only))
        uv,_=M["project"](sample["camera"],point)
        hypothetical,_=M["project"](before,point)
        result["models"][key]=dict(world=point,seat_uv=uv,seat_error=math.dist(uv,marker),
            before_uv=hypothetical,before_error=math.dist(hypothetical,marker),
            seat_delta=M["sub"](uv,reference["marker"]))
    return result


def motion(folder,first,last):
    rows=[r for r in H["read_rows"](folder/"core-actors.tsv") if first<=int(r["coreFrame"])<=last
          and r["gbuffer"]=="1"]
    output={}
    for model in ("8070","1010"):
        series=[r for r in rows if r["model"]==model]
        require([int(r["coreFrame"]) for r in series]==list(range(first,last+1)) and
                all(r["paired"]==r["valid"]=="1" for r in series),"missing actor interval")
        poses=[M["ACT"]["rigid"](r,M["ACT"]["B4"]) for r in series]
        output[model]=dict(count=len(poses),max_shift_m=max(math.dist(p[:3],poses[0][:3]) for p in poses),
                           span_x=max(p[0] for p in poses)-min(p[0] for p in poses))
    return output


def discrimination(result,camera,reference):
    """Sensitivity estimate, not a claim about a later camera or a target ID."""
    focal=M["optics"](camera)
    axis=reference["marker"]
    sep=[]
    sensitivity=[]
    for v in result["models"].values():
        uv,depth=M["project"](camera,v["world"])
        sep.append(math.dist(uv,axis))
        sensitivity.append(focal/depth)
    return dict(max_separation_px=max(sep),lateral_px_per_m=min(sensitivity),
                lateral_m_for_8px_at_fixed_orientation=8/min(sensitivity))


def analyze(base,session=C):
    base=Path(base)
    folder=base/session
    text=H["read_log"](folder/"AC6VR.log",folder)
    first,second=[M["inspect"](base/name) for name in (M["A"],M["B"])]
    seat=M["inspect"](folder)
    require(seat["seat"],"not a verified delayed sample")
    move=transition(folder,text,seat)
    actor_motion=motion(folder,move["native_frame"],seat["frame"])
    cases=[first,second,seat]
    for r in cases:
        r["components"]=markers(base/r["session"])
    for r in cases[1:]:
        M["transfer"](first,r)
    guesses={str(r["frame"]):evaluate(r,seat,move["native_camera"]) for r in cases[:2]}
    for r in cases[:2]:
        entry=guesses[str(r["frame"])]
        entry["fixed_vs_prior_camera"]=discrimination(entry,move["native_camera"],r)
    return dict(analysis_only=True,identity_proven=False,screen_anchor_proven=False,
                applied_to_game=False,screen_center_px=math.dist(seat["marker"],[960,540]),
                frames=cases,transition=move,actor_motion=actor_motion,predictions=guesses)


def chart(r):
    """Plot positions and modeled projections only. No game artwork or image crops."""
    from PIL import Image, ImageDraw, ImageFont
    native,other,seat=r["frames"]
    f=seat["frame"]
    move=r["transition"]
    pairs=[(key,k,v) for key,pred in r["predictions"].items() for k,v in pred["models"].items()]
    err=[v["seat_error"] for _,_,v in pairs]
    ref=[v["before_error"] for _,_,v in pairs]
    fixed=[v["fixed_hud_px"] for v in r["predictions"].values()]
    fonts=Path(os.environ.get("WINDIR","C:/Windows"))/"Fonts"
    face={}
    bg="#0a1423";panel="#122337";light="#f2f5fc";dim="#b9c9db"
    coral="#ff8898";cyan="#65dfdb";amber="#ffcb80";line="#304860"
    canvas=Image.new("RGB",(1840,1260),bg)
    d=ImageDraw.Draw(canvas)
    def text(x,y,s,size=22,ink=light,bold=False,right=False):
        if (size,bold) not in face:
            face[size,bold]=ImageFont.truetype(str(fonts/("meiryob.ttc" if bold else "meiryo.ttc")),size)
        a="rt" if right else "lt"
        face0=face[size,bold]
        box=d.textbbox((x,y),s,font=face0,anchor=a)
        require(min(box)>0 and box[2]<1840 and box[3]<1260,"text overflow")
        d.text((x,y),s,font=face0,fill=ink,anchor=a)
    def span(a):
        return f"{min(a):.3f} 〜 {max(a):.3f}"
    text(55,37,f"AC TEST     /     F{f}     /     {seat['elapsed_ms']/1000:.3f} s",21,cyan,True)
    text(1785,36,"解析専用      対象 ID・カメラ更新順は未確定",21,amber,True,True)
    text(54,89,"座席に移った後の照準位置",44,light,True)
    text(56,161,f"座席カメラによる胴体候補の投影は、実測した照準中心から {min(err):.2f} 〜 {max(err):.2f} px 離れました。",26)
    d.rounded_rectangle((45,227,942,960),radius=16,fill=panel)
    d.rounded_rectangle((964,227,1795,960),radius=16,fill=panel)
    text(77,263,"照準の縦位置と予測",28,light,True)
    text(904,268,"画面上端が 0 px",19,dim,False,True)
    series=[r0["marker"][1] for r0 in (native,other,seat)]
    ys=series+[v[k][1] for _,_,v in pairs for k in ("before_uv","seat_uv")]+[540.]
    step=next(n for n in (5,10,20,40,100,200,400,800) if max(abs(y-540) for y in ys)<2.3*n)
    def y(v):return 569+(v-540)*96/step
    for tick in range(-2,3):
        n=540+tick*step
        yp=y(n)
        d.line((159,yp,908,yp),fill="#768ea3" if tick==0 else line,width=2)
        text(141,yp-9,str(n),18,dim,False,True)
    text(174,536,"画面中央",18,dim)
    lanes=[(236,"F10022","通常"),(378,"F9458","通常"),(524,f"F{f}","座席"),(689,"元カメラ","推定"),(841,"座席","推定")]
    for x,tag,kind in lanes:
        d.line((x,352,x,794),fill=line,width=1)
        text(x+48,826,tag,20,light,True,True)
        text(x+21,858,kind,18,dim,False,True)
    for i,value in enumerate(series):
        x=lanes[i][0]
        yy=y(value)
        d.ellipse((x-10,yy-10,x+10,yy+10),fill=coral)
        text(x+32,yy-51,f"{value:.1f}",21,coral,True,True)
    for j,key in enumerate(("before_uv","seat_uv")):
        x=lanes[3+j][0]
        values=[v[key][1] for _,_,v in pairs]
        for i,val in enumerate(values):
            x1=x-28+19*i
            yy=y(val)
            d.rectangle((x1-6,yy-6,x1+6,yy+6),outline=amber if j==0 else cyan,width=3)
        text(x+52,y(min(values))-50,f"≈ {sum(values)/4:.1f}",21,amber if j==0 else cyan,True,True)
    text(78,911,"丸は実測、四角は通常視点 2 件 × 胴体候補 2 種の予測です。",19,dim)
    text(1000,263,f"F{f} の照準との距離",28,light,True)
    text(1754,269,"2 次元の誤差  (px)",19,dim,False,True)
    rows=[("通常視点と同じ画面位置",span(fixed),coral),
          (f"切り替え前のカメラを仮定  F{move['native_frame']}",span(ref),amber),
          ("画面の幾何中心  (960, 540)",f"{r['screen_center_px']:.3f}",dim),
          ("座席カメラで胴体候補を投影",span(err),cyan)]
    for i,(label,val,ink) in enumerate(rows):
        top=343+71*i
        text(1001,top,label,20,light)
        text(1757,top-2,val,23,ink,True,True)
        d.line((1001,top+43,1756,top+43),fill=line,width=1)
    text(1000,650,"座席カメラでの予測値",22,light,True)
    for x,h in zip((1120,1245,1489,1754),("補正元","候補","X  (px)","Y  (px)")):
        text(x,700,h,17,dim,False,True)
    for row,(frame,k,v) in enumerate(pairs):
        for x,label in zip((1120,1245,1489,1754),(f"F{frame}",k[:2].upper(),*(f"{value:.3f}" for value in v["seat_uv"]))):
            text(x,743+45*row,label,20,light,False,True)
    text(54,1002,f"F{move['native_frame']} からの視点移動  {move['distance']:.3f} m      /      座席読戻し一致  {move['confirmed']} 回      /      "
         f"モデル 1010 の横移動幅  {r['actor_motion']['1010']['span_x']:.3f} m",23,light,True)
    text(54,1065,"通常視点ごとに照準へ合わせた局所補正を固定し、座席フレームの姿勢に適用しました。座席での再調整はしていません。",20,dim)
    text(54,1108,"元カメラの予測には切り替え直前の視点を使用。ゲームが照準計算に使用したカメラは確認できていません。",20,dim)
    text(54,1182,"対象の横移動がないため、画面上の固定位置と元カメラによる追従を区別できません。" if
         r["actor_motion"]["1010"]["span_x"]<.001 else "対象 ID と投影時刻は未確認です。",25,amber,True)
    return canvas


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("addons",type=Path)
    p.add_argument("--session",default=C)
    p.add_argument("--archive",type=Path)
    args=p.parse_args()
    require(re.fullmatch(r"ac-test-\d{8}-\d{6}-\d+",args.session),"invalid session")
    result=analyze(args.addons,args.session)
    data=json.dumps(result,indent=2,allow_nan=False)
    if args.archive:
        figure=chart(result)
        dest=args.archive/(datetime.now().strftime("%Y%m%d-%H%M%S-%f")+
                           "_AC_TEST_座席照準_F"+str(result["frames"][-1]["frame"]))
        dest.mkdir(parents=True,exist_ok=False)
        with (dest/"comparison.png").open("xb") as stream:
            figure.save(stream,format="PNG")
        with (dest/"comparison.json").open("x",encoding="utf8") as stream:
            stream.write(data)
        print(dest.resolve())
    else:
        print(data)


if __name__=="__main__":
    main()
