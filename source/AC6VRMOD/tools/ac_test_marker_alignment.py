"""Offline comparison only. No use in tracking, aiming, actor identification or XR."""
import argparse
from datetime import datetime
import json
import math
import os
from pathlib import Path
import runpy

HERE = Path(__file__).resolve().parent
HUD = runpy.run_path(str(HERE/"ac_test_seat_hud.py"))
ACT = runpy.run_path(str(HERE/"ac_test_actor_branches.py"))
require = HUD["require"]
A = "ac-test-20261222-033447-52932"
B = "ac-test-20261222-035552-16416"


def dot(a,b):
    return sum(x*y for x,y in zip(a,b))


def add(a,b):
    return [x+y for x,y in zip(a,b)]


def sub(a,b):
    return [x-y for x,y in zip(a,b)]


def world(axes,local):
    return [dot(axis,local) for axis in zip(*axes)]


def axes(v):
    return [v[0:3],v[3:6],v[6:9]]


def optics(camera):
    r,u,f=axes(camera)
    require(len(camera)==13 and all(map(math.isfinite,camera)) and .1<camera[-1]<3.14,
            "invalid camera")
    require(all(abs(dot(a,b)-(i==j))<.001 for i,a in enumerate((r,u,f))
                for j,b in enumerate((r,u,f))),"nonrigid camera")
    return 540/math.tan(camera[-1]/2)


def project(camera,point):
    focal=optics(camera)
    v=sub(point,camera[9:12])
    x,y,z=[dot(v,a) for a in axes(camera)]
    require(math.isfinite(z) and z>.001,"point behind camera")
    return [960+focal*x/z,540-focal*y/z],z


def compare(camera,point,marker):
    pixel,z=project(camera,point)
    dx,dy=sub(marker,pixel)
    step=z/optics(camera)
    correction=world(axes(camera),[dx*step,-dy*step,0])
    target=add(point,correction)
    p,depth=project(camera,target)
    require(math.dist(p,marker)<.001 and abs(z-depth)<.001,"projection consistency failure")
    return dict(point=point,projected=pixel,depth=z,to_marker_px=[dx,dy],
                error_px=math.hypot(dx,dy),metres_per_pixel=step,
                conditional_delta=correction,conditional_target=target,
                conditional_shift_m=math.dist(point,target))


def single(rows,what):
    require(len(rows)==1,f"{what}: expected one record, got {len(rows)}")
    return rows[0]


def bind_spine(folder):
    rows=[r.split() for r in (folder/"core-joints.txt").read_text("ascii").splitlines()
          if r.startswith("1010 ")]
    v=list(map(float,single(rows,"1010 joint set")[1:]))
    require(len(v)==18 and all(math.isfinite(x) and abs(x)<20 for x in v),"bad joints")
    # Same handedness as core_training_pose.hpp. Joint 1 is the bind Spine1.
    return [-v[3],v[4],-v[5]]


def actors(folder,core,qpc,hz):
    def at(name,field="coreFrame"):
        return [r for r in HUD["read_rows"](folder/name) if int(r[field])==core]
    rows=at("core-actors.tsv")
    require(rows and all(r["valid"]==r["paired"]=="1" and r["reason"]=="b4" and
            int(r["validB4"])>0 and r["model"] in ("8070","1010") for r in rows),"invalid actors")
    single([r for r in rows if r["model"]=="8070"],"8070 reference")
    training=[r for r in rows if r["model"]=="1010"]
    require(training and len(set(r["lod"] for r in training))==len(training)
            and len(set(r["sample"] for r in rows))==1,"duplicate or missing co-draw")
    chosen=single([r for r in training if r["gbuffer"]=="1"],"1010 geometry pass")
    m=ACT["rigid"](chosen,ACT["B4"])
    require(all(ACT["rigid"](r,ACT["B4"])==m for r in training),"LOD pose conflict")
    b=single([r for r in at("core-actors-b5.tsv") if r["model"]=="1010"],"1010 skin candidate")
    require(b["status"]=="rigid" and b["paired"]==b["hypothesisOnly"]=="1" and
            b["slot"]==b["index"]=="13" and b["sample"]==chosen["sample"] and b["lod"]==chosen["lod"]
            and math.dist(ACT["rigid"](b,ACT["B4"]),m)<.001,"unpaired b5 hypothesis")
    skin=ACT["rigid"](b,ACT["B5"])
    timing=single([r for r in at("core-actor-timing.tsv") if r["model"]=="1010"],"actor clock")
    require(all(b[k]==timing[k] for k in ("sample","generation","ticket","lod")) and
            timing["paired"]==timing["valid"]==timing["b5Candidate"]=="1" and
            int(timing["qpcFrequency"])==hz and int(timing["submission"])>0,"actor ticket mismatch")
    view=single(at("view-timing.tsv"),"view clock")
    require(int(view["qpc"])==qpc and int(view["frequency"])==hz and
            int(view["candidateFrame"])==core and view["candidateSameFrame"]=="1","view stamp mismatch")
    begin=int(view["beginQpc"])
    submit=int(timing["submitQpc"])
    require(0<begin<=submit<=qpc and all(begin<=int(timing[k+"BindQpc"])<=int(timing[k+"BeginQpc"])
            <=int(timing[k+"EndQpc"])<=submit for k in ("b4","b5")), "out-of-interval actor")
    return m,skin,dict(sample=int(b["sample"]),lod=b["lod"],generation=int(b["generation"]),
                       ticket=int(b["ticket"]),order=view["order"],clean=view["clean"]=="1",
                       submit_before_present_ms=(qpc-submit)*1000/hz,
                       owner_known=all(r["ownerKnown"]=="1" for r in [chosen,b]),
                       branch=b["comparison"],view_unmatched_writes=int(view["unmatchedWrites"]))


def inspect(folder):
    folder=Path(folder).resolve()
    trace=HUD["audit"](folder)
    if folder.name==A:
        # PID52932 predates blend and evidence lines. Its original checker
        # independently joins the command stream, camera, layer, and dual HUD.
        layer,_=HUD["LAYER"]["inspect_session"](folder)
        require(layer.frame==10022 and layer.qpc==168828524199,"initial baseline changed")
        profile=HUD["profile"](layer)
        seat=False
    else:
        if trace.get("mode")=="distance":
            # Distance verification joins the text and its own draw times.
            # Neither the digits nor their bounds identify a reticle centre.
            raise ValueError(f"distance HUD ({trace['status']}) cannot supply a marker centre; "
                             "requires a verified grouped reticle.ac6layer capture. "
                             "Use ac_test_distance_probe.py for digits and ac_test_seat_hud.py for timing")
        require(trace["verified"] or (folder.name==B and trace.get("raw_verified") and
                trace["status"]=="no-seat-request"),"incomplete seat HUD chain: "+str(trace["errors"]))
        profile=trace.get("profile")
        require(isinstance(profile,dict) and "center" in profile,
                "missing verified reticle.ac6layer profile; check ac_test_seat_hud.py")
        seat=trace["verified"]
    fmt=HUD["RET"]["HEADER"]
    with (folder/"display.ac6hud").open("rb") as stream:
        _,_,_,_,core,_,_,_,qpc,hz,*camera=fmt.unpack(stream.read(fmt.size))
    if folder.name==B:
        require((core,qpc)==(9458,181490199256),"second baseline changed")
    if seat:
        require((core,qpc)==(trace["timeline"]["core"],trace["timeline"]["qpc"]),"seat stamp changed")
    marker=profile["center"]
    m,skin,status=actors(folder,core,qpc,hz)
    spine=bind_spine(folder)
    result=dict(session=folder.name,frame=core,qpc=qpc,seat=seat,
                elapsed_ms=trace.get("camera",{}).get("ms"),marker=marker,actor=status,
                camera=camera,bind_spine=spine,analysis_only=True,target_identity_verified=False,
                eligible_for_projection=False,anchors={})
    for name,t in (("b4",m),("b5_slot13",skin)):
        basis=axes(t[3:])
        point=add(t[:3],world(basis,spine))
        candidate=compare(camera,point,marker)
        candidate["basis"]=basis
        candidate["local_delta"]=[dot(a,candidate["conditional_delta"]) for a in basis]
        result["anchors"][name]=candidate
    return result


def transfer(reference,sample):
    # Hold the reference's body-local offset fixed; do not refit to sample.
    require(reference["session"]!=sample["session"],"self-calibration is not a test")
    for name,c in sample["anchors"].items():
        delta=reference["anchors"][name]["local_delta"]
        test=add(c["point"],world(c["basis"],delta))
        projected,_=project(sample["camera"],test)
        c["reference_check"]=dict(reference=reference["session"],projected=projected,
                                  residual_px=math.dist(projected,sample["marker"]))


def chart(samples):
    """Draw measurement symbols only. No game pixels are rendered."""
    from PIL import Image, ImageDraw, ImageFont
    root=Path(os.environ.get("WINDIR","C:/Windows"))/"Fonts"
    fonts={}
    w,h=1820,360+485*len(samples)
    image=Image.new("RGB",(w,h),"#0b1522")
    draw=ImageDraw.Draw(image)
    black,main,muted,grid="#0b1522","#eff6fc","#adc0d5","#283c51"
    teal,orange,red="#5bdfdb","#ffc075","#ff8096"
    def text(x,y,label,size=23,color=main,bold=False,right=False):
        key=(size,bold)
        if key not in fonts:
            fonts[key]=ImageFont.truetype(str(root/("meiryob.ttc" if bold else "meiryo.ttc")),size)
        a="rt" if right else "lt"
        rect=draw.textbbox((x,y),label,font=fonts[key],anchor=a)
        require(rect[0]>=0 and rect[2]<=w and rect[3]<h,"text outside chart")
        draw.text((x,y),label,font=fonts[key],fill=color,anchor=a)
    def signed(x,n):
        return f"{x:+.{n}f}" if round(x,n) else f"{0:.{n}f}"
    text(55,40,"AC TEST     /     HUD   ×   MODEL 1010",21,teal,True)
    text(55,86,"照準中心と胴体候補の位置合わせ",44,main,True)
    text(1764,42,"解析専用",27,orange,True,True)
    text(1764,91,"対象機体の ID とカメラの更新順は未確定",23,muted,False,True)
    text(57,163,"照準を原点にした拡大図。右が X の正方向、下が Y の正方向。矢印は照準への補正方向、白い輪は F10022 の補正量を適用した位置です。",22,muted)
    max_dev=max(2.05,max(abs(v) for sample in samples for c in sample["anchors"].values()
                         for v in c["to_marker_px"]))
    tick=next((n for n in (1,2,5,10,20,50,100,200,500,1000) if 2.25*n>=max_dev),None)
    require(tick is not None,"projection outside comparison range")
    scale=72/tick
    for idx,r in enumerate(samples):
        top=216+485*idx
        draw.rounded_rectangle((46,top,1774,top+463),radius=12,fill="#122336")
        text(75,top+26,f"F{r['frame']}     /     {'座席' if r['seat'] else '通常視点'}",27,main,True)
        text(547,top+32,f"1 目盛 {tick} px",19,muted,False,True)
        x0,y0=310,top+254
        for i in range(-2,3):
            d=72*i
            color="#4b647e" if i==0 else grid
            draw.line((x0+d,y0-168,x0+d,y0+168),fill=color,width=2)
            draw.line((x0-184,y0+d,x0+184,y0+d),fill=color,width=2)
            if i:
                text(x0-198,y0+d-9,f"{i*tick:+}",17,muted,False,True)
                text(x0+d-10,y0+175,f"{i*tick:+}",17,muted)
        for k,ink,name in (("b4",teal,"B4"),("b5_slot13",orange,"B5")):
            c=r["anchors"][k]
            x,y=[-d*scale for d in c["to_marker_px"]]
            norm=math.hypot(x,y)
            cx,cy=x0+x,y0+y
            if norm>37:
                nx,ny=x/norm,y/norm
                draw.line((cx,cy,x0+nx*20,y0+ny*20),fill=ink,width=3)
                draw.polygon([(x0+nx*16,y0+ny*16),(x0+nx*31-ny*6,y0+ny*31+nx*6),
                              (x0+nx*31+ny*6,y0+ny*31-nx*6)],fill=ink)
            if name=="B4":
                draw.polygon([(cx,cy-11),(cx-11,cy+8),(cx+11,cy+8)],fill=ink)
            else:
                draw.rectangle((cx-8,cy-8,cx+8,cy+8),fill=ink)
            text(cx+18,cy-9,name,18,ink,True)
            if "reference_check" in c:
                u,v=sub(c["reference_check"]["projected"],r["marker"])
                u=x0+u*scale
                v=y0+v*scale
                radius=10 if name=="B4" else 5
                if abs(u-x0)<180 and abs(v-y0)<165:
                    draw.ellipse((u-radius,v-radius,u+radius,v+radius),outline=main,width=2)
        draw.ellipse((x0-10,y0-10,x0+10,y0+10),outline=red,width=4)
        text(x0-22,y0-10,"照準",18,red,True,True)
        mx,my=r["marker"]
        text(605,top+31,f"照準中心   ({mx:.1f}, {my:.1f}) px",25,red,True)
        text(1737,top+33,f"QPC  {r['qpc']}      /      {r['elapsed_ms']:,} ms",20,muted,False,True)
        cols=[608,982,1218,1462,1736]
        for j,label in enumerate(["候補","投影 X, Y  (px)","補正 ΔX, ΔY  (px)","誤差  (px)","仮定した奥行き  (m)"]):
            text(cols[j],top+99,label,18,muted,False,j>0)
        for row,(key,tag,ink) in enumerate((("b4","B4   基準姿勢",teal),("b5_slot13","B5   骨候補 13",orange))):
            c=r["anchors"][key]
            dy=top+145+row*55
            px,py=c["projected"]
            dx,ddy=c["to_marker_px"]
            num=[tag,f"{px:.2f}, {py:.2f}",f"{signed(dx,2)}, {signed(ddy,2)}",f"{c['error_px']:.3f}",f"{c['depth']:.3f}"]
            for j,label in enumerate(num):
                text(cols[j],dy,label,22,ink if j==0 or j==3 else main,j==0,j>0)
        draw.line((606,top+251,1737,top+251),fill=grid,width=2)
        text(607,top+274,"同じ奥行きで照準に重なる仮のワールド座標   (X, Y, Z)  m",20,muted)
        for row,(key,tag,ink) in enumerate((("b4","B4",teal),("b5_slot13","B5",orange))):
            c=r["anchors"][key]
            y=top+320+row*44
            text(608,y,tag,20,ink,True)
            text(668,y,"( "+",   ".join(signed(v,3) for v in c["conditional_target"])+" )",21)
            text(1220,y,f"移動量  {c['conditional_shift_m']:.3f} m",20,muted,False,True)
            xfer=c.get("reference_check")
            note=(f"F10022 の補正後   {xfer['residual_px']:.3f} px" if xfer else "補正量の算出に使用")
            text(1737,y,note,20,ink,False,True)
        order="未確定" if r["actor"]["order"]=="ambiguous" else r["actor"]["order"]
        text(608,top+414,f"描画提出から Present まで  {r['actor']['submit_before_present_ms']:.2f} ms    /    "
             f"カメラ順序  {order}    /    対応不明の書き込み  {r['actor']['view_unmatched_writes']} 件",18,muted)
    text(56,h-115,"補正量は F10022 の各候補の局所座標で固定し、別フレームでは再推定していません。奥行きは各候補のカメラ前方成分です。",21,main)
    text(56,h-67,"照準は専用レイヤーの中心点を使用。画素の丸めや姿勢の違いが残ります。実際のロック対象や距離は確定していません。",21,muted)
    return image


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("sessions",nargs="+",type=Path)
    p.add_argument("--archive",type=Path,help="create a new dated subdirectory in this location")
    a=p.parse_args()
    require(len(a.sessions)<=6 and a.sessions[0].name==A,"use PID52932 as first reference")
    require(len({s.name for s in a.sessions})==len(a.sessions),"duplicate session")
    samples=[inspect(s) for s in a.sessions]
    for sample in samples[1:]:
        transfer(samples[0],sample)
    data=json.dumps(samples,indent=2,allow_nan=False)
    if a.archive:
        scene=chart(samples)
        dest=a.archive/(datetime.now().strftime("%Y%m%d-%H%M%S-%f")+"_AC_TEST_照準と胴体候補")
        dest.mkdir(exist_ok=False,parents=True)
        with (dest/"alignment.json").open("x",encoding="utf-8") as stream:
            stream.write(data)
        with (dest/"alignment.png").open("xb") as stream:
            scene.save(stream,format="PNG")
        print(dest.resolve())
    else:
        print(data)


if __name__=="__main__":
    main()
