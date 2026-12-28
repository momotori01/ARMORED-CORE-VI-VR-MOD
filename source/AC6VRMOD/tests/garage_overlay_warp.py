"""Archive-only WARP test for the idle COOP entrance. Not imported by the game."""
import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile

import numpy as np

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import garage_position_review as pos

need=pos.need
stock=pos.menu.stock
ROWS={'design':1,'operation':2}


def observe(folder,locale):
    report=pos.review(folder)
    log=pos.vertex.draw.g.regular(folder/'AC6VR.log',32*1024*1024).read_text(encoding='utf8',errors='replace')
    entries=pos.menu.records(folder,log)
    hud=pos.menu.hud_record(folder,log,entries[1]['frame'])
    return dict(path=folder,report=report,entries=entries,qpc=hud['qpc'],frequency=hud['frequency'],
                locale=locale)


def compatible(a,b):
    """Require independent sessions and concordant geometry, never a known PID, rank or size."""
    x,y=a['report'],b['report']
    if (x['run']==y['run'] or a['qpc']==b['qpc'] or a['frequency']!=b['frequency']
            or a['frequency']<=0):
        return False
    for report in (x,y):
        slot=report['coop_layout']
        if (slot['gap_has_ink'] or not slot['neighbor_alignment'] or
                pos.distance(slot['interpolated_center'],[278,474])>1 or
                abs(slot['pitch']-63.3)>.25 or report['input_authorized']):
            return False
        if any(s['guide_max_error']>1 or s['band_max_error']>1 for s in report['samples']):
            return False
    for phase in ('first','last'):
        if x[phase]['row']!=y[phase]['row']:
            return False
        for p,q in zip(x[phase]['points'],y[phase]['points'],strict=True):
            if pos.distance(p[:2],q[:2])>.5 or not np.allclose(p[2:],q[2:],rtol=.001,atol=1e-8):
                return False
    return True


def sample(run,n):
    folder=run['path']
    ticket=stock.ticket(folder,n,True)
    entry=run['entries'][n-1]
    need(ticket.number==n and ticket.frame==entry['frame'],'mixed frame')
    path=pos.vertex.draw.g.regular(folder/(ticket.stem+'.ppm'),7*1024*1024)
    image=stock.read_image(path)
    candidate=pos.menu.observe(image)['candidate']
    row=ROWS.get(candidate,0)
    root=(ticket.stage=='OPERATION' and entry['stage']==0 and row!=0 and
          stock.identify(image,run['locale'])==candidate)
    return dict(row=row,root=root,ticket=ticket,image=image)


def proof(run,other,n):
    now=sample(run,n)
    previous=sample(run,n-1) if n>1 else None
    t=now['ticket']
    earlier=previous['ticket'] if previous else None
    report=run['report']
    expected={s['image']:s for s in report['samples']}
    previous_row=previous['row'] if previous else 0
    current_row=now['row']
    root=bool(now['root'] and previous and previous['root'])
    fresh=bool(earlier and earlier.frame<t.frame and 1200<=t.tick-earlier.tick<=12000)
    pair=bool(root and fresh and previous_row==current_row and n in expected and
              n-1 in expected and expected[n]['same_present'] and expected[n]['frame']==t.frame
              and expected[n-1]['frame']==earlier.frame)
    clear=False
    if pair:
        for index,item in ((n-1,previous),(n,now)):
            pixels=pos.picture(item['image'])
            if pixels!=expected[index]['pixels'] or pixels['bright_in_coop'] or pixels['row_centers'][5] is not None:
                break
            pos.align(report['first' if current_row==1 else 'last'],pixels)
        else:
            clear=True
    same=compatible(run,other)
    values=(run['qpc'],other['qpc'],earlier.frame if earlier else 0,t.frame,t.tick,
            previous_row,current_row,root,pair,clear,same)
    return now['image'],values,bool(pair and clear and same)


def render(binary,dest,image,values,expected,locale,focus=False):
    """Simulated owner in the explicitly compiled WARP executable only."""
    executable='garage_focus_proof.exe' if focus else 'garage_warp_proof.exe'
    need(binary.name==executable and binary.is_file(),'WARP test executable required')
    with tempfile.TemporaryDirectory(dir=dest) as scratch:
        work=Path(scratch)
        (work/'source.ppm').write_bytes(stock.HEADER+image.tobytes())
        request='--focus-proof' if focus else '--archive-proof'
        result=subprocess.run([str(binary),request,'source.ppm'],cwd=work,
                              input=' '.join(str(n) if type(n) is float else str(int(n)) for n in values)+'\n',text=True,
                              capture_output=True,timeout=60)
        need(result.returncode==0,'WARP test failed '+result.stderr[-300:])
        lines=result.stdout.splitlines()
        need(lines and lines[-1]=='WARP proof '+('idle' if expected else 'hidden'),'wrong result')
        if not expected:
            need(not list(work.glob('*.rgba')) and 'hidden row=0 ready=0' in lines,'hidden proof changed')
            return dict(changed=0)
        need(lines.count('hidden row=0 ready=0')==2,'focus/ownership negative controls')
        if focus:
            need('regain-first row=0 ready=0' in lines and
                 any(line.startswith('regain-pair row=') for line in lines),'unconfirmed recovery')
        control,entry=[np.fromfile(work/(name+'.rgba'),np.uint8).reshape((1080,1920,4))
                       for name in ('control','entry')]
        y,x=np.where(np.any(control!=entry,axis=2))
        need(x.size>0 and np.all((x>=113)&(x<443)&(y>=450)&(y<498)),'outside entrance')
        title=x<300
        need(400<title.sum()<1000 and 35<(~title).sum()<115,'wrong ink')
        need(np.array_equal(control[:,:,:3],image),'stock colour conversion changed image')
        need(pos.menu.observe(image)==pos.menu.observe(entry[:,:,:3]) and
             stock.identify(image,locale)==stock.identify(entry[:,:,:3],locale),
             'stock selection changed')
        def bounds(mask):
            return [int(x[mask].min()),int(y[mask].min()),int(x[mask].max())+1,int(y[mask].max())+1]
        # Full unmodified WARP output, no GUI or overlay applied to the original recording.
        for name,pixels in (('control',control),('idle',entry)):
            (dest/(name+'.ppm')).write_bytes(stock.HEADER+pixels[:,:,:3].tobytes())
        return dict(changed=len(x),text=bounds(title),arrow=bounds(~title),outside=0)


def verify(first,last,binary,out,locale):
    a,b=observe(first,locale),observe(last,locale)
    need(compatible(a,b),'independent evidence unavailable')
    out.mkdir(parents=True,exist_ok=False)
    events=[]
    for run,other in ((a,b),(b,a)):
        end=run['report']['samples'][-1]['image']
        for n in range(end-3,end+2):
            pixels,values,permit=proof(run,other,n)
            case=out/(run['report']['run']+f'-{n:02}')
            case.mkdir()
            evidence=render(binary,case,pixels,values,permit,locale)
            events.append(dict(run=run['report']['run'],image=n,frame=values[3],row=values[6],
                               show=permit,**evidence))
    # Unknown pair, duplicate session, stale frame, changed menu/row and occupied gap.
    pixels,values,permit=proof(b,a,b['report']['samples'][-1]['image'])
    need(permit,'no stable reference')
    for index,replacement in ((10,0),(1,values[0]),(2,values[3]),(7,0),(6,3-values[6]),(9,0),(8,0)):
        bad=list(values)
        bad[index]=replacement
        render(binary,out,pixels,bad,False,locale)
    return events


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    for arg in ('reference','recording','warp','output','locale'):
        parser.add_argument(arg,type=Path)
    args=parser.parse_args()
    result=verify(args.reference,args.recording,args.warp.resolve(),args.output.resolve(),
                  stock.reference(args.locale))
    print(json.dumps(result,indent=2))
