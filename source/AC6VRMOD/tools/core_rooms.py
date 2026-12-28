"""The monitor's surface inside each of the 17 stock cores: table and picture for docs/core_seats.md.

The numbers are the `shape` of every row in src/monitor_seams.hpp, seat metres (the eye is 0, 1.05, -.28):
    (x/side)^4 + (s/depth)^4 + lean*u + (1-lean)*u^4 = 1,  h = max(0, y-.49), u = h/high, s = z+.28+.27*h
    depth = ahead for s>0, behind for s<0
Cores with a table of flat plates have those instead: dot(m, p-eye) = 1 for each plate m, a mirrored one for every m with a
sideways part; the display is what lies inside all of them.
Everything is counted for what the pilot can see. The interior (CAB03) keeps its real size.

    python -B tools/core_rooms.py [--sheet out.png] [--seams other.hpp] [--shapes other.json] [--plates other.json] [--check]
"""
from pathlib import Path
import json
import re
import struct
import sys

import numpy as np

sys.path.insert(0,str(Path(__file__).resolve().parent))
from core_seats import CORES,HOME,ROOT,clearance,hull,records
from verify_registration import fit

FOOT,RAKE,FLOOR=.49,.27,-.035
PARTS=('front','behind','side','roof')
ARMOUR=dict(front=.30,side=.15,roof=.15)              # wanted between the display and the outline, where the core has room


def shapes(file=None,seams=ROOT/'src/monitor_seams.hpp'):
    """core -> (side, ahead, behind, high, lean), or its flat plates {0: (a, b, c), ..} where it has some; 0 is the largest, for any
    other core. A file without a table of plates is read as well."""
    if file: return {int(k):tuple(v) for k,v in json.loads(Path(file).read_text(encoding='utf-8')).items()}
    text=Path(seams).read_text(encoding='utf-8')
    number=r'\s*(-?\d*\.?\d+)f?\s*'
    found=re.findall(r'\{(\d+),[^{}"]*\{'+','.join([number]*5)+r'\}',text)
    out={int(r[0]):tuple(map(float,r[1:])) for r in found};plates={}
    for core,*m in re.findall(r'\{(\d+),'+','.join([number]*3)+r'\}',text): plates.setdefault(int(core),[]).append(tuple(map(float,m)))
    if set(plates)-set(out): raise ValueError(f'plates of cores without a row: {sorted(set(plates)-set(out))}')
    return {**out,**{m:dict(enumerate(v)) for m,v in plates.items()}}


def flat(plates):
    """All plates of a core, the left ones too."""
    m=np.array(list(plates.values()),float);side=abs(m[:,0])>1e-6
    return np.concatenate([m,m[side]*[-1,1,1]])


def terms(p,s):
    if isinstance(s,dict):                           # by the way each plate faces: front, behind, side, roof
        m=flat(s);k=(p-HOME)@m.T;n=m/np.linalg.norm(m,axis=1)[:,None]
        face=np.where(n[:,1]>.80,3,np.where(abs(n[:,0])>.55,2,np.where(n[:,2]>0,0,1)))
        return np.stack([k[...,face==f].max(-1) if (face==f).any() else np.full(p.shape[:-1],-9.) for f in range(4)],-1)
    side,ahead,behind,high,lean=s
    x,y,z=np.moveaxis(p,-1,0)
    h=np.maximum(0,y-FOOT);q=z+.28+RAKE*h;u=h/high
    return np.stack([np.where(q>0,(q/ahead)**4,0),np.where(q<0,(q/behind)**4,0),(x/side)**4,lean*u+(1-lean)*u**4],-1)


def fill(p,s):
    """0..1 inside, more outside."""
    return terms(p,s).max(-1) if isinstance(s,dict) else terms(p,s).sum(-1)


def reach(d,inside,start=HOME):
    """Distance along the unit directions to the surface, from inside."""
    lo,hi=np.zeros(d.shape[:-1]),np.full(d.shape[:-1],3.)
    for _ in range(24):
        mid=(lo+hi)/2;ok=inside(start+d*mid[...,None])
        lo,hi=np.where(ok,mid,lo),np.where(ok,hi,mid)
    return lo


def interior():
    """Triangles of the cabin and their parts, seat metres."""
    raw=(ROOT/'offline/addons/cockpit.ac6mesh').read_bytes()
    if raw[:8]!=b'AC6CAB03': raise ValueError('expected CAB03')
    d=np.frombuffer(raw,'<f4',count=9*struct.unpack_from('<I',raw,8)[0],offset=12).reshape(-1,9)
    return d[:,:3].astype(float).reshape(-1,3,3),d[::3,8].astype(int)


def cut_away(p,part):
    """The footwell that src/cockpit.cpp leaves open (parts 0 and 5)."""
    x,y,z=abs(p[...,0]),p[...,1],p[...,2]
    rail=((x>.134)&(x<.162))|((x>.219)&(x<.246))
    pedal=(part==0)&(x>.109)&(y>.018)&(y<.28)&(z<.916)&((z>.70)|rail)
    return np.isin(part,(0,5))&(y<.463)&(z>.30)&(x<.274)&~pedal&((x<.112)|(y<.29)|(z>.915))


N=160
GRID=(np.arange(N)+.5)/N*2-1
FACES=np.array([((0,0,-1),(0,1,0),(1,0,0)),((0,0,1),(0,1,0),(-1,0,0)),((1,0,0),(0,0,-1),(0,1,0)),
                ((1,0,0),(0,0,1),(0,-1,0)),((1,0,0),(0,1,0),(0,0,1)),((-1,0,0),(0,1,0),(0,0,-1))],float)
_u,_v=np.meshgrid(GRID,GRID)
RAYS=np.stack([_u[...,None]*f[0]+_v[...,None]*f[1]+f[2] for f in FACES])
RAYS/=np.linalg.norm(RAYS,axis=-1,keepdims=True)


def look(eye,tri,part):
    """For every direction from an eye: metres to the interior (inf where the display shows) and its part."""
    far,kind=np.full((6,N,N),np.inf),np.full((6,N,N),-1)
    for k,f in enumerate(FACES):
        t=(tri-eye)@f.T
        ok=(t[:,:,2]>.02).all(1);t,q=t[ok],part[ok]
        w=t[:,:,:2]/t[:,:,2:]
        lo=np.maximum(0,np.ceil((w.min(1)+1)/2*N-.5)).astype(int);hi=np.minimum(N-1,np.floor((w.max(1)+1)/2*N-.5)).astype(int)
        for i in np.flatnonzero((hi>=lo).all(1)):
            a,b,c=w[i];area=(b[0]-a[0])*(c[1]-a[1])-(b[1]-a[1])*(c[0]-a[0])
            if abs(area)<1e-12: continue
            X=GRID[lo[i,0]:hi[i,0]+1][None,:];Y=GRID[lo[i,1]:hi[i,1]+1][:,None]
            wb=((X-a[0])*(c[1]-a[1])-(Y-a[1])*(c[0]-a[0]))/area
            wc=((b[0]-a[0])*(Y-a[1])-(b[1]-a[1])*(X-a[0]))/area
            wa=1-wb-wc
            r=np.sqrt(X*X+Y*Y+1)/np.maximum(1e-9,wa/t[i,0,2]+wb/t[i,1,2]+wc/t[i,2,2])
            s=(k,slice(lo[i,1],hi[i,1]+1),slice(lo[i,0],hi[i,0]+1))
            m=(wa>=0)&(wb>=0)&(wc>=0)&(r<far[s])
            if m.any(): m&=~cut_away(eye+RAYS[s]*r[...,None],np.full(m.shape,q[i]))
            far[s][m]=r[m];kind[s][m]=q[i]
    return far,kind


def seen():
    """Directions of the display from the seat's eye (above the canopy rail, and through the footwell), and the
    interior that a moving head sees: points and parts."""
    tri,part=interior()
    points,parts=[],[]
    for k,move in enumerate(((0,0,0),(.2,0,0),(-.2,0,0),(0,0,.2),(0,0,-.2),(0,.1,0),(0,-.15,0))):
        eye=HOME+np.array(move,float);far,kind=look(eye,tri,part);hit=~np.isinf(far)
        points.append(eye+RAYS[hit]*far[hit][:,None]);parts.append(kind[hit])
        if k==0: show=np.isinf(far)
    points,parts=np.concatenate(points),np.concatenate(parts)
    keep=(points[:,2]<.95)                           # the nose beyond the pedals is behind the console
    points,parts=points[keep],parts[keep]
    _,i=np.unique(np.rint(points/.02),axis=0,return_index=True)
    d=RAYS[show][::4]
    up=np.degrees(np.arcsin(d[:,1]));turn=abs(np.degrees(np.arctan2(d[:,0],d[:,2])))
    foot=((turn<40)&(up<-24))|(up<-36)
    return d[~foot],d[foot],points[i],parts[i]


def outside(h,eye,p): return float(max(0,-h.at(p-HOME+eye).min()))


def armour(h,eye,p,wall):
    """Metres from the display to the outline: straight ahead, sideways, up. The second thinnest percent."""
    x,y,z=np.moveaxis(p,-1,0);step=np.arange(0,2.41,.02);out={}
    for name,area,way in (('front',(wall==0)&(abs(x)<.40)&(y>.74)&(y<1.35),(0,0,1)),
                          ('side',(wall==2)&(y>.85)&(y<1.35)&(z>-.55)&(z<.35),(1,0,0)),('roof',wall==3,(0,1,0))):
        q=p[area];d=np.where((q[:,:1]<0)&(name=='side'),-1,1)*np.array(way,float)
        f=h.at((q-HOME+eye)[:,None]+d[:,None]*step[None,:,None])<=0
        out[name]=float(np.percentile(np.where(f.any(1),step[f.argmax(1)],step[-1]),2))
    return out


def measure(shape_of):
    """One dict per core. `before` is the display of 41x, the same in every core."""
    above,foot,cabin,part=seen()
    rail=(part==4)&(cabin[:,1]>=.5)&(cabin[:,2]<.6)
    old=lambda p:clearance(p)>0
    before=[HOME+d*reach(d,old)[:,None] for d in (above,foot)]
    up=np.degrees(np.arcsin(above[:,1]));turn=abs(np.degrees(np.arctan2(above[:,0],above[:,2])))
    top=shape_of.get(0,(.58,1.02,.39,1.13,.04));ROUND=reach(above,lambda p:(fill(p,top)<1)&(p[...,1]>FLOOR));OLD=reach(above,old)
    rows={}
    for m,(j,points) in records().items():
        h=hull(m,points);eye=fit(j,m,version=5)[0];s=shape_of.get(m,shape_of[0] if 0 in shape_of else None)
        now=lambda p:(fill(p,s)<1)&(p[...,1]>FLOOR)
        r=reach(above,now);p=HOME+above*r[:,None];low=HOME+foot*reach(foot,now)[:,None]
        neck=j[2]-eye+HOME
        patch=np.array([[a*.42,neck[1],neck[2]+b*.42] for a in np.linspace(-1,1,9) for b in np.linspace(-1,1,9) if a*a+b*b<=1.01])
        most=np.maximum(ROUND,OLD)
        rows[m]=dict(shape=s,more=float((r-most).max()),wide=float(abs(p[:,0]).max()),out=(outside(h,eye,before[0]),outside(h,eye,p)),foot=(outside(h,eye,before[1]),outside(h,eye,low)),
            rail=outside(h,eye,cabin[rail]),floor=outside(h,eye,cabin[~rail]),armour=armour(h,eye,p,terms(p,s).argmax(-1)),
            front=float(r[(turn<35)&(up>-15)&(up<35)].min()),top=float(r[up>70].min()),near=float(r.min()),
            lean=float(min(reach(above[::7],now,HOME+np.array(o,float)).min() for o in ((.2,0,0),(-.2,0,0),(0,0,.2),(0,0,-.1),(0,.15,0)))),
            neck=float(fill(patch,s).min()),arms=float(fill(j[4:]-eye+HOME+[[.07,-.02,0],[-.07,-.02,0]],s).min()))
    return rows


def check(rows,shape_of):
    """What must hold for every core, whatever its numbers."""
    top=shape_of[0] if 0 in shape_of else (.58,1.02,.39,1.13,.04);bad=[]
    for m,r in rows.items():
        s=r['shape']
        if isinstance(s,dict):
            if r['wide']>.605 or r['more']>.10: bad.append(f"{m}: larger than the common display ({r['more']*100:.0f} cm, {r['wide']*100:.0f} cm to each side)")
        elif s[0]!=top[0] or any(s[k]>top[k] for k in (1,2,3)) or not top[4]<=s[4]<=1: bad.append(f'{m}: larger than the common display, or another width')
        # 60 and 45 cm, as closely as the samples tell.
        if r['front']<.585 or r['top']<.44 or r['near']<.44: bad.append(f"{m}: too close to the eye ({r['front']:.2f}, {r['top']:.2f}, {r['near']:.2f})")
        if r['lean']<.20: bad.append(f'{m}: a moving head comes too close')
        if r['neck']<1 or r['arms']<1: bad.append(f'{m}: a cover of the neck or an arm lies in front of the display')
        if r['out'][1]>max(.03,r['rail']): bad.append(f"{m}: {r['out'][1]*100:.0f} cm outside the outline")
    return bad


def sheet(rows,file):
    """Sections of all cores: side and front, the display of 41x (red) and now (green), machine and armour outside it."""
    from PIL import Image,ImageDraw,ImageFont
    S,HIGH,LOW,VIEWS=100,3.5,-.33,((0,4.3,.05),(2,3.7,0.))           # px/m, m, m; (cut axis, width, centre)
    font=lambda n,b=False:ImageFont.truetype('C:/Windows/Fonts/meiryo%s.ttc'%('b' if b else ''),n)
    tri,_=interior();tri=tri[(tri[:,:,2].min(1)>-.92)&(tri[:,:,2].max(1)<.95)]
    def cut(axis,at):
        s=tri[:,:,axis]-at;k=((s>0).sum(1)%3)>0;t,s=tri[k],s[k];e=[]
        for a,b in ((0,1),(1,2),(2,0)):
            m=(s[:,a]>0)!=(s[:,b]>0);w=np.divide(s[:,a],s[:,a]-s[:,b],out=np.zeros(len(s)),where=m)
            e.append(np.where(m[:,None],t[:,a]+(t[:,b]-t[:,a])*w[:,None],np.nan))
        e=np.stack(e,1);i=np.argsort(np.isnan(e[...,0]),axis=1,kind='stable')[:,:2]
        return np.take_along_axis(e,i[...,None],1)-HOME
    lines={0:np.concatenate([cut(0,0.),cut(0,.19)]),2:np.concatenate([cut(2,0.),cut(2,-.28)])}
    data=records();wide=sum(int(v[1]*S) for v in VIEWS)+18;tall=int(HIGH*S)+84
    img=Image.new('RGB',(3*wide+6,6*tall+6),'#04070a');draw=ImageDraw.Draw(img)
    cm=lambda v:f'{v*100:.0f}'
    for i,(m,r) in enumerate(rows.items()):
        x,y=(i%3)*wide+8,(i//3)*tall+6
        draw.text((x+4,y),CORES[m],font=font(21,True),fill='#ffffff')
        draw.text((x+4,y+28),f"はみ出し　モニター {cm(r['out'][0])} → {cm(r['out'][1])}、足元のすき間の面 {cm(r['foot'][0])} → {cm(r['foot'][1])}　内装: 縁 {cm(r['rail'])}、足元 {cm(r['floor'])} cm",font=font(15),fill='#ffd37a' if r['out'][1]>.005 else '#8fe3a4')
        draw.text((x+4,y+51),f"装甲の厚み 前 {cm(r['armour']['front'])}・横 {cm(r['armour']['side'])}・天井 {cm(r['armour']['roof'])} cm　　目から正面 {cm(r['front'])}・天井 {cm(r['top'])} cm",font=font(16),fill='#d8cbb4')
        j,points=data[m];h=hull(m,points);eye=fit(j,m,version=5)[0]
        for axis,w,mid in VIEWS:
            u=2 if axis==0 else 0;W,H=int(w*S),int(HIGH*S)
            U,V=np.meshgrid((np.arange(2*W)+.5)/S/2+mid-w/2,LOW+HIGH-(np.arange(2*H)+.5)/S/2)
            q=np.zeros(U.shape+(3,));q[...,u]=U;q[...,1]=V;q[...,axis]=0 if axis==0 else eye[2]+.10
            core=h.at(q)>0;c=q-eye+HOME;f=fill(c,r['shape']);now=(f<1)&(c[...,1]>FLOOR)
            hatch=((np.arange(2*H)[:,None]+np.arange(2*W)[None])%14)<3
            pic=np.full(U.shape+(3,),(6,9,13),np.uint8)
            pic[core]=(74,66,54);pic[core&hatch]=(98,87,70);pic[now&core]=(14,27,34);pic[now&~core]=(176,96,28)
            pic[(core^np.roll(core,2,0))|(core^np.roll(core,2,1))]=(150,160,172)
            pic[(abs(clearance(c))<.010)&(c[...,1]>-.05)]=(255,92,92)
            slope=np.linalg.norm(np.stack(np.gradient(f),-1),axis=-1)*2*S
            green=((abs(f-1)<np.maximum(slope,1e-6)*.013)&(c[...,1]>-.04))|((abs(c[...,1]-FLOOR)<.012)&(f<1))
            pic[green&((c[...,1]>FOOT)|hatch)]=(92,240,140)
            tile=Image.fromarray(pic);t=ImageDraw.Draw(tile);to=lambda a:((a[u]-mid+w/2)*S*2,(LOW+HIGH-a[1])*S*2)
            for a,b in lines[axis]: t.line([to(a+eye),to(b+eye)],fill=(132,150,160))
            for at,colour,fillin in ((j[2],'#ff9fd0',None),(j[4],'#c9a6ff',None),(j[5],'#c9a6ff',None),(eye,'#fff59a','#fff59a')):
                a,b=to(at);t.ellipse((a-9,b-9,a+9,b+9),outline=colour,fill=fillin,width=3)
            img.paste(tile.resize((W,H),Image.LANCZOS),(x,y+78));x+=W+4
    x,y=2*wide+8,5*tall+6
    for k,(colour,text) in enumerate((('#ffffff','モニターの面をコアごとに合わせた断面（左: 横から、右: 前から）'),('#ff7070','赤: 今までの面（41x まで、全機共通）'),
            ('#6cf09a',f'緑: 新しい面（{sum(isinstance(r["shape"],dict) for r in rows.values())} 機は平らな板。点線は内装に隠れる所）'),('#c9b48c','茶の斜線: 面と外形の間（機械と装甲）'),('#e08a3a','橙: 外形の外へ出ている所'),
            ('#a9b8c4','灰: 内装（座席・計器盤・ペダル）と外形の線'),('#fff59a','黄: 目　桃: 首の関節　紫: 腕の付け根'),('#c0c8d0','横からの図は右が前。縮尺は全部同じ。外形の誤差は 5 cm ほど'))):
        draw.text((x+10,y+34+k*38),text,font=font(20 if k==0 else 18,k==0),fill=colour)
    img.save(file)
    return img.size


def main():
    import argparse
    a=argparse.ArgumentParser(description=__doc__,formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('--sheet',type=Path);a.add_argument('--shapes',type=Path);a.add_argument('--plates',type=Path);a.add_argument('--seams',type=Path,default=ROOT/'src/monitor_seams.hpp');a.add_argument('--check',action='store_true')
    a=a.parse_args();shape_of=shapes(a.shapes,a.seams)
    if a.plates: shape_of.update({int(k):{int(i):v for i,v in w['plates'].items()} for k,w in json.loads(a.plates.read_text(encoding='utf-8')).items()})
    missing=set(CORES)-set(shape_of)
    if missing: raise SystemExit(f'no shape for {sorted(missing)} (src/monitor_seams.hpp)')
    rows=measure(shape_of);cm=lambda v:f'{v*100:.0f}';two=lambda v:cm(v[0])+' → '+cm(v[1])
    print('|機体|前 ahead|天井 high|すぼまり lean|モニターのはみ出し|足元のすき間の面|内装の縁|内装の足元|厚み 前・横・天井|目から正面・天井|')
    print('|---|---|---|---|---|---|---|---|---|---|')
    for m,r in rows.items():
        s=r['shape'];print(f'|{CORES[m]}|'+(f'平らな板 {len(flat(s))} 枚|||' if isinstance(s,dict) else f'{s[1]:g}|{s[3]:g}|{s[4]:g}|')+f'{two(r["out"])}|{two(r["foot"])}|{cm(r["rail"])}|{cm(r["floor"])}|'+'・'.join(cm(r['armour'][k]) for k in ARMOUR)+f'|{cm(r["front"])}・{cm(r["top"])}|')
    print('half width at the widest, cm:',', '.join(f"{m} {r['wide']*100:.1f}" for m,r in rows.items()))
    print('beyond the common display at most, cm:',', '.join(f"{m} {r['more']*100:.0f}" for m,r in rows.items()))
    if a.sheet: print(sheet(rows,a.sheet))
    bad=check(rows,shape_of)
    if a.check:
        print('\n'.join(bad) if bad else 'all 17 displays hold: size, distance from the eyes, covers behind them, outline')
        raise SystemExit(bool(bad))


if __name__=='__main__':
    sys.stdout.reconfigure(encoding='utf-8')
    main()
