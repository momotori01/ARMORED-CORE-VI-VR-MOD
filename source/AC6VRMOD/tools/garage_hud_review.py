"""Read-only review of a single opt-in garage observation. No desktop or game."""
import argparse
import csv
import json
import math
from pathlib import Path
import re
import struct
import sys

import numpy as np

sys.path.insert(0,str(Path(__file__).resolve().parent))
import auto_ac_test as stock
import ac_test_hud_draws as hud

need=stock.require
HEADER=struct.Struct('<8s7Iqq13f')
SIZE=1920*1080


def regular(path,limit):
    need(not path.is_symlink() and path.is_file() and 0<path.stat().st_size<=limit,
         'missing/invalid '+path.name)
    return path


def dual(folder,refs):
    name=re.fullmatch(r'core-\d{8}-\d{6}-(\d+)',folder.name)
    need(name,'standalone core garage folder required')
    original=stock.read_image(folder/'garage.ppm')
    need(stock.identify(original,refs)=='design','unconfirmed garage background')
    origin=regular(folder/'garage-hud-origin.tsv',256).read_bytes()
    m=re.fullmatch(rb'pid\tstockFrame\tqpc\tfrequency\n([1-9]\d*)\t([1-9]\d*)\t([1-9]\d*)\t([1-9]\d*)\n',origin)
    need(m,'invalid origin')
    pid,first,stamp,hz=map(int,m.groups())
    need(pid==int(name[1]),'wrong run')
    file=regular(folder/'garage-hud.ac6hud',HEADER.size+8*SIZE)
    data=file.read_bytes()
    need(len(data)==HEADER.size+8*SIZE,'incomplete planes')
    magic,w,h,fmt,core,present,reads,writes,qpc,freq,*cam=HEADER.unpack_from(data)
    need((magic,w,h,fmt,reads,writes)==(b'AC6GAR01',1920,1080,28,1,1),'not a garage dual HUD')
    need(2<=present<=181 and core==first+present-1 and freq==hz and
         0<qpc-stamp<=freq*8.5 and all(map(math.isfinite,cam)) and .1<cam[-1]<3.14,
         'mismatched capture interval')
    black,white=np.frombuffer(data,np.uint8,offset=HEADER.size).reshape(2,1080,1920,4)
    need((black[:,:,:3]!=white[:,:,:3]).any(),'identical clear planes')
    # Original garage.ppm was deliberately captured BEFORE the probe. These
    # are template diagnostics for the later independent HUD, not a pixel join.
    scores=[bool(stock.matches(stock.crop(black[:,:,:3],stock.REGIONS[i]),refs[0][i]))
            for i in (0,1,5)]
    return dict(kind='garage-dual',frame=core,original_frame=first,present=present,
                elapsed_ms=round(1000*(qpc-stamp)/freq,2),title_row_help=scores,
                menu_confirmed=all(scores))


def chain(rows,back):
    """Check the recorded graph without substituting combat Present numbers."""
    writers={}
    prev=(0,0)
    for i,row in enumerate(rows):
        key=(int(row['list']),int(row['ordinal']))
        need(key>prev and min(key)>0,'unordered rows')
        prev=key
        target=row['rt']
        need(int(target)>0 and row['back']==str(int(target==back)),'bad target')
        writers.setdefault(target,[]).append((i,row))

    def single(target,fmt,limit):
        group=writers.get(target,[])
        need(len(group)==1,'ambiguous producer')
        index,row=group[0]
        need(index<limit and (row['w'],row['h'],row['fmt'],row['rtCount'],row['kind'])==
             ('1920','1080',fmt,'1','draw'),'unexpected producer')
        return index,row
    last,final=single(back,'24',len(rows))
    need(final['ps']=='GXSimple_BlendUI_SDR2SDR_F.ppo.pdb','unknown blend')
    post,layer=single(hud.source(final,1,28),'28',last)
    _,scene=single(hud.source(final,0,24),'24',last)
    need(scene['ps']=='ToneMap_PostOETFPS.ppo.pdb','unknown scene')
    target=hud.source(layer,0,28)
    group=writers.get(target,[])
    need(len({back,layer['rt'],scene['rt'],target})==4 and group and group[-1][0]<post,
         'invalid UI source')
    return len(group)


def confirm_after_load(folder,refs,tickets,images,log,line):
    """Image 2 is still the sole measured frame. Image 3 can corroborate it."""
    a,b=tickets
    c=stock.ticket(folder,3,True)
    need(c.stage=='OPERATION','not the first garage')
    # Use the actual route's negative startup gate, then its two positive
    # DESIGN checks. A second loading frame cannot be rescued by later images.
    route=stock.Route(refs,None)
    steps=(a,b,c)
    for t,image,expected in zip(steps,(*images,stock.read_image(folder/(c.stem+'.ppm'))),
                                ('CAPTURE','CAPTURE',stock.garage_command(0))):
        need(route.observe(t,image)==expected,'unexpected initial garage step')
        used=folder/(t.request+'.used')
        need(list(folder.glob(t.stem+'-*.req*'))==[used] and
             regular(used,96).read_bytes()==expected.encode('ascii'),'unconfirmed initial request')
    # A .used file predates native approval. Require the actual launch, capture
    # and first commit in order, on one inspection thread, with no intervening
    # acceptance, refusal or other candidate.
    created='AC TEST directory created: '+folder.name
    owners=re.findall(r'\[\s*(\d+)\]\s*\|\s*INFO\s*\|\s*'+re.escape(created)+r'$',log,re.M)
    need(len(owners)==1 and log.count('AC TEST directory created: ')==1 and
         log.count('Garage command candidate ')==1,'ambiguous garage session')
    ready=[f'Inspection {t.number} ready frame={t.frame} stage=0' for t in steps]
    expected=[created,ready[0],line,ready[1],ready[2],f'Inspection accepted one step on frame {c.frame} stage=0']
    events=[s for s in log.splitlines() if any(marker in s for marker in
            ('AC TEST directory created: ','Inspection ','Garage command candidate '))]
    prefix=r'\[\s*'+owners[0]+r'\]\s*\|\s*INFO\s*\|\s*'
    need(len(events)>=len(expected) and
         all(re.search(prefix+re.escape(msg)+r'$',event) and log.count(msg+'\n')==1
             for event,msg in zip(events,expected)),'unbound post-load garage sample')


def commands(folder,refs):
    need(re.fullmatch(r'ac-test-\d{8}-\d{6}-\d+',folder.name),'wrong operation folder')
    a,b=[stock.ticket(folder,n,True) for n in (1,2)]
    need(a.stage==b.stage=='OPERATION' and b.frame>a.frame and 1200<=b.tick-a.tick<=12000,
         'stale garage tickets')
    images=[stock.read_image(folder/(t.stem+'.ppm')) for t in (a,b)]
    labels=[stock.identify(im,refs) for im in images]
    need(labels in (['design','design'],[None,'design']),'not the first garage')
    if labels[0]=='design':
        areas=[stock.crop(im,stock.ROWS[0]) for im in images]
        need(all(map(stock.readable,areas)) and stock.matches(*areas,.94),'unstable garage selection')
    path=folder/f'garage-hud-{b.frame}.tsv'
    need(list(folder.glob('garage-hud-*.tsv'))==[path],'ambiguous or missing sample')
    with regular(path,8*1024*1024).open(encoding='ascii',newline='') as f:
        match=re.fullmatch(r'# garage=2\tcoreFrame=(\d+)\tqpc=(\d+)\tfrequency=(\d+)\tpresent=(\d+)\trows=(\d+)\tdropped=0\tback=(\d+)\n',f.readline())
        need(match and min(map(int,match.groups()))>0,'invalid garage metadata')
        core,qpc,hz,present,total,back=map(int,match.groups())
        need(core==b.frame and total<=1024,'wrong image frame or row count')
        reader=csv.DictReader(f,delimiter='\t',quoting=csv.QUOTE_NONE,strict=True)
        need(reader.fieldnames==hud.HEADER+hud.EXTRA,'unexpected garage columns')
        rows=list(reader)
        need(len(rows)==total and all(None not in r and None not in r.values() for r in rows),
             'incomplete rows')
    log=regular(folder/'AC6VR.log',32*1024*1024).read_text(encoding='utf8',errors='replace')
    line=f'Garage command candidate image=2 frame={core} present={present} qpc={qpc} frequency={hz} rows={total}'
    need(sum(s.endswith(line) for s in log.splitlines())==1,'candidate log mismatch')
    for t in (a,b):
        need(log.count(f'Inspection {t.number} ready frame={t.frame} stage=0')==1,'ticket log mismatch')
    if labels[0] is None:
        confirm_after_load(folder,refs,(a,b),images,log,line)
    out=dict(kind='garage-commands',frame=core,present=present,qpc=qpc,frequency=hz,rows=total,
             measured_image=2,confirmed_images=[2,3] if labels[0] is None else [1,2])
    try:
        out['ui_writers']=chain(rows,str(back))
    except (ValueError,KeyError) as exc:
        out['unconfirmed_chain']=str(exc)
    return out


def main():
    p=argparse.ArgumentParser()
    p.add_argument('folder',type=Path)
    p.add_argument('--reference',type=Path)
    args=p.parse_args()
    ref=args.reference or args.folder.parent/'ac-test-20261221-205841-57012'
    refs=stock.reference(ref)
    report=dual(args.folder,refs) if args.folder.name.startswith('core-') else commands(args.folder,refs)
    print(json.dumps(report,ensure_ascii=False,indent=2))


if __name__=='__main__':
    main()
