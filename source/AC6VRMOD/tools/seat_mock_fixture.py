"""Read-only 8070 static seat geometry replay. Does not certify timing or owner."""
import argparse
from collections import Counter
import math
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ac_test_static_seat as t
from model_extract_session import Session


def keyed(rows, key):
    a={int(r[key]):r for r in rows}
    t.check(len(a)==len(rows),'duplicate '+key)
    return a


def flat(pose):
    return tuple(x for v in pose for x in v)


def replay(run, output):
    base,_,events=t.timeline(run, False)
    cameras=keyed(t.rows(run,'manual-camera'),'coreFrame')
    seats=keyed(t.rows(run,'seat-probe'),'frame')
    times=keyed(t.rows(run,'view-timing'),'coreFrame')
    actors=keyed([r for r in t.rows(run,'core-actors') if r['model']=='8070'],'coreFrame')
    model,_,joints,_,_=Session(run).rig(run/'core-points-8070.bin')
    t.check(model==8070,'wrong rig')
    rows=[]
    counts=Counter()
    for k,(ms,command,arm,read) in events.items():
        if not read:
            continue
        c=cameras[k]
        eye=t.pose(c)
        t.check(int(c['ms'])==ms and base+int(c['frame'])==k and
                c['reads']==c['writes']==c['valid']=='1' and abs(float(c['verticalRad'])-.7853982)<.001,
                f'camera {k}')
        # A position match is independent of write timing. Accept only a logged
        # command source and matched readback, never search by nearest frame.
        src=command
        if not src or t.pose(seats[src])!=eye:
            src=events[k-1][1]
        t.check(src and t.pose(seats[src])==eye and max(t.errors(eye,t.SEAT))<.035,
                f'no exact source {k}')
        s=seats[src]
        a=actors[src]
        t.check(s['model']=='8070' and s['ownerKnown']==s['xrTime']=='0' and
                s['valid']=='1' and float(s['unitsPerMetre'])==1 and
                s['qpc']==cameras[src]['qpc']==times[src]['qpc'] and
                int(s['qpc'])<int(c['qpc']) and c['qpc']==times[k]['qpc'] and
                int(times[src]['candidateFrame'])==src and times[src]['candidateSameFrame']=='1',
                f'seat source {src}')
        t.check(a['lod']=='full' and a['reason']=='b4' and a['paired']==a['valid']==a['gbuffer']=='1'
                and int(a['validB4'])>0 and a['ownerKnown']=='0', f'actor {src}')
        b4=tuple(float(a['b4'+name+d]) for name in ('Pos','Right','Up','Forward') for d in 'XYZ')
        eyes=tuple(float(s[p+m+d]) for p in 'lr' for m in 'pruf' for d in 'xyz')
        data=(*flat(eye),*eyes,*b4)
        t.check(all(map(math.isfinite,data)),f'non-finite at {src}')
        rows.append((k,src,*data))
        counts[times[k]['order']]+=1
    t.check(rows and all(b[0]==a[0]+1 for a,b in zip(rows,rows[1:])), 'missing reads')
    with output.open('x', encoding='ascii') as f:
        print(model,len(rows),*joints.ravel(),file=f)
        for row in rows:
            print(*row,file=f)
    print('Flat seat geometry only:',len(rows),'readbacks',rows[0][0],rows[-1][0],
          'orders',dict(counts),'synthetic IPD 64 mm, owner unknown')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('run',type=Path)
    parser.add_argument('fixture',type=Path)
    args=parser.parse_args()
    replay(args.run,args.fixture)
