"""Check ACP1 position measurements against a single offline garage session."""
import argparse
import csv
from pathlib import Path
import struct
import sys
import tempfile

import numpy as np
from PIL import Image, ImageDraw

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from archive_reviews import archive
from check_core_draws import samples
from review_stock_garage import catalog
from verify_registration import confirmed, fit, rows
from review_cores import AA, ARM, BG, CAB, EYE, HEAD, MUTED, RULE, TEXT, cockpit, font
from fit_cores import ASSEMBLY


def decode(raw):
    if len(raw)<112:
        raise ValueError('incomplete ACP1 header')
    magic,m,dst,s,f,vb,end,n,v,count=struct.unpack_from('<4s9I',raw)
    if (magic!=b'ACP1' or catalog().get((vb,end,n))!=m or not (dst and s and f)
        or v!=(end-vb)//44 or not 32<=count<=v<=65535 or len(raw)!=112+count*12):
        raise ValueError('bad ACP1 lengths or unknown stock layout')
    body=np.frombuffer(raw,dtype='<f4',offset=40).astype(float).reshape(-1,3)
    j,p=body[:6],body[6:]
    if not np.isfinite(body).all() or np.max(np.abs(p))>=30 or not np.array_equal(np.unique(p,axis=0),p):
        raise ValueError('bad point coordinates, order or duplicates')
    return (m,dst,s,f,vb,end,n,v),j,p,fit(j,m)[0]


def matched(file):
    folder=file.parent
    with file.open('rb') as stream:
        info,j,p,eye=decode(stream.read(112+65536*12))
    m,dst,s,f,vb,end,n,v=info
    records=rows(folder/'core-joints.txt',19)
    if not np.array_equal(records[records[:,0]==m,1:].astype('<f4'),j.reshape(1,-1)):
        raise ValueError('no unique matching rig in this session')
    if confirmed(folder).get((s,f))!=m:
        raise ValueError('ambiguous or missing core draw')
    with (folder/'core-draw.csv').open('rb') as stream:
        line=next(q for q in samples(stream,True) if q.stamp[:2]==(s,f))
        if not any(k[:3]==(n,2,44) and a==dst==b and offset==vb and first==0
                   for k,a,offset,b,_,first,*_ in line.bindings):
            raise ValueError('incorrect transfer destination')
    with (folder/'core-copy.csv').open() as source:
        c,=[r for r in csv.DictReader(source) if int(r['dst'])==dst and int(r['frame'])<=f]
        if (int(c['frame'])>=f or int(c['ms'])>line.stamp[2] or int(c['dst_offset']) or
            c['src_heap']!='2' or c['truncated']!='0' or not end<=int(c['bytes'])==int(c['dst_size'])):
            raise ValueError('invalid or incomplete transfer')
    with (folder/'core-bounds.csv').open() as source:
        b,=[r for r in csv.DictReader(source) if r['dst']==c['dst'] and r['ms']==c['ms']]
        lo,hi=np.array([[float(b[k+'_'+axis]) for axis in 'xyz'] for k in ('min','max')])
        raw=p*[-1,1,-1]
        if (int(b['vb_offset'])!=vb or int(b['vertices'])!=v or
            (raw<lo-1e-5).any() or (raw>hi+1e-5).any()):
            raise ValueError('axis mismatch or bounds outside measured volume')
    return m,j,p,eye


def of_interest(p,j,eye):
    distances=np.array([np.linalg.norm(p-q,axis=1).min() for q in j[2:]])
    shoulder=j[4:]-eye
    digital=(shoulder[:,2]>=.10)&(shoulder[:,2]>=.05*np.abs(shoulder[:,0]))
    return distances,digital


def shoulder_rings(j,p):
    """8070 only. Fit four visible 16-point circles in the shoulder plane."""
    sides=[]
    fits=[]
    for socket in j[4:]:
        q=p-socket
        slab=q[(np.abs(q[:,0])<=.08)&(np.abs(q[:,1:])<.50).all(axis=1)]
        sides.append(slab)
        r=np.linalg.norm(slab[:,1:],axis=1)
        for lo,hi in ((.13,.145),(.145,.159),(.159,.166),(.166,.18)):
            yz=slab[(r>=lo)&(r<hi),1:]
            if len(yz)!=16:
                return None
            w=np.column_stack([yz*2,np.ones(len(yz))])
            (y,z,c),_,rank,_=np.linalg.lstsq(w,(yz*yz).sum(axis=1),rcond=None)
            if rank!=3 or c<=0:
                return None
            radius=np.sqrt(c+y*y+z*z)
            fits.append([y,z,radius])
    left,right=sides
    if len(left)!=len(right) or len(left)>512:
        return None
    d=np.linalg.norm(left[:,None,:]*[-1,1,1]-right,axis=2)
    return np.array(fits).reshape(2,4,3),max(d.min(0).max(),d.min(1).max())


def proximity(seat,body,threshold=.05):
    # Nearest vertex pairs within the threshold only. A coarse grid makes
    # the cost independent of the extent of the model on each axis.
    cells={}
    for i,key in enumerate(np.floor(body/threshold).astype(int)):
        cells.setdefault(tuple(key),[]).append(i)
    grouped={}
    for i,key in enumerate(np.floor(seat/threshold).astype(int)):
        grouped.setdefault(tuple(key),[]).append(i)
    shifts=[(x-1,y-1,z-1) for x,y,z in np.ndindex((3,3,3))]
    hits=set()
    for (x,y,z),indexes in grouped.items():
        possible=[i for a,b,c in shifts for i in cells.get((x+a,y+b,z+c),())]
        for i in range(0,len(possible),128):
            selected=possible[i:i+128]
            for k in range(0,len(indexes),128):
                d=seat[indexes[k:k+128],None,:]-body[selected]
                hits.update(np.array(selected)[((d*d).sum(2)<=threshold**2).any(0)])
    return np.array(sorted(hits),dtype=int)


def view(m,j,p,eye,yaw,height,half):
    if not np.isfinite([yaw,height,half]).all() or not .001<=half<=10 or abs(height)>12:
        raise ValueError('invalid section offset or thickness')
    controls=np.unique(np.vstack([a.reshape(-1,3) for a,_ in cockpit()]),axis=0)
    near=proximity(controls,p-eye)
    dist,digital=of_interest(p,j,eye)
    c,s=np.cos(np.deg2rad(yaw)),np.sin(np.deg2rad(yaw))
    basis=np.array([[c,0,s],[0,1,0],[-s,0,c]])
    q,r,u=(p-eye)@basis,(j-eye)@basis,controls@basis
    fig=Image.new('RGB',(1440*AA,870*AA),BG)
    d=ImageDraw.Draw(fig)
    def label(x,y,text,size=17,col=TEXT):
        d.text((AA*x,AA*y),text,font=font(size),fill=col,anchor='lm')
    label(33,40,f'{ASSEMBLY[m]}   /   BD {m}',28)
    label(838,40,f'実測 {len(p):,} 点　 回転 {yaw:+.1f}°　 断面の厚み {half*2:.3f} m',19)
    label(33,92,'コアの頂点位置',18,MUTED)
    label(222,92,'座席・操縦系',18,CAB)
    label(417,92,'視点',18,EYE)
    label(517,92,'首と頭部',18,HEAD)
    label(675,92,'左右の肩',18,ARM)
    label(863,92,f'座席・操縦系の頂点まで 50 mm 以内　 {len(near)} 点',18,'#ff9d74')
    for k,(a,b,axis,y,title) in enumerate([(2,1,0,0,'側方　／　視点を通る縦断面'),(0,2,1,height,f'上方　／　視点から {height:+.3f} m')]):
        x=25+k*701
        label(x+12,147,title,18)
        d.rectangle((AA*x,AA*178,AA*(x+682),AA*670),outline=RULE,width=AA)
        pts=np.vstack([q,r,u])
        mid=(pts.max(0)+pts.min(0))*.5
        scale=min(636/np.ptp(pts[:,a]),450/np.ptp(pts[:,b]))
        def at(t):
            return ((x+341+(t[a]-mid[a])*scale)*AA,(424-(t[b]-mid[b])*scale)*AA)
        def dots(data,col,rad):
            for t in data:
                i,l=at(t)
                d.ellipse((i-rad,l-rad,i+rad,l+rad),fill=col)
        dots(q,'#253748',2)
        dots(q[np.abs(q[:,axis]-y)<=half],MUTED,3)
        dots(u[np.abs(u[:,axis]-y)<=half],CAB,3)
        dots(q[near][np.abs(q[near,axis]-y)<=half],'#ff9d74',4)
        dots(r[4:],ARM,9)
        dots(r[2:4],HEAD,9)
        dots([np.zeros(3)],EYE,9)
    label(35,711,'最寄りのコア頂点までの距離',18)
    for i,name in enumerate(['首','頭部','左肩','右肩']):
        label(373+165*i,711,f'{name}  {dist[i]*1000:.0f} mm',17,HEAD if i<2 else ARM)
    label(35,762,'肩の目隠し　'+'　　　'.join(name+('　デジタル処理' if dig else '　最小限のカバー') for name,dig in zip(['左肩','右肩'],digital)))
    label(35,822,'薄い背景は先頭の描画に使う頂点全体。関節と視点は断面の外も表示。頂点間の距離だけでは面の貫通や隙間は確定できません。',16,MUTED)
    return fig.resize((1440,870),Image.Resampling.LANCZOS)


def socket_sheet(m,j,p,eye):
    """Compare measured local slices with the opaque monitor footprint."""
    dist,digital=of_interest(p,j,eye)
    fig=Image.new('RGB',(1440*AA,698*AA),BG)
    d=ImageDraw.Draw(fig)
    def label(x,y,text,size=17,col=TEXT):
        d.text((AA*x,AA*y),text,font=font(size),fill=col,anchor='lm')
    label(34,38,f'{ASSEMBLY[m]}   /   関節と目隠しの位置',27)
    label(35,92,'関節中心の断面から 80 mm 以内の点',18,MUTED)
    label(485,92,'目隠しの不透明域・カバーの外接範囲',18,CAB)
    label(966,92,'関節中心',18,EYE)
    label(1142,92,'頭部中心の投影',18,HEAD)
    for k,(i,caption,a,b,axis) in enumerate([(4,'左肩　／　側面',2,1,0),(2,'首　／　上面',0,2,1),(5,'右肩　／　側面',2,1,0)]):
        x=39+k*465
        center=x+215
        scale=425
        d.rectangle((x*AA,179*AA,(x+430)*AA,609*AA),fill='#10212e')
        label(x,146,caption,18)
        mask=i==2 or digital[i-4]
        label(x+271,146,'デジタル処理' if mask else '最小カバー',17,CAB)
        def pos(u,v):
            return (AA*(center+u*scale),AA*(394-v*scale))
        if mask:
            radius=np.clip(.225*(j[2,1]-eye[1]),.151,.25) if i==2 else .19
            for h in range(-13,13):
                for t in range(-20,20):
                    u,v=abs((h+.5)/8),abs((t+.5)/16)
                    if max(v,u*.88,u*.67+v*.68)<=1.046+.115*((t+18)*.618034%1):
                        d.rectangle((*pos(h*radius/8,(t+1)*radius/16),*pos((h+1)*radius/8,t*radius/16)),'#205657')
        else:
            d.rectangle((*pos(-.19,.19),*pos(.19,-.19)),outline=CAB,width=2*AA)
        for g in np.arange(-.4,.41,.1):
            d.line([pos(g,-.5),pos(g,.5)],RULE,width=1)
            d.line([pos(-.5,g),pos(.5,g)],RULE,width=1)
        local=p-j[i]
        window=(np.abs(local[:,a])<.50)&(np.abs(local[:,b])<.50)&(np.abs(local[:,axis])<=.08)
        for t in local[window]:
            cx,cy=pos(t[a],t[b])
            d.ellipse((cx-3,cy-3,cx+3,cy+3),fill='#c6dfeb')
        if i==2:
            diff=j[3]-j[2]
            if abs(diff[a])<.49 and abs(diff[b])<.49:
                cx,cy=pos(diff[a],diff[b])
                d.ellipse((cx-10,cy-10,cx+10,cy+10),outline=HEAD,width=4)
        for axis_line in [(-.024,0,.024,0),(0,-.024,0,.024)]:
            d.line([pos(*axis_line[:2]),pos(*axis_line[2:])],EYE,width=4)
        label(x,637,f'断面内 {window.sum()} 点　 最近接 {dist[i-2]*1000:.0f} mm',17)
    label(39,675,'1 目盛り 100 mm。最近接は全頂点との三次元距離。肩の前方向は図の右、首の前方向は図の上。',16,MUTED)
    return fig.resize((1440,698),Image.Resampling.LANCZOS)


def test():
    j=np.array([[0,6,0],[0,6.2,0],[0,8,0],[0,8.1,0],[-1.6,7.7,0],[1.6,7.7,0]],'<f4')
    p=np.unique(np.random.default_rng(1).uniform([-2,6,-2],[2,8,2],(400,3)).astype('<f4'),axis=0)
    raw=struct.pack('<4s9I',b'ACP1',8070,6,10,101,303728,1665312,82758,30945,len(p))+j.tobytes()+p.tobytes()
    info,jj,pp,eye=decode(raw)
    assert info[0]==8070 and np.array_equal(jj,j) and np.array_equal(p,pp)
    for bad in [raw[:-1],raw+b' ',raw[:4]+bytes(4)+raw[8:],raw[:112]+raw[124:136]+raw[124:],raw[:-4]+struct.pack('<f',np.inf)]:
        try: decode(bad)
        except ValueError: continue
        raise AssertionError('invalid data accepted')
    probes=p[::13]+[.03,0,0]
    assert np.array_equal(proximity(probes,p),np.where((np.linalg.norm(probes[:,None]-p,axis=2)<=.05).any(0))[0])
    theta=np.arange(16)*np.pi/8
    circ=np.stack([theta*0,np.cos(theta),np.sin(theta)],axis=1)
    radii=[.142,.15,.162,.17]
    both=np.vstack([socket+[0,.001,0]+radius*circ for radius in radii for socket in j[4:]])
    fits,error=shoulder_rings(j,both)
    np.testing.assert_allclose(fits[0,:,2],radii)
    assert error<1e-6 and shoulder_rings(j,both[1:]) is None
    assert socket_sheet(info[0],jj,pp,eye).size==(1440,698)
    assert view(info[0],jj,pp,eye,32,.3,.1).size==(1440,870)
    print('ACP1 synthetic, invalid lengths/positions/layout, distance and slice tests OK')


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('path',type=Path,nargs='?')
    parser.add_argument('--yaw',type=float,default=0.)
    parser.add_argument('--height',type=float)
    parser.add_argument('--half',type=float,default=.12)
    parser.add_argument('--archive',action='store_true')
    parser.add_argument('--self-test',action='store_true')
    a=parser.parse_args()
    if a.self_test: test()
    elif not a.path: parser.error('supply a local ACP1 file')
    else:
        m,j,p,eye=matched(a.path)
        height=a.height if a.height is not None else j[4:,1].mean()-eye[1]
        print('model',m,'vertices',len(p),'nearest_m, digital',of_interest(p,j,eye))
        if m==8070 and (rings:=shoulder_rings(j,p)) is not None:
            print('left/right Y,Z,radius in mm',rings[0]*1000,'mirror deviation mm',rings[1]*1000)
        if a.archive:
            with tempfile.TemporaryDirectory() as folder:
                file=Path(folder)/f'bd{m}-sections.png'
                view(m,j,p,eye,a.yaw,height,a.half).save(file)
                sockets=Path(folder)/f'bd{m}-sockets.png'
                socket_sheet(m,j,p,eye).save(sockets)
                archive([file,sockets],'コア実測断面')
