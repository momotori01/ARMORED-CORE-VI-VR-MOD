"""Translate a sparse WARP fixture for a registration test, never a final game image."""
from pathlib import Path
import struct
import subprocess
import sys


def reroute(source, dest, dx, dy):
    w, h = 1920, 1080
    raw = bytearray((source/"transfer.bin").read_bytes())
    _, _, count = struct.unpack_from("<IqI", raw)
    plane = memoryview(raw)[16:16+w*h*8].cast("I")
    offset = 16+w*h*8
    record = struct.Struct("<4I")
    moves = []
    for n in range(count):
        i, rgba, white, kind = record.unpack_from(raw, offset+n*record.size)
        x, y = i%w + dx, i//w + dy
        if not (0 <= x < w and 0 <= y < h):
            raise ValueError("out of bounds")
        dest_idx = w*y+x
        moves.append((n,dest_idx,rgba,white,kind))
        plane[i],plane[i+w*h] = 0,0xffffffff
    for n,i,rgba,white,kind in moves:
        if plane[i] or plane[i+w*h] != 0xffffffff:
            raise ValueError("refusing to overwrite unrelated HUD")
        plane[i],plane[i+w*h] = rgba&0xffffff,white
        record.pack_into(raw,offset+n*record.size,i,rgba,white,kind)
    dest.mkdir(parents=True,exist_ok=True)
    (dest/"transfer.bin").write_bytes(raw)


def run(exe, source, out):
    for label,dx,dy in (("right",46,0),("left",-32,-5)):
        path = out/label
        reroute(source,path,dx,dy)
        for flags in ([],["--srgb"]):
            cmd=[str(exe.resolve()),str(path/"transfer.bin"),str(source/"seat.txt"),str(path/"warp"),*flags]
            child=subprocess.run(cmd,check=True,capture_output=True,text=True)
            text=child.stdout
            if text.count("unrelated=0")!=12 or text.count(" erased=0 ")!=4:
                raise ValueError("registration test incomplete")
            print(text.splitlines()[0],len(flags) and "sRGB" or "UNORM","12 cases passed")


if __name__=="__main__":
    run(*map(Path,sys.argv[1:]))
