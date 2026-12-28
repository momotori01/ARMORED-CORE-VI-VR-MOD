"""Render the synthetic HUD through the WARP test and archive its eye pair."""
import argparse
from pathlib import Path
import subprocess
import sys
import tempfile

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from archive_reviews import archive

CASES = ('marker', 'empty', 'late', 'overlap', 'reverse', 'edges', 'occluded',
         'swap', 'vanished', 'return', 'asymmetric', 'same-ray', 'new-atlas', 'cancelled')
BG = (16, 32, 120)
CYAN = (0, 255, 255)
WHITE = (255, 255, 255)
YELLOW = (255, 220, 0)
FLAT = ('unidentified', 'stereo', 'depth-lost', 'one-eye', 'conflict', 'restored')


def flat_review(folder, files, test):
    """The RGB archive shows transparent areas in black. WARP checks alpha too."""
    canvas = Image.new('RGB', (1140, 986), '#0b131d')
    pen = ImageDraw.Draw(canvas)
    title = ImageFont.truetype('meiryob.ttc', 24)
    header = ImageFont.truetype('meiryob.ttc', 18)
    small = ImageFont.truetype('meiryo.ttc', 16)
    pen.text((36, 22), '平面HUDと両眼の投影', font=title, fill='#e1eff6')
    pen.text((36, 66), '黄色の枠だけが転送対象。内側の水色と右隣の黄色は元のまま残す。黒は平面HUDの透明領域。',
             font=small, fill='#b9ccd8')
    for col, name in enumerate(('判定条件', '平面HUD', '左眼', '右眼')):
        pen.text((36+col*272, 112), name, font=header, fill='#77dccc')
    captions = [
        ('未特定', '元の表示を維持'),
        ('両眼で投影成立', '対象だけを平面から除外'),
        ('次のフレームで深度失効', '平面に復帰、両眼は空'),
        ('片眼だけ可視', '平面に維持、追加描画なし'),
        ('画素の所属が競合', '曖昧な領域は変更しない'),
        ('両眼の投影を再確立', '新しい入力で転送を再開'),
    ]
    before = Image.new('RGB', (512, 512))
    before.paste(YELLOW, (180, 228, 216, 260))
    before.paste(CYAN, (187, 235, 209, 253))
    before.paste(YELLOW, (218, 228, 235, 260))
    moved = before.copy()
    moved.paste((0, 0, 0), (180, 228, 216, 260))
    moved.paste(CYAN, (187, 235, 209, 253))

    def verify(case, channel, image):
        active = case in ('stereo', 'restored')
        if channel == 'hud':
            expected = moved if active else before
            if image.tobytes() != expected.tobytes():
                raise ValueError(f'{case} incorrect flat HUD')
        else:
            count = image.getcolors(32)
            if not count:
                raise ValueError(f'{case} unexpected marker colours')
            colors = {color: n for n, color in count}
            x = 315 if channel == 'L' else 299
            if active:
                if (not 35 <= colors.get(YELLOW, 0) <= 75 or CYAN in colors
                        or image.getpixel((x, 243)) != BG
                        or image.getpixel((x, 239)) != YELLOW):
                    raise ValueError(f'{case}-{channel} missing or doubled marker')
            elif colors != {BG: 512*512}:
                raise ValueError(f'{case}-{channel} stale projection')

    for row, case in enumerate(FLAT):
        y = 153+row*132
        pen.text((36, y+20), captions[row][0], font=header, fill='#e1eff6')
        pen.text((36, y+60), captions[row][1], font=small, fill='#b9ccd8')
        for col, channel in enumerate(('hud', 'L', 'R')):
            name = f'flat-{case}-{channel}'
            with Image.open(folder / (name+'.ppm')) as src:
                if src.size != (512, 512) or src.mode != 'RGB':
                    raise ValueError(f'Unexpected output {name}')
                verify(case, channel, src)
                files.append(folder / (name+'.png'))
                src.save(files[-1])
                x = 208 if channel == 'hud' else 307
                area = src.crop((x-42, 225, x+42, 263))
                canvas.paste(area.resize((252, 114), Image.Resampling.NEAREST), (308+col*272, y))
    if test:
        erased = moved.copy()
        erased.putpixel((195, 244), (0, 0, 0))
        for case, image in [('unidentified', moved), ('stereo', before),
                            ('stereo', erased), ('depth-lost', moved)]:
            try:
                verify(case, 'hud', image)
            except ValueError:
                continue
            raise AssertionError(f'missed erroneous flat transfer {case}')
        print('4 damaged HUD cases rejected')
    pen.text((36, 946), '独立した模擬HUDで検査。各列は対応する描画先を3倍に拡大。', font=small, fill='#77dccc')
    files.append(folder / 'marker-flat.png')
    canvas.save(files[-1])


def check(images):
    """Cross-check saved eyes against fixed scene geometry, without C++ metadata."""
    for eye, sign in zip('LR', (1, -1)):
        def get(case):
            return images[case, eye]

        def match(case, x, y, rgb):
            actual = get(case).getpixel((x, y))
            if any(abs(a-b) > 1 for a, b in zip(actual, rgb)):
                raise ValueError(f'{case}-{eye} ({x},{y}) got {actual}, expected {rgb}')

        for case in ('empty', 'late', 'vanished', 'cancelled'):
            if get(case).getextrema() != tuple((c, c) for c in BG):
                raise ValueError(f'{case}-{eye} retained an old marker')
        if get('overlap').tobytes() != get('reverse').tobytes():
            raise ValueError(f'{eye} depends on submission order')
        # The sight is at 1 m, the HP and distance label at 2 and 3 m.
        # A half-opacity red HP over the yellow label retains half its green.
        match('overlap', 256+8*sign, 256, CYAN)
        match('overlap', 256-3*sign, 257, YELLOW)
        match('overlap', 256-3*sign, 254, (255, 110, 0))
        match('overlap', 256-10*sign, 254, (136, 16, 60))
        match('same-ray', 256 if eye == 'L' else 244, 254, (196, 8, 30))
        sides = (14, 511) if eye == 'L' else (0, 497)
        for x in (*sides, 256+8*sign):
            match('edges', x, 0, WHITE)
            match('edges', x, 511, (0, 255, 0))
        for x in sides:
            match('edges', x, 256, (0, 255, 0))
        for case in ('occluded', 'swap'):
            visible = (case == 'occluded') == (eye == 'L')
            match(case, 218+8*sign, 226, (136, 16, 60) if visible else BG)
            match(case, 218+8*sign, 246, YELLOW if visible else BG)
            match(case, 297+8*sign, 276, BG if visible else WHITE)
            match(case, 256+8*sign, 256, BG if visible else CYAN)
        match('return', 302+4*sign, 282, (136, 16, 60))
        match('return', 218+8*sign, 226, BG)
        match('new-atlas', 256+8*sign, 190, YELLOW)
        match('new-atlas', 256+8*sign, 256, BG)
        for case, x0, y0 in [('marker', 256, 256), ('overlap', 256, 256),
                             ('asymmetric', 281.6 if eye == 'L' else 204.8,
                              204.8 if eye == 'L' else 281.6)]:
            rgb = get(case)
            pixels = rgb.load()
            points = [(x+.5, y+.5) for y in range(512) for x in range(512)
                      if pixels[x, y] == CYAN]
            if not points:
                raise ValueError(f'{case}-{eye} missing sight')
            x, y = (sum(axis)/len(points) for axis in zip(*points))
            if abs(x-x0-sign*8.192) > .51 or abs(y-y0) > .51:
                raise ValueError(f'{case}-{eye} sight drift at {x}, {y}')


def self_test(images):
    cases = [('late', 'L', 0, 0, WHITE), ('vanished', 'R', 511, 511, CYAN),
             ('edges', 'L', 511, 511, BG), ('reverse', 'R', 256, 256, BG),
             ('swap', 'L', 226, 246, YELLOW), ('return', 'R', 210, 226, WHITE),
             ('new-atlas', 'R', 248, 190, (136, 16, 60))]
    for case, eye, x, y, color in cases:
        changed = images[case, eye].copy()
        changed.putpixel((x, y), color)
        try:
            check({**images, (case, eye): changed})
        except ValueError:
            continue
        raise AssertionError(f'missed regression: {case}-{eye}')
    print(f'{len(cases)} damaged image cases rejected')


def comparison(images, output):
    canvas = Image.new('RGB', (1192, 1004), '#0b131d')
    pen = ImageDraw.Draw(canvas)
    fonts = {n: ImageFont.truetype('meiryob.ttc' if n >= 19 else 'meiryo.ttc', n)
             for n in (15, 16, 19, 25)}

    def label(x, y, text, size=16, color='#dce9f3'):
        pen.text((x, y), text, font=fonts[size], fill=color, anchor='lm')

    label(32, 38, '左右の重なりと消失の検査', 25)
    label(829, 38, 'AC6VR    /    D3D12 WARP    /    512 px', 16, '#77dccc')
    label(32, 81, '赤は敵HP、黄は距離、白は目的地、水色は照準。左右の実測画素を同じ倍率で拡大。', 16)
    panels = [
        ('overlap', '奥行きの異なる4種類', '遠い順に合成し、照準は最後。入力の逆順でも全画素が一致。', 256, 256, 6),
        ('same-ray', '左眼で重なる2つの敵HP', '左眼は同じ位置。右眼は距離に応じて約8画素ずれる。', 248, 254, 4),
        ('occluded', '片眼での遮蔽', '敵HPと距離は左眼だけ。照準と目的地は右眼だけ。', 256, 252, 2),
        ('swap', '次のフレームで遮蔽が反転', '表示する眼が入れ替わり、以前の位置には何も残らない。', 256, 252, 2),
        ('vanished', '消失直後', '1フレーム前の入力は破棄。両眼とも背景と一致。', 256, 252, 2),
        ('return', '同じIDで別の位置に再出現', '新しい位置の敵HPだけを表示。古い座標には描画しない。', 266, 255, 2),
    ]
    for i, (case, title, note, cx, cy, zoom) in enumerate(panels):
        x, y = 32+578*(i % 2), 133+277*(i//2)
        label(x, y, title, 19)
        for j, eye in enumerate('LR'):
            u = x+276*j
            label(u, y+35, ('左眼', '右眼')[j], 15, '#77dccc')
            a, b = 132//zoom, 72//zoom
            crop = images[case, eye].crop((cx-a, cy-b, cx+a, cy+b))
            canvas.paste(crop.resize((264, 144), Image.Resampling.NEAREST), (u, y+54))
        label(x, y+226, note, 15, '#adc3d4')
    pen.line((32, 944, 1150, 944), fill='#304153')
    label(32, 973, '合成用の模擬入力。遮蔽の判定と対象の位置は試験用に指定。', 16, '#77dccc')
    canvas.save(output)


def sheet(eyes, output):
    canvas = Image.new('RGB', (1120, 628), '#0b131d')
    ink = ImageDraw.Draw(canvas)

    def label(x, y, text, size=16, color='#dce9f3', bold=False):
        font = ImageFont.truetype('meiryob.ttc' if bold else 'meiryo.ttc', size)
        ink.text((x, y), text, font=font, fill=color, anchor='lm')

    label(36, 35, '敵HP・照準・目的地の左右合成', 25, bold=True)
    label(800, 35, 'AC6VR    /    D3D12   WARP', 17, '#77dccc', True)
    label(36, 76, '元HUDには検査用の色パターンを使用。上段は各眼の中央部分を等倍で表示。', 16, '#aec4d5')
    for i, eye in enumerate(eyes):
        x = 36 + 536*i
        label(x, 121, ('左眼', '右眼')[i], 17, bold=True)
        canvas.paste(eye.crop((0, 160, 512, 352)), (x, 143))
    details = [
        ('敵HP', 256, 190, '赤を半透明で合成'),
        ('照準', 256, 256, '左右で位置が変化'),
        ('目的地の遮蔽', 141, 320, '右眼だけ非表示'),
        ('右端の切り抜き', 484, 256, '左眼では緑の端だけ表示'),
    ]
    for k, (title, u, v, caption) in enumerate(details):
        x = 36 + 268*k
        label(x, 376, title, 17, bold=True)
        for e, eye in enumerate(eyes):
            pos = x + 126*e
            label(pos, 414, ('左', '右')[e], 14, '#adc3d4')
            part = eye.crop((u-28, v-20, u+28, v+20))
            canvas.paste(part.resize((112, 80), Image.Resampling.NEAREST), (pos, 432))
        label(x, 541, caption, 15)
    ink.line((36, 572, 1084, 572), fill='#304153')
    label(36, 600, '両眼の全画素を照合。続く2フレームは対象なし・古い入力ともに残像なし。', 16, '#77dccc')
    canvas.save(output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--exe', type=Path, default=ROOT / 'build/Release/marker_overlay_test.exe')
    parser.add_argument('--self-test', action='store_true')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='ac6-marker-preview-') as temp:
        folder = Path(temp)
        subprocess.run([args.exe, '--preview', folder], check=True, timeout=30)
        images = {}
        files = []
        for case in CASES:
            for eye in 'LR':
                name = f'{case}-{eye}'
                with Image.open(folder / (name + '.ppm')) as src:
                    if src.size != (512, 512) or src.mode != 'RGB':
                        raise ValueError(f'Unexpected eye texture {name}')
                    images[case, eye] = src.copy()
                files.append(folder / (name + '.png'))
                images[case, eye].save(files[-1])
        check(images)
        if args.self_test:
            self_test(images)
        chart = folder / 'marker-overlay.png'
        sheet([images['marker', e] for e in 'LR'], chart)
        detail = folder / 'marker-comparison.png'
        comparison(images, detail)
        flat_review(folder, files, args.self_test)
        archive([chart, detail, *files], 'HUD左右合成')


if __name__ == '__main__':
    main()
