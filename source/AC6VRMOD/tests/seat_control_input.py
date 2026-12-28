"""Strict local join for two recorded low-seat AC TEST trials. No interpolation."""
import csv
import math
from pathlib import Path
import re
import sys

def check(ok, where):
    if not ok:
        raise ValueError(where)

def rows(path, name, key="coreFrame", select=lambda r: True):
    data = {}
    with (path/(name+".tsv")).open(encoding="utf-8-sig",newline="") as f:
        for r in csv.DictReader(f,delimiter="\t",strict=True):
            check(None not in r and None not in r.values(),name)
            if select(r):
                k=int(r[key])
                check(k not in data,(name,k))
                data[k]=r
    return data

def pose(r):
    return [float(r[a+b]) for a in "rufp" for b in "xyz"]

def join(path):
    pid=path.name.split("-")[-1]
    check(pid in {"19392","53260"},pid)
    log=(path/"AC6VR.log").read_text(encoding="utf-8-sig")
    check("AC TEST display: seat qualified" in log and "AC TEST OPERATION combat window" in log,pid)
    decisions={}
    for match in re.finditer(r"AC TEST moving seat frame=(\d+) elapsed=(\d+) from=(\d+) next=(\d+) readAtSeat=(\d+)",log):
        k,*args=map(int,match.groups())
        check(k not in decisions,k)
        decisions[k]=args
    start,end=min(decisions),max(decisions)
    check(set(decisions)==set(range(start,end+1)),pid)
    m=rows(path,"manual-camera")
    s=rows(path,"seat-probe","frame")
    t=rows(path,"view-timing")
    v=rows(path,"seat-views")
    b=rows(path,"core-actors",select=lambda r:r["model"]=="1010" and r["lod"]=="medium" and r["paired"]==r["valid"]=="1")
    check(set(v)==set(range(start+1,end+1)),pid)
    clean=ordered=0
    data=[]
    # Replay the final 32 rest samples through the real Trial. Acquisition
    # start here is a replay window, not a reconstruction of the HUD callback.
    for f in range(start-31,end+5):
        c,a,z=m[f],s[f],t[f]
        ms=int(c["ms"])
        check(c["valid"]==a["valid"]==c["writes"]==c["reads"]==a["unitsPerMetre"]=="1" and
              a["model"]=="8070" and a["qpc"]==c["qpc"]==z["qpc"] and
              z["candidateFrame"]==str(f) and z["candidateSameFrame"]=="1",f)
        check(a["ownerKnown"]==a["xrTime"]=="0",f)
        elapsed,src,nxt,at=decisions.get(f,[ms,0,0,0])
        check(elapsed==ms and at==int(f in v) and src==(f-1 if f in v else 0),f)
        cam=pose(c)
        vf=float(c["verticalRad"])
        values=[f,ms,c["qpc"],src,nxt,*pose(a),*cam,vf]
        if src:
            w=v[f]
            check(w["flat"]=="1" and int(w["source"])==src and w["sourceQpc"]==s[src]["qpc"] and
                  all(w[k]==z[k] for k in ("intervalId","frequency","qpc","writeQpc","readQpc","clean")),f)
            read=list(map(float,w["readback"].split(",")))
            orig=list(map(float,w["original"].split(",")))
            check(len(read)==len(orig)==13 and math.dist(read,cam+[vf])<.0001 and abs(orig[-1]-vf)<.00001,f)
            values.extend([w["sourceQpc"],w["writeQpc"],w["readQpc"],w["frequency"],*orig])
            clean+=int(w["clean"])
            ordered+=int(w["ordered"])
        values.append(int(f in b))
        if f in b:
            values.extend(b[f]["b4Pos"+k] for k in "XYZ")
        check(all(math.isfinite(float(x)) for x in values),f)
        data.append(" ".join(map(str,values))+"\n")
    Path(pid+".dat").write_text("".join(data),encoding="ascii")
    print(f"{pid} log F{start}..{end}, views={len(v)}, clean={clean}, ordered={ordered}")

if __name__=="__main__":
    for folder in sys.argv[1:]:
        join(Path(folder))
