"""Run the deterministic 144-pair CPU sequence, preserving a dated diagnostic."""
import argparse
from datetime import datetime
import json
from math import ceil
from pathlib import Path
from statistics import median
import subprocess
from PIL import Image,ImageDraw,ImageFont

ROOT=Path(__file__).resolve().parents[1]
BUILD=ROOT/'build'/'hud-research'


def collect(exe):
    src=Image.open(ROOT/'参考'/'UI.jpg').convert('RGBA').crop((0,107,1916,1187))
    raw=src.tobytes()
    command=[str(exe),'1916','1080']
    rgba=subprocess.check_output([*command,'fixture'],input=raw)[:len(raw)]
    data=subprocess.check_output([*command,'motion'],input=rgba).decode('ascii')
    frames=[]
    for line in data.splitlines():
        if not line.strip():
            continue
        i,event,amount,ap,x,y,px,py,usec=line.split()
        frames.append(dict(index=int(i),event=event,truth=int(amount),ap=float(ap)*100 if float(ap)>=0 else None,
                           x=int(x),y=int(y),px=int(px) if int(px)>=0 else None,py=int(py) if int(py)>=0 else None,
                           us=float(usec)))
    if [f['index'] for f in frames]!=list(range(144)):
        raise ValueError('Incomplete sequence')
    # Independent validity oracle. A blackout and a missing component differ.
    for f in frames:
        valid_ap=f['event'] in ('ok','hidden_arc','two_sights')
        valid_fcs=f['event'] in ('ok','empty_bar')
        if valid_ap!=(f['ap'] is not None) or valid_fcs!=(f['px'] is not None):
            raise AssertionError(f)
    return frames


def summarize(frames):
    ordinary=sorted(f['us']/1000 for f in frames if f['event']=='ok')
    errors=[abs(f['ap']-f['truth']) for f in frames if f['ap'] is not None]
    centers=[max(abs(f['x']-f['px']),abs(f['y']-f['py'])) for f in frames if f['px'] is not None]
    restored=[f for prev,f in zip(frames,frames[1:]) if prev['event']!='ok' and f['event']=='ok']
    jump=max(abs(a['px']-b['px']) for a,b in zip(frames,frames[1:]) if None not in [a['px'],b['px']])
    return dict(p50ms=median(ordinary),p95ms=ordinary[ceil(len(ordinary)*.95)-1],n=len(ordinary),
                ap_error=max(errors),center_error=max(centers),jump=jump,restored=len(restored),
                withheld=sum(f['ap'] is None and f['px'] is None for f in frames))


def sheet(frames,stats,dest):
    im=Image.new('RGB',(1440,890),'#0e151c')
    d=ImageDraw.Draw(im)
    ink='#eff5fa'
    gray='#a5b8ca'
    aqua='#6ce0d0'
    blue='#87bffa'
    amber='#ffc47e'
    def label(x,y,text,size=20,color=ink,bold=False):
        font=ImageFont.truetype('C:/Windows/Fonts/'+('meiryob.ttc' if bold else 'meiryo.ttc'),size)
        d.text((x,y),text,fill=color,font=font,anchor='lt')
    label(38,32,'連続フレームでの自機APと照準の判定',33,ink,True)
    label(954,39,'AC6VR   /   144 PAIRS   •   CPU',21,gray,True)
    label(38,86,'提供画像1枚のゲージ長と照準位置を加工した模擬試験。数値の読み取りや実戦の記録は含まない。',20,amber)
    d.rectangle((34,132,1406,590),fill='#16232e')
    label(60,156,'最初の48ペア',23,ink,True)
    label(344,160,'灰色は入力値、水色と青は検出値。判定を保留した区間は灰色だけを表示。',18,gray)
    label(1157,160,'橙の縦線は異常試験',17,amber)
    x=lambda i:165+25*i
    for title,y,base,scale,t,a,color in [('AP',228,100,1.2,'truth','ap',aqua),('照準 X',389,1916,.065,'x','px',blue)]:
        label(61,y+50,title,21,color,True)
        label(62,y-6,'100%' if t=='truth' else '1916 px',16,gray)
        label(62,y+112,'0%' if t=='truth' else '0 px',16,gray)
        for offset in (0,60,120):
            d.line((148,y+offset,1360,y+offset),fill='#304553')
        for f in frames[:48]:
            i=f['index']
            xx=x(i)
            yy=y+round((base-f[t])*scale)
            d.ellipse((xx-4,yy-4,xx+4,yy+4),fill='#758498')
            if f[a] is None:
                continue
            yy=y+round((base-f[a])*scale)
            d.ellipse((xx-5,yy-5,xx+5,yy+5),fill=color)
            if i and frames[i-1][a] is not None:
                d.line((x(i-1),y+round((base-frames[i-1][a])*scale),xx,yy),fill=color,width=2)
    for f in frames[:48]:
        i=f['index']
        xx=x(i)
        if f['event']!='ok':
            d.line((xx,527,xx,535),fill=amber,width=3)
        if i%4==0:
            label(xx-7,547,str(i),16,gray)
    label(60,546,'ペア',16,gray)
    for left,right in [(34,702),(720,1406)]:
        d.rectangle((left,610,right,812),fill='#16232e')
    label(57,634,'欠損・重複・逆順・メニューへの切り替え',21,ink,True)
    label(57,680,f"両方を保留した {stats['withheld']} ペアで古い値の持ち越し 0 件",19,aqua)
    label(57,724,f"正常入力への復帰 {stats['restored']} 回すべてで、最初のペアから再検出。",18,gray)
    label(57,765,'片側の弧が消えた場合は照準だけ、空ゲージならAPだけを保留。',17,gray)
    label(743,634,'誤差と処理時間',21,ink,True)
    label(743,680,f"最大誤差   ゲージ {stats['ap_error']:.2f} ポイント   照準 {stats['center_error']} px",19,blue)
    label(743,724,f"連続して検出した照準の最大横移動は {stats['jump']} px。",18,gray)
    label(743,765,f"正常 {stats['n']} ペアの CPU 中央値 {stats['p50ms']:.2f} ms、95%点 {stats['p95ms']:.2f} ms",18,gray)
    label(38,844,'1916 × 1080 のCPUメモリ上の検査時間のみ。GPUからの読み戻し、描画、実ゲームでの遅延は未計測。',19,gray)
    im.save(dest/'hud-sequence.png')


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--exe',type=Path,default=BUILD/'hud_probe.exe')
    exe=parser.parse_args().exe.resolve()
    frames=collect(exe)
    stats=summarize(frames)
    dest=BUILD/datetime.now().strftime('%Y%m%d-%H%M%S-%f')
    dest.mkdir(parents=True)
    (dest/'sequence.json').write_text(json.dumps(dict(stats=stats,frames=frames),indent=2),encoding='utf-8')
    sheet(frames,stats,dest)
    print('PASS 144 pairs',stats,dest)


if __name__=='__main__':
    main()
