"""Motion-compensated triplets for the 180-frame AC6 garage yaw sequence.
Translation, animation and disocclusion remain. Residuals are diagnostic,
not proof of flicker. See Enshrouded vrmod/tools/check_replay_flicker.py.
"""
from pathlib import Path
import argparse
import json
import numpy as np

FOV = {"L": (-.959, .735, .769, -.925), "R": (-.742, .950, .759, -.933)}
YAW = .66 * np.sin(np.arange(180)*np.pi/90)


def luma(path):
    a, b, c, data = path.read_bytes().split(b"\n",3)
    if (a,b,c)!=(b"P6",b"320 180",b"255"):
        raise ValueError(f"unexpected capture format {path}")
    rgb = np.frombuffer(data,np.uint8).reshape(180,320,3)
    light = rgb @ np.array([.2126,.7152,.0722],np.float32)
    # One-pixel low pass before comparing interpolated image samples.
    x = np.pad(light,1,mode="edge")
    x = (x[:,:-2]+2*x[:,1:-1]+x[:,2:])*.25
    return (x[:-2]+2*x[1:-1]+x[2:])*.25


def measure(images, angles, fov):
    h,w = images.shape[1:]
    left,right,up,down = np.tan(np.array(fov,np.float32))
    y,x = np.indices((h,w),np.float32)
    rx = left+(x+.5)*(right-left)/w
    ry = up-(y+.5)*(up-down)/h

    def align(source,destination):
        diff = angles[destination]-angles[source]
        c,s = np.float32(np.cos(diff)),np.float32(np.sin(diff))
        depth = rx*s+c
        u = ((rx*c-s)/depth-left)*w/(right-left)-.5
        v = (up-ry/depth)*h/(up-down)-.5
        valid = (depth>0)&(u>=1)&(u<w-2)&(v>=1)&(v<h-2)
        i,j = np.clip(u,0,w-2).astype(np.int32),np.clip(v,0,h-2).astype(np.int32)
        fu,fv = u-i,v-j
        a = images[source]
        return ((a[j,i]*(1-fu)+a[j,i+1]*fu)*(1-fv)+
                (a[j+1,i]*(1-fu)+a[j+1,i+1]*fu)*fv),valid

    raw,warped,toggle = [],[],[]
    for i in range(1,len(images)-1):
        p,a = align(i-1,i)
        n,b = align(i+1,i)
        mask = a & b
        m = images[i]
        raw.append(float(np.abs(images[i-1]-m)[mask].mean()))
        warped.append(float(np.abs(p-m)[mask].mean()))
        changed = (np.abs(n-p)<12)&(np.minimum(abs(m-p),abs(m-n))>40)
        toggle.append(float(changed[mask].mean()*100))
    return dict(raw_mean=float(np.mean(raw)),aligned_mean=float(np.mean(warped)),
                median_pct=float(np.median(toggle)),p95_pct=float(np.percentile(toggle,95)),
                peak_pct=max(toggle),peak_frame=int(np.argmax(toggle))+1)


def self_test():
    y,x=np.indices((90,160),np.float32)
    angles=np.array([-.08,-.04,0,.04,.08])
    images=np.stack([125+75*np.sin(22*(np.arctan((x+.5)/80-1)-a)) for a in angles])
    fov=np.arctan([-1,1,1,-1])
    check=measure(images,angles,fov)
    assert check["aligned_mean"]<check["raw_mean"]*.1 and check["peak_pct"]==0,check
    images[2,20:60,50:100]+=90
    check=measure(images,angles,fov)
    assert check["peak_pct"]>10 and check["peak_frame"]==2,check
    print("yaw compensation OK")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder",nargs="?",type=Path)
    parser.add_argument("--self-test",action="store_true")
    args=parser.parse_args()
    if args.self_test:
        self_test()
    else:
        if not args.folder:
            parser.error("pass a burst folder")
        for eye,fov in FOV.items():
            data=np.stack([luma(args.folder/f"motion-{i:03d}-{eye}.ppm") for i in range(180)])
            print(eye,json.dumps(measure(data,YAW,fov)))
