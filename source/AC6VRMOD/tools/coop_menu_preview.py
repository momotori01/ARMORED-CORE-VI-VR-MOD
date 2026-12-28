"""Render the C++ menu fixture locally. No game assets, devices or desktop."""
from datetime import datetime
from functools import lru_cache
from pathlib import Path
import os

from PIL import Image, ImageDraw, ImageFont
import numpy as np

OUT = Path(__file__).resolve().parents[1] / 'build/menu-check'
W, H = 1280, 720
INK, MID, LOW, RULE, ACCENT = '#e0e7e8', '#a7b7ba', '#677578', '#394448', '#a8e7e7'
PILOTS = {101:'LARK', 102:'HARBORS-02', 103:'FINCH'}
GEAR = {501:'AC  /  FROST', 502:'AC  /  WREN', 601:'AC  /  CALDERA'}
MISSIONS = {1:('南岸倉庫確保','Secure the South Depot'), 2:('北岸の輸送路奪回','Escort the Old Train')}


def load():
    states = {}
    for line in (OUT / 'frames.tsv').read_text(encoding='utf-8').splitlines():
        kind, *v = line.split('\t')
        if kind == 'frame':
            name, lang, *values = v
            rows, seats = [], []
            states[name, lang] = (*map(int, values), rows, seats)
        elif kind == 'row':
            rows.append((v[0], *map(int, v[1:])))
        elif kind == 'seat':
            seats.append(tuple(map(int, v)))
        else:
            raise ValueError(kind)
    if len(states) != 16:
        raise ValueError('Expected eight frames in both languages')
    for (name, lang), (user, mission, gear, live, rows, seats) in states.items():
        if sum(row[2] for row in rows) != 1-live:
            raise ValueError('Unexpected focus in '+name)
        if user and not live:
            boxes = [r[-1] for r in rows if r[-1] != -1]
            expected = [] if seats[0][0] == user else [next(s[-1] for s in seats if s[0] == user)]
            if boxes != expected:
                raise ValueError('Checkbox differs from local seat in '+name)
    return states


@lru_cache(None)
def font(size, japanese, bold):
    face = (('YuGothB.ttc' if bold else 'YuGothM.ttc') if japanese else
            ('arialbd.ttf' if bold else 'arial.ttf'))
    return ImageFont.truetype(str(Path(os.environ['WINDIR'])/'Fonts'/face), size)


def background():
    # Original relief lines in the unused margins of the test canvas.
    y, x = np.mgrid[0:H, 0:W]
    z = np.hypot((x-950)*.86, (y-110)*1.35)
    depth = z + 34*np.sin(x/96+y/62) + 19*np.cos(y/39-x/81) + 4*np.sin(x/14+y/19)
    v = np.clip(1-z/800, 0, 1)
    val = 7 + v*13 + (depth % 16 < 1.1)*v*14 + (y%3 == 0)*1.3
    val += np.random.default_rng(1).normal(0, 1.1, (H, W))
    return Image.fromarray(np.stack([val*.83, val*1.12, val*1.24], axis=-1).clip(0,255).astype('uint8'))


def render(bg, name, lang, state):
    user, mission, gear, live, rows, seats = state
    im = bg.copy()
    draw = ImageDraw.Draw(im, 'RGBA')
    ja = lang == 'ja'
    def tr(j, e):
        return j if ja else e
    def label(x, y, s, size=18, color=INK, right=False, bold=False, width=None):
        f = font(size, not s.isascii(), bold)
        anchor = 'rm' if right else 'lm'
        x0,y0,x1,y1 = draw.textbbox((x,y), s, font=f, anchor=anchor)
        if min(x0,y0) < 0 or x1 >= W or y1 >= H or (width and x1-x0 > width):
            raise ValueError(f'{name} text overflow: {s}')
        draw.text((x,y),s,font=f,anchor=anchor,fill=color)
    def rule(x, y, end, color=RULE):
        draw.line((x,y,end,y),color)
    def check(x, y, on, color):
        draw.rectangle((x,y-9,x+18,y+9),outline=color)
        if on:
            draw.line([(x+3,y),(x+8,y+5),(x+16,y-6)],fill=color,width=3)
    def row(x,y,w,item,center=False):
        title, enabled, focus, checked = item
        if focus:
            draw.rectangle((x,y-21,x+w,y+21),'#b8d1d4')
            draw.rectangle((x-7,y-21,x-5,y+21),INK)
        else:
            draw.rectangle((x,y-21,x+w,y+21),(31,40,44,155))
        color = '#0c161a' if focus else INK if enabled else LOW
        if checked != -1:
            check(x+19,y,checked,color)
        left = x + (54 if checked != -1 else 19)
        if center:
            left = x+(w-font(20,not title.isascii(),bool(focus)).getlength(title))/2
        label(left,y,title,20,color,bold=bool(focus),width=w-60)

    main = name == '01-main'
    label(82,62,'MAIN MENU' if main else 'CO-OP',27,bold=True)
    label(1198,62,'OFFLINE   /   UI MOCK',14,MID,True)
    rule(80,87,1200,MID)
    rule(80,88,126,INK)
    if not user:
        if main:
            # Grey context rows are placeholders for the surrounding game UI.
            rows = [('CONTINUE',1,0,-1),('NEW GAME',1,0,-1),*rows,('SYSTEM',1,0,-1),('QUIT GAME',1,0,-1)]
        else:
            label(466,238,tr('招待専用','Invite only'),18,MID)
        for i,item in enumerate(rows):
            row(466,(246 if main else 290)+i*49,348,item,True)
        help_text = tr('協力プレイを開始します','Start co-op play.') if main else tr(
            '部隊を作成して Steam フレンドを招待します','Create a squad and invite Steam friends.')
    else:
        is_host = user == seats[0][0]
        label(104,158,'HOST' if is_host else 'GUEST',16,MID,bold=True)
        rule(104,180,438)
        for i,item in enumerate(rows):
            row(104,215+i*51,334,item)
        if live:
            label(104,219,tr('出撃中','Deployed'),24,ACCENT)
        rule(104,497,438)
        label(104,530,tr('自機','Your AC'),16,MID)
        label(438,530,GEAR[gear],18,INK,True)
        label(545,158,'MISSION',16,MID,bold=True)
        rule(545,180,1174)
        label(545,224,MISSIONS[mission][0 if ja else 1],30,INK,bold=True,width=620)
        label(545,316,'SQUAD',16,MID,bold=True)
        label(1174,316,f'{len(seats)}  /  4',16,MID,True)
        rule(545,338,1174,MID)
        for i,(pilot,equipped,ready) in enumerate(seats):
            y = 372+i*63
            color = ACCENT if pilot==user else INK
            label(545,y,f'0{i+1}',16,MID)
            label(596,y,PILOTS[pilot],19,color)
            if pilot==user:
                label(814,y,'YOU',13,ACCENT,bold=True)
            if i==0:
                label(1174,y,'HOST',16,MID,True)
            elif equipped:
                check(1094,y,ready,ACCENT if ready else MID)
                label(1174,y,'Ready',17,ACCENT if ready else MID,True)
            else:
                label(1174,y,'—',16,MID,True)
            rule(545,y+30,1174)
        help_text = {
            '03-mission':tr('出撃するミッションを選択します','Select a mission for the squad.'),
            '04-guest':tr('出撃の準備ができたらチェックしてください','Check Ready when prepared to sortie.'),
            '05-ready':tr('ホストの出撃操作を待っています','Waiting for the host to launch.'),
            '06-change':tr('ミッションが変更されました　再度チェックしてください','Mission changed. Check Ready again.'),
            '07-sortie':tr('全部隊員の準備が完了しました','All squad members are ready.'),
            '08-launch':tr('ミッションを開始します','Starting mission.')
        }[name]
    rule(80,629,1200,MID)
    label(82,664,help_text,18,INK,width=840)
    if not live:
        for x,button,caption in [(971,'A',tr('決定','Confirm')),(1110,'B',tr('戻る','Back'))]:
            draw.ellipse((x-11,652,x+11,674),outline=MID)
            label(x-5,663,button,14)
            label(x+21,664,caption,16,MID)
    return im


if __name__=='__main__':
    states = load()
    bg = background()
    folder = OUT / (datetime.now().strftime('%Y%m%d-%H%M%S')+'_coop_menu')
    folder.mkdir()
    sheet = Image.new('RGB',(W+8,H+8),'#242e31')
    for (name,lang),state in states.items():
        im = render(bg,name,lang,state)
        im.save(folder/f'{name}-{lang}.png')
        if lang=='ja' and name[:2] in ('01','04','05','07'):
            i = ('01','04','05','07').index(name[:2])
            sheet.paste(im.resize((W//2,H//2),Image.Resampling.LANCZOS),((i%2)*648,(i//2)*368))
    sheet.save(folder/'overview.png')
    print(folder)
