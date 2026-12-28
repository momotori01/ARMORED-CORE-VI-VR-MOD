"""Offline gauge command survey. No image exports, gameplay signals or HUD removal."""
import argparse
import csv
import json
import math
from pathlib import Path
import re
import sys
from difflib import SequenceMatcher

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ac_test_distance_probe as probe
import ac_test_gauge_joint as joint

require, HUD, RET = probe.require, probe.HUD, probe.RET
REGIONS = {"ACS": (742,890,1179,908), "BOOST": (1292,904,1463,932)}
NAMES = ("list","ordinal","pso","count","stride","b0","rowByte","x","y","sx","sy")
ROLES = ("EN group", "AP label first", "AP label second", "AP bar first",
         "AP bar second", "AP bar third", "AP digit shadow", "AP digit face")


def signature(row):
    terms = [v for v in row["constantChanges"].split(";") if ":b0.0=" in v]
    if len(terms) == 1:
        match = re.fullmatch(r"0:b0\.0=[1-9]\d*@(\d+):observed:64:0:([0-9a-f]{8}(?::[0-9a-f]{8}){3})", terms[0])
        if match and int(match[1])%256 == 0 and row["cbLimit"] == "0":
            return match[2]
    return None


def shape(r):
    # Deliberately omit list-local object IDs, buffer locations and draw ordinals.
    return tuple(r[k] for k in ("kind","count","instances","stride0","input","vsCB01","psCB01",
                                "rt0WriteMask","depthEnable","stencilEnable","blend"))


def compare(base, current):
    # An order-preserving alignment provides a search interval, never a layer identity.
    old, new = [shape(r) for r in base], [shape(r) for r in current]
    result, changed = [], []
    for op, i, j, k, l in SequenceMatcher(None,old,new,autojunk=False).get_opcodes():
        if op != "equal":
            result.append(dict(operation=op,reference=[i+1,j] if i!=j else [],
                               ranks=[k+1,l] if k!=l else [],after_reference=i))
            continue
        for x,y in zip(range(i,j), range(k,l)):
            a,b = signature(base[x]),signature(current[y])
            if a and b and a!=b:
                changed.append(y+1)
    introduced=[rank for h in result if h["ranks"]
                for rank in range(h["ranks"][0],h["ranks"][1]+1)]
    writers=[rank for rank in sorted(set(changed+introduced)) if int(current[rank-1]["rt0WriteMask"])>0]
    return dict(alignment=result,changed_b0=changed,changed_color_writers=writers,
                unresolved_b0=[i for i,r in enumerate(current,1) if not signature(r)])


def regions(body):
    offset = RET["HEADER"].size
    require(len(body) == offset+8*RET["SIZE"] and sys.byteorder=="little","bad dual size")
    plane = memoryview(body)[offset:].cast("I")
    result = {}
    for name,(x0,y0,x1,y1) in REGIONS.items():
        black,white=set(),set()
        for y in range(y0,y1):
            for i in range(1920*y+x0,1920*y+x1):
                if plane[i]: black.add(i)
                if plane[i+RET["SIZE"]] != 0xffffffff: white.add(i)
        cells = black | white
        result[name]=dict(window=[x0,y0,x1,y1], black=len(black),white=len(white),union=len(cells),
                          extent=RET["bounds"](cells) if cells else None,
                          state="occupied-unclassified" if cells else "blank")
    return result


def origins(path, core, qpc, matched, total, group):
    require(path.stat().st_size<=512*1024,"oversized origin file")
    pairs = {(int(r["list"]),int(r["ordinal"])):(i,r) for i,r in enumerate(group,1)}
    require(len(pairs)==len(group),"duplicate draw")
    result=[]
    with path.open(encoding="ascii",newline="") as stream:
        require(stream.readline().rstrip("\r\n") ==
                f"# coreFrame={core}\tqpc={qpc}\tmatched={int(matched)}\trows={total}", "origin frame or QPC")
        rows=csv.DictReader(stream,delimiter="\t",strict=True)
        require(rows.fieldnames==list(NAMES),"origin schema")
        prev=(0,0,-1)
        for n,r in enumerate(rows,1):
            require(n<=384 and None not in r and None not in r.values(),"incomplete origin row")
            key=int(r["list"]),int(r["ordinal"])
            offset=int(r["rowByte"])
            require((*key,offset)>prev and offset in (0,32),"origin order")
            prev=(*key,offset)
            if key not in pairs: continue
            rank,source=pairs[key]
            require((r["pso"],r["count"],r["stride"],r["b0"]) ==
                    (source["pso"],source["count"],source["stride0"],signature(source)), "unmatched origin")
            x,y,sx,sy=(float(r[k]) for k in NAMES[-4:])
            require(all(math.isfinite(v) for v in (x,y,sx,sy)) and sx and sy,"invalid origin")
            hints=[name for name,(a,b,c,d) in REGIONS.items() if a<=x<c and b<=y<d]
            result.append(dict(rank=rank,ordinal=key[1],row=offset,x=x,y=y,sx=sx,sy=sy,hints=hints))
    return result


def survey_candidates(log, rows, observed):
    """Report what could evade the dual capture. Origin hints never qualify as ownership."""
    events = re.findall(r"\[hud\] draw-stream events registered [^\r\n]*", log)
    match = re.fullmatch(r"\[hud\] draw-stream events registered \(mode=quad target=auto firstDraw=(\d+)\)",
                         events[0]) if len(events)==1 else None
    skip = int(match[1]) if match and "[hud] FirstDraw ->" not in log else None
    result = []
    for h in observed or ():
        rank = h["rank"]
        r = rows[rank-1]
        if int(r["rt0WriteMask"]) == 0:
            continue
        x, y = h["x"], h["y"]
        for name, (l,t,u,b) in REGIONS.items():
            # Small rounding errors at integer boundaries are common. This
            # does not change the exact windows or the measured pixel counts.
            edge = (r["kind"] in ("draw","indexed") and r["count"]=="6" and r["stride0"]=="12" and
                    abs(y-t)<=.001 and l<=x<u and 0<h["sx"]<=u-x+.001 and
                    0<h["sy"]<=b-t+.001)
            if name in h["hints"] or edge:
                result.append(dict(rank=rank, ordinal=int(r["ordinal"]), region=name, row=h["row"],
                                   origin=[x,y], match="inside" if name in h["hints"] else "top-edge",
                                   skipped_by_config=None if skip is None else rank<=skip))
    return dict(first_draw=skip, candidates=result, ownership=False)


def load(folder):
    core,qpc=probe.display_stamp(folder/"display.ac6hud")
    log_path=folder/"AC6VR.log"
    require(log_path.stat().st_size<=32*1024*1024, "oversized log")
    log=log_path.read_text(encoding="utf-8-sig",errors="replace")
    require(re.findall(r"AC TEST directory created: (\S+)",log)==[folder.name] and
            re.findall(r"AC TEST matched dual HUD core=(\d+) present=61 qpc=(\d+)",log)==[(str(core),str(qpc))]
            and "AC TEST display: saved" in log,"wrong session")
    meta,rows=HUD["load"](folder/f"hud-passes-{core}.tsv")
    require(meta["qpc"]==qpc and meta["matched"]==1 and meta["present"]==61,"unmatched HUD")
    group=[r for _,r in HUD["ui_writers"](meta,rows)]
    later,follow=RET["eligibility_group"](folder,log,core,qpc)
    with (folder/f"hud-eligibility-{later}.tsv").open(encoding="ascii") as f:
        m=dict(x.split("=") for x in f.readline()[2:].strip().split("\t"))
    observed=[]
    for frame,stamp,matched,total,records in ((core,qpc,1,len(rows),group),
                                             (later,int(m["qpc"]),0,int(m["rows"]),follow)):
        path=folder/f"gauge-origins-{frame}.tsv"
        receipt=f"AC TEST gauge origins core={frame} qpc={stamp} matched={matched} saved=1 removed=0"
        if path.exists() or receipt in log:
            require(log.count(receipt)==1, "missing or duplicate origin receipt")
            observed.append(origins(path,frame,stamp,matched,total,records))
        else: observed.append(None)
    info=dict(frame=core,qpc=qpc,writes=len(group),followup=later,
              regions=regions((folder/"display.ac6hud").read_bytes()),
              measured_origins=observed[0],followup_origins=observed[1],
              capture_survey=survey_candidates(log,group,observed[0]),
              followup_survey=survey_candidates(log,follow,observed[1]),
              followup_changes=compare(group,follow))
    return info,group


def audit(reference, folder):
    ref,base=load(reference)
    measured=joint.audit(reference)
    packet=(reference/"gauge-joint.ac6probe").read_bytes()
    history,ranks=joint.decode(packet,(ref["frame"],ref["qpc"],int(base[22]["list"])))
    require(all(not item["union"] for item in ref["regions"].values()),"reference status windows not empty")
    controls=[]
    for i,(n,name) in enumerate(zip(joint.RANKS,ROLES)):
        ids=set(ranks[n])
        controls.append(dict(first=n,last=joint.RANKS[i+1]-1 if i<7 else 32,
                             role=name,events=len(ids),box=RET["bounds"](ids)))
    require(sum(c["events"] for c in controls)==measured["events"],"event count")
    subject,rows=load(folder)
    delta=compare(base,rows)
    # Rank evidence only. A new draw can also be a weapon, objective, enemy or menu.
    candidates=[]
    hints={item["rank"] for item in (subject["measured_origins"] or []) if item["hints"]}
    for rank in sorted(hints | set(delta["changed_color_writers"])):
        r=rows[rank-1]
        if int(r["rt0WriteMask"])<=0: continue
        candidates.append(dict(rank=rank,ordinal=int(r["ordinal"]),command_list=int(r["list"]),
                               kind=r["kind"],count=int(r["count"]),stride=int(r["stride0"]),
                               b0=signature(r),origin_hint=rank in hints))
    return dict(reference=ref["frame"],control_intervals=controls,locations=len(history),events=measured["events"],
                changed_or_hinted=candidates,
                sample=subject,changes=delta,ACS=None,BOOST=None,exclusive=False,suppress=False)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference",type=Path,help="Verified joint capture with both status windows blank")
    parser.add_argument("folder",type=Path)
    args=parser.parse_args()
    try:
        print(json.dumps(audit(args.reference,args.folder),indent=2))
    except (OSError,ValueError,IndexError,KeyError,TypeError,csv.Error) as e:
        parser.error(str(e))
