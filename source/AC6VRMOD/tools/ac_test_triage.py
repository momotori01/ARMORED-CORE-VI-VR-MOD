"""Read only closed AC TEST archives. Return diagnostic queues, not authorization."""
import argparse
from collections import Counter
import csv
import json
from pathlib import Path
import re
import struct
import sys

sys.path.insert(0,str(Path(__file__).resolve().parent))
import auto_ac_test as route
import ac_test_depth_partial as partial
import ac_test_moving_seat as moving
import ac_test_seat_hud as hud
import ac_test_training_identity as identity
from ac_test_actor_branches import require

ERRORS=(ValueError,OSError,KeyError,TypeError,IndexError,OverflowError,StopIteration,csv.Error,
        struct.error,identity.draws.Pending)


def stamp(folder):
    result={}
    for f in folder.iterdir():
        if f.suffix.lower() not in ('.tsv','.csv','.txt','.json','.log','.ac6probe','.ac6hud','.ac6layer','.partial'):
            continue
        require(f.is_file() and f.absolute()==f.resolve(),'linked or invalid '+f.name)
        s=f.stat()
        require(s.st_size<=128<<20,'oversized '+f.name)
        result[f.name]=(s.st_size,s.st_mtime_ns,s.st_ino)
    return result


def entry(folder,archive,text):
    failure=archive.get('failure',{})
    n=failure.get('latest_image')
    reason=failure.get('reason','no accepted recording')
    stage=None
    if type(n) is int and 1<=n<=80 and n==archive['inspected']:
        t=route.ticket(folder,n,True)
        require(re.findall(rf'Inspection {n} ready frame=(\d+)\b',text)==[str(t.frame)],
                'inconsistent final ticket')
        stage=t.stage
    stop=archive.get('inspection_stop')
    if stop:
        return dict(code=stop['reason'],stage=stage,launcher_reason=reason,**stop)
    if stage=='TRAINER_DONE':
        code='trainer-unconfirmed'
    elif stage=='LOCKED':
        code='arena-entry'
    elif stage and stage.startswith('TRAINER_'):
        code='trainer-menu'
    else:
        code='launch-or-menu'
    return dict(code=code,image=n,stage=stage,reason=reason)


def spawn(folder):
    # The first co-draw is enough to locate a hole, never enough to identify
    # either actor. Leave the full identity scan and all its gates intact.
    d=identity.draws
    known,garage,player,trainer=identity.generations(
        list(d.table(folder/'core-copy.csv')),list(d.table(folder/'core-bounds.csv')))
    last=solo=None
    with (folder/'core-draw.csv').open('rb') as stream:
        for sample in d.samples(stream,closed=True):
            n,frame,ms=sample.stamp
            require(0<n<=600 and frame>0 and ms>=0 and
                    (not last or (frame>last[0] and ms>=last[1])),'invalid draw chronology')
            last=frame,ms
            seen,_=identity.sparse(sample,known)
            if not seen or seen=={8070:garage}:continue
            if seen=={8070:player}:
                solo=last
                continue
            require(seen=={8070:player,1010:trainer},'unexpected first pair')
            upload=known[trainer][1]
            if not solo:return dict(code='solo-missing',pair=frame,upload=upload)
            gap=ms-solo[1]
            return dict(code='adjacent-samples' if solo[0]>upload and 0<gap<=1000 else 'spawn-gap',
                        solo=solo[0],pair=frame,upload=upload,gap_ms=gap)
    return dict(code='pair-missing')


def native_spawn(folder):
    """Check draw continuity independently of HUD delivery. Never certify identity."""
    d,b=identity.draws,identity.branches
    accepted=identity.session(folder)
    known,garage,player,trainer=identity.generations(
        list(d.table(folder/'core-copy.csv')),list(d.table(folder/'core-bounds.csv')))
    origin,start,end,cameras,_=d.timeline(folder,'combat')
    require(accepted<=origin and end-start==30000,'unexpected native window')
    camera={origin+k:t-start for k,(t,_) in cameras.items()}
    frames,before,after=identity.scan(folder,known,garage,player,trainer,camera)
    require(before<after<=accepted,'first paired sample after acceptance')
    with (folder/'core-draw.csv').open('rb') as stream:
        ms={s.stamp[1]:s.stamp[2] for s in d.samples(stream,closed=True)}
    offsets=[ms[k]-camera[k] for k in frames if k in camera]
    resting={}
    references=identity.hypotheses(folder,frames,diagnostics=resting)
    dense=b.audit(folder)
    require(dense['paired_complete_frames']==dense['actor_frames']>0,'incomplete actor coverage')
    tickets={'8070':(player,2),'1010':(trainer,3)}
    actors=b.groups(folder/'core-actors.tsv',b.ACTORS)
    slots=b.groups(folder/'core-actors-b5.tsv',b.BRANCHES)
    counts,conflicts,overlap=Counter(),[],0
    for n,((k,rows),(g,bones)) in enumerate(zip(actors,slots,strict=True),1):
        require(k==g and k in camera and k>=accepted and int(rows[0]['sample'])==n,'wrong sample')
        if k in frames:
            require({(r['model'],r['lod']):int(r['main']) for r in rows}==frames[k][2],
                    'different pass counts')
        state=identity.pair(rows,bones,tickets,references.get(k))
        overlap+=k in references
        counts[state]+=1
        if state=='rejected':conflicts.append(k)
    require(overlap>=2 and sum(counts.values())==dense['actor_frames'],'insufficient overlap')
    return dict(code='adjacent-samples',solo=before,pair=after,upload=known[trainer][1],
                solo_ms=ms[before],pair_ms=ms[after],gap_ms=ms[after]-ms[before],
                draw_clock_offset_ms=[min(offsets),max(offsets)],overlap=overlap,
                garage=garage,generations=tickets,resting=resting,selector_counts=dict(counts),
                conflicts=conflicts,paired_draws=dense['paired_complete_frames'],owner_known=False)


def seat(folder,text):
    events,_=moving.logs(text,True)
    if not events:return dict(code='no-seat-events')
    frame=max(events)
    last=events[frame]
    result=dict(frame=frame,elapsed_ms=last['ms'],last_armed=bool(last['arm']),
                writes=sum(bool(e['src']) for e in events.values()))
    if not result['writes']:return dict(result,code='seat-not-applied')
    identity.moving_events(text)
    if last['ms']>=9000:return dict(result,code='seat-boundary')
    if last['arm']:
        # The final armed command often expires normally just before 9 s.
        # The log alone never proves camera continuity or a successful run.
        return dict(result,code='armed-at-boundary' if last['ms']>=8900 else 'seat-log-ended')
    result['code']='seat-stopped'
    if not (folder/'depth-b4.tsv').is_file():return result
    try:
        prefix=partial.audit(folder)
        end=prefix['last']
        require(not prefix['live_permitted'] and not prefix['full_run'] and
                end['frame']==frame and prefix['writes']==result['writes'],'mismatched prefix')
        result.update(prefix_checks=end['failed'],delta_deg=end['delta_deg'],
                      forward_chord=end['forward_chord'],chord_limit=end['chord_limit'])
        if 'forward' in end['failed']:result['code']='seat-forward-change'
    except ERRORS as error:
        result['prefix_error']=str(error)
    return result


def hud_status(text,files):
    status=hud.reason(text,files)
    # Gauge-only studies use the same dual sample but request no reticle.
    # Report presence of evidence, not successful validation of its contents.
    modes=[tag for key,tag in (('text candidates','candidate'),('bands','span'))
           if 'AC TEST gauge '+key+' requested, values unknown' in text]
    if not modes or status not in ('files-present','layer-not-published'):return status
    if len(modes)!=1 or status=='files-present' or re.search(
            r'AC TEST (?:HUD group|reticle layer|layer blend) ',text):
        return 'mixed-hud-modes'
    sample=re.findall(r'AC TEST seat HUD sample core=(\d+) .*?qpc=(\d+) accepted=1\b',text)
    if len(sample)!=1:return 'gauge-sample-unresolved'
    core,qpc=sample[0]
    marker=f'AC TEST gauge {modes[0]} core={core} qpc={qpc} '
    return 'gauge-records-present' if marker in text else 'gauge-records-missing'


def report(folder):
    folder=Path(folder).absolute()
    require(folder.is_dir() and folder==folder.resolve() and folder.parent==route.ADDONS.resolve(),
            'use a local archived recording')
    start=stamp(folder)
    archive=route.diagnose(folder)
    summary=archive.get('checks',{})
    require(summary.get('launcher_exited') is True and summary.get('session')==folder.name and
            'AC6VR.log' in summary.get('logs',[]),'missing final archive summary')
    text=(folder/'AC6VR.log').read_text(encoding='utf8',errors='replace')
    tasks=[]
    def add(team,reason,tool):
        tasks.append(dict(team=team,reason=reason,check=tool))
    result=dict(session=folder.name,accepted=archive['accepted'],recorded=archive['recorded'],
                closed=archive['closed'],tasks=tasks,diagnostic_only=True,owner_known=False,
                live_publish=False,eligible_for_projection=False)
    if not all(summary.get(k) is True for k in ('settings_and_ordinary_saves_verified','dedicated_files_verified')):
        add('archive','settings-or-save-check','auto_ac_test.py --diagnose')
    if not archive['closed'] or archive.get('failure') and archive['accepted']:
        add('archive',archive.get('failure',{}).get('reason','inspection-not-closed'),'auto_ac_test.py --diagnose')
    if not archive['accepted']:
        result['entry']=info=entry(folder,archive,text)
        span=(info['code']=='trainer-unconfirmed' and 'AC TEST seat HUD requested ' in text
              and info['reason'] in ('trainer target timeout','unconfirmed trainer landing',
                                      'TRAINER_DONE: expected target_candidate, got unknown'))
        add('route',info['code'],'ac_test_view_span.py' if span else 'auto_ac_test.py --diagnose')
    status=hud_status(text,start)
    result['hud']=dict(status=status,distance_mode=hud.distance_mode(text,start))
    if status=='invalid-option-or-mode' or (archive['accepted'] and status not in (
            'no-seat-request','files-present','gauge-records-present')):
        add('hud',status,'ac_test_gauge_status.py' if status.startswith('gauge-') else 'ac_test_seat_hud.py')
    if archive['accepted'] and not archive['recorded']:
        add('archive','recording-not-confirmed','auto_ac_test.py --diagnose')
    native=archive['accepted'] and 'AC TEST native strafe observe-only ' in text
    if native:
        # A native-camera trial requests no seat writes. Absence of a moving
        # seat log is expected only when the isolated trial header is valid.
        import ac_test_native_strafe as trial_mode
        try:
            trial_mode.mode(text)
        except ERRORS as e:
            add('archive','mixed-or-invalid-native-mode','ac_test_native_strafe.py')
            result['seat']=dict(code='unresolved',detail=str(e))
        else:
            result['seat']=dict(code='native-observe-only',seat_writes_verified=False)
            try:
                result['spawn']=s=native_spawn(folder)
                if not s['resting']['resting_match']:
                    add('identity','resting-unconfirmed','ac_test_actor_branches.py')
                if s['conflicts'] or s['selector_counts'].get('same_references',0)<2:
                    add('pose','selector-conflict-or-insufficient','ac_test_actor_branches.py')
            except ERRORS as e:
                result['spawn']=dict(code='unresolved',detail=str(e))
                try:
                    first=spawn(folder)
                    if first['code']!='adjacent-samples':
                        result['spawn'].update(first)
                except ERRORS:
                    pass
                add('identity',result['spawn']['code'],'ac_test_actors.py --frames')
    elif archive['accepted'] and ('AC TEST moving seat frame=' in text or 'strafe' in archive):
        for name,fn in (('spawn',lambda:spawn(folder)),('seat',lambda:seat(folder,text))):
            try:result[name]=fn()
            except ERRORS as e:result[name]=dict(code='unresolved',detail=str(e))
        code=result['spawn']['code']
        if code!='adjacent-samples':
            add('identity',code,'ac_test_training_identity.py --moving-seat')
        code=result['seat']['code']
        if code not in ('seat-boundary','armed-at-boundary'):
            depth=code in ('seat-forward-change','seat-stopped') and 'depth-b4.tsv' in start
            add('pose' if code=='seat-forward-change' else 'seat',code,
                'ac_test_depth_partial.py' if depth else 'ac_test_moving_seat.py')
    if 'strafe' in archive:
        result['strafe']=trial=archive['strafe']
        if trial['consumed']<0:
            why=trial.get('boot_reason',trial['stop_context'])
            stale=why=='poll-stale'
            add('timing' if stale else 'input',why,
                'ac_test_present_cost.py' if stale and 'present-cost.tsv' in start else
                'ac_test_native_strafe.py' if native else 'auto_ac_test.py --diagnose')
        elif trial['consumed']!=15:
            add('input','partial-trial','auto_ac_test.py --diagnose')
    require(start==stamp(folder),'archive changed during inspection')
    return result


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('sessions',type=Path,nargs='+')
    failed=False
    for folder in p.parse_args().sessions:
        try:
            print(json.dumps(report(folder),allow_nan=False))
        except ERRORS as error:
            print(json.dumps(dict(session=folder.name,rejected=str(error),diagnostic_only=True)))
            failed=True
    return int(failed)


if __name__=='__main__':raise SystemExit(main())
