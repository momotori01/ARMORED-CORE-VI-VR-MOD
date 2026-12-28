"""Read-only check of one AC TEST manual recording. No control or requests."""
import argparse
import json
import math
from pathlib import Path
import sys
import tempfile

CAMERA = 'frame ms qpc coreFrame valid reads writes px py pz rx ry rz ux uy uz fx fy fz verticalRad'
WINDOW = 'frame startMs endMs startClockMs endClockMs firstImage limit'
PAD = 'frame ms combat_ms LX LY RX RY R3 L3'
MENU = 'frame ms source action edge'
ORIGIN = 'coreFrame clockMs'


class Pending(Exception):
    pass


def records(folder, name, columns):
    path = folder / (name + '.tsv')
    with path.open('rb') as stream:
        data = stream.read(32 * 1024 * 1024 + 1)
    if len(data) > 32 * 1024 * 1024:
        raise ValueError(name + ' too large')
    # Writers publish whole TSV rows. A torn tail must not authorize a run
    # on the strength of older samples, including a partial final button edge.
    if not data or not data.endswith(b'\n'):
        raise Pending(name + ' pending write')
    lines = data.decode('ascii').splitlines()
    fields = columns.split()
    if lines[0] != '\t'.join(fields):
        raise ValueError(name + ' header mismatch')
    for i, line in enumerate(lines[1:], 2):
        parts = line.split('\t')
        if len(parts) != len(fields):
            raise ValueError(f'{name} line {i} incomplete')
        yield dict(zip(fields, parts))


def number(row, field):
    s = row[field]
    if not s.isdecimal() or len(s)>20:
        raise ValueError('invalid ' + field)
    return int(s)


def pose(row):
    if row['valid']!='1' or row['reads']!='1' or row['writes']!='1':
        return False
    p = [float(row[k]) for k in CAMERA.split()[7:]]
    if not all(map(math.isfinite,p)) or not .1 < p[-1] < 3.14:
        return False
    a,b,c = p[3:6],p[6:9],p[9:12]
    dot = lambda x,y: sum(u*v for u,v in zip(x,y))
    cross = (a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0])
    return (all(abs(dot(x,x)-1)<.002 for x in (a,b,c)) and
            all(abs(dot(x,y))<.002 for x,y in ((a,b),(b,c),(c,a))) and dot(cross,c)>.997)


def timeline(folder, phase):
    origin, = records(folder, 'menu-origin', ORIGIN)
    frame0,ms0 = number(origin,'coreFrame'),number(origin,'clockMs')
    start, end, first = 0,300000,0
    if (folder/'manual-window.tsv').exists():
        window, = records(folder,'manual-window',WINDOW)
        cut = number(window,'frame')
        t,u = number(window,'startMs'),number(window,'endMs')
        if not t < u or number(window,'startClockMs')!=ms0+t or number(window,'endClockMs')!=ms0+u:
            raise ValueError('wrong clock origin')
        if phase=='combat':
            start,end,first = t,u,cut
        else:
            end=min(end,t)
    elif phase=='combat':
        raise Pending('waiting for combat window')
    cameras={}
    last=(-1,-1,-1)
    for row in records(folder,'manual-camera',CAMERA):
        f,t,q = (number(row,k) for k in ('frame','ms','qpc'))
        if f<=last[0] or t<last[1] or q<=last[2] or number(row,'coreFrame')!=frame0+f:
            raise ValueError('camera order or origin')
        last=(f,t,q)
        if f>=first and start<=t<end and q and pose(row):
            cameras[f]=(t,q)
    return frame0,start,end,cameras,last[1]


def legacy(folder,phase,start,end,cameras):
    name,fields = ('combat-pad',PAD) if phase=='combat' else ('menu-input',MENU)
    if not (folder/(name+'.tsv')).exists():
        return
    for row in records(folder,name,fields):
        frame,ms = number(row,'frame'),number(row,'ms')
        # The callback runs between Presents and refers to the preceding one.
        match = frame in cameras and 0<=ms-cameras[frame][0]<=100 and start<=ms<end
        if phase=='menu':
            if row['source'] not in ('direct','pad') or row['edge'] not in ('down','up'):
                raise ValueError('invalid menu event')
            if row['action'] not in 'confirm back up down left right RB LB LS_up LS_down LS_left LS_right RS_up RS_down RS_left RS_right'.split():
                raise ValueError('invalid menu action')
            yield frame,ms,match,row['source']+'/'+row['action'],int(row['edge']=='down')
        else:
            if number(row,'combat_ms')!=ms-start:
                raise ValueError('combat window mismatch')
            for key in ('LX','LY','RX','RY','R3','L3'):
                v=int(row[key])
                if key in ('R3','L3'):
                    if v not in (0,1):
                        raise ValueError('invalid pad button')
                else:
                    if not -32768<=v<=32767:
                        raise ValueError('invalid pad axis')
                    v=axis(v/32768.)
                yield frame,ms,match,'pad/'+key,v


def axis(value):
    # Ignore idle jitter. The gap between states cannot cause an edge.
    return 1 if value>=.55 else -1 if value<=-.55 else 0 if abs(value)<=.36 else None


def edge(last,key,f,t,value,events=False):
    old=last.get(key)
    adjacent=old is not None and 0<=t-old[1]<=100 and 0<=f-old[0]<=1
    if value is None and adjacent:
        value=old[2]
    last[key]=(f,t,value)
    if events:
        return old is not None and old[2]==1 and value==0 and 0<=t-old[1]<=3000
    return adjacent and old[2]==0 and value in (-1,1)

STEAM = ('frame ms qpc coreFrame phase phase_ms status LX LY RX RY '
         'R3 L3 RB LB A B X Y up down left right start back')
CONTROLS = STEAM.split()[7:]
FAILURES = set(('no_module unsupported_api no_pipe wrong_app no_input no_fnr_controls '
                'no_device other_set multiple_active inactive invalid_data').split())
DEGRADED = {'missing_action','other_mode'}


def steam(folder,phase,frame0,start,end,cameras,result):
    if not (folder/'manual-steam.tsv').exists():
        return
    last=(-1,-1,-1)
    previous={}
    required=CONTROLS[:5] if phase=='combat' else ('A','RB')
    counts=dict.fromkeys(CONTROLS,0)
    stats=result['steam_activity']=dict(active_frames=counts,matched_rows=0,
        left_stick=0,right_stick=0,both_sticks=0,axis_changes={},button_changes={})
    for row in records(folder,'manual-steam',STEAM):
        if row['phase'] not in ('menu','combat'):
            raise ValueError('unknown phase')
        if row['phase']!=phase:
            continue
        f,t,q = (number(row,k) for k in ('frame','ms','qpc'))
        if f<=last[0] or t<last[1] or q<=last[2]:
            raise ValueError('Steam sample order')
        last=(f,t,q)
        status=row['status']
        result['steam_status']=status
        fields=[k for k in CONTROLS if row[k]]
        missing=[k for k in required if k not in fields]
        result['steam_missing']=missing
        # An unavailable action or a non-joystick analog mode can coexist
        # with valid independent channels. Only trust populated columns.
        if status in FAILURES or (status in DEGRADED and not fields):
            if fields:
                raise ValueError('values on inactive Steam row')
            previous.clear()
            yield f,t,False,None,None
            continue
        if (status not in DEGRADED and status not in ('ok','partial') or
                (status=='ok' and len(fields)!=len(CONTROLS)) or
                (status=='partial' and not fields)):
            raise ValueError('invalid Steam status or missing controls')
        if any((x in fields)!=(y in fields) for x,y in (('LX','LY'),('RX','RY'))):
            raise ValueError('incomplete stick pair')
        match=(start<=t<end and number(row,'phase_ms')==t-start and
               number(row,'coreFrame')==frame0+f and cameras.get(f)==(t,q))
        state={}
        for k in fields:
            if k in CONTROLS[:4]:
                v=float(row[k])
                if not math.isfinite(v) or abs(v)>1.00101:
                    raise ValueError('invalid Steam axis')
                state[k]=axis(v)
            else:
                if row[k] not in ('0','1'):
                    raise ValueError('invalid Steam button')
                state[k]=int(row[k])
        if match:
            stats['matched_rows']+=1
            stats['left_stick']+=int('LX' in fields)
            stats['right_stick']+=int('RX' in fields)
            stats['both_sticks']+=int('LX' in fields and 'RX' in fields)
            for k in fields:
                counts[k]+=1
                if edge(previous,k,f,t,state[k]):
                    changes=stats['axis_changes' if k in CONTROLS[:4] else 'button_changes']
                    changes[k]=changes.get(k,0)+1
        # Report even a single active button, but do not promote it to
        # evidence that the controls needed for this phase are available.
        if (phase=='combat' and missing) or len(missing)==len(required):
            yield f,t,False,None,None
            continue
        for k in required:
            if k not in fields:
                continue
            yield f,t,match,'steam/'+k,state[k]


def assess(stream,phase,cameras,events=False):
    last={}
    changed=set()
    matched=set()
    active=False
    rows=0
    last_good=-1
    latest=max(cameras)
    for f,t,ok,key,value in stream:
        if key is None:
            last.clear()
            changed.clear()
            last_good=-1
            continue
        rows+=1
        if not ok:
            last.pop(key,None)
            if f<=latest:
                changed.clear()
                last_good=-1
            continue
        matched.add(f)
        last_good=t
        active |= value!=0
        if edge(last,key,f,t,value,events):
            changed.add(key)
    if not rows:
        state='EMPTY'
    elif not matched:
        state='UNMATCHED'
    elif last_good<0 or (not events and cameras[latest][0]-last_good>2000):
        state='INTERRUPTED'
    elif changed:
        state='CHANGED'
    else:
        state='HELD_OR_DRIFT' if active else 'NEUTRAL'
    return dict(state=state,matched_frames=len(matched),changed=sorted(changed))


def check(folder,phase='auto',live=False,need=None):
    import time
    window=(folder/'manual-window.tsv').exists()
    if phase=='auto':
        phase='combat' if window else 'menu'
    result=dict(phase=phase,ready=False,steam_status='absent')
    try:
        if live and ((folder/'inspect.stop').exists() or (phase=='menu' and window)):
            raise Pending('selected phase is over')
        frame0,start,end,cameras,last_ms=timeline(folder,phase)
        result['valid_camera_frames']=len(cameras)
        if not cameras:
            raise Pending('no valid camera in this phase')
        if live and time.time()-(folder/'manual-camera.tsv').stat().st_mtime>4:
            raise Pending('camera file not advancing')
        if live and (last_ms>=end or last_ms-cameras[max(cameras)][0]>2000):
            raise Pending('no recent valid camera in this phase')
        result['steam']=assess(steam(folder,phase,frame0,start,end,cameras,result),phase,cameras)
        result['legacy']=assess(legacy(folder,phase,start,end,cameras),phase,cameras,phase=='menu')
        controls={'confirm','A','RB'} if phase=='menu' else {'LX','R3'}
        if need:
            controls &= {'confirm','A'} if need=='A' else {need}
        result['confirmed']=[key for src in ('steam','legacy')
            if result[src]['state']=='CHANGED' for key in result[src]['changed']
            if key.split('/')[-1] in controls and
            (src!='steam' or key.split('/')[-1] not in result['steam_missing'])]
        result['ready']=bool(result['confirmed'])
    except (Pending,FileNotFoundError,PermissionError) as exc:
        result['waiting']=str(exc) if isinstance(exc,Pending) else 'file not available'
    return result

def self_test():
    # Temporary synthetic camera and input streams only. Never write to a run.
    tests=0
    with tempfile.TemporaryDirectory() as tmp:
        folder=Path(tmp)
        def put(name,header,rows):
            content='\t'.join(header.split())+'\n'
            content+=''.join('\t'.join(map(str,r))+'\n' for r in rows)
            (folder/(name+'.tsv')).write_bytes(content.encode('ascii'))
        put('menu-origin',ORIGIN,[[100,4000]])
        put('manual-window',WINDOW,[[3,30,180030,4030,184030,2,225]])
        camera=[[i,i*10,i+1000,i+100,1,1,1,0,0,0,1,0,0,0,1,0,0,0,1,.8] for i in range(7)]
        put('manual-camera',CAMERA,camera)
        put('menu-input',MENU,[])
        put('combat-pad',PAD,[])
        def sample(i,x=0,r3=0,status='partial'):
            phase='combat' if i>=3 else 'menu'
            return [*camera[i][:4],phase,i*10-(30 if i>=3 else 0),status,x,0,0,0,r3]+['']*13
        def expect(state,rows,phase='combat'):
            nonlocal tests
            put('manual-steam',STEAM,rows)
            result=check(folder,phase)
            if result['ready']!=(state=='CHANGED') or result['steam']['state']!=state:
                raise AssertionError(result)
            tests+=1
        expect('EMPTY',[])
        expect('EMPTY',[sample(3)[:6]+['no_device']+['']*18])
        for status in sorted(DEGRADED):
            expect('EMPTY',[sample(3)[:6]+[status]+['']*18])
        expect('CHANGED',[sample(3,status='missing_action'),sample(4,1,status='missing_action')])
        a,b=sample(3,status='ok'),sample(4,1,status='ok')
        a[12:]=b[12:]=[0]*13
        expect('CHANGED',[a,b])
        expect('EMPTY',[sample(3,r3=''),sample(4,1,r3='')])
        expect('NEUTRAL',[sample(3),sample(4,.02)])
        expect('HELD_OR_DRIFT',[sample(3,1),sample(4,1)])
        expect('CHANGED',[sample(3),sample(4,.4),sample(5,-.8)])
        expect('CHANGED',[sample(3),sample(4,r3=1)])
        a,b=sample(0),sample(1)
        a[7:]=['']*18
        b[7:]=['']*18
        a[13],b[13]=0,1
        expect('CHANGED',[a,b],'menu')
        menu=check(folder,'menu')
        if (menu['steam_activity']['button_changes']!={'RB':1} or
                not menu['ready'] or check(folder,'menu',need='A')['ready']):
            raise AssertionError('single menu RB')
        for status in sorted(DEGRADED):
            a[6]=b[6]=status
            expect('CHANGED',[a,b],'menu')
        c=sample(2)
        c[16]=0  # A is readable, but RB is no longer available.
        put('manual-steam',STEAM,[a,b,c])
        if check(folder,'menu',need='RB')['ready']:
            raise AssertionError('inactive RB')
        a,b=sample(3),sample(4)
        a[7:]=['']*18
        b[7:]=['']*18
        a[11],b[11]=0,1
        expect('EMPTY',[a,b])
        combat=check(folder)
        if combat['ready'] or combat['steam_activity']['button_changes']!={'R3':1}:
            raise AssertionError('R3 alone cannot prove stick capture')
        expect('EMPTY',[sample(0),sample(1,1)])
        expect('HELD_OR_DRIFT',[sample(3),sample(5,1)])
        for index in (1,2,3,5):
            a,b=sample(3),sample(4,1)
            a[index]+=1
            b[index]+=1
            expect('UNMATCHED',[a,b])
        camera[4][4]=0
        put('manual-camera',CAMERA,camera)
        expect('INTERRUPTED',[sample(3),sample(4,1)])
        camera[4][4]=1
        put('manual-camera',CAMERA,camera)
        expect('CHANGED',[sample(3),sample(4,1)])
        with (folder/'manual-steam.tsv').open('ab') as f:
            f.write(b'5\t50\tbroken')
        if check(folder)['ready']:
            raise AssertionError('torn row admitted')
        put('manual-steam',STEAM,[])
        put('combat-pad',PAD,[[3,30,0,0,0,0,0,0,0],[4,40,10,20000,0,0,0,0,0]])
        put('menu-input',MENU,[[0,1,'direct','confirm','down'],[1,12,'direct','confirm','up']])
        if not all(check(folder,phase)['ready'] for phase in ('menu','combat')):
            raise AssertionError('legacy inputs')
    print(f'PASS: {tests} Steam cases, torn row, legacy menu and combat')


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder',nargs='?',type=Path)
    parser.add_argument('--phase',choices=('auto','menu','combat'),default='auto')
    parser.add_argument('--live',action='store_true',help='also reject stale or closed captures')
    parser.add_argument('--need',choices=('A','RB','LX','R3'),help='require a specific observed control')
    parser.add_argument('--self-test',action='store_true')
    args=parser.parse_args()
    if args.self_test:
        self_test()
    if not args.folder:
        if args.self_test:
            return 0
        parser.error('recording folder required')
    try:
        report=check(args.folder,args.phase,args.live,args.need)
    except (ValueError,OSError) as e:
        print(json.dumps(dict(ready=False,error=str(e))))
        return 2
    print(json.dumps(report))
    return 0 if report['ready'] else 1


if __name__=='__main__':
    sys.exit(main())
