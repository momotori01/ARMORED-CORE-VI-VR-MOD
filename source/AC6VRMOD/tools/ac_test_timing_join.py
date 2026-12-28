"""Join AC TEST CPU callbacks. No GPU, simulation, ownership or lock timestamps.

Usage: python -I -B tools/ac_test_timing_join.py RECORDING [--timeline] [--target-camera]
The optional AC TEST profile verifies only the matched callbacks and candidate
receipt. It leaves the native order, unmatched count and clean bit unchanged.
The 4–9 s window labels an intended experiment, not proof of a camera override.
"""
import argparse
from collections import Counter, defaultdict
import csv
from itertools import groupby
import json
import math
from pathlib import Path
import re
from statistics import median
import struct
import sys

if __name__ == '__main__':
    sys.path.insert(0,str(Path(__file__).resolve().parent))
from ac_test_actor_branches import B4, B5, BRANCHES, MODELS, SLOTS, hud_frame, require, rigid

VIEW = ('coreFrame qpc frequency intervalId beginQpc consumeQpc poseBeginQpc poseEndQpc '
        'candidateFrame reads writes observedReads observedWrites switches unmatchedWrites '
        'readQpc writeQpc lastReadQpc lastWriteQpc readOrder writeOrder lastReadOrder '
        'lastWriteOrder order flatValid intervalValid clean candidateSameFrame').split()
ACTOR = ('sample coreFrame model lod generation ticket paired qpcFrequency '
         'b4BindQpc b4BeginQpc b4EndQpc b5BindQpc b5BeginQpc b5EndQpc '
         'submitQpc submission b5Candidate valid').split()
CAMERA = 'frame ms qpc coreFrame valid reads writes px py pz rx ry rz ux uy uz fx fy fz verticalRad'.split()
FILES = {'manual-camera.tsv':CAMERA, 'view-timing.tsv':VIEW,
         'core-actor-timing.tsv':ACTOR, 'core-actors-b5.tsv':BRANCHES}
WINDOWS = ('before_4s','4_to_9s','after_9s')
WINDOW = 'frame startMs endMs startClockMs endClockMs firstImage limit'.split()
EVENTS = {'bind4':'b4BindQpc','bind5':'b5BindQpc','b4':'b4BeginQpc','b4End':'b4EndQpc',
          'b5':'b5BeginQpc','b5End':'b5EndQpc','submit':'submitQpc',
          'read':'readQpc','write':'writeQpc','present':'qpc','consume':'consumeQpc',
          'poseBegin':'poseBeginQpc','poseEnd':'poseEndQpc'}
DELTAS = ('bind4:b4 bind5:b5 b4:b4End b4End:b5 b5:b5End b5End:submit '
          'read:write read:bind4 write:bind4 read:b5 write:b5 read:submit write:submit '
          'bind4:present b5End:present submit:present read:present write:present '
          'present:consume present:poseEnd poseBegin:poseEnd').split()


def integer(s):
    require(s.isascii() and s.isdigit() and len(s)<=20 and int(s)<2**64,'invalid unsigned field')
    return int(s)


def read(path,fields):
    with path.open('rb') as f:
        f.seek(-1,2)
        require(f.read()==b'\n','unfinished '+path.name)
    with path.open(encoding='ascii',newline='') as f:
        reader=csv.reader(f,delimiter='\t',strict=True)
        require(next(reader,[])==fields,'unexpected header '+path.name)
        for row in reader:
            require(len(row)==len(fields),'malformed '+path.name)
            yield dict(zip(fields,row))


def numbers(r,fields):
    return {k:integer(r[k]) for k in fields}


def cameras(path):
    result={}
    prior=None
    for row in read(path,CAMERA):
        c=numbers(row,CAMERA[:7])
        k=c['coreFrame']
        require(k>0 and c['qpc']>0 and c['valid'] in (0,1),'camera identity')
        if prior:
            require(k>prior['coreFrame'] and k-c['frame']==prior['coreFrame']-prior['frame']
                    and c['qpc']>prior['qpc'] and c['ms']>=prior['ms'],'camera chronology')
        if c['valid']:
            require(c['reads']==c['writes']==1 and all(math.isfinite(float(row[col])) for col in CAMERA[7:]),
                    'camera validity')
            c['position']=[float(row[q]) for q in ('px','py','pz')]
            c['atSeat']=(math.dist(c['position'],[-.010,7.260576,.323])<=.035 and
                         math.dist([float(row[q]) for q in ('fx','fy','fz')],[0,0,-1])<=.001 and
                         math.dist([float(row[q]) for q in ('ux','uy','uz')],[0,1,0])<=.001)
        else:
            require(not any(row[q] for q in CAMERA[7:]),'unexpected invalid camera pose')
        result[k]=prior=c
    return result


def check_view(v,c):
    require((v['qpc'],v['observedReads'],v['observedWrites'],v['flatValid'])==
            (c['qpc'],c['reads'],c['writes'],c['valid']),'manual-camera mismatch')
    require(v['candidateFrame'] in (0,v['coreFrame']) and
            v['qpc']<=v['poseBeginQpc']<=v['poseEndQpc'],'candidate frame or clock')
    require(all(v[k] in (0,1) for k in VIEW[-4:]),'invalid view flags')
    n,m=v['reads'],v['writes']
    if not v['intervalId']:
        label='gap'
        require(not any(v[k] for k in VIEW[13:23]+['reads','writes','beginQpc','consumeQpc','intervalValid']),
                'nonempty gap')
    elif v['switches'] or v['unmatchedWrites']:label='ambiguous'
    elif n>1 or m>1:label='multiple'
    elif not n or not m:label='missing'
    else:label='read-write' if v['readOrder']<v['writeOrder'] else 'write-read'
    require(v['order']==label,'camera order label')
    if v['intervalValid']:
        require(v['intervalId'] and 0<v['beginQpc']<=v['qpc']<=v['consumeQpc']<=v['poseBeginQpc']
                and n==c['reads'] and m==c['writes'] and v['switches']<=n,'camera interval mismatch')
        visits={}
        for kind,count in [('read',n),('write',m)]:
            last='last'+kind.title()
            first,end=v[kind+'Order'],v[last+'Order']
            start,stop=v[kind+'Qpc'],v[last+'Qpc']
            if not count:
                require(not any((first,end,start,stop)),'phantom event')
                continue
            require(0<first<=end<=n+m+v['unmatchedWrites'] and end-first+1>=count
                    and (count!=1 or (first==end and start==stop))
                    and v['beginQpc']<=start<=stop<=v['consumeQpc'],'invalid event range')
            for index,qpc in {(first,start),(end,stop)}:
                require(index not in visits,'conflicting event sequence')
                visits[index]=qpc
        ordered=[visits[index] for index in sorted(visits)]
        require(ordered==sorted(ordered),'reversed event clocks')
    receipt=bool(v['intervalValid'] and v['candidateFrame']==v['coreFrame'])
    require(v['candidateSameFrame']==receipt,'candidate receipt mismatch')
    unique=bool(v['intervalValid'] and label in ('read-write','write-read'))
    strict=unique and c['valid'] and max(v['readQpc'],v['writeQpc'])<v['qpc']
    require(v['clean']==bool(strict),'invalid clean claim')
    return unique,bool(strict)


def branch_groups(path):
    # Collapse the four 8070 slots to ONE timed G-buffer draw.
    out={}
    for key,group in groupby(read(path,BRANCHES),lambda r:(integer(r['coreFrame']),r['model'],r['lod'])):
        rows=list(group)
        r=rows[0]
        require(key not in out and key[2] in MODELS.get(key[1],()),'duplicate or unknown b5 group')
        require(all(all(z[k]==r[k] for k in BRANCHES[:10]+B4) for z in rows)
                and r['ownerKnown']=='0' and r['hypothesisOnly']=='1','mixed b5 slots')
        rigid(r,B4)
        candidate=r['comparison']!='unavailable'
        if candidate:
            require(r['comparison'] in ('same-references','different-references','other-unresolved')
                    and len(rows)==len(SLOTS[key[1]]) and {z['slot'] for z in rows}==SLOTS[key[1]],
                    'invalid slot group')
            for z in rows:
                require(integer(z['index'])<65536//48,'invalid b5 index')
                if z['status']=='rigid':rigid(z,B5)
                else:require(z['status'] in ('zero','nonrigid') and not any(z[f] for f in B5),'invalid b5 pose')
        else:
            require(len(rows)==1 and r['status']=='no-candidate' and not any(r[f] for f in B5+['slot','index']),
                    'invalid unavailable b5')
        out[key]=tuple(integer(r[k]) for k in ('sample','generation','ticket','paired'))+(int(candidate),)
    return out


def summary(values):
    s=sorted(values)
    return {key:round(median(s) if key=='median' else s[round((len(s)-1)*p)],3)
            for key,p in [('min',0),('p05',.05),('median',.5),('p95',.95),('max',1)]}


def summarize(rows):
    delta=defaultdict(list)
    for r in rows:
        for name,val in r['us'].items():delta[name].append(val)
    return dict(draws=len(rows),orders=dict(Counter(r['order'] for r in rows)),
                us={name:summary(values) for name,values in delta.items()})


def measure(v,t,c,hz,phase):
    events={name:(v if field in v else t)[field] for name,field in EVENTS.items()}
    order=' < '.join('='.join(names) for _,names in groupby(sorted(events,key=events.get),events.get))
    us={}
    for name in DELTAS:
        first,last=name.split(':')
        us[name]=(events[last]-events[first])*1_000_000/hz
    return dict(coreFrame=v['coreFrame'],sample=t['sample'],model=t['model'],lod=t['lod'],
                generation=t['generation'],ticket=t['ticket'],submission=t['submission'],
                phase=phase,ms=c['ms'],order=order,qpc=events,us=us)


def calibration(path,cam):
    result={}
    if path.exists():
        pattern=re.compile(r'AC TEST static seat frame=(\d+) elapsed=(\d+) from=(\d+) next=([01]) readAtSeat=([01])$')
        with path.open(encoding='utf8',errors='replace') as stream:
            for line in stream:
                if 'AC TEST static seat frame=' not in line:continue
                match=pattern.search(line.rstrip())
                require(match,'invalid calibration log')
                k,ms,source,armed,at_seat=map(int,match.groups())
                require(k not in result and k in cam and ms==cam[k]['ms'],'calibration timeline mismatch')
                require(not source or source<k and source in result and result[source]['armed'],
                        'calibration source mismatch')
                if cam[k]['valid']:
                    require(at_seat==cam[k]['atSeat'],'calibration readback mismatch')
                result[k]=dict(source=source,armed=armed,at_seat=at_seat)
    return result


def window_origin(path,cam):
    if not path.exists():return 0
    rows=list(read(path,WINDOW))
    require(len(rows)==1,'ambiguous combat window')
    r=numbers(rows[0],WINDOW)
    require(0<r['endMs']-r['startMs']==r['endClockMs']-r['startClockMs']
            and any(c['frame']==r['frame'] and c['ms']==r['startMs'] for c in cam.values()),
            'combat window mismatch')
    return r['startMs']


def phase_of(ms):
    return WINDOWS[int(ms>=4000)+int(ms>=9000)]


def read_views(path,cam,target_camera=False):
    views={}
    hz=last_id=0
    counts=Counter()
    prev=None
    for r in read(path,VIEW):
        v=numbers(r,VIEW[:23]+VIEW[24:])
        v['order']=r['order']
        k=v['coreFrame']
        hz=hz or v['frequency']
        require(k in cam and 0<hz==v['frequency'],'missing camera or frequency mismatch')
        if prev:
            require(k>prev['coreFrame'],'view frame sequence')
            if v['intervalId']:
                require(k==prev['coreFrame']+1 and (not prev['intervalId'] or
                        v['beginQpc']==prev['consumeQpc']),'discontinuous camera interval')
        if v['intervalId']:
            require(v['intervalId']>last_id,'reused interval')
            last_id=v['intervalId']
        v['unique'],strict=check_view(v,cam[k])
        if target_camera:
            # camera.cpp counts a write only for cam && cam==last. Nonmatches
            # include null, so their number is NOT a count of other cameras.
            # view_timing.hpp numbers every callback under the camera lock.
            # With no switch and exactly one match of each kind, events 9/10
            # leave all eight nonmatches strictly before the matched pair.
            if prev is None:
                require(v['order']=='gap' and not v['candidateFrame'],'expected startup gap')
            else:
                require(v['order']=='ambiguous' and not v['clean'] and
                        v['flatValid'] and v['intervalValid'] and v['candidateSameFrame'] and
                        v['intervalId']==prev['intervalId']+1 and not v['switches'] and
                        v['reads']==v['writes']==1 and v['unmatchedWrites']==8 and
                        (v['writeOrder'],v['readOrder'])==(9,10) and
                        prev['poseEndQpc']<v['writeQpc']<v['readQpc']<v['qpc'],
                        f'unsupported target-camera interval {k}')
                counts['target_write_read']+=1
        counts[v['order']]+=1
        counts['native_clean']+=v['clean']
        counts['clean_flag_disagreement']+=int(strict!=v['clean'])
        counts['same_frame_receipt']+=v['candidateSameFrame']
        views[k]=prev=v
    require(views,'no view samples')
    if target_camera:
        require(counts['target_write_read'] and max(views)==max(cam)
                and min(views)-min(cam) in (0,1),'incomplete target-camera run')
    return views,counts,hz


def audit(folder,timeline=False,target_camera=False):
    folder=Path(folder)
    paths=[folder/name for name in FILES]
    log=folder/'AC6VR.log'
    window=folder/'manual-window.tsv'
    hud=folder/'display.ac6hud'
    paths.extend(p for p in (log,window,hud) if p.exists())
    def stamps():
        return [(s.st_size,s.st_mtime_ns,s.st_ino) for s in (p.stat() for p in paths)]
    start=stamps()
    require(all(0<n<=64<<20 for n,_,_ in start),'empty or excessive log')
    cam=cameras(paths[0])
    origin=window_origin(window,cam)
    applied=calibration(log,cam)
    views,counts,hz=read_views(paths[1],cam,target_camera)
    if hud.exists():
        k=hud_frame(folder)
        with hud.open('rb') as stream:
            stream.seek(36)
            stamp,freq=struct.unpack('<qq',stream.read(16))
        require(k in cam and cam[k]['qpc']==stamp and freq==hz,'HUD clock mismatch')
    for k in views:
        require(cam[k]['ms']>=origin,'pre-combat view interval')
        cam[k]['ms']-=origin
    groups=branch_groups(paths[3])
    tickets,owners,serials,last_ticket={},{},{},{}
    previous=previous_sample=last_serial=0
    taken=[]
    excluded=Counter()
    for raw in read(paths[2],ACTOR):
        t=numbers(raw,ACTOR[:2]+ACTOR[4:])
        k=t['coreFrame']
        model,lod=raw['model'],raw['lod']
        t.update(model=model,lod=lod)
        key=k,model,lod
        require(k in views and hz==t['qpcFrequency'],'unmatched frame or frequency')
        ident=tuple(t[f] for f in ('sample','generation','ticket','paired','b5Candidate'))
        require(groups.pop(key,None)==ident and min(ident[:3])>0 and t['paired'] in (0,1),'actor/b5 identity mismatch')
        sample,g,ticket=ident[:3]
        require((k>previous and sample>previous_sample) or (k==previous and sample==previous_sample),
                'sample chronology')
        require(tickets.setdefault(ticket,(model,g))==(model,g) and owners.setdefault(g,model)==model
                and ticket>=last_ticket.get(g,0),'mixed generation or ticket')
        last_ticket[g]=ticket
        v=views[k]
        sub=t['submission']
        if sub:
            require(serials.setdefault(sub,(k,t['submitQpc']))==(k,t['submitQpc'])
                    and (k==previous or sub>last_serial),'submission conflict')
            last_serial=max(last_serial,sub)
        previous,previous_sample=k,sample
        valid=bool(t['b5Candidate'] and sub and min(t['b4BindQpc'],t['b5BindQpc'])>0 and
                   max(t['b4BindQpc'],t['b5BindQpc'])<=t['b4BeginQpc']<=t['b4EndQpc']<=
                   t['b5BeginQpc']<=t['b5EndQpc']<=t['submitQpc'])
        require(t['valid']==valid,'invalid actor validity flag')
        if not valid:excluded['invalid_actor']+=1
        elif not (v['candidateSameFrame'] if target_camera else v['unique']):
            excluded['ambiguous_or_missing_camera']+=1
        else:
            require(v['beginQpc']<=min(t['b4BindQpc'],t['b5BindQpc']) and
                    t['submitQpc']<=v['poseEndQpc'],'actor outside frame interval')
            c=cam[k]
            phase=phase_of(c['ms'])
            row=measure(v,t,c,hz,phase)
            row.update(clean=v['clean'],candidateSameFrame=v['candidateSameFrame'],paired=t['paired'],
                       readAtSeat=c.get('atSeat'),source=applied.get(k,{}).get('source',0))
            taken.append(row)
    require(not groups and start==stamps(),'missing timing or recording changed')
    phases={}
    for phase in WINDOWS:
        region=[r for r in taken if r['phase']==phase]
        frames=sorted({r['coreFrame'] for r in region})
        keys=[k for k in views if phase_of(cam[k]['ms'])==phase]
        positions=[cam[k]['position'] for k in keys if cam[k]['valid']]
        camera=dict(views=len(keys),clean=sum(views[k]['clean'] for k in keys),
                    writes_from_seat=sum(bool(applied.get(k,{}).get('source')) for k in keys),
                    reads_at_seat=sum(cam[k].get('atSeat',False) for k in keys),
                    xyz=[summary(axis) for axis in zip(*positions)])
        phases[phase]=dict(frames=len(frames),range=[frames[0],frames[-1]] if frames else [],
                camera=camera,
                models={model:summarize([r for r in region if r['model']==model])
                        for model in sorted({r['model'] for r in region})})
    report=dict(clock='CPU QPC only, no GPU or simulation timestamps',frequency=hz,
                delta='last minus first in microseconds, equal QPC is a tie',
                selection='valid actor timing + unique read/write, independent of clean or pose receipt',
                window='combat ms, [4000,9000) planned only',origin_ms=origin,views=len(views),
                camera=dict(counts),excluded=dict(excluded),joined_draws=len(taken),phases=phases)
    if target_camera:
        report['selection']='valid actor timing + target-camera write/read 9/10 + candidate receipt; native clean=0'
        report['target_camera']=dict(prior_nonmatches=8,order='write-read',
            write_to_read_us=summary([(v['readQpc']-v['writeQpc'])*1e6/hz
                for v in views.values() if v['candidateSameFrame']]))
    if timeline:report['timeline']=taken
    return report


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder',type=Path)
    parser.add_argument('--timeline',action='store_true')
    parser.add_argument('--target-camera',action='store_true',help='require AC TEST matched events 9/10 throughout')
    args=parser.parse_args()
    try:
        report=audit(args.folder,args.timeline,args.target_camera)
    except (OSError,ValueError,csv.Error,OverflowError,struct.error) as exc:
        print(json.dumps(dict(status='invalid',reason=str(exc))))
        return 2
    print(json.dumps(report,allow_nan=False,indent=2))
    return 0 if report['joined_draws'] else 1


if __name__=='__main__':
    sys.exit(main())
