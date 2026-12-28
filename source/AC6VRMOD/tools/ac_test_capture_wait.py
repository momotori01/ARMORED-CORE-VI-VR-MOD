"""Retrospective CAPTURE -> next image timing. No control or live route imports."""
import argparse
import json
import os
from pathlib import Path
import re
from statistics import median

DAY=86_400_000
HEADER=re.compile(r'^([0-9]{2}):([0-9]{2}):([0-9]{2}):([0-9]{3})\s+\[\s*\d+\]\s+\| \w+\s+\| (.*)$')
NAME=re.compile(r'ac-test-[0-9]{8}-[0-9]{6}-([1-9][0-9]{0,9})')


def require(ok,message):
    if not ok:
        raise ValueError(message)


def regular(path,limit):
    require(not path.is_symlink() and path.is_file() and 0<path.stat().st_size<=limit,
            'missing/invalid '+path.name)
    return path


def delta(a,b):
    """Signed wall-clock offset for a short closed session spanning at most one midnight."""
    return (a-b+DAY//2)%DAY-DAY//2


def parse(text,session):
    result=[]
    anchors={}
    closed=[]
    native={}
    origins=[]
    for line in text.splitlines():
        m=HEADER.fullmatch(line)
        if not m:
            continue
        h,minute,s,ms=map(int,m.groups()[:4])
        require(h<24 and minute<60 and s<60,'invalid log time')
        wall=((h*60+minute)*60+s)*1000+ms
        event=m[5]
        if event.startswith('AC TEST directory created: '):
            origins.append(event.split(': ',1)[1])
        if row:=re.fullmatch(r'Inspection (\d+) ready frame=(\d+) stage=(\d+)',event):
            n,frame,stage=map(int,row.groups())
            require(not closed and n==len(result)+1 and n<=80 and
                    frame>(result[-1][1] if result else 0),'invalid frame sequence')
            result.append((n,frame,stage,wall))
        if a:=re.fullmatch(r'Core layout candidate=\d+ sample=(\d+) frame=(\d+)',event):
            key=tuple(map(int,a.groups()))
            require(key not in anchors,'duplicate draw anchor')
            anchors[key]=wall
        if end:=re.fullmatch(r'Inspection closed after (\d+) images',event):
            closed.append((int(end[1]),wall))
        if stop:=re.fullmatch(r'Inspection trainer stopped (?:on stale or changed game image |image=)'
                             r'(\d+) reason=([a-z-]+) .*',event):
            native[int(stop[1])]=stop[2]
    require(origins==[session] and text.count('AC TEST OPERATION route,')==1,'session mismatch')
    require(len(closed)==1 and result and closed[0][0] in (len(result),len(result)+1),
            'closed inspection required')
    return result,closed[0],anchors,native


def draw_clock(folder,anchors):
    """Align core-draw relative ms using sample + frame, never a ticket clock or file time."""
    samples=[]
    with regular(folder/'core-draw.csv',64<<20).open('rb') as stream:
        require(stream.readline().startswith(b'sample,frame,ms,'),'unknown draw schema')
        for line in stream:
            stamp=tuple(map(int,line.split(b',',3)[:3]))
            if samples and stamp==samples[-1]:
                continue
            n,f,ms=stamp
            require(n>0 and f>0 and ms>=0 and (not samples or
                    (n>samples[-1][0] and f>samples[-1][1] and ms>=samples[-1][2])),
                    'invalid draw clock')
            samples.append(stamp)
    return align(samples,anchors)


def align(samples,anchors):
    offsets=[(anchors[n,f]-ms)%DAY for n,f,ms in samples if (n,f) in anchors]
    if len(offsets)<2:return None
    unwrapped=[delta(x,offsets[0]) for x in offsets]
    spread=max(unwrapped)-min(unwrapped)
    if spread>25:return None
    origin=(offsets[0]+round(median(unwrapped)))%DAY
    return origin,spread,len(offsets),samples


def changed(path):
    """Optional Windows file change time, not a guaranteed rename timestamp."""
    if os.name!='nt':return None
    import ctypes
    import msvcrt
    get=ctypes.WinDLL('kernel32',use_last_error=True).GetFileInformationByHandleEx
    get.argtypes=(ctypes.c_void_p,ctypes.c_int,ctypes.c_void_p,ctypes.c_uint)
    get.restype=ctypes.c_int
    info=(ctypes.c_int64*5)()
    with path.open('rb') as stream:
        if not get(msvcrt.get_osfhandle(stream.fileno()),0,info,ctypes.sizeof(info)):
            return None
    return (info[3]-116444736000000000)//10000


def ticket(folder,entry):
    number,frame,stage,wall=entry
    stem=f'inspect-{number:03}'
    path=regular(folder/(stem+'.txt'),96)
    m=re.fullmatch(rb'([1-9]\d*)\n([1-9]\d*)\n([A-Z_]+)\n',path.read_bytes())
    require(m and int(m[1])==frame and int(m[2])<2**64,'ticket frame mismatch')
    name=m[3].decode('ascii')
    require((name=='OPERATION' and stage==0) or (name=='AC_TEST' and stage==1) or
            (name in ('AC_TEST_SELECT_YES','AC_TEST_CONFIRM') and stage==2) or
            (stage==3 and (name=='LOCKED' or name.startswith('TRAINER_'))),'ticket stage mismatch')
    return int(m[2]),name,path


def progress(clock,wall,after,end,frame):
    if not clock:return None
    origin,spread,count,samples=clock
    # Leave margin on both sides for wall-time rounding and the sampled anchors.
    hits=[(f,delta(origin+ms,wall)) for n,f,ms in samples
          if f>frame and after+30<delta(origin+ms,wall)<end-30]
    if len(hits)<2:return None
    intervals=[b[1]-a[1] for a,b in zip(hits,hits[1:])]
    return dict(anchors=count,spread_ms=spread,count=len(hits),first=hits[0],last=hits[-1],
                frame_delta=hits[-1][0]-hits[0][0],max_sample_gap_ms=max(intervals),
                covered=hits[0][1]-after<1000 and end-hits[-1][1]<1000 and max(intervals)<1000)


def classify(*,stop,timeout,next_ready,began,request,used_ms,wait,samples,locked):
    if stop:return 'native-'+stop
    if next_ready:return 'next-image-ready'
    if began:return 'next-image-started'
    if request!='CAPTURE':return 'no-passive-request'
    if not timeout:return 'other-stop'
    if not locked:return 'outside-entry'
    if used_ms is None or not (0<=used_ms<5000):return 'unverified-request-time'
    if wait is None or not 9800<=wait<=10500:return 'other-deadline'
    if not samples or not samples['covered']:return 'insufficient-present-evidence'
    # The LOCKED path increments its image number before starting the dump.
    # Foreground is checked in Settle, but its result wasn't logged here.
    return 'settle-with-present-progress'


def review(folder,number=None):
    session=NAME.fullmatch(folder.name)
    require(session and folder.is_dir() and not folder.is_symlink(),'dedicated archive required')
    text=regular(folder/'AC6VR.log',32<<20).read_text(encoding='utf8',errors='replace')
    ready,closed,anchors,native=parse(text,folder.name)
    n=number if number is not None else len(ready)
    require(1<=n<=len(ready),'missing inspection')
    entry=ready[n-1]
    _,frame,_,wall=entry
    tick,stage,path=ticket(folder,entry)
    stamp=path.stat().st_mtime_ns//1000000
    from datetime import datetime
    dt=datetime.fromtimestamp(stamp//1000)
    match_clock=abs(delta(((dt.hour*60+dt.minute)*60+dt.second)*1000+stamp%1000,wall))<=25
    request_path=folder/f'inspect-{n:03}-{tick}.req.used'
    files=list(folder.glob(f'inspect-{n:03}-*.req.used'))
    require(not files or files==[request_path],'mixed or ambiguous request')
    request='absent'
    written=used=None
    if files:
        data=regular(request_path,96).read_bytes().rstrip(b'\r\n')
        request='CAPTURE' if data==b'CAPTURE' else 'non-capture'
        if match_clock:
            queued=request_path.stat().st_mtime_ns//1000000-stamp
            change=changed(request_path)
            if 0<=queued<=delta(closed[1],wall):
                written=queued
                if change and queued<change-stamp<=delta(closed[1],wall):
                    used=change-stamp
    err=folder/'auto-ac-test-error.json'
    timeout=False
    entry_wait=False
    wait=None
    if err.exists() and n==len(ready):
        e=json.loads(regular(err,4096).read_bytes())
        require(e.get('pid')==int(session[1]) and e.get('latest_image')==n,'error file mismatch')
        timeout=e.get('reason')=='inspection stopped or timed out'
        entry_wait=(timeout and stage=='LOCKED' and n<40 and e.get('requests_used')==n and
                    len(list(folder.glob('*.req.used')))==n and not any(folder.glob('*.req')) and
                    not any(folder.glob('ac-test.start*')) and 'AC TEST recording accepted' not in text)
        if timeout and written is not None and type(e.get('time_ns')) is int:
            wait=e['time_ns']//1000000-stamp-written
    gap=wall_gap=None
    if n<len(ready):
        nt,_,_=ticket(folder,ready[n])
        gap=nt-tick
        wall_gap=delta(ready[n][3],wall)
        require(gap>0 and wall_gap>0,'discontinuous ticket clock')
        # The current frame's tick precedes file close + ready log. They
        # need not advance by the same amount if publication itself stalls.
        if used is not None and used>wall_gap:used=None
    began=closed[0]>n or (folder/f'inspect-{n+1:03}.ppm').exists()
    window=None
    stop=folder/'inspect.stop'
    if entry_wait and not began and request=='CAPTURE' and stop.is_file() and not stop.is_symlink() and match_clock:
        elapsed=stop.stat().st_mtime_ns//1000000-stamp
        if (used is not None and wait is not None and used+1200<elapsed and
                0<=elapsed-written-wait<500 and 0<=delta(closed[1],wall)-elapsed<500):
            window=progress(draw_clock(folder,anchors),wall,used+1200,elapsed,frame)
    result=classify(stop=native.get(n),timeout=timeout,next_ready=gap is not None,began=began,
                    request=request,used_ms=used,wait=wait,samples=window,locked=entry_wait)
    return dict(image=n,frame=frame,stage=stage,request=request,write_age_ms=written,
                change_age_ms=used,deadline_from_write_ms=wait,
                next_ticket_gap_ms=gap,next_ready_gap_ms=wall_gap,
                publication_skew_ms=wall_gap-gap if gap is not None else None,
                closed_count=closed[0],progress=window,
                diagnosis=result,focus_loss_logged=native.get(n)=='focus',
                scope='archive only; file change is a timing proxy')


if __name__=='__main__':
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument('archive',type=Path)
    cli.add_argument('--image',type=int)
    args=cli.parse_args()
    try:print(json.dumps(review(args.archive,args.image),indent=2))
    except (ValueError,OSError,IndexError) as exc:cli.exit(2,f'capture timing unavailable: {exc}\n')
