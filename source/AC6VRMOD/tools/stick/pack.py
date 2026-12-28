"""The drawn shape, its pictures and the closed glove -> stick.ac6mesh."""
import sys, os, struct, subprocess, concurrent.futures as cf
import numpy as np
W, TEXCONV, OUT = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2]), sys.argv[3]
PART = {34: (13, 12), 35: (15, 14), 32: (99, 96), 31: (100, 97), 28: (101, 98)}   # right, left
d, b = np.load(W + "/work/shape.npz"), np.load(W + "/work/bake.npz")
p = d["pos"][d["tri"]] / 1000; n = b["nor"]; uv = b["uv"]
def stick(side):
    part = np.array([PART.get(int(k), (3, 1))[side] for k in d["piece"]], "f4"); v = np.zeros((len(p), 3, 9), "f4")
    m = np.array([-1 if side else 1, 1, 1], "f4"); v[..., :3] = p * m; v[..., 3:6] = n * m; v[..., 6:8] = uv; v[..., 8] = part[:, None]; v = v[:, [0, 2, 1]] if side else v
    return v.reshape(-1, 9)
both = np.concatenate((stick(0), stick(1)))
grip = W + "/work/grip.npz"; has = os.path.exists(grip)
held = np.load(grip)["held"].astype("<f4") if has else np.zeros((0, 9), "<f4"); const = np.load(grip)["const"].astype("<f4") if has else np.zeros(117, "<f4")   # always there
if len(const) != 117: raise ValueError("constants of the grip")
KINDS = (("paint", "BC7_UNORM_SRGB", 99, ("-srgb", "-bc", "q")), ("worn", "BC7_UNORM_SRGB", 99, ("-srgb", "-bc", "q")), ("relief", "BC5_UNORM", 83, ()), ("finish", "BC7_UNORM", 98, ("-bc", "q")))
def cook(a):
    name, kind, code, more = a; src = W + f"/work/{name}.png"; dds = W + f"/work/{name}.dds"
    if not os.path.exists(dds) or os.path.getmtime(dds) < os.path.getmtime(src):
        subprocess.run([TEXCONV, "-nologo", "-m", "0", "-f", kind, *more, "-dx10", "-nogpu", "-y", "-o", W + "/work", src], check=True, stdout=subprocess.DEVNULL)
    r = open(dds, "rb").read(); side = struct.unpack_from("<I", r, 12)[0]; mips = struct.unpack_from("<I", r, 28)[0]
    if r[:4] != b"DDS " or struct.unpack_from("<I", r, 128)[0] != code or mips != side.bit_length(): raise ValueError(name)
    return struct.pack("<III", side, mips, len(r) - 148) + r[148:]
with cf.ThreadPoolExecutor(2) as ex: pics = list(ex.map(cook, KINDS))
with open(OUT + ".tmp", "wb") as f:
    f.write(b"AC6STK01" + struct.pack("<II", len(both), len(held))); both.astype("<f4").tofile(f); held.tofile(f); const.tofile(f); [f.write(x) for x in pics]
os.replace(OUT + ".tmp", OUT); print(OUT, os.path.getsize(OUT), "bytes,", len(both) // 6, "triangles a stick,", len(held) // 3, "of the glove")
