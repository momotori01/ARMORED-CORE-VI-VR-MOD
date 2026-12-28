"""Replay a completed AC TEST capture even if camera control stopped early.

No game access. Uses only this session's clocks, paired draws and seat samples.
--static-control compares the previous stationary capture using the same path.
"""
import sys,re,json,csv,math,struct
from pathlib import Path
from collections import Counter,defaultdict
from statistics import median
from argparse import ArgumentParser
HERE=Path(__file__).resolve().parent
sys.path.insert(0,str(HERE))
import ac_test_timing_join as j
from ac_test_actor_branches import require

SEAT=re.compile(r'AC TEST (moving|static) seat frame=(\d+) elapsed=(\d+) from=(\d+) next=([01]) readAtSeat=([01])$')
STRAFE=re.compile(r'AC TEST strafe trial elapsed=(\d+) consumed=(-?\d+) pads=(-?\d+) eligible=(\d) valid=(\d) spawn=(\d)$')
HUD=struct.Struct('<8s7Iqq13f')
HUD_LOG=(
    ('requested',r'requested armMs=(\d+)'),
    ('armed',r'armed core=(\d+) elapsed=(\d+) qualified=(\d+)'),
    ('sample',r'sample core=(\d+) elapsed=(\d+) source=(\d+) qpc=(\d+) accepted=([01])'))

def hud_events(text):
    records={}
    for name,pattern in HUD_LOG:
        lines=[line for line in text.splitlines() if 'AC TEST seat HUD '+name+' ' in line]
        if not lines: continue
        if name=='requested' and len(lines)==1 and lines[0].endswith('AC TEST seat HUD requested trigger=first-turn yawDeg=5'):
            records[name]=(None,)
            continue
        m=re.search(r'AC TEST seat HUD '+pattern+'$',lines[0])
        require(len(lines)==1 and m,'ambiguous seat HUD '+name)
        records[name]=tuple(map(int,m.groups()))
    return records

def hud_join(records,frame,qpc,cameras,entries,events):
    if not records:
        return dict(status='ordinary_capture',synchronized_seat=False,frame=frame,qpc=qpc)
    require(set(records)=={'requested','armed','sample'},'seat HUD log incomplete')
    target,=records['requested']
    arm,when,qualify=records['armed']
    k,ms,src,stamp,accepted=records['sample']
    require(accepted==1 and k==frame and stamp==qpc and k==arm+1 and src==arm and
            0<qualify<arm and qualify in cameras and
            (4000<=when<=8899 if target is None else 4000<=target<=8899 and target<=when<=target+100)
            and when<=ms<=when+100 and ms<9000,'seat HUD arm/sample mismatch')
    require(k in cameras and arm in cameras and cameras[k]['qpc']==qpc and
            cameras[k]['ms']==ms and cameras[arm]['ms']==when,'seat HUD camera clock mismatch')
    for f in (arm,k):
        require(f in entries and f in events and events[f]['arm'] and events[f]['read'] and
                entries[f]['source']==f-1 and entries[f]['qpc']==cameras[f]['qpc'] and
                entries[f]['ms']==cameras[f]['ms'],'seat HUD lacks verified command pair')
    return dict(status='seat_capture',synchronized_seat=True,frame=k,qpc=qpc,arm_ms=target,
                armed_frame=arm,armed_elapsed_ms=when,qualified_frame=qualify,
                sample_elapsed_ms=ms,seat_source=src,seat_source_qpc=cameras[src]['qpc'],
                matched=entries[k])

def distance_join(audit,meta,cameras,entries,events):
    require(audit['verified'] and audit.get('mode')=='distance',
            'distance HUD not verified: '+str(audit['errors']))
    clocks=audit['distance_clocks']
    sample=clocks['sample']
    paired=indexed(entries,'frame')
    result=hud_join(meta,sample['frame'],sample['qpc'],cameras,paired,events)
    require(result['synchronized_seat'],'distance HUD lacks seat command')
    for pair in (sample,clocks['witness']):
        k,src=pair['frame'],pair['source']
        require(k in paired and src in paired and src==k-1 and
                paired[k]['source']==src and paired[k]['qpc']==pair['qpc'] and
                paired[k]['sourceQpc']==paired[src]['qpc']==pair['source_qpc'] and
                paired[k]['ms']==pair['ms'] and paired[src]['ms']==pair['source_ms'],
                'distance HUD lacks verified readback pair')
    result.update(mode='distance',distance_clocks=clocks,probe_changes=audit['distance']['changes'],
                  exclusive=False,removed_from_hud=False)
    return result

def hud_timing(folder,text,cameras,manual,entries,events,hz):
    # This is a clock/pose join, not a classifier of pixels, draw tags or targets.
    import ac_test_reticle_layer as layer
    import ac_test_seat_hud as seat_hud
    meta=hud_events(text)
    if meta.get('requested')==(None,):
        require(not seat_hud.distance_mode(text,{}),'unexpected turn distance')
        seat_hud.seat_join(folder,seat_hud.timeline(text))
    if seat_hud.distance_mode(text,{'distance.ac6probe'} if (folder/'distance.ac6probe').exists() else set()):
        evidence=seat_hud.audit(folder)
        with (folder/'display.ac6hud').open('rb') as f:
            require(HUD.unpack(f.read(HUD.size))[9]==hz,'distance HUD frequency mismatch')
        return distance_join(evidence,meta,cameras,entries,events)
    path=folder/'reticle.ac6layer'
    if not path.exists():
        return dict(status='no_layer',synchronized_seat=False,records=meta)
    with path.open('rb') as f:
        sample=layer.decode(f.read(layer.HEADER.size+layer.LIMIT*layer.PIXEL.size+1))
    layer.check_log(text,sample)
    with (folder/'display.ac6hud').open('rb') as f:
        header=f.read(HUD.size)
        require(len(header)==HUD.size,'short HUD header')
        magic,w,h,fmt,k,present,reads,writes,qpc,freq,*basis=HUD.unpack(header)
    require((magic,w,h,fmt,k,present,reads,writes,qpc,freq)==
            (b'AC6DSP01',sample.width,sample.height,28,sample.frame,61,1,1,sample.qpc,hz),
            'layer and HUD clocks disagree')
    fields='rx ry rz ux uy uz fx fy fz px py pz verticalRad'.split()
    require(k in manual and manual[k]['valid']=='1' and int(manual[k]['qpc'])==qpc and
            all(math.isclose(float(manual[k][key]),actual,abs_tol=1e-6,rel_tol=1e-6)
                for key,actual in zip(fields,basis)),'layer camera mismatch')
    joined=hud_join(meta,k,qpc,cameras,indexed(entries,'frame'),events)
    joined.update(pixels=len(sample.pixels),additive=sample.additive,removed_from_hud=False)
    return joined

def table(path):
    with path.open(encoding='ascii',newline='') as f:
        for r in csv.DictReader(f,delimiter='\t',strict=True):
            require(None not in r and None not in r.values(),'partial row '+path.name)
            yield r

def indexed(rows,field):
    result={}
    for r in rows:
        k=int(r[field])
        require(k not in result,'reused '+field)
        result[k]=r
    return result

def pose(r):
    p=tuple(tuple(float(r[a+d]) for d in 'xyz') for a in 'pruf')
    require(all(math.isfinite(x) for v in p for x in v),'invalid pose')
    return p

def stats(values):
    v=sorted(values)
    if not v:return {}
    return dict(n=len(v),min=round(v[0],6),median=round(median(v),6),
                p95=round(v[round((len(v)-1)*.95)],6),max=round(v[-1],6))

def logs(text,moving):
    events={}; pulses=[]
    for line in text.splitlines():
        if 'AC TEST moving seat frame=' in line or 'AC TEST static seat frame=' in line:
            m=SEAT.search(line.rstrip())
            require(m and (m[1]=='moving')==moving,'mixed or malformed seat events')
            k,ms,src,arm,read=map(int,m.groups()[1:])
            require(k not in events and (not events or k>next(reversed(events))),'seat log order')
            events[k]=dict(ms=ms,src=src,arm=arm,read=read)
        if 'AC TEST strafe trial elapsed=' in line:
            m=STRAFE.search(line.rstrip())
            require(m,'malformed strafe event')
            ms,mask,pads,eligible,valid,spawn=map(int,m.groups())
            require(mask in (-1,0,1,3,7,15) and (not pulses or ms>=pulses[-1]['ms']),'strafe log order')
            pulses.append(dict(ms=ms,mask=mask,pads=pads,eligible=eligible,valid=valid,spawn=spawn))
    return events,pulses

def allowed(v,prev):
    # src/camera.cpp: matched iff cam && cam==last. Never promote this
    # optional profile to clean; an unmatched write may also have a null cam.
    return bool(prev and v['candidateSameFrame'] and v['intervalValid'] and v['flatValid']
        and v['coreFrame']==prev['coreFrame']+1 and v['intervalId']==prev['intervalId']+1
        and not v['switches'] and v['reads']==v['writes']==1
        and prev['poseEndQpc']<v['writeQpc']<v['readQpc']<v['qpc']
        and ((v['clean'] and v['order']=='write-read' and (v['writeOrder'],v['readOrder'])==(1,2))
          or (not v['clean'] and v['order']=='ambiguous' and v['unmatchedWrites']==8
              and (v['writeOrder'],v['readOrder'])==(9,10))))

def reason(k,e,events,cameras,views,seats,actors):
    src=e['src']
    if k not in cameras or cameras[k]['ms']!=e['ms']:return 'event clock'
    if src!=k-1 or not events.get(src,{}).get('arm'):return 'source not armed immediately before'
    if not (4000<=events[src]['ms']<9000 and 0<=e['ms']-events[src]['ms']<=100):return 'command window'
    if not (views.get(src,{}).get('ok') and views.get(k,{}).get('ok')):return 'missing target camera interval'
    if src not in seats or not e['read']:return 'missing or rejected seat'
    for i in (src,k):
        if set(actors.get(i,{}))!={'8070','1010'}:return 'incomplete paired actor timings'
    if any((actors[src][m]['generation'],actors[src][m]['ticket'])!=(actors[k][m]['generation'],actors[k][m]['ticket'])
           for m in actors[src]):return 'actor generation or ticket changed'
    return None

def compare(source,observed):
    return math.dist(source[0],observed[0]),max(math.dist(a,b) for a,b in zip(source[1:],observed[1:]))

def ground(p):
    x,y,z=p[0]
    return (abs(x)<75 and abs(y-7.260576)<.035 and abs(z-.323)<1
            and math.dist(p[2],(0,1,0))<.01 and all(abs(math.hypot(*v)-1)<.002 for v in p[1:])
            and all(abs(sum(a*b for a,b in zip(p[i],p[k])))<.002 for i,k in [(1,2),(1,3),(2,3)]))

def stamps(folder):
    files=(*j.FILES,'manual-window.tsv','AC6VR.log','seat-probe.tsv','display.ac6hud','reticle.ac6layer',
           'distance.ac6probe',*(p.name for p in folder.glob('hud-*.tsv')))
    return {name:(s.st_size,s.st_mtime_ns,s.st_ino) for name in files
            if (folder/name).exists() for s in [(folder/name).stat()]}

def runs(keys):
    out=[]
    for k in sorted(keys):
        if out and out[-1][1]+1==k:out[-1][1]=k
        else:out.append([k,k])
    return out

def analyze(folder,moving=True):
    # The normal audit validates each row, including samples discarded by the
    # native clean filter. Its selection is intentionally NOT relaxed globally.
    start=stamps(folder)
    standard=j.audit(folder)
    hz=standard['frequency']
    require(standard['origin_ms']==0 and 'manual-window.tsv' in start,'not OPERATION clock')
    cameras=j.cameras(folder/'manual-camera.tsv')
    manual=indexed(table(folder/'manual-camera.tsv'),'coreFrame')
    text=(folder/'AC6VR.log').read_text(encoding='utf8',errors='replace')
    events,pulses=logs(text,moving)
    views={}; prev=None
    for r in j.read(folder/'view-timing.tsv',j.VIEW):
        v=j.numbers(r,j.VIEW[:23]+j.VIEW[24:]);v['order']=r['order']
        k=v['coreFrame'];j.check_view(v,cameras[k])
        v['ok']=allowed(v,prev)
        views[k]=prev=v
    seats={}
    for k,p in indexed(table(folder/'seat-probe.tsv'),'frame').items():
        if p['valid']!='1' or k not in cameras or p['model']!='8070':continue
        if (p['ownerKnown']!='0' or p['xrTime']!='0' or float(p['unitsPerMetre'])!=1 or
            int(p['qpc'])!=cameras[k]['qpc'] or int(p['refFrame'])!=k-1 or
            int(p['refQpc'])!=cameras.get(k-1,{}).get('qpc')):continue
        seats[k]=pose(p)
    actors=defaultdict(dict)
    for r in j.read(folder/'core-actor-timing.tsv',j.ACTOR):
        k=int(r['coreFrame']); model=r['model'];v=views[k]
        if r['paired']!=r['valid'] or r['valid']!='1' or not v['ok']:continue
        a=j.numbers(r,j.ACTOR[:2]+j.ACTOR[4:])
        if v['beginQpc']>min(a['b4BindQpc'],a['b5BindQpc']) or a['submitQpc']>v['poseEndQpc']:continue
        require(model not in actors[k],'ambiguous model')
        actors[k][model]=a
    entries=[]; rejected={}; used=set()
    for k,e in events.items():
        if not e['src']:continue
        src=e['src'];used.add(src)
        why=reason(k,e,events,cameras,views,seats,actors)
        if why:
            rejected[k]=why
            continue
        observed=pose(manual[k])
        dx,axes=compare(seats[src],observed)
        if (dx>.0001 or axes>.0001 or not ground(observed) or not ground(seats[src]) or
                abs(float(manual[k]['verticalRad'])-.7853982)>=.001):
            rejected[k]='readback differs from issued pose'
            continue
        stamp=views[k]['writeQpc']
        ms=lambda point:(stamp-point)*1000/hz
        item=dict(frame=k,ms=e['ms'],source=src,qpc=cameras[k]['qpc'],sourceQpc=cameras[src]['qpc'],
                  writeQpc=stamp,readQpc=views[k]['readQpc'],sourcePoseEndQpc=views[src]['poseEndQpc'],
                  px=observed[0][0],py=observed[0][1],pz=observed[0][2],
                  positionErrorMm=dx*1000,axisError=axes,poseReceiptToWriteMs=ms(views[src]['poseEndQpc']),
                  writeToReadUs=-1000*ms(views[k]['readQpc']))
        if k in seats:
            shift,turn=compare(seats[k],observed)
            item.update(currentPositionDeltaM=shift,currentAxisDelta=turn,nowX=seats[k][0][0])
        for model in ('8070','1010'):
            for key in ('b4End','b5End','submit'):
                item[f'{model}_{key}_sourceMs']=ms(actors[src][model][key+'Qpc'])
                item[f'{model}_{key}_sameMs']=ms(actors[k][model][key+'Qpc'])
        entries.append(item)
    armed=[k for k,e in events.items() if e['arm']]
    write=[k for k,e in events.items() if e['src']]
    unconsumed=sorted(set(armed)-used)
    details=[]
    for k in unconsumed:
        details.append(dict(frame=k,ms=events[k]['ms'],next_ms=cameras.get(k+1,{}).get('ms'),
                            next_camera_y=cameras.get(k+1,{}).get('position',[None,None])[1]))
    stats_by_field={key:stats(item[key] for item in entries if key in item)
                    for key in sorted({key for item in entries for key in item if not key.lower().endswith('qpc')}-{'frame','ms','source'})}
    pairs={k for k in actors if len(actors[k])==2}
    ranges={}
    for lo,hi in [(4000,5000),(5000,5600),(5600,6500),(6500,6800),(6800,7400),(7400,7950),(7950,9000)]:
        keys=[k for k,c in cameras.items() if lo<=c['ms']<hi]
        ranges[str(lo)]=dict(endMs=hi,observations=len(keys),paired=len(set(keys)&pairs),
            verified=sum(lo<=e['ms']<hi for e in entries),
            seatX=stats(seats[k][0][0] for k in keys if k in seats))
    after=manual.get(max(write)+1) if write else None
    restored=bool(after and after['valid']=='1' and abs(float(after['py'])-12.8)<.15 and
                  abs(float(after['pz'])-27.173)<1 and abs(float(after['verticalRad'])-.7853982)<.001 and
                  math.dist(pose(after)[3],(0,-.0174524,-.999848))<.01)
    report=dict(session=folder.name,moving=moving,frequency=hz,owner_known=False,live_publish=False,
        next_camera_native_profile=restored,
        clock='CPU QPC, positive deltas precede matched write unless writeToReadUs',
        original=standard['camera'],target_intervals=sum(v['ok'] for v in views.values()),
        paired_intervals=len(pairs),seat_samples=len(seats),armed=len(armed),writes=len(write),
        verified=len(entries),verified_runs=runs(e['frame'] for e in entries),rejected=rejected,
        arms_without_logged_write=details,seat_event_end=events[max(events)] if events else None,
        camera_end_ms=cameras[max(cameras)]['ms'],pulse_transitions=pulses,
        stats=stats_by_field,windows=ranges)
    try:
        report['hud']=hud_timing(folder,text,cameras,manual,entries,events,hz)
    except (OSError,ValueError,KeyError,struct.error) as exc:
        report['hud']=dict(status='rejected',synchronized_seat=False,reason=str(exc))
    require(start==stamps(folder),'recording changed during analysis')
    return report,entries

def startup_failure(folder):
    err=folder/'auto-ac-test-error.json'
    if not err.exists() or any((folder/name).exists() for name in (*j.FILES,'manual-window.tsv','seat-probe.tsv')):
        return None
    d=json.loads(err.read_text(encoding='utf-8-sig'))
    require(folder.name.endswith('-'+str(d['pid'])),'wrong launch error')
    return dict(session=folder.name,status='stopped_before_combat',reason=d['reason'],
                latest_image=d.get('latest_image'),requests_used=d.get('requests_used'),
                clock_available=False)


def main():
    parser=ArgumentParser(description=__doc__)
    parser.add_argument('folder',type=Path)
    parser.add_argument('--static-control',action='store_true')
    parser.add_argument('--timeline',action='store_true',help='include per-frame evidence')
    parser.add_argument('--require-seat-hud',action='store_true',
                        help='fail without exact seat, HUD and reticle layer or distance probe clocks')
    args=parser.parse_args()
    try:
        failure=startup_failure(args.folder)
        if failure:
            print(json.dumps(failure))
            return 1
        report,entries=analyze(args.folder,not args.static_control)
        if args.timeline:
            report['timeline']=entries
        report['status']='seat_observations' if entries else 'no_confirmed_seat'
        print(json.dumps(report,allow_nan=False))
        if not entries or (args.require_seat_hud and not report['hud']['synchronized_seat']):
            return 1
        return 0
    except (OSError,ValueError,KeyError,TypeError,csv.Error,struct.error,OverflowError) as exc:
        print(json.dumps(dict(status='invalid',reason=str(exc))))
        return 2

if __name__=='__main__':
    sys.exit(main())
