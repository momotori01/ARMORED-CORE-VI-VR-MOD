"""Join AC TEST conditional b5 slots to same-Present b4 evidence. No actor identity inference."""
import argparse
from collections import Counter
import csv
from itertools import groupby
import json
import math
from pathlib import Path
import struct
import sys


def columns(prefix):
    return [prefix+v+a for v in ('Pos','Right','Up','Forward') for a in 'XYZ']


B4, B5 = columns('b4'), columns('b5')
ACTORS = 'sample coreFrame model lod ownerKnown paired reason main other gbuffer validB4'.split()+B4+['valid']
BRANCHES = ('sample coreFrame model lod generation ticket paired ownerKnown hypothesisOnly '
            'comparison slot index status').split()+B5+B4
SLOTS = {'8070':{'4','8','11','13'},'1010':{'13'}}
MODELS = {'8070':{'full'}, '1010':{'full','medium','low'}}


def require(test, msg):
    if not test:
        raise ValueError(msg)


def groups(path, header):
    with path.open('r',encoding='ascii',newline='') as f:
        reader = csv.DictReader(f, delimiter='\t', strict=True)
        require(reader.fieldnames == header, 'unexpected header: '+path.name)
        previous = 0
        for frame, group in groupby(reader, lambda r:int(r['coreFrame'] or 0)):
            require(frame > previous, 'non-increasing frame')
            previous = frame
            rows = list(group)
            require(len(rows)<=16 and all(None not in r and None not in r.values() for r in rows),
                    'incomplete or excessive rows')
            yield frame,rows


def rigid(row, fields):
    v = [float(row[k]) for k in fields]
    require(all(map(math.isfinite,v)), 'nonfinite pose')
    a,b,c = v[3:6],v[6:9],v[9:]
    axes = (a,b,c)
    cross = [a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]]
    def dot(x,y):
        return sum(i*j for i,j in zip(x,y))
    require(dot(cross,c)>.9969 and all(abs(dot(x,y)-(i==j))<.00201
            for i,x in enumerate(axes) for j,y in enumerate(axes)), 'nonrigid pose')
    return v


def hud_frame(folder):
    path = folder/'display.ac6hud'
    if not path.exists():
        return None
    with path.open('rb') as f:
        magic,w,h,fmt,k,present,reads,writes,qpc,freq = struct.unpack('<8s7Iqq', f.read(52))
    require(magic==b'AC6DSP01' and min(w,h,k,present,qpc,freq)>0 and reads==writes==1
            and fmt in (24,28,29,87,91) and path.stat().st_size==104+8*w*h,'invalid HUD capture')
    return k


def audit(folder):
    hud = hud_frame(folder)
    files = folder/'core-actors.tsv',folder/'core-actors-b5.tsv'
    def stamps():
        return [(s.st_size,s.st_mtime_ns) for s in (p.stat() for p in files)]
    start = stamps()
    for path,(size,_),limit in zip(files,start,(32,64)):
        require(0<size<=limit<<20,'invalid file size')
        with path.open('rb') as f:
            f.seek(-1,2)
            require(f.read()==b'\n','unfinished recording')
    branches = groups(files[1],BRANCHES)
    k,batch = next(branches,(None,[]))
    frames = paired = previous = 0
    counts, states, partial = Counter(), Counter(), Counter()
    tickets, last = {}, {}
    hud_models = []
    hud_actor = False
    for frame,actors in groups(files[0],ACTORS):
        frames+=1
        sample=actors[0]['sample']
        require(int(sample)>previous and all(r['sample']==sample for r in actors), 'sample conflict')
        previous=int(sample)
        hud_actor |= frame==hud
        evidence, valid = {},set()
        for a in actors:
            key=a['model'],a['lod']
            require(key not in evidence and key[1] in MODELS.get(key[0],()) and a['ownerKnown']=='0'
                    and a['valid']==a['paired'] and a['paired'] in ('0','1'), 'invalid actor')
            evidence[key]=a
            if a['reason']=='b4':
                require(min(int(a[t]) for t in ('main','other','validB4'))>0, 'incomplete mesh pair')
            if a['valid']=='1':
                require(a['reason']=='b4','invalid b4 evidence')
                valid.add(key[0])
            else:
                require(not any(a[col] for col in B4),'unexpected unpaired b4')
        require(not valid or valid==set(MODELS),'incomplete paired evidence')
        expected={key for key,a in evidence.items() if a['gbuffer']=='1' and a['reason']=='b4'}
        if k!=frame:
            require((k is None or k>frame) and not expected, 'missing actor or branch frame')
            continue
        require({(r['model'],r['lod']) for r in batch}==expected,'missing branch group')
        groups_by_model = {}
        for r in batch:
            model=r['model']
            a=evidence.get((model,r['lod']))
            require(a and a['sample']==r['sample'] and a['gbuffer']=='1' and a['reason']=='b4'
                    and r['ownerKnown']=='0' and r['hypothesisOnly']=='1'
                    and r['paired']==a['paired']==str(int(bool(valid))), 'actor and branch disagree')
            groups_by_model.setdefault(model,[]).append(r)
        ready=set()
        for model,rows in groups_by_model.items():
            r=rows[0]
            generation,ticket=int(r['generation']),int(r['ticket'])
            require(min(generation,ticket)>0 and tickets.setdefault(ticket,(model,generation))==(model,generation)
                    and last.get(generation,0)<=ticket,'stale or mismatched upload')
            last[generation]=ticket
            a=evidence[model,r['lod']]
            b4=rigid(r,B4)
            if valid:
                require(all(math.isclose(x,y,rel_tol=1e-7,abs_tol=6e-7) for x,y in zip(b4,rigid(a,B4))),
                        'b4 mismatch')
            require(all(all(t[name]==r[name] for name in ['generation','ticket','lod','comparison']+B4)
                        for t in rows),'mixed branch records')
            states[model+'/'+r['comparison']]+=1
            if r['comparison']=='unavailable':
                require(len(rows)==1 and r['status']=='no-candidate' and not any(r[t] for t in B5+['slot','index']),
                        'malformed no-candidate row')
                continue
            require(r['comparison'] in ('other-unresolved','same-references','different-references'),
                    'unknown hypothesis class')
            slots=SLOTS[model]
            require(len(rows)==len(slots) and {t['slot'] for t in rows}==slots, 'missing or duplicate slot')
            n=0
            for t in rows:
                require(0<=int(t['index'])<65536//48,'invalid matrix index')
                if t['status']=='rigid':
                    rigid(t,B5)
                    n+=1
                else:
                    require(t['status'] in ('zero','nonrigid') and not any(t[col] for col in B5),'unexpected slot')
            if n==len(slots):
                ready.add(model)
                counts[model]+=1
            else:
                partial[model]+=1
        require(len({int(rs[0]['generation']) for rs in groups_by_model.values()})==len(groups_by_model),
                'shared generation')
        paired+=int(bool(valid) and ready==set(MODELS))
        if frame==hud:
            hud_models=sorted(ready)
        k,batch=next(branches,(None,[]))
    require(k is None and frames and start==stamps(),'unmatched or unfinished logs')
    return dict(owner_known=False,hypothesis_only=True,actor_frames=frames,complete_frames=dict(counts),
                partial_frames=dict(partial),paired_complete_frames=paired,states=dict(states),
                hud_frame=hud,hud_actor_frame=hud_actor,hud_complete_models=hud_models)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder',type=Path)
    args=parser.parse_args()
    try:
        report=audit(args.folder)
    except (OSError,ValueError,KeyError,csv.Error,struct.error) as exc:
        print(json.dumps(dict(status='invalid',reason=str(exc))))
        return 2
    print(json.dumps(report))
    return 0 if report['complete_frames'] else 1


if __name__=='__main__':
    sys.exit(main())
