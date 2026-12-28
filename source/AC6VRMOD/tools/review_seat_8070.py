"""Compare full-scale BD 8070 seat placements against one garage capture."""
from pathlib import Path
import argparse
import sys

import numpy as np
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from archive_reviews import archive
from review_cores import AA, ARM, BG, CAB, EYE, HEAD, MUTED, RULE, SEAT, TEXT, cockpit, font, monitor, shade
from review_garage_fit import clearance
from verify_registration import collect, confirmed, rows, fit


def compare(folder):
    if 8070 not in confirmed(folder).values():
        raise ValueError('No matched BD 8070 draw')
    data = rows(folder/'core-joints.txt', 19)
    joints, = data[data[:, 0] == 8070, 1:].reshape(-1, 6, 3)
    root, _, neck, head, left, right = joints
    original = fit(joints)[0]
    revised = fit(joints,8070)[0]
    bounds, bands, _ = collect([folder])[8070]
    spans = np.array([[-float(s[k]) for k in ('max_x', 'min_x', 'max_z', 'min_z')] for s in bands])
    lo = float(bounds['min_y'])
    step = (float(bounds['max_y'])-lo)/24
    if len(bands) != 24 or any(int(s['count']) <= 0 for s in bands) or not step > 0:
        raise ValueError('Incomplete body measurements')
    if np.allclose(original, revised):
        raise ValueError('No independent BD 8070 fit')
    width, height, scale = 1560, 1048, 110
    image = Image.new('RGB', (AA*width, AA*height), BG)
    draw = ImageDraw.Draw(image)
    common = font(18)
    strong = font(20, bold=True)
    small = font(16)
    code = font(21, mono=True, bold=True)

    def label(x, y, text, ink=MUTED, face=common):
        draw.text((x*AA, y*AA), text, font=face, fill=ink, anchor='lm')

    def line(x, y, u, v, ink=RULE, weight=1):
        draw.line([x*AA, y*AA, u*AA, v*AA], ink, AA*weight)

    label(30, 42, 'BD 8070', TEXT, font(38, mono=True, bold=True))
    label(326, 42, 'コクピットの取り付け位置', TEXT, font(25, bold=True))
    label(1100, 42, 'AC6VR   /   BD 8070   /   CAB03', MUTED, code)
    for x, ink, name in [(33,'#8faebf','外装の概算範囲'), (279,CAB,'モニター壁'), (498,SEAT,'座席'),
                         (646,'#78f6e8','操縦桿・ペダル'), (912,EYE,'視点'), (1060,HEAD,'頭部・首'),
                         (1258,ARM,'左右の腕の付け根')]:
        line(x, 97, x+22, 97, ink, 4)
        label(x+34, 97, name, ink)
    line(28, 134, width-28, 134)
    label(33, 163, '左側面　　機首 →', TEXT, strong)
    label(836, 163, '正面', TEXT, strong)
    label(1274, 163, '外装までの余裕', TEXT, strong)
    line(614, 163, 614+scale, 163, TEXT, 2)
    for x in (614, 614+scale):
        line(x, 157, x, 169, TEXT, 2)
    label(735, 163, '1 m', TEXT, code)
    interior = cockpit()
    screen = monitor()
    for idx, eye in enumerate((original, revised)):
        top = 190+idx*360
        line(28, top, width-28, top)
        line(809, top, 809, top+360)
        line(1258, top, 1258, top+360)
        for axis, origin_x, sign in ((2, 464, 1), (0, 1034, -1)):
            origin = np.array([origin_x, top+334])

            def project(points):
                return (origin+(points[..., [axis, 1]]-[0, lo])*[sign*scale, -scale])*AA

            # Retain the gaps and steps of the sampled height bands.
            for i, section in enumerate(spans):
                a, b = sorted(origin_x + sign*section[axis:axis+2]*scale)
                bottom = origin[1]-i*step*scale
                draw.rectangle([a*AA, (bottom-step*scale)*AA, b*AA, bottom*AA], '#213544')
                line(a, bottom, b, bottom, '#2d4557')
                for x in (a, b):
                    line(x, bottom-step*scale, x, bottom, '#7c9caf', 2)
            ids = [0, 4, 10, 16, 12, 6] if axis == 2 else [0, 1, 7, 13, 12, 6]
            outline = project(screen[ids]+eye).ravel().tolist()
            ImageDraw.Draw(image, 'RGBA').polygon(outline, (5, 21, 30, 202))
            for faces, ink in interior:
                shade(image, faces+eye, ink, project, lambda p: -sign*p[..., 2-axis])
            draw.polygon(outline, outline=CAB, width=2*AA)
            draw.line(project(np.array([head, neck])).ravel().tolist(), HEAD, 2*AA)
            for point, ink, size in ((eye,EYE,6), (neck,HEAD,4), (head,HEAD,5), (left,ARM,6), (right,ARM,6)):
                x, y = project(point)/AA
                draw.ellipse([(x-size)*AA, (y-size)*AA, (x+size)*AA, (y+size)*AA], ink, BG, AA)
            if axis == 0:
                for point, text, dx in ((right,'右腕',12), (left,'左腕',-48)):
                    x, y = project(point)/AA
                    label(x+dx, y, text, ARM, small)
        label(551, top+40, ('01   共通位置', '02   等倍の調整案')[idx], (MUTED, CAB)[idx], strong)
        label(1275, top+32, '＋ 内側　　− 外側', MUTED, small)
        print('eye', eye, 'neck', neck-eye, 'shoulders', left-eye, right-eye)
        for row, (title, points) in enumerate([('座席',interior[1][0].reshape(-1, 3)),
                                               ('操縦桿・ペダル',interior[2][0].reshape(-1, 3)),
                                               ('操作盤',interior[0][0].reshape(-1, 3)),
                                               ('モニター外周の頂点',screen)]):
            value = clearance(points, spans, lo, step, eye)
            label(1275, top+80+row*70, title)
            label(1275, top+108+row*70, f'{100*value:+.1f} cm', CAB if value >= 0 else '#ff977e', code)
            print(title, value)
    line(28, 910, width-28, 910)
    delta = (revised-original)*100
    label(33, 946, f'座席と操作系を一緒に後方へ { -delta[2]:.0f} cm、上へ {delta[1]:.0f} cm 移動。'
          f'  首は視点の {100*(neck[1]-revised[1]):.0f} cm 上、両肩の付け根は約 {100*(revised[2]-left[2]):.0f} cm 後ろ。', TEXT, strong)
    label(33, 985, '外装は高さを24分割した各帯の最大幅と奥行き。数値は各部の頂点と帯の端との最小余裕で、局所的な干渉や可動時の余裕は未確認。')
    label(33, 1018, '基準姿勢での比較。座席、操作盤、操縦桿、ペダルは原寸を維持。首と腕の付け根はゲーム内モデルの骨格から取得。', MUTED, small)
    output = ROOT/'build/lammergeier-comfort.png'
    image.resize((width, height), Image.Resampling.LANCZOS).save(output)
    return output


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    parser.add_argument('--archive', action='store_true')
    args = parser.parse_args()
    target = compare(args.folder)
    if args.archive:
        archive([target], 'BD 8070等倍配置')
