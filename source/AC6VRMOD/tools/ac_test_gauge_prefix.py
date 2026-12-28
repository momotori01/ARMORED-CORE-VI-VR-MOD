"""Inspect saved AC TEST gauge evidence. Never arms capture or starts a game."""
import argparse
import csv
import json
from pathlib import Path
import re
import sys

sys.path.insert(0,str(Path(__file__).resolve().parent))
import ac_test_gauge_status as status

require=status.require
PROFILE=(
    ("indexed",228,16,1536,0,"69691905:0973924b:e8e9ce24:260b6c4b"),
    ("draw",6,12,2304,1536,"69691905:7a5aac48:4e1acc83:fe05183d"),
    ("indexed",30,16,64,2048,"698ca891:9ca69c3b:ced70781:bafca3d6"))
EXPECTED=dict(rtCount=1,w=1920,h=1080,fmt=28,back=0,topology=4,base=0,instances=1,firstInstance=0,
              rt0WriteMask=15,depthEnable=0,stencilEnable=0,psoDepthWrite=0,indexSize=2,blend=1,cbLimit=0)
EVENTS=dict(resetSeen=1,eventHistoryInvalid=0,inRenderPass=0,openQueries=0,streamOutputMask=0,
            readOnlyRanges=1,legacyStages=1,readOnlyDS=1,observedChecksPass=1,replayAllowed=0)


def inspect(rows,eligibility):
    require(len(rows)==112,"not the stationary 112-draw profile")
    trio=rows[:3]
    for col in ("list","dsv","rt","ib"):
        require(int(trio[0][col])>0 and all(r[col]==trio[0][col] for r in trio),"split "+col)
    require(len({r["pso"] for r in trio})==3,"unstable shader sequence")
    buffers=set()
    for n,(r,(kind,count,stride,decl,offset,digest)) in enumerate(zip(trio,PROFILE),1):
        require(all(r[k]==str(v) for k,v in EXPECTED.items()),"state mismatch")
        require(int(r["ordinal"])==n and int(r["pso"])>0 and int(r["vb0"])>0 and
                r["kind"]==kind and int(r["count"])==count and int(r["stride0"])==stride and
                r["vsCB01"]==f"sm4-5:{decl}:0" and r["psCB01"]=="sm4-5:0:0","command shape")
        inputs="SV_Position0@0:0:16;"+("COLOR1@0:8:30" if n==2 else "COLOR0@0:8:28;COLOR1@0:12:28")
        require(r["input"]==inputs and status.signature(r)==digest,"vertex or constant profile")
        match=re.search(r"(?:^|;)0:b0\.0=(\d+)@"+str(offset)+r":observed:",r["constantChanges"])
        require(match,"constant location")
        buffers.add(match[1])
        first=int(r["first"])
        if kind=="indexed":
            base=int(r["ibOffset"])
            start=base+2*first
            require(first>=0 and base>=0 and base%2==0 and
                    (int(r["ibBegin"]),int(r["ibEnd"]))==(start,start+2*count)
                    and start+2*count<=int(r["ibCapacity"]),"index range")
        else:
            require(first==0,"direct draw first")
        if eligibility:
            require(all(r[k]==str(v) for k,v in EVENTS.items()),"unsafe witness state")
    require(len(buffers)==1,"different constants")
    return [int(x["first"]) for x in trio]


def verify_config(text):
    entries=re.findall(r"\[hud\] draw-stream events registered [^\r\n]*",text)
    require(entries==["[hud] draw-stream events registered (mode=quad target=auto firstDraw=1)"]
            and "[hud] FirstDraw ->" not in text,"unknown or changed firstDraw")


def events(text,frame,qpc,matched,serial):
    lines=re.findall(r"AC TEST gauge prefix ([^\r\n]+)",text)
    if not lines:
        return None
    records=[]
    keys=("core qpc matched candidates list clearEvents full transparent sameView beforeLastBind "
          "afterLastBind binds inPassOrUnknown invalidOrUnknown overflow readback removed").split()
    require(len(lines)==2,"partial event history")
    for line in lines:
        fields=line.split()
        require(len(fields)==len(keys) and all(re.fullmatch(k+r"=\d+",v) for k,v in zip(keys,fields)),
                "event schema")
        fields={k:int(v.split("=")[1]) for k,v in zip(keys,fields)}
        require(fields["readback"]==fields["removed"]==0,"event observer side effect")
        if fields["matched"]==matched:
            records.append(fields)
    require(len(records)==1,"ambiguous event receipt")
    v=records[0]
    require(v["core"]==frame and v["qpc"]==qpc,"wrong event clock")
    require(v["transparent"]<=v["full"]<=v["clearEvents"]<=8 and
            v["beforeLastBind"]+v["afterLastBind"]<=v["clearEvents"] and
            v["sameView"]<=v["clearEvents"],"impossible event counts")
    if v["candidates"]==1:
        require(v["list"]==serial,"different event list")
    return v


def audit(folder):
    info,group=status.load(folder)
    joint=status.joint.audit(folder)
    frame,qpc=info["frame"],info["qpc"]
    require((joint["frame"],joint["qpc"])==(frame,qpc) and not joint["later_changes"],"joint stamp")
    text=(folder/"AC6VR.log").read_text(encoding="utf-8-sig",errors="strict")
    verify_config(text)
    later,witness=status.RET["eligibility_group"](folder,text,frame,qpc)
    offsets=inspect(group,False)
    confirm=inspect(witness,True)
    with (folder/f"hud-eligibility-{later}.tsv").open(encoding="ascii") as stream:
        meta=dict(v.split("=") for v in stream.readline()[2:].strip().split("\t"))
    hints=[events(text,frame,qpc,1,int(group[0]["list"])),
           events(text,later,int(meta["qpc"]),0,int(witness[0]["list"]))]
    found=[]
    for source in ("measured_origins","followup_origins"):
        origins=info[source]
        if origins is None:found.append(False);continue
        byrank={h["rank"]:h for h in origins if h["row"]==32}
        require(all(n in byrank for n in (1,2,3)),"missing position hypothesis")
        for rank,x,y in ((1,960,899.3),(2,951,890),(3,188,968)):
            require(abs(byrank[rank]["x"]-x)<.001 and abs(byrank[rank]["y"]-y)<.001,"unexpected origin")
        found.append(True)
    return dict(frame=frame,qpc=qpc,witness=later,index_starts=offsets,witness_starts=confirm,
                status_origins=found,profile_matches=True,position_profile=all(found),
                blockers=sorted(set(b for r in witness[:3] for b in r["blockers"].split("|"))),
                event_hints=hints,original_before_proven=False,first_draw=1,
                hardware_enabled=False,replay=False,remove=False,ACS=None,BOOST=None)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder",type=Path)
    try:
        print(json.dumps(audit(parser.parse_args().folder),indent=2))
    except (OSError,ValueError,TypeError,KeyError,IndexError,csv.Error) as exc:
        parser.error(str(exc))
