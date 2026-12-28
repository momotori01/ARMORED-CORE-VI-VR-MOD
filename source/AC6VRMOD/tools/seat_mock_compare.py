"""Compare WARP readbacks with the independently calculated joint disparity."""
from pathlib import Path
import sys
import numpy as np


# How far the cover at the neck of this core (8070) leans ahead, and its radius with no head read. Written here once more on
# purpose: the test has to notice when core_cover.hpp or the shader turns it another way.
LEAN, RADIUS = 10., .24


def cover_middle(neck, side):
    """Where the middle of the tilted cover's picture is, in pixels from the picture of the joint, for the eye `side` metres to
    the right. The opaque shape alone (monitorSockets), its plane and this view, which looks at the joint: no shader, no cabin."""
    ahead = 1. if neck[2] >= 0 else -1.
    pitch, lean = np.arctan2(neck[1], abs(neck[2])), np.radians(LEAN)
    right = np.array([ahead, 0., 0.])
    up = np.array([0., np.cos(pitch), -ahead*np.sin(pitch)])
    forward = np.array([0., np.sin(pitch), ahead*np.cos(pitch)])
    focal, line = 480/np.tan(.73), np.arange(960)+.5-480
    x, y = np.meshgrid(line/focal, -line/focal)
    ray = forward+x[..., None]*right+y[..., None]*up
    normal, along = np.array([0., np.cos(lean), np.sin(lean)]), np.array([0., -np.sin(lean), np.cos(lean)])
    to = np.array([0., neck[1], neck[2]])-side*right
    on = ray*((to@normal)/(ray@normal))[..., None]-to
    # Its rim goes in steps: cells of 2 by 1 cm, every row to a length of its own.
    column, row = np.floor(on[..., 0]/.02), np.floor(on@along/.01)
    u, v = abs(column+.5)/8, abs(row+.5)/16
    rim = np.maximum(np.maximum(v, .88*u), .67*u+.68*v)-(RADIUS/.16-1)
    solid = rim <= 1.046+.115*((row+18)*.618034 % 1)
    row, column = np.nonzero(solid)
    joint = focal*(to@right)/(to@forward), -focal*(to@up)/(to@forward)
    return np.array([column.mean()+.5-480-joint[0], row.mean()+.5-480-joint[1]])


def compare(directory, log):
    header=b'P6\n960 960\n255\n'
    def read(n):
        data=(directory/f'seat-{n}.ppm').read_bytes()
        if not data.startswith(header):
            raise ValueError('unexpected WARP target')
        return np.frombuffer(data,dtype='u1',offset=len(header)).reshape(960,960,3)
    targets={}
    neck=None
    for line in log.read_text(encoding='utf-8-sig').splitlines():
        if line.startswith('target '):
            _,k,_,i,_,u,_,v=line.split()
            targets[int(k),int(i)]=float(u),float(v)
        if line.startswith('neck '):
            neck=np.array(line.split()[1:],float)
    if neck is None or abs(neck[0])>.01 or neck[1]<.3:
        raise ValueError('no place of the neck')
    middle=[cover_middle(neck,side) for side in (-.032,.032)]
    for k in range(4):
        centres=[]
        for i in range(2):
            on=read(4*k+i)
            off=read(4*k+i+2)
            y,x=np.nonzero((on!=off).any(axis=2))
            if not k:
                if len(x) or on.std()<4:
                    raise ValueError('front view blank or obstructed')
                continue
            # The cover under the head is .24 m wide since 41s (core_cover.hpp) and fills a quarter of this view.
            if not 7500<len(x)<(260000 if k==1 else 130000):
                raise ValueError('unexpected lining area')
            c=np.array([x.mean(), y.mean()])+.5
            # The middle of a tilted disc's picture moves with the square of its size: 4 px at .15 m and 10 px at
            # .24 m under the head, 5 px at .19 m and 16 px at .335 m at the arms. The disparity below is the strict check.
            # Under the head the cover lies as the neck of the core does since 42m, 10 degrees here: 29 px. That is worked out
            # above, and the picture has to be there: 1.4 px remain, the loose blocks outside the rim. Level it is 19 px away.
            if k==1:
                c=c-middle[i]
            if np.linalg.norm(c-targets[k,i])>(2.5 if k==1 else 19):
                raise ValueError(f'off-centre lining: {k} {i} {c-targets[k,i]}')
            centres.append(c)
        if k:
            shift=centres[0]-centres[1]
            expected=np.subtract(targets[k,0],targets[k,1])
            # The same tilt, seen by two eyes, and a strut of the cabin in front of the arm covers: .55 px measured at .335 m.
            if np.linalg.norm(shift-expected)>(.5 if k==1 else .8):
                raise ValueError('incorrect stereo disparity')
            print('target',k,'observed',shift,'expected',expected)


if __name__=='__main__':
    compare(Path(sys.argv[1]),Path(sys.argv[2]))
