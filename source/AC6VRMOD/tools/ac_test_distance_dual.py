"""Diagnostic join for the four AC TEST rank 110/111 packets.

Return samples only when both input backgrounds have a complete command
history. The final HUD is a veto; neither colours nor masks are read from it.
No live actor, stereo visibility or suppression authority is ever implied.
"""
import json
from pathlib import Path
import re
import runpy
import struct
import sys

D = runpy.run_path(str(Path(__file__).with_name("ac_test_distance_probe.py")))
R, require = D["RET"], D["require"]
H, P = D["HEADER"], D["PAIR"]


def decode(data, white, rank, identity):
    require(H.size < len(data) <= H.size+4096*P.size, "bad packet length")
    core, stamp, command = identity
    tag, frame, present, serial, w, h, order, count, qpc, mask = H.unpack_from(data)
    require((tag, frame, present, serial, w, h, order, qpc) ==
            (b"AC6WHT01" if white else b"AC6DST01", core, 61, command, 1920, 1080, rank, stamp),
            "packet stamp, plane or order")
    require(count and len(data) == H.size+count*P.size, "packet counters")
    rows = list(P.iter_unpack(memoryview(data)[H.size:]))
    indexes = [i for i, a, b in rows if a != b]
    require(indexes == sorted(set(indexes)) and len(indexes) == count and
            R["key"](indexes) == f"{mask:016x}", "packet mask or order")
    return {i: (a,b) for i,a,b in rows}


def join(records, read, *, expected_bounds=None):
    a,b,c,d = records
    require(not a.keys() & b.keys(), "ambiguous black contribution")
    support = set().union(a, b, c, d)
    require(support and len(support) <= 4096, "empty or oversized footprint")
    if expected_bounds is not None:
        require(R["bounds"](a) == expected_bounds, "bracket span")
    report = dict(black=[len(a),len(b)], white=[len(c),len(d)], union=len(support),
                  white_only=len(support-a.keys()-b.keys()), black_only=len(support-c.keys()-d.keys()),
                  nonclear_black=0, nonclear_white=0, later_change=0, other_inside=0,
                  endpoint_error=0, allowed=False, removed_from_hud=False, warp_ready=False)
    result = {}
    def compose(first,second,i,clear):
        x,y = first.get(i,(clear,clear))
        u,v = second.get(i,(y,y))
        if i in first:
            require(y==u, "inconsistent command boundary")
        return x if i in first else u, v
    for i in sorted(support):
        under,source = compose(a,b,i,0)
        prior,lit = compose(c,d,i,0xffffffff)
        report["nonclear_black"] += under!=0
        report["nonclear_white"] += prior!=0xffffffff
        report["later_change"] += read(i)!=(source,lit)
        t = lit>>24
        error = max(abs(min(255,((source>>k)&255)+t)-((lit>>k)&255)) for k in (0,8,16))
        report["endpoint_error"] = max(report["endpoint_error"],error)
        require(not (source>>24), "unexpected black alpha")
        result[i]=(source | ((255-t)<<24),lit,1 if i in b else 2 if i in a else 3)
    left,top,right,bottom = R["bounds"](a)
    require((right-left)<=80 and (bottom-top)<=24 and R["bounds"](support)==(left,top,right,bottom),
            "not a single distance tile")
    for y in range(top,bottom):
        for x in range(left,right):
            i=y*1920+x
            if i not in support and read(i)!=(0,0xffffffff):
                report["other_inside"]+=1
    if (not any(report[k] for k in ("nonclear_black","nonclear_white","later_change","other_inside","black_only"))
            and report["endpoint_error"]<=1):
        report["warp_ready"]=True
        return report, result
    return report, {}


def audit(folder):
    session = D["audit"](folder)
    require(session["verified_probe"] and not session["nonzero_before"] and not session["later_changes"],
            "unverified distance data")
    frame,qpc,command=session["frame"],session["qpc"],session["command"]["command_list"]
    identity=(frame,qpc,command)
    def readfile(name,white,rank):
        path=folder/name
        require(path.stat().st_size<=H.size+4096*P.size,"oversized source")
        return decode(path.read_bytes(),white,rank,identity)
    a=readfile("distance-110.ac6probe",False,110)
    b=readfile("distance.ac6probe",False,111)
    c=readfile("distance-110-white.ac6probe",True,110)
    d=readfile("distance-111-white.ac6probe",True,111)
    text=(folder/"AC6VR.log").read_text(encoding="utf-8-sig",errors="replace")
    receipt=(f"AC TEST white distance core={frame} qpc={qpc} list={command} mask110={R['key'](c)} "
             f"changed110={len(c)} mask111={R['key'](d)} changed111={len(d)} saved=1 removed=0")
    require(text.count(receipt)==1 and text.count("AC TEST white distance core=")==1,"white receipt")
    require(text.count(f"AC TEST distance preceding core={frame} qpc={qpc} list={command} rank=110 saved=1 removed=0")==1,
            "missing preceding publication")
    block=(f"mask110={R['key'](a)} changed110={len(a)} rgb110={len(a)} alpha110=0 "
           f"box110={','.join(map(str,R['bounds'](a)))} mask111={R['key'](b)}")
    require(text.count(block)==1,"black receipt")
    data=(folder/"display.ac6hud").read_bytes()
    final=memoryview(data)[R["HEADER"].size:].cast("I")
    require(len(final)==2*R["SIZE"],"bad final")
    info,points=join((a,b,c,d),lambda i:(final[i],final[R["SIZE"]+i]))
    info.update(frame=frame,qpc=qpc,command=command,observed_bounds=R["bounds"](a))
    return info,points


if __name__=="__main__":
    try:
        result,_=audit(Path(sys.argv[1]))
        print(json.dumps(result,indent=2))
        sys.exit(0 if result["warp_ready"] else 1)
    except (OSError,ValueError,TypeError,IndexError,KeyError,struct.error) as exc:
        print(json.dumps(dict(warp_ready=False,allowed=False,error=str(exc))))
        sys.exit(2)
