"""Offline F9878 plus a synthetic, unexported rank 112 packet."""
from pathlib import Path
import sys
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_distance_tail as t


def rejected(fn):
    try: fn()
    except (ValueError, KeyError, OSError): return
    raise ValueError("unexpected acceptance")


def run(folder):
    report=t.audit(folder)
    check=t.require
    check((report["frame"],report["qpc"],report["ordinal"])==(9878,319772721239,[128,129,130,131]) and
          report["distance"]["black"]==[100,440] and report["distance"]["white_only"]==882 and
          not report["raw112"]["final_verified"] and not report["remove"],"wrong historical evidence")
    text=(folder/"AC6VR.log").read_text(encoding="utf-8-sig")
    stamp=(9878,319772721239,13)
    log=("AC TEST distance bands core=9878 qpc=319772721239 rank=112 count=2 overflow=0\n"
         "AC TEST distance band core=9878 qpc=319772721239 rank=112 index=0 box=0,0,5,2 cells=2\n"
         "AC TEST distance band core=9878 qpc=319772721239 rank=112 index=1 box=3,3,4,4 cells=1\n")
    points={4,1920,5763}
    t.verify_bands(log,stamp,points)
    for bad in (log+log,log.replace("overflow=0","overflow=1"),log.replace("cells=2","cells=1"),
                log.replace("3,3,4,4","3,3,4,5"),log.replace("9878","9879")):
        rejected(lambda:t.verify_bands(bad,stamp,points))
    line=next(line for line in text.splitlines() if "AC TEST distance contribution " in line)
    for sample in [text+"\n"+line,line.replace("9878","9887"),line.replace("319772721239","319772721238"),
                   line.replace("overlap110=0","overlap110=1"),line.replace("overlap111=0","overlap111=1")]:
        rejected(lambda:t.receipt(sample,stamp))
    # Two one-sided changes and one genuine overlap with existing ink.
    cells=[(4,0,9,5,5),(19,0,0,0xffffffff,8),(27,99,10,10,11)]
    black=int(t.R["key"]([4,27]),16)
    white=int(t.R["key"]([19,27]),16)
    header=t.HEADER.pack(b"AC6DIR01",51,61,7,1920,1080,112,len(cells),201,black,white)
    payload=b"".join(t.CELL.pack(*v) for v in cells)
    parse=lambda raw:t.unpack(raw,(51,201,7))
    rows=parse(header+payload)
    check(len(rows)==3 and t.HEADER.size==60 and t.CELL.size==20,"format")
    for off in (0,8,12,16,20,24,28,32,36,44,52):
        blob=bytearray(header+payload);blob[off]^=1
        rejected(lambda:parse(blob))
    for data in (payload[:-1],payload+b"0",payload[20:]+payload[:20],payload[:20]*3):
        rejected(lambda:parse(header+data))
    final=memoryview(bytearray(8*t.SIZE)).cast("I")
    for i,(_,b,_,w) in rows.items():final[i]=b;final[i+t.SIZE]=w
    check(t.recompose(rows,final)["preexisting"]==2,"lost underlay")
    final[4]^=1
    rejected(lambda:t.recompose(rows,final))
    print("PASS F9878 masks and exclusion, mixed times, overlap, synthetic black and white, packet faults, later overwrite")


if __name__=="__main__":
    run(Path(sys.argv[1]))
