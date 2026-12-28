"""Measure AC6 garage disparity against two independent camera renders.

No image data leaves the PC. Run with python -I tools/check_stereo.py offline/addons.
The centred region excludes much of the 2D menu. Test textured, unambiguous
patches only. A match is evidence for disparity, not correctness of fog or HUD.
"""
import sys
from pathlib import Path
import numpy as np


def load(path):
    header, dims, maximum, data = path.read_bytes().split(b'\n', 3)
    assert header == b'P6' and maximum == b'255'
    w, h = map(int, dims.split())
    return np.frombuffer(data, np.uint8).reshape(h, w, 3).mean(axis=2, dtype=np.float32)


def matches(l, r):
    h, w = l.shape
    assert l.shape == r.shape and min(w,h) >= 360
    values = {}
    for y in range(h // 6, 5*h // 6, 32):
        for x in range(w // 3, 2*w // 3, 32):
            a = l[y-16:y+16,x-16:x+16]
            if a.std() < 6:
                continue
            candidates = np.lib.stride_tricks.sliding_window_view(
                r[y-18:y+18,x-28:x+28], a.shape)
            ref = a-a.mean()
            b = candidates-candidates.mean(axis=(-1,-2),keepdims=True)
            score = (ref*b).sum(axis=(-1,-2)) / np.maximum(
                1e-6, np.sqrt(np.sum(ref*ref)*np.sum(b*b,axis=(-1,-2))))
            j,i = np.unravel_index(np.argmax(score), score.shape)
            if score[j,i] < .92 or i in (0,24):
                continue
            before,peak,after = score[j,i-1:i+2]
            dx = i-12+.5*(after-before)/max(1e-6, 2*peak-before-after)
            luminance = (a.mean()+1)/(candidates[j,i].mean()+1)
            values[x,y] = (dx,j-2,luminance)
    return values


def measure(folder, prefixes=('reference','pair-1','pair-90')):
    baseline = None
    for prefix in prefixes:
        l,r = (load(folder/(prefix+'-'+eye+'.ppm')) for eye in 'LR')
        result = matches(l,r)
        if not result:
            raise ValueError(prefix+' has no usable matches')
        dx,dy,gain = np.array(list(result.values())).T
        print('%s: patches=%d, horizontal px (p10/50/90) %s, vertical nonzero %.1f%%, '
              'median L/R %.3f, >10%% luma delta %.1f%%' %
              (prefix,len(dx),np.round(np.percentile(dx,[10,50,90]),2),
               100*np.mean(dy!=0),np.median(gain),100*np.mean(np.abs(gain-1)>.1)))
        if baseline is None:
            baseline = result
            continue
        common = [k for k in baseline.keys() & result.keys() if abs(baseline[k][0])>.75]
        if not common:
            raise ValueError('No static reference features with measurable disparity')
        err = np.array([abs(baseline[k][0]-result[k][0]) for k in common])
        print('  %d shared, median |dx-reference| %.3f px, within 1px %.1f%%' %
              (len(common),np.median(err),100*np.mean(err<1)))


if __name__=='__main__':
    folder=Path(sys.argv[1] if len(sys.argv)>1 else 'offline/addons')
    if '--motion' in sys.argv:
        measure(folder,('moving-reference','moving-pair'))
        measure(folder,('reference','pair-90'))
    else:
        measure(folder)
