"""Verify offline D3D12 readbacks against the estimated collar and both shoulders."""
from pathlib import Path
import sys
import numpy as np
from PIL import Image,ImageDraw

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from fit_cores import ASSEMBLY
from archive_reviews import archive
from review_images import sheet,outputs

def read(stem,folder=ROOT/'build'/'replay-mounts'):
    with Image.open(folder/(stem+'.ppm')) as img:
        if img.size!=(512,512) or img.mode!='RGB':
            raise ValueError(stem)
        return np.asarray(img,dtype=np.int16)

def check_motion():
    # Encode actual shader readbacks with a common palette. An independent
    # palette per frame would make the unchanging cockpit appear to shimmer.
    frames=[]
    traces=[]
    for eye in 'LR':
        rows=[]
        first=previous=read('scan-00-'+eye)
        for i in range(61):
            a=read(f'scan-{i:02}-{eye}')
            if i==60 and not np.array_equal(a,first):
                raise ValueError('Scan loop discontinuity')
            centre=a[223:289,223:289]
            if (abs(centre-102).max(axis=2)<=2).any():
                raise ValueError('Neck exposed during refresh')
            changed=(abs(a-previous).max(axis=2)>4)
            if i and not 500<changed.sum()<35000:
                raise ValueError(f'Unexpected refresh area {eye} {i}: {changed.sum()}')
            if changed[:90].any() or changed[-90:].any():
                raise ValueError('Refresh escaped the neck area')
            previous=a
            if i<60:
                rows.append(a[90:-90,:,1].sum(axis=1))
            if eye=='L' and i<60:
                frame=Image.fromarray(a.astype(np.uint8))
                if not frames:
                    palette=frame.quantize(colors=256)
                frames.append(frame.quantize(palette=palette,dither=Image.Dither.NONE))
        traces.append(np.asarray(rows)-np.mean(rows,axis=0))
    # The mock has parallel eyes, so horizontal disparity shifts each
    # scanline without changing its total signal. Exclude static content.
    left,right=traces
    energy=(left**2).sum(axis=1)
    error=((left-right)**2).sum(axis=1)
    if (energy<=0).any() or (error>.01*energy).any():
        raise ValueError('Left and right scan refresh out of sync')
    print(f'Maximum stereo scan RMS difference: {np.sqrt((error/energy).max()):.2%}')
    path=ROOT/'build'/'neck-scan.gif'
    frames[0].save(path,save_all=True,append_images=frames[1:],duration=50,loop=0,optimize=False)
    with Image.open(path) as gif:
        if gif.n_frames!=60:
            raise ValueError('Invalid scan animation')
    outputs.append(path)
    print('Scan: 60 frames per eye, three-second wrap identical, centre covered')


def cover_middle(neck,f,r,u,lean,radius=.24):
    # The median place of the tilted cover's picture, from the picture of its joint: its opaque shape (monitorSockets: cells of
    # 2 by 1 cm, every row to a length of its own) on its plane, in the view of check_tracking. Neither shader nor cabin.
    y,x=(np.mgrid[:512,:512]+.5-256)/400
    ray=f+x[...,None]*r-y[...,None]*u
    a=np.radians(lean)
    normal,along=np.array([0,np.cos(a),np.sin(a)]),np.array([0,-np.sin(a),np.cos(a)])
    on=ray*((neck@normal)/(ray@normal))[...,None]-neck
    column,row=np.floor(on[...,0]/.02),np.floor(on@along/.01)
    p,q=abs(column+.5)/8,abs(row+.5)/16
    rim=np.maximum(np.maximum(q,.88*p),.67*p+.68*q)-(radius/.16-1)
    ys,xs=np.where(rim<=1.046+.115*((row+18)*.618034%1))
    k=400/(neck@f)
    return np.array([np.median(xs)+.5-256-k*(neck@r),np.median(ys)+.5-256+k*(neck@u)])

def check_tracking(row,read=read):
    # Independently project each animated socket onto the two *rest*
    # camera frusta. A static mask must not pass simply by being large.
    up=np.array([0.,1.,0.])
    for view,(start,movement) in enumerate(((7,[.115,0,.052]),(13,[0,.12,.25]),(16,[0,-.095,-.19]))):
        target=row[start:start+3]-row[1:4]
        f=target/np.linalg.norm(target)
        r=np.cross(f,[0.,0.,1.]) if view==0 else np.cross(up,f)
        r/=np.linalg.norm(r)
        u=np.cross(f,r)
        digital=True
        for eye,ipd in [('L',-.032),('R',.032)]:
            if not digital:
                bare=read(f'{int(row[0])}-{view}-{eye}-bare')
            centres=[]
            for tick in range(3):
                a=read(f'move-{tick}-{view}-{eye}')
                d=target+np.array(movement)*(tick-1)-ipd*r
                k=256/(.98 if view else .64)/np.dot(d,f)
                x,y=np.rint([256+k*np.dot(d,r),256-k*np.dot(d,u)]).astype(int)
                centre=a[y-5:y+5,x-5:x+5]
                if centre.shape!=(10,10,3) or (digital and (centre[:,:,2]-centre[:,:,0]).mean()<8):
                    raise ValueError(f'Missed animated socket {view} {eye} {tick}')
                if digital:
                    mask=(a[:,:,2]-a[:,:,0])>24
                else:
                    # The bare capture has a stationary collar. In side views
                    # a moving collar can enter the frame above the shoulder,
                    # producing a larger difference than the insert itself.
                    # Require the projected socket centre to be fully covered,
                    # then measure the ENTIRE connected insert, without a crop.
                    changed=(abs(a-bare).max(axis=2)>4)
                    if not changed[y-5:y+5,x-5:x+5].all():
                        raise ValueError(f'Missed animated insert {view} {eye} {tick}')
                    islands=Image.fromarray(changed.astype(np.uint8)).copy()
                    ImageDraw.floodfill(islands,(int(x),int(y)),2)
                    mask=np.asarray(islands)==2
                ys,xs=np.where(mask)
                if not xs.size:
                    raise ValueError('Missing socket')
                centres.append([np.median(xs)-x,np.median(ys)-y])
                if not view:
                    centres[-1]=centres[-1]-cover_middle(d,f,r,u,LEAN.get(int(row[0]),10))
            # The middle of a tilted cover's picture lies off its joint, by the square of its size
            # (core_cover.hpp: .24 m neck, .335 m shoulders since 41s). It must stay so while the joint moves.
            # The one at the neck lies as the neck does since 42m, and is 28 px off: worked out above, 2 px remain. Level it
            # would be 5 px and more away from there.
            if np.abs(centres).max()>(24 if view else 3.5) or np.ptp(centres,axis=0).max()>6:
                raise ValueError(f'Socket drift {view} {eye}: {centres}')
    print('Animated neck and two independent shoulders OK in both eyes')

def check_forward(name,world):
    # Since 42b the joints of the monitor's panels, 0.3 degree wide, and their
    # fasteners cross the edges of this view on some cores (monitor_seams.hpp).
    # Nothing may stand near the line of sight, and nowhere anything but a line.
    y,x=np.mgrid[:512,:512]
    part=~world[32:240,70:442]
    # Since 131 (42n) the front plate stands up from the visor: the joints at its two sides come down to the dash and cut
    # the circle low at the left and the right, 124.6 px from the middle at the nearest (7010, row 214 and below).
    away=(x-255.5)**2+(y-255.5)**2
    if part[((away<120**2)|((away<140**2)&(y<205)))[32:240,70:442]].any():
        raise ValueError(name+' forward sightline obstructed')
    n=7   # pixels; the lines and their corners fill a square of 5 at the most
    c=np.pad(part.astype(np.int32),((1,0),(1,0))).cumsum(0).cumsum(1)
    if (c[n:,n:]-c[:-n,n:]-c[n:,:-n]+c[:-n,:-n]==n*n).any() or part.mean()>.025:
        raise ValueError(name+' more than panel lines in the forward view')

# How far the cover at the neck of each core leans ahead, in degrees: as the neck of that core does (core_cover.hpp has the
# same numbers for the picture; these here are the test's own).
LEAN={1010:15,1011:15,1080:25,3010:20,8010:15}

def check_static(rows,read=read):
    area=[]
    for row in rows:
        model=int(row[0])
        delta=row[7:10]-row[1:4]
        radius=.24   # CoreCover::collarRadius
        forward=delta/np.linalg.norm(delta)
        right=np.cross(forward,[0.,0.,1.])
        right/=np.linalg.norm(right)
        up=np.cross(forward,right)
        for side in 'LR':
            ipd=.032 if side=='R' else -.032
            for view in range(4):
                name=f'{model}-{view}-{side}'
                a=read(name)
                world=(abs(a-102).max(axis=2)<=2)
                if view==0:
                    # Project an independent grid of probe points at the base, on the
                    # plane of the lid, which leans ahead with the neck of the core.
                    # Every sample well inside the opaque part must be covered.
                    z,x=np.mgrid[-.88:.881:.04,-.88:.881:.04]
                    inside=x*x+z*z<.88**2
                    lean=np.radians(LEAN.get(model,10))
                    probe=delta+radius*np.stack((x,-np.sin(lean)*z,np.cos(lean)*z),-1)
                    length=probe@forward
                    u=(256+400*(probe@right-ipd)/length).astype(int)
                    v=(256-400*(probe@up)/length).astype(int)
                    if ((u<0)|(u>=512)|(v<0)|(v>=512))[inside].any():
                        raise ValueError(name+' neck outside probe image')
                    patch=a[v[inside],u[inside]]
                    if world[v[inside],u[inside]].any() or (patch[:,2]-patch[:,0]).mean()<8:
                        raise ValueError(name+' missing digital collar')
                    if world.mean()<.24:
                        raise ValueError(name+' upper display blocked')
                elif view<3:
                    # Compare the same camera with and without the sockets.
                    # Monitor seams and stock canopy geometry cancel out.
                    origin=row[13:16] if view==1 else row[16:19]
                    socket=origin-row[1:4]
                    scan=True
                    bare=read(name+'-bare')
                    changed=(abs(a-bare).max(axis=2)>4)
                    area.append(changed.mean())
                    if changed.mean()>.055 or changed[:192].any() or changed[332:].any() or \
                       changed[:,:152].any() or changed[:,360:].any():
                        raise ValueError(name+' excessive shoulder coverage')
                    centre=int(256-256/.98*ipd/np.linalg.norm(socket))
                    region=np.s_[250:262,centre-6:centre+6]
                    if world[region].any() or not changed[region].any():
                        raise ValueError(name+' exposed shoulder target')
                    patch=a[region]
                    if scan and (patch[:,:,2]-patch[:,:,0]).mean()<8:
                        raise ValueError(name+' missing shoulder scan')
                else:
                    check_forward(name,world)
    print(f'Side view pixels changed by shoulder mask: {min(area):.2%} to {max(area):.2%}')

def check():
    rows=np.loadtxt(ROOT/'build'/'stock-mounts.txt')
    if rows.shape!=(len(ASSEMBLY),19) or set(rows[:,0])!=set(ASSEMBLY) or not np.isfinite(rows).all():
        raise ValueError('Invalid stock profile set')
    check_tracking(rows[rows[:,0]==4010][0])
    check_static(rows)
    for slot in range(8):
        a,b,c=(read(f'switch-{slot}-{phase}') for phase in range(3))
        for p,q in [(a,b),(b,c),(a,c)]:
            diff=(abs(p-q).max(axis=2)>5).sum()
            if not 1200<diff<100000:
                raise ValueError(f'Switch {slot} changed {diff} pixels')
    print('17 profiles, both eyes, neck, shoulders, forward view and eight switch strokes OK')

if __name__=='__main__':
    check()
    check_motion()
    sheet('mount-crown',[f'mounts/{m}-0-L' for m in (1400,3010,8070)],3,372,372)
    sheet('mount-cabin',[f'mounts/8070-{k}-L' for k in [1,3,2]],3,372,372)
    sheet('shoulder-views',[f'mounts/{m}-{k}-L' for m in (8070,4010) for k in (1,2)],2,440,440)
    sheet('joint-motion',[f'mounts/move-{phase}-{v}-L' for phase in range(3) for v in (1,0,2)],3,323,323)
    sheet('starter-travel',[f'mounts/switch-{i}-{k}' for i in range(4) for k in range(3)],3,270,222,(0,45,512,466))
    sheet('purge-travel',[f'mounts/switch-{i}-{k}' for i in range(4,8) for k in range(3)],3,270,222,(0,45,512,466))
    archive(outputs,'デジタル遮蔽とスイッチ')
