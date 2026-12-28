"""Makes the local picture file of the cockpit sparks from this PC's own AC6 installation.

Two sheets, all of it the game's. The first: s31400_a, the 8 steps of the flash of sparks on metal (effect f000201000),
and below it s20001_a, a puff of smoke. The second: s16001_a, the arcs the game uses for electrical damage. The game's
archives are only read.
The result is for this PC: never commit it and never put it into a package.

  python -I -B tools/cockpit_spark_sheets.py [out]      default: build/sparks-metal.ac6tex

Needs the packages cryptography, numpy and Pillow. Archive format: github.com/soulsmods/SoulsFormats (BHD5, BND4, DCX)."""
import base64
import ctypes as ct
import io
import os
import re
import struct
import sys

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GAME = os.path.join(ROOT, '..', 'Game')
SIDE, MIPS = 1024, 6


def der(b, i=0):
    n, i = b[i + 1], i + 2
    if n & 0x80:
        k = n & 0x7F
        n, i = int.from_bytes(b[i:i + k], 'big'), i + k
    return b[i:i + n], i + n


def index(number):
    """The plain index of Data<number>. Its public key is plain text in the game program."""
    raw = open(os.path.join(GAME, 'Data%d.bhd' % number), 'rb').read()
    exe = open(os.path.join(GAME, 'armoredcore6.exe'), 'rb').read()
    for m in re.finditer(rb'-----BEGIN RSA PUBLIC KEY-----(.*?)-----END RSA PUBLIC KEY-----', exe, re.S):
        body = der(base64.b64decode(b''.join(m.group(1).split())))[0]
        n, i = der(body)
        e = int.from_bytes(der(body, i)[0], 'big')
        size, n = len(n.lstrip(b'\0')), int.from_bytes(n, 'big')
        plain = lambda k: pow(int.from_bytes(raw[k:k + size], 'big'), e, n).to_bytes(size, 'big')[1:]
        if plain(0)[:4] == b'BHD5':
            return b''.join(plain(k) for k in range(0, len(raw), size))
    raise SystemExit('Data%d.bhd: no key fits' % number)


def game_file(number, path):
    from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
    want = 0
    for c in path.encode():
        want = (want * 0x85 + c) & 0xFFFFFFFFFFFFFFFF
    b = index(number)
    buckets, start = struct.unpack_from('<ii', b, 0x10)
    for k in range(buckets):
        n, at = struct.unpack_from('<ii', b, start + 8 * k)
        for j in range(n):
            name, padded, size, offset, _, aes = struct.unpack_from('<Qiiqqq', b, at + 40 * j)
            if name != want:
                continue
            with open(os.path.join(GAME, 'Data%d.bdt' % number), 'rb') as f:
                f.seek(offset)
                data = bytearray(f.read(padded))
            if aes:
                ranges, = struct.unpack_from('<i', b, aes + 16)
                for r in range(ranges):
                    lo, hi = struct.unpack_from('<qq', b, aes + 20 + 16 * r)
                    if -1 not in (lo, hi) and lo != hi:
                        d = Cipher(algorithms.AES(bytes(b[aes:aes + 16])), modes.ECB()).decryptor()
                        data[lo:hi] = d.update(bytes(data[lo:hi])) + d.finalize()
            return bytes(data[:size] if size > 0 else data)
    raise SystemExit('Data%d has no %s' % (number, path))


def unpack(data):
    assert data[:4] == b'DCX\0' and data[40:44] == b'KRAK', data[:4]
    size, packed = struct.unpack_from('>II', data, 28)
    out = ct.create_string_buffer(size + 256)
    f = ct.CDLL(os.path.abspath(os.path.join(GAME, 'oo2core_8_win64.dll'))).OodleLZ_Decompress
    f.argtypes = [ct.c_void_p, ct.c_ssize_t, ct.c_void_p, ct.c_ssize_t, ct.c_int, ct.c_int, ct.c_int, ct.c_void_p, ct.c_ssize_t,
                  ct.c_void_p, ct.c_void_p, ct.c_void_p, ct.c_ssize_t, ct.c_int]
    f.restype = ct.c_ssize_t
    assert f(data[76:76 + packed], packed, out, size, 1, 0, 0, None, 0, None, None, None, 0, 3) == size
    return out.raw[:size]


def picture(pack, name, to=(SIDE, SIDE)):
    """How bright one effect picture is, 0..1."""
    assert pack[:4] == b'BND4', pack[:4]
    n, = struct.unpack_from('<i', pack, 12)
    head, = struct.unpack_from('<q', pack, 0x20)
    want = ('\\' + name + '.tpf').encode('utf-16le')
    for i in range(n):
        size, _, at, _, text = struct.unpack_from('<qqiii', pack, 0x40 + i * head + 8)
        if want in pack[text:text + 400].split(b'\0\0\0')[0] + b'\0':
            dds = pack[at:at + size]
            dds = bytearray(dds[dds.index(b'DDS '):])
            if dds[84:88] == b'DX10':
                kind, = struct.unpack_from('<I', dds, 128)
                struct.pack_into('<I', dds, 128, {72: 71, 75: 74, 78: 77}.get(kind, kind))
            im = Image.open(io.BytesIO(bytes(dds))).convert('RGBA')
            if im.size != to:
                im = im.resize(to, Image.BICUBIC)
            a = np.asarray(im, dtype=np.float32) / 255
            return a[..., 3] * a[..., :3].max(-1)
    raise SystemExit('no picture ' + name)


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'build', 'sparks-metal.ac6tex')
    common = unpack(game_file(0, '/sfx/sfxbnd_commoneffects.ffxbnd.dcx'))
    data = b'AC6SPK02' + struct.pack('<III', SIDE, 2, MIPS)
    half = SIDE // 2
    flash = np.zeros((SIDE, SIDE), np.float32)
    # The picture is made for the eye; the light in it is its square.
    flash[:half] = picture(common, 's31400_a', (SIDE, half)) ** 2
    # A soft end before the edge of each cell: the halo must not show a rim.
    way = np.hypot(*(np.mgrid[:SIDE // 4, :SIDE // 4] / (SIDE / 8) - 1))
    flash[:half] = np.tile(np.clip((1 - way) / .45, 0, 1) ** 2, (2, 4)) * np.clip(flash[:half] - .004, 0, 1)
    flash[half:, :half] = picture(common, 's20001_a', (half, half))
    arcs = picture(common, 's16001_a')
    arcs = np.clip(arcs / np.percentile(arcs[arcs > .1], 98), 0, 1)
    for name, a, keep in (('flash', flash, 1.1), ('arcs', arcs, 1.35)):
        print(name, 'covered %.3f' % float((a > .1).mean()))
        for _ in range(MIPS):
            data += (a * 255 + .5).astype(np.uint8).tobytes()
            s = a.shape[0] // 2
            # Thin lines would fade away in a plain average.
            a = np.minimum(1, a.reshape(s, 2, s, 2).mean((1, 3)) * keep)
    with open(out, 'wb') as f:
        f.write(data)
    print(out, len(data))


if __name__ == '__main__':
    main()
