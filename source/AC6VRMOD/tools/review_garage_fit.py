"""Compare CAB03 against coarse, matched garage measurements. No mesh reconstruction."""
import argparse
from functools import lru_cache
from pathlib import Path
import sys

import numpy as np
from PIL import Image,ImageDraw,ImageFont

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from check_core_reads import draws,measurements
from archive_reviews import archive
from fit_cores import cabin
from review_cores import cockpit,monitor


@lru_cache(maxsize=1)
def controls():
    # Seat, deck, pedals and both sticks at neutral. Keep them at full scale.
    return np.unique(np.vstack([faces.reshape(-1,3) for faces,_ in cockpit()]),axis=0)


def limits(points,spans,lo,step,y):
    ix=np.floor((points[:,1]+y-lo)/step).astype(int)
    if ix.min()<0 or ix.max()>=len(spans):
        raise ValueError('Probe outside measured heights')
    l,r,back,front=spans[ix].T
    x,z=points[:,0],points[:,2]
    return (back-z).max(),(front-z).min(),min((x-l).min(),(r-x).min())


def clearance(points,spans,lo,step,eye):
    a,b,w=limits(points,spans,lo,step,eye[1])
    return min(w,eye[2]-a,b-eye[2])


def proposal(b,sections,priority=None):
    # Convert bind space to right, up, forward. Rectangular envelopes are
    # optimistic. This suggestion is never consumed by the live camera.
    lo,hi=float(b['min_y']),float(b['max_y'])
    if not sections:
        # Older captures have one bounding box only. Centre the sample set
        # for a scale comparison, with no placement or clearance inference.
        q=np.vstack([cabin(),monitor()])
        spans=np.array([[-float(b['max_x']),-float(b['min_x']),-float(b['max_z']),-float(b['min_z'])]])
        eye=np.array([0,(lo+hi)/2,spans[0,2:].mean()])-(q.min(0)+q.max(0))/2
        return spans,lo,hi-lo,q,eye,None
    spans=np.array([[-float(s['max_x']),-float(s['min_x']),-float(s['max_z']),-float(s['min_z'])]
                    for s in sections])
    if len(spans)!=24 or not np.isfinite(spans).all() or not hi>lo:
        raise ValueError('Expected 24 measured height bands')
    q=np.vstack([cabin(),monitor(),[0,0,0],[0,.275,.36],[.32,-.275,-.19],[-.32,-.275,-.19]])
    step=(hi-lo)/len(spans)
    best=None
    ymin,ymax=q[:,1].min(),q[:,1].max()
    if priority is not None:
        ymin=min(ymin,priority[:,1].min())
        ymax=max(ymax,priority[:,1].max())
    for y in np.arange(lo-ymin+.04,hi-ymax-.04,.005):
        if any(not int(sections[k]['count']) for k in range(int((y+ymin-lo)/step),int((y+ymax-lo)/step)+1)):
            continue
        z0,z1,width=limits(q,spans,lo,step,y)
        reserve=.05
        if priority is not None:
            rear,front,side=limits(priority,spans,lo,step,y)
            reserve=min(reserve,side,(front-rear)*.5)
            z0,z1,width=max(z0,rear),min(z1,front),min(width,side)
        margin=min(width,(z1-z0)*.5)
        z=np.clip(.45,z0+margin,z1-margin)
        if priority is not None:
            # Preserve up to 5 cm around the functional parts even if the
            # external floor skirt extends outside the measured bands.
            z=np.clip(z,rear+reserve,front-reserve)
            margin=min(width,z-z0,z1-z)
        score=(reserve,min(margin,.30)-.06*abs(z-.45)-.06*abs(y-(lo+hi)*.5))
        if best is None or score>best[0]:
            best=score,np.array([0,y,z]),margin
    if best is None:
        raise ValueError('No continuous envelope tall enough for CAB03')
    return spans,lo,step,q,best[1],best[2]


def render(record):
    (buffer,offset,indices),b,sections=record
    spans,lo,step,q,eye,margin=proposal(b,sections,controls() if sections else None)
    w,h=1260,676
    pic=Image.new('RGB',(w*2,h*2),'#0a1016')
    d=ImageDraw.Draw(pic)
    def label(x,y,s,px=16,color='#cbd7df'):
        font=ImageFont.truetype('consola.ttf',px*2)
        d.text((2*x,2*y),s,font=font,fill=color)
    label(36,22,'GARAGE   /   CAB03    +    BODY STREAM',25,'#f3f6f9')
    label(36,60,f'VB {offset}   /   {indices} indices   /   {b["vertices"]} samples',16)
    label(825,28,'24 HEIGHT BANDS    /    TEST FIT' if sections else 'BOUNDING BOX    /    SCALE ONLY',18,'#9fbaca')
    label(825,58,'No joint data   /   Not a collision test',15)
    def line(a,b,c,width=1):
        d.line((*a,*b),c,width=width*2)
    scale=min(98.,430./(step*len(spans)),610./np.ptp(spans[:,2:]),440./np.ptp(spans[:,:2]))
    for axis,cx,tag,k in ((0,276,'FRONT',0),(2,888,'SIDE    +Z  >',2)):
        label(cx-80,112,tag,17)
        def pos(x,y):
            return int((cx+x*scale)*2),int((579-(y-lo)*scale)*2)
        for i in range(-2 if axis==0 else -3,3 if axis==0 else 4):
            line(pos(i,lo),pos(i,lo+step*len(spans)),'#1d2c38')
        for j,s in enumerate(spans):
            if sections and not int(sections[j]['count']): continue
            a=pos(s[k],lo+step*(j+1))
            z=pos(s[k+1],lo+step*j)
            d.rectangle((*a,*z),fill='#203848' if sections else '#132531',outline='#0f1f29',width=2)
            for x in (s[k],s[k+1]):
                line(pos(x,lo+step*j),pos(x,lo+step*(j+1)),'#87a8bd',2)
        for p in q+eye:
            x,y=pos(p[axis],p[1])
            band=spans[int((p[1]-lo)/step)] if sections else spans[0]
            inside=band[k]<=p[axis]<=band[k+1]
            d.rectangle((x-4,y-4,x+4,y+4),fill='#63e2d6' if inside else '#ff8d64')
        x,y=pos(eye[axis],eye[1])
        d.ellipse((x-10,y-10,x+10,y+10),fill='#ffc476')
        line((x-21,y),(x+21,y),'#ffc476')
        line((x,y-21),(x,y+21),'#ffc476')
    label(36,614,'CAB03 + monitor probes',16,'#63e2d6')
    if sections:
        label(338,614,f'EYE PROPOSAL    Y {eye[1]:.2f}    Z {eye[2]:+.2f}',16,'#ffc476')
        safe=clearance(controls(),spans,lo,step,eye)
        label(793,614,f'X/Z   CAB {margin:+.2f}    SEAT + CONTROLS {safe:+.2f}',16)
    else:
        label(320,614,'EYE    /    CENTRED FOR SCALE',16,'#ffc476')
        label(738,614,'W  %.3f     H  %.3f     D  %.3f'%(np.ptp(spans[:,:2]),step,np.ptp(spans[:,2:])),16)
    label(36,642,'Bind coordinates   /   Width and depth extrema can belong to different surfaces.',14,'#8da5b6')
    path=ROOT/'build'/f'garage-fit-{offset}-{buffer}.png'
    pic.resize((w,h),Image.Resampling.LANCZOS).save(path)
    print(path.name,eye,margin)
    return path


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder',type=Path)
    parser.add_argument('--vb',type=int,required=True)
    args=parser.parse_args()
    records=[r for r in measurements(args.folder,*draws(args.folder)) if r[0][1]==args.vb]
    if not records:
        parser.error('No measured and verified stream for this offset')
    archive([render(records[-1])],'ガレージ寸法')
