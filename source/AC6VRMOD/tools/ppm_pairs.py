"""Join <name>_L.ppm / <name>_R.ppm pairs side by side into <name>.png.

usage: python -I -B tools/ppm_pairs.py <ppm dir> <png dir>
Pure Python (zlib only). The PPM files are removed after a pair is written.
"""
import struct
import sys
import zlib
from pathlib import Path


def read_ppm(path):
    data = path.read_bytes()
    parts = data.split(b"\n", 3)
    if parts[0] != b"P6" or parts[2] != b"255":
        raise ValueError(f"not a binary 8-bit PPM: {path}")
    w, h = map(int, parts[1].split())
    pixels = parts[3]
    if len(pixels) != w * h * 3:
        raise ValueError(f"truncated PPM: {path}")
    return w, h, pixels


def write_png(path, w, h, rows):
    raw = b"".join(b"\x00" + r for r in rows)

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)

    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b"")
    path.write_bytes(png)


def main():
    src, dst = Path(sys.argv[1]), Path(sys.argv[2])
    dst.mkdir(parents=True, exist_ok=True)
    gap = 8
    for left in sorted(src.glob("*_L.ppm")):
        right = left.with_name(left.name[:-6] + "_R.ppm")
        w, h, lp = read_ppm(left)
        w2, h2, rp = read_ppm(right)
        if (w, h) != (w2, h2):
            raise ValueError(f"size mismatch: {left.name}")
        sep = b"\x10\x10\x10" * gap
        rows = [lp[y * w * 3:(y + 1) * w * 3] + sep + rp[y * w * 3:(y + 1) * w * 3] for y in range(h)]
        out = dst / (left.name[:-6] + ".png")
        write_png(out, 2 * w + gap, h, rows)
        left.unlink()
        right.unlink()
        print(out)


if __name__ == "__main__":
    main()
