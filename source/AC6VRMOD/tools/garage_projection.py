"""Diagnostic projection in a game backbuffer, always bound to one frame."""
from pathlib import Path
import argparse
import sys
import tempfile
import numpy as np
from PIL import Image,ImageDraw,ImageFont
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from verify_registration import rows,confirmed,fit,residual,seat_version
from review_stock_garage import collect
from archive_reviews import archive
from fit_cores import ASSEMBLY


def candidate(folder):
    frame=int((folder/'garage-frame.txt').read_text())
    candidates=rows(folder/'core-candidates.txt',51)
    row,=candidates[candidates[:,1]==frame]
    model=int(row[2])
    if not np.equal(row[:3],np.floor(row[:3])).all() or confirmed(folder).get(tuple(row[:2]))!=model or model not in collect([folder]):
        raise ValueError('candidate without matching uploads')
    joints=rows(folder/'core-joints.txt',19)
    if np.count_nonzero(joints[:,0]==model)!=1:
        raise ValueError('missing or ambiguous joints')
    return row


def draw_points(view,points):
    d=ImageDraw.Draw(view)
    valid=((points>=0)&(points<=1)).all(axis=1)
    pixels=points*np.array(view.size)
    for a,b in [(1,2),(2,3),(1,4),(1,5)]:
        if valid[a] and valid[b]:
            d.line([tuple(pixels[a]),tuple(pixels[b])],fill='#60ebf5',width=2)
    for k,(u,v) in enumerate(pixels):
        if valid[k]:
            d.ellipse((u-4,v-4,u+4,v+4),fill='#8cf6ff' if k else '#ffb040',outline='black')
    return valid.sum()


def compare(folder,row=None):
    """Show alternative transforms on the identical frame. No auto-selection."""
    if row is None:
        row=candidate(folder)
    frame=int(row[1])
    image=Image.open(folder/'garage.ppm').convert('RGB')
    chart=Image.new('RGB',(1536,940),'#0b1119')
    selected='OBJECT'
    registered=folder/'core-registration.txt'
    if seat_version(folder)>=2 and registered.exists() and any(
            np.array_equal(r[:3],row[:3]) for r in rows(registered,21)):
        selected='SPINE CANDIDATE'
    labels=('INSTANCE',selected,'INSTANCE x '+selected,selected+' x INSTANCE')
    font=ImageFont.truetype('C:/Windows/Fonts/consola.ttf',18)
    for i,pts in enumerate(row[3:].reshape(4,6,2)):
        x,y=768*(i%2),470*(i//2)
        view=image.resize((768,432),Image.Resampling.LANCZOS)
        visible=draw_points(view,pts)
        chart.paste(view,(x,y+38))
        ImageDraw.Draw(chart).text((x+12,y+8),f'{labels[i]}   /   F{frame}   /   {visible} of 6 on screen',
                                   fill='white',font=font)
    out=folder/'pose-comparison.png'
    chart.save(out)
    return out


def scene_points(folder,row,unverified=False,*,relative=False):
    if relative and unverified:
        raise ValueError('select one diagnostic at a time')
    path=folder/('scene-relative.txt' if relative else 'scene-unverified.txt' if unverified else 'scene-screen.txt')
    if not path.exists():
        return None
    data=rows(path,27)
    matching=data[data[:,1]==row[1]]
    if not len(matching):
        print('No b8 projection for the captured frame. Ignoring other frames.')
        return None
    if len(matching)!=1 or not np.array_equal(matching[0,:3],row[:3]):
        raise ValueError('ambiguous b8 projection or mismatched sample/model')
    if relative and scene_points(folder,row,True) is None:
        raise ValueError('missing same-frame unverified control')
    return np.r_[row[3:15],matching[0,3:]].reshape(3,6,2)


def relative_errors(folder,size):
    # Compare all six anchors before considering an aggregate, including
    # the seat and both shoulders. Report incomplete pairs separately.
    def frames(name,width):
        data=rows(folder/name,width)
        if len(np.unique(data[:,1]))!=len(data) or not np.equal(data[:,:3],np.floor(data[:,:3])).all():
            raise ValueError('ambiguous diagnostic frame')
        return {tuple(r[:3]):r[3:15].reshape(6,2) for r in data}
    camera=frames('core-candidates.txt',51)
    original=frames('scene-unverified.txt',27)
    relative=frames('scene-relative.txt',27)
    if not relative.keys()<=original.keys():
        raise ValueError('missing same-frame unverified control')
    errors=[]
    for key,b in relative.items():
        a=camera.get(key)
        if a is None or ((a<0)|(a>1)|(b<0)|(b>1)).any():
            continue
        errors.append(np.linalg.norm((a-b)*size,axis=1))
    return len(relative),np.array(errors).reshape(-1,6)


def pinhole(points,target,size):
    """Fit the existing six projected anchors without assuming a camera FOV."""
    pixels=(target-.5)*size*[1,-1]
    q=np.c_[points,np.ones(len(points))]
    zero=q*0
    a=np.vstack([np.c_[q,zero,-pixels[:,0:1]*q],np.c_[zero,q,-pixels[:,1:]*q]])
    _,s,vt=np.linalg.svd(a)
    if s[-2]<max(1.e-9,s[-1]*10):
        raise ValueError('degenerate projection')
    matrix=vt[-1].reshape(3,4)
    norm=np.linalg.norm(matrix[2,:3])
    if norm<1.e-9:
        raise ValueError('singular view')
    matrix*=np.sign((q@matrix[2]).mean())/norm
    focal=np.linalg.norm(matrix[:2,:3],axis=1).mean()
    if focal<1:
        raise ValueError('singular lens')
    affine=matrix/np.array([focal,focal,1])[:,None]
    u,_,v=np.linalg.svd(affine[:,:3])
    rotation=u@v
    translation=affine[:,3]
    # Refine a rigid transform. With only six narrow anchors the unrestricted
    # projective solution is sensitive to the six decimals in the input.
    for _ in range(8):
        local=points@rotation.T
        xyz=local+translation
        if np.linalg.det(rotation)<0 or (xyz[:,2]<.01).any():
            raise ValueError('invalid orientation or negative depth')
        jac=[]
        diff=[]
        for pos,(x,y,z),desired in zip(local,xyz,pixels):
            X,Y,Z=pos
            skew=np.array([[0,Z,-Y],[-Z,0,X],[Y,-X,0]])
            uv=np.array([x/z,y/z])
            derivative=focal/z*np.array([[1,0,-x/z],[0,1,-y/z]])
            jac.extend(np.c_[derivative@skew,derivative,uv])
            diff.extend(desired-uv*focal)
        delta,_,rank,_=np.linalg.lstsq(jac,diff,rcond=None)
        if rank<7:
            raise ValueError('underdetermined camera')
        x,y,z=delta[:3]
        step=np.array([[1,-z,y],[z,1,-x],[-y,x,1]])
        u,_,v=np.linalg.svd(step@rotation)
        rotation=u@v
        translation+=delta[3:6]
        focal+=delta[6]
    def projected(p):
        xyz=p@rotation.T+translation
        if not np.isfinite(xyz).all() or (xyz[:,2]<.01).any():
            raise ValueError('invalid depth')
        return xyz[:,:2]/xyz[:,2:]*[focal,-focal]/size+.5
    if not focal>1 or np.max(np.abs((projected(points)-target)*size))>.01:
        raise ValueError('pinhole fit exceeds 0.01 px')
    return rotation,translation,focal,projected


def height_control(points,groups,size):
    if not np.array_equal(groups[0],groups[1]) or not np.array_equal(groups[2],groups[3]):
        raise ValueError('the paired transforms differ')
    if ((groups<0)|(groups>1)).any():
        raise ValueError('height test requires all anchors on screen')
    r,t,f,project=pinhole(points,groups[0],size)
    q,s,g,_=pinhole(points,groups[2],size)
    if abs(f-g)>.001*min(f,g):
        raise ValueError('inconsistent camera lenses')
    # First candidate = camera * instance; repeated candidate = camera *
    # instance * instance. Their relative transform isolates the second copy.
    offset=r.T@(s-t)
    axis=r.T@q
    full=project(points-offset[1]*axis[1])
    return np.array([groups[0],full,project(points-offset@axis)]),offset[1],np.degrees(2*np.arctan(size[1]/(2*f)))


def height_chart(folder,row):
    with Image.open(folder/'garage.ppm') as image:
        size=np.array(image.size)
    model=int(row[2])
    joints=rows(folder/'core-joints.txt',19)
    raw,=joints[joints[:,0]==model,1:].reshape(-1,6,3)
    version=seat_version(folder)
    rig=fit(raw,model if version>1 else None,version=version)
    panels,y,vertical=height_control(rig*[-1,1,-1],row[3:].reshape(4,6,2),size)
    report=f'Offline hypothesis only   /   estimated b4 height {y:+.3f}   /   vertical FOV {vertical:.2f} deg'
    return projection_chart(folder,row,panels,('RECORDED b4','WITHOUT Y TRANSLATION','WITHOUT XYZ TRANSLATION'),
                            report,'height-control.png')


def scene_chart(folder,row,unverified=False,*,relative=False):
    groups=scene_points(folder,row,unverified,relative=relative)
    if groups is None:
        return None
    with Image.open(folder/'garage.ppm') as image:
        size=np.array(image.size)
    valid=((groups>=0)&(groups<=1)).all(axis=2)
    both=valid[0]&valid[1]
    delta=np.linalg.norm((groups[1,both]-groups[0,both])*size,axis=1)
    report=f'Camera vs b8: {len(delta)}/6 visible'
    if len(delta):
        report+=f'   /   max difference {delta.max():.2f} px'
    if valid[1,2] and valid[2,2]:
        report+=f'   /   neck shift without Y {(groups[2,2,1]-groups[1,2,1])*size[1]:+.1f} px'
    if relative:
        return projection_chart(folder,row,groups,('GAME CAMERA + b4','b8 (WORLD - CAMERA)',
                                'b8 (WORLD - CAMERA) MINUS b4 Y'),report,'scene-relative.png',
                                'CAMERA-RELATIVE HYPOTHESIS  /  DIAGNOSTIC ONLY')
    if unverified:
        return projection_chart(folder,row,groups,('GAME CAMERA + b4','UNCHECKED b8 + b4',
                                'UNCHECKED b8 + b4 MINUS Y'),report,'scene-unverified.png',
                                'UNVERIFIED  /  INVERSE CHECK FAILED')
    return projection_chart(folder,row,groups,('GAME CAMERA + b4','b8 VIEW PROJECTION + b4',
                            'b8 + b4 WITHOUT Y TRANSLATION'),report,'scene-comparison.png')


def projection_chart(folder,row,groups,titles,report,filename,warning=None):
    with Image.open(folder/'garage.ppm') as src:
        image=src.convert('RGB')
    size=np.array(image.size)
    valid=((groups>=0)&(groups<=1)).all(axis=2)
    # Give all three panels exactly the same crop and scale.
    used=groups[valid]*size
    if not len(used):
        raise ValueError('no visible projected points')
    centre=(used.max(axis=0)+used.min(axis=0))*.5
    extent=int(min(max(size),max(420,np.ptp(used,axis=0).max()*1.6)))
    wh=np.minimum(size,extent)
    lo=np.clip(np.floor(centre-wh*.5).astype(int),0,size-wh)
    view=image.crop((*lo,*(lo+wh)))
    w=496
    h=round(w*view.height/view.width)
    chart=Image.new('RGB',(1536,h+156),'#0b1119')
    d=ImageDraw.Draw(chart)
    def label(x,y,text,color='white',n=18):
        d.text((x,y),text,fill=color,font=ImageFont.truetype('consola.ttf',n))
    label(20,12,f'{ASSEMBLY[int(row[2])]}   /   F{int(row[1])}   /   GARAGE DIAGNOSTIC',n=22)
    if warning:
        label(860,12,warning,'#ff9d78',22)
        print(warning)
    for i,title in enumerate(titles):
        tile=view.resize((w,h),Image.Resampling.LANCZOS)
        draw_points(tile,(groups[i]*size-lo)/wh)
        x=16+i*504
        label(x,56,title,'#82e5ed')
        chart.paste(tile,(x,84))
    label(16,h+104,report,'#b8d3de')
    print(report)
    out=folder/filename
    chart.save(out)
    return out


def self_test():
    points=np.array([[0,1,0],[0,0,.3],[0,2,.2],[.2,3,.1],[-2,1,.1],[2,1,-.3]])
    rot=np.array([[0,0,1],[0,1,0],[-1,0,0]])
    pos=np.array([.8,-1.5,.6])
    def fake(world):
        scene=world+[0,0,15]
        return .5+scene[:,:2]/scene[:,2:]*[1,-4/3]
    once=points@rot.T+pos
    image=fake(once)
    twice=fake(once@rot.T+pos)
    panels,y,_=height_control(points,np.array([image,image,twice,twice]),np.array([800,600]))
    np.testing.assert_allclose(y,pos[1],atol=1.e-6)
    np.testing.assert_allclose(panels[1],fake(once-[0,pos[1],0]),atol=1.e-6)
    np.testing.assert_allclose(panels[2],fake(once-pos),atol=1.e-6)
    with tempfile.TemporaryDirectory(prefix='ac6-scene-') as root:
        folder=Path(root)
        base=np.array([[.51,.54],[.50,.61],[.51,.45],[.51,.42],[.4,.49],[.6,.49]])
        row=np.r_[1,20,8070,np.tile(base.ravel(),4)]
        data=np.r_[row[:3],base.ravel(),(base-[0,.2]).ravel()]
        path=folder/'scene-screen.txt'
        if scene_points(folder,row) is not None:
            raise AssertionError('old format')
        Image.new('RGB',(800,600),'#16283a').save(folder/'garage.ppm')
        if not compare(folder,row).exists():
            raise AssertionError('legacy chart')
        other=data.copy()
        other[1]=19
        np.savetxt(path,[other])
        if scene_points(folder,row) is not None:
            raise AssertionError('stale frame')
        np.savetxt(path,[other,data])
        np.testing.assert_allclose(scene_points(folder,row),[base,base,base-[0,.2]])
        if not scene_chart(folder,row).exists():
            raise AssertionError('scene chart')
        path.rename(folder/'scene-unverified.txt')
        if scene_points(folder,row) is not None or scene_chart(folder,row,True).name!='scene-unverified.png':
            raise AssertionError('unverified projection leaked into primary results')
        relative=folder/'scene-relative.txt'
        np.savetxt(folder/'core-candidates.txt',[row])
        trial=data.copy()
        trial[3]+=.0025
        np.savetxt(relative,[trial])
        n,err=relative_errors(folder,[800,600])
        np.testing.assert_allclose(err,[[2,0,0,0,0,0]])
        if n!=1 or scene_points(folder,row) is not None or scene_chart(folder,row,relative=True).name!='scene-relative.png':
            raise AssertionError('relative projection leaked into primary results')
        for bad in ([trial,trial],[np.r_[1,20,1400,trial[3:]]],[np.r_[2,21,8070,trial[3:]]]):
            np.savetxt(relative,bad)
            try:
                relative_errors(folder,[800,600])
            except ValueError:
                continue
            raise AssertionError('unmatched relative diagnostic accepted')
        for bad in ([data,data],[data[:-1]],[np.r_[2,data[1:]]],[np.r_[1,20,1400,data[3:]]],
                    [np.r_[data[:-1],np.nan]]):
            np.savetxt(path,bad)
            try:
                scene_points(folder,row)
            except ValueError:
                continue
            raise AssertionError('invalid b8 row accepted')
    print('Legacy and b8 scene diagnostics OK')

def review(folder):
    frame=int((folder/'garage-frame.txt').read_text())
    selected=[]
    for prefix in ('core','estimated'):
        path=folder/(prefix+'-screen.txt')
        if not path.exists():
            continue
        selected.extend((prefix,row) for row in rows(path,15) if row[1]==frame)
    if len(selected)!=1:
        raise ValueError('No unique projection in the captured frame')
    (source,row),=selected
    sample,stamp,model=map(int,row[:3])
    if (row[:3]!=[sample,stamp,model]).any() or confirmed(folder).get((sample,stamp))!=model or model not in collect([folder]):
        raise ValueError('unconfirmed draw or missing upload')
    measured=source=='core'
    local=rows(folder/'core-joints.txt' if measured else ROOT/'build/stock-mounts.txt',19)
    rig,=local[local[:,0]==model,1:].reshape(-1,6,3)
    if measured:
        version=seat_version(folder)
        rig=fit(rig,model if version>1 else None,version=version)
    data=rows(folder/(source+'-registration.txt'),21)
    matches=[r for r in data if r[2]==model]
    exact,=[r for r in matches if (r[:3]==row[:3]).all()]
    trace=confirmed(folder)
    for r in matches:
        if trace.get(tuple(r[:2]))!=model:
            raise ValueError('different model or missing draw')
    errors=[residual(rig,r[3:].reshape(6,3)) for r in matches]
    stereo=folder/(source+'-stereo.txt')
    if stereo.exists():
        pairs=rows(stereo,9)
        eyes=pairs[pairs[:,2]==model]
        if not np.array_equal(eyes[:,:3],np.array(matches)[:,:3]):
            raise ValueError('incomplete stereo projection')
        mid=eyes[:,3:].reshape(-1,2,3).mean(axis=1)
        separation=np.linalg.norm(eyes[:,3:6]-eyes[:,6:9],axis=1)
        if np.max(np.abs(separation-.064))>1e-5 or np.max(np.abs(mid-np.array(matches)[:,3:6]))>1e-5:
            raise ValueError('seat drift or stereo separation')
        print(f'{len(mid)} paired mock eyes, 64 mm, motion range {np.ptp(mid,axis=0)}')
    pts=row[3:].reshape(6,2)
    print(f'{source} {model}, frame {frame}, {len(matches)} poses, max residual {max(errors):.6g}')
    print('screen fractions',pts.tolist())
    if (pts<0).any() or (pts>1).any():
        raise ValueError('outside backbuffer')
    image=Image.open(folder/'garage.ppm').convert('RGB')
    xy=pts*image.size
    margin=max(100,int(np.ptp(xy,axis=0).max()*.6))
    bounds=np.array([xy.min(axis=0)-margin,xy.max(axis=0)+margin]).clip([0,0],image.size)
    view=image.crop(tuple(bounds.ravel().astype(int)))
    scale=min(1152/view.width,740/view.height)
    size=(int(view.width*scale),int(view.height*scale))
    chart=Image.new('RGB',(size[0],size[1]+92),'#0b1119')
    chart.paste(view.resize(size,Image.Resampling.LANCZOS),(0,52))
    xy=(xy-bounds[0].astype(int))*scale+[0,52]
    draw=ImageDraw.Draw(chart)
    def label(p,text,color,size=18):
        draw.text(tuple(p),text,fill=color,font=ImageFont.truetype('C:/Windows/Fonts/consola.ttf',size),
                  stroke_width=2,stroke_fill='#0b1119')
    title='MEASURED BIND' if measured else 'ESTIMATED'
    label((14,15),f'{ASSEMBLY[model]}   /   {title}   /   F{frame}','white')
    for i,j in [(1,2),(2,3),(1,4),(1,5)]:
        draw.line([tuple(xy[i]),tuple(xy[j])],fill='#87b4bc',width=2)
    for i,name in enumerate(['EYE','SPINE','NECK','HEAD','L','R']):
        c=('#ffbb60' if i==0 else '#8bfaff')
        x,y=xy[i]
        draw.ellipse((x-5,y-5,x+5,y+5),fill=c,outline='black')
        off=[(18,22),(-60,28),(-64,0),(14,-38),(14,-18),(-24,-18)][i]
        label((x+off[0],y+off[1]),name,c)
    label((14,size[1]+62),'GARAGE    /    mWorld + AC6 CAMERA    /    TEST ONLY','#a0b5c7',15)
    out=folder/'garage-projection.png'
    chart.save(out)
    return out

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('folder',type=Path,nargs='?')
    p.add_argument('--self-test',action='store_true')
    p.add_argument('--height-check',action='store_true')
    p.add_argument('--archive',action='store_true')
    args=p.parse_args()
    if args.self_test:
        self_test()
        if args.folder is None:
            sys.exit(0)
    if args.folder is None:
        p.error('folder required')
    outputs=[]
    if (args.folder/'core-candidates.txt').is_file():
        row=candidate(args.folder)
        outputs.append(compare(args.folder,row))
        if args.height_check:
            outputs.append(height_chart(args.folder,row))
        scene=scene_chart(args.folder,row)
        if scene:
            outputs.append(scene)
        unchecked=scene_chart(args.folder,row,True)
        if unchecked:
            outputs.append(unchecked)
        if (args.folder/'scene-relative.txt').exists():
            with Image.open(args.folder/'garage.ppm') as image:
                n,errors=relative_errors(args.folder,image.size)
            print(f'Camera-relative diagnostic: {len(errors)}/{n} complete six-anchor pairs')
            if len(errors):
                print(f'Pixel RMS {np.sqrt(np.mean(errors**2)):.4f}, peak {errors.max():.4f}')
            relative=scene_chart(args.folder,row,relative=True)
            if relative:
                outputs.append(relative)
    if outputs and not any((args.folder/(kind+'-screen.txt')).exists() for kind in ('core','estimated')):
        print('Candidates only. No verified spine transform for this capture.')
    else:
        outputs.append(review(args.folder))
    if args.archive:
        archive(outputs,'ガレージ投影検査')
