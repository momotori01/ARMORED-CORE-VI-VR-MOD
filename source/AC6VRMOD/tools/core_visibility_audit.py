"""AC TEST numeric audit. Does not assert ownership or suppress draws.

Default: require paired actors. --diagnose permits only corroborated 8070-only
intervals and excludes them from replay, negatives and verified draw totals.
"""
import sys,csv,json,re
from collections import defaultdict,Counter
from pathlib import Path
here=Path(__file__).resolve().parent
root=next(p for p in here.parents if (p/'tools/ac_test_actors.py').exists())
sys.path.insert(0,str(root/'tools'))
import ac_test_actors
def check(flag,why):
    if not flag:raise ValueError(why)
def table(d,name):
    with (d/name).open(encoding='utf-8-sig',newline='') as file:
        yield from csv.DictReader(file,delimiter='\t' if name.endswith('tsv') else ',',strict=True)
def packed(r):
    return int(r['vb']) and r['vb']==r['ib'] and [r[k] for k in ('ib_offset','index_size','vertex_offset','instance_count','first_instance')]==['0','2','0','1','0']
def signature(r):
    return tuple(int(r[k]) for k in ('vb_offset','stride','first_index','index_count'))
patterns={
(303728,44,0,82758):(8070,0),(1665808,36,832656,240):(8070,1),
(1669632,36,834704,60):(8070,2),(1688256,36,835144,6576):(8070,3),
(100880,44,0,26646):(1010,0),(100880,44,26648,17847):(1010,0),(100880,44,44496,5940):(1010,0),
(723920,36,335520,16032):(1010,1),(723920,36,351552,7785):(1010,1),
(723920,36,359344,2616):(1010,1),(990288,36,495136,6):(1010,2)}
def hud(file,actors,replay,missing=()):
    with file.open(encoding='utf-8-sig',newline='') as fp:
        meta=dict(re.findall(r'(\w+)=(\d+)',fp.readline()))
        rows=list(csv.DictReader(fp,delimiter='\t',strict=True))
    f=int(meta['coreFrame'])
    check(int(meta['rows'])==len(rows) and not int(meta['dropped']),'incomplete HUD frame')
    out=[];buffers={};ids=set()
    for r in rows:
        if r['kind']!='indexed' or r['vb0']!=r['ib'] or not int(r['vb0']) or [r[k] for k in ('ibOffset','indexSize','instances','base','firstInstance')]!=['0','2','1','0','0']:continue
        key=tuple(int(r[k]) for k in ('off0','stride0','first','count'))
        m,p=patterns.get(key,(0,0))
        if f not in missing:print(*key,m,p,file=replay)
        if not m:continue
        check(buffers.setdefault(m,r['vb0'])==r['vb0'],'more than one geometry source per model')
        ids.add((r['rt'],r['dsv'],r['w'],r['h'],r['fmt'],r['rtCount']))
        tag=next((s for s in ('Dpt','Gbuf','Velo') if '_'+s+'_Skin@' in r['vs']),'unknown')
        out.append((m,p,tag,r))
    if f in missing:
        check(set(buffers)=={8070},'HUD contradicts missing 1010')
        return dict(frame=f,actorFrame=False,geometryOnly=True,excluded=True,missingModels=[1010],
                    observed8070=sum(m==8070 for m,_,_,_ in out),ownerKnown=False,suppressed=0)
    check(len(buffers)==2 and len(set(buffers.values()))==2,'missing model')
    main,=[r for m,p,t,r in out if (m,p,t)==(8070,0,'Gbuf')]
    same=[r for r in rows if r['vs']==main['vs'] and r['ps']==main['ps']]
    return dict(frame=f,actorFrame=f in actors,geometryOnly=True,targets=sorted(ids),
                sameShaders=len(same),sameShaderBuffers=len(set(r['vb0'] for r in same)),
                sameTargetACParts=sum(r['rt']==main['rt'] and r['dsv']==main['dsv'] and r['vs'].startswith('P[ACParts]') for r in rows),
                passes=[f'{m}/{p}/{t}' for m,p,t,_ in out],ownerKnown=False,suppressed=0)
def pairing(d,rows):
    # B5 slots and LOD rows repeat a model. Count frames only once and never
    # infer an absent actor merely from a missing row or a failed generation.
    frames=defaultdict(dict);keys={};slots=set()
    for r in rows:
        f,m,g,t,s=(int(r[k]) for k in ('coreFrame','model','generation','ticket','sample'))
        tag=(f,m,r['slot'])
        check(f>0 and m in (8070,1010) and min(t,s,g)>0 and r['paired'] in ('0','1')
              and tag not in slots and frames[f].setdefault(m,r['paired'])==r['paired']
              and keys.setdefault((f,m),(s,g,t,r['paired']))==(s,g,t,r['paired']),'inconsistent B5 actor')
        slots.add(tag)
    missing={f for f,b in frames.items() if b=={8070:'0'}}
    check(all(f in missing or b=={8070:'1',1010:'1'} for f,b in frames.items()),'incomplete pairing flags')
    if not missing:return missing,[]
    timed={}
    for r in table(d,'core-actor-timing.tsv'):
        k=int(r['coreFrame']),int(r['model'])
        check(k not in timed and r['valid']=='1','duplicate or invalid actor timing')
        timed[k]=(int(r['sample']),int(r['generation']),int(r['ticket']),r['paired'])
    check(keys==timed,'B5/timing coverage mismatch')
    observed=set();lods=set()
    for r in table(d,'core-actors.tsv'):
        k=int(r['coreFrame']),int(r['model'])
        check(k in keys and (k,r['lod']) not in lods and r['ownerKnown']=='0' and
              int(r['sample'])==keys[k][0] and r['paired']==r['valid']==keys[k][3],
              'B5/actor coverage mismatch')
        observed.add(k);lods.add((k,r['lod']))
    check(observed==keys.keys(),'missing actor rows')
    clocks={}
    for r in table(d,'manual-camera.tsv'):
        f,ms=int(r['coreFrame']),int(r['ms'])
        check(f not in clocks and ms>=0,'invalid camera clock')
        clocks[f]=ms
    windows=[]
    for f in sorted(frames):
        check(f in clocks and (not windows or clocks[f]>=windows[-1]['endMs']),'missing or reversed camera clock')
        status='missing1010' if f in missing else 'paired'
        if not windows or windows[-1]['status']!=status or windows[-1]['end']+1!=f:
            windows.append(dict(status=status,start=f,startMs=clocks[f]))
        windows[-1].update(end=f,endMs=clocks[f],frames=f-windows[-1]['start']+1)
    return missing,windows


def audit(d,replay,diagnose=False):
    uploads=ac_test_actors.uploads(list(table(d,'core-copy.csv')),list(table(d,'core-bounds.csv')))
    actors=defaultdict(dict)
    b5=list(table(d,'core-actors-b5.tsv'))
    missing,windows=pairing(d,b5) if diagnose else (set(),[])
    for r in b5:
        f,m,g=map(int,(r['coreFrame'],r['model'],r['generation']))
        check(r['ownerKnown']=='0' and r['hypothesisOnly']=='1' and
              r['paired']==('0' if f in missing else '1'),'unexpected actor evidence')
        check(actors[f].setdefault(m,g)==g and g in uploads and uploads[g][0]==m and uploads[g][1]<f,'bad generation')
    draws=defaultdict(list);join={}
    for r in table(d,'core-draw.csv'):
        f=int(r['frame'])
        if f in actors:
            draws[f].append(r)
            key=tuple(int(r[k]) for k in ('sample','frame','list','draw'))
            check(key not in join,'duplicate core draw');join[key]=r
    profiles=Counter();check(draws,'no sampled frames');negative=positives=unknown=0;gbuf=Counter()
    counts={int(r['coreFrame']):r for r in table(d,'core-actors.tsv') if r['model']=='8070' and r['valid']=='1'}
    for f,rows in draws.items():
        excluded=f in missing
        check(set(actors[f])==({8070} if excluded else {8070,1010}),'unpaired frame')
        g2m={v:k for k,v in actors[f].items()}
        parts=[0]*4
        for r in rows:
            check(r['truncated']=='0','truncated draw sample')
            if not packed(r):continue
            sig=signature(r);g=int(r['vb']);m=g2m.get(g,0)
            candidate,part=patterns.get(sig,(0,0))
            if m and not candidate:
                if not excluded:unknown+=1
                continue
            check(m==candidate,'signature outside paired upload')
            if excluded:continue
            print(*sig,m,part,file=replay)
            if m==8070:parts[part]+=1;positives+=1
            else:negative+=1
        if excluded:continue
        profiles['/'.join(map(str,parts))]+=1
        if f in counts:
            r=counts[f];check(int(r['main'])==parts[0] and int(r['other'])==parts[1],'actor pass mismatch')
            gbuf[r['gbuffer']]+=1
    check(draws.keys()-missing,'no paired sampled frames')
    hudframes=[hud(file,actors,replay,missing) for file in sorted(d.glob('hud-passes-*.tsv'))]
    vis=Counter();seen=set()
    if (d/'core-visibility.tsv').exists():
        for r in table(d,'core-visibility.tsv'):
            check(r['ownerKnown']==r['suppressed']=='0','unsafe visibility data')
            key=tuple(int(r[k]) for k in ('sample','frame','list','draw'))
            check(key not in seen,'duplicate visibility key');seen.add(key)
            if key[1] in missing:
                check(r['modelHint']=='8070' and int(r['generation'])==actors[key[1]][8070],
                      'visibility contradicts missing 1010')
            if key not in join:vis['unpaired']+=1;continue
            ref=join[key];m,p=int(r['modelHint']),int(r['part'])
            check(packed(ref) and ref['vb']==r['generation'] and patterns[signature(ref)]==(m,p),'visibility mismatch')
            if key[1] in missing:
                vis['excludedMissing1010']+=1;continue
            if (r['uploadLinked']!='1' or r['incomplete']!='0' or r['partial']!='0' or
                r['viewKnown']!='1' or r['targetKnown']!='1' or r['vs'] in ('unknown','other','ACParts') or
                actors[key[1]].get(m)!=int(r['generation'])):vis['unresolved']+=1;continue
            vis[f"{m}/{p}/{r['vs']}/{r['rtCount']}RT/{r['rtW']}x{r['rtH']}/{r['depthW']}x{r['depthH']}"]+=1
        expected={k for k,r in join.items() if packed(r) and signature(r) in patterns}
        if expected-seen:vis['unobserved']+=len(expected-seen)
    out=dict(pid=d.name.split('-')[-1],frames=len(draws.keys()-missing),actorFrames=len(actors.keys()-missing),profiles=profiles,gbuffer=gbuf,
                bodyDraws=positives,controlDraws=negative,unknown=unknown,hud=hudframes,
                visibility=vis or None,ownerKnown=False,suppressed=0)
    if diagnose:
        out['coverage']=dict(status='partial' if missing else 'paired',actorFrames=len(actors),
                             missing1010=len(missing),intervals=windows,excludedDrawFrames=sorted(draws.keys()&missing),
                             excludedHudFrames=[r['frame'] for r in hudframes if r.get('excluded')])
    return out
if __name__=='__main__':
    diagnose=sys.argv[1:2]==['--diagnose']
    args=sys.argv[2:] if diagnose else sys.argv[1:]
    directory=root/'build/tmp/core-visibility-report' if here.name=='tools' else here
    if diagnose:directory=directory/'diagnostic'
    directory.mkdir(exist_ok=True,parents=True)
    with (directory/'draws.txt').open('w') as rep:
        data=[]
        if here.name=='tools' and not args:raise ValueError('specify AC TEST PID(s)')
        for pid in args or ['52932','16416','51644','59236']:
            check(pid.isdecimal(),'numeric pid only')
            d,=(root/'offline/addons').glob('ac-test-*-'+pid)
            out=audit(d,rep,diagnose);data.append(out);print({k:v for k,v in out.items() if k!='hud'})
    (directory/'audit.json').write_text(json.dumps(data,indent=2),encoding='utf-8')
