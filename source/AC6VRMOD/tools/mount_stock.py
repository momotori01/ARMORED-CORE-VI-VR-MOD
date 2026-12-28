"""Offline-only CAB03 placement and shield probes from stock garage extrema.

No bone transforms, shape reconstruction, or live tracking. A box of independent
X/Z extrema is an outer bound, not evidence that any particular joint is there.
"""
import argparse
import json
from pathlib import Path
import sys

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from review_stock_garage import collect
from review_garage_fit import proposal, controls, clearance
from review_cores import monitor
from fit_cores import ASSEMBLY, HOME

KEYS = ('eye', 'spine', 'neck', 'head', 'left', 'right')


def vec(a):
    return np.asarray(a, float).round(6).tolist()


def region(side, spans, bottom, step, valid):
    """Coordinates relative to the proposed seated eye, not world space."""
    # Probe the central rear half of the lid for the base of the neck.
    # Never bridge empty or one-sided bands, e.g. the 1400 aerial.
    roof = side == 0
    low, high = (.50, bottom[-1]+step) if roof else (.833-HOME[1], 1.579-HOME[1])
    mask = valid & (bottom+step > low) & (bottom < high)
    if roof:
        wall = monitor()
        lid = wall[wall[:, 1] == wall[:, 1].max()]
        rear = lid[:, 2].min()
        mask &= ((spans[:, 0] < 0) & (spans[:, 1] > 0) &
                 (spans[:, 2] < 0) & (spans[:, 3] > rear))
    else:
        mask &= side*spans[:, int(side > 0)] > .65
    idx = np.flatnonzero(mask)
    if not len(idx):
        raise ValueError('No measured band at shield height')
    if roof:
        # Last layer of the first uninterrupted central run. Upper fins
        # behind the seat or beyond a sampling gap are not a neck socket.
        run = np.split(idx, np.flatnonzero(np.diff(idx) != 1)+1)[0]
        idx = run[-1:]
    layers = spans[idx]
    y0, y1 = max(low, bottom[idx[0]]), min(high, bottom[idx[-1]]+step)
    xmin, xmax = layers[:, 0].min(), layers[:, 1].max()
    if roof:
        xmin, xmax = max(xmin, lid[:, 0].min()), min(xmax, lid[:, 0].max())
        x = 0.
    else:
        if side < 0:
            xmax = min(xmax, -.65)
        else:
            xmin = max(xmin, .65)
        x = np.median(layers[:, int(side > 0)])
    back, front = layers[:, 2].min(), layers[:, 3].max()
    if roof:
        back, front = max(back, rear), min(front, 0.)
        p = np.array([0., y0+(y1-y0)*.65, (back+front)*.5])
        return p, dict(min=vec([xmin, y0, back]), max=vec([xmax, y1, front]),
                       bands=idx.tolist(), central_run=run.tolist(), probe=vec(p),
                       method='upper continuous band over rear half of seat',
                       occlusion_verified=False)
    # A representative longitudinal midline suppresses isolated fins. Allow
    # half a sample band towards the front as a review margin. Also retain
    # the *full* extreme separately, since a midline cannot bound a socket.
    z = min(front, np.median(layers[:, 2:].mean(axis=1)) + step*.5)
    p = np.array([x, (y0+y1)*.5, z])
    # Follow CoreCover per side using the neutral eye. Positive angles
    # measure forward from the lateral axis on both sides of the seat.
    angle = np.degrees(np.arctan2(z, abs(x)))
    return p, dict(min=vec([xmin, y0, back]), max=vec([xmax, y1, front]),
                   bands=idx.tolist(), probe=vec(p), forward_m=round(float(z), 6),
                   forward_from_side_deg=round(float(angle), 4),
                   digital=bool(z >= .10 and z >= abs(x)*.05),
                   occlusion_verified=False)


def mount(model, record):
    b, sections, raw = record
    spans, lo, step, _, eye, margin = proposal(b, sections, controls())
    valid = raw[:, 0] > 0
    s = spans[valid]
    bottom = lo + np.arange(len(spans))*step - eye[1]
    relative = spans - eye[[0, 0, 2, 2]]
    out = dict(id=model, name=ASSEMBLY[model], source='stock_garage_extrema',
               measured_joints=False, live_tracking=False, axes='right up forward',
               coordinate_note='CoreFit points in bind space. Region boxes relative to eye. '
                               'Spine is the seat floor reference. No joint or interior surfaces measured.',
               shoulder_note='Eye-relative probes. Positive angles point forward from either side. '
                             'Digital if forward >= 0.10 m and forward >= 0.05 times lateral distance.',
               width=round(float(np.ptp(s[:, :2])), 6), height=round(24*step, 6),
               depth=round(float(np.ptp(s[:, 2:])), 6),
               margin=round(float(margin), 6),
               controls_margin=round(float(clearance(controls(), spans, lo, step, eye)), 6),
               band_step=round(step, 6), band_min_y=lo,
               bands=[vec(row) if ok else None for row, ok in zip(spans, valid)],
               band_columns=['min_x', 'max_x', 'min_z', 'max_z'],
               eye=vec(eye), spine=vec(eye-HOME), regions={})
    for key, side in [('neck', 0), ('left', -1), ('right', 1)]:
        p, box = region(side, relative, bottom, step, valid)
        out['regions'][key] = box
        out[key] = vec(eye+p)
        if key == 'neck':
            out['head'] = vec(eye + [0, box['max'][1], p[2]])
    return out


def row(m):
    # Mirror CoreFit::valid after decimal rounding. A valid probe is still
    # deliberately ineligible for the live tracker.
    eye, spine, neck, head, left, right = points = np.array([m[k] for k in KEYS])
    if not (m['id'] in ASSEMBLY and np.isfinite(points).all() and
            np.linalg.norm(points, axis=1).max() <= 20 and
            np.linalg.norm(points-eye, axis=1).max() <= 6 and abs(eye[0]) < .1 and
            neck[1] > eye[1]+.49 and head[1] > neck[1]-.05 and left[0] < -.65 and right[0] > .65):
        raise ValueError(f"Invalid offline probe for {m['id']}")
    return str(m['id']) + ' ' + ' '.join(f'{v:.6f}' for v in points.flat)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('folders', nargs='+', type=Path)
    args = ap.parse_args()
    records = collect(args.folders)
    if set(records) != set(ASSEMBLY):
        ap.error(f'Incomplete stock coverage, missing {sorted(set(ASSEMBLY)-set(records))}')
    models = [mount(i, records[i]) for i in sorted(ASSEMBLY)]
    lines = [row(m) for m in models]
    payload = json.dumps(models, indent=2, allow_nan=False)
    out = ROOT/'build'/'stock-mounts'
    out.parent.mkdir(exist_ok=True, parents=True)
    out.with_suffix('.json').write_text(payload+'\n', encoding='utf-8')
    out.with_suffix('.txt').write_text('\n'.join(lines)+'\n', encoding='ascii')
    print(len(lines), 'offline stock probes, no measured joints or tracking')
    print('Negative cabin margins:', [m['id'] for m in models if m['margin'] < 0])
    print('Minimum seat/control margin:', min(m['controls_margin'] for m in models))


if __name__ == '__main__':
    main()
