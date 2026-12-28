"""Compare derived registration points within one completed garage run.
No estimates, file IDs from another process, or device poses are substituted.
"""
from pathlib import Path
import argparse
import re
import subprocess
import sys
import numpy as np

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from check_core_draws import samples
from review_stock_garage import catalog,collect


def confirmed(folder):
    layouts=catalog()
    matches={}
    with (folder/'core-draw.csv').open('rb') as stream:
        for s in samples(stream,closed=True):
            if s.error:
                continue
            leads=set()
            ends={}
            for key,vb,at,ib,base,first,offset,n,start,*_ in s.bindings:
                count,width,stride,_=key
                if vb!=ib or width!=2 or base or offset or n!=1 or start or count%3 or (first+count)*2>at:
                    continue
                if first:
                    ends.setdefault(vb,set()).add((first*2,stride))
                elif stride==44 and any((at,count)==(p,r) for p,q,r in layouts):
                    leads.add((vb,at,count))
            if len(leads)!=1:
                continue
            vb,at,count=leads.pop()
            following=min(((b,w) for b,w in ends.get(vb,()) if b>at),default=(0,0))
            if following[1]!=36:
                continue
            model=layouts.get((at,following[0],count))
            if model:
                matches[s.stamp[:2]]=model
    return matches


SEATS=5
# The table of 41t and 41u (revision 3), for the folders recorded with it.
BERTHS3={1010:(1.4,0.0),1011:(1.4,0.0),1080:(1.65,0.0),1400:(1.65,0.0),2010:(1.41,-0.21),4010:(1.32,-0.18),
         5010:(1.37,0.0),6010:(1.52,-0.08),7010:(1.72,-0.2),8010:(1.5,-0.03),8020:(1.46,-0.12),8030:(1.62,-0.24),
         8031:(1.67,-0.3),8040:(2.02,0.0),8060:(1.37,-0.27),3010:(0.96,-0.25)}
# The table of 41v (revision 4).
BERTHS4={1010:(1.14,0.07),1011:(1.14,0.07),1080:(1.14,-0.17),1400:(1.12,0.13),2010:(1.2,-0.21),4010:(1.01,-0.09),
         5010:(1.11,0.13),6010:(1.07,-0.18),7010:(1.35,-0.19),8010:(1.22,-0.02),8020:(1.46,-0.12),8030:(1.26,-0.2),
         8031:(1.21,-0.26),8040:(2.05,0.38),8060:(1.05,-0.26),3010:(0.96,-0.25)}


def seat_version(folder):
    tag=folder/'seat-version.txt'
    if not tag.exists():
        return 1
    version=tag.read_text().strip()
    if version not in ('2','3','4','5'):
        raise ValueError('unknown seat revision')
    return int(version)


def berths():
    """model -> (up, ahead) of BD_Root, read from rig_anchor.hpp so that there is one table."""
    text=(ROOT/'src/rig_anchor.hpp').read_text(encoding='utf-8')
    table={int(m):(float(up),float(ahead)) for m,up,ahead in
           re.findall(r'\{(\d{4}),\s*([\d.]+)f,\s*(-?[\d.]+)f\}',text)}
    if len(table)!=16:
        raise ValueError('unexpected seat table')
    return table


def fit(j,model=None,*,common=False,version=SEATS):
    root,spine,neck,head,left,right=j
    # Match rig_anchor.hpp in BD_Root space. Pass the seat revision of a recorded
    # folder: before revision 3 every core but 3010 and 8070 shared one formula. Without a
    # model it is that old formula. The common-seat comparison may change the
    # eye formula, never the model or bind validation.
    nacht=model==3010 and np.linalg.norm(np.asarray(j[1:])-root-[
        [0,.7965,-.0007],[0,1.6055,.7329],[0,1.7983,.8077],
        [-1.5316,1.9147,-.2926],[1.5316,1.9147,-.2926]],axis=1).max()<=.001
    eye=[0,min(root[1]+1.19,neck[1]-.56),np.clip(neck[2]+.48,root[2]-.15,root[2]+1.25)]
    if nacht and not common and version<3:
        eye=[0,root[1]+1.04,root[2]-.20]
    elif model==8070 and not common:
        eye=[0,min(root[1]+1.42,neck[1]-.56),np.clip(neck[2]+.04,root[2]-.25,root[2]+1.25)]
    elif model is not None and not common and version>=3:
        up,ahead=BERTHS3.get(model,(1.65,-.25)) if version==3 else (BERTHS4 if version==4 else berths()).get(model,(1.20,-.20))
        z=root[2]+ahead
        eye=[0,min(root[1]+up,neck[1]-.565,neck[1]-.5005*(neck[2]-z+1.24*.24)),z]  # collarClear()
    if not (abs(root[0])<=.15 and abs(spine[0])<=.15 and abs(neck[0])<=.35 and abs(head[0])<=.50 and
            (nacht or neck[1]-root[1]>=1.61) and neck[1]-root[1]<=4.5 and root[1]-.05<=spine[1]<neck[1] and
            head[1]>=neck[1]-.05 and np.linalg.norm(head-neck)<=1.5 and left[0]<-.65 and right[0]>.65 and
            np.linalg.norm(j,axis=1).max()<=20 and np.linalg.norm(j[1:]-eye,axis=1).max()<=6):
        raise ValueError('invalid joint configuration')
    return np.vstack([eye,j[1:]])


def residual(local,world):
    # Proper rigid transforms only. Include both independently moving sides
    # and the seat, so a symmetric left/right swap cannot hide in a distance.
    x=local-local.mean(axis=0)
    y=world-world.mean(axis=0)
    u,s,v=np.linalg.svd(x.T@y)
    if s[-1]<1e-6 or np.linalg.det(u@v)<0:
        raise ValueError('ambiguous or reflected coordinate system')
    error=np.linalg.norm(x@u@v-y,axis=1).max()
    if error>.002:
        raise ValueError(f'point residual {error:g} exceeds .002')
    return error


def rows(path,width):
    data=np.loadtxt(path,ndmin=2)
    if not len(data) or data.shape[1]!=width or not np.isfinite(data).all():
        raise ValueError(f'invalid {path.name}')
    return data


def verify(folder,replay=False):
    trace=confirmed(folder)
    version=seat_version(folder)
    measured=collect([folder])
    sources={}
    rest={}
    for row in rows(folder/'core-joints.txt',19):
        m=int(row[0])
        if row[0]!=m or m in sources:
            raise ValueError('duplicate or invalid rig number')
        if m in measured and m in trace.values():
            sources[m]=fit(row[1:].reshape(6,3),m if version>1 else None,version=version)
            rest[m]=row[1:]
    if not sources:
        raise ValueError('no same-session rig, body upload and submitted draw match')
    checked=set()
    worst=0.
    packets=[]
    eyes=[]
    for row in rows(folder/'core-registration.txt',21):
        sample,frame,m=map(int,row[:3])
        if (row[:3]!=[sample,frame,m]).any() or trace.get((sample,frame))!=m or m not in sources:
            raise ValueError('unmatched sample, frame or model')
        if (sample,frame) in checked:
            raise ValueError('duplicate frame')
        checked.add((sample,frame))
        local=sources[m]
        target=row[3:].reshape(6,3)
        worst=max(worst,residual(local,target))
        if replay:
            # Leave the eye out of the fit. A stale or displaced seat
            # must fail even if it is close to the body in every frame.
            a,b=local[1:],target[1:]
            u,_,v=np.linalg.svd((a-a.mean(0)).T@(b-b.mean(0)))
            basis=u@v
            # Validate historical captures at their original seat first.
            # Replay the same measured motion with the current seat offset.
            if version<SEATS:
                target=target.copy()
                target[0]=(fit(rest[m].reshape(6,3),m)[0]-a.mean(0))@basis+b.mean(0)
            packets.append(np.r_[frame,m,rest[m],basis.ravel(),target.ravel()])
            eyes.append(np.r_[frame,m,target[0]-.032*basis[0],target[0]+.032*basis[0]])
    if replay:
        text=''.join(' '.join(format(v,'.12g') for v in row)+'\n' for row in packets)
        proc=subprocess.run([ROOT/'build/Release/stereo_test.exe','--garage-replay-stdin'],
                            input=text,text=True,capture_output=True,timeout=20)
        if proc.returncode:
            raise RuntimeError(proc.stderr)
        result=np.loadtxt(proc.stdout.splitlines(),ndmin=2)
        if result.shape!=np.shape(eyes) or not np.array_equal(result[:,:2],np.array(eyes)[:,:2]):
            raise ValueError('replay frames')
        error=float(np.max(np.abs(result-np.array(eyes))))
        if not np.isfinite(error) or error>1.e-5:
            raise ValueError('stereo replay drift')
        print(f'{len(result)} BodyFeed pairs, max eye error {error:g}, simulated local actor')
    print(f'{len(checked)} garage samples, worst fit residual {worst:g}. No proof of ownership.')


def self_test():
    short=np.array([[0,0,0],[0,.7965,-.0007],[0,1.6055,.7329],[0,1.7983,.8077],
                    [-1.5316,1.9147,-.2926],[1.5316,1.9147,-.2926]])+[0,8,-.07]
    assert np.allclose(fit(short,3010,version=2)[0],[0,9.04,-.27])
    assert np.allclose(fit(short,3010)[0],[0,8.96,-.32])
    assert np.allclose(fit(short,3010,common=True)[0],[0,9.0455,1.1429])
    for m,i,delta in ((None,0,0),(8070,0,0),(3010,2,-.0011),(3010,2,.0044),(3010,4,.002)):
        bad=short.copy()
        bad[i,1]+=delta
        try:
            fit(bad,m)
        except ValueError:
            continue
        raise AssertionError('unmatched compact rig accepted')
    for m,(up,ahead) in berths().items():
        tall=np.array([[0,7,.1],[0,8,.1],[0,10,.1],[0,10.2,0],[-1.7,9,-.25],[1.7,9,-.25]])
        assert np.allclose(fit(tall,m)[0],[0,7+up,.1+ahead])
        assert np.allclose(fit(tall,m,version=2)[0],[0,8.19,.58])
    p=fit(np.array([[0,7,0],[0,8,0],[0,9.6,-.1],[0,9.9,-.2],[-1.7,9,-.25],[1.7,9,-.25]]))
    q=p@np.array([[0,0,-1],[-.6,.8,0],[.8,.6,0]])+[100,20,-11]
    assert residual(p,q)<1.e-8
    for bad in (q[[0,1,2,3,5,4]],q*1.1,q+[.02,0,0]*np.eye(6,3),q*0):
        try:
            residual(p,bad)
        except ValueError:
            continue
        raise AssertionError('bad transform accepted')
    print('Rigid registration and four rejection cases OK')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder',type=Path,nargs='?')
    parser.add_argument('--self-test',action='store_true')
    parser.add_argument('--replay',action='store_true')
    args=parser.parse_args()
    if args.self_test:
        self_test()
    if args.folder:
        verify(args.folder,args.replay)
    elif not args.self_test:
        parser.error('provide a completed capture folder')
