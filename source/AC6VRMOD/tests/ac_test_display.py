"""Offline packet check. No game process, XR runtime or network access."""
import argparse
import json
import math
from pathlib import Path
from struct import Struct, pack, iter_unpack
import zlib

HEADER = Struct("<8s7I2q13f")


def unpack(raw):
    if len(raw) < HEADER.size:
        raise ValueError("incomplete header")
    magic, w, h, fmt, frame, serial, reads, writes, t, freq, *v = HEADER.unpack_from(raw)
    if magic != b"AC6DSP01" or fmt not in (24, 28, 29, 87, 91):
        raise ValueError("unsupported packet")
    size = 4*w*h
    if not (0 < w <= 3840 and 0 < h <= 2160 and len(raw) == HEADER.size+2*size):
        raise ValueError("missing or extra HUD bytes")
    if not (serial > 1 and t > 0 and freq > 0 and reads == writes == 1):
        raise ValueError("missing or ambiguous Present")
    if not all(map(math.isfinite, v)) or not .1 < v[-1] < 3.14:
        raise ValueError("invalid camera")
    r, u, f = v[:3], v[3:6], v[6:9]
    dot = lambda a,b: sum(x*y for x,y in zip(a,b))
    cross = [r[1]*u[2]-r[2]*u[1], r[2]*u[0]-r[0]*u[2], r[0]*u[1]-r[1]*u[0]]
    if (any(abs(dot(a,a)-1) >= .002 for a in (r,u,f)) or
            any(abs(dot(a,b)) >= .002 for a,b in ((r,u),(u,f),(r,f))) or dot(cross,f) <= .997):
        raise ValueError("invalid camera basis")
    meta = dict(width=w,height=h,dxgi_format=fmt,core_frame=frame,present=serial,
                present_callback_qpc=t,qpc_frequency=freq,reads=reads,writes=writes,
                camera=dict(right=r,up=u,forward=f,position=v[9:12],vertical_fov_rad=v[-1]),
                xr_predicted_display_time=None,scanout_time=None,hud_timestamp=None)
    return meta, raw[HEADER.size:HEADER.size+size], raw[HEADER.size+size:]


def rgb(data, fmt):
    if fmt == 24:
        return bytes((pixel >> shift) & 255 for pixel, in iter_unpack("<I",data) for shift in (2,12,22))
    out = bytearray(len(data)*3//4)
    order = (2,1,0) if fmt in (87,91) else (0,1,2)
    for dest, src in enumerate(order):
        out[dest::3] = data[src::4]
    return out


def png(w,h,data):
    def chunk(kind,payload):
        return pack(">I",len(payload))+kind+payload+pack(">I",zlib.crc32(kind+payload))
    rows = b"".join(b"\0"+data[i:i+3*w] for i in range(0,len(data),3*w))
    return (b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",pack(">2I5B",w,h,8,2,0,0,0))+
            chunk(b"IDAT",zlib.compress(rows))+chunk(b"IEND",b""))


def inspect(folder, self_test):
    file = folder/("empty.transport" if self_test else "display.ac6hud")
    if not file.is_file() or file.stat().st_size > HEADER.size+8*3840*2160:
        raise ValueError("no completed packet or oversize")
    raw = file.read_bytes()
    meta, black, white = unpack(raw)
    if self_test:
        if black != bytes(len(black)) or white != b"\xff"*len(white):
            raise ValueError("padded row / second plane mismatch")
        if meta["present"] != 3 or meta["core_frame"] != 3:
            raise ValueError("wrong Present paired")
        for broken in (raw[:-1],raw+b"x",raw[:36]+bytes(8)+raw[44:],
                       raw[:52]+bytes(12)+raw[64:],raw[:28]+bytes(4)+raw[32:]):
            try:
                unpack(broken)
            except ValueError:
                continue
            raise ValueError("bad packet accepted")
        print("PASS 2 full planes byte-exact, same Present, 5 malformed packet rejections")
        return
    w, h, fmt = meta["width"],meta["height"],meta["dxgi_format"]
    b, a = rgb(black,fmt),rgb(white,fmt)
    meta["empty_dual_clear"] = not any(b) and a.count(255)==len(a)
    meta["identical_planes"] = b==a
    out = folder/"display-check"
    out.mkdir(exist_ok=True)
    (out/"camera.json").write_text(json.dumps(meta,indent=2)+"\n",encoding="utf-8")
    for name, pixels in (("black",b),("white",a)):
        (out/(name+".png")).write_bytes(png(w,h,pixels))
    print(json.dumps(meta))
    if meta["empty_dual_clear"] or meta["identical_planes"]:
        raise ValueError("no evidence of a separated HUD; inspect the saved planes")


if __name__ == "__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--self-test",action="store_true")
    parser.add_argument("folder",type=Path)
    args=parser.parse_args()
    inspect(args.folder,args.self_test)
