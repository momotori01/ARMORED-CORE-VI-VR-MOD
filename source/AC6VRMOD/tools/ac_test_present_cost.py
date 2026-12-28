"""Offline accounting of AC TEST Present callback wall time. QPC marks are not GPU timestamps."""
import csv
import json
from math import ceil
from pathlib import Path
import argparse
from collections import Counter
import re
from statistics import median
import sys

points='entry deltaPoll deltaService clock previewBegin preview camera steam seat devices pulse displayBegin display hud'.split()
header='coreFrame ms published queued hz'.split()+[p+'Qpc' for p in points]
def require(ok,why):
    if not ok:raise ValueError(why)

def read(file):
    with file.open(encoding='ascii',newline='') as f:
        rows=csv.reader(f,delimiter='\t')
        require(next(rows,[])==header,'bad schema')
        data=[]
        for raw in rows:
            require(len(raw)==len(header) and all(x.isdecimal() and len(x)<=20 for x in raw),'bad record')
            r=dict(zip(header,map(int,raw)))
            require(r['entryQpc']>0 and r['clockQpc']>0 and r['hz']>0 and r['coreFrame']>0,'missing clock')
            marks=[r[p+'Qpc'] for p in points if r[p+'Qpc']]
            require(marks==sorted(marks),'reversed QPC')
            if data:
                prev=data[-1]
                require(r['hz']==prev['hz'] and r['coreFrame']>prev['coreFrame'] and
                        r['ms']>=prev['ms'] and r['entryQpc']>prev['entryQpc'],'out-of-order Present')
            data.append(r)
            require(len(data)<=1536,'row cap')
        require(data,'no frames')
        return data

def stats(samples):
    if not samples:return {}
    a=sorted(samples)
    return dict(n=len(a),medianMs=round(median(x for x,_ in a),4),p95Ms=round(a[ceil(len(a)*.95)-1][0],4),
                maxMs=round(a[-1][0],4),maxFrame=a[-1][1])

def analyze(data):
    hz=data[0]['hz']
    ms=lambda dt:dt*1000/hz
    by={}
    rows=[]
    details=[]
    joins=[]
    for i,r in enumerate(data):
        frame=r['coreFrame']
        row={k:r[k] for k in header[:4]}
        marks=[(p,r[p+'Qpc']) for p in points if r[p+'Qpc']]
        row['missing']=','.join(p for p in points if not r[p+'Qpc'])
        local={}
        for (a,v),(b,u) in zip(marks,marks[1:]):
            # If a stage was not visited retain the actual pair of endpoints.
            local[a+'->'+b]=ms(u-v)
        first,last=marks[0][1],marks[-1][1]
        row['markedSpanMs']=round(ms(last-first),5)
        if i+1<len(data):
            nxt=data[i+1]
            entry=nxt['entryQpc']
            if nxt['coreFrame']!=frame+1 or entry<last:
                joins.append(dict(frame=frame,reason='nonadjacent' if nxt['coreFrame']!=frame+1 else 'overlapping callbacks'))
            else:
                local[marks[-1][0]+'->nextEntry']=ms(entry-last)
                row['nextEntryMs']=round(ms(entry-first),5)
                row['nextTickMs']=nxt['ms']-r['ms']
                row['nextClockMs']=round(ms(nxt['clockQpc']-r['clockQpc']),5)
                row['nextPulseMs']=round(ms(nxt['pulseQpc']-r['pulseQpc']),5) if r['pulseQpc'] and nxt['pulseQpc'] else ''
                details.append(dict(frame=frame,ms=r['ms'],tickGap=row['nextTickMs'],clockGap=row['nextClockMs'],
                    afterClock=round(ms(last-r['clockQpc']),5),unobserved=round(ms(entry-last),5),
                    nextBeforeClock=round(ms(nxt['clockQpc']-entry),5),pulseGap=row['nextPulseMs']))
        for k,v in local.items():
            by.setdefault(k,[]).append((v,frame))
            row[k]=round(v,5)
        rows.append(row)
    focus={r['coreFrame'] for r in data if 4000<=r['ms']<7950}
    def report(s):
        return {k:stats([(ms,f) for ms,f in v if f in s]) for k,v in by.items() if any(f in s for ms,f in v)}
    def longest(d):
        return sorted(d,key=lambda x:x['clockGap'],reverse=True)[:5]
    def intervals(rows):
        return {k:stats([(row[k],row['coreFrame']) for row in rows if row.get(k,'')!=''])
                for k in ('nextEntryMs','nextTickMs','nextClockMs','nextPulseMs','markedSpanMs')}
    out=dict(intervals=intervals(rows),activeIntervals=intervals([r for r in rows if r['coreFrame'] in focus]),
        count=len(data),first=data[0]['coreFrame'],last=data[-1]['coreFrame'],limitReached=len(data)==1536,
        startMs=data[0]['ms'],endMs=data[-1]['ms'],hz=hz,invalidJoins=joins,stages={k:stats(v) for k,v in by.items()},
        activeStages=report(focus),missing={p:sum(not r[p+'Qpc'] for r in data) for p in points},
        longest=longest(details),activeLongest=longest([d for d in details if d['frame'] in focus]),
        over100Tick=[d for d in details if d['tickGap']>100],
        notes=['Wall-clock time between markers, not GPU or CPU execution time.',
               'Only adjacent frames with ordered timestamps are joined. Missing markers are not zero durations.',
               'afterClock + unobserved + nextBeforeClock = clockGap before rounding.',
               'pulse is a post-call mark, not the keyboard poll. No poll refusal timestamp is available.',
               'deltaPoll->deltaService includes archiving and logging, not isolated file I/O.',
               'hud->nextEntry includes work outside the marked callback, GPU waits and scheduling cannot be separated.'])
    return rows,out

def load(path):
    with path.open(encoding='ascii',newline='') as f:
        reader=csv.DictReader(f,delimiter='\t')
        require(reader.fieldnames and len(set(reader.fieldnames))==len(reader.fieldnames),'invalid header')
        for row in reader:
            require(None not in row and all(row.values()),'invalid table')
            yield {k:int(v) if v.isdecimal() else v for k,v in row.items()}
def frames(source):
    out={}
    for row in source:
        require(row['coreFrame'] not in out,'ambiguous frame key')
        out[row['coreFrame']]=row
    return out
def bridge(folder,cost):
    hz=cost[0]['hz']
    view=frames(load(folder/'view-timing.tsv'))
    access=frames(load(folder/'pose-access.tsv'))
    receipt=frames(load(folder/'pose-receipt.tsv'))
    model=frames(a for a in load(folder/'core-actor-timing.tsv') if a['model']==8070)
    output=[]
    for prev,cur in zip(cost,cost[1:]):
        n=cur['coreFrame']
        row={'frame':prev['coreFrame'],'elapsed':prev['ms'],'nextFrame':n}
        output.append(row)
        legacy='hudQpc' not in prev
        start='poseEnd' if legacy else 'hud'
        hud=prev[start+'Qpc']
        entry=cur['entryQpc']
        if n!=prev['coreFrame']+1 or not (0<hud<entry):
            row['missing']='nonadjacent Present'
            continue
        row['outerMs']=(entry-hud)*1000/hz
        if n not in view or n not in access or n not in receipt or n not in model:
            row['missing']='missing source'
            continue
        v,a,r,m=view[n],access[n],receipt[n],model[n]
        row['cameraOrder']=v['order']
        if not a['visits'] and not a['writeQpc']:
            row['missing']='access sample absent'
            continue
        if not all(isinstance(t,int) and t>0 for t in (v['writeQpc'],v['readQpc'],m['submitQpc'],m['b4BindQpc'],
                m['b5BindQpc'],r['seatQpc'],m['generation'],m['ticket'],m['submission'])):
            row['missing']='missing observation'
            continue
        if v['qpc']==entry and hz==v['frequency']==m['qpcFrequency']==r['frequency'] and \
           v['writeQpc']==a['writeQpc'] and m['submission']==r['seatSerial'] and \
           m['generation']==r['seatGeneration'] and m['valid']==1 and r['finalSeatMatch']==1:
            row['rootObserved']=int(bool(a['rootReadQpc']))
            row['submitMinusWriteUs']=round((m['submitQpc']-v['writeQpc'])*1e6/hz,3)
            row['seatMinusWriteUs']=round((r['seatQpc']-v['writeQpc'])*1e6/hz,3)
            row['seatMinusReadUs']=round((r['seatQpc']-v['readQpc'])*1e6/hz,3)
            if not a['rootReadQpc']:
                row['missing']='root read absent'
                continue
        if not (v['qpc']==entry and hz==v['frequency']==m['qpcFrequency']==r['frequency'] and
                v['writeQpc']==a['writeQpc'] and m['submission']==a['rootSubmit']==r['seatSerial'] and
                m['generation']==a['rootGeneration']==r['seatGeneration'] and m['ticket']==a['rootTicket'] and
                m['valid']==a['rootEqual']==r['finalSeatMatch']==1):
            row['missing']='identity mismatch'
            continue
        stamps=dict([(start,hud)],bind=min(m['b4BindQpc'],m['b5BindQpc']),submit=m['submitQpc'],
                    seat=r['seatQpc'],root=a['rootReadQpc'],write=a['writeQpc'],read=v['readQpc'],entry=entry)
        if list(stamps.values())!=sorted(stamps.values()):
            row['missing']='unexpected mark order'
            continue
        for (left,start),(right,end) in zip(stamps.items(),list(stamps.items())[1:]):
            row[left+'->'+right]=round((end-start)*1000/hz,5)
    return output


def bridge_stats(rows):
    fields=dict.fromkeys(k for row in rows for k in row if '->' in k)
    return dict(intervals=len(rows),complete=sum('missing' not in r for r in rows),
                excluded=dict(Counter(r['missing'] for r in rows if 'missing' in r)),
                stages={k:stats([(r[k],r['frame']) for r in rows if k in r]) for k in fields})


def legacy_profile(folder):
    """Older runs have no clock/pulse/hud QPC marks. Keep elapsed tick and entry QPC independent."""
    require(not (folder/'present-cost.tsv').exists(),'use Present data when available')
    view=frames(load(folder/'view-timing.tsv'))
    cameras=frames(load(folder/'manual-camera.tsv'))
    data=[]
    for n,c in cameras.items():
        if not 0<c['ms']<=10000:
            continue
        require(n in view and c['qpc']==view[n]['qpc'],'legacy camera mismatch')
        v=view[n]
        q,hz,end=c['qpc'],v['frequency'],v['poseEndQpc']
        require(hz>0 and 0<q<=end and (not data or (data[-1]['hz']==hz and
                data[-1]['ms']<=c['ms'] and data[-1]['coreFrame']<n and data[-1]['entryQpc']<q)),
                'inconsistent legacy timing')
        data.append(dict(coreFrame=n,ms=c['ms'],entryQpc=q,hz=hz,poseEndQpc=end))
    require(len(data)>1,'no legacy timing pairs')
    hz=data[0]['hz']
    rows=[]
    invalid=[]
    for i,r in enumerate(data):
        n=r['coreFrame']
        row=dict(coreFrame=n,ms=r['ms'],entryToPoseEndMs=round((r['poseEndQpc']-r['entryQpc'])*1000/hz,5))
        rows.append(row)
        if i+1==len(data):
            break
        nxt=data[i+1]
        if n+1!=nxt['coreFrame'] or r['poseEndQpc']>nxt['entryQpc']:
            invalid.append(dict(frame=n,reason='missing or overlapping interval'))
            continue
        row['nextEntryMs']=round((nxt['entryQpc']-r['entryQpc'])*1000/hz,5)
        row['nextTickMs']=nxt['ms']-r['ms']
        row['poseEndToNextEntryMs']=round((nxt['entryQpc']-r['poseEndQpc'])*1000/hz,5)
    def intervals(rows):
        return {k:stats([(r[k],r['coreFrame']) for r in rows if k in r])
                for k in ('nextEntryMs','nextTickMs','entryToPoseEndMs','poseEndToNextEntryMs')}
    out=dict(count=len(data),first=data[0]['coreFrame'],last=data[-1]['coreFrame'],hz=hz,
             startMs=data[0]['ms'],endMs=data[-1]['ms'],invalidJoins=invalid,intervals=intervals(rows),
             activeIntervals=intervals([r for r in rows if 4000<=r['ms']<7950]),
             over100Tick=[dict(frame=r['coreFrame'],ms=r['ms'],tickGap=r['nextTickMs'])
                          for r in rows if r.get('nextTickMs',0)>100],
             notes=['Only entry and poseEnd QPC marks available. No poll, archive, pulse or HUD duration.',
                    'The post-pose interval includes callback work and the gap before the next Present.'])
    return data,rows,out


def pulse_edges(text,data):
    pattern=r'Garage strafe qpc phase=(\d+) direction=(-?\d+) begin=(\d+) end=(\d+) neutral=(\d+) hz=(\d+)'
    edges=[]
    seen=set()
    for fields in re.findall(pattern,text):
        phase,direction,begin,end,neutral,hz=map(int,fields)
        require(phase in (1,2,3,4) and phase not in seen and direction in (-1,1) and hz==data[0]['hz']
                and 0<begin<=end and (not neutral or end<neutral),'invalid strafe timing')
        seen.add(phase)
        for name,q in zip(('first','last','neutral'),(begin,end,neutral)):
            edge=dict(phase=phase,direction=direction,mark=name,qpc=q)
            edges.append(edge)
            if not q:
                edge['missing']='unrecorded'
                continue
            pair=next(((a,b) for a,b in zip(data,data[1:]) if a['coreFrame']+1==b['coreFrame']
                and a['entryQpc']<=q<b['entryQpc'] and (a.get('hudQpc') or a.get('poseEndQpc') or 0)<=b['entryQpc']),None)
            if not pair:
                edge['missing']='outside adjacent entries'
                continue
            a,b=pair
            edge.update(frame=a['coreFrame'],beforeNextEntryMs=round((b['entryQpc']-q)*1000/hz,5))
            for p in ('clock','hud','poseEnd'):
                if a.get(p+'Qpc'):
                    edge[p+'OffsetMs']=round((q-a[p+'Qpc'])*1000/hz,5)
    return edges


def stale_boundary(text,data):
    """The refusal is logged later by the trial callback, never timed from log prefixes."""
    tag='Garage stale boundary '
    if tag not in text:
        return None
    matches=re.findall(tag+r'frame=(\d+) updated=(\d+) begin=(\d+) checked=(\d+) closed=(\d+) hz=(\d+)$',text,re.M)
    require(len(matches)==text.count(tag)==1 and
            text.count('Garage strafe denied reason=poll-stale check=poll')==1,'ambiguous poll boundary')
    frame,update,begin,checked,closed,hz=map(int,matches[0])
    require(frame and 0<update<=begin<=checked<=closed and hz==data[0]['hz'] and hz>0,'bad poll boundary')
    by=frames(data)
    a,b=by.get(frame),by.get(frame+1)
    if not a or not b or not all((a.get('devicesQpc'),a.get('pulseQpc'),b.get('pulseQpc'))):
        return dict(frame=frame,missing='incomplete Present pair')
    require(a['devicesQpc']<=update<=a['pulseQpc'] and closed<=b['pulseQpc'] and
            0<a['entryQpc']<b['entryQpc'],'poll/session mismatch')
    ms=lambda t:round(t*1000/hz,5)
    return dict(frame=frame,updatedQpc=update,beginQpc=begin,checkedQpc=checked,closedQpc=closed,
                untilPollMs=ms(begin-update),guardMs=ms(checked-begin),finalCheckMs=ms(closed-checked),
                stopToNextEntryMs=ms(b['entryQpc']-closed))


def previews(folder,data):
    """The preview ticket is a sampled GetTickCount64, not a completion QPC."""
    origin=list(load(folder/'menu-origin.tsv'))
    require(len(origin)==1,'ambiguous preview origin')
    start=origin[0]['clockMs']
    output=[]
    indexed=frames(data)
    for m in load(folder/'manual-frames.tsv'):
        frame=m['coreFrame']
        if frame>data[-1]['coreFrame']:
            break
        if frame not in indexed:
            continue
        source=indexed[frame]
        require(source['entryQpc']==m['qpc'] and frame-origin[0]['coreFrame']==m['frame'] and
                source['ms']==m['ms'] and m['clockMs']==start+m['ms']<=m['ticket'],'preview mismatch')
        pubs=[r for r in data if r['coreFrame']>=frame and r['ms']==m['ticket']-start and
              ('published' not in r or r['published']==m['image'])]
        row=dict(image=m['image'],queuedFrame=frame,ticketMs=m['ticket']-start,
                 candidates=[r['coreFrame'] for r in pubs])
        if len(pubs)==1 and pubs[0].get('previewBeginQpc') and pubs[0].get('previewQpc'):
            pub=pubs[0]
            row['previewTickMs']=round((pub['previewQpc']-pub['previewBeginQpc'])*1000/pub['hz'],5)
        output.append(row)
    return output


def profile(folder,legacy=False,correlate=False):
    require(folder.is_dir() and not (folder/'present-cost.partial').exists(),'missing or unfinished session')
    if legacy:
        data,rows,out=legacy_profile(folder)
    else:
        data=read(folder/'present-cost.tsv')
        rows,out=analyze(data)
    require(len(rows)>=2,'need consecutive samples')
    out.update(schema=1,session=folder.name,mode='legacy' if legacy else 'present')
    if (folder/'manual-frames.tsv').exists() and (folder/'menu-origin.tsv').exists():
        out['previews']=previews(folder,data)
        out['notes'].append('Ticket time identifies possible publication frames. Preview tick includes other work.')
    joins=[]
    if correlate:
        joins=bridge(folder,data)
        out['bridge']=bridge_stats(joins)
        out['activeBridge']=bridge_stats([r for r in joins if 4000<=r['elapsed']<7950])
        out['notes'].append('8070 joins use observed generation, ticket and submission. No actor or camera certification.')
    for log in ('AC6VR.log','boot.log'):
        path=folder/log
        if not path.exists():
            continue
        text=path.read_text(encoding='utf-8',errors='replace')
        if log=='boot.log':
            out['pulseEdges']=pulse_edges(text,data)
            out['pollStaleLogged']='Garage strafe denied reason=poll-stale' in text
            out['staleBoundary']=stale_boundary(text,data)
            if out['staleBoundary'] and 'missing' not in out['staleBoundary']:
                out['notes'].append('untilPollMs starts after the accepted update. It includes any wait to acquire the poll guard. guardMs includes focus, idle and controller checks. QPC spans do not replace the 100 ms elapsed-tick test.')
            continue
        sessions=re.findall(r'AC TEST directory created: (\S+)',text)
        require(sessions==[folder.name],'log/session mismatch')
        samples=re.findall(r'AC TEST seat HUD sample core=(\d+) elapsed=(\d+) source=\d+ qpc=(\d+) accepted=1',text)
        for f,t,q in samples:
            if int(t)<=10000:
                require(any((r['coreFrame'],r['ms'],r['entryQpc'])==(int(f),int(t),int(q)) for r in data),
                        'HUD timing mismatch')
        out['hudSamples']=[dict(frame=int(f),ms=int(t),entryQpc=int(q)) for f,t,q in samples]
        out['hudResults']=re.findall(r'AC TEST (white distance|HUD group|HUD distance) core=(\d+)',text)
    return rows,joins,out


def write_table(path,rows):
    with path.open('x',encoding='utf-8',newline='') as f:
        w=csv.DictWriter(f,dict.fromkeys(k for row in rows for k in row),delimiter='\t')
        w.writeheader()
        w.writerows(rows)


def main(args=None):
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder',type=Path,help='completed AC TEST directory')
    parser.add_argument('--legacy',action='store_true',help='use camera and view timing for recordings predating Present instrumentation')
    parser.add_argument('--bridge',action='store_true',help='join view / pose / actor samples by frame and identity')
    parser.add_argument('--out',type=Path,help='new report directory outside the recording, never overwritten')
    options=parser.parse_args(args)
    try:
        rows,joins,out=profile(options.folder,options.legacy,options.bridge)
        if options.out:
            require(not options.out.resolve().is_relative_to(options.folder.resolve()),'output inside recording')
            options.out.mkdir(parents=True)
            write_table(options.out/'intervals.tsv',rows)
            if joins:
                write_table(options.out/'bridge.tsv',joins)
            (options.out/'summary.json').write_text(json.dumps(out,indent=2),encoding='utf-8')
        print(json.dumps(out))
        return 0
    except (OSError,ValueError,TypeError,KeyError,csv.Error) as error:
        print(json.dumps(dict(error=str(error))),file=sys.stderr)
        return 1


if __name__=='__main__':
    sys.exit(main())
