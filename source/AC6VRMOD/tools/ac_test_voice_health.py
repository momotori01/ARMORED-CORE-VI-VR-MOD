"""Inventory archived dual HUDs and export timing only. No device or game calls."""
from pathlib import Path
import argparse
import csv
import hashlib
import json
import re
import struct

HEADER = struct.Struct("<8s7Iqq13f")
PLANE = 1920*1080*4
RECT = {"ap_digits": (115,846,489,885), "ap_bar": (121,888,482,904),
        "acs": (742,890,1179,908)}
# Manual transcription of the complete AP label in 55632 F9856. Both planes,
# including untouched pixels, must match exactly. This is not a numeric source.
LABEL = "0262c6ff86d14747cc670c54f848926e3a3a3ab97e21968b659622aba3ecb8b0"
FIELDS = re.compile(r"(?:ap|(?:current|max|local|player)ap|apmax|acs|acsstaggered|"
                    r"stagger(?:ed)?|health|actorid|localactor|pilotid|hp|maxhp|posture|downmask)$")


def require(ok, message):
    if not ok:
        raise ValueError(message)


def planes(data, rect):
    x,y,u,v = rect
    return [b"".join(data[HEADER.size+p*PLANE+(j*1920+x)*4:
                         HEADER.size+p*PLANE+(j*1920+u)*4] for j in range(y,v))
            for p in range(2)]


def inspect_hud(data):
    require(len(data)==HEADER.size+2*PLANE, "bad dual HUD size")
    magic,w,h,fmt,frame,present,reads,writes,qpc,hz,*_ = HEADER.unpack_from(data)
    require((magic,w,h,fmt,present,reads,writes)==(b"AC6DSP01",1920,1080,28,61,1,1)
            and min(frame,qpc,hz)>0, "unqualified dual HUD")
    roi = {k:planes(data,v) for k,v in RECT.items()}
    hashes = {k:hashlib.sha256(a+b).hexdigest() for k,(a,b) in roi.items()}
    a,b = roi["acs"]
    return dict(frame=frame,qpc=qpc,hz=hz,sha256=hashlib.sha256(data).hexdigest(),
                regions=hashes,display_label="08900" if hashes["ap_digits"]==LABEL else None,
                acs_untouched=a==bytes(len(a)) and b==b"\xff"*len(b))


def rows(path):
    with path.open(encoding="utf-8-sig",newline="") as f:
        return list(csv.DictReader(f,delimiter="\t"))


def keys(records, frame):
    out=[(int(r[frame]),int(r["qpc"])) for r in records]
    require(all(min(pair)>0 for pair in out) and
            all(i<j and a<b for (i,a),(j,b) in zip(out,out[1:])), "bad frame order")
    return out


def session(folder, hud, timeline):
    seat = rows(folder/"seat-probe.tsv")
    m = rows(folder/"manual-frames.tsv")
    s = keys(seat,"frame")
    require(s and (hud["frame"],hud["qpc"]) in s, "no exact HUD join")
    camera = set(keys(rows(folder/"manual-camera.tsv"),"coreFrame"))
    manual = keys(m,"coreFrame")
    require(set(s).issubset(camera) and set(manual).issubset(camera), "camera mismatch")
    for r in m:
        p = folder/("manual-%04d.ppm"%int(r["image"]))
        require(p.with_suffix(".txt").read_text().splitlines()==
                [r[k] for k in ("coreFrame","ticket","qpc","clockMs")], "PPM key mismatch")
        with p.open("rb") as f:
            require(f.read(15)==b"P6\n640 360\n255\n" and p.stat().st_size==691215, "bad PPM")
    hz = hud["hz"]
    gaps = [(i,j,(b-a)*1_000_000_000//hz) for (i,a),(j,b) in zip(s,s[1:])
            if (b-a)*1000>=150*hz]
    pid=folder.name.split("-")[-1]
    for (frame,qpc),r in zip(s,seat):
        timeline.append((pid,frame,qpc,hz,int(r["ownerKnown"]),int(r["xrTime"])))
    return dict(seat=len(s),manual=len(m),manual_exact_join=len(set(s)&set(manual)),
                owner_known=sum(r["ownerKnown"]=="1" for r in seat),
                xr_nonzero=sum(int(r["xrTime"])!=0 for r in seat),
                frame_gaps_ns=gaps,frequency=hz,header_frame=hud["frame"])


def inspect(root, selected):
    folders=sorted(d for d in root.glob("ac-test-*") if d.is_dir())
    headers=set()
    candidates=[]
    out={}
    timeline=[]
    focus={}
    for d in folders:
        for p in d.iterdir():
            if p.suffix not in (".csv",".tsv"): continue
            with p.open(encoding="utf-8-sig",errors="replace") as f:
                head=next((line for line in f if not line.startswith("#")),"")
            headers.add(p.name)
            for k in head.strip().split("," if p.suffix==".csv" else "\t"):
                if FIELDS.fullmatch(re.sub("[^a-z0-9]","",k.lower())):
                    candidates.append([d.name,p.name,k])
        path=d/"display.ac6hud"
        if not path.is_file(): continue
        out[d.name]=inspect_hud(path.read_bytes())
        if d.name in selected:
            focus[d.name]=session(d,out[d.name],timeline)
    require(set(focus)==set(selected),"requested archive missing")
    return dict(folders=len(folders),tables=sorted(headers),candidate_columns=candidates,
                dual_count=len(out),unique_region_pairs={k:len({r["regions"][k] for r in out.values()})
                for k in RECT},focus=focus,huds=out),timeline


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root",type=Path)
    parser.add_argument("archives",nargs="+")
    parser.add_argument("--timing",type=Path,required=True)
    args=parser.parse_args()
    result,frames=inspect(args.root,args.archives)
    with args.timing.open("x",encoding="ascii",newline="") as stream:
        csv.writer(stream,delimiter="\t",lineterminator="\n").writerows(frames)
    print(json.dumps(result,indent=2))
