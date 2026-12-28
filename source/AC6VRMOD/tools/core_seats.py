"""Room for the cockpit inside each of the 17 stock cores, from the measured outer points and joints.

The cabin is never scaled. Everything is in metres, right/up/forward, from BD_Root.
Only the outer surface of a core was measured (vertices of its first mesh, no faces). A point counts
as inside when, along all three axes, measured surface lies on both sides of it: an estimate of the
closed outline, good to about 5 cm. It says nothing about inner parts.
"""
from pathlib import Path
import json
import re
import struct
import sys

import numpy as np

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
CATALOG=(ROOT/'src/stock_cores.inc').read_text(encoding='utf-8')
CORES={int(k):v for k,v in re.findall(r'AC6_CORE\((\d+), "(.*?)"\)',CATALOG)}
HOME=np.array([0.,1.05,-.28])      # the eye in cabin coordinates
CELL=.05
JOINTS=('root','spine','neck','head','left','right')


def records():
    """Joints and outer points per core, joints and points in the same frame."""
    joints,points={},{}
    for folder in sorted((ROOT/'offline/addons').glob('core-20261221-*')):
        file=folder/'core-joints.txt'
        if file.exists():
            for line in file.read_text().splitlines():
                v=line.split()
                if len(v)==19: joints[int(v[0])]=np.array(v[1:],float).reshape(6,3)
        for file in folder.glob('core-points-*.bin'):
            raw=file.read_bytes()
            m,count=struct.unpack_from('<4sI',raw)[1],struct.unpack_from('<I',raw,36)[0]
            if raw[:4]==b'ACP1' and len(raw)==112+12*count:
                points[m]=np.frombuffer(raw,'<f4',offset=112).astype(float).reshape(-1,3)
        for file in folder.glob('core-shell-*.acs'):
            raw=file.read_bytes()
            m,count=struct.unpack_from('<4sI',raw)[1],struct.unpack_from('<I',raw,36)[0]
            if raw[:4]==b'ACS1' and len(raw)==40+12*count and m not in points:
                points[m]=np.frombuffer(raw,'<f4',offset=40).astype(float).reshape(-1,3)
    out={}
    for m in CORES:
        j=joints[m]
        p=points[m]
        out[m]=(j-j[0]*[0,1,1],p-j[0]*[0,1,1])
    return out


REACH=20                           # cells: distances are exact up to 1 m, capped beyond


def edt(mask):
    """Distance of every cell to the nearest set cell, in cells, capped at REACH."""
    d=np.where(mask,0.,float(REACH*REACH)).astype(np.float32)
    for axis in range(3):
        d=np.moveaxis(d,axis,0)
        best=d.copy()
        for k in range(1,min(REACH,len(d))):
            np.minimum(best[k:],d[:-k]+k*k,out=best[k:])
            np.minimum(best[:-k],d[k:]+k*k,out=best[:-k])
        d=np.moveaxis(best,0,axis)
    return np.sqrt(d)


class Hull:
    """Signed distance to the estimated closed outline: positive inside."""
    def __init__(self,points,cell=CELL,bridge=8,pad=22):
        self.cell=cell
        self.lo=points.min(0)-pad*cell
        n=np.ceil((points.max(0)+pad*cell-self.lo)/cell).astype(int)+1
        self.n=n
        at=np.rint((points-self.lo)/cell).astype(int)
        keep=np.ones(n,bool)
        for axis in range(3):
            u,v=[k for k in range(3) if k!=axis]
            far=np.full((n[u],n[v]),-1e6);near=far.copy()
            np.maximum.at(far,(at[:,u],at[:,v]),at[:,axis])
            np.maximum.at(near,(at[:,u],at[:,v]),-at[:,axis])
            # Flat plates have vertices only at their corners. A grey closing carries both
            # surfaces across gaps up to twice `bridge` cells and leaves the rim in place.
            far,near=self.closing(far,bridge),self.closing(near,bridge)
            k=np.arange(n[axis])[:,None,None]
            keep&=np.moveaxis((k<=far)&(-k<=near),0,axis)
        self.inside=keep
        self.field=(edt(~keep)-edt(keep))*cell

    @staticmethod
    def closing(a,r):
        def run(a,fn,fill):
            for axis in (0,1):
                a=np.moveaxis(a,axis,0)
                q=np.pad(a,((r,r),(0,0)),constant_values=fill)
                a=np.moveaxis(fn.reduce([q[k:k+len(a)] for k in range(2*r+1)]),0,axis)
            return a
        return run(run(a,np.maximum,-1e6),np.minimum,1e6)

    def at(self,p):
        """Trilinear signed distance. Far outside the grid it is the distance to the grid."""
        q=(p-self.lo)/self.cell
        edge=np.clip(q,0,self.n-1.001)
        extra=np.linalg.norm(q-edge,axis=-1)*self.cell
        i=np.floor(edge).astype(int);f=edge-i
        v=0
        for c in np.ndindex(2,2,2):
            w=np.prod(np.where(np.array(c)==1,f,1-f),axis=-1)
            v=v+w*self.field[tuple((i+c)[...,k] for k in range(3))]
        return v-extra


def hull(model,points):
    """The hull of one core, kept in build/tmp/ws-fit/hulls (a few seconds to make)."""
    import hashlib
    folder=ROOT/'build/tmp/ws-fit/hulls'
    key=hashlib.sha256(points.tobytes()+Path(__file__).read_bytes().split(b'def hull(')[0]).hexdigest()[:16]
    file=folder/f'{model}-{key}.npz'
    h=object.__new__(Hull)
    if file.exists():
        with np.load(file) as z:
            h.cell,h.lo,h.n,h.field=float(z['cell']),z['lo'],z['n'],z['field']
    else:
        h=Hull(points)
        folder.mkdir(parents=True,exist_ok=True)
        np.savez_compressed(file,cell=h.cell,lo=h.lo,n=h.n,field=h.field.astype(np.float32))
    h.inside=h.field>0
    return h


# The cabin, relative to the eye.
def clearance(p):
    """monitorClearance of src/monitor.hpp: distance-like, positive inside the display."""
    x,y,z=np.moveaxis(p,-1,0)
    nose,curve=.7371+.27*.4894,(.6029-.4647)/.8634**2
    side=.6029-(.6029-.4647)*.25-curve*(z+.1263)**2
    gap=np.minimum(np.minimum(nose-z-.27*y-.29*x*x,.89+z),side-abs(x))
    return np.minimum(np.minimum(y+.035,1.62-y),gap-np.maximum(0,y-1.385))


def display(n=2600):
    """Points spread evenly over the display surface, floor included."""
    k=np.arange(n)+.5
    up=1-2*k/n;turn=np.pi*(1+5**.5)*k;r=np.sqrt(1-up*up)
    ray=np.stack([r*np.cos(turn),up,r*np.sin(turn)],1)
    centre=np.array([0,.8,-.05])
    lo,hi=np.zeros(n),np.full(n,3.)
    for _ in range(30):
        mid=(lo+hi)/2;ok=clearance(centre+ray*mid[:,None])>0
        lo,hi=np.where(ok,mid,lo),np.where(ok,hi,mid)
    return centre+ray*lo[:,None]-HOME


def cabin():
    """name -> points relative to the eye. `room` samples the volume behind the display."""
    raw=(ROOT/'offline/addons/cockpit.ac6mesh').read_bytes()
    if raw[:8]!=b'AC6CAB03': raise ValueError('expected CAB03')
    d=np.frombuffer(raw,'<f4',count=9*struct.unpack_from('<I',raw,8)[0],offset=12).reshape(-1,9)
    v,part=d[:,:3].astype(float),d[:,8].astype(int)
    x,y,z=abs(v[:,0]),v[:,1],v[:,2]
    pedal=(part==0)&(x>.109)&(x<.274)&(y>.018)&(y<.28)&(z>.70)&(z<.916)
    deck=(part==0)&(y>.45)&(y<.62)&(x>.28)&(x<.59)&(abs(z)<.47)
    def thin(p,size=.04): return np.unique(np.rint((p-HOME)/size),axis=0)*size
    g=np.stack(np.meshgrid(np.arange(-.6,.61,.06),np.arange(0,1.63,.06),np.arange(-.88,.92,.06),indexing='ij'),-1).reshape(-1,3)
    return dict(seat=thin(v[part==2]),
                hands=thin(v[np.isin(part,(1,3,12,13,14,15))|deck]),
                console=thin(v[np.isin(part,(5,6,7))&(y>.29)&(z<.915)]),
                pedals=thin(v[pedal]),display=display(),room=g[clearance(g)>0]-HOME)


VERSIONS=4,5                                  # the two seats to compare (seat-version.txt)
CHIN=-0.28,0.99                                 # the chin of LOADER 4's head part, up and ahead of the Head joint, where the game draws it (ChrCtrl+0x3B0; 12-23, both eyes)


def chin(eye,j):
    """Degrees up from straight ahead to the chin of the longest head part measured so far."""
    return float(np.degrees(np.arctan2(j[3][1]+CHIN[0]-eye[1],j[3][2]+CHIN[1]-eye[2])))


def seat_now(m,j):
    """rig::place before this work, for the comparison."""
    root,_,neck,*_=j
    if m==3010: return np.array([0,root[1]+1.04,root[2]-.20])
    if m==8070: return np.array([0,min(root[1]+1.42,neck[1]-.56),np.clip(neck[2]+.04,root[2]-.25,root[2]+1.25)])
    return np.array([0,min(root[1]+1.19,neck[1]-.56),np.clip(neck[2]+.48,root[2]-.15,root[2]+1.25)])


def measure(h,eye,parts):
    """How far each group sticks out (m), the share outside, and the room lost."""
    out={}
    for k,p in parts.items():
        d=h.at(p+eye)
        out[k]=(float(max(0,-d.min())),float((d<-.025).mean()))
    return out


def table():
    """One row per core: the seat before and after, and how it fits."""
    from verify_registration import fit
    parts,out=cabin(),{}
    for m,(j,p) in records().items():
        h=hull(m,p);row=[]
        for version in VERSIONS:
            e=fit(j,m,version=version)[0]
            f=measure(h,e,parts);k,head=j[2]-e,j[3]-e
            arm=np.degrees(np.arctan2(j[4:,2].max()-e[2],abs(j[4:,0]).min()))
            row.append(dict(up=e[1],ahead=e[2],out=f['display'][0],outside=f['room'][1],seat=f['seat'][0],
                            hands=f['hands'][0],pedals=f['pedals'][0],neck=k[1:],head=head[1:],
                            chin=chin(e,j),
                            arm=np.linalg.norm(j[5]-e),arm_up=j[5][1]-e[1],arm_ahead=j[5][2]-e[2],arm_turn=arm,
                            nose=ahead(h,e)))
        out[m]=row
    return out


def ahead(h,eye):
    """Level distance from the eye to the outline, straight ahead (m). Negative: the eye is outside."""
    z=np.arange(0,4,.02);d=h.at(np.stack([0*z,0*z,z],1)+eye)
    return -.0 if d[0]<=0 else float(z[np.argmax(d<=0)]) if (d<=0).any() else 4.


def sheet(rows,file):
    """All cores on one picture: side and front sections, the display before (red) and now (green)."""
    from PIL import Image,ImageDraw,ImageFont
    from verify_registration import fit
    S,HIGH,VIEWS=74,4.3,((0,5.6,-.5),(2,4.5,0.))      # px/m, m, (cut axis, width, centre)
    font=lambda n:ImageFont.truetype('C:/Windows/Fonts/meiryo.ttc',n)
    wide=sum(int(v[1]*S) for v in VIEWS)+14;tall=int(HIGH*S)+62
    img=Image.new('RGB',(3*wide+4,6*tall+4),'#05090d');draw=ImageDraw.Draw(img)
    g=np.stack(np.meshgrid(np.arange(-1,1.0001,.01),np.arange(-.1,1.7,.01)),-1)
    for i,(m,(j,p)) in enumerate(records().items()):
        x0,y0=(i%3)*wide+8,(i//3)*tall+6
        h=hull(m,p);a,b=rows[m]
        cm=lambda r:f"{r['out']*100:.0f} cm"
        same=np.allclose([a['up'],a['ahead']],[b['up'],b['ahead']])
        draw.text((x0+4,y0),f'{m} {CORES[m]}',font=font(19),fill='#ffffff')
        draw.text((x0+4,y0+25),'はみ出し '+(f'{cm(b)}（位置はそのまま）' if same else f'{cm(a)} → {cm(b)}'),font=font(17),
                  fill='#ffd37a' if b['out']>.3 else '#8fe3a4')
        x=x0
        for axis,w,mid in VIEWS:
            u,v=(2,1) if axis==0 else (0,1)
            W,H=int(w*S),int(HIGH*S);low=1.45-HIGH/2
            U,V=np.meshgrid((np.arange(W)+.5)/S+mid-w/2,low+HIGH-(np.arange(H)+.5)/S)
            eyes=[fit(j,m,version=k)[0] for k in VERSIONS]
            q=np.zeros(U.shape+(3,));q[...,u]=U;q[...,v]=V
            q[...,axis]=0 if axis==0 else eyes[1][2]
            pic=np.full((H,W,3),(11,17,24),np.uint8);inside=h.at(q)>0;pic[inside]=(44,68,88)
            for e,edge,over in ((eyes[0],(255,96,96),None),(eyes[1],(96,232,140),(150,98,30))):
                if same and edge[0]==255: continue
                c=np.zeros_like(q);c[...,u]=U-e[u];c[...,v]=V-e[v]
                c[...,axis]=0 if axis==0 else 0.
                d=clearance(c+HOME)
                if over: pic[(d>0)&~inside]=over
                pic[abs(d)<(.018 if over else .013)]=edge
            tile=Image.fromarray(pic);t=ImageDraw.Draw(tile)
            to=lambda q:((q[u]-mid+w/2)*S,(low+HIGH-q[v])*S)
            for n,c in ((2,'#ff9fd0'),(4,'#c9a6ff'),(5,'#c9a6ff')):
                cx,cy=to(j[n]);t.ellipse((cx-5,cy-5,cx+5,cy+5),outline=c,width=2)
            cx,cy=to(eyes[1]);t.ellipse((cx-5,cy-5,cx+5,cy+5),fill='#fff59a')
            img.paste(tile,(x,y0+52));x+=W+4
    x0,y0=2*wide+8,5*tall+6
    for k,(c,text) in enumerate((('#ffffff','17 機のコアと操縦席（切り口。左: 横から、右: 前から）'),
            ('#5f8199','青: コアの外形（実測の点から推定、誤差 5 cm ほど）'),('#ff6060','赤: 前の操縦席（41v）'),
            ('#60e88c','緑: 新しい操縦席（茶色は、まだ外へ出る所）'),('#fff59a','黄: 目の位置'),
            ('#ff9fd0','桃: 首の関節　紫: 腕の付け根の関節'),('#c0c8d0','横からの図は、右が前。縮尺は全部同じ'),
            ('#c0c8d0','はみ出し = 内装が外形の外へ出る、いちばん大きい量'))):
        draw.text((x0+10,y0+30+k*36),text,font=font(19),fill=c)
    img.save(file)
    return img.size


def main():
    import argparse
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sheet',type=Path)
    a=parser.parse_args()
    rows=table()
    print('| 機体 | 目の位置（上・前） | はみ出し | 外の割合 | 首（上・前） | 頭（上・前） | 肩まで | 肩（上・前） | 前の壁まで | 足元のはみ出し | あごの角度 |')
    print('|---|---|---|---|---|---|---|---|---|---|---|')
    two=lambda r,f:f(r[0]) if f(r[0])==f(r[1]) else f(r[0])+' → '+f(r[1])
    for m,r in rows.items():
        print(f'| {m} {CORES[m]} |',' | '.join((
            two(r,lambda q:f"{q['up']:.2f}, {q['ahead']+0:+.2f}"),two(r,lambda q:f"{q['out']*100:.0f}"),
            two(r,lambda q:f"{q['outside']*100:.0f}%"),two(r,lambda q:f"{q['neck'][0]:.2f}, {q['neck'][1]:+.2f}"),
            two(r,lambda q:f"{q['head'][0]:.2f}, {q['head'][1]:+.2f}"),two(r,lambda q:f"{q['arm']:.2f}"),
            two(r,lambda q:f"{q['arm_up']:.2f}, {q['arm_ahead']:+.2f}"),two(r,lambda q:f"{q['nose']:.2f}"),
            two(r,lambda q:f"{q['pedals']*100:.0f}"),two(r,lambda q:f"{q['chin']:.0f}°"))),'|')
    if a.sheet: print(sheet(rows,a.sheet))


if __name__=='__main__':
    sys.stdout.reconfigure(encoding='utf-8')
    main()
