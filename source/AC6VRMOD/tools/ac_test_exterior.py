"""Check actual AC TEST cockpit omissions against the independently sampled passes.

Only covers the 8070 vs 1010 reference duel at the recorded full LOD.
No owner or perceptual visibility inference.
"""
import argparse
import csv
from collections import Counter, defaultdict
import json
from pathlib import Path
import re
import sys

sys.path.insert(0,str(Path(__file__).resolve().parent))
import core_visibility_audit as vis

LOG = re.compile(r'AC TEST cockpit exterior frame=(\d+) model=(\d+) generation=(\d+) depth=(\d+) surface=(\d+) velocity=(\d+)')
MAIN = Counter((kind,str(i)) for kind,parts in [('Dpt',(0,1,3)), ('Gbuf',range(4)), ('Velo',range(4))] for i in parts)


def require(ok, why):
    if not ok:
        raise ValueError(why)


def table(folder, name):
    with (folder / name).open(encoding='utf-8-sig', newline='') as f:
        yield from csv.DictReader(f, delimiter='\t', strict=True)


def verify(rows, trials):
    omitted = defaultdict(Counter)
    present = set()
    retained = Counter()
    for r in rows:
        frame = int(r['frame'])
        test = trials.get(frame)
        require(r['suppressed'] in {'0','1'}, 'missing decision')
        if test:
            present.add(frame)
        self_mesh = test and r['modelHint']=='8070' and int(r['generation'])==test[0]
        wanted = bool(self_mesh and r['rtCount']!='0')
        require((r['suppressed']=='1')==wanted, f'unexpected draw decision at {frame} list {r["list"]} draw {r["draw"]}')
        if wanted:
            require(r['incomplete']==r['partial']=='0' and
                    r['uploadLinked']==r['targetKnown']==r['viewKnown']=='1' and
                    r['depthFmt']=='19' and r['rtW']==r['depthW']==r['vw'] and
                    r['rtH']==r['depthH']==r['vh'] and r['vx']==r['vy']=='0','unverified target')
            phase=r['vs']
            if phase=='DptA' and r['ps']=='DptA':
                phase='Dpt'
            require((phase,r['ps'],r['rtCount'],r['rtFmt']) in {
                ('Gbuf','Gbuf','5','24'), ('Dpt','unknown','5','24'),
                ('Dpt','DptA','5','24'), ('Dpt','Dpt','5','24'),
                ('Velo','Velo','1','34')},'unexpected pass')
            omitted[frame][phase,r['part']] += 1
        elif test:
            retained['shadow' if self_mesh else 'other'] += 1
    require(present, 'no simultaneous visibility samples')
    for frame in present:
        require(omitted[frame]==MAIN, f'incomplete or duplicate BD streams at {frame}: {omitted[frame]}')
    require(retained['shadow'] and retained['other'], 'no shadow or second model control')
    return dict(samples=len(present), sample_draws=sum(sum(x.values()) for x in omitted.values()), retained=dict(retained))


def audit(folder):
    info=json.loads((folder/'auto-ac-test-summary.json').read_text(encoding='utf-8-sig'))
    require(info['launcher_exited'] is True and info['session']==folder.name and
            info['settings_and_ordinary_saves_verified'] is True,'unfinished session')
    log=(folder/'AC6VR.log').read_text(encoding='utf-8-sig', errors='replace')
    trials={}
    for row in LOG.findall(log):
        frame,model,g,d,s,v=map(int,row)
        require(frame>0 and frame not in trials and model==8070 and g>0,'unrecognized trial')
        trials[frame]=(g,d,s,v)
    require(trials, 'no exterior trial')
    seats={int(t['coreFrame']):t for t in table(folder,'seat-views.tsv')}
    timing={}
    for t in table(folder,'core-actor-timing.tsv'):
        if t['model']=='8070':
            key=int(t['coreFrame'])
            require(key not in timing,'duplicate timing')
            timing[key]=t
    missing=0
    for frame,(g,*counts) in trials.items():
        old=seats.get(frame-1)
        draw=timing.get(frame-1)
        require(old and int(old['source'])==frame-2 and draw and int(draw['generation'])==g
                and draw['valid']=='1' and int(draw['ticket'])>0,'unmatched prior seat')
        if draw['paired']=='1':
            require(all(old[k]==draw[k] for k in ('generation','ticket','submission')),'mismatched paired seat')
        else:
            require(draw['paired']=='0' and old['generation']==old['ticket']==old['submission']=='0',
                    'unexpected unpaired seat claim')
            missing+=1
    images=[int(t['image']) for t in table(folder,'manual-frames.tsv') if int(t['coreFrame']) in trials]
    report=dict(session=folder.name,frames=len(trials),passes=dict(Counter('/'.join(map(str,v[1:])) for v in trials.values())),
                images=images, prior_seat_paired=len(trials)-missing, prior_seat_unpaired=missing,
                mission_owner_verified=False, live_vr_verified=False)
    try:
        uploads=vis.ac_test_actors.uploads(list(vis.table(folder,'core-copy.csv')),
                                          list(vis.table(folder,'core-bounds.csv')))
        draws={}
        for r in vis.table(folder,'core-draw.csv'):
            f=int(r['frame'])
            if f not in trials or not vis.packed(r):
                continue
            sig=vis.signature(r)
            if sig not in vis.patterns:
                require(int(r['vb'])!=trials[f][0], 'unknown geometry on BD resource')
                continue
            key=tuple(r[x] for x in ('sample','frame','list','draw'))
            require(key not in draws and r['truncated']=='0','duplicate or truncated draw')
            draws[key]=(r['vb'],*vis.patterns[sig])
        rows=list(table(folder,'core-visibility.tsv'))
        for r in rows:
            f=int(r['frame'])
            if f in trials:
                key=tuple(r[x] for x in ('sample','frame','list','draw'))
                observed=(r['generation'],int(r['modelHint']),int(r['part']))
                require(draws.pop(key,None)==observed,'missing or conflicting draw')
                g=int(r['generation'])
                require(g in uploads and uploads[g][0]==observed[1] and uploads[g][1]<f,'missing upload')
        require(not draws,'unobserved geometry')
        report.update(verify(rows,trials))
        require(all(x[1:]==(3,4,4) for x in trials.values()),'partial frame')
    except ValueError as e:
        report['error']=str(e)
    return report


if __name__=='__main__':
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument('folder',type=Path)
    try:
        data=audit(cli.parse_args().folder)
        print(json.dumps(data,indent=2))
        raise SystemExit(2 if 'error' in data else 0)
    except (OSError, KeyError, ValueError, csv.Error) as e:
        cli.error(str(e))
