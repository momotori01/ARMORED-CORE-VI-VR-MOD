"""The bought control stick (offline/addons/stick.ac6mesh) and the two hands around it. Millimetres of the cabin.

Run python -I tools/check_stick.py [--folder offline/addons] [--source src]. Needs NumPy, no display and no device.
The triangles are those that are drawn: the closed glove with the sums of the vertex shader, the hand of the pilot's body
(pilot.ac6mesh, PLT02) with the joints of src/stick_hand.hpp. Both hands of a pair are mirror images, which is checked too.
"""
import argparse
import concurrent.futures as futures
import re
import struct
import sys
from pathlib import Path
import numpy as np

sys.path.insert(0,str(Path(__file__).resolve().parent))
import check_contact as contact
from check_contact import bend,smooth
ROOT=Path(__file__).resolve().parents[1]
OUTWARD,UPWARD=np.array((0,.541,-.841)),np.array((0,.841,.541)) # the face with the hat and the buttons
HAT=np.array((336.9,710.4,139.5))
AT=np.array((385.,661,121))   # where a hand holds
RIGHT={"grip":3,"trigger":13,"hat":15,"A":99,"B":100,"paddle":101,"mount":103}
# TWIST STICK (twistColumn in src/controls.hpp): the right stick and its hand turn about the column of the grip.
FOOT,COLUMN,TWIST=np.array((361.,515,129)),np.array((0,.99520647,.09779630)),np.radians(25)
LEFT={"grip":1,"trigger":12,"hat":14,"A":96,"B":97,"paddle":98,"mount":102}


def stick_file(folder):
    raw=(folder/"stick.ac6mesh").read_bytes()
    tag,count,held=struct.unpack_from("<8sII",raw)
    if tag!=b"AC6STK01" or not 0<count<=300000 or count%6 or held%3: raise ValueError("stick.ac6mesh: header")
    body=np.frombuffer(raw,"<f4",9*(count+held)+117,16).astype(float)
    if not np.isfinite(body).all(): raise ValueError("stick.ac6mesh: not a number")
    corners=body[:9*(count+held)].reshape(-1,9)
    return corners[:count],corners[count:],body[9*(count+held):]


def touching(a,b,size=48):
    """Pairs of triangles that cross. The boxes of bundles of b first."""
    if not len(a) or not len(b): return np.empty((0,2),int)
    cell=np.floor(b.mean(1)/9).astype(int); order=np.lexsort(cell.T); lo,hi=a.min(1),a.max(1); found=[]
    for k in range(0,len(order),size):
        ids=order[k:k+size]; q=b[ids]; low,high=q.min(1),q.max(1)
        near=np.where((lo<=high.max(0)).all(1)&(hi>=low.min(0)).all(1))[0]
        if not len(near): continue
        i,j=np.where((lo[near][:,None]<=high[None]).all(2)&(hi[near][:,None]>=low[None]).all(2))
        if len(i): found.append(np.column_stack((near[i],ids[j])))
    if not found: return np.empty((0,2),int)
    pairs=np.concatenate(found)
    return pairs[contact.overlap(a[pairs[:,0]],b[pairs[:,1]])]


def gap(points,triangles):
    """Between points and faces. Only faces near the points."""
    points=np.unique(points.round(4),axis=0)
    far=np.linalg.norm(triangles-points.mean(0),axis=2).min(1)
    return contact.closest(points,triangles[np.argsort(far)[:1500]])


def moved_stick(corners,trigger=0,stick=(0,0),click=False,a=0,b=0):
    p,part=corners[:,:3]*1000,corners[:,8]
    s=part==RIGHT["trigger"]
    p[s,1:]=bend(p[s,1:],[697,172],.20*trigger)
    s=part==RIGHT["hat"]
    high=np.clip((p[s]-HAT)@OUTWARD/8.8,0,1)[:,None]
    p[s]+=(np.array((3.2*stick[0],0,0))+UPWARD*3.2*stick[1]-OUTWARD*(1.2 if click else 0))*high
    for name,value in (("A",a),("B",b)): p[part==RIGHT[name]]-=OUTWARD*2*value
    return p.reshape(-1,3,3)


def spin(p,turn):
    whole=np.linalg.norm(turn,axis=1,keepdims=True)
    k=turn/np.maximum(whole,1e-9)
    return p*np.cos(whole)+np.cross(k,p)*np.sin(whole)+k*(p*k).sum(1,keepdims=True)*(1-np.cos(whole))


def twisted(p,share,hand=False):
    """`share` of the whole way, -1 left to 1 right. The rubber at the foot of the stick gives way, a hand goes along."""
    d=p-FOOT; a=share*TWIST*(np.ones(p.shape[:-1]) if hand else smooth((p[...,1]-500)/30))[...,None]
    return FOOT+d*np.cos(a)+np.cross(COLUMN,d)*np.sin(a)+COLUMN*(d@COLUMN)[...,None]*(1-np.cos(a))


def amounts(trigger=0,stick=(0,0),click=False,a=0,b=0):
    on=1-min(1,a+b)
    return np.array((stick[0]*on,stick[1]*on,on if click else 0,a,b,trigger),float)


def glove(held,moves,**pose):
    """NEW_GRIP in src/cockpit.cpp."""
    p=held[:,:3]
    rest=np.stack((57-p[:,2],97-p[:,0],p[:,1]-343),1)*.00064
    joint=moves[:42].reshape(6,7); turns=moves[42:96].reshape(6,3,3); shifts=moves[96:114].reshape(6,3); lift=moves[114:]
    m=amounts(**pose); over=min(1,m[3]+m[4]); share=np.stack((np.floor(held[:,7]+1e-4)/200,(held[:,7]%1)/.9),1); out=rest.copy()
    for f in (0,1):
        i=share[:,f]>1e-3; l=rest[i]; q=l.copy(); which=range(5) if f==0 else (5,)
        shift=sum(m[k]*shifts[k] for k in which)+(lift*(4*over*(1-over)) if f==0 else 0)
        for j in (2,1,0):
            at,axis,half=joint[3*f+j,:3],joint[3*f+j,3:6],joint[3*f+j,6]
            part=smooth(((l-at)@axis+half)/(2*half))[:,None]
            q=at+spin(q-at,part*sum(m[k]*turns[k,j] for k in which))
        out[i]+=share[i,f:f+1]*(q+part*shift-l)
    return out*1000+AT


def body_hand(source,folder):
    """Corners of the right hand of the body, their bones, and poseHand() of src/pilot.hpp for the new stick."""
    text=(source/"stick_hand.hpp").read_text()
    def table(name):
        block=re.search(rf"constexpr Vec {name}\b[^{{=]*=?\s*(\{{.*?\}});",text,re.S)[1]
        return np.array([[float(x.rstrip("f")) for x in row.split(",")] for row in re.findall(r"\{([^{}]+)\}",block)])
    pivots=re.search(r"pivots\[5\]\[3\]=\{(.*?)\};",(source/"pilot.hpp").read_text(),re.S)[1]
    pivots=np.array([[float(x.rstrip("f")) for x in row.split(",")] for row in re.findall(r"\{([^{}]+)\}",pivots)]).reshape(5,3,3)
    # The forefinger is carried straight (BACKLOG 189): Pilot::straightened, straightPivots.
    own=lambda name,end: np.array([[float(x.rstrip("f")) for x in row.split(",")] for row in re.findall(r"\{([^{}]+)\}",re.search(name+r"\[3\]=\{(.*?)"+end,(source/"pilot.hpp").read_text(encoding="utf-8"),re.S)[1])])
    carry=own("Joint straightened",r"\}\};").reshape(3,4,3); pivots[0]=own("Vec straightPivots",r"\};")
    wrist,palm,turns,moves,shifts,lift=(table(n) for n in ("wrist","palm","turns","moves","shifts","lift"))
    turns=turns.reshape(5,3,3); moves=moves.reshape(6,3,3); bind=np.array((.586532,.065954,-.074236))
    with (folder/"pilot.ac6mesh").open("rb") as f:
        tag,count=struct.unpack("<8sI",f.read(12)); v=np.fromfile(f,"<f4",9*count).reshape(-1,9).astype(float)
    if tag!=b"AC6PLT02": return None
    v=v[(v[:,8].astype(int)==17)&(v[:,0]>0)]
    bone=(v[:,6].astype(int)[:,None]>>np.arange(0,24,6))&63
    w=((v[:,7].astype(int)[:,None]>>np.arange(0,24,8))&255)/255.; w=np.column_stack((w,1-w.sum(1)))
    mine=((w*(bone>=28)).sum(1).reshape(-1,3)>.98).all(1); keep=np.repeat(mine,3); v,bone,w=v[keep],bone[keep]-28,w[keep]
    def turned(t):
        a=np.linalg.norm(t); k=t/max(a,1e-9); K=np.array(((0,-k[2],k[1]),(k[2],0,-k[0]),(-k[1],k[0],0)))
        return np.eye(3)+np.sin(a)*K+(1-np.cos(a))*K@K
    def pose(joints=False,**kw):
        m=amounts(**kw); over=min(1,m[3]+m[4]); root=palm.T; mats=[(root,-root@bind)]
        for d in range(5):
            R,p=mats[0]
            for k in range(3):
                t=turns[d,k].copy(); s=np.zeros(3)
                if d==4: t+=np.tensordot(m[:5],moves[:5,k],1); s=(m[:5]@shifts+4*over*(1-over)*lift[0]) if k==0 else s
                if d==0: t+=m[5]*moves[5,k]
                Q=R@turned(t); p=R@(pivots[d,k]+s)+p-Q@pivots[d,k]; R=Q; mats.append((R,p))
        for k in range(3): Q,p=mats[1+k]; mats[1+k]=(Q@carry[k,:3].T,Q@carry[k,3]+p)
        if joints: return [(a,b+wrist[0]+AT/1000) for a,b in mats]
        R=np.array([a for a,_ in mats]); T=np.array([b for _,b in mats]); idx=np.where(bone>=0,bone,0); ww=np.where(bone>=0,w,0); ww/=ww.sum(1,keepdims=True)
        place=np.einsum("nk,nkij,nj->ni",ww,R[idx],v[:,:3])+np.einsum("nk,nki->ni",ww,T[idx]); n=np.einsum("nk,nkij,nj->ni",ww,R[idx],v[:,3:6])
        return (place+wrist[0])*1000+AT,n
    digit=np.where(bone[:,0]>0,(bone[:,0]-1)//3,-1)
    return pose,digit


def poses():
    """The eighteen of check_contact, then the buttons with the hat at rest and leaning, and the way there."""
    out=[]
    for step in range(18):
        a=2*np.pi*(step%9)/8
        out.append(dict(trigger=(step%9)/8,stick=(0.,0.) if step%9==8 else (np.cos(a),np.sin(a)),click=step>=9))
    for name in "ab":
        out+=[{name:1.,"stick":s,"trigger":t} for s,t in (((0,0),0),((1,0),1),((-1,0),0),((0,1),.5),((0,-1),0))]
        out+=[{name:x} for x in (.25,.5,.75)]
    return out


TWISTS=(-1.,-.5,.5,1.)


def one(job):
    folder,source,k,which=job; folder,source=Path(folder),Path(source); n=len(poses())
    pose,turn=(poses()[k],0) if k<n else (dict(trigger=k%2),TWISTS[k-n]); whole=not k or turn # the whole hand, not only what moves on the grip
    corners,held,moves=stick_file(folder); right=corners[np.isin(corners[:,8],list(RIGHT.values()))]; stick=twisted(moved_stick(right.copy(),**pose),turn); part=right[::3,8]
    if which=="glove":
        opened=contact.read("glove",folder)[0]; hand=twisted(glove(held,moves,**pose),turn,True); faces=hand.reshape(-1,3,3)
        sleeve=(opened[:,7].reshape(-1,3)==1).all(1); still=(held[:,7].reshape(-1,3)<2e-3).all(1)
        own=[(~sleeve,np.ones(len(part),bool))] if whole else [(~still,np.ones(len(part),bool)),(still&~sleeve,(part!=RIGHT["grip"])&(part!=RIGHT["paddle"])&(part!=RIGHT["mount"]))]
        crossing=sum(len(np.unique(touching(faces[m],stick[n])[:,0])) for m,n in own)
        tips=contact.fingertip_faces(opened); pairs=[(j,j+1) for j in range(4)]+[(0,2)]
        between=[(a,b) for a,b in pairs if len(touching(faces[tips[a]],faces[tips[b]]))]
        tip=lambda j: hand[np.repeat(tips[j],3)]
    else:
        pose_of,digit=body_hand(source,folder); hand,n=pose_of(**pose)
        # Bones alone cannot make the cloth give way: a third of a millimetre is let through.
        crossing=len(np.unique(touching(twisted(hand-n*.35,turn,True).reshape(-1,3,3),stick)[:,0])); between=[]; hand=twisted(hand,turn,True)
        tip=lambda j: hand[digit==(4,0,1,2,3)[j]]
    on="A" if pose.get("a") else "B" if pose.get("b") else "hat"; gaps={}
    if pose.get("a",1) in (0,1) and pose.get("b",1) in (0,1): gaps["thumb"]=gap(tip(0),stick[part==RIGHT[on]])
    gaps["index"]=gap(tip(1),stick[part==RIGHT["trigger"]])
    if not k:
        solid=stick[(part==RIGHT["grip"])|(part==RIGHT["paddle"])|(part==RIGHT["mount"])]
        for j,name in ((2,"middle"),(3,"ring"),(4,"little")): gaps[name]=gap(tip(j),solid)
        if which=="glove":
            palm=(opened[:,8]==10)&(opened[:,1]<398)
        else: palm=digit==-1
        for low in (612,630,648): gaps[f"palm {low}"]=gap(hand[palm&(hand[:,0]>366)&(abs(hand[:,1]-low-9)<9)&(hand[:,2]>98)&(hand[:,2]<140)],solid)
    return which,k,crossing,between,gaps


def same_joints(file,source,folder):
    """The joints that tests/control_stick.cpp wrote are those of body_hand()."""
    hand=body_hand(source,folder)
    if hand is None: return
    rows=np.loadtxt(file); probe=np.array(((.586532,.065954,-.074236),(.65,0,-.05),(.70,-.04,-.1))); worst=0
    if len(rows)!=16*len(poses()): raise ValueError(f"{file}: {len(rows)} joints")
    for n,kw in enumerate(poses()):
        for k,(R,p) in enumerate(hand[0](joints=True,**kw)):
            r=rows[16*n+k]
            if (r[0],r[1])!=(n,k): raise ValueError(f"{file}: order")
            worst=max(worst,np.linalg.norm(probe@r[2:11].reshape(3,3)+r[11:]-(probe@R.T+p),axis=1).max()*1000)
    print(f"joints of the program and of this check: {worst:.4f} mm apart")
    if worst>.05: raise ValueError("the program poses the hand of the body in another way than this check")


def still(folder):
    corners,held,moves=stick_file(folder)
    for a,b in zip(LEFT.values(),RIGHT.values()):
        left=corners[corners[:,8]==a].reshape(-1,3,9)[:,[0,2,1]]; right=corners[corners[:,8]==b].reshape(-1,3,9)
        left[...,[0,3]]*=-1
        if len(left)!=len(right) or not np.allclose(left[...,:8],right[...,:8],atol=1e-6): raise ValueError(f"left and right stick differ in parts {a}/{b}")
    n=len(corners)//6
    print(f"{n} triangles a stick")
    if not 10000<=n<=25000: raise ValueError("triangles of a stick")
    opened,old=contact.read("glove",folder)
    if len(held)!=len(opened) or not np.array_equal(held[:,8],opened[:,8]): raise ValueError("the closed glove belongs to another glove.ac6mesh")
    length=lambda v: np.linalg.norm(v[:,:3].reshape(-1,3,3)-np.roll(v[:,:3].reshape(-1,3,3),1,axis=1),axis=2).ravel()*.64
    before,after=length(opened),length(held); tips=contact.fingertip_faces(opened)
    for name,faces in zip(("thumb","index","middle","ring","little"),tips):
        m=np.repeat(faces,3)&(before>1.); ratio=after[m]/before[m]; print(f"{name}: edge length ratio p95 {np.percentile(ratio,95):.3f}, max {ratio.max():.3f}")
        if np.percentile(ratio,95)>1.15 or ratio.max()>1.5: raise ValueError(f"{name}: fabric overstretched")
    if abs(np.linalg.norm(held[:,3:6],axis=1)-1).max()>.01: raise ValueError("normals of the closed glove")


def check(folder,source,workers=4,joints=None):
    still(folder)
    if joints: same_joints(joints,source,folder)
    kinds=["glove"]+(["body"] if body_hand(source,folder) else [])
    jobs=[(str(folder),str(source),k,w) for w in kinds for k in range(len(poses())+len(TWISTS))]
    with futures.ProcessPoolExecutor(workers) as pool: results=list(pool.map(one,jobs))
    problems=[]
    for w in kinds:
        mine=[r for r in results if r[0]==w]; widest={}
        for _,k,crossing,between,gaps in mine:
            if crossing: problems.append(f"{w}, pose {k}: {crossing} faces in the stick")
            if between: problems.append(f"{w}, pose {k}: fingers {between} cross")
            for name,value in gaps.items(): widest[name]=max(widest.get(name,(0,0)),(value,k))
        print(f"{w}: {len(mine)} poses, widest gap",", ".join(f"{k} {v:.2f}" for k,(v,_) in widest.items()))
        for name,(value,k) in widest.items():
            if value>(4. if name.startswith("palm") else 1.2 if w=="body" else .85): problems.append(f"{w}: {name} floats {value:.2f} mm above the stick in pose {k}")
    if problems: raise ValueError(f"{len(problems)} problems\n"+"\n".join(problems))
    print("Stick and hands OK")


if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("--folder",type=Path,default=ROOT/"offline/addons")
    parser.add_argument("--source",type=Path,default=ROOT/"src")
    parser.add_argument("--workers",type=int,default=4)
    parser.add_argument("--joints",type=Path,help="written by control_stick_test")
    a=parser.parse_args()
    check(a.folder,a.source,a.workers,a.joints)
