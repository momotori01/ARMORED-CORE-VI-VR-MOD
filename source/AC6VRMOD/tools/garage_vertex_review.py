"""Read CPU-visible garage observations from closed logs only. No images, input or replay."""
import argparse
import csv
import json
import math
from pathlib import Path
import sys

sys.path.insert(0,str(Path(__file__).resolve().parent))
import garage_draw_review as draw

need = draw.need
FIELDS = ('list ordinal first count stride0 inputStatus vbBytes vbBegin vbEnd ibBytes ibBegin '
          'ibEnd cbSample originHypotheses').split()


def key(row):
    return int(row['list']),int(row['ordinal'])


def spans(row):
    """Half-open byte ranges. Unknown indexed VB ends are never extrapolated."""
    first,count,base,stride,vb,ib,size = (int(row[k]) for k in
        ('first','count','base','stride0','off0','ibOffset','indexSize'))
    indexed = row['kind']=='indexed'
    need(first>=0 and count>0 and vb>=0 and ib>=0 and base==0 and
         (not indexed or size in (2,4)) and stride in (8,12,16,20,24),'unexpected address')
    need(indexed or row['kind']=='draw','unexpected command')
    start = (ib+size*first) if indexed else (vb+stride*first)
    end = start+count*(size if indexed else stride)
    need(end<2**64 and vb<2**64,'range overflow')
    return dict(vb_offset=vb, vb_range=None if indexed else [start,end],
                ib_range=[start,end] if indexed else None)


def observe(row,s):
    out = spans(row)
    need(all(row[k]==s[k] for k in FIELDS[:6]),'command mismatch')
    cap,lo,hi,icap,il,ih,cb = [int(s[k]) for k in FIELDS[6:-1]]
    need(0<=lo<=hi<=cap<2**64 and 0<=il<=ih<=icap<2**64 and
         out['vb_offset']<cap and [il,ih]==(out['ib_range'] or [0,0]),'invalid buffer span')
    if hi:
        stride = int(row['stride0'])
        need(hi>lo>=out['vb_offset'] and (lo-out['vb_offset'])%stride==0 and
             (hi-lo)%stride==0 and hi-lo<=128*1024 and
             (not out['vb_range'] or [lo,hi]==out['vb_range']),'invalid vertex interval')
        out['vb_range']=[lo,hi]
    else:
        need(not out['vb_range'] and s['inputStatus']!='input' and not lo,'missing vertex span')
    stride=int(row['stride0'])
    need(cb in (0,32,64,1536) and (cb!=1536 or stride==24),'invalid sample length')
    if cb:
        need(row['cbPrefix'].startswith(f'0:b0.0=observed:{min(cb,64)}:0:') and
             int(row['vsCB01'].split(':')[1])>=cb,'invalid CB source')
    seen = {}
    for item in filter(None,s['originHypotheses'].split(';')):
        off,x,y,sx,sy = item.split(',')
        b=int(off)
        x,y,sx,sy=map(float,(x,y,sx,sy))
        need(0<=b<=cb-32 and b not in seen and
             (b%64==32 if stride>=20 else b%32==0) and
             all(math.isfinite(t) for t in (x,y,sx,sy)) and
             abs(x-960)<=7680 and abs(y-540)<=4320 and 0<abs(sx)<=7680 and 0<abs(sy)<=4320,
             'invalid transform hypothesis')
        seen[b]=[x,y,sx,sy]
    out.update(cb_bytes=cb,origin_scale_by_offset=seen)
    return out


def vertex_file(path,image,meta,rows,wanted):
    frame,qpc,hz,present,count,_=meta
    header=(f'# garageVertex={image}\tcoreFrame={frame}\tqpc={qpc}\tfrequency={hz}'
            f'\tpresent={present}\trows={count}\n')
    lookup={key(r):r for r in rows}
    with draw.g.regular(path,4*1024*1024).open(encoding='ascii',newline='') as src:
        need(src.readline()==header,'wrong vertex frame')
        table=csv.DictReader(src,delimiter='\t',strict=True,quoting=csv.QUOTE_NONE)
        need(table.fieldnames==FIELDS,'unknown vertex format')
        result={}
        for line in table:
            need(None not in line and None not in line.values(),'incomplete vertex evidence')
            k=key(line)
            need(k in lookup and k not in result and len(result)<192,'ambiguous vertex sample')
            need(all(lookup[k][j]==line[j] for j in FIELDS[:6]),'unmatched evidence')
            result[k]=observe(lookup[k],line) if k in wanted else None
    return result


def targets(ui,after):
    # Geometric candidates only. No assumption about the contents of b0
    # beyond the observed declaration. This is not a native selection verdict.
    label = 54 if after else 48
    desc = 432 if after else 366
    signature = [('indexed',30,16,0,15),('draw',6,12,1,0),('indexed',6,8,1,0),
                 ('indexed',30,12,1,15),('indexed',label,20,0,15)]
    def shape(r):
        return (r['kind'],int(r['count']),int(r['stride0']),int(r['stencilEnable']),int(r['rt0WriteMask']))
    def atlas(r):
        slot=draw.g.hud.slots(r).get((0,0))
        return slot and slot[0] and slot[1]==(2048,2048,61)
    hits=[]
    for i in range(len(ui)-4):
        group=ui[i:i+5]
        if [shape(r) for r in group]!=signature or not atlas(group[-1]):
            continue
        a,b=key(group[0])
        if all(key(r)==(a,b+j) and r['dsv']==group[0]['dsv'] for j,r in enumerate(group)):
            hits.append(i)
    help_text=[i for i,r in enumerate(ui) if shape(r)==('indexed',desc,24,0,15) and atlas(r)]
    need(len(hits)==len(help_text)==1,'missing or ambiguous geometry groups')
    return [*range(hits[0],hits[0]+5),help_text[0]]


def review(folder):
    data,_=draw.inspect(folder)
    motion=data['motion']
    need(motion,'motion pair required')
    log=draw.g.regular(folder/'AC6VR.log',32*1024*1024).read_text(encoding='utf8',errors='replace')
    files=set(folder.glob('garage-vertex-*'))
    frames=[data['frame'],motion['frame']]
    need(not files or files=={folder/f'garage-vertex-{f}.tsv' for f in frames},'incomplete vertex pair')
    result=[]
    for image,frame in zip((2,motion.get('image',4)),frames):
        meta,rows,ui=draw.read(folder/f'garage-motion-{frame}.tsv',image,frame,log,True)
        pick=targets(ui,image!=2)
        observed=vertex_file(folder/f'garage-vertex-{frame}.tsv',image,meta,rows,
                             {key(ui[i]) for i in pick}) if files else {}
        chosen=[]
        for i in pick:
            r=ui[i]
            need(not files or key(r) in observed,'missing target')
            chosen.append(dict(ui=i+1,command=key(r),status=r['inputStatus'],count=int(r['count']),
                               **(observed[key(r)] if files else spans(r))))
        result.append(dict(image=image,frame=frame,candidates=chosen))
    links=[]
    for i,(x,y) in enumerate(zip(result[0]['candidates'],result[1]['candidates']),1):
        a,b=[r.get('origin_scale_by_offset',{}) for r in (x,y)]
        for offset in sorted(a.keys() & b.keys()):
            x0,y0,u,v=a[offset]
            x1,y1,s,t=b[offset]
            if abs(u-s)>1e-5 or abs(v-t)>1e-5:
                continue
            links.append(dict(candidate=i,offset=offset,dx=x1-x0,dy=y1-y0,
                              near_rail_shift=abs(x1-x0)<=1 and abs(y1-y0-380)<=1))
    return dict(run=folder.name,source='vertex-sidecars' if files else 'legacy-addresses',
                frames=result,hypotheses=links,screen_position='unverified')


if __name__=='__main__':
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument('folder',type=Path)
    try:
        print(json.dumps(review(cli.parse_args().folder),indent=2,allow_nan=False))
    except (KeyError,IndexError,OSError,ValueError,csv.Error) as exc:
        cli.exit(2,f'garage vertex diagnostic unavailable: {exc}\n')
