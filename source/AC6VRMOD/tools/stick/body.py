"""The hand of the pilot's body (PLT02) as the same kind of hand: joints, weights, but each corner rigid to its bones."""
import sys, os
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); sys.path.insert(0, "tools")
import hand
from hand import NAMES, FLEX, turn
import check_pilot as cp

M = np.array(((.72194, .69196, 0), (0, 0, 1), (.69196, -.72194, 0)))       # bind -> out, up, forward
WRIST = np.array((.586532, .065954, -.074236)); AT = np.array((385., 661, 121)); HELD = np.array((28., -17, -65))
PIV = dict(index=((.65071, .00444, -.03869), (.67889, -.02271, -.02883), (.69542, -.03864, -.02308)), middle=((.65514, .00054, -.06094), (.68497, -.03100, -.06022), (.70292, -.04985, -.05980)),
           ring=((.65059, .00153, -.08305), (.67555, -.02274, -.09070), (.69264, -.03951, -.09594)), little=((.64090, .00402, -.10555), (.65977, -.01346, -.11186), (.67452, -.02733, -.11679)),
           thumb=((.58969, .06241, -.04714), (.61298, .03434, -.01091), (.63051, .01298, .00974)))
ORDER = ("index", "middle", "ring", "little", "thumb")
def seat(p): return AT + HELD + (np.asarray(p) - WRIST) * 1000 @ M.T


class Body:
    def __init__(s):
        v = np.array(list(cp.read_mesh())); v = v[(v[:, 8].astype(int) == 17) & (v[:, 0] > 0)]; b = (v[:, 6].astype(int)[:, None] >> np.arange(0, 24, 6)) & 63; w3 = ((v[:, 7].astype(int)[:, None] >> np.arange(0, 24, 8)) & 255) / 255.
        w4 = np.column_stack((w3, 1 - w3.sum(1))); W16 = np.zeros((len(v), 17))
        for k in range(4): j = b[:, k]; m = j >= 28; np.add.at(W16, (np.where(m)[0], j[m] - 28), w4[m, k]); np.add.at(W16, (np.where(~m)[0], np.full((~m).sum(), 16)), w4[~m, k])
        face = (W16[:, :16].sum(1).reshape(-1, 3) > .5).all(1); keep = np.repeat(face, 3); v, W16 = v[keep], W16[keep]
        u, first, inv = np.unique(np.round(np.column_stack((v[:, :3], W16)), 5), axis=0, return_index=True, return_inverse=True); s.tri = inv.reshape(-1, 3); s.bind = v[first, :3]; s.W = W16[first] / np.maximum(1e-9, W16[first][:, :16].sum(1, keepdims=True)); s.W[:, 16] = 0
        # The faces are up to 9 mm wide: points in the middle of those at the tips of thumb and index count like corners.
        tip = s.W[:, [2, 3, 14, 15]].sum(1); f = s.tri[(tip[s.tri] > .5).all(1)]; B = np.array(((.5, .5, 0), (0, .5, .5), (.5, 0, .5), (1 / 3, 1 / 3, 1 / 3), (.6, .2, .2), (.2, .6, .2), (.2, .2, .6)))
        mid = lambda x: np.einsum("bk,fkx->fbx", B, x[f]).reshape(-1, x.shape[1]); at0 = len(first); s.corners = at0; first = np.concatenate((first, np.repeat(first[f[:, 0]], len(B)))); more, wm = mid(s.bind), mid(s.W); s.bind = np.concatenate((s.bind, more)); s.W = np.concatenate((s.W, wm / wm.sum(1, keepdims=True)))
        s.wrist = W16[first][:, 16] > .02; s.rest = seat(s.bind); n = np.zeros_like(s.rest); vn = v[first, 3:6] @ M.T; s.nor = vn / np.linalg.norm(vn, axis=1, keepdims=True); s.sleeve = np.zeros(len(s.rest), bool)
        s.w = np.zeros((len(s.rest), 6)); s.w[:, 5] = s.W[:, 0]
        for i, d in enumerate(NAMES): o = 1 + 3 * ORDER.index(d); s.w[:, i] = s.W[:, o:o + 3].sum(1)
        for i, d in enumerate(NAMES):
            J = seat(PIV[d]); o = 1 + 3 * ORDER.index(d); own = s.W[:, o + 2] > .8; ax = J[2] - J[1]; ax /= np.linalg.norm(ax); far = ((s.rest[own] - J[2]) @ ax).max(); hand.CHAIN[d] = np.vstack((J, J[2] + ax * (far - 8)))
        s.at = hand.CHAIN["thumb"][3]
    def matrices(s, q, extra=None):
        """Rotation and shift of the 16 bones, on the rest place. extra: finger -> (three more turns, a shift)."""
        c0 = np.array((400., 655, 115)); R = turn(np.array((q["rx"], q["ry"], q["rz"]))); t = c0 + np.array((q["dx"], q["dy"], q["dz"])) - R @ c0; out = [(R, t)] * 16
        for d in NAMES:
            o = 1 + 3 * ORDER.index(d); P, h = R, t; J = hand.CHAIN[d]; a = hand.Glove.angles(q, d); more = (extra or {}).get(d)
            for k in range(3):
                v = np.asarray(a[k], float) + (more[0][k] if more else 0); Q = P @ turn(v); g = P @ J[k] + h - Q @ J[k]
                if more and k == 0: g = g + R @ more[1]
                out[o + k] = (Q, g); P, h = Q, g
        return out
    def pose(s, q, sel=None, extra=None):
        sel = slice(None) if sel is None else sel; p, w = s.rest[sel], s.W[sel]; r = np.zeros_like(p)
        for j, (R, t) in enumerate(s.matrices(q, extra)):
            m = w[:, j] > 0
            r[m] += w[m, j:j + 1] * (p[m] @ R.T + t)
        return r
    normals = hand.Glove.normals

