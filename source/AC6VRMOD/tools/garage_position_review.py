"""Correlate closed garage vertex logs with saved P6 frames. No device or input access."""
import argparse
import csv
import json
import math
from pathlib import Path
import sys

import numpy as np

sys.path.insert(0,str(Path(__file__).resolve().parent))
import garage_vertex_review as vertex

need = vertex.need
menu = vertex.draw.menu
OFFSETS = (0,0,0,32,32,160)
SIZES = (32,64,32,64,64,1536)


def distance(a,b):
    return max(abs(x-y) for x,y in zip(a,b))


def geometry(frame):
    """Only the two observed positions. Operates on vertex records without PPM data."""
    items=frame['candidates']
    need(len(items)==6 and [r['cb_bytes'] for r in items]==list(SIZES),'incomplete geometry')
    points=[]
    for row,offset in zip(items,OFFSETS):
        sample=row['origin_scale_by_offset'].get(offset)
        need(sample and len(sample)==4 and all(map(math.isfinite,sample)) and
             min(sample[2:])>0,'missing or invalid anchor')
        points.append(sample)
    guide,mask,clip,fill,label,help_text=points
    # Do not match another CB offset by proximity if the intended one is absent.
    matches=[(name,cy,glyphs,indices) for name,cy,glyphs,indices in
             [('design',157,8,366),('operation',537,9,432)] if abs(guide[1]-cy)<=1]
    need(len(matches)==1,'unmeasured native row')
    name,cy,glyphs,indices=matches[0]
    need([r['count'] for r in items]==[30,6,6,30,6*glyphs,indices],'wrong text batch')
    need(abs(guide[0]-91)<=1 and distance(fill[:2],(277.5,cy))<=1 and
         distance(label[:2],(153,cy-14))<=1 and distance(help_text[:2],(92,750))<=1,
         'anchor outside recorded layout')
    need(abs(mask[0]-98)<=1 and distance(mask[2:],(422,78.05))<=1 and
         distance(clip[:2],(312,cy))<=1 and abs(mask[1]+mask[3]/2-clip[1])<=.1 and
         abs(fill[1]-clip[1])<=.1,'inconsistent stencil candidates')
    need(all(distance(p[2:],(.05,.05))<.0001 for p in (label,help_text)),
         'unexpected text scale')
    return dict(row=name,glyphs=glyphs,points=points,
                positions=[r['ui'] for r in items],commands=[r['command'] for r in items])


def pair(first,last):
    need((first['row'],last['row'])==('design','operation'),'unexpected native order')
    shifts=[]
    for i,(p,q) in enumerate(zip(first['points'],last['points'])):
        need(all(math.isclose(v,w,rel_tol=.001,abs_tol=1e-8)
                 for v,w in zip(p[2:],q[2:])),'scale drift')
        dx,dy=q[0]-p[0],q[1]-p[1]
        need(abs(dx)<=.25 and abs(dy-(380 if i<5 else 0))<=.5,'inconsistent displacement')
        shifts.append(round(dy,5))
    need(max(shifts[:5])-min(shifts[:5])<=.1,'selection group split')
    return shifts


def edge(values,expected,sign,radius):
    start=expected-radius
    delta=np.diff(values[start:expected+radius+1])*sign
    peak=delta.max()
    need(peak>=12,'weak band edge')
    keep=np.flatnonzero(delta>=.2*peak)
    need(keep.size>0 and keep[-1]-keep[0]<=2,'ambiguous band edge')
    return float(np.average(start+keep+1,weights=delta[keep]))


def ink(red,rect,threshold):
    x,y,u,v=rect
    yy,xx=np.where(red[y:v,x:u]>threshold)
    need(len(xx)>=100,'insufficient text pixels')
    runs=1+int((np.diff(np.unique(xx))>1).sum())
    return [int(xx.min()+x),int(yy.min()+y),int(xx.max()+x+1),int(yy.max()+y+1)],runs


def picture(rgb):
    """Search guide columns independently of CB values. All boxes use exclusive maxima."""
    need(rgb.shape==(1080,1920,3) and rgb.dtype==np.uint8,'wrong image')
    red=rgb[:,:,0].astype(np.int16)
    guides=[]
    for x in range(80,101):
        level=np.minimum(red[:,x],red[:,x+1])
        contrast=level-np.maximum(red[:,x-1],red[:,x+2])
        y=np.flatnonzero((level[130:565]>135)&(contrast[130:565]>=64))+130
        if len(y)==48 and y[-1]-y[0]==47:
            guides.append((x,int(y[0])))
    need(len(guides)==1,'missing or ambiguous guide')
    x,y=guides[0]
    horizontal=np.median(red[y+1:y+47,:],axis=0)
    vertical=np.median(red[:,180:400],axis=1)
    left=edge(horizontal,112,1,9)
    right=edge(horizontal,443,-1,9)
    top=edge(vertical,y,1,5)
    bottom=edge(vertical,y+48,-1,5)
    need(abs(right-left-330)<=2 and abs(bottom-top-48)<=2,'band dimensions')
    words=[ink(red,(150,y,380,y+48),k) for k in (185,200,215)]
    need(len({count for _,count in words})==1,'text contrast inconsistent')
    below,_=ink(red,(75,730,900,788),185)
    centers=[]
    # Use broad fixed windows around the historical layout, independent
    # of this recording's CB values. Include the dim NEST row.
    for i,mid in enumerate((157,221,284,347,411,474,537)):
        rows=red[mid-15:mid+15,150:342]
        hit=np.flatnonzero((rows>(85 if i in (4,5) else 165)).sum(axis=1)>=4)
        centers.append(mid-15+float(hit[0]+hit[-1]+1)/2 if hit.size else None)
    return dict(guide=[x,y,x+2,y+48],center=[x+1,y+24],
                band=[left,top,right,bottom],band_center=[(left+right)/2,(top+bottom)/2],
                label=words[0][0],runs=words[0][1],description=below,row_centers=centers,
                bright_in_coop=int((red[450:498,113:443]>135).sum()))


def align(measured,photo):
    guide,_,_,fill,label,help_text=measured['points']
    errors=[distance(guide,photo['center']),distance(fill,photo['band_center'])]
    need(max(errors)<=1 and measured['glyphs']==photo['runs'],'image disagrees with row')
    dx=photo['label'][0]-label[0]
    dy=photo['label'][1]-label[1]
    hx=photo['description'][0]-help_text[0]
    hy=photo['description'][1]-help_text[1]
    need(0<=dx<=4 and 5<=dy<=9 and 0<=hx<=7 and 2<=hy<=6,'text anchor mismatch')
    return dict(guide_max_error=errors[0],band_max_error=errors[1],
                label_ink_offset=[dx,dy],description_ink_offset=[hx,hy])


def review(folder):
    result=vertex.review(folder)
    need(result['source']=='vertex-sidecars','vertex observations required')
    before,after=result['frames']
    first,last=geometry(before),geometry(after)
    motion=pair(first,last)
    log=vertex.draw.g.regular(folder/'AC6VR.log',32*1024*1024).read_text(
        encoding='utf8',errors='replace')
    entries=menu.records(folder,log)
    end=after['image']
    need(before['image']==2 and end in (4,5) and len(entries)>=end and
         entries[1]['frame']==before['frame'] and entries[end-1]['frame']==after['frame'],
         'image identity mismatch')
    samples=[]
    for n in range(end-3,end+1):
        ticket=menu.stock.ticket(folder,n,True)
        need(ticket.frame==entries[n-1]['frame'] and ticket.stage=='OPERATION','ticket mismatch')
        img=vertex.draw.g.regular(folder/(ticket.stem+'.ppm'),7*1024*1024)
        photo=picture(menu.stock.read_image(img))
        stage=first if n<=end-2 else last
        errors=align(stage,photo)
        samples.append(dict(image=n,frame=ticket.frame,same_present=n in (2,end),
                            pixels=photo,**errors))
    p,q=[s['pixels'] for s in samples if s['same_present']]
    need(q['description'][2]>p['description'][2]+100,'unconfirmed help text change')
    pitch=motion[3]/6
    origin=first['points'][3]
    proposed_y=origin[1]+5*pitch
    # A layout diagnostic, not an availability or ownership decision.
    matches=all(all(value is not None and abs(value-(origin[1]+i*pitch))<=1
                    for i,value in enumerate(s['pixels']['row_centers']) if i!=5)
                for s in samples)
    slot=dict(pitch=pitch,interpolated_center=[origin[0],proposed_y],
              existing_center=[278,474],neighbor_alignment=matches,
              gap_has_ink=any(s['pixels']['row_centers'][5] is not None or
                              s['pixels']['bright_in_coop']>0 for s in samples))
    return dict(run=folder.name,scope='offline-correlation',first=first,last=last,
                delta_y=motion,guide_delta_y=q['center'][1]-p['center'][1],
                samples=samples,coop_layout=slot,vertex_extents='unverified',input_authorized=False)


if __name__=='__main__':
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument('folder',type=Path)
    try:
        print(json.dumps(review(cli.parse_args().folder),ensure_ascii=False,indent=2,allow_nan=False))
    except (OSError,KeyError,ValueError,IndexError,csv.Error) as exc:
        cli.exit(2,f'garage position unavailable: {exc}\n')
