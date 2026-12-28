"""Read-only check of submit-side trial clocks. Never authorizes early use."""
from pathlib import Path
from collections import Counter,defaultdict
import csv,json,sys
sys.path.insert(0,str(Path(__file__).resolve().parent))
import ac_test_timing_join as clock
from ac_test_actor_branches import require

HEADER=('coreFrame frequency attempts busy beginQpc seatQpc seatSerial seatGeneration '
        'pairQpc pairSerial playerGeneration playerTicket playerSubmit trainerGeneration '
        'trainerTicket trainerSubmit sameReferences finalSeatMatch finalPairMatch').split()
MOUNT_HEADER=HEADER[:-2]+['mountQpc','finalMountMatch']+HEADER[-2:]

def check(r,v,actors,refs):
    require(r['coreFrame']==v['coreFrame'] and r['frequency']==v['frequency'] and
            r['busy']<=r['attempts'] and all(r[k] in (0,1) for k in HEADER[-3:]),'bad receipt key')
    begin,seat,pair=r['beginQpc'],r['seatQpc'],r['pairQpc']
    require(bool(r['attempts'])==bool(begin) and
            (not begin or v['beginQpc']<=begin<=v['poseEndQpc']),'trial begin')
    require((not seat and not any(r[k] for k in HEADER[6:])) or
            (0<begin<=seat<=v['poseEndQpc'] and r['seatSerial'] and r['seatGeneration']
             and r['attempts']>r['busy']),'trial seat clock')
    if r['finalSeatMatch']:
        require(v['candidateSameFrame']==1,'missing final candidate')
    require((not pair and not any(r[k] for k in HEADER[9:17]+['finalPairMatch'])) or
            (0<seat<=pair<=v['poseEndQpc'] and r['seatSerial']<=r['pairSerial'] and
             min(r[k] for k in HEADER[10:16])>0 and
             r['playerGeneration']==r['seatGeneration']!=r['trainerGeneration'] and
             max(r['playerSubmit'],r['trainerSubmit'])<=r['pairSerial']),'trial pair clock')
    if r['finalPairMatch']:
        require(r['finalSeatMatch'] and set(actors)=={'8070','1010'},'missing final pair')
        for m,p in [('8070','player'),('1010','trainer')]:
            a=actors[m]
            require(a['valid']==a['paired']==1 and a['submitQpc']<=pair and
                    (a['generation'],a['ticket'],a['submission'])==
                    (r[p+'Generation'],r[p+'Ticket'],r[p+'Submit']),'different final evidence')
        require(refs.keys()==actors.keys() and
                r['sameReferences']==all(s=='same-references' for s in refs.values()),'selector mismatch')
    mount=r.get('mountQpc',0)
    require(r.get('finalMountMatch',0) in (0,1) and
            (not mount or 0<pair<=mount<=v['poseEndQpc']),'trial mount clock')
    if r.get('finalMountMatch'):
        # The trainer may have an unresolved selector. Only BD8070 supplies
        # this candidate; the combined sameReferences flag is insufficient.
        require(mount and r['finalPairMatch'] and refs.get('8070')=='same-references' and
                refs.get('1010') in {'same-references','other-unresolved'},'missing mount proof')
    return dict(seat_before=bool(seat and seat<v['writeQpc']),
                mount_before=bool(mount and mount<v['writeQpc']),
                pair_before=bool(pair and pair<v['writeQpc']))

def audit(folder):
    receipt=folder/'pose-receipt.tsv'
    paths=[receipt]+[folder/name for name in clock.FILES]
    def stamp():
        return [(s.st_size,s.st_mtime_ns) for s in (p.stat() for p in paths)]
    before=stamp()
    require(0<before[0][0]<=32<<20,'receipt file size')
    # Do not demand a positive final seat candidate in every interval: a later
    # invalidation of the first tentative match is exactly what we must count.
    clock.audit(folder)
    camera=clock.cameras(folder/'manual-camera.tsv')
    views,counts,hz=clock.read_views(folder/'view-timing.tsv',camera)
    actors=defaultdict(dict)
    for row in clock.read(folder/'core-actor-timing.tsv',clock.ACTOR):
        k=int(row['coreFrame']);m=row['model']
        require(m not in actors[k],'multiple G-buffer candidates')
        actors[k][m]=clock.numbers(row,clock.ACTOR[:2]+clock.ACTOR[4:])
    refs=defaultdict(dict)
    for row in clock.read(folder/'core-actors-b5.tsv',clock.BRANCHES):
        refs[int(row['coreFrame'])][row['model']]=row['comparison']
    samples={}
    result=Counter()
    lead=defaultdict(list)
    with receipt.open(encoding='ascii',newline='') as stream:
        fields=next(csv.reader(stream,delimiter='\t',strict=True),[])
    require(fields in (HEADER,MOUNT_HEADER),'unsupported receipt format')
    phases=[('seat','finalSeatMatch'),('pair','finalPairMatch')]
    if fields==MOUNT_HEADER:
        phases.append(('mount','finalMountMatch'))
    for raw in clock.read(receipt,fields):
        r=clock.numbers(raw,fields)
        k=r['coreFrame']
        require(k in views and k not in samples,'missing or duplicate receipt frame')
        v=views[k]
        require(v['intervalValid'] and v['flatValid'] and not v['switches']
                and v['reads']==v['writes']==1 and v['unmatchedWrites']==8 and
                (v['writeOrder'],v['readOrder'])==(9,10) and
                v['writeQpc']<v['readQpc']<v['qpc'],'not a matched 9/10 interval')
        flags=check(r,v,actors[k],refs[k])
        samples[k]=r
        result['rig_busy_attempts']+=r['busy']
        for name,field in phases:
            made=bool(r[name+'Qpc'])
            early=flags[name+'_before']
            result[name+'_observed']+=made
            result[name+'_before_write']+=early
            result[name+'_before_write_but_changed']+=early and not r[field]
            result[name+'_before_write_and_final_match']+=early and r[field]
            result[name+'_tie_with_write']+=r[name+'Qpc']==v['writeQpc']
            result[name+'_after_write_and_final_match']+=r[name+'Qpc']>v['writeQpc'] and r[field]
            if made and r[field]:
                lead[name].append((v['writeQpc']-r[name+'Qpc'])*1e6/hz)
        result['same_refs_before_write_and_final_pair_match']+=int(
            flags['pair_before'] and r['finalPairMatch'] and r['sameReferences'])
    require(list(samples)==[k for k,v in views.items() if v['intervalId']]
            and before==stamp(),'missing, reordered or changing receipt')
    return dict(session=folder.name,frames=len(samples),native_clean=counts['native_clean'],
        mount_clock=fields==MOUNT_HEADER,
        final_candidates=counts['same_frame_receipt'],counts=dict(result),
        lead_us={k:clock.summary(values) for k,values in lead.items()},
        retrospective_only=True,owner_known=False,live_publish=False)

if __name__=='__main__':
    try:
        if len(sys.argv)!=2:raise ValueError('expected one AC TEST folder')
        print(json.dumps(audit(Path(sys.argv[1]))))
    except (KeyError,ValueError,OSError,csv.Error) as exc:
        print(json.dumps(dict(status='invalid',reason=str(exc))))
        sys.exit(2)
