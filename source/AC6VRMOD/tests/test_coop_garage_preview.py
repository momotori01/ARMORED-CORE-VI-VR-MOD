"""Offline only. Feed the private C++ test renderer reviewed, local RGB samples."""
import argparse
from collections import Counter
from dataclasses import replace
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
import auto_ac_test as stock
import ac_test_hud_draws as hud

REFERENCE = 'ac-test-20261221-205841-57012'
SAMPLE = 'ac-test-20261222-033447-52932'
SLOT = np.s_[450:498,112:443]
DIGEST = 'a661503b53a46184cc37795f5c6e261cba531aa476ba8ccfb408041c39f65cc8'
ROWS = {'design':0, 'operation':1}
SHAPE = (1080,1920,3)


def clear(image, gap):
    if image.shape!=SHAPE or image.dtype!=np.uint8:
        return False
    d=image[SLOT].mean(2)-gap
    return bool(np.abs(d).mean()<=3 and (d>20).sum()<=32 and np.abs(d).max()<=50)


def pair(a,b,refs,gap):
    run1,t,u=a
    run2,s,v=b
    if run1!=run2 or t.stage!='OPERATION' or s.stage!=t.stage or s.number!=t.number+1 or (
            s.frame<=t.frame or not 1200<=s.tick-t.tick<=12000):
        return None
    if not clear(u,gap) or not clear(v,gap):
        return None
    name=stock.identify(u,refs)
    if name not in ROWS or stock.identify(v,refs)!=name:
        return None
    for box in stock.boxes(ROWS[name]):
        x,y=stock.crop(u,box),stock.crop(v,box)
        if not stock.readable(x) or not stock.readable(y) or not stock.matches(x,y,.94):
            return None
    return name


def sample(folder,n):
    t=stock.ticket(folder,n,True)
    return (folder,t,stock.read_image(folder/(t.stem+'.ppm')))


def corpus(root,refs,gap):
    result={}
    counts=Counter()
    for path in sorted(root.glob('ac-test-*')):
        if path.name>SAMPLE or not (path/'inspect-001.txt').is_file():
            continue
        prev=None
        pairs=[]
        for n in range(1,13):
            if not (path/f'inspect-{n:03}.txt').is_file():
                break
            now=sample(path,n)
            label=stock.identify(now[2],refs)
            if now[1].stage=='OPERATION':
                assert label in ROWS and clear(now[2],gap), (path,n,label)
                counts['root_frames']+=1
            else:
                counts['other_frames']+=1
            if prev is not None:
                kind=pair(prev,now,refs,gap)
                if kind:
                    pairs.append((n,kind))
                    counts[kind+'_pairs']+=1
                if now[1].stage!='OPERATION' or prev[1].stage!='OPERATION':
                    assert kind is None
                    counts['other_pairs_rejected']+=1
            prev=now
        result[path.name]=pairs
    assert result[SAMPLE]==[(2,'design'),(4,'operation')]
    assert result['ac-test-20261222-015525-53484']==[(2,'design')]
    assert result['ac-test-20261221-210946-60220']==[(2,'design')]
    assert result[REFERENCE]==[(3,'operation'),(4,'operation')]
    assert result['ac-test-20261221-200423-13832']==[]
    counts['complete_runs']=sum([kind for n,kind in items]==['design','operation']
                                for items in result.values())
    counts['recordings']=len(result)
    return dict(counts=counts,pairs=result)


def reject(folder,refs,gap):
    a,b=sample(folder,3),sample(folder,4)
    run,t,x=b
    tests=[(run,replace(t,**override),x) for override in (
        dict(frame=a[1].frame),dict(number=5),dict(tick=a[1].tick+1199),
        dict(tick=a[1].tick+12001),dict(stage='AC_TEST'))]
    tests.extend([(run.parent/REFERENCE,t,x),(run,t,x[:-1]),(run,t,x[:,:-1]),
                  (run,t,sample(folder,2)[2]),(run,t,sample(folder,5)[2])])
    for rect,value in [(SLOT,0),(np.s_[465:482,154:279],92),
                       (np.s_[465:482,154:172],210),(np.s_[740:785,90:680],0)]:
        changed=x.copy()
        changed[rect]=value
        tests.append((run,t,changed))
    for i,case in enumerate(tests):
        assert pair(a,case,refs,gap) is None, i
    for n in range(13,43):
        z=sample(folder,n)
        assert stock.identify(z[2],refs) not in ROWS
        assert pair(a,(run,t,z[2]),refs,gap) is None
    return len(tests)+30


def hud_control(folder,refs,gap):
    # ACTUAL combat HUD and draw metadata. Neither plane is a garage sample.
    data=(folder/'display.ac6hud').read_bytes()
    magic,w,h,fmt,frame,present,reads,writes,qpc,freq=struct.unpack_from('<8s7Iqq',data)
    assert (magic,w,h,fmt,present,reads,writes)==(b'AC6DSP01',1920,1080,28,61,1,1)
    assert min(qpc,freq)>0 and len(data)==104+8*w*h
    meta,rows=hud.load(folder/f'hud-passes-{frame}.tsv')
    assert (frame,present,qpc)==(meta['coreFrame'],meta['present'],meta['qpc'])
    writers=hud.ui_writers(meta,rows)
    assert frame>stock.ticket(folder,42,True).frame
    for plane in np.frombuffer(data,np.uint8,offset=104).reshape(2,h,w,4):
        rgb=plane[:,:,:3]
        assert stock.identify(rgb,refs) not in ROWS
        assert not clear(rgb,gap)
    return dict(frame=frame,present=present,qpc=qpc,frequency=freq,rows=len(rows),
                ui_writers=len(writers),rejected_planes=2)


def preview(folder,refs,gap,exe,out,guest):
    events=[sample(folder,n) for n in range(1,5)]
    assert pair(*events[:2],refs,gap)=='design' and pair(*events[2:],refs,gap)=='operation'
    log=(folder/'AC6VR.log').read_text(encoding='utf8',errors='replace')
    for _,t,_ in events:
        assert len(re.findall(rf'Inspection {t.number} ready frame={t.frame} stage=0\b',log))==1
    _,a,design=events[1]
    _,b,operation=events[3]
    payload=f'{folder.name.split("-")[-1]} {a.frame} {b.frame}\n'.encode()
    p=subprocess.run([str(exe.resolve()),'--preview'],capture_output=True,timeout=30,
                     input=payload+design.tobytes()+operation.tobytes(),check=True)
    states=p.stderr.decode('ascii').splitlines()
    assert states==['idle 0','idle 0','selected 1','selected 1','entry 1','entry 2',
                    'selected 1','selected 1','idle 1'],states
    frames=np.frombuffer(p.stdout,np.uint8).reshape((6,)+SHAPE)
    assert np.array_equal(frames[2],frames[4]) and np.array_equal(frames[1],frames[5])
    for i,f in enumerate(frames[:4]):
        diff=(f!=(operation if i else design)).any(2)
        assert diff[SLOT].any()
        diff[450:498,89:444]=False
        if i>=2:
            assert np.median(f[513:561,113:443])<65
            diff[509:565,88:448]=False
            diff[738:786,84:852]=False
        if i==2:
            assert np.median(f[SLOT])>85
        if i==3:
            assert np.median(f[SLOT])<75 and np.median(f[134:182,506:836])>75
            diff[86:738,:1220]=False
        assert not diff.any(),(i,diff.sum())
    out.mkdir(parents=True,exist_ok=False)
    names=['01-design','02-operation','03-coop','04-entry']
    for name,f in zip(names,frames):
        # Lossless serialization of the native C++ output without resampling.
        Image.fromarray(f).save(out/(name+'.png'))
    if guest:
        q=subprocess.run([str(guest.resolve()),'--preview'],capture_output=True,timeout=30,
                         input=design.tobytes()+operation.tobytes(),check=True)
        flow=np.frombuffer(q.stdout,np.uint8).reshape((5,)+SHAPE)
        invited=['05-accept','06-waiting','07-lobby','08-guest','09-ready']
        for name,f in zip(invited,flow):
            diff=(f!=operation).any(2)
            diff[86:738,:1220]=False
            diff[738:786,84:852]=False
            assert not diff.any()
            Image.fromarray(f).save(out/(name+'.png'))
        assert np.median(flow[0,197:245,506:836])>75
        assert np.median(flow[1,197:245,506:836])<65
        assert np.median(flow[2,134:182,506:836])>75
        assert np.median(flow[3,197:245,506:836])>75
        assert (flow[3,214:228,549:563]!=flow[4,214:228,549:563]).any(2).sum()>12
        names.extend(invited)
    return dict(frames=[t.frame for _,t,_ in events],events=states,names=names,
                return_matches=True,slot=[113,450,330,48],resolution=[1920,1080])


def main():
    if not __debug__:
        raise RuntimeError('assertions required')
    parser=argparse.ArgumentParser()
    parser.add_argument('--guest',type=Path)
    for key in ('recordings','exe','out'):
        parser.add_argument('--'+key,type=Path,required=True)
    args=parser.parse_args()
    root=args.recordings
    refs=stock.reference(root/REFERENCE)
    gap=stock.read_image(root/REFERENCE/'inspect-001.ppm')[SLOT]
    assert hashlib.sha256(gap.tobytes()).hexdigest()==DIGEST
    gap=gap.mean(2)
    report=corpus(root,refs,gap)
    folder=root/SAMPLE
    report['additional_rejections']=reject(folder,refs,gap)
    report['combat_control']=hud_control(folder,refs,gap)
    report['preview']=preview(folder,refs,gap,args.exe,args.out,args.guest)
    (args.out/'result.json').write_text(json.dumps(report,indent=2)+'\n',encoding='utf8')
    print(report['counts'],report['additional_rejections'],report['combat_control'],report['preview'])


if __name__=='__main__':
    main()
