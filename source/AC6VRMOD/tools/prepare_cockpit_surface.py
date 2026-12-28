"""操縦席の素材に入っている、使い込んだ色・凹凸・陰・粗さ・金属の絵を 1 つのファイルにまとめる。

  py -I -B tools/prepare_cockpit_surface.py <texconv.exe> [出力]

出力（既定 offline/addons/cockpit.ac6surf）は購入した素材から作る手元だけの物で、配布には入れない。
無ければ操縦席は今までの色の絵だけで描かれる。形（cockpit.ac6mesh）は変えない。
"""
from pathlib import Path
import io
import struct
import subprocess
import sys
import tempfile
import zipfile

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
if not (ROOT/"参考").is_dir():
    ROOT = Path.cwd()
SIDE = 2048
WORN = .35      # 「汚れ」に「使い込み」を混ぜる割合。どちらも同じ並びの絵で、文字の位置は変わらない
BASE = "Textures/Cockpit/"
DIRTY = BASE+"Dirty/VA_Scifi_Cockpit7_Body_Dirty_"
WEATHERED = BASE+"Weathered_Dirty/VA_Scifi_Cockpit7_Body_WeatheredDirty_"


def cook(texconv, output):
    with zipfile.ZipFile(ROOT/"参考"/"ScifiCockpit7_by_VattalusAssets.zip") as z, \
            tempfile.TemporaryDirectory(dir=ROOT/"build") as scratch:
        def read(name):
            image = Image.open(io.BytesIO(z.read(name+".png"))).convert("RGB")
            return image.resize((SIDE, SIDE), Image.LANCZOS)

        def worn(kind):
            return Image.blend(read(DIRTY+kind), read(WEATHERED+kind), WORN)

        ao = read(BASE+"VA_Scifi_Cockpit7_Body_AO")
        surface = Image.merge("RGB", (ao.split()[0], worn("Roughness").split()[0], worn("Metallic").split()[0]))
        maps = (("albedo", worn("Albedo"), "BC1_UNORM_SRGB", 72, ("-srgb",)),
                ("normal", worn("Normal"), "BC5_UNORM", 83, ()),
                ("surface", surface, "BC7_UNORM", 98, ("-bc", "q")))
        temp = Path(scratch)/"surface.tmp"
        with temp.open("wb") as stream:
            stream.write(b"AC6SRF01")
            for name, image, kind, code, more in maps:
                path = Path(scratch)/(name+".png")
                image.save(path, compress_level=1)
                subprocess.run([str(texconv), "-nologo", "-m", "0", "-f", kind, *more, "-dx10", "-nogpu", "-y",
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
    print("Local cockpit surface", output.stat().st_size, "bytes")


if __name__ == "__main__":
    cook(Path(sys.argv[1]).resolve(strict=True),
         Path(sys.argv[2]) if len(sys.argv) > 2 else ROOT/"offline"/"addons"/"cockpit.ac6surf")
