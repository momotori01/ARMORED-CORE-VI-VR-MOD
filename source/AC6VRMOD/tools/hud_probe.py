"""Offline CPU regression and diagnostic sheet. Run after compiling tests/hud_probe.cpp."""
import argparse
from datetime import datetime
import json
from pathlib import Path
import subprocess
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / 'build' / 'hud-research'
CENTER = (1432, 642)


def probe(exe, image, fixture=False):
    command = [str(exe), *map(str, image.size), 'fixture' if fixture else 'raw']
    buf = image.convert('RGBA').tobytes()
    data = subprocess.check_output(command, input=buf)
    if fixture:
        image = Image.frombytes('RGBA', image.size, data[:len(buf)]).convert('RGB')
        data = data[len(buf):]
    bar, ap, *fcs = map(float, data.decode('ascii').split())
    return image, dict(bar=bar if bar >= 0 else None, guarded=ap if ap >= 0 else None,
                       center=list(map(int, fcs[:2])) or None, support=list(map(int, fcs[2:])))


def verify(exe):
    source = Image.open(ROOT / '参考' / 'UI.jpg').convert('RGB')
    if source.size != (1916, 1187):
        raise ValueError('Expected the supplied 1916 x 1187 reference')
    source = source.crop((0, 107, 1916, 1187))
    results = {}

    def check(name, image, fill=1., center=CENTER, fixture=False, baseline=False):
        output, result = probe(exe, image, fixture)
        results[name] = result
        value, point = result['guarded'], result['center']
        if (fill is None) != (value is None) or (fill is not None and abs(value-fill) > .01):
            raise AssertionError((name, result, fill))
        if (center is None) != (point is None) or (center and max(abs(a-b) for a,b in zip(center, point)) > 1):
            raise AssertionError((name, result, center))
        if baseline and result['bar'] != 1.:
            raise AssertionError((name, 'expected a matching bar before the label guard', result))
        return output

    hud = check('reference_jpg', source, fixture=True)
    dds = ROOT / 'build' / 'UI.dds'
    if dds.exists():
        check('same_reference_dds', Image.open(dds).crop((0, 107, 1916, 1187)), fixture=True)
    for w,h in [(1280,720), (1920,1080), (2560,1440), (3840,2160)]:
        check(f'resample_{w}', hud.resize((w,h), Image.Resampling.BILINEAR))
    for fraction in [.12, .5, .75]:
        partial = hud.copy()
        partial.paste(0, (round(130+342*fraction), 892, 473, 900))
        check(f'partial_{fraction}', partial, fraction)
    for name, box in [('empty',(129,892,473,900)), ('broken',(229,892,246,900)),
                      ('end_missing',(124,891,129,901)), ('digit_missing',(338,849,371,882)),
                      ('AP_missing',(120,864,166,882))]:
        invalid = hud.copy()
        invalid.paste(0, box)
        check(name, invalid, None, baseline=name in ('digit_missing','AP_missing'))
    red = hud.copy()
    red.paste((190,50,40),(300,894,470,898))
    check('tinted', red, None)
    # Transplant the actual label and keep the genuine AP bar and five glyphs.
    # This adversarial case is harder than merely recognizing a different Y.
    for name, box in [('boss',(679,75,873,93)), ('repair',(123,926,242,943)), ('scan',(123,968,242,985))]:
        impostor = hud.copy()
        impostor.paste(0,(120,862,300,884))
        impostor.paste(hud.crop(box).resize((145,17)),(125,865))
        check(name+'_on_AP', impostor, None, baseline=True)
    for name, box in [('boss',(665,51,1251,98)), ('repair',(115,908,486,955)), ('scan',(115,957,486,1000))]:
        isolated = Image.new('RGB',hud.size)
        isolated.paste(hud.crop(box),box)
        check(name+'_alone', isolated, None, None)
    for name, box in [('left_missing',(1250,625,1420,796)), ('right_missing',(1440,625,1619,796)),
                      ('ticks_missing',(1250,635,1619,646)), ('arcs_missing',(1250,660,1619,800))]:
        invalid = hud.copy()
        invalid.paste(0,box)
        check(name, invalid, 1., None)
    target = hud.crop((1252,462,1612,822))
    moved = Image.new('RGB',hud.size)
    moved.paste(target,(320,150))
    check('translated',moved,None,(500,330))
    duplicate = hud.copy()
    duplicate.paste(target,(320,150))
    check('ambiguous',duplicate,1.,None)
    check('blank',Image.new('RGB',hud.size),None,None)
    check('flash',Image.new('RGB',hud.size,'white'),None,None)
    garage = []
    for name,path in [('garage_motion',ROOT/'build'/'garage-1440-motion'/'pair-90-panel.ppm'),
                      ('garage_offline',ROOT/'offline'/'addons'/'pair-90-panel.ppm')]:
        if path.is_file():
            capture = Image.open(path).convert('RGB')
            garage.append(check(name,capture,None,None))
    return hud, garage, results


def chart(hud, garage, results, dest):
    image = Image.new('RGB',(1440,900),'#0e151c')
    d = ImageDraw.Draw(image)
    ink, steel, cyan, warm = '#eff5fa','#a6b8c8','#6ce0d0','#efbd80'
    def label(x,y,s,size=20,color=ink,strong=False):
        font = ImageFont.truetype('C:/Windows/Fonts/'+('meiryob.ttc' if strong else 'meiryo.ttc'),size)
        d.text((x,y),s,fill=color,font=font,anchor='lt')
    def panel(x,y,w,h):
        d.rectangle((x,y,x+w-1,y+h-1),fill='#16232e')
    label(36,30,'自機APゲージと照準中心の判別',34,ink,True)
    label(885,39,'AC6VR   /   HUD   •   CPU   /   OFFLINE',21,steel,True)
    label(36,86,'提供資料 UI.jpg の下 1916 × 1080 画素を疑似分離した検証。実戦での分離結果は未確認。',20,warm)
    panel(36,136,766,454)
    label(58,159,'01   自機APの候補',24,ink,True)
    label(560,162,f"ゲージ  {results['reference_jpg']['guarded']:.0%}",21,cyan,True)
    image.paste(hud.crop((117,843,491,910)).resize((710,127)),(64,209))
    for a,b,c,e in [(123,863,165,883),(299,849,483,883),(122,887,480,905)]:
        d.rectangle((64+round((a-117)*1.9),209+round((b-843)*1.9),
                     64+round((c-117)*1.9),209+round((e-843)*1.9)),outline=cyan,width=2)
    label(60,357,'AP の字形・数字 5 枠・両端の目盛りと連続した白いバーを照合。',18,steel)
    label(60,401,'似たバーを除外',21,ink,True)
    image.paste(hud.crop((665,51,1251,98)).resize((434,35)),(60,452))
    image.paste(hud.crop((115,914,486,1006)).resize((242,60)),(522,440))
    label(60,524,'敵HP・REPAIR・SCAN のラベルを自機APの位置に置いた場合も',17,steel)
    label(60,550,'ゲージ単独では 3 件とも通過。ラベル照合を加えると全件を除外。',17,steel)
    panel(822,136,582,454)
    label(845,159,'02   FCS照準の中心',24,ink,True)
    result = results['reference_jpg']
    x,y = result['center']
    label(1216,164,f'({x}, {y})',21,cyan,True)
    # Show only the measured center and sampling ticks, leaving the arcs visible.
    image.paste(hud.crop((x-197,y-94,x+197,y+156)).resize((536,340)),(845,203))
    cx,cy=845+268,203+round(94*340/250)
    for offset in [-166,-146,146,166]:
        xx=cx+round(offset*536/394)
        d.line((xx,cy-20,xx,cy-5),fill=cyan,width=2)
    d.ellipse((cx-6,cy-6,cx+6,cy+6),outline=cyan,width=2)
    d.line((cx-14,cy,cx+14,cy),fill=cyan,width=1)
    d.line((cx,cy-14,cx,cy+14),fill=cyan,width=1)
    a,b,c,e=result['support']
    label(845,553,f'弧の一致点（各13点）   左 内{a}・外{b}     右 内{c}・外{e}',17,steel)
    panel(36,610,1368,215)
    label(60,634,f'03   ガレージ実録 {len(garage)} 枚',23,ink,True)
    for i,frame in enumerate(garage[:2]):
        image.paste(frame.resize((218,123)),(60+i*232,680))
    label(556,641,'判定対象外の確認',22,ink,True)
    label(556,687,f'ガレージでの誤検出   0 / {len(garage)} 枚　　空ゲージは不明扱い',19,cyan)
    label(556,727,'照準の片側が消えた場合、候補が 2 個ある場合も判定を保留。',19,steel)
    label(556,765,'720p ～ 2160p の拡縮試験で、照準中心のずれは基準画像の 1 画素以内。',18,steel)
    label(36,850,f'全 {len(results)} 条件で期待値と一致。AP実数・撃墜・敵ID・奥行きの推定や、ゲーム・VCへの出力は行わない。',19,steel)
    image.save(dest/'hud-probe.png')


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--exe',type=Path,default=BUILD/'hud_probe.exe')
    args=p.parse_args()
    hud, garage, results = verify(args.exe.resolve())
    dest=BUILD/datetime.now().strftime('%Y%m%d-%H%M%S-%f')
    dest.mkdir(parents=True)
    (dest/'results.json').write_text(json.dumps(results,indent=2),encoding='utf-8')
    chart(hud,garage,results,dest)
    print(f'PASS {len(results)} cases. Garage negatives: {len(garage)}. {dest}')


if __name__=='__main__':
    main()
