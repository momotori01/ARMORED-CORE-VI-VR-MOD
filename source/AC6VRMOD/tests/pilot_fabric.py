"""Check exported pilot_motion.cpp poses against the installed sleeve and glove meshes.

Pass the snapshot text file as the only argument. Requires NumPy. No runtime,
display or device access. Coordinates are in cockpit millimetres.
"""
from collections import Counter
import sys
from pathlib import Path
import numpy as np

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import check_contact as c
import check_pilot as p

raw,closed=c.read("glove")
pilot=np.array(list(p.read_mesh()))
# pilot_motion.cpp exports the 12 original body matrices. Keep that
# independent regression meaningful after installing a native-hand suit.
with p.MESH.open('rb') as stream:
    native=stream.read(8)==b"AC6PLT02"
if native:
    sleeves=pilot[pilot[:,8].astype(int)==17]
    _,idx=np.unique(sleeves[:,:3],axis=0,return_inverse=True)
    idx=idx.reshape(-1,3)
    codes=(sleeves[:,6].astype(int)[:,None]>>np.arange(0,24,6))&63
    hand=(codes[:,0]>=12).reshape(-1,3).any(1)
    # Include the forearm-weighted cuff attached to each hand.
    while True:
        region=np.isin(idx,idx[hand]).any(1)
        if np.array_equal(region,hand):break
        hand=region
    body=np.repeat(~hand,3)
    pilot=sleeves[body]
    if len(pilot)!=1710*3 or np.any(codes[body]>=12):
        raise ValueError("Unexpected PLT02 sleeve layout")
    pilot[:,6]=codes[body]@[1,16,256,4096]
cabin=c.read("cockpit")[0]


def fabric(side,palette):
    # Match cockpit.cpp: the fourth weight takes the quantization residue.
    v=pilot[(pilot[:,8].astype(int)==17)&((pilot[:,0]>0)==side)]
    indices=(v[:,6].astype(int)[:,None]>>np.arange(0,16,4))&15
    w=((v[:,7].astype(int)[:,None]>>np.arange(0,24,8))&255)/255.
    mat=np.einsum('nj,njkl->nkl',np.column_stack((w,1-w.sum(1))),palette[indices])
    return np.einsum('nij,nj->ni',mat,np.column_stack((v[:,:3],np.ones(len(v)))))*1e3



def glove(index,grip):
    # Free fingers bend in two stages. Held hands use check_contact.grip_pose.
    v=raw[:,:3].copy()
    thumb=raw[:,8]==8
    base=np.column_stack((np.where(thumb,295,355-np.maximum(v[:,0]-105,0)*.28),np.where(thumb,43,4)))
    reach=v[:,1]-base[:,0]+.48*np.maximum(v[:,2]-base[:,1],0)
    curl=np.where(raw[:,8]==9,index,grip)-.55
    a=curl*np.where(thumb,.38,1.02)*c.smooth((reach+10)/37)
    b=curl*np.where(thumb,.12,1.25)*c.smooth((reach-48)/42)
    v[:,1:]=c.bend(c.bend(v[:,1:],base+[54,24],b),base,a)
    return (v[:,[2,0,1]]-[57,97,343])*[-.64,-.64,.64]



def shapes(row):
    name,*fields=row.split()
    data=np.array(fields,dtype=float)
    if data.size!=163 or not np.isfinite(data).all() or data[0] not in (0,1):
        raise ValueError(f"invalid snapshot for {name}")
    side=int(data[0])
    index,grip,x,y,trigger,held=data[1:7]
    basis=data[7:16].reshape(3,3)
    origin=data[16:19]*1e3
    palette=data[19:].reshape(12,3,4)
    cloth=fabric(side,palette)
    if held:
        local=c.grip_pose(closed,trigger,(x,y),held==2)-[385,661,121]
    else:
        local=glove(index,grip)
    if not side:
        local[:,0]*=-1
    hand=local@basis+origin
    return name,hand,cloth

def held_lever(row):
    data=np.array(row.split()[1:],dtype=float)
    side=int(data[0])
    x,y,trigger,held=data[3:7]
    basis=data[7:16].reshape(3,3)
    origin=data[16:19]*1e3
    stick=c.control(cabin[np.isin(cabin[:,8],[3,13,15])],trigger,(x,y),held==2)-[385,661,121]
    if not side:
        stick[:,:,0]*=-1
    return stick@basis+origin


# The free left stick rests six degrees forward. For held sticks apply the
# actual stick basis after animating the trigger and hat in local space.
lever=cabin[np.isin(cabin[:,8],[1,12,14]),:3]*1e3
lever[:,1:]=c.bend(lever[:,1:],[499,155],.104719755)
lever=lever.reshape(-1,3,3)


def touches(points,stick):
    triangles=points.reshape(-1,3,3)
    def nearby(a,b):
        return a[((a.max(1)>=b.min((0,1)))&(a.min(1)<=b.max((0,1)))).all(1)]
    triangles=nearby(triangles,stick)
    return triangles.size and len(c.collisions(triangles,nearby(stick,triangles)))


def check(path):
    cases=Counter()
    # Use the wrist fabric only. Touching the fingers farther up the hand
    # cannot count as a continuous sleeve. Nor can the glove's own
    # undersleeve, which is there for the view without a body.
    cuff=(raw[:,1].reshape(-1,3).max(1)<235)&(raw[:,7].reshape(-1,3).max(1)==0)
    for row in Path(path).read_text(encoding="ascii").splitlines():
        name,hand,sleeve=shapes(row)
        cases[name]+=1
        label=f"{name} frame {cases[name]}"
        if name=="thumb-straight":
            label+=f" at {2*(cases[name]-1)} mm lift"
        wrist=hand.reshape(-1,3,3)[cuff]
        if not len(c.collisions(wrist,sleeve.reshape(-1,3,3))):
            raise ValueError(f"{label}: sleeve detached from glove")
        if name in ("left","right"):
            if touches(sleeve,held_lever(row)):
                raise ValueError(f"{label}: sleeve cuts into stick")
        elif touches(hand,lever) or touches(sleeve,lever):
            raise ValueError(f"{label}: hand or sleeve touches released left lever")
    expected={"left":9,"right":9,"thumb-purge":8,"index-COM":10,
              "thumb-COM":10,"index-volume":17,"thumb-volume":17,"thumb-straight":31}
    if cases!=expected:
        raise ValueError(f"incomplete motion capture: {cases}")
    print(f"Pilot fabric OK: {sum(cases.values())} poses, cuff overlap and stick clearance")


if __name__=="__main__":
    if len(sys.argv)!=2:
        raise SystemExit("Usage: python -I tests/pilot_fabric.py <snapshots.txt>")
    check(sys.argv[1])
