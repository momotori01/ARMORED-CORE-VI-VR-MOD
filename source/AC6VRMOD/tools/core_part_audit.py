"""Offline-only AC TEST pass and extent checks. Never produces an occlusion mask or an owner."""
from pathlib import Path
import argparse,csv,sys,math,json,itertools
from collections import Counter,defaultdict
import numpy as np
from PIL import Image
ROOT=next(d for d in Path(__file__).resolve().parents if (d/'tools/ac_test_actors.py').is_file())
sys.path.insert(0,str(ROOT/'tools'))
from model_extract_fit import samples
from core_seat_occlusion import LOW,prior,contour
from ac_test_actors import uploads
from core_visibility_audit import pairing
SHAPES={81808:(0,22698,None),152128:(0,42309,1819392),1064192:(457064,41583,1819392),
        416144:(0,115632,2153728),303728:(0,82758,1753344)}
PASSES='sample frame list draw generation offset capacity vs ps partial targetKnown rtCount rtW rtH depthW depthH viewKnown vw vh incomplete ownerKnown suppressed'
BOXES='uploadFrame submit copy generation offset status lane refs loX loY loZ hiX hiY hiZ'
FLAGS='partial targetKnown rtCount rtW rtH depthW depthH viewKnown vw vh incomplete ownerKnown suppressed'
CORNERS=np.array(list(itertools.product([0,1],repeat=3)))
def check(ok,reason):
    if not ok:raise ValueError(reason)
def ints(r,k):return tuple(int(r[s]) for s in k.split())
def stream(d,name,schema=None):
    with (d/name).open('r',encoding='utf-8-sig',newline='') as f:
        rd=csv.DictReader(f,delimiter='\t' if name.endswith('tsv') else ',',strict=True)
        if schema:check(rd.fieldnames==schema.split(),'schema:'+name)
        for r in rd:
            check(None not in r and None not in r.values(),'short-row:'+name)
            yield r
def key(r):return ints(r,'sample frame list draw')
def unique(rows,k):
    out={}
    for r in rows:
        a=k(r);check(a not in out,'duplicate:'+str(a));out[a]=r
    return out
def grouped(rows,k):
    out=defaultdict(list)
    for r in rows:out[k(r)].append(r)
    return out
def signature(r):
    off,stride,first,n=ints(r,'vb_offset stride first_index index_count')
    return (off in SHAPES and (first,n)==SHAPES[off][:2] and stride==44 and int(r['vb'])>0
            and r['vb']==r['ib'] and ints(r,'ib_offset index_size vertex_offset instance_count first_instance')==(0,2,0,1,0))
def target(r):
    if ints(r,'incomplete partial ownerKnown suppressed targetKnown viewKnown')!=(0,0,0,0,1,1):return 'unknown'
    n,x,y,dx,dy=ints(r,'rtCount rtW rtH depthW depthH')
    w,h=float(r['vw']),float(r['vh'])
    if not (math.isfinite(w) and math.isfinite(h) and w>0 and h>0):return 'unknown'
    if (n,x,y,dx,dy)==(0,0,0,8192,8192) and w<=8192 and h<=8192 and r['vs']=='Dpt':return 'depth8192'
    if (x,y,dx,dy,w,h)!=(1920,1080,1920,1080,1920,1080):return 'unknown'
    if n==5 and r['vs']==r['ps']=='Gbuf':return 'gbuf'
    if n==1 and r['vs']==r['ps']=='Velo':return 'velocity'
    if n==5 and r['vs']==r['ps']=='DptA':return 'dptA'
    return 'unclassified'
def bindpass(r,draw):
    check(key(r)==key(draw) and signature(draw) and draw['truncated']=='0','draw-key')
    check(r['generation']==draw['vb'] and r['offset']==draw['vb_offset'],'generation')
    off,capacity=ints(r,'offset capacity')
    check(capacity>=off+44 and (not SHAPES[off][2] or capacity==SHAPES[off][2]),'capacity')
    check(r['ownerKnown']==r['suppressed']=='0','unsafe-claim')
    return target(r)
def box(rows,copy,capacity,frame,off,g):
    check(len(copy)==1,'copy-not-unique')
    t=copy[0];first,indices,size=SHAPES[off]
    check(size and size==capacity==int(t['bytes'])==int(t['dst_size']) and int(t['dst'])==g,'copy-size')
    check(0<int(t['frame'])<frame and ints(t,'src_heap dst_heap dst_offset truncated')==(2,1,0,0)
            and 0<=int(t['src_offset'])<=int(t['src_size'])-size,'bad-copy')
    check(bool(rows),'boxes-missing')
    result={};weightRefs=0
    for r in rows:
        check(ints(r,'uploadFrame submit copy generation')==ints(t,'frame submit copy dst')
              and int(r['offset'])==off,'upload-key')
        position_only=r['status']=='position-only' and len(rows)==1 and r['lane']=='-1'
        check(r['status']=='candidate' or position_only,'box-'+r['status'])
        k,n=ints(r,'lane refs')
        check(-1<=k<64 and k not in result and 0<n<=indices*4,'lane')
        if k==-1:check(n==indices,'index-count')
        else:weightRefs+=n
        a=np.array([float(r[j+i]) for j in ['lo','hi'] for i in 'XYZ']).reshape(2,3)
        check(np.isfinite(a).all() and (abs(a)<30).all() and (a[0]<=a[1]).all(),'box-range')
        result[k]=a
    if len(rows)==1 and rows[0]['status']=='position-only':return result
    check(-1 in result and len(result)>=2 and indices<=weightRefs<=indices*4,'coverage')
    lanes=np.array([v for k,v in result.items() if k>=0])
    check(np.allclose(lanes[:,0].min(0),result[-1][0],rtol=0,atol=1e-5) and
          np.allclose(lanes[:,1].max(0),result[-1][1],rtol=0,atol=1e-5),'lane-envelope')
    return result
def matrix(r,label=''):
    keys=([label+x+y for x in ['Pos','Right','Up','Forward'] for y in 'XYZ'] if label else
          [x+y for x in 'pruf' for y in 'xyz'])
    a=np.array([float(r[k]) for k in keys]).reshape(4,3)
    check(np.isfinite(a).all() and abs(np.linalg.det(a[1:])-1)<.003 and
          abs(a[1:]@a[1:].T-np.eye(3)).max()<.003,'bad-pose')
    return a
def camtype(c):
    if not c or ints(c,'valid reads writes')!=(1,1,1) or not c['py'] or not c['verticalRad'] or not abs(float(c['verticalRad'])-math.pi/4)<=.0001:return '?'
    y=float(c['py'])
    for z in [7.260576,9.100,9.150,9.300,9.375,9.424,12.8]:
        if abs(y-z)<.0002:return 'native' if z==12.8 else f'{z:.4f}'
    return '?'
def checked_time(cam,prev,t,s):
    check(t['valid']=='1' and t['model']=='8070' and t['coreFrame']==cam['coreFrame'] and
          all(t[k]==s[k] for k in ['coreFrame','model','sample','generation','ticket','paired']),'timing-key')
    check(prev and int(prev['coreFrame'])+1==int(cam['coreFrame']) and int(t['qpcFrequency'])>0,'clock-gap')
    seq=ints(t,'b4BindQpc b4BeginQpc b4EndQpc submitQpc')
    check(seq[0]>0 and seq==tuple(sorted(seq)) and int(prev['qpc'])<seq[-1]<=int(cam['qpc']),'submission-out-of-frame')
    return round(1000*(int(cam['qpc'])-seq[-1])/int(t['qpcFrequency']),4)
def edges(d,c,shot):
    if not shot:return None
    check(all(c[k]==shot[k] for k in ['coreFrame','frame','qpc','ms']),'image-key')
    p=d/f"manual-{int(shot['image']):04d}"
    check(p.with_suffix('.txt').read_text().split()==[shot[k] for k in ['coreFrame','ticket','qpc','clockMs']],'ticket')
    with Image.open(p.with_suffix('.ppm')) as img:
        check(img.size==(640,360) and img.mode=='RGB','image-format')
        lum=np.asarray(img,dtype=float).mean(-1)
    if camtype(c)!='7.2606':return None
    obs=[contour(side,p)[0] for side,p in zip([lum,lum[:,::-1]],prior(LOW))]
    if any(a is None for a in obs):return None
    return np.asarray(obs)

def corners(a):return a[0]+CORNERS*(a[1]-a[0])
def slab(origin,directions,a):
    # Ray parameter is forward depth. Parallel rays outside a slab must miss.
    parallel=abs(directions)<1e-12
    t=(a[:,None,:]-origin)/np.where(parallel,1.,directions)
    enter=np.where(parallel,-np.inf,t.min(axis=0)).max(axis=1)
    leave=np.where(parallel,np.inf,t.max(axis=0)).min(axis=1)
    allowed=~(parallel & ((origin<a[0])|(origin>a[1]))).any(axis=1)
    return allowed & (leave>=np.maximum(enter,0)) & (leave>0)
def overlap(a,m,c,cabin,edge=None):
    # a is the local bind box. Compare the actual CAB03 samples with the oriented box.
    # Do not treat the empty space in an envelope as occupied surface.
    eye=(c[0]-m[0])@m[1:].T
    basis=c[1:]@m[1:].T
    local=(corners(a)@m[1:]+m[0]-c[0])@c[1:].T
    x,y,z=local.T
    k=math.tan(math.pi/8)
    planes=np.stack([z,z*k+y,z*k-y,z*k*16/9+x,z*k*16/9-x])
    out=dict(eyeInBox=bool(((eye>=a[0])&(eye<=a[1])).all()),
             cameraXRangeM=[round(float(x.min()),5),round(float(x.max()),5)],
             cameraXSide='left' if x.max()<0 else 'right' if x.min()>0 else 'crosses',
             eyeGapM=round(float(np.linalg.norm(eye-eye.clip(a[0],a[1]))),5),
             forwardRangeM=[round(float(z.min()),5),round(float(z.max()),5)],
             possibleInFrustum=bool((planes.max(axis=1)>=0).all()),
             centerRay=bool(slab(eye,basis[2:3],a)[0]),insideSamples={})
    for k0,p in cabin.items():
        q=eye+p@basis
        out['insideSamples'][k0]=int(((q>=a[0])&(q<=a[1])).all(axis=1).sum())
        if k0=='seat':
            out['nearestSeatSampleM']=round(float(np.linalg.norm(q-q.clip(a[0],a[1]),axis=1).min()),5)
    out['relation']=('eye-inside' if out['eyeInBox'] else
                     'seat-sample-in-box' if out['insideSamples'].get('seat') else
                     'front-instrument-sample-in-box' if any(out['insideSamples'].values()) else
                     'possible-in-view' if out['possibleInFrustum'] else 'outside-view')
    if edge is not None:
        # Restrict to the observed side contours around aim. Exclude the HUD-heavy lower band.
        ys=np.arange(140,221)
        rays=[np.stack([(u[ys]-320)*k/180,(180-ys)*k/180,np.ones(len(ys))],axis=1)
              for u in [edge[0],640-edge[1]]]
        out['edgeRayHitsOf81']=[int(slab(eye,v@basis,a).sum()) for v in rays]
        out['edgeNonDiscriminating']=out['eyeInBox'] or out['centerRay']
    return out
def b5coverage(rows,boxes,off,timing,c,cabin,edge):
    # Equal numeric indices in a separate mesh are not a palette link.
    if set(boxes)=={-1}:return dict(state='position-only')
    if off!=303728:return dict(state='no-part-palette')
    states={r['comparison'] for r in rows}
    if states!={'same-references'}:return dict(state='no-equal-references')
    if timing['b5Candidate']!='1':return dict(state='no-timed-b5')
    t=ints(timing,'b5BindQpc b5BeginQpc b5EndQpc submitQpc')
    if not (t[0]>0 and tuple(sorted(t))==t):return dict(state='invalid-b5-time')
    palette={int(r['slot']):matrix(r,'b5') for r in rows if r['index']==r['slot'] and r['status']=='rigid'}
    missing=sorted(set(boxes)-{-1}-palette.keys())
    seen=sorted(set(boxes)&palette.keys())
    out=dict(state='incomplete-palette' if missing else 'conditional-envelope',used=seen,missing=missing)
    if not missing and seen:
        points=np.vstack([corners(boxes[k])@palette[k][1:]+palette[k][0] for k in seen])
        a=np.array([points.min(0),points.max(0)])
        out['worldEnvelope']=overlap(a,np.vstack([np.zeros(3),np.eye(3)]),c,cabin,edge)
    return out
def horizontal_limit(boxes,m,c,edge):
    # A single separating plane holds for all corners, their convex hull,
    # and thus even triangles spanning lanes. Only for the bind-only proxy.
    parts=[v for k,v in boxes.items() if k>=0]
    if not parts:return None
    p=(np.vstack([corners(b) for b in parts])@m[1:]+m[0]-c[0])@c[1:].T
    side=0 if p[:,0].max()<0 else 1 if p[:,0].min()>0 else None
    z=p[:,2]
    if side is None or not (z>0).any():return None
    k=180/math.tan(math.pi/8)
    slope=(abs(p[z>0,0])/z[z>0]).min()
    px=320-k*slope
    out=dict(side='left' if side==0 else 'right',inwardLimitPx=round(float(px),3))
    if edge is not None:
        out['contour180Px']=round(float(edge[side,180]),3)
        out['unreachableMarginPx']=round(float(edge[side,180]-px),3)
        out['excludedRowsOf81']=int((edge[side,140:221]>px).sum())
    return out
def lane_candidates(boxes,m,c,cabin,edge):
    # Smaller bind-space envelopes reduce empty space around articulated meshes.
    # They still do not identify individual visible surfaces, or motion after skinning.
    rows={}
    for k,v in boxes.items():
        if k<0:continue
        q=overlap(v,m,c,cabin,edge)
        if q['eyeInBox'] or any(q['insideSamples'].values()) or any(q.get('edgeRayHitsOf81',[])):
            rows[k]=q
    return rows
def anchordata(f,actors,b5,times,cam,prev,ref,known):
    check(f in b5 and f in times and f in actors,'no-actor')
    s=b5[f]
    check(len(s)==4 and {int(r['slot']) for r in s}=={4,8,11,13},'slots')
    r=s[0];g=int(r['generation']);t=times[f]
    check(g>0 and int(r['ticket'])>0 and int(r['sample'])>0 and g in known and known[g][0]==8070 and known[g][1]<f,'core-generation')
    check(r['generation']==ref['generation'] and r['paired'] in ['0','1'],'unmatched-generation')
    check(all(v['ownerKnown']=='0' and v['hypothesisOnly']=='1' and all(v[k]==r[k] for k in
          ['generation','sample','ticket','paired','comparison']) for v in s),'mixed-actor')
    a=actors[f]
    check(a['ownerKnown']=='0' and a['paired']==a['valid']==r['paired'] and a['sample']==r['sample'] and a['gbuffer']=='1','actor-state')
    delta=checked_time(cam,prev,t,r)
    m=matrix(r,'b4')
    check(all(np.allclose(matrix(v,'b4'),m,rtol=0,atol=1e-6) for v in s),'b4-disagreement')
    if r['paired']=='1':check(np.allclose(matrix(a,'b4'),m,rtol=0,atol=2e-6),'actor-matrix')
    return m,delta,r['paired']=='1'
def partial_capture(d,missing):
    # This record can corroborate submitted geometry only, never a seat or a pass.
    reason=None
    if (d/'auto-ac-test-error.json').is_file():
        reason=json.loads((d/'auto-ac-test-error.json').read_text(encoding='utf-8-sig')).get('reason')
    have=(d/'core-part-boxes.tsv').is_file()
    report=dict(pid=d.name.split('-')[-1],newPassFile=(d/'core-part-passes.tsv').is_file(),newBoxFile=have,
        mode='incomplete',failure=reason,frames=None,seatFrames=None,exactPhotos=None,contours=None,
        boxSamples={},issues={'missing':missing},ownerKnown=False,suppressed=0,pixelOwnership='unresolved',
        records=[],uploadEvidence=[])
    if not have or 'core-copy.csv' in missing or 'core-draw.csv' in missing:return report
    cp=grouped(stream(d,'core-copy.csv'),lambda r:int(r['dst']))
    draws=grouped((r for r in stream(d,'core-draw.csv') if r['truncated']=='0' and signature(r)),
                  lambda r:ints(r,'vb vb_offset'))
    for (g,off),rows in grouped(stream(d,'core-part-boxes.tsv',BOXES),lambda r:ints(r,'generation offset')).items():
        r=dict(generation=g,offset=off,status=rows[0]['status'],target='unobserved',seat='unobserved')
        report['uploadEvidence'].append(r)
        try:
            check(off in SHAPES and g>0,'unsupported')
            prior=[int(v['frame']) for v in draws.get((g,off),[]) if int(v['frame'])>int(rows[0]['uploadFrame'])]
            r.update(draws=len(prior),drawFrames=len(set(prior)))
            check(prior,'no-later-draw')
            coords=box(rows,cp[g],SHAPES[off][2],min(prior),off,g)
            r.update(bindLocal=coords[-1].tolist(),positiveLanes=sorted(set(coords)-{-1}),first=min(prior),last=max(prior))
        except ValueError as e:r['excluded']=str(e)
    return report
def replay(d,cabin=None):
    # A missing new file is never reconstructed from neighbouring frames.
    hasPass=(d/'core-part-passes.tsv').is_file()
    hasBox=(d/'core-part-boxes.tsv').is_file()
    required='core-draw.csv core-copy.csv core-bounds.csv core-actors.tsv core-actors-b5.tsv core-actor-timing.tsv core-part-links.tsv core-visibility.tsv manual-camera.tsv manual-frames.tsv'
    missing_files=[n for n in required.split() if not (d/n).is_file()]
    if missing_files:return partial_capture(d,missing_files)
    if cabin is None:cabin=samples()
    read=lambda n:list(stream(d,n))
    copies=read('core-copy.csv')
    bounds=read('core-bounds.csv')
    known=uploads(copies,bounds)
    cp=grouped(copies,lambda r:int(r['dst']))
    old=grouped(bounds,lambda r:int(r['dst']))
    cams=unique(read('manual-camera.tsv'),lambda r:int(r['coreFrame']))
    photos=unique(read('manual-frames.tsv'),lambda r:int(r['coreFrame']))
    def own(n):return [r for r in read(n) if r['model']=='8070']
    actors=unique(own('core-actors.tsv'),lambda r:int(r['coreFrame']))
    times=unique(own('core-actor-timing.tsv'),lambda r:int(r['coreFrame']))
    allb5=read('core-actors-b5.tsv')
    missing,_=pairing(d,allb5)
    b5=grouped((r for r in allb5 if r['model']=='8070'),lambda r:int(r['coreFrame']))
    links=unique(read('core-part-links.tsv'),key)
    vis=unique((r for r in read('core-visibility.tsv') if r['modelHint']=='8070' and r['part']=='0'),key)
    passes=unique(stream(d,'core-part-passes.tsv',PASSES),key) if hasPass else {}
    boxes=grouped(stream(d,'core-part-boxes.tsv',BOXES),lambda r:ints(r,'generation offset')) if hasBox else {}
    check(not hasPass or passes,'empty-pass-file')
    check(not hasBox or boxes,'empty-box-file')
    fset={k[1] for k in set(vis)|set(passes)|set(links)}
    check(bool(fset),'no-sampled-frames')
    rows=grouped((r for r in stream(d,'core-draw.csv') if int(r['frame']) in fset),lambda r:int(r['frame']))
    records=[];reject=Counter();sets=Counter();statuses=Counter()
    for f in sorted(fset):
        level=camtype(cams.get(f))
        if not all(camtype(cams.get(j))==level for j in range(f-2,f+3)):level='switch'
        frame=dict(frame=f,level=level,observed={},candidates={},issues=[])
        records.append(frame)
        try:
            allrows=rows[f]
            check(len({r['sample'] for r in allrows})==1 and all(r['truncated']=='0' for r in allrows),'truncated-frame')
            draws=unique((r for r in allrows if signature(r)),key)
            check(bool(draws),'no-draw')
            byoff=grouped(draws,lambda k:int(draws[k]['vb_offset']))
            keys={k for k in passes if k[1]==f}
            frame['passComplete']=hasPass and keys==set(draws)
            if hasPass:check(frame['passComplete'],'pass-coverage')
            selected={}
            for off in SHAPES:
                ks=byoff.get(off,[])
                check(len({draws[k]['vb'] for k in ks})<=1,'ambiguous-generation')
                if not ks:
                    frame['observed'][off]=dict(rows=0);continue
                types={}
                for k in ks:
                    if hasPass:
                        typ=bindpass(passes[k],draws[k])
                    elif off==303728 and k in vis:typ=target(vis[k])
                    else:typ='unobserved'
                    types[k]=typ
                    sets[f'{level}/{off}/{typ}']+=1
                frame['observed'][off]=dict(rows=len(ks),targets=dict(Counter(types.values())))
                if hasPass:
                    frame['observed'][off]['draws']=[dict(key=list(k),target=types[k],capacity=int(passes[k]['capacity']),
                       generation=int(passes[k]['generation']),vs=passes[k]['vs'],ps=passes[k]['ps'],
                       surface=list(ints(passes[k],'rtCount rtW rtH depthW depthH')),
                       flags=list(ints(passes[k],'partial incomplete targetKnown viewKnown'))) for k in ks]
                gb=[k for k in ks if types[k]=='gbuf']
                check(len(gb)<=1,'duplicate-gbuf')
                if gb:selected[off]=gb[0]
            check(303728 in selected,'core-gbuf')
            ck=selected[303728];v=vis.get(ck)
            check(v and target(v)=='gbuf' and v['uploadLinked']=='1' and v['generation']==draws[ck]['vb'],'core-target')
            if hasPass:
                for k in byoff[303728]:
                    check(k in vis and vis[k]['generation']==passes[k]['generation'] and
                          all(vis[k][z]==passes[k][z] for z in (FLAGS+' vs ps').split()),'target-mismatch')
            check(level not in ('?','switch'),'unstable-camera')
            c=cams[f];cam=matrix(c)
            root,dt,paired=anchordata(f,actors,b5,times,c,cams.get(f-1),v,known)
            check(paired==(f not in missing),'unverified-pairing')
            frame.update(submitToCameraMs=dt,paired=paired)
            if level=='native':continue
            edge=edges(d,c,photos.get(f))
            frame.update(exactImage=f in photos,lowContour=edge is not None)
            if f in photos:frame['image']=int(photos[f]['image'])
            for off,k in selected.items():
                try:
                    g=int(draws[k]['vb'])
                    if off==303728:pose=root
                    else:
                        p=links.get(k)
                        check(p and ints(p,'generation offset validB4 incomplete ownerKnown suppressed')==(g,off,1,0,0,0),'part-link')
                        pose=matrix(p)
                    obj=dict(generation=g,draw=list(k),relativeMm=((pose[0]-root[0])@root[1:].T*1000).round(5).tolist(),
                             basisResidual=round(float(abs(pose[1:]-root[1:]).max()),7))
                    frame['candidates'][off]=obj
                    # Held-out offsets from the 19392 / 53260 / 57800 captures.
                    # Matching motion is a consistency control, not owner assignment.
                    expected={81808:0,416144:-323.46724,152128:.0873,1064192:.0873,303728:0}[off]
                    obj['relativeErrorMm']=round(float(np.linalg.norm(np.asarray(obj['relativeMm'])-[0,0,expected])),6)
                    check(obj['basisResidual']<.00001 and obj['relativeErrorMm']<.1,'part-root-mismatch')
                    if off==81808:
                        obj.update(state='capacity-only',capacity=int(passes[k]['capacity']));continue
                    if not hasPass and off==303728:
                        check(len(old[g])==1,'legacy-bounds')
                        r=old[g][0]
                        a=np.array([[float(r[side+'_'+i]) for i in 'xyz'] for side in ['min','max']])
                        obj.update(state='legacy-whole-buffer-only',bindOnly=overlap(a,pose,cam,cabin,edge))
                        continue
                    check(hasBox,'boxes-file-missing')
                    geom=box(boxes.get((g,off),[]),cp[g],int(passes[k]['capacity']),f,off,g)
                    obj.update(state='bind-only' if len(geom)>1 else 'position-only',positiveLanes=sorted(set(geom)-{-1}),
                               horizontalBindLimit=horizontal_limit(geom,pose,cam,edge),
                               laneCandidates=lane_candidates(geom,pose,cam,cabin,edge),
                               bindXSide='negative' if geom[-1][1,0]<0 else 'positive' if geom[-1][0,0]>0 else 'crosses',
                               bindLocal=geom[-1].tolist(),bindOnly=overlap(geom[-1],pose,cam,cabin,edge),
                               skin=b5coverage(b5[f],geom,off,times[f],cam,cabin,edge))
                except (ValueError,KeyError) as e:
                    frame['issues'].append(f'{off}/{e}')
        except (ValueError,KeyError) as e:frame['issues'].append(str(e))
        reject.update(frame['issues'])
        for off,r in frame['candidates'].items():statuses[f"{off}/{r.get('state','unavailable')}"]+=1
    return dict(pid=d.name.split('-')[-1],newPassFile=hasPass,newBoxFile=hasBox,frames=len(records),
          seatFrames=sum('exactImage' in r for r in records),exactPhotos=sum(r.get('exactImage',False) for r in records),
          contours=sum(r.get('lowContour',False) for r in records),boxSamples=dict(statuses),issues=dict(reject),
          observed=dict(sets),cabinSamples={k:len(v) for k,v in cabin.items()},ownerKnown=False,suppressed=0,
          pixelOwnership='unresolved',records=records)
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('pid',type=int)
    args=p.parse_args()
    d,=(ROOT/'offline/addons').glob('ac-test-*-'+str(args.pid))
    print(json.dumps(replay(d),ensure_ascii=False,indent=2,allow_nan=False))
if __name__=='__main__':main()
