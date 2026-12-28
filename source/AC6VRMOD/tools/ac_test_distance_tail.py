"""Offline rank 112 audit. Final black/white HUD values are vetoes only.
Only the sparse files may supply colours for a reconstruction.
"""
import argparse
import json
from pathlib import Path
import re
import struct
import sys
sys.path.insert(0,str(Path(__file__).resolve().parent))
import ac_test_distance_dual as dual

D,R,require=dual.D,dual.R,dual.require
HEADER=struct.Struct("<8s7IqQQ")
CELL=struct.Struct("<5I")
SIZE=1920*1080


def unpack(data,stamp):
    require(HEADER.size<len(data)<=HEADER.size+4096*CELL.size,"rank112 packet size")
    kind,frame,present,serial,w,h,rank,n,qpc,black,white=HEADER.unpack_from(data)
    require((kind,present,w,h,rank)==(b"AC6DIR01",61,1920,1080,112)
            and (frame,qpc,serial)==stamp and len(data)==HEADER.size+n*CELL.size,"rank112 header")
    cells={}
    prev=-1
    for i,a,b,wa,wb in CELL.iter_unpack(memoryview(data)[HEADER.size:]):
        require(prev<i<SIZE and (a!=b or wa!=wb),"rank112 order or unchanged pair")
        cells[i]=(a,b,wa,wb)
        prev=i
    for side,key in ((0,black),(2,white)):
        changed=[i for i,row in cells.items() if row[side]!=row[side+1]]
        require(R["key"](changed)==f"{key:016x}","rank112 position mask")
    return cells


class LaterOverwrite(ValueError):
    """Refusal with position and channel counts, never a replacement image."""
    def __init__(self, report):
        super().__init__("rank112 later overwrite")
        self.report=report


def residual(cells,final):
    require(len(final)==2*SIZE,"wrong dual size")
    sets=[set(),set()]
    counts=[[0]*4 for _ in sets]
    maxima=[[0]*4 for _ in sets]
    prior=endpoint_error=0
    for i,(a,b,wa,wb) in cells.items():
        require(0<=i<SIZE and (a!=b or wa!=wb),"invalid change")
        prior+=a!=0 or wa!=0xffffffff
        for j,k in enumerate((0,8,16,24)):
            # Each colour component is premultiplied. White alpha stores
            # transmission. This check is only meaningful on clear input.
            if a==0 and wa==0xffffffff:
                prediction=min(255,((b>>k)&255)+(wb>>24))
                endpoint_error=max(endpoint_error,abs(prediction-((wb>>k)&255)))
            for side,after in enumerate((b,wb)):
                v=abs(((after>>k)&255)-((final[i+side*SIZE]>>k)&255))
                if v:
                    sets[side].add(i)
                    counts[side][j]+=1
                    maxima[side][j]=max(maxima[side][j],v)
    changed=sets[0]|sets[1]
    return dict(pixels=len(cells),preexisting=prior,clear_endpoint_error=None if prior else endpoint_error,
                changed=len(changed),both=len(sets[0]&sets[1]),untouched=len(cells)-len(changed),
                changed_by_plane=list(map(len,sets)),rgba_changes=counts,max_abs_rgba=maxima,
                bounds=R["bounds"](changed) if changed else None,
                mask=R["key"](changed) if changed else None)


def recompose(cells,final):
    """Require exact equality on both backgrounds, including a non-clear underlay."""
    result=residual(cells,final)
    if result["changed"]:
        raise LaterOverwrite(result)
    return dict(raw_count=len(cells),preexisting=result["preexisting"],final_verified=True,
                clear_backdrop=result["preexisting"]==0)


def receipt(text,stamp):
    frame,qpc,serial=stamp
    lines=re.findall(r"AC TEST distance contribution ([^\r\n]+)",text)
    require(len(lines)==1,"ambiguous contribution")
    parts=lines[0].split()
    values=dict(token.split("=",1) for token in parts)
    require(len(values)==len(parts) and [int(values[k]) for k in ("core","qpc","present","list","rank","removed")]
            ==[frame,qpc,61,serial,112,0],"rank112 clock or command")
    require(values["overlap110"]==values["overlap111"]=="0","overlapping distance contribution")
    return values


def verify_masks(values,black,white):
    both=black|white
    require(0<len(both)==int(values["union"])<=4096,"rank112 pixel count")
    for idx,count,key,box in ((black,"black","mask","box"),(white,"white","whiteMask","whiteBox")):
        bounds=R["bounds"](idx) if idx else (0,0,0,0)
        require(len(idx)==int(values[count]) and R["key"](idx)==values[key] and
                tuple(map(int,values[box].split(",")))==bounds,"rank112 support mismatch")


def verify_bands(text,stamp,indices):
    core,qpc,_=stamp
    groups=[]
    last=-2
    for i in sorted(indices):
        y=i//1920
        if y>last+1: groups.append([])
        groups[-1].append(i)
        last=y
    key=f"core={core} qpc={qpc} rank=112"
    lines=[f"bands {key} count={len(groups)} overflow=0"]
    for j,g in enumerate(groups):
        box=",".join(map(str,R["bounds"](g)))
        lines.append(f"band {key} index={j} box={box} cells={len(g)}")
    require(groups and re.findall(r"AC TEST distance (bands? [^\r\n]+)",text)==lines,
            "rank112 row bands do not match")


def audit(folder):
    info,layer=dual.audit(folder)
    require(info["warp_ready"],"incomplete 110/111 evidence")
    core,qpc,serial=stamp=info["frame"],info["qpc"],info["command"]
    text=(folder/"AC6VR.log").read_text(encoding="utf-8-sig",errors="replace")
    require(re.findall(r"AC TEST directory created: (\S+)",text)==[folder.name] and
            re.findall(r"AC TEST matched dual HUD core=(\d+) present=61 qpc=(\d+)",text)==[(str(core),str(qpc))],
            "incorrect session")
    values=receipt(text,stamp)
    require(text.count("AC TEST distance #112 dual boundary requested")==1,"missing dual boundary")
    meta,rows=D["HUD"]["load"](folder/f"hud-passes-{core}.tsv")
    group=[r for _,r in D["HUD"]["ui_writers"](meta,rows)]
    later,follow=R["eligibility_group"](folder,text,core,qpc)
    for label in ("tail","boundary","probe"):
        require(text.count(f"AC TEST distance {label} core=")==2,"ambiguous command binding")
    for frame,commands in ((core,group),(later,follow)):
        for rank,label in ((110,"boundary"),(111,"probe")):
            row=commands[rank-1]
            expected=(f"AC TEST distance {label} core={frame} list={row['list']} rank={rank} "
                      f"ordinal={row['ordinal']} pso={row['pso']} enable=1 rgb=6,7,0 alpha=0,7,0 logic=-1 atoc=0")
            require(len(re.findall(re.escape(expected)+r"\r?$",text,re.M))==1,"distance PSO mismatch")
        c,e=commands[111:113]
        require(e["list"]==c["list"] and int(e["ordinal"])==int(c["ordinal"])+1 and
                e["kind"]=="indexed" and e["count"]=="60" and e["stride0"]=="12" and
                e["pso"]!=c["pso"] and e["rt"]==c["rt"] and e["dsv"]==c["dsv"] and
                ":observed:64:0:431f7594:59c5a208:c7eb2cf1:03eb17f5" in e["constantChanges"],
                "missing end boundary")
        tail=(f"AC TEST distance tail core={frame} list={c['list']} rank=112 ordinal={c['ordinal']} "
              f"pso={c['pso']} enable=1 rgb=6,7,0 alpha=0,7,0 logic=-1 atoc=0 "
              f"endOrdinal={e['ordinal']} endPso={e['pso']}")
        require(len(re.findall(re.escape(tail)+r"\r?$",text,re.M))==1,"rank112 PSO or tail mismatch")
    final=memoryview((folder/"display.ac6hud").read_bytes())[R["HEADER"].size:].cast("I")
    raw=folder/"distance-112.ac6probe"
    details=dict(raw_count=None,final_verified=False,clear_backdrop=None)
    cells=None
    if raw.exists() or "AC TEST compass pixels " in text:
        require(raw.stat().st_size<=HEADER.size+4096*CELL.size,"oversize receipt")
        cells=unpack(raw.read_bytes(),stamp)
        record=f"AC TEST compass pixels core={core} qpc={qpc} list={serial} cells={len(cells)} saved=1 removed=0"
        require(re.findall(r"AC TEST compass pixels [^\r\n]+",text)==["AC TEST compass pixels enabled=1",record],
                "missing raw receipt")
        black={i for i,(a,b,wa,wb) in cells.items() if a!=b}
        white={i for i,(a,b,wa,wb) in cells.items() if wa!=wb}
        for start,rgb,alpha in ((0,"rgb","alpha"),(2,"whiteRGB","whiteAlpha")):
            delta=[row[start]^row[start+1] for row in cells.values()]
            require(sum(bool(x&0xffffff) for x in delta)==int(values[rgb]) and
                    sum(bool(x>>24) for x in delta)==int(values[alpha]),"channel counts")
    else:
        # F9878 lacks before/after colours. The geometric hypothesis can only
        # corroborate a position key and must never become transferable content.
        require(stamp==(9878,319772721239,13),"unmeasured historical profile")
        require(re.findall(r"AC TEST seat HUD sample [^\r\n]+",text)==[
                "AC TEST seat HUD sample core=9878 elapsed=4547 source=9877 qpc=319772721239 accepted=1"],
                "missing F9878 seat clock")
        black=white={(998+y)*1920+951+x for y in range(16) for x in range(17)
                     if y<2 or y>=14 or x<3 or x>=14 or (y==2 and x<8) or (4<=x<12 and 4<=y<12)}
        require([int(values[k]) for k in ("rgb","alpha","whiteRGB","whiteAlpha")]==[209,0,209,209],
                "historical channel counts")
        # Test the whole heading strip, with no copying of HUD data.
        red={i for i in range(986*1920,1020*1920)
             if (final[i]&255)>max((final[i]>>8)&255,(final[i]>>16)&255)}
        require(red==black and all(final[i+SIZE]!=0xffffffff for i in white),"compass mismatch")
    verify_masks(values,black,white)
    verify_bands(text,stamp,black|white)
    require(not (black|white)&layer.keys(),"rank112 and distance intersect")
    if cells is not None:
        try:
            details=recompose(cells,final)
        except LaterOverwrite as exc:
            exc.report.update(frame=core,qpc=qpc,serial=serial,followup=later,distance=info,
                              final_verified=False,compass_transfer=False,remove=False,live=False)
            raise
    return dict(frame=core,qpc=qpc,followup=later,serial=serial,
                ordinal=[int(r["ordinal"]) for r in group[109:113]],distance=info,
                heading_support=len(black|white),bounds=R["bounds"](black|white),mask=values["mask"],
                overlap=0,raw112=details,live=False,remove=False,world_identity=None)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder",type=Path)
    parser.add_argument("--explain",action="store_true",help="Print channel diagnostics for a refused overlay. Exit remains 2.")
    args=parser.parse_args()
    try: print(json.dumps(audit(args.folder),indent=2))
    except LaterOverwrite as exc:
        if args.explain:
            print(json.dumps(dict(error=str(exc),**exc.report),indent=2))
            sys.exit(2)
        parser.error(str(exc))
    except (ValueError,IndexError,KeyError,TypeError,OSError,struct.error) as exc:parser.error(str(exc))
