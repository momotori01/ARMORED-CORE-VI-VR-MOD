"""Read already saved numbered garage PPMs once. Never captures or sends input."""
import argparse
import csv
from datetime import datetime
import json
from pathlib import Path
import re
from dataclasses import dataclass
import struct
import numpy as np
from PIL import Image,ImageDraw,ImageFont


ROOT=Path(__file__).resolve().parents[1]
REPORTS=ROOT/'build'/'tmp'/'garage-list'/'reports'
ANCHORS={
    'assembly':(0,0,220,20,202),
    'core_tab':(137,66,202,78,160),
    'core_title':(406,102,471,114,160),
    'parts_info':(405,197,530,207,120),
    'parts_spec':(405,728,535,740,120),
    'sort_default':(45,872,100,890,155),
}
def origin(rgb):
    if not (1870<=rgb.shape[1]<=1920 and 1030<=rgb.shape[0]<=1080):return None
    y,x=np.where(rgb[:90,:350].min(2)>202)
    if len(y)<600 or np.ptp(x)!=219 or np.ptp(y)!=19:return None
    return int(x.min()),int(y.min())
def align(rgb):
    loc=origin(rgb)
    if loc is None:return None
    x,y=loc
    return rgb[y:y+920,x:x+1100]
def glyph(view,box):
    x,y,x1,y1,threshold=box
    return view[y:y1,x:x1].min(2)>threshold
def change(a,b):
    return float(np.sum(a!=b)/max(1,np.sum(a|b)))
@dataclass
class Seen:
    index:int
    thumb:int
    size:int
    model:np.ndarray
    specs:np.ndarray
    comparison:bool


def spec_mask(a):
    # Relative to ASSEMBLY, five numerical rows. Plain values are white;
    # an unequipped preview adds red/blue values and matching arrows.
    region=a[747:900,973:1082].astype(np.int16)
    r,g,b=region.transpose(2,0,1)
    white=region.min(2)>150
    red=(r>135)&(r-g>50)&(r-b>40)
    blue=(b>130)&(b-r>60)&(b-g>25)
    mask=np.zeros((153,88),dtype=bool)
    colored=0
    for y in (756,782,808,860,886):
        band=slice(y-748,y-734)
        white_digits=white[band,:88]
        if 75<=white_digits.sum()<=640:
            mask[band]=white_digits
            continue
        for color in (red,blue):
            digits=color[band,:88]
            arrow=color[band,91:]
            if 75<=digits.sum()<=640 and 20<=arrow.sum()<=65:
                mask[band]=digits
                colored+=1
                break
        else:
            return None
    return mask,colored>0


def detect(rgb,template):
    a=align(rgb)
    if a is None or template is None:return None
    if any(change(glyph(a,b),glyph(template,b))>.08 for b in ANCHORS.values()):return None
    picks=[]
    for x0,x1 in [(43,56),(283,295)]:
        b=np.array([np.median(a[229+138*i:275+138*i,x0:x1,1]) for i in range(5)])
        # The list progressively darkens towards the bottom on these captures.
        b+=5*np.arange(5)
        marked=np.flatnonzero(b-np.median(b)>24)
        if len(marked)!=1:return None
        picks.append(int(marked[0])+1)
    if picks[0]!=picks[1]:return None
    thumb=np.flatnonzero(a[155:848,29:35].min(2).mean(1)>130)+155
    if not 90<=len(thumb)<=550 or not np.all(np.diff(thumb)==1):return None
    model=glyph(a,(405,120,958,150,150))
    stats=spec_mask(a)
    if stats is None or not 400<model.sum()<6000:return None
    return Seen(picks[0],int(thumb.min()),len(thumb),model,*stats)
def compare(a,b):
    if a is None or b is None:return 'unknown'
    dm,ds=change(a.model,b.model),change(a.specs,b.specs)
    if abs(b.size-a.size)>1:return 'viewport_unverified'
    if abs(b.thumb-a.thumb)>1:
        # A five-item viewport moves by one fifth of one thumb length.
        step=(a.size+b.size)/10.
        top,bottom=sorted((a,b),key=lambda s:s.thumb)
        wrapped=(top.index==1 and bottom.index==5 and
                 abs(top.thumb-159)<=2 and abs(bottom.thumb+bottom.size-844)<=2)
        if dm>.22 and ds>.13:
            if wrapped:return 'wrap'
            if b.index==a.index and abs(abs(b.thumb-a.thumb)-step)<=2:return 'scroll'
        return 'viewport_unverified'
    if b.index==a.index and dm<.05 and ds<.05:return 'same'
    if abs(b.index-a.index)==1 and dm>.22 and ds>.13:return 'different_row'
    return 'unknown'

LABELS={
    1400:('134408-608','BD 1400'),8040:('134434-154','BD 8040'),
    1080:('134442-164','BD 1080'),7010:('134451-753','BD 7010'),
    8060:('134459-726','BD 8060'),6010:('134507-701','BD 6010'),
    8020:('134514-073','BD 8020'),8010:('134522-112','BD 8010'),
    8030:('134528-495','BD 8030'),8031:('134534-871','BD 8031'),
    1010:('134541-262','BD 1010'),1011:('134547-666','BD 1011'),
    2010:('134554-050','BD 2010'),4010:('134600-446','BD 4010'),
    3010:('134606-834','BD 3010'),5010:('134613-244','BD 5010'),
    8070:('134648-472','BD 8070')}

def reference(path,size):
    try:
        with Image.open(path) as im:
            if im.size==size:
                return np.asarray(im.convert('RGB'))
    except (OSError,ValueError):
        pass
    return None


@dataclass
class References:
    assembly:np.ndarray|None
    garage:np.ndarray|None
    titles:dict
    warnings:list


def load_references(root):
    # The caller may have no private reference images. Missing references
    # disable that classification; never pick a nearest name from a partial set.
    archive=root/'offline'/'addons'
    history=root/'確認画像'
    sample='01-*.png' # the only first page of that recording
    warnings=[]
    assembly=None
    for path in [*(archive/'core-20261221-131342-56612').glob(sample),
                 *(history/'20261221-132613_ガレージ終盤3枚').glob(sample)]:
        rgb=reference(path,(1906,1053))
        if rgb is not None:
            assembly=align(rgb)
            if assembly is not None:
                break
    if assembly is None:
        warnings.append('CORE一覧の参照画像なし。画面と選択行は未確認。')
    garage=reference(archive/'core-20261221-190556-55268'/'garage.ppm',(1920,1080))
    if garage is None:
        warnings.append('ガレージの参照画像なし。開始画面は未確認。')
    bank={}
    for k,(code,_) in LABELS.items():
        image=reference(history/'20261221-134333_コア名'/(code+'.png'),(874,135))
        if image is None:
            continue
        mask=glyph(image,(110,89,663,119,150))
        if 400<mask.sum()<6000:
            bank[k]=mask
    if len(bank)!=len(LABELS):
        warnings.append(f'型番参照画像が不足（{len(bank)}/{len(LABELS)}）。型番の照合を停止。')
        bank.clear()
    return References(assembly,garage,bank,warnings)


LAYOUT={int(i):tuple(map(int,(a,b,c))) for i,a,b,c in re.findall(
    r'AC6_LAYOUT\((\d+),(\d+),(\d+),(\d+)\)',(ROOT/'src'/'stock_layouts.inc').read_text(encoding='utf-8'))}
def name_match(mask,bank):
    if len(bank)!=len(LABELS):return None,None
    scores=sorted((change(mask,ref),k) for k,ref in bank.items())
    dist,k=scores[0]
    return (k if dist<=.13 and scores[1][0]-dist>.1 else None),round(dist,4)

def points(path):
    if not 424<=path.stat().st_size<=112+65535*12:raise ValueError('size')
    data=path.read_bytes()
    magic,k,dst,sample,frame,vb,nxt,indices,vertices,count=struct.unpack_from('<4s9I',data)
    if magic==b'ACP1':
        name,offset=f'core-points-{k}.bin',112
    elif magic==b'ACS1':
        name,offset=f'core-shell-{k}.acs',40
    else:
        raise ValueError('unknown point format')
    if (path.name!=name or not min(dst,sample,frame)
        or LAYOUT.get(k)!=(vb,nxt,indices) or (nxt-vb)//44!=vertices
        or not 32<=count<=vertices<=65535 or len(data)!=offset+count*12):
        raise ValueError('header')
    floats=np.frombuffer(data,dtype='<f4',offset=40)
    if not np.isfinite(floats).all() or np.max(np.abs(floats))>=30:raise ValueError('coordinates')
    x,y,z=np.frombuffer(data,dtype='<f4',offset=offset).reshape((-1,3)).T
    order=(x[1:]>x[:-1])|((x[1:]==x[:-1])&((y[1:]>y[:-1])|((y[1:]==y[:-1])&(z[1:]>z[:-1]))))
    if not order.all():raise ValueError('order')
    return k,dict(frame=frame,sample=sample,count=count,dst=dst,format=magic.decode('ascii'),file=name,offset=offset)


def catalog(folder):
    clouds={}
    rejected=[]
    for path in sorted([*folder.glob('core-points-*.bin'),*folder.glob('core-shell-*.acs')]):
        try:
            k,info=points(path)
            if k in clouds:
                # A late rig can supersede an earlier shell of the same model.
                # Never associate two different shapes by filename alone.
                first=clouds[k]
                if payload(folder,first).tobytes()!=payload(folder,info).tobytes():
                    rejected.append(first['file'])
                    del clouds[k]
                    raise ValueError('conflicting clouds')
                if first['format']=='ACP1':continue
            clouds[k]=info
        except (OSError,ValueError,struct.error):
            rejected.append(path.name)
    return clouds,rejected


def payload(folder,c):
    return np.fromfile(folder/c['file'],dtype='<f4',offset=c['offset']).reshape(-1,3)


def rig(folder,c):
    if c['format']!='ACP1':raise ValueError('no rig')
    return np.fromfile(folder/c['file'],dtype='<f4',count=18,offset=40).reshape(6,3)


def validate_session(folder,clouds):
    """Match the upload, its exact draw and any six measured joint positions."""
    def rows(name):
        with (folder/name).open(encoding='utf-8') as f:
            yield from csv.DictReader(f)
    for c in clouds.values():
        c['verified']=False
    try:
        copies=list(rows('core-copy.csv'))
        targets={(str(c['sample']),str(c['frame'])) for c in clouds.values()}
        draws=[d for d in rows('core-draw.csv') if (d['sample'],d['frame']) in targets]
    except (OSError,KeyError,csv.Error,UnicodeError):
        return
    joints=folder/'core-joints.txt'
    records=[line.split() for line in joints.read_text(encoding='utf-8').splitlines()] if joints.is_file() else []
    for k,c in clouds.items():
        vb,nxt,indices=LAYOUT[k]
        dst=str(c['dst'])
        try:
            copy,=[r for r in copies if r['dst']==dst and int(r['frame'])<=c['frame']]
            if not (int(copy['frame'])<c['frame'] and copy['truncated']=='0' and copy['src_heap']=='2'
                    and copy['dst_offset']=='0' and nxt<=int(copy['bytes'])==int(copy['dst_size'])):
                continue
            if not any(d['sample']==str(c['sample']) and d['frame']==str(c['frame']) and
                       d['vb']==d['ib']==dst and d['truncated']=='0' and d['index_size']=='2' and
                       d['stride']=='44' and d['first_index']=='0' and int(d['ms'])>=int(copy['ms']) and
                       int(d['vb_offset'])==vb and int(d['index_count'])==indices for d in draws):
                continue
            if c['format']=='ACP1':
                values,=[line[1:] for line in records if line and line[0]==str(k)]
                if not np.array_equal(rig(folder,c).ravel(),np.asarray(values,dtype='<f4')):continue
            c['verified']=True
        except (OSError,ValueError,KeyError,TypeError):
            continue


def compare_clouds(folder,clouds,previous):
    prior,bad=catalog(previous)
    validate_session(previous,prior)
    result={}
    for k in sorted(clouds.keys() & prior.keys()):
        a,b=clouds[k],prior[k]
        if not (a['verified'] and b['verified']):continue
        x,y=payload(folder,a),payload(previous,b)
        # Both files are already sorted and deduplicated. Source mesh order
        # is discarded by the recorder and cannot be reconstructed here.
        identical=x.tobytes()==y.tobytes()
        item=dict(byte_equal=identical,same_order=bool(np.array_equal(x,y)),count=len(x))
        if len(x)==len(y):
            item['max_sorted_delta_m']=float(np.linalg.norm(x.astype(float)-y,axis=1).max())
        if a['format']==b['format']=='ACP1':
            item['max_joint_delta_m']=float(np.linalg.norm(rig(folder,a).astype(float)-rig(previous,b),axis=1).max())
        result[k]=item
    return dict(previous=previous.name,invalid=bad,common=result)

def status(rgb,s,refs):
    if s:return 'CORE一覧候補'
    a=align(rgb)
    if refs.assembly is not None and a is not None and change(glyph(a,ANCHORS['assembly']),glyph(refs.assembly,ANCHORS['assembly']))<.08:
        return 'ASSEMBLY・一覧未確認'
    if rgb.shape!=(1080,1920,3):return '不明・解像度'
    if refs.garage is not None and all(change(glyph(rgb,b),glyph(refs.garage,b))<.09 for b in [
            (85,46,260,77,175),(147,146,318,172,175),(147,205,354,231,175)]):
        if np.mean(rgb[140:175,124:142].min(2))-np.mean(rgb[200:236,123:142].min(2))>40:
            return 'GARAGE・AC DESIGN候補'
        return 'GARAGE・行不明'
    if refs.garage is None:return '不明・目視確認'
    if (rgb[366:498,240:560].min(2)>190).sum()>21000:return 'タイトル候補'
    if (rgb[:80,:360].mean()<3 and 8200<(rgb[404:569,643:1263].min(2)>145).sum()<9100):
        return 'タイトル・ダイアログ候補'
    return '不明・目視確認'

def stamp(path):
    try:
        first=path.with_suffix('.txt').read_text(encoding='ascii').splitlines()[0].strip()
        return int(first) if 0<len(first)<=10 and first.isdecimal() and 0<int(first)<2**32 else None
    except (OSError,UnicodeError,IndexError):return None

def analyze(folder,paths,prefix,refs,previous=None):
    clouds,bad=catalog(folder)
    validate_session(folder,clouds)
    results=[]
    prior=None
    last_frame=None
    last_number=None
    for path in paths:
        number=int(path.stem.split('-')[1])
        if last_number is not None and number!=last_number+1:
            prior=None
        last_number=number
        frame=stamp(path)
        item=dict(file=path.name,frame=frame)
        try:
            with Image.open(path) as im:
                if im.format!='PPM' or im.size!=(1920,1080):raise ValueError()
                rgb=np.array(im.convert('RGB'))
        except (OSError,ValueError):
            item.update(status='未完成または規格外',change='判定保留',points='照合不可')
            results.append(item)
            prior=None
            last_frame=None
            continue
        s=detect(rgb,refs.assembly)
        k,dist=name_match(s.model,refs.titles) if s else (None,None)
        event='比較なし'
        stale=not frame or (last_frame and frame<=last_frame)
        if stale:
            event='フレーム不明・逆順'
        elif prior and s and last_frame:
            transition=compare(prior,s)
            if not k or not name_match(prior.model,refs.titles)[0]:
                transition='unknown'
            event={'same':'同じ選択候補','different_row':'行・型番・数値が変化',
                   'scroll':'一覧が1行移動・型番と数値が変化','wrap':'一覧の端を移動・型番と数値が変化',
                   'viewport_unverified':'一覧移動・目視確認','unknown':'判定保留'}[transition]
            item.update(name_delta=round(change(prior.model,s.model),4),specs_delta=round(change(prior.specs,s.specs),4))
        label=LABELS[k][1] if k else ('型番不明' if s else '')
        cloud=clouds.get(k)
        point='照合不可' if k is None else '対応点群なし'
        if cloud:
            relation='時刻不明' if not frame else ('同じフレーム' if cloud['frame']==frame else
                       ('以前に記録' if cloud['frame']<frame else '後で記録'))
            kind='骨格付き' if cloud['format']=='ACP1' else '外形のみ'
            if not cloud['verified']:kind='ログ未照合'
            point=f"{kind} {cloud['count']:,}点 / {relation} F{cloud['frame']}"
        item.update(status=status(rgb,s,refs),row=s.index if s else None,scroll=s.thumb if s else None,
                    comparison=s.comparison if s else None,
                    model=k,label=label,name_error=dist,change=event,points=point)
        results.append(item)
        prior=None if stale else s
        if not stale:last_frame=frame
    report=dict(source=str(folder),warnings=refs.warnings,valid_clouds=clouds,invalid_clouds=bad,items=results)
    if previous is not None:
        report['comparison']=compare_clouds(folder,clouds,previous)
    (prefix/'report.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
    render(paths,report,prefix)
    summary(paths,report,prefix)
    return report

def render(paths,report,prefix):
    rows=report['items']
    regular=ImageFont.truetype('C:/Windows/Fonts/meiryo.ttc',18)
    bold=ImageFont.truetype('C:/Windows/Fonts/meiryob.ttc',20)
    for page in range(0,len(rows),6):
        part=rows[page:page+6]
        im=Image.new('RGB',(1480,144+210*len(part)),'#101820')
        d=ImageDraw.Draw(im)
        d.text((22,17),'ガレージ記録　／　要目視確認',font=bold,fill='#e9f5ff')
        ids=', '.join(map(str,report['valid_clouds'])) or 'なし'
        d.text((22,54),'フォルダ内の点群ID  '+ids+'　　型番との一致は、当該フレームでの計測成功を保証しません。',font=regular,fill='#adbed0')
        note='入力元  '+report['source'][-88:]
        if report['warnings']:note='参照画像が不足しています。候補を目視確認してください。'
        d.text((22,87),note,font=regular,fill='#97abbc')
        for j,r in enumerate(part):
            y=132+210*j
            d.rectangle((15,y,1465,y+199),fill='#1c2a37')
            if 'model' in r:
                with Image.open(paths[page+j]) as p:
                    im.paste(p.resize((320,180)),(24,y+10))
                    if r.get('row'):
                        im.paste(p.crop((450,135,1020,203)),(355,y+13))
                        im.paste(p.crop((42,86,430,192)).resize((294,80)),(355,y+100))
                        im.paste(p.crop((890,746,1182,925)).resize((183,112)),(722,y+82))
                    else:
                        im.paste(p.crop((58,28,466,331)).resize((238,177)),(355,y+11))
                        im.paste(p.crop((578,340,1342,800)).resize((290,175)),(620,y+11))
            d.text((945,y+12),r['file']+'  /  F'+str(r['frame'] or '?'),font=regular,fill='#aec7da')
            mode='  比較表示' if r.get('comparison') else ''
            d.text((945,y+46),r['status']+(f"  {r['row']}行目" if r.get('row') else '')+mode,font=bold,fill='#90e2d5')
            d.text((945,y+80),r.get('label','')+('   #'+str(r['model']) if r.get('model') else ''),font=regular,fill='white')
            d.text((945,y+117),r['change'],font=regular,fill='#efc38e')
            d.text((945,y+151),'点群  '+r['points'],font=regular,fill='#a6bece')
        im.save(prefix/f'overview-{page//6+1:02}.png')

def summary(paths,report,prefix):
    selected={}
    for path,item in zip(paths,report['items']):
        if item.get('model'):
            selected.setdefault(item['model'],(path,item))
    if not selected:return
    clouds=report['valid_clouds']
    comparison=report.get('comparison',{})
    repeated=comparison.get('common',{})
    source=Path(report['source']).name
    image=Image.new('RGB',(1440,1260),'#0e151c')
    draw=ImageDraw.Draw(image)
    ink,muted,aqua,amber='#eff5fa','#a6b8c8','#6ce0d0','#efbd80'
    def text(x,y,s,size=18,color=ink,bold=False):
        font=ImageFont.truetype('C:/Windows/Fonts/'+('meiryob.ttc' if bold else 'meiryo.ttc'),size)
        draw.text((x,y),s,fill=color,font=font,anchor='lt')
    verified={k:c for k,c in clouds.items() if c['verified'] and k in selected}
    rigs=sum(c['format']=='ACP1' for c in verified.values())
    text(36,32,'純正コアの外形と骨格の照合',34,ink,True)
    text(766,44,f'型番  {len(selected)} / {len(LABELS)}',22)
    text(984,44,f'骨格付き  {rigs}',22,aqua,True)
    text(1220,44,f'外形のみ  {len(verified)-rigs}',22,amber,True)
    text(36,95,'今回   '+source+'      /      比較元   '+comparison.get('previous','指定なし'),18,muted)
    for x,s in [(46,'画像'),(133,'ゲーム内の型番'),(714,'ID'),(842,'点群の種類'),(1012,'点数'),(1160,'記録 F'),(1289,'前回比較')]:
        text(x,158,s,18,muted,True)
    for i,(k,(path,item)) in enumerate(selected.items()):
        y=195+52*i
        c=verified.get(k)
        measured=c and c['format']=='ACP1'
        color=aqua if measured else amber
        draw.rectangle((30,y,1408,y+48),fill=('#152630' if i%2 else '#182d38') if measured else '#332922')
        text(46,y+16,path.stem.split('-')[-1],18,muted)
        with Image.open(path) as rgb:
            view=align(np.asarray(rgb.convert('RGB')))
            if view is not None:image.paste(Image.fromarray(view[116:150,401:953]),(133,y+7))
        text(714,y+15,str(k),20,ink,True)
        text(842,y+16,'骨格付き' if measured else ('外形のみ' if c else '未照合'),18,color,True)
        if c:
            text(1012,y+15,f"{c['count']:,}",19,ink)
            text(1160,y+15,str(c['frame']),18,muted)
        result=repeated.get(k)
        label='—' if result is None else ('一致' if result['byte_equal'] else '差あり')
        text(1291,y+16,label,18,aqua if label=='一致' else muted)
    same=[r for r in repeated.values() if r['byte_equal']]
    rig_delta=[r['max_joint_delta_m'] for r in same if 'max_joint_delta_m' in r]
    if same:
        line=f"前回と同じ {len(same)} 種、計 {sum(r['count'] for r in same):,} 点で保存順と座標がバイト単位で一致。"
        if rig_delta:line+=f"  {len(rig_delta)} 種の関節座標の最大差 {max(rig_delta)*1000:.4g} mm。"
        text(36,1110,line,19,ink)
    text(36,1158,'骨格付きは6関節と外形の記録。外形のみは関節座標を含まず、首や腕の取り付け位置は未確定。',18,muted)
    text(36,1202,'記録 F は保存時の描画フレーム。点は重複を除き座標順で保存。元モデルの頂点順や面は比較対象外。',18,muted)
    image.save(prefix/'core-overview.png')


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('folder',type=Path)
    parser.add_argument('--compare',type=Path,help='Previous session for point and joint comparison')
    args=parser.parse_args()
    folder=args.folder.resolve()
    previous=args.compare.resolve() if args.compare else None
    if previous and (not previous.is_dir() or previous.samefile(folder)):
        parser.error('Choose a different existing session for comparison')
    paths=sorted([p for p in folder.glob('inspect-*.ppm') if re.fullmatch(r'inspect-\d{3,}\.ppm',p.name)],
                 key=lambda p:int(p.stem.split('-')[1]))
    if not paths:parser.error('No numbered inspect-001.ppm files')
    out=REPORTS/datetime.now().strftime('%Y%m%d-%H%M%S-%f')
    out.mkdir(parents=True)
    refs=load_references(ROOT)
    for note in refs.warnings:print(note)
    result=analyze(folder,paths,out,refs,previous)
    for item in result['items']:
        print(item['file'],item['status'],item.get('row') or '-',item.get('label') or '-',item['change'],item['points'])
    for kind in ['ACP1','ACS1']:
        print(kind,sorted(k for k,c in result['valid_clouds'].items() if c['verified'] and c['format']==kind))
    print('invalid',result['invalid_clouds'])
    print(out)
if __name__=='__main__':
    main()
