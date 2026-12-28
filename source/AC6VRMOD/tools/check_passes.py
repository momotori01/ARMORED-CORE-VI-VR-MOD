"""Summarize stable AC6 garage samples from --passes. No game files needed."""
from collections import defaultdict
from pathlib import Path
import re
import sys

FRAME = re.compile(r'frame=(\d+) .*? fov=([\d.]+) stable=(\d+)')
PASS = re.compile(r'pass sample=(\d+) list=(\d+) target=(\w+) (\d+x\d+) draws=(\d+) (.+?)\.ppo\.pdb')
SHADOW = 'GXScreenSpaceCascadedShadow_PCF9'
MASK = 'GXRend_CompositeShadowMask'
FOG = 'GXVolumetricFog_SceneComposite'
UI = 'GXSimple_BlendUI_SDR2SDR_F'
BLUR = 'MotionBlur_WriteMotionBlurPS[Reconstruction][Bidir]'


def read(lines):
    samples = defaultdict(list)
    stable = set()
    for line in lines:
        m = FRAME.search(line)
        if m and int(m[3]) == 360 and abs(float(m[2]) - .48869) < .001:
            stable.add(int(m[1]) // 300 + 1)
        m = PASS.search(line)
        if m:
            samples[int(m[1])].append((m[6], m[3], m[4], int(m[5])))
        if 'pass list=' in line and 'truncated' in line:
            raise ValueError('Truncated list. Inspect log manually.')
    return [samples[key] for key in sorted(samples) if key in stable]


def measure(groups):
    complete = 0
    with_blur = 0
    targets = set()
    for rows in groups:
        pending = []
        for row in rows:
            if row[0] == SHADOW:
                pending = [row]
            elif pending:
                pending.append(row)
            if row[0] != UI or not pending:
                continue
            labels = [p[0] for p in pending if p[0] in (SHADOW, MASK, FOG, UI)]
            if labels != [SHADOW, MASK, FOG, UI]:
                raise ValueError('Unexpected draw order: '+str(labels))
            shadow, mask, fog, ui = (p for p in pending if p[0] in labels)
            if shadow[1] != mask[1] or len({shadow[1],fog[1],ui[1]}) != 3:
                raise ValueError('Unexpected render target aliasing')
            if any(p[1] == '0' or p[2] != ui[2] for p in (shadow,mask,fog,ui)):
                raise ValueError('Missing target or different target sizes')
            targets.add(ui[1])
            complete += 1
            with_blur += any(p[0] == BLUR for p in pending)
            pending = []
    if not complete:
        raise ValueError('No complete garage sequence found')
    print(f'stable samples={len(groups)}, ordered sequences={complete}, '
          f'blur={with_blur}, distinct UI targets={len(targets)}')


if __name__ == '__main__':
    path = Path(sys.argv[1] if len(sys.argv)>1 else 'offline/addons/AC6VR.log')
    measure(read(path.read_text(encoding='utf-8',errors='replace').splitlines()))
