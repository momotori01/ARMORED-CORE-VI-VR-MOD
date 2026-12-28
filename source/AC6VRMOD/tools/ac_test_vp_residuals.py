"""Offline AC TEST b8 residuals. Candidate fits never grant transfer or a camera."""
import argparse
from collections import Counter
import csv
import json
import math
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ac_test_scene_audit as scene
from ac_test_actor_branches import require

MAGIC = b"AC6VP01\0"
RECORD = struct.Struct("<14Q92f")
KEYS = ("coreFrame qpc frequency intervalId source writeQpc readQpc generation ticket "
        "submission bindQpc beginQpc endQpc submitQpc").split()
I = (1.,0.,0.,0., 0.,1.,0.,0., 0.,0.,1.,0., 0.,0.,0.,1.)
FIT = 2.e-5  # residual for reporting only, never a gate in the renderer


def transpose(m):
    return tuple(m[i+4*j] for i in range(4) for j in range(4))


def mul(a,b):
    return tuple(a[i]*b[j]+a[i+1]*b[4+j]+a[i+2]*b[8+j]+a[i+3]*b[12+j]
                 for i in (0,4,8,12) for j in range(4))


def error(a,b):
    return max(abs(x-y) for x,y in zip(a,b))


def reciprocal(a,b):
    return [error(mul(a,b),I), error(mul(b,a),I)]


def records(path):
    size = path.stat().st_size-8
    require(0 < size <= RECORD.size*65536 and size % RECORD.size == 0, "truncated/empty VP trace")
    with path.open("rb") as f:
        require(f.read(8)==MAGIC, "unsupported VP trace")
        last=0
        for _ in range(size//RECORD.size):
            data=RECORD.unpack(f.read(RECORD.size))
            ids=dict(zip(KEYS,data))
            values=data[14:]
            require(last < ids["coreFrame"] and all(math.isfinite(x) and abs(x)<=1.e7 for x in values),
                    "repeated, invalid or unordered VP record")
            last=ids["coreFrame"]
            yield ids, values
        require(not f.read(1), "growing VP trace")


def decode(values, bit):
    # Row-vector convention. The reflected packed V has a fixed fourth column.
    require(bit in (1,2), "ambiguous inverse layout")
    v=transpose(values[:12]+I[12:])
    iw,ip,p,iv,w=(values[i:i+16] for i in range(12,92,16))
    if bit==1:
        iw,ip,p,iv,w=map(transpose,(iw,ip,p,iv,w))
    return dict(V=v, IV=iv, P=p, IP=ip, VP=w, IVP=iw)


def check_sample(ids,values,row,view):
    k=ids["coreFrame"]
    require(all(ids[key]==int((view if key in ("frequency","intervalId") else row)[key])
                for key in KEYS),f"VP clock or receipt mismatch F{k}")
    bit=int(row["orientation"])
    m=decode(values,bit)
    iv,p=m["IV"],m["P"]
    pose=tuple(map(float,row["inversePose"].split(",")))
    require(len(pose)==12 and all(math.isclose(a,b,rel_tol=1.e-8,abs_tol=1.e-10)
            for a,b in zip(pose,[x for i,x in enumerate(iv) if i%4!=3])) and
            math.isclose(p[5],float(row["focalY"]),rel_tol=1.e-8) and
            (1 if p[11]>0 else -1)==int(row["clipSign"]), f"VP optics mismatch F{k}")
    for a,b,key in (("IV","V","viewInverse"),("P","IP","projectionInverse"),("VP","IVP","vpInverse")):
        require((max(reciprocal(m[a],m[b]))<=.002)==bool(int(row[key])&bit),
                f"VP inverse mask mismatch {key} F{k}")
    product=mul(iv,m["VP"])
    delta=[abs(x-y)/(1+abs(y)) for x,y in zip(product,p)]
    for name,value in (("basis",max(delta[:12])),("translation",max(delta[12:]))):
        require(math.isclose(value,float(row[name+str(bit-1)]),rel_tol=2.e-7,abs_tol=1.e-9),
                f"VP product mismatch {name} F{k}")
    return m


def adjacent(a,b):
    return (a and a["coreFrame"]+1==b["coreFrame"] and a["intervalId"]+1==b["intervalId"]
            and all(a[k]==b[k] for k in ("generation","ticket","frequency"))
            and a["submission"]<b["submission"] and a["qpc"]<b["bindQpc"])


def shifted(w,iw,dx,dy):
    # J adds x/y offsets times clip.w. Its inverse acts on the left of IVP.
    f=list(w)
    for i in (0,4,8,12):
        f[i]+=dx*w[i+3]
        f[i+1]+=dy*w[i+3]
    inv=iw[:12]+tuple(iw[12+j]-dx*iw[j]-dy*iw[4+j] for j in range(4))
    return tuple(f),inv


def residual(actual,predicted):
    return max(abs(x-y)/(1+abs(y)) for x,y in zip(actual,predicted))


def inverse_offset(actual,predicted):
    # J^-1 changes only row 3. Solve two coefficients using the largest minor,
    # then check all 16 entries, including the two unused columns.
    a,b=predicted[:4],predicted[4:8]
    d=[x-y for x,y in zip(predicted[12:],actual[12:])]
    _,det,i,j=max((abs(t),t,i,j) for i in range(4) for j in range(i)
                  for t in (a[i]*b[j]-a[j]*b[i],))
    if abs(det)<1.e-12:
        return None
    dx,dy=(d[i]*b[j]-d[j]*b[i])/det,(a[i]*d[j]-a[j]*d[i])/det
    return dict(ndc=[dx,dy],residual=residual(actual,shifted(I,predicted,dx,dy)[1]))


def hypotheses(m):
    v,iv,p,ip=(m[k] for k in ("V","IV","P","IP"))
    yield "absolute",mul(v,p),mul(ip,iv)
    yield "relative",mul(v[:12]+I[12:],p),mul(ip,iv[:12]+I[12:])
    yield "view_space",p,ip
    yield "reversed_order",mul(p,v),mul(iv,ip)


def diagnose(m,prior=None):
    """Test each direction independently. A mixed fit is not a valid VP pair."""
    w,iw=m["VP"],m["IVP"]
    checks={key:reciprocal(m[x],m[y]) for key,x,y in
            (("view","IV","V"),("projection","P","IP"),("vp","VP","IVP"))}
    checks["vp_inverse_transposed"]=reciprocal(w,transpose(iw))
    options={}
    for age,base in (("now",m),("previous",prior)):
        if not base:
            continue
        for name,f,b in hypotheses(base):
            options[age+"."+name]=f,b
    if prior and (prior["P"],prior["IP"])!=(m["P"],m["IP"]):
        for age,base,lens in (("old_view",prior,m),("old_lens",m,prior)):
            for name,f,b in hypotheses(dict(base,P=lens["P"],IP=lens["IP"])):
                if name in ("absolute","relative"):
                    options[age+"."+name]=f,b
    result=dict(reciprocal_max_abs=checks, forward={}, inverse={}, shifts={}, fits=[], shift_fits=[])
    # Removing just the recorded lens exposes the translation in each factor.
    # A non-affine product is retained as a matrix, never promoted to a pose.
    result["vp_times_ip"]=mul(w,m["IP"])
    result["p_times_ivp"]=mul(m["P"],iw)
    # Absolute principal point includes any static off-axis projection.
    def center(p):
        return [p[8]/p[11],p[9]/p[11]] if abs(p[11])>1.e-5 else None
    result["projection_ndc"]=center(m["P"])
    if prior:
        result["previous_projection_ndc"]=center(prior["P"])
    for layout,a,b in (("same",w,iw),("transposed",transpose(w),transpose(iw))):
        for title,(f,g) in options.items():
            key=layout+"."+title
            rf,ri=residual(a,f),residual(b,g)
            result["forward"][key]=rf
            result["inverse"][key]=ri
            if max(rf,ri)<=FIT:
                result["fits"].append(key)
            if title.endswith("reversed_order"):
                continue
            # Use the largest spatial w coefficient, never a fitted translation.
            i=max((0,4,8),key=lambda j:abs(f[j+3]))
            if abs(f[i+3])<1.e-7:
                continue
            x,y=((a[i+j]-f[i+j])/f[i+3] for j in (0,1))
            fs,gs=shifted(f,g,x,y)
            sf,si=residual(a,fs),residual(b,gs)
            result["shifts"][key]=dict(ndc=[x,y],forward=sf,inverse=si,
                                        independent_inverse=inverse_offset(b,g))
            if max(rf,ri)>FIT and max(sf,si)<=FIT and FIT<max(abs(x),abs(y))<=.01:
                result["shift_fits"].append(key)
    for key in ("forward","inverse"):
        result[key+"_fits"]=[k for k,v in result[key].items() if v<=FIT]
    if prior:
        result["previous_recorded"]={k:residual(m[k],prior[k]) for k in ("VP","IVP","V","P")}
    return result


def eligible(row):
    return (int(row["ordered"]) and int(row["stage"])==5 and int(row["extended"])==2 and
            int(row["finite"])==7 and int(row["orientation"]) in (1,2))


def join(path,rows,views,observed):
    samples=records(path)
    last=prior=None
    previous_layout=None
    for row,result in zip(rows,observed,strict=True):
        k=int(row["coreFrame"])
        require(k==result["frame"],"interval order mismatch")
        if not eligible(row):
            last=prior=None
            continue
        record=next(samples,None)
        require(record is not None,f"missing VP record F{k}")
        ids,values=record
        m=check_sample(ids,values,row,views[k])
        use_prior=adjacent(last,ids) and previous_layout==row["orientation"]
        yield dict(clocks=ids, layout=int(row["orientation"]), mode=int(row["mode"]),
                   camera=result, previous_frame=last["coreFrame"] if use_prior else None,
                   matrices=m, **diagnose(m,prior if use_prior else None))
        last,prior=ids,m
        previous_layout=row["orientation"]
    require(next(samples,None) is None,"unexpected VP record")


def audit(folder,frame=None):
    raw=folder/"scene-vp.bin"
    def stamps():
        paths=[folder/name for name in (*scene.timing.FILES,"seat-views.tsv","scene-audit.tsv")]
        if raw.exists():
            paths.append(raw)
        return [(s.st_size,s.st_mtime_ns) for s in (p.stat() for p in paths)]
    before=stamps()
    _,observed=scene.audit(folder)
    rows=list(scene.timing.read(folder/"scene-audit.tsv",scene.FIELDS))
    summary=dict(session=folder.name, intervals=len(rows), samples=0,
                 expected=sum(eligible(r) for r in rows), camera_proven=False, live_publish=False,
                 eligible_for_projection=False, projection_authorized=False)
    if frame is not None:
        item=next((x for x in observed if x["frame"]==frame),None)
        require(item is not None,"no such interval")
        summary["frame"]=dict(camera=item,matrices=None)
    if not raw.exists():
        summary["status"]="no_matrix_recording"
    else:
        summary["status"]="diagnostic_only"
        cams=scene.timing.cameras(folder/"manual-camera.tsv")
        views,_,_=scene.timing.read_views(folder/"view-timing.tsv",cams)
        counts={key:Counter() for key in ("fits","shift_fits","forward_fits","inverse_fits")}
        for sample in join(raw,rows,views,observed):
            summary["samples"]+=1
            for key,counter in counts.items():
                counter["+".join(sample[key]) or "none"]+=1
            if sample["clocks"]["coreFrame"]==frame:
                summary["frame"]=sample
        summary.update(counts)
    require(stamps()==before,"changing VP recording")
    return summary


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder",type=Path)
    parser.add_argument("--frame",type=int)
    args=parser.parse_args()
    try:
        print(json.dumps(audit(args.folder,args.frame),indent=2,allow_nan=False))
    except (ValueError,KeyError,OSError,struct.error,csv.Error) as exc:
        parser.error(str(exc))
