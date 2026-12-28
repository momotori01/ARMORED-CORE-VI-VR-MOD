"""Read AC TEST evidence only. A matching b4 root is not proof of owner or node."""
import csv,json,sys,math,re
from collections import Counter,defaultdict
from pathlib import Path
here=Path(__file__).resolve().parent
root=next(p for p in here.parents if (p/'tools/ac_test_actors.py').is_file())
sys.path.insert(0,str(root/'tools'))
from ac_test_actors import uploads

# Measured index/position layouts. IDs below are buffer offsets only.
sets={
81808:((81808,44,0,22698),(411264,36,205272,252),(414896,36,207328,48)),
416144:((416144,44,0,115632),(2152352,36,1076152,24),(2153072,36,1076464,48)),
152128:((152128,44,0,42309),(1064192,44,457064,41583),(1815008,36,907376,126),(1817104,36,908424,126),(1818992,36,909472,6),(1819184,36,909568,6)),
43024:((43024,44,11952,7182),(279920,36,139944,12),(280880,36,140424,6)),
164288:((164288,44,45568,27300),(1059232,36,529600,12)),
95552:((95552,44,26752,15816),(709520,44,334128,15477),(1209840,36,604904,6),(1210032,36,605000,6))}
heads={k[0]:family for family,ss in sets.items() for k in ss if k[1]==44}
signatures={k for ss in sets.values() for k in ss if k[1]==44}
core={8070:(303728,44,0,82758),1010:(100880,44,26648,17847)}
targetVS='P[ACParts]_ColorMaterial_Repair_Damage_Gbuf_Skin@[cl].vpo.pdb'
targetPS='P[ACParts]_ColorMaterial_Repair_Damage_0_Gbuf.ppo.pdb'
def require(ok,msg):
    if not ok:raise ValueError(msg)
def read(d,file):
    with (d/file).open(encoding='utf-8-sig',newline='') as fp:
        for row in csv.DictReader(fp,delimiter='\t' if file.endswith('.tsv') else ',',strict=True):
            require(None not in row and None not in row.values(),'malformed row')
            yield row
def ints(row,cols):return tuple(int(row[k]) for k in cols.split())
def packed(row):
    return row['vb']==row['ib'] and int(row['vb'])>0 and ints(row,'index_size ib_offset instance_count vertex_offset first_instance')==(2,0,1,0,0)
def key(row):return ints(row,'sample frame list draw')
def shape(row):return ints(row,'vb_offset stride first_index index_count')
def matrix(row,ref=False):
    fields=([f'b4{v}{k}' for v in ['Pos','Right','Up','Forward'] for k in 'XYZ'] if ref else
            [v+k for v in 'pruf' for k in 'xyz'])
    vals=[float(row[k]) for k in fields]
    require(all(math.isfinite(n) for n in vals),'invalid pose')
    axes=[vals[i:i+3] for i in (3,6,9)]
    for i,x in enumerate(axes):
        for j,y in enumerate(axes):
            require(abs(sum(a*b for a,b in zip(x,y))-int(i==j))<.003,'basis')
    return vals
def relation(row,anchors):
    if row['incomplete']!='0' or row['validB4']!='1':return 'no-b4'
    if not all(len(anchors[m])==1 for m in core):return 'anchor-unavailable'
    m=matrix(row)
    # Within roundoff of both TSVs. Never choose the nearer actor.
    hits=[part for part in core if max(abs(a-b) for a,b in zip(m,anchors[part][0]))<=.000002]
    return 'same-'+str(hits[0]) if len(hits)==1 else ('both' if hits else 'neither')
def unique(rows,signature):
    ids=[g for g,shapes in rows.items() if set(signature)<=shapes]
    return ids[0] if len(ids)==1 else None
def audit(d,replay):
    actors=defaultdict(lambda:defaultdict(list))
    for r in read(d,'core-actors.tsv'):
        if r['paired']=='1' and r['valid']=='1' and r['ownerKnown']=='0' and r['gbuffer']=='1' and r['validB4']!='0':
            actors[int(r['coreFrame'])][int(r['model'])].append(matrix(r,True))
    known=uploads(list(read(d,'core-copy.csv')),list(read(d,'core-bounds.csv')))
    groups=defaultdict(lambda:defaultdict(set));ref={};gaps=set()
    for r in read(d,'core-draw.csv'):
        f=int(r['frame'])
        if r['truncated']!='0':gaps.add(f)
        if not packed(r):continue
        g=int(r['vb']);s=shape(r);groups[f][g].add(s)
        if f not in actors:continue
        print(*s,int(s in signatures),file=replay)
        if s in signatures:
            require(key(r) not in ref,'duplicate draw')
            ref[key(r)]=(g,s[0])
    require(bool(ref),'no matching phase')
    cameras={int(r['coreFrame']):float(r['py']) for r in read(d,'manual-camera.tsv')
             if r['valid']=='1' and r['py']}
    history=defaultdict(set);cohort=Counter();valid={};complete=0;profiles=Counter()
    for f,rows in sorted(groups.items()):
        if f in gaps:continue
        anchors={m:[g for g,ss in rows.items() if k in ss and g in known and known[g][0]==m and known[g][1]<f] for m,k in core.items()}
        family={k:unique(rows,ss) for k,ss in sets.items()}
        if f<min(actors) and len(anchors[8070])==1 and not anchors[1010]:
            for k,g in family.items():
                if g:history[k].add(g)
        if f not in actors or any(len(a)!=1 for a in anchors.values()):continue
        family={k:g for k,g in family.items() if g}
        if len(set(family.values()))!=len(family) or set(family.values())&{a[0] for a in anchors.values()}:continue
        valid[f]=family
        complete+=int(len(family)==len(sets))
        y=cameras.get(f,-1)
        view=next((tag for tag,center in [('low',7.260576),('mount',9.424),('native',12.8)]
                   if abs(y-center)<.0001),'other')
        profiles[view+' / missing '+(','.join(str(k) for k in sets if k not in family) or 'none')]+=1
        for k,g in family.items():cohort[k]+=1
    hud=[];expected=set(signatures)|set(core.values())
    for file in sorted(d.glob('hud-passes-*.tsv')):
        with file.open(encoding='utf-8-sig') as fp:
            meta=dict(re.findall(r'(\w+)=(\d+)',fp.readline()))
            rows=list(csv.DictReader(fp,delimiter='\t',strict=True))
        f=int(meta['coreFrame']);matches=[r for r in rows if r['vs']==targetVS and r['ps']==targetPS and r['kind']=='indexed']
        sig=[ints(r,'off0 stride0 first count') for r in matches]
        hud.append(dict(frame=f,draws=len(sig),buffers=len(set(r['vb0'] for r in matches)),
            missing=sorted(k[0] for k in expected-set(sig)),py=cameras.get(f),
            exact=f in actors and len(rows)==int(meta['rows']) and meta['dropped']=='0' and len(sig)==len(expected)
            and set(sig)==expected and all(r['vb0']==r['ib'] and ints(r,'instances indexSize ibOffset base firstInstance')==(1,2,0,0,0) for r in matches)))
    relations=Counter()
    if (d/'core-part-links.tsv').is_file():
        observations=defaultdict(list);seen=set()
        for r in read(d,'core-part-links.tsv'):
            require(r['ownerKnown']==r['suppressed']=='0','unsafe row')
            k=key(r);f=k[1]
            require(k not in seen,'duplicate part');seen.add(k)
            if f not in valid:relations['frame-unresolved']+=1;continue
            g,off=ints(r,'generation offset')
            require(ref.get(k)==(g,off),'generation mismatch')
            if heads[off] not in valid[f]:
                relations['geometry-unresolved']+=1;continue
            require(valid[f][heads[off]]==g,'family generation mismatch')
            observations[f,off].append(r)
        for f in valid:
            for off in heads:
                rows=observations[f,off]
                result=('no-geometry' if heads[off] not in valid[f] else
                        relation(rows[0],actors[f]) if len(rows)==1 else ('ambiguous' if rows else 'missing'))
                relations[f'{off}/{result}']+=1
    return dict(pid=d.name.split('-')[-1],sampled=len(set(groups)&set(actors)),pairedGeometry=len(valid),
      allSets=complete,profiles=profiles,coverage=cohort,
      earlier8070Only={k:sorted(history[k]) for k in sets},matched={k:sorted({v[k] for v in valid.values() if k in v}) for k in sets},
      hud=hud,links=relations or None,ownerKnown=False,suppressed=0)
if __name__=='__main__':
    out=root/'build/tmp/core-part-report' if here.parent==root else here.parent
    out.mkdir(parents=True,exist_ok=True)
    require(len(sys.argv)>1,'supply AC TEST PID(s)')
    with (out/'parts-draws.txt').open('w') as fp:
        reports=[]
        for pid in sys.argv[1:]:
            require(pid.isdecimal(),'numeric PID')
            d,=(root/'offline/addons').glob('ac-test-*-'+pid)
            rep=audit(d,fp);reports.append(rep);print(pid,rep['sampled'],rep['pairedGeometry'],rep['profiles'])
    (out/'parts.json').write_text(json.dumps(reports,indent=2),encoding='utf-8')
