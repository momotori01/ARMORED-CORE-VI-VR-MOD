"""Offline measurement of a full Cockpit::bind WARP replay. No generated gauge values."""
import argparse, csv, hashlib, math, re, struct
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw, ImageFont

# Separate comparisons of source strokes. Coordinates relative to the original
# native texture's nominal rectangles. No OCR or estimates of game state.
probes = {
    'AP': [('AP-number', (180, 0, 373, 39))],
    'AP-bar': [('AP-fill', (57, 0, 304, 16))],
    'EN': [('EN-fill', (80, 0, 530, 28))],
    'repair': [('repair-count', (332, 0, 366, 24)), ('expansion-count', (39, 31, 106, 64))],
    'weapons': [(side + '-' + row, (x + dx, y, 144 + dx, y2))
                for side, dx in [('L', 0), ('R', 163)]
                for row, x, y, y2 in [('shoulder', 97, 0, 20), ('shoulder-reserve', 97, 25, 41),
                                      ('arm', 92, 66, 84), ('arm-reserve', 90, 90, 107)]]
}
names = ['AP','AP-bar','ACS','EN','repair','weapons','boost','objective']

def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def panel(mesh):
    with mesh.open('rb') as fp:
        magic, n = struct.unpack('<8sI',fp.read(12))
        assert magic==b'AC6CAB03'
        verts=np.fromfile(fp, '<f4', n*9).reshape(-1,9)
    lcd=verts[verts[:,8]==6]
    uv1=np.c_[lcd[:,6:8],np.ones(len(lcd))]
    M=np.linalg.lstsq(uv1,lcd[:,:3],rcond=None)[0]
    error=np.max(abs(uv1@M-lcd[:,:3]))
    assert error<.00005
    return M,error

def homography(M,p):
    angle=math.radians(float(p['pitch']))
    c,s=math.cos(angle),math.sin(angle)
    mat=M.copy()
    mat[2]-=[float(p[k]) for k in 'xyz']
    half=int(p['n'])/2
    f=half/float(p['tan'])
    return mat@np.array([[1,0,0],[0,c,-s],[0,s,c]])@np.array([[f,0,0],[0,-f,0],[half,half,1]])

def xy(H,u,v):
    a,b,z=np.array([u,v,1])@H
    return np.array([a/z,b/z])

def box(H,dest):
    l,t,r,b=dest
    points=np.array([xy(H,u,v) for u in (l,r) for v in (t,b)])
    return tuple(map(int, np.r_[np.floor(points.min(0)),np.ceil(points.max(0))]))

def slices(H,dest):
    l,t,r,b=box(H,dest)
    y,x=np.mgrid[t:b,l:r]
    a=np.linalg.inv(H).T
    def ax(row):
        return row[0]*(x+.5)+row[1]*(y+.5)+row[2]
    z=ax(a[2])
    return x,y,(ax(a[0])/z-dest[0])/(dest[2]-dest[0]),(ax(a[1])/z-dest[1])/(dest[3]-dest[1])

def check(packet,black,white,M,p,image,sections):
    H=homography(M,p)
    n=int(p['n'])
    assert image.shape==(n,n,3)
    rows=[]
    for key,(dest,source) in sections.items():
        if key == "objective":
            # This replay uses a live packet, not the UI.dds layout fixture.
            continue
        x0,y0,x1,y1=source
        # Match the reference grid used by section() for each class.
        k=1 if key in names[:4] else 1920/1916
        sx,sy,ex,ey=box(H,dest)
        # Midpoint of the LCD section, relative to gaze in the original eye.
        cx,cy=xy(H,(dest[0]+dest[2])/2,(dest[1]+dest[3])/2)
        tx=(2*cx/n-1)*float(p['tan'])
        ty=(2*cy/n-1)*float(p['tan'])
        yaw=round(math.degrees(math.atan(tx)),2)
        down=round(math.degrees(math.atan2(ty,math.hypot(1,tx))),2)
        assert 0<=sx<ex<=n and 0<=sy<ey<=n
        x,y,u,v=slices(H,dest)
        source_x=(x0+.5+(x1-x0-1)*u)*k-.5
        source_y=y0+(y1-y0-1)*v
        if key=='weapons':
            # Native 1080p section() maps the 6% middle gap to offsets 41..67.
            # Keep the original panel mask and probe the actual source rows.
            assert (y0,y1)==(907,1016)
            source_y=y0+np.interp(v,[0,.47,.53,1],[0,41,67,108])
        if key=='repair' and tuple(dest)==(.022,.625,.296,.823):
            # The expansion and repair/scan columns have different blank rows.
            # Preserve the linear mapping when replaying the previous layout.
            assert (y0,y1)==(917,1003)
            source_y=y0+np.where(u<.39,
                np.interp(v,[0,.045,.955,1],[0,10,77,85]),
                np.interp(v,[0,.55,.605,.974,1],[0,34,53,77,85]))
        ix=np.rint(source_x).astype(int)
        iy=np.rint(source_y).astype(int)
        mask=(u>=0)&(u<=1)&(v>=0)&(v<=1)
        src=black[iy,ix].max(2)
        output=image[y,x].max(2)
        raw=black[y0:y1, int(x0*k):math.ceil(x1*k)]
        alt=white[y0:y1, int(x0*k):math.ceil(x1*k)]
        transparent=int(not raw.any() and alt.min()==255)
        def report(label,test):
            # Strong source pixels, sampled at nearest native texel. Render
            # interpolation/contrast and scale marks can change edge pixels.
            strong=test&(src>=145)
            count=int(strong.sum())
            visible=test&(output>=128)
            def height(arr):
                r=np.flatnonzero(np.any(arr,axis=1))
                return int(np.ptp(r)+1) if len(r) else 0
            hit=int((strong&visible).sum())
            rows.append([packet,p['frame'],p['name'],label,sx,sy,ex,ey,yaw,down,transparent,
                         count,hit,round(hit/count,4) if count else '',height(visible)])
            if count and label in ['AP-number','AP-fill','EN-fill','repair-count','expansion-count',
                                   *[t[0] for t in probes['weapons']]]:
                assert hit>=.90*count,(p['name'],label,count,hit)
        report(key,mask)
        for probe,(l,t,r,b) in probes.get(key,[]):
            region=mask&(ix>=x0+l)&(ix<x0+r)&(iy>=y0+t)&(iy<y0+b)
            report(probe,region)
    return rows

def main():
    arg=argparse.ArgumentParser()
    for part in ('root','source','packet','replay','out'):
        arg.add_argument(part,type=Path)
    args=arg.parse_args()
    mesh=args.root/'offline/addons/cockpit.ac6mesh'
    M,err=panel(mesh)
    source=args.source.read_text(encoding='utf8')
    matches=re.findall(r'section\(uv,float4\(([^)]+)\),float4\(([^)]+)\)',source)
    assert len(matches)==len(names)
    sec={k:(list(map(float,a.split(','))),list(map(int,b.split(',')))) for k,(a,b) in zip(names,matches)}
    raw=args.packet.read_bytes()
    h=struct.unpack_from('<8s7Iqq',raw)
    assert h[:4]==(b'AC6DSP01',1920,1080,28) and h[6:8]==(1,1)
    black,white=np.frombuffer(raw,np.uint8,offset=104).reshape(2,1080,1920,4)[:,:,:,:3]
    poses=list(csv.DictReader((args.replay/'poses.tsv').open(),delimiter='\t'))
    assert len(poses)==6 and {p['name'] for p in poses}=={a+'-'+b for a in ['forward','down','detail'] for b in 'LR'}
    report=[]
    images={}
    for p in poses:
        assert h[4]==int(p['frame'])
        n=int(p['n'])
        name=p['name']
        im=np.fromfile(args.replay/(name+'.rgba'),np.uint8).reshape(n,n,4)[:,:,:3]
        rows=check(args.packet.parent.name,black,white,M,p,im,sec)
        for key in ('AP-number','AP-fill','EN-fill','weapons','repair'):
            assert next(row[-4] for row in rows if row[3]==key)>0, (name,key,'no bright samples in fixture')
        report+=rows
        images[name]=Image.fromarray(im)
        print(name,' '.join(f'{row[3]}={row[-1]}px {row[-2]}' for row in rows if row[3] in
                            ('AP-number','AP-fill','EN-fill','L-arm','R-arm','L-shoulder-reserve')))
    dest=args.out
    dest.mkdir(exist_ok=True,parents=True)
    with (dest/'checks.tsv').open('w',newline='',encoding='utf8') as f:
        wr=csv.writer(f,delimiter='\t')
        wr.writerow('packet frame view probe section_L section_T section_R section_B section_right_deg section_down_deg section_transparent strong_samples visible_samples hit_rate output_height_px'.split())
        wr.writerows(report)
    (dest/'inputs.txt').write_text(f'{args.packet.parent.name}\ncoreFrame {h[4]}\nqpc {h[8]}\nfrequency {h[9]}\nLCD fit max coordinate error {err:.9f} m\n'+
        ''.join(f'{f.name} {digest(f)}\n' for f in [args.packet,args.source,mesh,mesh.with_name('pilot.ac6mesh'),mesh.with_name('pilot.ac6cloth'),mesh.with_name('glove.ac6mesh')]),encoding='utf8')
    (dest/'poses.tsv').write_bytes((args.replay/'poses.tsv').read_bytes())
    for name,im in images.items():
        im.save(dest/(name+'.png'),compress_level=3)
    hud=Image.fromarray(black)
    hud.save(dest/'measured-hud.png')
    render_sheet(dest,hud,images,poses,M,h,args.packet.parent.name.split('-')[-1],report)

def render_sheet(dest,hud,images,poses,M,h,pid,rows):
    page=Image.new('RGB',(2000,1750),'#0c141b')
    draw=ImageDraw.Draw(page)
    def label(x,y,t,size=26,c='#c9d5dd',b=False):
        font=ImageFont.truetype('C:/Windows/Fonts/meiryo'+('b' if b else '')+'.ttc',size)
        draw.text((x,y),t,font=font,fill=c)
    label(40,24,'戦闘計器の視認性　｜　実測 HUD と操縦席の同倍率比較',42,'#f2f7fa',True)
    label(40,96,f'AC TEST    PID {pid}    F{h[4]}       D3D12 WARP     1920 × 1920 / 眼     眼間 64 mm     画像はすべて原寸',24)
    label(40,160,'01　分離 HUD 下部　　1920 × 1080 の黒背景面から抜粋',26,'#76dfeb',True)
    page.paste(hud.crop((0,832,1920,1020)),(40,210))
    empty=next(row[-5] for row in rows if row[3]=='ACS')
    note='ACS は黒白両面で透明なため、残量は判定できない。' if empty else 'ACS の残量換算は行っていない。'
    label(40,414,'AP は左端、EN は中央、弾数は右端。'+note,24)
    views={p['name']:p for p in poses}
    def crop(name,w,height):
        H=homography(M,views[name])
        cx,cy=np.rint(xy(H,.5,.5)).astype(int)
        l=max(0,min(cx-w//2,1920-w))
        t=max(0,min(cy-height//2,1920-height))
        return images[name].crop((l,t,l+w,t+height))
    for i,(name,title) in enumerate([('forward-L','02　正面　左眼  90°'),('down-L','03　下向き 27°　左眼  90°')]):
        x=40+i*980
        label(x,484,title,26,'#76dfeb',True)
        page.paste(crop(name,940,405),(x,534))
        def val(key):
            return next(row[-1] for row in rows if row[2]==name and row[3]==key)
        label(x,954,f"AP {val('AP-number')} px　リペア {val('repair-count')} px　右腕の弾数 {val('R-arm')} px　右肩の予備弾 {val('R-shoulder-reserve')} px",23)
    label(40,1021,'04　下向き 27°　左眼  44.1°　　確認用に画角を絞って再描画',26,'#76dfeb',True)
    page.paste(crop('detail-L',1860,560),(70,1072))
    label(40,1650,'文字高は各数字の領域で RGB 最大値 128 以上の行の縦幅。拡大画像の文字高は通常視野での大きさを示さない。',23)
    label(40,1694,'HUD 以外の景色は無地。頭や手の姿勢は検査用の設定で、実機での見え方や残量変化は未検証。',23)
    page.save(dest/'comparison.png')

if __name__=='__main__':
    main()
