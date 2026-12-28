"""Fit a full-size CAB03 inside local BD models. Never substitute a mod for a stock ID."""
from pathlib import Path
import argparse
import json
import re
import sys
import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"tools"))
from read_core import read_core

SIGN = np.array([-1.,1.,-1.])
HOME = np.array([0.,1.05,-.28])
CATALOG = (ROOT/"src/stock_cores.inc").read_text(encoding="utf-8")
ASSEMBLY = {int(k):v for k,v in re.findall(r'AC6_CORE\((\d+), "(.*?)"\)',CATALOG)}
STOCK = set(ASSEMBLY) | set(map(int,re.findall(r'AC6_VARIANT\((\d+)\)',CATALOG)))


def envelope(points, scale=.04):
    # Three independent silhouette tests against LOD0. Outer panels need
    # not form a watertight mesh. Do not count a projection as solid volume.
    tests = []
    for i in range(3):
        axes = [(i+1)%3,(i+2)%3]
        uv = np.rint(points[:,axes]/scale).astype(int)
        start = uv.min(0)-2
        bins = uv.max(0)+3-start
        if bins.max()>900: raise ValueError("implausible shell dimensions")
        lo = np.full(bins, np.inf)
        hi = np.full(bins, -np.inf)
        indices = tuple((uv-start).T)
        np.minimum.at(lo,indices,points[:,i])
        np.maximum.at(hi,indices,points[:,i])
        # Bridge small gaps between sampled surface vertices.
        def expand(a,fn):
            return fn.reduce([np.roll(a,shift,(0,1)) for shift in
                              [(0,0),(0,1),(0,-1),(1,0),(-1,0),(1,1),(-1,-1),(1,-1),(-1,1)]])
        tests.append((axes,start,bins,expand(lo,np.minimum),expand(hi,np.maximum)))

    def inside(q):
        keep = np.ones(q.shape[:-1],bool)
        for i,(axes,start,bins,lo,hi) in enumerate(tests):
            uv = np.rint(q[...,axes]/scale).astype(int)-start
            keep &= ((uv>=0)&(uv<bins)).all(axis=-1)
            a,b = np.moveaxis(np.clip(uv,0,bins-1),-1,0)
            keep &= (q[...,i]>=lo[a,b]) & (q[...,i]<=hi[a,b])
        return keep
    return inside


def cabin():
    p=ROOT/"offline/addons/cockpit.ac6mesh"
    with p.open("rb") as stream:
        if stream.read(8)!=b"AC6CAB03": raise ValueError("expected CAB03")
        n=int.from_bytes(stream.read(4),"little")
        mesh=np.fromfile(stream,"<f4",n*9).reshape(n,9)
    xyz=mesh[:,:3]
    voxels=np.unique(np.rint((xyz-HOME)/.09),axis=0)*.09
    return voxels


def fit(path, voxels):
    m=read_core(path)
    def at(name):
        return m["bones"][name]["position"]*SIGN
    base=at("BD_Root")
    neck,head,left,right=[at(n) for n in ("Neck","Head","L_ArmJoint","R_ArmJoint")]
    if not (left[0]<-.65 and right[0]>.65 and neck[1]>base[1]+1.3):
        raise ValueError(f"{path}: check bind skeleton")
    tri=m["vertices"][m["faces"]]*SIGN
    samples=np.concatenate([tri.reshape(-1,3),tri.mean(axis=1),
                            ((tri+np.roll(tri,1,axis=1))*.5).reshape(-1,3)])
    inside=envelope(samples)
    # Preserve tracked metres and IPD. Prefer placing the neck behind the
    # pilot and keep head movement inside the body even on very slim cores.
    z=np.arange(-.15,1.25,.05)+base[2]
    y=np.arange(1.,min(1.65,neck[1]-base[1]-.56),.05)+base[1]
    candidates=np.array([[0,h,d] for h in y for d in z])
    target=np.array([0,base[1]+1.19,neck[2]+.48])
    headroom=np.array([[0,0,0],[.32,0,0],[-.32,0,0],[0,.275,0],[0,-.275,0],
                       [0,0,.36],[0,0,-.19]])
    seats=candidates[:,None,:]
    coverage=inside(seats+voxels).mean(axis=1)
    eyes=inside(seats+headroom)
    score=coverage+.60*eyes.mean(axis=1)+.5*eyes[:,0]-.11*np.linalg.norm(candidates-target,axis=1)
    score-=1.25*np.maximum(0,neck[2]+.26-candidates[:,2])
    j=score.argmax()
    eye=candidates[j]
    def vec(x): return x.round(5).tolist()
    return dict(path=path.as_posix(),id=int(path.name.split("_")[2].split(".")[0]),
                eye=vec(eye),root=vec(base),spine=vec(at("Spine1")),
                neck=vec(neck),head=vec(head),left=vec(left),right=vec(right),
                hullScore=round(float(coverage[j]),3),eyeSamples=int(eyes[j].sum()))


def main():
    cmd=argparse.ArgumentParser(description=__doc__)
    cmd.add_argument("folder",type=Path)
    cmd.add_argument("--out",type=Path,default=Path("build/stock-fit.json"))
    cmd.add_argument("--partial",action="store_true",help="Inspect an incomplete set of stock models")
    args=cmd.parse_args()
    voxels=cabin()
    files={}
    for p in args.folder.iterdir():
        match=re.fullmatch(r"bd_m_(\d{4})(?:\.partsbnd\.dcx|\.flver)",p.name,re.I)
        if match and int(match[1]) in STOCK:
            files[int(match[1])]=p
    missing=[name for i,name in ASSEMBLY.items() if i not in files]
    if missing: print("Missing stock models:",", ".join(missing))
    if not files or (missing and not args.partial): return 2
    models=[fit(files[i],voxels) for i in sorted(files)]
    args.out.parent.mkdir(parents=True,exist_ok=True)
    args.out.write_text(json.dumps(models,indent=2,allow_nan=False),encoding="utf-8")
    # Independent profiles for this exact model set only. Do not merge by bone name.
    with args.out.with_suffix(".txt").open("w",encoding="ascii") as stream:
        for m in models:
            print(m["id"],*(v for key in ("eye","spine","neck","head","left","right")
                             for v in m[key]),file=stream)
    print(len(models),"cores,",sum(m["eyeSamples"]==7 for m in models),"pass all 7 eye probes")


if __name__=="__main__":
    sys.exit(main())
