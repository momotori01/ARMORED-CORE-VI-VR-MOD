"""Read completed local AC TEST archives. No live mode, requests or game input."""
from pathlib import Path
import argparse
import json
import re
import sys
sys.path.insert(0,str(Path(__file__).resolve().parent))
import ac_test_arrival as hud
import auto_ac_test as auto
import check_ac_test_input as actions


def require(ok, message):
    if not ok:
        raise ValueError(message)


def one(folder,pattern):
    found=list(folder.glob(pattern))
    require(len(found)==1 and not found[0].is_symlink(), 'missing/ambiguous '+pattern)
    return found[0]


def unique(log,pattern):
    found=re.findall(pattern,log)
    require(len(found)==1,'missing/ambiguous '+pattern)
    return found[0]


def manual(run,log):
    image,frame=map(int,unique(log,r'AC TEST manual recording accepted image=(\d+) frame=(\d+)'))
    require(log.count('Manual recording stopped')==1,'unfinished manual recording')
    rows=list(actions.records(run,'manual-frames','frame ms image coreFrame clockMs qpc ticket'))
    same=[r for r in rows if int(r['image'])==image]
    require(len(same)==1 and int(same[0]['coreFrame'])==frame,'manual frame mismatch')
    receipt=(run/'ac-test.start.used').read_text('ascii').strip()
    require(same[0]['ticket']==receipt and int(receipt)>0,'manual ticket mismatch')
    stamp=(run/f'manual-{image:04}.txt').read_text('ascii').splitlines()
    require(stamp==[same[0][k] for k in ('coreFrame','ticket','qpc','clockMs')],'manual sidecar mismatch')
    menu=actions.check(run,'menu')
    combat=actions.check(run,'combat')
    origin,start,end,cameras,_=actions.timeline(run,'menu')
    require(all('waiting' not in x and x.get('steam_activity',{}).get('matched_rows',0)>0
                for x in (menu,combat)), 'insufficient synchronized input')
    window,=actions.records(run,'manual-window',actions.WINDOW)
    require(origin+int(same[0]['frame'])==frame and int(same[0]['frame'])<int(window['frame'])
            and int(same[0]['ms'])<end and int(receipt)<=int(window['startClockMs']),
            'manual window mismatch')
    edges=[]
    previous={}
    for r in actions.records(run,'manual-steam',actions.STEAM):
        if r['phase']!='menu':
            continue
        f,t,q=(int(r[k]) for k in ('frame','ms','qpc'))
        if not (start<=t<end and int(r['coreFrame'])==origin+f and int(r['phase_ms'])==t-start and
                cameras.get(f)==(t,q) and r['status']=='ok'):
            previous={}
            continue
        for button in actions.CONTROLS[4:]:
            if previous.get(button)=='0' and int(previous['frame'])+1==f and r[button]=='1':
                edges.append([origin+f,button])
        previous=r
    return dict(mode='manual',accepted_frame=frame,accepted_image=image,
                menu_camera_rows=menu['steam_activity']['matched_rows'],
                combat_camera_rows=combat['steam_activity']['matched_rows'],menu_edges=edges,
                result='training_recorded')


def operation(run,log):
    ready=[tuple(map(int,r)) for r in re.findall(r'Inspection (\d+) ready frame=(\d+) stage=(\d+)',log)]
    steps=[tuple(map(int,r)) for r in re.findall(r'Inspection accepted one step on frame (\d+) stage=(\d+)',log)]
    total=int(unique(log,r'Inspection closed after (\d+) images'))
    require(total==len(ready)==len(list(run.glob('inspect-???.txt'))) and 0<total<=80,
            'incomplete or mixed inspection')
    refs=auto.reference(one(run.parent,'ac-test-*-57012'))
    trainer=any('TRAINER_' in path.read_text('ascii') for path in run.glob('inspect-???.txt'))
    reference=auto.trainer_reference(one(run.parent,'ac-test-*-58728')) if trainer else None
    route=auto.Route(refs,hud,reference)
    index=stage=0
    verified=[]
    trace=[]
    hud_frame=None
    for i,(num,frame,logged_stage) in enumerate(ready,1):
        t=auto.ticket(run,i,trainer)
        require((i,t.frame,stage)==(num,frame,logged_stage),'mixed inspection stamps')
        picture=auto.read_image(run/(t.stem+'.ppm'))
        req=list(run.glob(t.stem+'-*.req.used'))
        require(len(req)<=1 and (not req or (req[0].name==t.request+'.used' and not req[0].is_symlink())),
                'request/ticket mismatch')
        actual=req[0].read_text('ascii').strip() if req else None
        if not actual:
            require(i==total and not req,'missing operation record')
        label=auto.identify(picture,refs) if stage<3 else None
        rec=dict(image=i,frame=frame,tick=t.tick,allowed=t.stage,highlight=label,stage=stage,
                 consumed=actual.split()[0] if actual else None,accepted=False)
        trace.append(rec)
        try:
            replay=route.observe(t,picture)
        except ValueError as error:
            return dict(mode='operation',result='training_incomplete',reason=str(error),trace=trace,
                        verified_steps=verified,first_hud=hud_frame)
        if actual is None:
            if replay!='START':
                return dict(mode='operation',result='training_incomplete',reason='no recording receipt',
                            trace=trace,verified_steps=verified,first_hud=hud_frame)
            break
        if actual!=replay:
            # Do not report the classifier's proposed operation as an observed action.
            return dict(mode='operation',result='training_incomplete',reason='capture/replay mismatch',
                        trace=trace,verified_steps=verified,first_hud=hud_frame)
        if actual=='CAPTURE':
            continue
        if actual.split()[0] in ('OPERATION','AC_TEST','AC_TEST_CONFIRM'):
            stage+=1
        require(index<len(steps) and steps[index]==(frame,stage),'missing native step acceptance')
        index+=1
        rec['accepted']=True
        verified.append([frame,rec['consumed']])
        if rec['consumed']=='TRAINER_HUD':
            hud_frame=frame
    require(route.done and stage==3 and index==len(steps) and not req,'unfinished review')
    require(len(list(run.glob('inspect-*.req.used')))==total-1,'extra request')
    require((run/'ac-test.start.used').read_text('ascii').strip()==str(t.tick),'start ticket mismatch')
    accepted=unique(log,r'AC TEST recording accepted on image (\d+) frame (\d+)')
    require(tuple(map(int,accepted))==(t.number,t.frame),'acceptance frame mismatch')
    core,clock,duration=map(int,unique(log,r'AC TEST OPERATION combat window frame=(\d+) ms=(\d+) duration=(\d+)'))
    orig=list(actions.records(run,'menu-origin',actions.ORIGIN))
    win=list(actions.records(run,'manual-window',actions.WINDOW))
    require(core>=t.frame and clock>=t.tick and len(orig)==len(win)==1 and duration==30000 and
            (core,clock)==(int(orig[0]['coreFrame']),int(orig[0]['clockMs'])) and
            [int(win[0][k]) for k in ('frame','startMs','endMs','startClockMs','endClockMs')]==
            [0,0,duration,clock,clock+duration],'measurement window mismatch')
    require(log.count('AC TEST OPERATION recording stopped,')==1,'recording not closed')
    return dict(mode='operation',result='training_recorded',trace=trace,verified_steps=verified,
                first_hud=hud_frame,accepted_frame=t.frame,accepted_image=t.number,window_frame=core)


def inspect(run):
    require(re.fullmatch(r'ac-test-\d{8}-\d{6}-[1-9]\d*',run.name) and not run.is_symlink(),
            'not a recording directory')
    log=(run/'AC6VR.log').read_text(encoding='utf8',errors='replace')
    require(unique(log,r'AC TEST directory created: (\S+)')==run.name,'foreign log')
    modes=[m for m,t in [('operation','AC TEST OPERATION route,'),('manual','AC TEST manual,')]
           for _ in range(log.count(t))]
    require(len(modes)==1,'uncertain recording origin')
    data=manual(run,log) if modes[0]=='manual' else operation(run,log)
    return dict(session=run.name,normal_mission_confirmed=False,**data)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('recording',type=Path,nargs='+')
    args=parser.parse_args()
    for folder in args.recording:
        try:
            result=inspect(folder)
        except (OSError,ValueError,actions.Pending) as error:
            result=dict(session=folder.name,result='unverified',normal_mission_confirmed=False,reason=str(error))
        print(json.dumps(result,ensure_ascii=True,allow_nan=False))
