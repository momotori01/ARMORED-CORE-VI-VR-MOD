"""Offline regression for the observed AC TEST draw stream (61/81 columns).

The result describes recorded commands only. No game object ID, screen
position, replay permission or frame-to-frame identity follows from a match.
"""
import argparse
from collections import Counter
import csv
import json
from pathlib import Path
import re


HEADER = """list ordinal kind rt rtTag w h fmt back rtCount dsv pso blend vs ps input topology
vb0 off0 stride0 vb1 off1 stride1 ib ibOffset indexSize count instances first base firstInstance
src srcOffsetOrSub argStride srcW srcH srcFmt slotLimit geometry vbHeap vbCapacity ibHeap ibCapacity
ibBegin ibEnd vbBegin vbEnd vertexMin vertexMax xyCount minX minY maxX maxY cbLimit constantChanges
vsCB01 psCB01 psoDepthWrite psoStencilMaskWrite boundPixelSRVs""".split()
EXTRA = """stencilEnable depthEnable depthFunc rt0WriteMask
frontFunc frontFail frontDepthFail frontPass frontReadMask frontWriteMask frontRef
backFunc backFail backDepthFail backPass backReadMask backWriteMask backRef
psoStencilOpWrite psoStencilCompareRead""".split()
META = "coreFrame qpc present matched rows dropped back".split()
SLOT = re.compile(r"(\d+)\.(\d+):t(\d+)\.(\d+)=(\d+):(\d+)x(\d+):(\d+)")
POSITION = "SV_Position0@0:0:16"
COLOR = POSITION + ";COLOR0@0:8:28"
LAYOUT = {("draw", "12", POSITION+";COLOR1@0:8:30"): "D",
          ("indexed", "8", POSITION): "P", ("indexed", "12", COLOR): "C",
          ("indexed", "16", COLOR+";COLOR1@0:12:28"): "B",
          ("indexed", "20", COLOR+";TEXCOORD0@0:12:16"): "T"}
# Local profile, measured on PID 30620. Layout + count, xN instances,
# ! for no blending. Removing the 18 candidates yields the PID 62352 control.
PROFILE = """B228 D6 B30 D6 D6 T54 T54 D6 D6 D6
P6! B30 D6 T36 T36 D6 D6 D6 P6! B30
T24 T24 B30 D6 D6 T12 T12 B30 D6 D6
T30 T30 B312 D6 P378 B216 B312 D6 P378 B216
D6 B312 D6 P378 B216 B312 D6 P378! B216 D6
B324 D6 P384 B180 B324 D6 P384 B180 D6 B324
D6 P384 B180 B324 D6 P384! B180 D6 P3 B378
B2304 B1536 B90 D6 D6 D6 T12 T12 D6 D6
D6 T12 T12 D6 D6 D6 T12 T12 D6 D6
D6 T12 T12 B684 B750 B30x4 C30 B72 D6 D6
D6 P3 C30 P3 C30 B60 D6 P3 C30 B114
T24 B102 C60 D6 P87! B2760 D6 P87! B360 T6
T6 B108 D6 T6 T6 D6 D6 T6 T6 D6""".split()
WINDOW = range(94,113)
ADDED = tuple(i for i in WINDOW if i != 96)
STENCIL = (101,102,103,104,105,107,108,109)
VS_BYTES = (1536,1536,1536,64,768,2304,2304,768,32,96,32,96,64,768,32,96,1536,64,1536)
PS_B1 = (101,102,104,107,108)
# Per-slot shape and format distinguish equal geometry, including 99/100.
TEXTURE = {(1024,1024,98):"A", (224,96,28):"B", (96,64,28):"C",
           (2048,2048,61):"D", (2048,1024,98):"E", (128,448,28):"F"}
TAIL = "CAAA AAAD AAAD AAAD AADE AADE ADED ADED ADED ADED DEDD DEDD EDDF".split()
EARLY = "ABBB ABBB ABBB ABBB BBBC BCCC".split()+TAIL
LATE = "ABCA ABCA ABCA ABCA BCAA BCAA".split()+TAIL


def require(ok, why):
    if not ok:
        raise ValueError(why)


def load(path):
    name = re.fullmatch(r"hud-passes-(\d+)\.tsv", path.name)
    require(name and path.stat().st_size <= 8*1024*1024, "expected completed HUD TSV")
    with path.open(encoding="ascii", newline="") as stream:
        line = stream.readline().rstrip("\r\n")
        require(line.startswith("# "), "missing metadata")
        pairs = [s.split("=") for s in line[2:].split("\t")]
        require([p[0] for p in pairs] == META, "metadata schema")
        meta = {k:int(v) for k,v in pairs}
        require(meta["coreFrame"] == int(name[1]), "wrong frame")
        rd = csv.DictReader(stream, delimiter="\t", quoting=csv.QUOTE_NONE, strict=True)
        require(rd.fieldnames in (HEADER,HEADER+EXTRA), "unsupported HUD schema")
        rows = list(rd)
        require(all(None not in r and None not in r.values() for r in rows), "incomplete draw")
    return meta, rows


def slots(row):
    result = {}
    for item in row["boundPixelSRVs"].split(";"):
        match = SLOT.fullmatch(item)
        require(match, "malformed binding")
        root,offset,reg,space,resource,w,h,fmt = map(int,match.groups())
        require((reg,space) not in result, "ambiguous register")
        result[reg,space] = (resource,(w,h,fmt),root,offset)
    return result


def source(row, reg, fmt):
    rid,shape,_,_ = slots(row)[reg,0]
    require(rid and shape == (1920,1080,fmt), "unresolved input")
    return str(rid)


def ui_writers(meta, rows):
    """Follow final t1 and intermediate t0. Keep row indices across all lists."""
    require(len(rows)==meta["rows"] and 0<len(rows)<=1024 and meta["dropped"]==0,
            "incomplete frame")
    require(min(meta["coreFrame"],meta["qpc"],meta["back"])>0 and
            meta["present"] in (4,60,61) and meta["matched"]==int(meta["present"]==61),
            "unexpected capture stage")
    previous = (0,0)
    targets = {}
    for index,r in enumerate(rows,1):
        pos = (int(r["list"]),int(r["ordinal"]))
        require(pos>previous and min(pos)>0, "unordered command stream")
        previous = pos
        require(str(int(r["rt"]))==r["rt"] and int(r["rt"])>0 and
                r["back"]==str(int(int(r["rt"])==meta["back"])), "invalid target")
        targets.setdefault(r["rt"],[]).append((index,r))

    def single(target, fmt, limit):
        writers = targets.get(target,())
        require(len(writers)==1, "ambiguous producer")
        index,r = writers[0]
        require(index<limit and r["kind"]=="draw" and r["rtCount"]=="1" and
                (r["w"],r["h"],r["fmt"])==("1920","1080",fmt), "unexpected producer")
        return index,r

    last,final = single(str(meta["back"]),"24",len(rows)+1)
    require(final["ps"]=="GXSimple_BlendUI_SDR2SDR_F.ppo.pdb","unexpected final shader")
    post,layer = single(source(final,1,28),"28",last)
    _,scene = single(source(final,0,24),"24",last)
    require(scene["ps"]=="ToneMap_PostOETFPS.ppo.pdb", "unknown scene")
    target = source(layer,0,28)
    require(len({final["rt"],scene["rt"],layer["rt"],target})==4,"aliased target")
    group = targets.get(target,[])
    require(group and group[-1][0]<post, "missing or late HUD")
    return group


def shape(r):
    require((r["w"],r["h"],r["fmt"],r["rtCount"],r["topology"],r["stride1"])==
            ("1920","1080","28","1","4","0") and r["blend"] in ("0","1") and
            not r["vs"] and not r["ps"] and r["slotLimit"]=="0" and
            int(r["dsv"])>0 and int(r["pso"])>0 and int(r["vb0"])>0 and
            r["count"].isdigit() and r["instances"].isdigit() and
            (r["kind"]!="indexed" or (r["indexSize"]=="2" and int(r["ib"])>0)), "unknown HUD layout")
    prefix = LAYOUT[r["kind"],r["stride0"],r["input"]]
    return (prefix+r["count"]+("x"+r["instances"] if r["instances"]!="1" else "")+
            ("!" if r["blend"]=="0" else ""))


def texture_key(r):
    table = slots(r)
    require(len(table)==4, "incomplete UI descriptors")
    key = ""
    for i in range(4):
        rid,dimensions,root,binding = table[i,0]
        require(rid and min(dimensions)>0 and (root,binding)==(2,i), "unresolved UI binding")
        key += TEXTURE.get(dimensions,"?")
    return key


def extra(r):
    # Preserve the optional diagnostics without assigning a write outcome.
    if EXTRA[0] not in r:
        return None
    values = {name:int(r[name]) for name in EXTRA}
    maxima = (1,1,7,15)+(7,7,7,7,255,255,255)*2+(1,1)
    require(all(-1<=v<=limit for v,limit in zip(values.values(),maxima)), "bad stencil metadata")
    require(not (values["psoStencilOpWrite"]==1 and r["psoStencilMaskWrite"]=="0"),
            "conflicting stencil write flags")
    return values


def matched_early(group, rows):
    """F9829: the complete earlier layout recurs on the matched Present.

    Require the interleaved five small targets, their next t0 bindings and
    the measured 81-column state. Never match on a saved resource number.
    """
    first,last = group[0][0],group[-1][0]
    stream = rows[first-1:last]
    if len(stream)!=135 or len({r["list"] for r in stream})!=1:
        return False
    base = int(stream[0]["ordinal"])
    if any(int(row["ordinal"])!=base+j for j,row in enumerate(stream)):
        return False
    hud = group[0][1]["rt"]
    sides = [i for i,r in enumerate(stream) if r["rt"]!=hud]
    if sides!=[40,50,60,101,103] or len({stream[i]["rt"] for i in sides})!=5:
        return False
    expected = [(128,160,128,160),(128,160,128,192),(128,192,160,32),
                (224,96,96,64),(96,64,1024,1024)]
    for i,(w,h,w3,h3) in zip(sides,expected):
        r = stream[i]
        if (r["kind"],r["w"],r["h"],r["fmt"],r["rtCount"],r["dsv"],r["topology"],
            r["stride0"],r["count"],r["instances"],r["blend"],r["input"],r["slotLimit"],
            r["vsCB01"],r["psCB01"],r["psoDepthWrite"],r["psoStencilMaskWrite"])!=(
                "draw",str(w),str(h),"28","1","0","4","12","6","1","1",POSITION+";COLOR1@0:8:30",
                "0","sm4-5:2304:0","sm4-5:0:80","0","0"):
            return False
        table = slots(r)
        if len(table)!=4 or sum(x["rt"]==r["rt"] for x in rows)!=1:
            return False
        for t in range(4):
            rid,dims,root,binding = table[t,0]
            target_shape = (w,h,28) if t<3 else (w3,h3,98 if w3==1024 else 28)
            if not rid or dims!=target_shape or (root,binding)!=(2,t):
                return False
        if table[2,0][0]!=int(r["rt"]) or slots(stream[i+1])[0,0][:2]!=table[2,0][:2]:
            return False

    # Both faces agree. Tuple entries are comparison, pass operation, reference.
    states = {101:(7,2,0),102:(2,6,0),103:(3,0,1),104:(2,6,1),
              105:(3,0,2),107:(7,2,0),108:(2,6,0),109:(3,0,1)}
    for n,r in [(j,group[j-1][1]) for j in WINDOW]+[(0,stream[i]) for i in sides]:
        func,op,ref = states.get(n,(7,0,0))
        face = (func,0,0,op,255,255,ref)
        expected_state = ((int(n in states),0,-1,0 if op else 15)+face+face+
                          (int(op!=0),int(func!=7)))
        if tuple(int(r[k]) for k in EXTRA)!=expected_state:
            return False
    return True


def select(meta, rows):
    """Atomically match the known stream. Empty means no verified selection."""
    try:
        group = ui_writers(meta,rows)
        if len(group)!=len(PROFILE) or len({r["dsv"] for _,r in group})!=1:
            return []
        forms = [shape(r) for _,r in group]
        if forms!=PROFILE:
            return []
        keys = [texture_key(r) for _,r in group]
        # Present 4 can already have the settled bindings (PID 4432).
        # Accept that second complete profile only for a contiguous UI pass.
        # Never choose per-draw alternatives or splice the two profiles.
        window = keys[93:112]
        if meta["present"]==4:
            contiguous = (group[-1][0]-group[0][0]+1==len(group) and
                          len({r["list"] for _,r in group})==1)
            if window!=EARLY and not (contiguous and window==LATE):
                return []
        elif window==LATE:
            # Do not bypass the matched-route checks by replacing all six
            # changing bindings while keeping the small target writes.
            if meta["matched"] and any((r["w"],r["h"])!=("1920","1080")
                                       for r in rows[group[0][0]-1:group[-1][0]]):
                return []
        elif not (meta["matched"] and window==EARLY and matched_early(group,rows)):
            return []
        occurrences = Counter(zip(forms,keys))
        for i,vs in zip(WINDOW,VS_BYTES):
            _,r = group[i-1]
            if (occurrences[forms[i-1],keys[i-1]]!=1 or
                r["vsCB01"]!=f"sm4-5:{vs}:0" or r["psCB01"]!=f"sm4-5:0:{16 if i in PS_B1 else 0}" or
                r["psoDepthWrite"]!="0" or r["psoStencilMaskWrite"]!=str(int(i in STENCIL))):
                return []
        return [dict(ui=i, row=group[i-1][0], target=int(group[i-1][1]["rt"]),
                     command_list=int(group[i-1][1]["list"]), ordinal=int(group[i-1][1]["ordinal"]),
                     stencil_mask=bool(int(group[i-1][1]["psoStencilMaskWrite"])),
                     extended=extra(group[i-1][1]), object_id=None)
                for i in ADDED]
    except (KeyError,ValueError,TypeError):
        return []


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture",type=Path,help="a completed hud-passes-*.tsv file")
    args = parser.parse_args()
    try:
        meta,rows = load(args.capture)
    except (ValueError,OSError,csv.Error) as exc:
        parser.error(str(exc))
    result = select(meta,rows)
    print(json.dumps(dict(frame=meta["coreFrame"],diagnostic_draws=result),indent=2))
    return 0 if result else 1


if __name__=="__main__":
    raise SystemExit(main())
