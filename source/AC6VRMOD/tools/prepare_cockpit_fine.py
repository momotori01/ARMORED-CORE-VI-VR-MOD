"""操縦席の素材の絵を、縮めずに（4096 のまま）1 つのファイルにまとめる。

  cabin_sharp_test --draw <札の絵>
  py -I -B tools/prepare_cockpit_fine.py <texconv.exe> <札の絵> [出力]

出力（既定 offline/addons/cockpit-fine.ac6surf、約 78 MB）は、買った素材から作る。元の絵を詰め替えるだけで、AI の拡大は使わない。
足すのは、自分で描いた札 11 枚と座席の布の粒（src/worn_draw.hpp）だけ。どの面も使っていない空いた所に置く。古い札のまわりのにじみは、
隣の地の色で消す。src/worn_draw.hpp か src/worn_print.hpp を変えたら作り直す（違えば cabin_sharp_test が落ちる）。
中身は順に、きれいな色（BC7）、使い込んだ色（BC1）、凹凸（BC5）、陰・粗さ・金属（BC7）。混ぜ方は prepare_cockpit_surface.py と同じ。
無ければ、今までの 2048 の絵（cockpit.ac6mesh の中と cockpit.ac6surf）で描かれる。docs/cockpit_sharp.md
"""
from pathlib import Path
import io
import re
import struct
import subprocess
import sys
import tempfile
import zipfile

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
if not (ROOT/"参考").is_dir():
    ROOT = Path.cwd()
SIDE = 4096
WORN = .35      # prepare_cockpit_surface.py と同じ
BASE = "Textures/Cockpit/"
CLEAN = BASE+"Clean/VA_Scifi_Cockpit7_Body_Clean_"
DIRTY = BASE+"Dirty/VA_Scifi_Cockpit7_Body_Dirty_"
WEATHERED = BASE+"Weathered_Dirty/VA_Scifi_Cockpit7_Body_WeatheredDirty_"


def light(a):
    a = np.asarray(a, np.float32)/255
    return np.where(a <= .04045, a/12.92, ((a+.055)/1.055)**2.4)


def print_(a):
    a = np.clip(a, 0, 1)
    return np.where(a <= .0031308, a*12.92, 1.055*a**(1/2.4)-.055)*255


def tables():
    text = (Path(__file__).resolve().parents[1]/"src"/"worn_print.hpp").read_text("utf-8")

    def table(name):
        at = text.index("static const float"); at = text.index(name+"[11]={", at)
        body = text[at+len(name)+6:text.index("}", at)]
        return [[float(x) for x in m.split(",")] for m in re.findall(r"float[24]\(([^)]*)\)", body)] or \
               [float(x) for x in body.split(",")]
    return table("wornAt"), table("wornHand"), table("wornSize")


def without_halo(image):
    """古い札のまわり 2 点（2048 の絵の点）を、その外の地の色に置き換える。"""
    a = np.array(image)
    half = SIDE//2
    soft = light(a.reshape(half, 2, half, 2, 3)).mean((1, 3))   # 2048 の絵
    for (x, y, rx, ry), hand, (mx, my, hx, hy) in zip(*tables()):
        reach = int(np.hypot(abs(mx)+hx, abs(my)+hy)+4)
        l, t = int(2*(x-reach)), int(2*(y-reach))
        yy, xx = np.mgrid[max(t, 0):min(t+4*reach, SIDE), max(l, 0):min(l+4*reach, SIDE)]
        vx, vy = (xx+.5)/2-x, (yy+.5)/2-y
        dx, dy = -ry*hand, rx*hand
        px, py = vx*rx+vy*ry, vx*dx+vy*dy
        ox, oy = px-np.clip(px, mx-hx, mx+hx), py-np.clip(py, my-hy, my+hy)
        away = np.hypot(ox, oy)
        ring = (away > 0) & (away < 2)
        xx, yy, ox, oy, away = (i[ring] for i in (xx, yy, ox, oy, away))
        go = (2.6-away)/away                    # 札の縁から 2.6 点の所まで
        at = np.stack([(xx+.5)/2+(ox*rx+oy*dx)*go, (yy+.5)/2+(ox*ry+oy*dy)*go])-.5
        i = np.floor(at).astype(int); f = at-i
        beside = 0
        for sx in (0, 1):
            for sy in (0, 1):
                w = (f[0] if sx else 1-f[0])*(f[1] if sy else 1-f[1])
                beside = beside+w[:, None]*soft[np.clip(i[1]+sy, 0, half-1), np.clip(i[0]+sx, 0, half-1)]
        s = np.clip((2-away)/.6, 0, 1); s = (s*s*(3-2*s))[:, None]
        a[yy, xx] = np.rint(print_(light(a[yy, xx])*(1-s)+beside*s)).astype(np.uint8)
    return Image.fromarray(a)


def with_labels(image, drawn):
    """札と粒を空いた所へ。a は「下の絵が残る割合」で、ほかの所はどこも 1。"""
    a = np.dstack([np.array(image), np.full((SIDE, SIDE), 255, np.uint8)])
    data = drawn.read_bytes()
    if data[:8] != b"AC6WORN1":
        raise ValueError("Not from cabin_sharp_test --draw")
    count, = struct.unpack_from("<I", data, 8)
    at = 12
    for _ in range(count):
        x, y, w, h = struct.unpack_from("<4i", data, at)
        a[y:y+h, x:x+w] = np.frombuffer(data, np.uint8, 4*w*h, at+16).reshape(h, w, 4)
        at += 16+4*w*h
    if at != len(data):
        raise ValueError("Torn labels")
    return Image.fromarray(a, "RGBA")


def cook(texconv, drawn, output):
    with zipfile.ZipFile(ROOT/"参考"/"ScifiCockpit7_by_VattalusAssets.zip") as z, \
            tempfile.TemporaryDirectory(dir=ROOT/"build"/"tmp") as scratch:
        def read(name):
            image = Image.open(io.BytesIO(z.read(name+".png"))).convert("RGB")
            if image.size != (SIDE, SIDE):
                raise ValueError(name+": not 4096")
            return image

        def worn(kind):
            return Image.blend(read(DIRTY+kind), read(WEATHERED+kind), WORN)

        ao = read(BASE+"VA_Scifi_Cockpit7_Body_AO")
        surface = Image.merge("RGB", (ao.split()[0], worn("Roughness").split()[0], worn("Metallic").split()[0]))
        maps = (("clean", with_labels(without_halo(read(CLEAN+"Albedo")), drawn), "BC7_UNORM_SRGB", 99, ("-srgb", "-sepalpha")),
                ("albedo", without_halo(worn("Albedo")), "BC1_UNORM_SRGB", 72, ("-srgb",)),
                ("normal", worn("Normal"), "BC5_UNORM", 83, ()),
                ("surface", surface, "BC7_UNORM", 98, ()))
        temp = Path(scratch)/"surface.tmp"
        with temp.open("wb") as stream:
            stream.write(b"AC6SRF02")
            for name, image, kind, code, more in maps:
                path = Path(scratch)/(name+".png")
                image.save(path, compress_level=1)
                subprocess.run([str(texconv), "-nologo", "-m", "0", "-f", kind, *more, "-dx10", "-y",
                                "-o", scratch, str(path)], check=True, stdout=subprocess.DEVNULL)
                dds = path.with_suffix(".dds").read_bytes()
                if dds[:4] != b"DDS " or struct.unpack_from("<I", dds, 128)[0] != code:
                    raise ValueError("Expected "+kind)
                mips = struct.unpack_from("<I", dds, 28)[0]
                if mips != SIDE.bit_length():
                    raise ValueError("Incomplete mip chain")
                stream.write(struct.pack("<III", SIDE, mips, len(dds)-148))
                stream.write(dds[148:])
        output.write_bytes(temp.read_bytes())
    print("Local fine cockpit surface", output.stat().st_size, "bytes")


if __name__ == "__main__":
    cook(Path(sys.argv[1]).resolve(strict=True), Path(sys.argv[2]),
         Path(sys.argv[3]) if len(sys.argv) > 3 else ROOT/"offline"/"addons"/"cockpit-fine.ac6surf")
