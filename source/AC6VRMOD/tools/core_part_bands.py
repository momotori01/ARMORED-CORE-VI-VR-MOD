"""AC TEST offline only. Coarse indexed bind geometry, no attribution or live effects."""
from pathlib import Path
import sys,json,re,math,argparse,csv
import numpy as np
ROOT=next(p for p in Path(__file__).resolve().parents if (p/'tools/core_part_audit.py').is_file())
sys.path.insert(0,str(ROOT/'tools'))
import core_part_audit as parts
from core_part_audit import stream,ints,matrix,check,unique,grouped,key
HEADER='uploadFrame submit copy generation offset status band refs loX loY loZ hiX hiY hiZ minAbsX centerGroups centerZMask'
SIDES='negXGroups negXZMask posXGroups posXZMask'
EXTENDED=HEADER+' '+SIDES
def records(d):
    name='core-part-bands.tsv'
    with (d/name).open(encoding='utf-8-sig',newline='') as f:
        header=next(csv.reader(f,delimiter='\t',strict=True),[])
    check(header in (HEADER.split(),EXTENDED.split()),'unknown-band-schema')
    return stream(d,name,' '.join(header))
def band(y):
    check(math.isfinite(y),'height')
    return 0 if y<4 else 65 if y>=12 else 1+math.floor((y-4)*8)
def decode(rows,origin,whole,index_count):
    check(len(rows)==66,'missing-bands')
    slots=unique(rows,lambda r:int(r['band']))
    check(set(slots)==set(range(66)),'band-range')
    sides=any(k in slots[0] for k in SIDES.split())
    expected=set((EXTENDED if sides else HEADER).split())
    out=[];total=0;all_lo=[];all_hi=[]
    for b in range(66):
        r=slots[b]
        check(set(r)==expected,'mixed-band-schema')
        check(all(r[k]==origin[k] for k in HEADER.split()[:6]),'wrong-upload')
        check(r['status'] in ('candidate','position-only'),'invalid-source')
        n,groups=ints(r,'refs centerGroups')
        check(0<=n<=index_count and 0<=groups<=index_count//3,'range')
        check(re.fullmatch('[0-9a-f]{16}',r['centerZMask']) is not None,'depth-mask')
        bits=int(r['centerZMask'],16)
        check(groups or not bits,'mask-without-group')
        fields=[r[k] for k in HEADER.split()[8:15]]
        item=dict(band=b,refs=n,groups=groups,mask=r['centerZMask'])
        if sides:
            for side in ('negX','posX'):
                count=int(r[side+'Groups'])
                mask=r[side+'ZMask']
                check(0<=count<=index_count//3 and re.fullmatch('[0-9a-f]{16}',mask),'side-range')
                check(count or not int(mask,16),'side-mask-without-group')
                item[side]=dict(groups=count,mask=mask)
        if n:
            v=np.array(fields[:6],float).reshape(2,3);a=float(fields[6])
            check(np.isfinite(v).all() and (abs(v)<30).all() and (v[0]<=v[1]).all(),'coordinate')
            check(all(band(float(np.float32(y)))==b for y in v[:,1]),'wrong-band')
            check(math.isfinite(a) and 0<=a<=min(abs(v[:,0]))+1e-5 and
                  a>=max(0.,v[0,0],-v[1,0])-1e-5,'min-abs-x')
            item.update(lo=v[0].tolist(),hi=v[1].tolist(),widthM=round(float(v[1,0]-v[0,0]),6),
                        depthM=round(float(v[1,2]-v[0,2]),6),minAbsX=a)
            all_lo.append(v[0]);all_hi.append(v[1]);total+=n
        else:check(not any(fields),'unknown-is-not-zero')
        out.append(item)
    check(total==index_count and all_lo,'references')
    measured=np.array([np.min(all_lo,axis=0),np.max(all_hi,axis=0)])
    check(np.allclose(measured,whole,atol=2e-6,rtol=0),'envelope')
    return out
def strip(row,x):
    if abs(x)<=.125:return 'center'
    side='negX' if x<0 else 'posX'
    if abs(x)<=.25 and side in row:return side
    return 'outside-grid'
def evidence(row,x,z):
    which=strip(row,x)
    if which=='outside-grid' or not -2<=z<2:return 'outside-grid'
    lane=row if which=='center' else row[which]
    i=math.floor((z+2)*16)
    if i>=64:return 'outside-grid'
    return 'possible' if int(lane['mask'],16)&(1<<i) else 'clear-in-proxy'
def sample(bands,pose,camera):
    eye=(camera[0]-pose[0])@pose[1:].T
    forward=camera[-1]@pose[1:].T
    row=band(float(eye[1]))
    tests=[]
    for dist in [0,.125,.25,.5,1,1.5,2]:
        x,y,z=eye+forward*dist
        tests.append(dict(distanceM=dist,band=band(float(y)),state=evidence(bands[band(float(y))],x,z)))
        if 'negX' in bands[row]:tests[-1]['strip']=strip(bands[band(float(y))],x)
    return dict(eyeLocal=eye.round(6).tolist(),eyeBand=row,eyeBandRange=bands[row],centerSamples=tests)
def topology(d):
    # The HUD trace can corroborate a topology for this draw signature.
    # It is not proof of the topology or owner in any other frame.
    seen={}
    for path in sorted(d.glob('hud-passes-*.tsv')):
        with path.open(encoding='utf-8-sig',newline='') as f:
            meta=dict(re.findall(r'(\w+)=(\d+)',f.readline()))
            rows=list(csv.DictReader(f,delimiter='\t',strict=True))
        if meta.get('dropped')!='0' or len(rows)!=int(meta['rows']):continue
        for r in rows:
            if r['kind']!='indexed' or r['vb0']!=r['ib'] or not int(r['vb0']):continue
            o=int(r['off0'])
            if o not in parts.SHAPES:continue
            if ints(r,'stride0 first count instances base firstInstance ibOffset indexSize')!=(44,*parts.SHAPES[o][:2],1,0,0,0,2):continue
            seen.setdefault(o,set()).add(int(r['topology']))
    return {o:sorted(v) for o,v in seen.items()}
def replay(d):
    check((d/'core-part-bands.tsv').is_file(),'no-band-record')
    verified=parts.replay(d)
    check(verified['newPassFile'] and verified['newBoxFile'] and verified.get('mode')!='incomplete','no-draw-evidence')
    by_shape=lambda r:ints(r,'generation offset')
    data=grouped(records(d),by_shape)
    boxes=grouped(stream(d,'core-part-boxes.tsv',parts.BOXES),by_shape)
    clocks=unique(stream(d,'manual-camera.tsv'),lambda r:int(r['coreFrame']))
    poses=unique(stream(d,'core-part-links.tsv'),key)
    b5=unique((r for r in stream(d,'core-actors-b5.tsv') if r['model']=='8070' and r['slot']=='8'),lambda r:int(r['coreFrame']))
    seen=topology(d)
    out=dict(pid=d.name.split('-')[-1],topologies=seen,ownerKnown=False,suppressed=0,bindOnly=True,
             parts={},frames=[],rejected=[])
    cache={}
    for f in verified['records']:
        if 'exactImage' not in f:continue
        frame=f['frame'];cam=matrix(clocks[frame])
        for o,r in f['candidates'].items():
            if o==81808:continue
            try:
                check(r.get('state') in ('bind-only','position-only'),'no-verified-shape')
                g=r['generation'];k=g,o
                if k not in cache:
                    check(seen.get(o)==[4],'triangle-topology-unconfirmed')
                    check(k in data and k in boxes,'missing-band-source')
                    whole,=[v for v in boxes[k] if v['lane']=='-1']
                    cache[k]=decode(data[k],whole,np.array(r['bindLocal']),parts.SHAPES[o][1])
                    out['parts'][f'{g}/{o}']=cache[k]
                pose=matrix(b5[frame],'b4') if o==303728 else matrix(poses[tuple(r['draw'])])
                out['frames'].append(dict(frame=frame,offset=o,generation=g,paired=f['paired'],exactImage=f['exactImage'],
                                          draw=r['draw'],**sample(cache[k],pose,cam)))
            except (KeyError,ValueError) as exc:
                out['rejected'].append(dict(frame=frame,offset=o,reason=str(exc)))
    return out
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('pid',type=int)
    args=p.parse_args()
    folder,=(ROOT/'offline/addons').glob('ac-test-*-'+str(args.pid))
    print(json.dumps(replay(folder),indent=2,allow_nan=False))
