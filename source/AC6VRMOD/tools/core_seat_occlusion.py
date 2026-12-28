"""Read-only AC TEST screen audit for 640x360 captures. Never a removal mask."""
import csv,json,math,sys,argparse
from pathlib import Path
import numpy as np
from PIL import Image
here=Path(__file__).resolve().parent
root=next(p for p in here.parents if (p/'tools/ac_test_actors.py').is_file())
# y and distances in px from left and right edges to the INNER edge of
# the measured side silhouettes in PID 55632, frame 9882. These anchors
# are an explicit manual prior. Other profiles require separate inspection.
LOW=np.array([(0,0,0),(59,0,0),(80,29,27),(90,41,40),(110,62,61),
 (115,64,63),(145,72,72),(180,82,81),(202,89,87),(220,92,91),
 (240,96,95),(250,102,100),(280,119,117),(300,131,129),(320,142,140),
 (328,145,143),(340,143,141),(359,137,139)],dtype=float)
Y=np.arange(360)
def require(test,msg):
    if not test:raise ValueError(msg)
def table(d,name):
    with (d/name).open(encoding='utf-8-sig',newline='') as fp:
        rows=list(csv.DictReader(fp,delimiter='\t',strict=True))
    require(rows and all(None not in r and None not in r.values() for r in rows),'bad TSV')
    return rows
def prior(points):
    require(points.ndim==2 and points.shape[1]==3 and points.shape[0]>=4 and np.isfinite(points).all()
        and points[0,0]==0 and points[-1,0]==359 and (np.diff(points[:,0])>0).all()
        and (points[:,1:]>=0).all() and (points[:,1:]<315).all(),'invalid profile')
    return np.array([np.interp(Y,points[:,0],v) for v in points.T[1:]])
def contour(luminance,prediction):
    # Locate the transition from light armor into a darker scene. Dark
    # portions inside that boundary count as silhouette, not as white pixels.
    # Ignore likely AP, ammo and HUD bars. Interpolate between reliable rows.
    h=np.pad(luminance,((1,1),(0,0)),mode='edge')
    gray=(h[:-2]+h[1:-1]+h[2:])/3
    delta=np.arange(-9,10)
    indices=np.rint(prediction).astype(int)[:,None]+delta[None,:]
    values=(gray[Y[:,None],np.maximum(indices-2,0)]-gray[Y[:,None],np.maximum(indices+1,0)])
    score=values-1.6*abs(delta)
    hit=np.argmax(score,axis=1)
    edge=indices[Y,hit]
    gap=edge-prediction
    roi=(prediction>12)&~(((Y>=283)&(Y<=296))|((Y>=305)&(Y<=334))|((Y>=98)&(Y<=106)))
    ok=roi&(values[Y,hit]>=22)&(abs(gap)<=6)
    require(roi.sum()>=60,'too few rows to constrain profile')
    support=float(ok.sum()/roi.sum())
    if support<.70 or np.count_nonzero(ok&(Y<180))<25 or np.count_nonzero(ok&(Y>=180))<25:
        return None,support
    residual=np.interp(Y,Y[ok],gap[ok])
    median=np.median(np.lib.stride_tricks.sliding_window_view(np.pad(residual,4,mode='edge'),9),axis=-1)
    return np.where(prediction>0,np.maximum(prediction+median,0),0),support
def metrics(widths):
    left,right=widths
    total=left+right
    aperture=640-total
    focal=180/math.tan(math.pi/8)
    angle=np.degrees(np.arctan((320-left)/focal)+np.arctan((320-right)/focal))
    return dict(areaPct=100*total.mean()/640,leftPct=100*left.mean()/640,rightPct=100*right.mean()/640,
      left180=left[180],right180=right[180],centerPx=aperture[180],centerDeg=angle[180],
      narrowPx=aperture.min(),narrowY=np.argmin(aperture).item(),narrowDeg=angle.min(),
      centerBoxOverlapPx=np.maximum(0,widths[:,90:270]-160).sum(),
      upperPct=100*total[:120].mean()/640,middlePct=100*total[120:240].mean()/640,
      lowerPct=100*total[240:].mean()/640)
def horizon(lum):
    # Away from the HUD ring, white side pieces and the enemy. The bright
    # floor rising below a dark wall can be measured without assuming a
    # mask in the center. Report the transition only as supporting evidence.
    columns=np.r_[164:244,396:476]
    change=lum[172:209,columns]-lum[165:202,columns]
    peak=change.max(axis=0)
    row=change.argmax(axis=0)+169
    strong=peak>=45
    if strong.sum()<80:return dict(row=None,columns=0)
    center=float(np.median(row[strong]))
    consistent=strong&(abs(row-center)<=3)
    return dict(row=center,columns=int(consistent.sum()))
def front_mask(polygons):
    # Independent, frame-specific annotations. Pixel-center even/odd fill,
    # never reconstruct a missing polygon from a camera height or side fit.
    mask=np.zeros((360,640),bool)
    for poly in polygons:
        p=np.asarray(poly,float)
        require(p.ndim==2 and p.shape[1]==2 and len(p)>=3 and np.isfinite(p).all() and
                (p>=0).all() and (p<=[640,360]).all(),'invalid front polygon')
        x=np.arange(640)+.5
        y=Y[:,None]+.5
        inside=np.zeros_like(mask)
        for (x0,y0),(x1,y1) in zip(p,np.roll(p,1,axis=0)):
            if y1==y0:continue
            inside^=((y0>y)!=(y1>y))&(x<x0+(x1-x0)*(y-y0)/(y1-y0))
        require(inside.any(),'empty polygon')
        mask|=inside
    return mask
def combined(widths,polys):
    front=front_mask(polys)
    x=np.arange(640)+.5
    side=(x<widths[0,:,None]) | (x>=640-widths[1,:,None])
    total=front|side
    return dict(frontPct=100*front.mean(),combinedPct=100*total.mean(),
      centerPct=100*total[135:225,240:400].mean(),aimCovered=bool(total[180,320]))
def position(r):
    if r is None or r['valid']!='1' or r['reads']!='1' or r['writes']!='1':return 'other'
    y=float(r['py'])
    if abs(float(r['verticalRad'])-math.pi/4)>.0001:return 'other'
    if abs(y-12.8)<.0001:return 'native'
    if any(abs(float(r[k])-target)>.0002 for k,target in [('rx',-1),('uy',1),('fz',-1)]):return 'other'
    return next((kind for kind,y0 in [('low',7.260576),('mount',9.424)] if abs(y-y0)<.0002),'other')
def stable(cams,f):
    views={position(cams.get(q)) for q in range(f-2,f+3)}
    return views.pop() if len(views)==1 else 'transition'
def evaluate(d,points=LOW,mode='low',manual=None):
    expected=prior(points)
    rows=table(d,'manual-camera.tsv')
    cams={int(r['coreFrame']):r for r in rows}
    require(len(cams)==len(rows),'duplicate camera')
    results=[];shapes=[];frames=set();ids=set()
    for v in table(d,'manual-frames.tsv'):
        f=int(v['coreFrame']);i=int(v['image'])
        require(f in cams and f not in frames and i not in ids and i>0,'frame key')
        require(all(cams[f][k]==v[k] for k in ('frame','qpc','ms')),'frame stamp')
        frames.add(f);ids.add(i)
        name=d/f'manual-{i:04d}'
        expectedIds=[v[k] for k in ('coreFrame','ticket','qpc','clockMs')]
        require(name.with_suffix('.txt').read_text().split()==expectedIds,'ticket mismatch')
        with Image.open(name.with_suffix('.ppm')) as im:
            require(im.size==(640,360) and im.mode=='RGB','unsupported capture dimensions')
            lum=np.asarray(im,dtype=float).mean(axis=-1)
        phase=stable(cams,f)
        ws=[];supports=[]
        for img,p in zip([lum,lum[:,::-1]],expected):
            w,s=contour(img,p);ws.append(w);supports.append(round(s,4))
        match=all(w is not None for w in ws)
        r=dict(pid=d.name.split('-')[-1],image=i,frame=f,phase=phase,recorded=position(cams[f]),
               support=supports,match=match,accepted=phase==mode and match)
        r['horizon']=horizon(lum)
        r['front']=None
        if r['accepted']:
            widths=np.array(ws)
            r.update(metrics(widths))
            name=f"{r['pid']}/{f}"
            if manual is not None and name in manual:
                r['front']=combined(widths,manual[name])
            shapes.append(widths)
        results.append(r)
    return results,shapes
def run(pids,out,mode='low',points=LOW,manual=None):
    records=[];shapes=[]
    require(len(set(pids))==len(pids),'repeated PID')
    for pid in pids:
        require(pid.isdecimal(),'numeric pid')
        d,=(root/'offline/addons').glob('ac-test-*-'+pid)
        r,s=evaluate(d,points,mode,manual);records.extend(r);shapes.extend(s)
    if manual is not None:
        require(set(manual)=={str(r['pid'])+'/'+str(r['frame']) for r in records if r['front'] is not None},
            'annotation not tied to accepted capture')
    report=dict(mode=mode,pids=pids,accepted=len(shapes),frames=records,
                stable=sum(r['phase']==mode for r in records),
                native=sum(r['phase']=='native' for r in records),
                nativeMatches=sum(r['phase']=='native' and r['match'] for r in records))
    if shapes:
        stats={k:np.quantile([metrics(w)[k] for w in shapes],[0,.5,1]).round(4).tolist() for k in metrics(shapes[0])}
        report['minMedianMax']=stats
        report['contourMinMedianMax']=np.quantile(shapes,[0,.5,1],axis=0).round(3).tolist()
    out.mkdir(exist_ok=True,parents=True)
    (out/f'{mode}.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
    return report
if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('pid',nargs='+')
    parser.add_argument('--mode',choices=['low','mount'],default='low')
    parser.add_argument('--profile',type=Path,help='CSV with y,left-inset,right-inset rows, no header')
    parser.add_argument('--front',type=Path,help='JSON mapping PID/coreFrame to arrays of polygons')
    args=parser.parse_args()
    if args.mode=='mount' and args.profile is None:
        parser.error('inspect the new silhouettes first and supply their own --profile')
    data=LOW if args.profile is None else np.loadtxt(args.profile,delimiter=',')
    dest=root/'build/tmp/seat-screen' if here.parent==root else here.parent
    report=run(args.pid,dest,args.mode,data,json.loads(args.front.read_text(encoding='utf-8')) if args.front else None)
    print({k:v for k,v in report.items() if k not in ['frames','contourMinMedianMax']})
