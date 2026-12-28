"""Offline motion probe across bilinear resampling phases. Uses tests/hud_probe.cpp."""
import argparse
from datetime import datetime
import json
from pathlib import Path
import subprocess
import runpy
from PIL import Image,ImageDraw,ImageFont

ROOT=Path(__file__).resolve().parents[1]
BUILD=ROOT/'build'/'hud-research'


def verify(exe,source):
    raw=Image.open(source).convert('RGBA').crop((0,107,1916,1187)).tobytes()
    rgba=subprocess.check_output([str(exe),'1916','1080','fixture'],input=raw)[:len(raw)]
    reticle=Image.frombytes('RGBA',(1916,1080),rgba).convert('RGB').crop((1252,462,1612,822))
    frames=[]
    def check(tile,wh,cx,cy,event):
        frame=Image.new('RGB',(1916,1080))
        frame.paste(tile,(cx-180,cy-180))
        raw=frame.resize(wh,Image.Resampling.BILINEAR).convert('RGBA').tobytes()
        data=subprocess.check_output([str(exe),*map(str,wh),'raw'],input=raw)
        bar,ap,*match=map(float,data.decode('ascii').split())
        error=max(abs(match[0]-cx),abs(match[1]-cy)) if match else None
        item=dict(size=wh,x=cx,y=cy,event=event,error=error)
        if bar!=-1 or ap!=-1 or (event=='normal')!=bool(match) or (error and error>1):
            raise AssertionError(item)
        frames.append(item)
    for wh in [(1280,720),(1366,768),(1600,900),(1916,1080),(1920,1080),(2560,1440),(3840,2160)]:
        for cx,cy in [(190,185),(1724,896),(875,300),(700,600),(951,610),(300,382),(800,765),(1581,256)]:
            check(reticle,wh,cx,cy,'normal')
        # With two missing or weak ticks the low-resolution exception must not engage.
        for light in (0,61):
            failed=reticle.copy()
            for offset in (146,166):
                failed.paste((light,)*3,(180+offset-8,175,180+offset+8,186))
            check(failed,wh,951,610,'missing' if light==0 else 'two_weak')
    return frames


def suite(exe,dest,grid):
    # Resolve siblings by their absolute paths so isolated Python mode works.
    still=runpy.run_path(str(ROOT/'tools'/'hud_probe.py'))
    motion=runpy.run_path(str(ROOT/'tools'/'hud_sequence.py'))
    hud,garage,cases=still['verify'](exe)
    frames=motion['collect'](exe)
    stats=motion['summarize'](frames)
    (dest/'results.json').write_text(json.dumps(cases,indent=2),encoding='utf-8')
    (dest/'sequence.json').write_text(json.dumps(dict(stats=stats,frames=frames),indent=2),encoding='utf-8')
    ref=cases['reference_jpg']
    x,y=ref['center']
    im=Image.new('RGB',(1440,900),'#0e151c')
    d=ImageDraw.Draw(im)
    ink,muted,aqua,amber='#eff5fa','#a6b8c8','#6ce0d0','#efbd80'
    def text(x,y,s,size=18,color=ink,bold=False):
        font=ImageFont.truetype('C:/Windows/Fonts/'+('meiryob.ttc' if bold else 'meiryo.ttc'),size)
        d.text((x,y),s,fill=color,font=font,anchor='lt')
    text(36,32,'自機APと照準の判別',34,ink,True)
    text(864,44,f'静止画 {len(cases)} 条件   /   連続 {len(frames)} ペア   /   拡縮 {len(grid)} 条件',20,aqua,True)
    text(36,87,'提供資料 UI.jpg から疑似分離したHUDで検証。実ゲームのガレージ記録は誤検出の確認に使用。',20,amber)
    for box in [(36,138,724,476),(742,138,1404,476),(36,494,1404,811)]:
        d.rectangle(box,fill='#16232e')
    text(59,166,'01   自機APの識別',22,ink,True)
    text(499,166,f"ゲージ  {ref['guarded']:.0%}",21,aqua,True)
    im.paste(hud.crop((117,843,491,910)).resize((638,114)),(60,211))
    text(60,350,'AP の文字、数字5枠、バー両端の目盛りと連続した白線を照合。',18,muted)
    text(60,393,'敵HP・REPAIR・SCANにラベルを替えた3条件をすべて除外。',18,muted)
    text(60,434,f'実録ガレージ {len(garage)} 枚で誤検出 0 件。空ゲージは判定を保留。',18,aqua)
    text(765,166,'02   FCS照準の位置',22,ink,True)
    text(1194,166,f'({x}, {y})',21,aqua,True)
    im.paste(hud.crop((x-183,y-36,x+183,y+158)),(765,220))
    d.ellipse((943,251,953,261),outline=aqua,width=2)
    for offset in (-166,-146,146,166):
        d.line((948+offset,239,948+offset,251),fill=aqua,width=2)
    text(1154,226,'4本の目盛りと左右の弧',17,muted)
    text(1154,269,'1280 × 720 〜 3840 × 2160',16,muted)
    text(1154,308,'8位置 × 7解像度',18,ink,True)
    text(1154,347,'全56件で誤差 1 px 以内',17,aqua)
    text(765,434,'目盛りが2本不鮮明な場合や、照準が複数ある場合は保留。',18,muted)
    text(59,518,'03   欠損・重複・画面切替を含む連続試験',22,ink,True)
    text(781,521,'最初の48ペア　　灰色は設定値、緑色は検出値',18,muted)
    for dy in (579,648,717):
        d.line((149,dy,766,dy),fill='#304553')
    for t,caption in [(579,'100%'),(648,'50%'),(717,'0%')]:
        text(62,t-7,caption,16,muted)
    for i,f in enumerate(frames[:48]):
        xx=151+13*i
        yy=717-round(f['truth']*1.38)
        d.ellipse((xx-4,yy-4,xx+4,yy+4),fill='#758498')
        if f['ap'] is not None:
            yy=717-round(f['ap']*1.38)
            if i and frames[i-1]['ap'] is not None:
                d.line((xx-13,717-round(frames[i-1]['ap']*1.38),xx,yy),fill=aqua,width=2)
            d.ellipse((xx-4,yy-4,xx+4,yy+4),fill=aqua)
    text(59,760,'ゲージの長さだけを変更。数字は資料のまま。',17,muted)
    text(815,576,f"両方を保留した {stats['withheld']} ペアで以前の値の残留 0 件",18,ink)
    text(815,620,f"通常入力に戻った {stats['restored']} 回、最初のペアから再検出",18,aqua)
    text(815,663,f"最大誤差   AP {stats['ap_error']:.2f} ポイント   照準 {stats['center_error']} px",18,muted)
    text(815,706,f"照準の最大横移動 {stats['jump']} px",18,muted)
    text(815,750,f"CPU 中央値 {stats['p50ms']:.2f} ms、95%点 {stats['p95ms']:.2f} ms",18,muted)
    text(36,847,'CPU上の判定時間のみ。実戦での分離結果、実AP、敵ID、距離は未確認。ゲームやVCには出力しない。',19,muted)
    im.save(dest/'hud-suite.png')
    print('PASS',len(cases),'static cases,',len(frames),'pairs',stats)


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--exe',type=Path,default=BUILD/'hud_probe.exe')
    parser.add_argument('--suite',action='store_true',help='Check stills and motion and save a single report')
    args=parser.parse_args()
    frames=verify(args.exe.resolve(),ROOT/'参考'/'UI.jpg')
    dest=BUILD/datetime.now().strftime('%Y%m%d-%H%M%S-%f')
    dest.mkdir(parents=True)
    (dest/'grid.json').write_text(json.dumps(frames,indent=2),encoding='utf-8')
    if args.suite:
        suite(args.exe.resolve(),dest,frames)
    print('PASS',len(frames),'cases, max coordinate error',max(f['error'] or 0 for f in frames),'px',dest)


if __name__=='__main__':
    main()
