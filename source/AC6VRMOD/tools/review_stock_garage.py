"""Match stock garage previews and compare cabin fit using only height-band extrema."""
import argparse
import csv
from pathlib import Path
import re
import sys

import numpy as np
from PIL import Image,ImageDraw,ImageFont

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from archive_reviews import archive
from check_core_reads import draws,measurements
from fit_cores import ASSEMBLY
from review_garage_fit import proposal,controls,clearance


def catalog():
    result={}
    lines=(ROOT/'src/stock_layouts.inc').read_text(encoding='ascii').splitlines()
    for line in lines:
        if line.startswith('//') or not line.strip():
            continue
        match=re.fullmatch(r'AC6_LAYOUT\((\d+),(\d+),(\d+),(\d+)\)',line)
        if not match:
            raise ValueError(line)
        model,start,end,indices=map(int,match.groups())
        key=start,end,indices
        if key in result or model in result.values() or end<=start or indices*2>start:
            raise ValueError('Invalid or ambiguous garage layout')
        result[key]=model
    if set(result.values())!=set(ASSEMBLY):
        raise ValueError('Incomplete layout catalog')
    return result


def collect(paths):
    results={}
    layouts=catalog()
    for path in paths:
        streams,ends=draws(path)
        for (vb,start,count),b,sections in measurements(path,streams,ends):
            end=min((x for x in ends[vb] if x>start),default=0)
            model=layouts.get((start,end,count))
            if not model or not sections:
                continue
            values=np.array([[float(r[k]) for k in ('count','min_x','max_x','min_z','max_z')] for r in sections])
            if not np.isfinite(values).all() or (values[:,0]<0).any() or (values[:,1]>values[:,2]).any() or (values[:,3]>values[:,4]).any():
                raise ValueError('Invalid garage samples')
            if model in results:
                prior=results[model][2]
                if not np.allclose(prior,values,rtol=0,atol=.0001):
                    raise ValueError(f'Conflicting captures for {model}')
                continue
            results[model]=(b,sections,values)
    return results


def draw_sheet(proposals,output):
    scale=2
    W,H=1500,190+((len(ASSEMBLY)+2)//3)*233
    canvas=Image.new('RGB',(W*scale,H*scale),'#091118')
    d=ImageDraw.Draw(canvas)
    def label(x,y,s,size=16,c='#e1ecf2'):
        d.text((x*scale,y*scale),s,font=ImageFont.truetype('consola.ttf',size*scale),fill=c)
    label(34,22,'AC6VR    /    STOCK CORE SURVEY',28)
    label(1104,25,f'{len(proposals):02} / {len(ASSEMBLY)}    MEASURED',23,'#7ee6d1')
    label(34,71,'FRONT     SIDE (+Z >)     /     24 BAND EXTENTS',16,'#9ebfd3')
    label(630,71,'CAB03 + MONITOR',16,'#57e6d6')
    label(871,71,'EYE',16,'#ffe58b')
    label(976,71,'OUTSIDE SAMPLES',16,'#ff8d64')
    label(1210,71,'MODEL UNITS',16,'#9ebfd3')
    for i,(model,name) in enumerate(ASSEMBLY.items()):
        x,y=25+i%3*490,110+i//3*233
        d.rectangle(((x*2,y*2),((x+470)*2,(y+218)*2)),fill='#101e29')
        label(x+15,y+10,name,21)
        if model not in proposals:
            label(x+15,y+90,'AWAITING MEASUREMENT',16,'#ffbc87')
            continue
        sections,(spans,lo,step,q,eye,margin)=proposals[model]
        h=24*step
        k=min(38.,147/h,196/max(abs(spans[:,:2]).max()*2,.01),217/max(np.ptp(spans[:,2:]),.01))
        label(x+307,y+12,f'X/Z   {margin:+.2f}',16,'#ffae89' if margin<0 else '#a3d1e3')
        for axis,mid,offset in [(0,115,0),(2,341,2)]:
            centre=(spans[:,offset].min()+spans[:,offset+1].max())*.5
            def coord(a,b):
                return (round((x+mid+(a-centre)*k)*2),round((y+116+(lo+h*.5-b)*k)*2))
            for j,r in enumerate(spans):
                if int(sections[j]['count'])==0:
                    continue
                x1,y1=coord(r[offset],lo+step*(j+1))
                x2,y2=coord(r[offset+1],lo+step*j)
                d.rectangle((x1,y1,x2,max(y1,y2-2)),fill='#375569')
            for p in q+eye:
                j=int((p[1]-lo)/step)
                r=spans[j]
                inside=r[offset]<=p[axis]<=r[offset+1]
                px,py=coord(p[axis],p[1])
                d.rectangle((px-1,py-1,px+1,py+1),fill='#57e6d6' if inside else '#ff8d64')
            px,py=coord(eye[axis],eye[1])
            d.ellipse((px-6,py-6,px+6,py+6),fill='#ffe58b')
        label(x+16,y+190,'W %.2f    H %.2f    D %.2f'%(np.ptp(spans[:,:2]),h,np.ptp(spans[:,2:])),14,'#adc3d2')
    label(34,H-59,'Approximate outer extents only. Individual views scaled to fit. No joint or collision data.',17,'#a6bbc9')
    canvas.resize((W,H),Image.Resampling.LANCZOS).save(output)


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('folders',nargs='+',type=Path)
    args=ap.parse_args()
    models=collect(args.folders)
    if not models:
        ap.error('No verified stock height bands')
    out=ROOT/'build/garage-stock'
    out.mkdir(exist_ok=True,parents=True)
    proposals={}
    with (out/'proposals.csv').open('w',encoding='ascii',newline='') as f:
        writer=csv.writer(f)
        writer.writerow(['id','name','vertices','width','height','depth','eye_y','eye_z','xz_margin','controls_xz_margin'])
        for model,(b,sections,_) in sorted(models.items()):
            fit=proposal(b,sections,controls())
            proposals[model]=sections,fit
            s,lo,step,q,eye,margin=fit
            writer.writerow([model,ASSEMBLY[model],b['vertices'],*(round(float(v),5) for v in
                             (np.ptp(s[:,:2]),step*24,np.ptp(s[:,2:]),eye[1],eye[2],margin,
                              clearance(controls(),s,lo,step,eye)))])
    sheet=out/'stock-survey.png'
    draw_sheet(proposals,sheet)
    archive([sheet],'純正コア寸法')
    print('Missing:',[name for model,name in ASSEMBLY.items() if model not in models])


if __name__=='__main__':
    main()
