"""Check the prepared stick, trigger, hat and static grip in cockpit millimetres."""
from pathlib import Path
import argparse
import struct
import numpy as np

root = Path(__file__).resolve().parents[1]/"offline"/"addons"


def mesh(path, magic, copies):
    with (root/path).open("rb") as stream:
        tag, count = struct.unpack("<8sI",stream.read(12))
        if tag != magic or not 0<count<=600000 or count%3:
            raise ValueError(f"wrong version or vertex count in {path}")
        values = np.fromfile(stream, "<f4", count=copies*count*9)
    if not np.isfinite(values).all():
        raise ValueError("invalid vertex")
    return values.reshape(copies, count, 9)


def check(candidate=False):
    parts = mesh("cockpit.ac6mesh", b"AC6CAB03", 1).reshape(-1,3,9)
    for left,right,count in ((1,3,2706),(12,13,220),(14,15,140)):
        mirrored = parts[parts[:,0,8]==left][:,[0,2,1],:8].copy()
        mirrored[:,:,[0,3]] *= -1
        if len(mirrored)!=count or not np.array_equal(mirrored,parts[parts[:,0,8]==right,:,:8]):
            raise ValueError(f"left/right mismatch in parts {left}/{right}")
    glove = root.parents[1]/"build/grip-candidate/glove.ac6mesh" if candidate else root/"glove.ac6mesh"
    opened,closed = mesh(glove, b"AC6GLV02", 2)
    # The webbing at the base of the index moves with the palm.
    unchanged = ((opened[:,8]==8)&(opened[:,1]>=400))|((opened[:,8]==9)&(opened[:,1]>=422))
    if not np.array_equal(opened[unchanged],closed[unchanged]):
        raise ValueError("fixed grip changes a separately animated part")
    # The ring of the undersleeve in the mouth of the glove.
    cuff = closed[(opened[:,7]==1)&(opened[:,1]==176)]
    if not len(cuff) or abs(385-(cuff[:,2].mean()-57)*.64-383)>5:
        raise ValueError("wrist flares outside grip")
    y = 661-(closed[:,0]-97)*.64
    # Check the actual fabric in addition to the skeleton. Exclude sub-mm
    # edges at duplicated seams, where the ratio is numerically unstable.
    def edge_lengths(v):
        p = v[:,:3].reshape(-1,3,3)
        return np.linalg.norm(p-np.roll(p,1,axis=1),axis=2).ravel()*.64
    before,after = edge_lengths(opened),edge_lengths(closed)
    last = 700
    for name,center in (("middle",94),("ring",128),("little",158)):
        finger = (opened[:,8]==10)&(abs(opened[:,0]-center)<12)&(opened[:,1]>328)
        edges = finger & np.roll(finger.reshape(-1,3),1,axis=1).ravel() & (before>1.)
        if edges.sum()<30:
            raise ValueError(f"missing finger geometry for {name}")
        ratio = after[edges]/before[edges]
        p95 = np.percentile(ratio,95)
        height = np.median(y[finger])
        if last-height<13 or not 599<height<663:
            raise ValueError(f"wrong finger height for {name}")
        print(f"{name}: y={height:.1f} mm, edge length ratio p95={p95:.3f}, max={ratio.max():.3f}")
        if p95>1.15 or ratio.max()>1.5:
            raise ValueError(f"{name} fabric overstretched")
        last=height
    print("Twin controls and finger geometry OK. Check surface contact with check_contact.py.")


if __name__=="__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--candidate",action="store_true")
    check(parser.parse_args().candidate)
