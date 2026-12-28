"""Convert the local Gloves_Qa pattern pieces to one reusable glove in millimetres."""
from pathlib import Path
import argparse
import struct
import zipfile
import numpy as np

ROOT = Path(__file__).resolve().parents[1]


def sleeve(pos):
    # Without a pilot body the glove ends in mid-air. A dark undersleeve
    # leaves the cuff, goes on for 4 cm and closes in a rounded end, so no
    # flat cut faces the player who looks down at the levers.
    turns = np.arange(48)*(np.pi/24)
    def section(y,share):
        at = pos[np.abs(pos[:,1]-y)<2][:,[0,2]]-[98,10]
        angles,radii = np.arctan2(at[:,1],at[:,0]),np.linalg.norm(at,axis=1)
        out = []
        for a in turns:
            near = radii[np.cos(angles-a)>np.cos(.145)]
            out.append(np.percentile(near,share) if len(near) else 39)
        return np.array(out)
    # The second texture coordinate is 1 here and 0 on the glove. Only the
    # checks read it. They find the wrist by the ring at y = 176.
    # Under the cloth: never wider than its inner face, also at the pinched
    # side below the thumb.
    hem = .90*section(176,90)
    rings = [(y,np.minimum(hem,.94*section(y,5))) for y in (196,188,180)]
    rings += [(176,hem),(150,.985*hem),(126,.96*hem)]
    rings += [(118-26*np.sin(a),.95*np.cos(a)*hem) for a in np.linspace(0,np.pi/2,9)]
    p = np.array([np.column_stack((98+r*np.cos(turns),np.full(48,y),10+r*np.sin(turns))) for y,r in rings])
    around = np.roll(p,-1,1)-np.roll(p,1,1)
    n = np.cross(around,np.gradient(p,axis=0))
    n[-1] = [0,-1,0]
    n /= np.linalg.norm(n,axis=2,keepdims=True)
    n[:-1] *= np.where((n[:-1]*(p[:-1]-[98,0,10])*[1,0,1]).sum(2,keepdims=True)<0,-1,1)
    v = np.concatenate((p,n,np.broadcast_to([1.,1.,10.],p.shape)),2)
    side = np.roll(v,-1,1)
    first = np.stack((v[:-1],side[:-1],side[1:]),2)
    second = np.stack((v[:-1],side[1:],v[1:]),2)[:-1]  # the tip is one point
    return np.concatenate((first.reshape(-1,3,9),second.reshape(-1,3,9))).astype("<f4")


def settle(v,posed,tri):
    # Relax the glove before export. A second pass gives short seam edges
    # more influence. Keep the moving tips of the index and thumb fixed.
    rest = v[:,:3]
    p = posed[:,:3].copy()
    x,y,z = rest.T
    movable = ((v[:,8]==10)|((v[:,8]==9)&(y<407)))&(y>220)
    edges = np.stack([tri.ravel(),np.roll(tri,1,axis=1).ravel()],axis=1)
    a,b = np.unique(np.sort(edges[movable[edges].any(1)],axis=1),axis=0).T
    length = np.linalg.norm(rest[a]-rest[b],axis=1)
    for step in range(490):
        d = p[a]-p[b]
        current = np.maximum(.001,np.linalg.norm(d,axis=1))
        strain = current/np.maximum(.001,length)-1.
        limit = .035 if step < 430 else .12
        use = np.abs(strain)>limit
        delta = (np.clip(strain[use],-limit,limit)-strain[use])*length[use]/current[use]
        weight = 1/np.maximum(length[use],1) if step>=430 else np.ones(use.sum())
        offset = d[use]*(delta*weight)[:,None]
        motion = np.zeros_like(p)
        np.add.at(motion,a[use],offset)
        np.add.at(motion,b[use],-offset)
        active = np.bincount(np.r_[a[use],b[use]],np.r_[weight,weight],minlength=len(v))
        p[movable] += .84*motion[movable]/np.maximum(.001,active[movable,None])
    out = posed.copy()
    out[:,:3] = p
    return out


def finger_weights(v,tri):
    x,y,z=v[:,:3].T
    # The glove is built out of separate panels. Identify the two panels of
    # each finger beyond the webs, then diffuse their weights into the palm.
    distal = ((y+.6*x>473)|((z>53)&(y>340)))&(v[:,8]==10)
    edges = np.stack([tri.ravel(),np.roll(tri,1,axis=1).ravel()],axis=1)
    sub = edges[distal[edges].all(axis=1)]
    parent = np.arange(len(v))
    for _ in range(60):
        a,b = parent[sub].T
        if np.array_equal(a,b): break
        np.minimum.at(parent,np.maximum(a,b),np.minimum(a,b))
        parent = parent[parent]
    ids,counts = np.unique(parent[distal],return_counts=True)
    seeds = np.zeros(len(v),bool)
    t = np.interp(x,[101,123,133,155],[0,1,1,2])
    for i in ids[counts>40]:
        m = parent==i
        t[m] = np.argmin(abs(x[m].mean()-np.array([94,127,158])))
        seeds[m] = True
    a,b = edges.T
    m = (~seeds)&(v[:,8]==10)&(y>300)
    count = np.bincount(a,minlength=len(v))
    for _ in range(36):
        s = np.bincount(a,t[b],minlength=len(v))
        t[m] = .5*t[m]+.5*s[m]/np.maximum(1,count[m])
    return np.column_stack((np.maximum(1-t,0),1-np.abs(t-1),np.maximum(t-1,0)))


def articulated(vertices,tri):
    """Preserve the glove's original joint spacing. No fingertip targets."""
    ww = finger_weights(vertices,tri)
    # Outer palm angle, wrist angle, and three offsets in glove coordinates.
    root = [-20.,6.,29.,4.,-5.5]
    out = vertices.copy()
    mask = (vertices[:,8]==10)|(vertices[:,8]==9)
    raw = vertices[mask,:3]
    x,y,z = raw.T
    p = raw.copy()
    n = vertices[mask,3:6].copy()

    def smooth(t):
        u = np.clip(t,0,1)
        return u*u*(3-2*u)

    def turn(v,theta):
        c,s = np.cos(theta),np.sin(theta)
        return np.column_stack((c*v[:,0]-s*v[:,1],s*v[:,0]+c*v[:,1]))

    # Joint centres in the YZ plane of the supplied, already flexed OBJ.
    # Rows are middle, ring, little. Columns are MCP, PIP, DIP, fingertip.
    bones = np.array([[[357,4],[414,22],[432,68],[425,108]],
                      [[345,11],[394,30],[406,78],[399,116]],
                      [[319,16],[363,34],[372,70],[361,103]]],float)
    # Additional local joint rotations, in degrees. The short little finger
    # can end on the front face. No requirement to reach the inside edge.
    angles = np.radians([[19.5,.8,10.],[9.,7.5,2.],[-12.,5.25,-1.]])

    # Check the centre lines independently of the fabric at the creases.
    chain = bones.copy()
    for k in (2,1,0):
        for j in range(k+1,4):
            d = chain[:,j]-bones[:,k]
            chain[:,j] = bones[:,k]+turn(d,angles[:,k])
    def lengths(a):
        return np.linalg.norm(np.diff(a,axis=1),axis=2)*.64
    if not np.allclose(lengths(chain),lengths(bones),rtol=0,atol=1e-6):
        raise ValueError("Grip changed a phalanx length")

    # Blend across the webbing. The tips turn towards the neighbouring digit
    # in the source mesh, so the divider is not one plane through the hand.
    weights = ww[mask]
    joints = (weights@bones.reshape(3,-1)).reshape(-1,4,2)
    a = (weights@angles)*smooth((x[:,None]-72)/10)
    for k in (2,1,0):
        center = joints[:,k]
        axis = joints[:,k+1]-joints[:,max(k-1,0)]
        axis /= np.linalg.norm(axis,axis=1,keepdims=True)
        along = ((raw[:,1:]-center)*axis).sum(1)
        theta = smooth((along+19)/38)*a[:,k]
        p[:,1:] = center+turn(p[:,1:]-center,theta)
        n[:,1:] = turn(n[:,1:],theta)

    # Seat the heel by rotating about the existing outer palm contact.
    # All three chains share this rigid transform. Fade into the fixed cuff
    # and the independently animated index at the base of the hand only.
    palm = smooth((y-214)/74)*smooth((x-27)/53)
    # Keep the stitched panel under the thumb seated as the wrist turns.
    palm *= 1.-(1.-smooth((y-268)/77))*(1.-smooth((x-80)/30))
    palm *= 1.-smooth((y-350)/74)*(1.-smooth((x-54)/31))
    palm *= 1.-smooth((y-385)/37)*(1.-smooth((x-72)/6))
    yaw = np.radians(root[0])*palm
    seat = np.array([373.,48.])
    p[:,1:] = seat+turn(p[:,1:]-seat,yaw)
    n[:,1:] = turn(n[:,1:],yaw)
    pitch = np.radians(root[1])*palm
    wrist = np.array([100.,380.])
    p[:,:2] = wrist+turn(p[:,:2]-wrist,pitch)
    n[:,:2] = turn(n[:,:2],pitch)
    p += palm[:,None]*np.array(root[2:5])
    p[:,0] -= 32*palm*(1-smooth((y-294)/84))
    # Keep the index web from being pulled down by the middle knuckle.
    p[:,0] -= 8.*palm*smooth((y-350)/34)*(1-smooth((y-389)/30))*(1-smooth((x-75)/31))
    # Splay the little finger about its knuckle and allow compression
    # across the finger pads. These offsets are in the original OBJ units.
    spread = np.radians(6.)*weights[:,2]*palm
    p[:,[0,2]] = [182,14]+turn(p[:,[0,2]]-[182,14],-spread)
    n[:,[0,2]] = turn(n[:,[0,2]],-spread)
    p[:,0] -= .09*(x-weights@[94.,127.,156.])*palm*smooth((z-24)/38)
    p[:,0] -= 3.*smooth((x-100)/45)*palm*(1-smooth((z-43)/24))
    p[:,2] += (8.*weights[:,0]+2.5*weights[:,1])*palm*smooth((y-305)/57)
    p[:,1] += (4.35*weights[:,2]-(13.0*weights[:,0]+2.7*weights[:,1])*smooth((y-328)/58))*palm
    p[:,2] -= 1.6*smooth((x-120)/15)*np.exp(-((y-339)/16)**2)
    # Cup the outside of the hand without pulling the short finger
    # all the way across the shaft.
    cup = weights[:,2]*palm
    p[:,2] -= 3.2*cup*smooth((y-311)/22)*(1.-smooth((z-44)/15))
    p[:,1] += 5.*cup*smooth((y-326)/22)
    # The separate trigger contact patch is animated in the shader.
    fixed = (vertices[mask,8]==9)&(y>=422)
    p[fixed] = raw[fixed]
    n[fixed] = vertices[mask,3:6][fixed]
    out[mask,:3] = p
    out[mask,3:6] = n
    return settle(vertices,out,tri)


def seat_wrist(closed):
    # Un-tilted right grip in millimetres. Cup the thenar pad against the
    # handle and bend the wrist towards the forearm. Beyond the wrist the
    # entire cuff (including the sleeve) rotates as a single piece.
    out = closed.reshape(-1,9)
    x,y,z = ([385,661,121]+(out[:,[2,0,1]].astype(float)-[57,97,343])*[-.64,-.64,.64]).T
    def smooth(t):
        t = np.clip(t,0,1)
        return t*t*(3-2*t)
    pad = smooth((y-636)/35)*smooth((x-372)/14)*(1-smooth((z-129)/19))
    pull = .36*pad*(3+3.3*smooth((z-109)/14))
    # Seat the base of the thumb separately so the middle knuckle does not
    # have to take the stretch. Fade out before the moving thumb pad.
    thenar = smooth((y-656)/11)*(1-smooth((y-671)/20))*smooth((x-377)/10)
    pull += 4.4*thenar*smooth((z-109)/12)*(1-smooth((z-133)/15))
    pull += 3*smooth((x-397)/35)*(1-smooth((z-96)/28))*smooth((z-45)/46)
    arc = .54
    theta = arc*np.clip((100-z)/40,0,1)
    s,c = np.sin(theta),np.cos(theta)
    dx = x-pull-402
    tail = np.minimum(z-60,0)
    px = 402+c*dx+40*(c-1)/arc+tail*s
    pz = 100-40*s/arc+tail*c-s*dx+np.maximum(z-100,0)
    out[:,2] -= (px-x)/.64
    out[:,1] += (pz-z)/.64
    out[:,4],out[:,5] = c*out[:,4]+s*out[:,5],c*out[:,5]-s*out[:,4]
    return closed


def prepare(candidate=False):
    with zipfile.ZipFile(ROOT/"参考/Gloves_Qa.zip") as archive:
        lines = archive.read("Gloves_Qa/Gloves_Qa.obj").splitlines()
    def values(tag):
        return np.array([r.split()[1:4] for r in lines if r.startswith(tag)], np.float32)
    pos, normals = values(b"v "), values(b"vn ")
    if pos.shape != (90043, 3) or normals.shape != pos.shape:
        raise ValueError("Unknown glove revision")
    triangles = []
    material = np.zeros(len(pos), np.float32)
    for line in lines:
        if line.startswith(b"g "):
            group = int(line.split(b"_")[-1])
        if not line.startswith(b"f "):
            continue
        idx = [tuple(map(int, f.split(b"/"))) for f in line.split()[1:]]
        if len(idx) not in (3,4) or any(v!=n or not 1<=v<=len(pos) for v,_,n in idx):
            raise ValueError("Unexpected glove face")
        ids = [v-1 for v,_,_ in idx]
        material[ids] = (2 if group in (4336,4338,4339,4340,4343,4344) else
                         1 if group in (4328,4352,4357,4358,4331,4334,4335,4337,4341) else 0)
        triangles.append(ids[:3])
        if len(ids)==4:
            triangles.append([ids[0],ids[2],ids[3]])

    # Collapse vertices within each pattern material. Preserve both sides of
    # thin stitched panels by splitting cells along the dominant normal.
    primary = np.argmax(np.abs(normals), axis=1)
    direction = np.sign(normals[np.arange(len(pos)), primary])*(primary+1)
    key = np.column_stack((np.floor(pos/3.8), material, direction))
    _, inv = np.unique(key, axis=0, return_inverse=True)
    inv = inv.ravel()
    tri = inv[np.array(triangles)]
    tri = tri[(tri[:,0]!=tri[:,1]) & (tri[:,0]!=tri[:,2]) & (tri[:,1]!=tri[:,2])]
    counts = np.bincount(inv)
    def average(a):
        return np.column_stack([np.bincount(inv, weights=v)/counts for v in a.T])
    p, n = average(pos), average(normals)
    n /= np.maximum(1e-6, np.linalg.norm(n, axis=1, keepdims=True))
    # The tip of the thumb passes beside the index finger.
    thumb = (p[:,0]<31) | ((p[:,0]<60)&(p[:,1]<395)&(p[:,2]>48))
    index = (p[:,0]<72)&~thumb
    part = np.where(thumb, 8, np.where(index, 9, 10))
    vertices = np.column_stack((p, n, average(material[:,None]), np.zeros(len(p)), part))
    data = np.concatenate((vertices[tri].astype("<f4"),sleeve(pos)))
    if not np.isfinite(data).all() or not 0<len(data)<=180000:
        raise ValueError("Invalid glove data")
    folder = ROOT/("build/grip-candidate" if candidate else "offline/addons")
    if candidate:
        folder.mkdir(parents=True,exist_ok=True)
    out = folder/"glove.ac6mesh"
    tmp = out.with_suffix(".tmp")
    closed = np.concatenate((articulated(vertices,tri)[tri].astype("<f4"),sleeve(pos)))
    closed = seat_wrist(closed)
    if not np.isfinite(closed).all():
        raise ValueError("Invalid closed glove data")
    tmp.write_bytes(struct.pack("<8sI", b"AC6GLV02", len(data)*3)+data.tobytes()+closed.tobytes())
    tmp.replace(out)
    print(f"{len(triangles)} -> {len(data)} triangles per glove in {out}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--candidate",action="store_true",help="Write joint-based grip under build only")
    prepare(parser.parse_args().candidate)
