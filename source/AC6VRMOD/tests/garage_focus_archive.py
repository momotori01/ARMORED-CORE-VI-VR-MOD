"""Offline display-only coverage of closed inspection archives. No runtime access."""
import argparse
import csv
import json
from pathlib import Path
import sys

sys.path.insert(0,str(Path(__file__).resolve().parent))
import garage_overlay_warp as warp

pos=warp.pos
menu=pos.menu
need=warp.need
stock=warp.stock


def scan(folder,locale):
    """Stop at LOCKED. Keep incomplete legacy captures out of the positive cohort."""
    need(folder.is_dir() and not folder.is_symlink(),'invalid archive')
    log=pos.vertex.draw.g.regular(folder/'AC6VR.log',32*1024*1024).read_text(
        encoding='utf8',errors='replace')
    entries=menu.records(folder,log)
    def samples():
        for entry in entries:
            t=stock.ticket(folder,entry['number'],True)
            image=stock.read_image(folder/(t.stem+'.ppm'))
            result=menu.observe(image)
            # The secondary menu and the confirmation dialog are negative controls
            # even when the primary column remains visible.
            result['japanese_root']=bool(
                t.stage=='OPERATION' and entry['stage']==0 and
                result['candidate'] in warp.ROWS and stock.identify(image,locale)==result['candidate'])
            yield t,entry,result
    timeline=menu.timeline(samples())
    run=None
    if list(folder.glob('garage-vertex-*')):
        run=warp.observe(folder,locale)
        run['draws']={f['image']:f for f in pos.vertex.review(folder)['frames']}
    return timeline['observations'],run


def stable(events,i):
    """The pre-action snapshot is never carried across an accepted action."""
    if not 0<i<len(events):
        return False
    p,e=events[i-1:i+1]
    return bool(e['stable'] and e['japanese_root'] and p['japanese_root'] and
                p['stage']==e['stage']=='OPERATION' and e['candidate'] in warp.ROWS and
                p['result']=='none' and e['result'] in ('none','accepted') and
                e['candidate']==p['candidate'] and e['image']==p['image']+1 and
                e['frame']>p['frame'] and 1200<=e['tick_ms']-p['tick_ms']<=12000)


def select(events,i,run,reference):
    # Geometry from exactly this frame is mandatory, even with a stable rail.
    if not stable(events,i) or not run or not reference:
        return None
    e=events[i]
    draws=run['draws'].get(e['image'])
    if (not draws or draws['image']!=e['image'] or draws['frame']!=e['frame'] or
            not warp.compatible(run,reference)):
        return None
    compressed=pos.geometry(draws)
    if compressed['row']!=e['candidate']:
        return None
    return [v for point,entry in zip(compressed['points'],draws['candidates'],strict=True)
            for v in (*point,entry['count'])]


def inspect(folders,locale,binary,out):
    out.mkdir(parents=True,exist_ok=False)
    runs=[]
    refused=[]
    raw=[]
    for path in folders:
        try:
            events,run=scan(path,locale)
        except (OSError,ValueError,KeyError,IndexError,csv.Error) as exc:
            refused.append(dict(run=path.name,reason=str(exc)))
            continue
        runs.append((path,events,run))
        if run:
            raw.append(run)
    need(len(raw)>=2,'independent vertex records required')
    table=[]
    cases=[]
    for path,events,run in runs:
        ref=next((x for x in raw if run and warp.compatible(run,x)),None)
        for i,e in enumerate(events):
            anchors=select(events,i,run,ref)
            n=e['image']
            row=dict(run=path.name,image=n,frame=e['frame'],stage=e['stage'],
                     candidate=e['candidate'],result=e['result'],stable=stable(events,i),
                     vertex=bool(run and n in run['draws']),show=False)
            table.append(row)
            # Render every menu observation with vertex coverage. Legacy images
            # contribute classification and refusal statistics, never fallback ink.
            if not run or not ref:
                continue
            image,values,ok=warp.proof(run,ref,n)
            need(not anchors or ok,'inconsistent frame proof')
            show=bool(anchors and ok)
            values=(*values,int(show),*(anchors or ()))
            where=out/(path.name+f'-{n:02}')
            where.mkdir()
            evidence=warp.render(binary,where,image,values,show,locale,focus=True)
            row.update(show=show,**evidence)
            cases.append(row)
    return dict(scope='saved frames / simulated WARP focus and owner only',
                archived_runs=len(runs),vertex_runs=len(raw),menu_frames=len(table),
                stable_roots=sum(r['stable'] for r in table),
                post_root=sum(r['stage']!='OPERATION' for r in table),
                warp_frames=len(cases),shown=sum(r['show'] for r in cases),
                unexpected=sum(r['show'] and not (r['stable'] and r['vertex']) for r in table),
                excluded=refused,frames=table)


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for arg in ('locale','binary','output'):
        p.add_argument(arg,type=Path)
    p.add_argument('archives',nargs='+',type=Path)
    args=p.parse_args()
    result=inspect(args.archives,stock.reference(args.locale),args.binary.resolve(),args.output.resolve())
    print(json.dumps(result,indent=2,allow_nan=False))
