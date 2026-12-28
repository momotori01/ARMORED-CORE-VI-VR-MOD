"""Synthetic file-format fixtures and recorded negative controls. No live sampling."""
import argparse
from pathlib import Path
import shutil
import sys
import numpy as np

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import garage_hud_review as check
from garage_hud_review import stock,hud


def rejected(fn):
    try:
        fn()
    except ValueError:
        return
    raise AssertionError('unexpected acceptance')


def after_load(op,refs,line):
    # The candidate stays on image 2. Only its corroborating image changes.
    initial=op/'inspect-001.ppm'
    first=initial.read_bytes()
    third=op/'inspect-003.ppm'
    third.write_bytes(first)
    blank=stock.HEADER+bytes(1920*1080*3)
    initial.write_bytes(blank)
    (op/'inspect-003.txt').write_bytes(b'4780\n16810200\nOPERATION\n')
    tickets=[stock.ticket(op,i) for i in (1,2,3)]
    for ticket,command in zip(tickets,('CAPTURE','CAPTURE',stock.garage_command(0))):
        (op/(ticket.request+'.used')).write_text(command,encoding='ascii')
    prefix='[  19] | INFO  | '
    events=['AC TEST directory created: '+op.name,'Inspection 1 ready frame=4720 stage=0',line.strip(),
            'Inspection 2 ready frame=4753 stage=0','Inspection 3 ready frame=4780 stage=0',
            'Inspection accepted one step on frame 4780 stage=0']
    log=''.join(prefix+s+'\n' for s in events)
    record=op/'AC6VR.log'
    record.write_text(log,encoding='ascii')
    report=check.commands(op,refs)
    assert (report['frame'],report['measured_image'],report['confirmed_images'])==(4753,2,[2,3])
    assert 'ui_writers' not in report and 'unconfirmed_chain' in report
    for bad in (log.replace('frame 4780','frame 4753'),log.replace(op.name,'wrong'),
                log.replace(prefix+events[2],'[  20] | INFO  | '+events[2]),
                log.replace(events[3],events[3]+'\nInspection rejected stale or changed game image 4753'),
                log+prefix+events[2]+'\n',log.replace(events[4],events[4].replace('stage=0','stage=1'))):
        record.write_text(bad,encoding='ascii')
        rejected(lambda:check.commands(op,refs))
    record.write_text(log,encoding='ascii')
    partial=bytearray(blank)
    pixel=len(stock.HEADER)+3*(125*1920+99)
    partial[pixel:pixel+3]=b'\xff'*3
    for path,bad in ((initial,partial),(op/'inspect-002.ppm',blank),(third,blank),
                     (op/'inspect-003.txt',b'4780\n16808600\nOPERATION\n'),
                     (op/(tickets[1].request+'.used'),b'UP')):
        saved=path.read_bytes()
        path.write_bytes(bad)
        rejected(lambda:check.commands(op,refs))
        path.write_bytes(saved)
    (op/(tickets[1].request+'.used')).unlink()
    rejected(lambda:check.commands(op,refs))


def verify(archive,scratch,fixture):
    refs=stock.reference(archive/'ac-test-20261221-205841-57012')
    sample=archive/'ac-test-20261222-033447-52932'
    src=archive/'core-20261221-190556-55268'
    scratch.mkdir(parents=True,exist_ok=False)
    dual=scratch/src.name
    dual.mkdir()
    shutil.copyfile(src/'garage.ppm',dual/'garage.ppm')
    (dual/'garage-hud-origin.tsv').write_bytes(b'pid\tstockFrame\tqpc\tfrequency\n55268\t3613\t10000000\t10000000\n')
    # A shape fixture for the parser only. Never a measured garage plane.
    shape=(1080,1920,4)
    black=np.zeros(shape,np.uint8)
    black[:,:,:3]=stock.read_image(dual/'garage.ppm')
    dummy=check.HEADER.pack(b'AC6GAR01',1920,1080,28,3673,61,1,1,30000000,10000000,*([1.]*13))
    data=dual/'garage-hud.ac6hud'
    data.write_bytes(dummy+black.tobytes()+bytes([255])*black.size)
    assert check.dual(dual,refs)['menu_confirmed']
    with data.open('r+b') as f:
        f.write(b'AC6DSP01')
    rejected(lambda:check.dual(dual,refs))
    with data.open('r+b') as f:
        f.write(dummy)
        f.truncate(len(dummy)+black.size)
    rejected(lambda:check.dual(dual,refs))
    assert (sample/'display.ac6hud').open('rb').read(8)==b'AC6DSP01'
    op=scratch/sample.name
    op.mkdir()
    for n in (1,2):
        for ext in ('ppm','txt'):
            name=f'inspect-{n:03}.{ext}'
            shutil.copyfile(sample/name,op/name)
    # Use the minimal command census from the CPU test. It contains just one
    # draw, so graph detection must remain unconfirmed.
    text=fixture.read_text(encoding='ascii')
    line=text.splitlines()[0]
    t={k:int(v) for k,v in (item.split('=') for item in line[2:].split('\t'))}
    assert t['coreFrame']==4704 and t['rows']==1
    path=op/'garage-hud-4753.tsv'
    path.write_bytes(text.replace('coreFrame=4704','coreFrame=4753').encode())
    log='Inspection 1 ready frame=4720 stage=0\nInspection 2 ready frame=4753 stage=0\n'
    line=f"Garage command candidate image=2 frame=4753 present={t['present']} qpc={t['qpc']} frequency={t['frequency']} rows=1\n"
    (op/'AC6VR.log').write_text(log+line,encoding='ascii')
    report=check.commands(op,refs)
    assert report['confirmed_images']==[1,2]
    assert 'unconfirmed_chain' in report and 'ui_writers' not in report
    (op/'AC6VR.log').write_text(log,encoding='ascii')
    rejected(lambda:check.commands(op,refs))
    (op/'AC6VR.log').write_text(log+line,encoding='ascii')
    path.write_bytes(text.encode())
    rejected(lambda:check.commands(op,refs))
    path.write_bytes(text.replace('coreFrame=4704','coreFrame=4753').encode())
    after_load(op,refs,line)
    # Real battle graph is tested separately. Never relabel one as a garage.
    meta,rows=hud.load(sample/'hud-passes-10022.tsv')
    assert check.chain(rows,str(meta['back']))==len(hud.ui_writers(meta,rows))==130
    print('PASS synthetic dual planes, original garage, C++ TSV, rejection of combat magic, truncation, mixed frame and log mismatch; combat graph unchanged')


if __name__=='__main__':
    if not __debug__: raise RuntimeError('enable assertions')
    p=argparse.ArgumentParser()
    p.add_argument('recordings',type=Path)
    p.add_argument('scratch',type=Path)
    p.add_argument('fixture',type=Path)
    a=p.parse_args()
    verify(a.recordings,a.scratch,a.fixture)
