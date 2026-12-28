"""Contact inspection of the local glove and controls. All distances in millimetres."""
import argparse
import numpy as np
import struct
import sys
from pathlib import Path

sys.path.insert(0,str(Path(__file__).resolve().parent))
from prepare_gloves import finger_weights

ROOT=Path(__file__).resolve().parents[1]/"offline/addons"

def read(name,folder=ROOT):
    with (folder/(name+".ac6mesh")).open("rb") as f:
        tag,count=struct.unpack("<8sI",f.read(12))
        copies=2 if name=="glove" else 1
        if tag!=(b"AC6GLV02" if name=="glove" else b"AC6CAB03") or count%3 or not 0<count<=600000:
            raise ValueError(f"Invalid {name} header")
        data=np.fromfile(f,"<f4",count=count*9*copies).reshape(copies,count,9).astype(float)
        if not np.isfinite(data).all():raise ValueError(f"Invalid {name} data")
        return data


def overlap(a,b):
    # SAT on corresponding triangle pairs. Include face normals and all
    # edge cross products. Ignore duplicated vertices in degenerate faces.
    u = np.roll(a,1,axis=1)-a
    v = np.roll(b,1,axis=1)-b
    n = np.cross(u[:,0],u[:,1])
    m = np.cross(v[:,0],v[:,1])
    valid = (np.linalg.norm(n,axis=1)>1e-8)&(np.linalg.norm(m,axis=1)>1e-8)
    for axis in [n,m]+[np.cross(x,y) for x in u.transpose(1,0,2) for y in v.transpose(1,0,2)]:
        ap=np.einsum("ijk,ik->ij",a,axis)
        bp=np.einsum("ijk,ik->ij",b,axis)
        valid &= (ap.min(1)<=bp.max(1))&(bp.min(1)<=ap.max(1))
    return valid


def collisions(a,b):
    lo,hi=a.min(1),a.max(1)
    hits=[]
    for j,(low,high) in enumerate(zip(b.min(1),b.max(1))):
        ids=np.where((lo[:,0]<=high[0])&(hi[:,0]>=low[0])&(lo[:,1]<=high[1])&
                     (hi[:,1]>=low[1])&(lo[:,2]<=high[2])&(hi[:,2]>=low[2]))[0]
        if len(ids):hits.append(np.column_stack((ids,np.full(len(ids),j))))
    if not hits:return np.empty((0,2),int)
    pairs=np.concatenate(hits)
    return pairs[overlap(a[pairs[:,0]],b[pairs[:,1]])]


def bend(p,c,angle):
    d=p-c
    k=np.stack((-d[:,1],d[:,0]),axis=1)
    a=np.asarray(angle).reshape(-1,1)
    return c+d*np.cos(a)+k*np.sin(a)


def smooth(t):
    u=np.clip(t,0,1)
    return u*u*(3-2*u)


def grip_pose(raw,trigger=0,stick=(0,0),click=False):
    p=raw[:,:3].copy()
    thumb=raw[:,8]==8
    index=raw[:,8]==9
    base=np.column_stack((np.where(thumb,295,355-np.maximum(p[:,0]-105,0)*.28),np.where(thumb,43,4)))
    reach=p[:,1]-base[:,0]+.48*np.maximum(p[:,2]-base[:,1],0)
    curl=np.where(thumb,.94,np.where(index,.691+.05*trigger,.55))
    a=(curl-.55)*np.where(thumb,.38,1.02)*smooth((reach+10)/37)
    b=(curl-.55)*np.where(thumb,.12,1.25)*smooth((reach-48)/42)
    p[:,1:]=bend(bend(p[:,1:],base+[54,24],b),base,a)
    q=[385,661,121]+(p[:,[2,0,1]]-[57,97,343])*[-.64,-.64,.64]
    q[thumb]+=smooth((reach[thumb]-10)/75)[:,None]*[5*stick[0],15+5*stick[1],-3 if click else -5]
    q[index,1]-=13*smooth((reach[index]-16)/71)
    return q


def control(c,trigger=0,stick=(0,0),click=False):
    a=c[:,:3].copy()*1000
    s=c[:,8]==13
    a[s,1:]=bend(a[s,1:],[699,168],.245*trigger)
    a[c[:,8]==15]+=[5*stick[0],5*stick[1],2 if click else 0]
    return a.reshape(-1,3,3)


def closest(points,triangles):
    # Distance to the actual triangular face, including the three edges.
    if not len(points) or not len(triangles):raise ValueError("No contact samples")
    best=np.inf
    for tri in triangles:
        lo,hi=tri.min(0),tri.max(0)
        if ((points.min(0)>hi+best).any() or (points.max(0)<lo-best).any()):continue
        n=np.cross(tri[1]-tri[0],tri[2]-tri[0])
        if np.dot(n,n)<1e-10: continue
        n=n/np.linalg.norm(n)
        side=np.ones(len(points),bool)
        for j in range(3):
            a=tri[j-1]
            b=tri[j]-a
            d=points-a
            side&=(d@np.cross(n,b))>=0
            t=np.clip((d@b)/(b@b),0,1)
            diff=d-t[:,None]*b
            best=min(best,np.sqrt((diff**2).sum(1).min()))
        if side.any():best=min(best,np.abs((points[side]-tri[0])@n).min())
    return best


def palm_clearance(opened,q,handle):
    # Only the outside of the grip. Exclude fingers which turn back around
    # the far side, and sample the heel independently of the knuckles.
    palm=(opened[:,8]==10)&(opened[:,1]<398)&(q[:,0]>380)&(q[:,1]>611)&(q[:,1]<651)
    for z in (110,120,130,140):
        samples=q[palm & (np.abs(q[:,2]-z)<3)]
        gap=closest(np.unique(samples,axis=0),handle)
        print(f"palm z={z} mm: nearest sampled gap {gap:.2f} mm")
        if gap>2.:raise ValueError(f"Palm floats at z={z} mm")
    # Do not accept a single contact at the little finger while the
    # thenar pad and the wrist open outwards.
    upper=(q[:,1]>651)&(q[:,1]<675)&(q[:,0]>373)
    for z in (115,125,135):
        points=q[upper & (np.abs(q[:,2]-z)<6)]
        gap=closest(np.unique(points,axis=0),handle)
        print(f"upper palm z={z} mm: nearest sampled gap {gap:.2f} mm")
        if gap>5.:raise ValueError(f"Upper palm floats at z={z} mm")
    cuff=q[(opened[:,7]==1)&(opened[:,1]==176)]  # ring of the undersleeve
    if not len(cuff) or abs(cuff[:,0].mean()-369)>20:
        raise ValueError("Cuff opens away from the grip")


def fingertip_faces(opened):
    # Identify the separate panels beyond the webs on the unchanged open mesh.
    # Do not classify a pair of adjacent faces on one joint as two fingers.
    _,ids,inv=np.unique(opened[:,:3],axis=0,return_index=True,return_inverse=True)
    inv=inv.ravel()
    weights=finger_weights(opened[ids],inv.reshape(-1,3))[inv]
    x,y,z=opened[:,:3].T
    labels=np.argmax(weights,axis=1)+2
    lower=(opened[:,8]==10)&((y+.6*x>473)|((z>53)&(y>340)))
    labels[~lower]=-1
    labels[(opened[:,8]==9)&(y>401)]=1
    labels[(opened[:,8]==8)&(y>340)]=0
    faces=[(labels.reshape(-1,3)==i).all(1) for i in range(5)]
    if not all(m.any() for m in faces):raise ValueError("Missing fingertip panel")
    return faces


def check(candidate=False):
    opened,raw=read("glove",ROOT.parents[1]/"build/grip-candidate" if candidate else ROOT)
    cockpit=read("cockpit")[0]
    c=cockpit[np.isin(cockpit[:,8],[3,13,15])]
    # Mirrored positions and winding are verified separately by check_grip.
    # Both glove and handle get the same rigid tilt, so the relative pose
    # only depends on trigger, thumbstick and click.
    gaps={name:[] for name in ("thumb","index","middle","ring","little")}
    tips=fingertip_faces(opened)
    for step in range(18):
        theta=2*np.pi*(step%9)/8
        stick=(0.,0.) if step%9==8 else (np.cos(theta),np.sin(theta))
        trigger=(step%9)/8
        click=step>=9
        q=grip_pose(raw,trigger,stick,click)
        b=control(c,trigger,stick,click)
        if not step:palm_clearance(opened,q,b[c[::3,8]==3])
        glove=q.reshape(-1,3,3)
        pairs=collisions(glove,b)
        if len(pairs):
            raise ValueError(f"{step}: {len(np.unique(pairs[:,0]))} intersecting glove faces")
        for j in range(1,3 if step else 5):
            if len(collisions(glove[tips[j-1]],glove[tips[j]])):
                raise ValueError(f"{step}: adjacent fingers {j-1} and {j} intersect")
        for i,name in enumerate(gaps):
            if step and i>=2:break
            tag,ctrl=((8,15),(9,13),(10,3),(10,3),(10,3))[i]
            mask=(raw[:,8]==tag)&(q[:,2]>99)
            if i>=2:
                mask&=(abs(opened[:,0]-(94,128,158)[i-2])<12)&(opened[:,1]>(357,345,319)[i-2])
            pts=np.unique(q[mask],axis=0)
            gaps[name].append(closest(pts,b[c[::3,8]==ctrl]))
    for name,values in gaps.items():
        print(f"{name}: nearest sampled vertex to surface {min(values):.3f}..{max(values):.3f} mm")
        if max(values)>.85:raise ValueError(f"{name} too far from control")
    print("18 poses without grip intersections or adjacent fingertip collisions")


if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("--candidate",action="store_true")
    check(parser.parse_args().candidate)
