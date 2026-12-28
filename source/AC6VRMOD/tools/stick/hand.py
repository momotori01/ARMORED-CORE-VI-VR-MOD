"""The glove as a hand with joints, and the stick as distances. Cabin millimetres, right hand, upright stick."""
import sys, os
import numpy as np
sys.path.insert(0, "tools")
import check_contact as cc

W = os.path.abspath(os.environ["AC6_STICK_WORK"])       # set by prepare_stick.py
OUT = np.array((0, .541, -.841)); UP = np.array((0, .841, .541))          # the face with the hat and the buttons
HINGE = np.array((697., 172.)); HAT = np.array((336.9, 710.4, 139.5))


def smooth(t): u = np.clip(t, 0, 1); return u * u * (3 - 2 * u)


def turn(v):
    """Rotation matrix of a rotation vector."""
    a = np.linalg.norm(v)
    if a < 1e-12: return np.eye(3)
    x, y, z = v / a; K = np.array(((0, -z, y), (z, 0, -x), (-y, x, 0))); return np.eye(3) + np.sin(a) * K + (1 - np.cos(a)) * K @ K


def spin(p, c, axis, ang):
    """Each point about c by its own angle around one axis."""
    d = p - c; co, s = np.cos(ang)[:, None], np.sin(ang)[:, None]; k = np.asarray(axis, float)
    return c + d * co + np.cross(k, d) * s + k * (d @ k)[:, None] * (1 - co)


class Field:
    O, N, S = np.array((300., 535., 80.)), (120, 230, 155), 1.
    def __init__(s, names=("body", "trigger", "hat", "A", "B", "paddle")):
        s.f = {n: np.fromfile(W + f"/work/sdf_{n}.bin", "<f4").reshape(s.N[2], s.N[1], s.N[0]) for n in names}
        s.hi = s.O + (np.array(s.N) - 1.001) * s.S
    def one(s, name, p):
        c = np.clip(p, s.O, s.hi); far = np.linalg.norm(p - c, axis=1); g = (c - s.O) / s.S; i = g.astype(int); f = g - i; F = s.f[name]
        x, y, z = i.T; u, v, w = f.T; r = 0
        for a in (0, 1):
            for b in (0, 1):
                for c_ in (0, 1): r = r + F[z + c_, y + b, x + a] * (u if a else 1 - u) * (v if b else 1 - v) * (w if c_ else 1 - w)
        return r + far
    def all(s, p, trigger=0, stick=(0, 0), click=False, a=0, b=0):
        """As the shader moves the parts: ask for the point where it was at rest."""
        d = {"body": s.one("body", p), "paddle": s.one("paddle", p)}
        q = p.copy(); q[:, 1:] = cc.bend(p[:, 1:], HINGE, -.20 * trigger); d["trigger"] = s.one("trigger", q)
        h = np.clip((p - HAT) @ OUT / 8.8, 0, 1)[:, None]; d["hat"] = s.one("hat", p - (np.array((3.2 * stick[0], 0, 0)) + UP * 3.2 * stick[1] - OUT * (1.2 if click else 0)) * h)
        d["A"] = s.one("A", p + OUT * 2 * a); d["B"] = s.one("B", p + OUT * 2 * b); return d


CHAIN = {  # joints of the open glove, base to tip
    "thumb": np.array(((393, 698, 66), (387, 705, 100), (376.5, 709, 128), (362, 714.5, 155)), float),
    "index": np.array(((418.9, 690, 128.7), (403.6, 690, 163.2), (387, 690, 182), (365, 690, 193)), float),
    "middle": np.array(((418.9, 663, 130), (407.4, 663, 166.4), (378, 663, 178), (352.4, 663, 173.5)), float),
    "ring": np.array(((414.4, 642, 122.3), (402.2, 642, 153.7), (371.5, 642, 161.3), (347.2, 642, 156.8)), float),
    "little": np.array(((411.2, 621, 105.6), (399.7, 621, 133.8), (376.6, 623, 139.5), (355.5, 627, 132.5)), float)}
NAMES = ("thumb", "index", "middle", "ring", "little")
FLEX = np.array((0, -1., 0))        # curls +z towards -x


class Glove:
    def __init__(s):
        o, c = cc.read("glove"); s.raw_open, s.raw_old = o, c
        u, first, inv = np.unique(np.round(o, 5), axis=0, return_index=True, return_inverse=True)
        s.inv = inv.ravel(); s.first = first; v = o[first]; s.tag = v[:, 8].astype(int); s.sleeve = v[:, 7] == 1
        s.rest = s.cabin(v[:, :3]); s.nor = v[:, 3:6][:, [2, 0, 1]] * (-1, -1, 1); s.tri = s.inv.reshape(-1, 3)
        s.weights()
    @staticmethod
    def cabin(p): return np.array((385., 661, 121)) + (p[:, [2, 0, 1]] - (57, 97, 343)) * (-.64, -.64, .64)
    @staticmethod
    def glove(q): r = (q - (385., 661, 121)) / (-.64, -.64, .64) + (57, 97, 343); return r[:, [1, 2, 0]]
    def weights(s):
        path = W + "/work/weights.npz"
        x = cc.read  # noqa
        n = len(s.rest)
        if os.path.exists(path) and len(np.load(path)["w"]) == n: s.w = np.load(path)["w"]; return
        g = s.raw_open[s.first]; gx, gy, gz = g[:, 0], g[:, 1], g[:, 2]
        w = np.zeros((n, 6))                             # five digits, palm
        lower = s.tag == 10; t = np.interp(gx, (110, 142), (0, 2)) * 0
        z = s.rest[:, 2]; y = s.rest[:, 1]
        # digits by where they are beyond the webs; the rest by diffusion over the nearest neighbours
        seed = np.full(n, -1); seed[(s.tag == 8) & (z > 96)] = 0; seed[(s.tag == 9) & (gy > 392)] = 1
        dist = lower & ((gy + .6 * gx > 473) | ((gz > 53) & (gy > 340)))      # the front and the back panel of each finger
        e = np.stack((s.tri.ravel(), np.roll(s.tri, 1, 1).ravel()), 1); e = e[dist[e].all(1)]; par = np.arange(n)
        for _ in range(200):
            a, b = par[e].T
            if np.array_equal(a, b): break
            np.minimum.at(par, np.maximum(a, b), np.minimum(a, b)); par = par[par]
        ids, count = np.unique(par[dist], return_counts=True)
        for i in ids[count > 40]: m = (par == i) & dist; seed[m] = 2 + int(np.argmin(np.abs(s.rest[m, 1].mean() - np.array((663, 641, 623)))))
        seed[(z < 60) | s.sleeve] = 5; seed[(z < 84) & (s.tag != 8)] = 5; seed[(z < 100) & lower] = 5
        for k in range(5): w[seed == k, k] = 1
        w[seed == 5, 5] = 1; w[seed < 0, 5] = 1
        nb = np.empty((n, 9), int)
        for a in range(0, n, 1500):
            d = ((s.rest[a:a + 1500, None] - s.rest[None]) ** 2).sum(2) if n < 4000 else -2 * s.rest[a:a + 1500] @ s.rest.T + (s.rest ** 2).sum(1)
            nb[a:a + 1500] = np.argpartition(d, 9, axis=1)[:, :9]
        free = seed < 0
        other = (seed[nb] >= 0) & (seed[:, None] >= 0) & (seed[nb] != seed[:, None]) & (seed[nb] < 5) & (seed[:, None] < 5); nb = np.where(other, np.arange(n)[:, None], nb)
        for _ in range(140): w[free] = w[nb[free]].mean(1)
        for _ in range(8): w = .4 * w + .6 * w[nb].mean(1)
        s.w = w / w.sum(1, keepdims=True); np.savez(path, w=s.w)
    # parameters: name -> value; root turns about the middle of the palm
    KEYS = ["dx", "dy", "dz", "rx", "ry", "rz", "wf", "wd", "cup"] + [f"{d}{j}" for d in NAMES[1:] for j in ("a", "0", "1", "2")] + ["tx", "ty", "tz", "t1", "t2", "ty1"]
    def digit(s, p, name, ang, keep=None):
        """ang: rotation vectors at the three joints. The last joint first, so that the joints stay where they are drawn."""
        J = CHAIN[name]
        for k in (2, 1, 0):
            v = np.asarray(ang[k], float); a = np.linalg.norm(v)
            if a < 1e-9: continue
            ax = J[k + 1] - J[max(k - 1, 0)] if k else J[1] - J[0]; ax = ax / np.linalg.norm(ax); along = (p - J[k]) @ ax if k else (s.rest_view - J[k]) @ ax
            if k: along = (s.rest_view - J[k]) @ ax
            half = 12. if name != "thumb" else (11. if k else 15.)
            p = spin(p, J[k], v / a, a * smooth((along + half) / (2 * half)))
        return p
    def pose(s, q, sel=None, chains=NAMES):
        sel = slice(None) if sel is None else sel; rest = s.rest[sel]; s.rest_view = rest; w = s.w[sel]; out = rest * w[:, 5:6]
        for i, d in enumerate(NAMES):
            m = w[:, i] > 1e-4; s.rest_view = rest[m]; out[m] += w[m, i:i + 1] * s.digit(rest[m], d, s.angles(q, d))
        s.rest_view = rest
        c = q["cup"]                                     # the outer edge of the palm folds in
        a = c * smooth((652 - rest[:, 1]) / 40) * smooth((rest[:, 2] - 60) / 40); out = spin(out, np.array((416., 650, 110)), np.array((0, 0, 1.)), -a)
        c0 = np.array((400., 655, 115)); R = turn(np.array((q["rx"], q["ry"], q["rz"]))); out = c0 + (out - c0) @ R.T + (q["dx"], q["dy"], q["dz"])
        # the wrist: the forearm stays behind
        cw = c0 + (np.array((401., 661, 62)) - c0) @ R.T + (q["dx"], q["dy"], q["dz"]); b = smooth((78 - rest[:, 2]) / 44)
        for ax, a in ((np.array((0, 1., 0)), q["wf"]), (np.array((1., 0, 0)), q["wd"])): out = spin(out, cw, ax, a * b)
        return out
    @staticmethod
    def angles(q, d):
        if d == "thumb": return [np.array((q["tx"], q["ty"], q["tz"])), np.array((0, 0, 0.)) + q["t1"] * THUMB_FLEX + q["ty1"] * np.array((0, 0, 1.)), q["t2"] * THUMB_FLEX]
        J = CHAIN[d]; side = np.cross(J[1] - J[0], FLEX); side /= np.linalg.norm(side)
        return [q[d + "0"] * FLEX + q[d + "a"] * side, q[d + "1"] * FLEX, q[d + "2"] * FLEX]
    def normals(s, p, tri=None):
        tri = s.tri; f = np.cross(p[tri[:, 1]] - p[tri[:, 0]], p[tri[:, 2]] - p[tri[:, 0]]); n = np.zeros_like(p)
        for k in range(3): np.add.at(n, tri[:, k], f)
        return n


def flex_of_thumb():
    J = CHAIN["thumb"]; d = J[3] - J[1]; d = d / np.linalg.norm(d); v = np.cross(d, np.array((-.35, -.93, .1))); return v / np.linalg.norm(v)


THUMB_FLEX = flex_of_thumb()       # bends the pad side in: down and inwards
