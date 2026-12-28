"""The closed glove as it is stored, and how thumb and index move on it (the same sums as in the shader)."""
import sys, os, json, time
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hand, fit
from hand import OUT, UP, HAT, W, smooth

HALF = np.array((21., 13, 11, 12, 12, 12))
POSES = [("X+", dict(stick=(1, 0))), ("X-", dict(stick=(-1, 0))), ("Y+", dict(stick=(0, 1))), ("Y-", dict(stick=(0, -1))), ("C", dict(click=True)), ("CX", dict(stick=(.7, .7), click=True)), ("CY", dict(stick=(-.7, -.7), click=True)), ("0", {})]


def rot(p, v):
    """Rotation vectors, one a row."""
    a = np.linalg.norm(v, axis=1, keepdims=True); k = v / np.maximum(a, 1e-9); c, s = np.cos(a), np.sin(a)
    return p * c + np.cross(k, p) * s + k * (p * k).sum(1, keepdims=True) * (1 - c)


class Moves:
    """J, axis, half: three joints of the thumb, three of the index. turn: (5 thumb + 1 index, 3 joints, 3)."""
    def __init__(s, J, axis): s.J, s.axis, s.half = J, axis, HALF; s.turn = np.zeros((6, 3, 3)); s.shift = np.zeros((6, 3)); s.lift = np.zeros(3)
    def amounts(s, trigger=0, stick=(0, 0), click=False, a=0, b=0):
        on = 1 - min(1, a + b); return np.array((stick[0] * on, stick[1] * on, on if click else 0, a, b, trigger), float)
    def finger(s, l, which, turns, shift):
        q = l.copy()
        for j in (2, 1, 0):
            k = 3 * which + j; h = s.half[k]; q = s.J[k] + rot(q - s.J[k], smooth(((l - s.J[k]) @ s.axis[k] + h) / (2 * h))[:, None] * turns[j])
        k = 3 * which; h = s.half[k]; return q + smooth(((l - s.J[k]) @ s.axis[k] + h) / (2 * h))[:, None] * shift
    def __call__(s, l, share, **pose):
        m = s.amounts(**pose); out = l.copy()
        over = min(1, m[3] + m[4]); rise = 4 * over * (1 - over) * s.lift      # over the edge of the hat on the way
        for f, t, v in ((0, np.tensordot(m[:5], s.turn[:5], 1), m[:5] @ s.shift[:5] + rise), (1, m[5] * s.turn[5], m[5] * s.shift[5])):
            i = share[:, f] > 0
            if np.abs(t).max() + np.abs(v).max() > 0: out[i] += share[i, f:f + 1] * (s.finger(l[i], f, t, v) - l[i])
        return out


BARY = np.array([(a, b, 4 - a - b) for a in range(5) for b in range(5 - a) if max(a, b, 4 - a - b) < 4]) / 4.


def settle(g, F, p, moved=None, poses=({},), rounds=30, gap=.2):
    """Push what is still inside out of the stick, softly spread over the cloth around. In every pose, on the copy at rest."""
    n = len(p); e = np.concatenate([g.tri[:, [0, 1]], g.tri[:, [1, 2]], g.tri[:, [2, 0]]]); e = np.unique(np.concatenate((e, e[:, ::-1])), axis=0)
    deg = np.bincount(e[:, 0], minlength=n)[:, None].astype(float); p = p.copy(); cloth = ~g.sleeve
    def d(q, kw): D = F.all(q, **kw); return np.minimum.reduce([D[k] for k in D])
    for r in range(rounds):
        push = np.zeros_like(p); worst = np.full(n, 9.)
        for kw in poses:
            q = moved(p, **kw) if moved else p; whole = q; near = np.where(((q > (315, 545, 85)) & (q < (415, 760, 230))).all(1) & cloth)[0]; q = q[near]; v = d(q, kw); bad = v < gap; worst[near] = np.minimum(worst[near], v)
            # between the corners too: an edge of the stick may stand in the middle of a face
            full = np.full(n, 9.); full[near] = v; f = g.tri[(full[g.tri].min(1) < 4) & cloth[g.tri].all(1)]; pts = np.einsum("bk,fkx->fbx", BARY, whole[f]).reshape(-1, 3); w = d(pts, kw); low = w < gap
            if low.any():
                x = pts[low]; H = np.stack([(d(x + np.eye(3)[k] * .6, kw) - d(x - np.eye(3)[k] * .6, kw)) / 1.2 for k in range(3)], 1); H /= np.maximum(.3, np.linalg.norm(H, axis=1, keepdims=True)); H *= np.minimum(2, gap + .05 - w[low])[:, None]
                for c in range(3): i = f[np.where(low)[0] // len(BARY), c]; o = np.argsort(np.abs(H).sum(1)); far = np.zeros_like(p); far[i[o]] = H[o]; more = np.abs(far).sum(1) > np.abs(push).sum(1); push[more] = far[more]
                worst[f[np.where(low)[0] // len(BARY), 0]] = np.minimum(worst[f[np.where(low)[0] // len(BARY), 0]], w[low])
            if not bad.any(): continue
            G = np.stack([(d(q[bad] + np.eye(3)[k] * .6, kw) - d(q[bad] - np.eye(3)[k] * .6, kw)) / 1.2 for k in range(3)], 1); G /= np.maximum(.3, np.linalg.norm(G, axis=1, keepdims=True))
            G *= np.minimum(2, gap + .05 - v[bad])[:, None]; i = near[bad]; more = np.abs(G).sum(1) > np.abs(push[i]).sum(1); push[i[more]] = G[more]
        fixed = np.abs(push).sum(1, keepdims=True) > 0
        if not fixed.any(): break
        move = push.copy()
        for _ in range(4): a = np.zeros_like(p); np.add.at(a, e[:, 0], move[e[:, 1]]); move = np.where(fixed, push, .9 * a / np.maximum(1, deg))
        p += move
    print(f"  settled in {r} rounds, deepest {worst.min():.2f}"); return p


def soften(g, push, rounds=4):
    n = len(push); e = np.concatenate([g.tri[:, [0, 1]], g.tri[:, [1, 2]], g.tri[:, [2, 0]]]); e = np.unique(np.concatenate((e, e[:, ::-1])), axis=0); deg = np.bincount(e[:, 0], minlength=n)[:, None]; fixed = np.abs(push).sum(1, keepdims=True) > 0; move = push.copy()
    for _ in range(rounds): a = np.zeros_like(push); np.add.at(a, e[:, 0], move[e[:, 1]]); move = np.where(fixed, push, .9 * a / np.maximum(1, deg))
    return move


def exact(g, F, p, moved, share, rounds=25):
    """The last crossings of drawn triangles: with the stick in every pose of check_stick, and of neighbouring fingers."""
    from concurrent.futures import ThreadPoolExecutor
    from pathlib import Path
    import check_stick as cs, check_contact as cc
    c, _, _ = cs.stick_file(Path(W + "/out")); right = c[np.isin(c[:, 8], list(cs.RIGHT.values()))]; poses = cs.poses(); sticks = [cs.moved_stick(right.copy(), **kw) for kw in poses]
    cloth = np.where(~g.sleeve[g.tri].all(1))[0]; live = cloth[(share[g.tri[cloth]].max((1, 2)) > 0)]; tips = [np.where(t)[0] for t in cc.fingertip_faces(g.raw_open)]; pairs = [(j, j + 1) for j in range(4)] + [(0, 2)]
    def look(k):
        q = moved(p, share, **poses[k]); f = q[g.tri]; ids = live if k else cloth; hit = ids[np.unique(cs.touching(f[ids], sticks[k])[:, 0])]; out = []
        if len(hit):
            x = f[hit].mean(1); d = lambda y: np.minimum.reduce(list(F.all(y, **poses[k]).values())); G = np.stack([d(x + np.eye(3)[a] * .8) - d(x - np.eye(3)[a] * .8) for a in range(3)], 1); out.append((hit, G / np.maximum(1e-6, np.linalg.norm(G, axis=1, keepdims=True))))
        between = 0
        for a, b in pairs:
            X = cs.touching(f[tips[a]], f[tips[b]])
            if not len(X): continue
            between += 1; at = f[tips[a]][X[:, 0]].mean((0, 1)); near = [f[tips[z]].mean(1) for z in (a, b)]; mid = [m[np.linalg.norm(m - at, axis=1) < 9].mean(0) for m in near]; v = (mid[0] - mid[1]) / np.linalg.norm(mid[0] - mid[1])
            out += [(tips[a][np.unique(X[:, 0])], v), (tips[b][np.unique(X[:, 1])], -v)]
        return len(hit), between, out
    todo = list(range(len(poses)))
    with ThreadPoolExecutor(4) as pool:
        for r in range(rounds):
            res = list(pool.map(look, todo)); bad = [k for k, x in zip(todo, res) if x[2]]
            if not bad:
                if len(todo) == len(poses): break
                todo = list(range(len(poses))); continue
            push = np.zeros_like(p)
            for x in res:
                for f, v in x[2]:
                    for c in range(3): push[g.tri[f, c]] = v * .22
            p = p + soften(g, push); todo = bad
    print(f"  exact: {r} rounds, left {sum(x[0] for x in res)} faces, {sum(x[1] for x in res)} finger pairs"); return p


def relax(g, p, most=1.28, rounds=260):
    """Cloth does not stretch: pull corners together where an edge is much longer than on the open glove."""
    e = np.unique(np.sort(np.concatenate([g.tri[:, [0, 1]], g.tri[:, [1, 2]], g.tri[:, [2, 0]]]), 1), axis=0); a, b = e.T; L0 = np.linalg.norm(g.rest[a] - g.rest[b], axis=1); e = e[L0 > .25]; a, b = e.T; L0 = L0[L0 > .25]
    loose = np.where(g.sleeve, 0, np.where(g.w[:, :5].max(1) > .97, .15, 1.)); p = p.copy(); tot = np.maximum(1e-6, loose[a] + loose[b])
    for _ in range(rounds):
        d = p[b] - p[a]; L = np.linalg.norm(d, axis=1); over = np.maximum(0, L - most * L0); i = over > 0
        if not i.any(): break
        v = d[i] / L[i, None] * (over[i] / tot[i])[:, None]; move = np.zeros_like(p); n = np.zeros(len(p)); np.add.at(move, a[i], v * loose[a[i], None]); np.add.at(move, b[i], -v * loose[b[i], None]); np.add.at(n, a[i], 1); np.add.at(n, b[i], 1); p += 1.3 * move / np.maximum(1, n)[:, None]
    L = np.linalg.norm(p[b] - p[a], axis=1) / L0; print(f"  cloth: {int((L > 1.5).sum())} edges over 1.5, max {L[L0 > .64].max():.2f}, moved {np.linalg.norm(p - relax.start, axis=1).max():.1f} mm" if relax.start is not None else ""); return p
relax.start = None


def shares(g):
    t = np.round(g.w[:, 0] * 200) / 200; i = np.minimum(1, np.round(g.w[:, 1] * 256) / 256); t[t < .02] = 0; i[i < .02] = 0; return np.stack((t, i), 1)


def solve(fun, x, steps=14, h=.004, lam=.01):
    r = fun(x); e = r @ r
    for _ in range(steps):
        A = np.stack([(fun(x + h * np.eye(len(x))[j]) - r) / h for j in range(len(x))], 1); H, b = A.T @ A, A.T @ r; ok = False
        for _ in range(6):
            y = x - np.linalg.solve(H + lam * np.diag(np.diag(H)) + 1e-9 * np.eye(len(x)), b); q = fun(y); f = q @ q
            if f < e: ok, gain = True, e - f; x, r, e = y, q, f; lam = max(1e-4, lam * .4); break
            lam *= 4
        if not ok or gain < 1e-3 * e: break
    return x, e


def main():
    t0 = time.time(); g, F = hand.Glove(), hand.Field(); s = fit.Fit(g, F); q = json.load(open(W + "/work/neutral.json")); s.residuals(q, fit.goals()); J = s.J
    p = g.pose(q); relax.start = p
    for _ in range(3): p = settle(g, F, relax(g, p))
    share = shares(g); joints, axes, flex = [], [], []
    for d in ("thumb", "index"):
        for k in range(3):
            ax = J[d][k + 1] - J[d][max(0, k - 1)] if k else J[d][1] - J[d][0]; joints.append(J[d][k]); axes.append(ax / np.linalg.norm(ax))
    pose = Moves(np.array(joints), np.array(axes)); sel = s.sel; body = s.body
    pads = {}
    for d, k, i in s.pads:
        if k == 2: pads[d] = sel[i]
    # how the end joints bend: in the plane of thumb pad and bone
    R = lambda d: np.cross(J[d][3] - J[d][2], p[pads[d]].mean(0) - (J[d][2] + J[d][3]) / 2)
    fx = {d: R(d) / np.linalg.norm(R(d)) for d in pads}
    part = {"thumb": np.where(share[:, 0] > 0)[0], "index": np.where(share[:, 1] > 0)[0]}
    def turns(x): return np.array([x[:3], x[3] * F_ax, x[4] * F_ax])
    cost = lambda x, w: np.concatenate((x[:3] * w, x[3:5] * w * .7))
    def residual(which, kws, weight=1.):
        i = part[which]; l, sh = p[i], share[i]; at = np.isin(i, pads[which]); cen = p[pads[which]].mean(0); r = []; base = fit.goals()[which][0]
        for kw in kws:
            m = pose(l, sh, **kw); D = F.all(m, **kw); al = np.minimum.reduce([D[k] for k in D]); r.append(np.maximum(0, .32 - al) * 1.5 * weight)
            gl = fit.goals(**kw); goal, look = gl[which]; on = D[gl["on"][which]][at]; r.append(np.array([5. * (np.sort(on)[:6].mean() - .32)])); c = m[at].mean(0)
            keep = goal - base if gl["on"][which] != "A" and gl["on"][which] != "B" else goal - cen + (cen - base); dev = c - cen - keep; dev -= OUT * (dev @ OUT) * (which == "thumb") * .7; r.append(dev * (.45 if kw.get("a") or kw.get("b") else 1.6))
        return r
    # the cloth at the root of the thumb: no lumps
    e = np.unique(np.sort(np.concatenate([g.tri[:, [0, 1]], g.tri[:, [1, 2]], g.tri[:, [2, 0]]]), 1), axis=0); ti = part["thumb"]; to = -np.ones(len(p), int); to[ti] = np.arange(len(ti)); e = to[e[(to[e] >= 0).all(1)]]; L0 = np.linalg.norm(p[ti][e[:, 0]] - p[ti][e[:, 1]], axis=1)
    root = (np.linalg.norm(p[ti][e[:, 0]] - J["thumb"][0], axis=1) < 34) & (L0 > 1); e, L0 = e[root], L0[root]; print("  root edges", len(e))
    def lump(kw, e=e, L0=L0): m = pose(p[ti], share[ti], **kw); return (np.linalg.norm(m[e[:, 0]] - m[e[:, 1]], axis=1) / L0 - 1) * 60 / np.sqrt(len(e))
    F_ax = fx["thumb"]
    def linear(x): pose.turn[:3] = [turns(v) for v in x.reshape(3, 5)]; return np.concatenate(residual("thumb", [kw for _, kw in POSES]) + [cost(v, 1.5) for v in x.reshape(3, 5)])
    x, e = solve(linear, np.zeros(15), 10); linear(x); print(f"  hat {e:.2f}", x.reshape(3, 5).round(3).tolist())
    lean = [(0, 0), (1, 0), (-1, 0), (0, 1), (0, -1)]; pose.lift = OUT * 5.
    for k, name in ((3, "a"), (4, "b")):
        best = None; kws = [dict(stick=v, **{name: 1}) for v in lean]
        for start in ((0, 0, 0, 0, 0), (0, 0, .25, .3, .3), (0, 0, -.25, .3, .5), (.3, 0, .1, -.1, -.1), (.45, .1, 0, -.2, 0)):
            x = np.array(start + ((0, 0, 0) if k == 3 else (0, .6, .4)), float)
            def one(x, kws=kws[:1]): pose.turn[k] = turns(x[:5]); pose.shift[k] = x[5:] * 10; return np.concatenate(residual("thumb", kws) + [lump({name: 1}) * (1 if k == 3 else .25), cost(x[:5], .8), x[5:] * (2.2 if k == 3 else 4.5), 30 * np.maximum(0, -x[3:5] - .25), 8 * np.maximum(0, x[3:5] - .9)])
            x, e = solve(one, x, 14)
            if best is None or e < best[1]: best = (x, e)
        x, e = solve(lambda x: one(x, kws), best[0], 8); one(x); print(f"  {name} {e:.2f}", x.round(3).tolist())
    F_ax = fx["index"]
    def trig(x): pose.turn[5] = turns(x); return np.concatenate(residual("index", [dict(trigger=t) for t in (.25, .5, .75, 1)]) + [cost(x, 1.5)])
    x, e = solve(trig, np.zeros(5), 10); trig(x); print(f"  trigger {e:.2f}", x.round(3).tolist())
    circle = [(np.cos(a), np.sin(a)) for a in np.arange(8) * np.pi / 4]
    p = settle(g, F, p, lambda q, **kw: pose(q, share, **kw), [dict(stick=v, click=c, trigger=t) for v, t in zip([(0, 0)] + circle, np.arange(9) / 8) for c in (False, True)] + [{n: 1, "stick": v} for n in "ab" for v in [(0, 0)] + circle[::2]] + [{n: v} for n in "ab" for v in (.25, .5, .75)])
    p = exact(g, F, p, pose, share); relax(g, p, rounds=0)
    for name, kw in POSES + [("A", dict(a=1)), ("B", dict(b=1)), ("T.5", dict(trigger=.5)), ("T1", dict(trigger=1)), ("T1X", dict(trigger=1, stick=(1, 0)))] + [(f"{n}{v}", {n: v}) for n in "ab" for v in (.2, .5, .8)] + [("A Y+", dict(a=1, stick=(0, 1))), ("A X+", dict(a=1, stick=(1, 0))), ("B Y+", dict(b=1, stick=(0, 1))), ("AB", dict(a=.5, b=.5))]:
        m = pose(p, share, **kw); D = F.all(m, **kw); al = np.minimum.reduce([D[k] for k in D]); al[g.sleeve] = 9; gl = fit.goals(**kw)
        print("  ", name, "deepest", round(float(al.min()), 2), "thumb on", gl["on"]["thumb"], round(float(D[gl["on"]["thumb"]][pads["thumb"]].min()), 2), "index", round(float(D["trigger"][pads["index"]].min()), 2), "pad", m[pads["thumb"]].mean(0).round(1), "goal", gl["thumb"][0].round(1))
    np.savez(W + "/work/moves.npz", p=p, share=share, J=pose.J, axis=pose.axis, turn=pose.turn, shift=pose.shift, lift=pose.lift)
    # what is stored: the corners of glove.ac6mesh, metres from the contact for the joints
    n = g.normals(p); f = np.maximum(1e-9, np.linalg.norm(n, axis=1, keepdims=True)); n = n / f
    # each corner's own normal goes along with the turn of the cloth under it
    raw = g.raw_open; n0 = g.normals(g.rest); n0 = n0 / np.maximum(1e-9, np.linalg.norm(n0, axis=1, keepdims=True)); own = raw[:, 3:6][:, [2, 0, 1]] * (-1, -1, 1); a, b = n0[g.inv], n[g.inv]
    v = np.cross(a, b); c = np.maximum(-.95, (a * b).sum(1, keepdims=True)); own[~np.isfinite(own)] = 0; own = own * c + np.cross(v, own) + v * (v * own).sum(1, keepdims=True) / (1 + c); own /= np.maximum(1e-9, np.linalg.norm(own, axis=1, keepdims=True))
    lost = np.linalg.norm(own, axis=1) < .5; face = np.repeat(np.cross(p[g.tri[:, 1]] - p[g.tri[:, 0]], p[g.tri[:, 2]] - p[g.tri[:, 0]]), 3, axis=0); face[np.linalg.norm(face, axis=1) < 1e-9] = (0, 1, 0); own[lost] = (face / np.linalg.norm(face, axis=1, keepdims=True))[lost]
    out = raw.astype("<f4").copy(); out[:, :3] = hand.Glove.glove(p)[g.inv]; out[:, 3:6] = (own / (-1, -1, 1))[:, [1, 2, 0]]; out[:, 7] = (np.round(share[:, 0] * 200) + share[:, 1] * .9)[g.inv]
    at = np.array((385., 661, 121)); const = np.concatenate([np.concatenate(((pose.J - at) / 1000, pose.axis, HALF[:, None] / 1000), 1).ravel(), pose.turn.ravel(), pose.shift.ravel() / 1000, pose.lift / 1000]).astype("<f4")
    np.savez(W + "/work/grip.npz", held=out, const=const); print(len(const), "constants", f"{time.time()-t0:.1f}s")


if __name__ == "__main__": main()
