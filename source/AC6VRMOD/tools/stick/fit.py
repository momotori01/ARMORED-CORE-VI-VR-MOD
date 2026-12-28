"""Joint angles of the glove around the stick (Gauss-Newton, numeric derivatives)."""
import sys, os, time, json
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hand
from hand import CHAIN, NAMES, FLEX, OUT, UP, HAT

RAD = {"thumb": (11., 10.5, 9.), "index": (10.5, 10., 9.), "middle": (9.6, 9.2, 8.4), "ring": (9.2, 8.8, 8.2), "little": (8.6, 8.2, 7.6)}


class Fit:
    def __init__(s, g, F, few=6, cuff=None):
        s.g, s.F = g, F; r, n, w = g.rest, g.nor / np.linalg.norm(g.nor, axis=1, keepdims=True), g.w.copy()
        real = np.arange(len(r)) < getattr(g, "corners", len(r)); w[~real] = 0        # points in the middle of faces only count for the moves
        rng = np.random.default_rng(3); body = ~g.sleeve & (r[:, 2] > 40) & real
        s.rings, s.pads = [], []
        for i, d in enumerate(NAMES):
            J = CHAIN[d]; f = hand.THUMB_FLEX if d == "thumb" else FLEX; m = w[:, i] > .7
            for k in range(4):
                ax = J[min(k + 1, 3)] - J[min(k, 2)]; ax = ax / np.linalg.norm(ax); al = (r - J[k]) @ ax
                near = np.linalg.norm(r - J[k], axis=1) < 17; q = np.where((m if k else w[:, i] + w[:, 5] > .7) & near & (np.abs(al + (7 if k == 3 else 0)) < 3.5))[0]; s.rings.append((d, k, q))
            for k in range(3):
                ax = J[k + 1] - J[k]; L = np.linalg.norm(ax); ax = ax / L; al = (r - J[k]) @ ax / L; pal = np.cross(f, ax)
                q = np.where(m & (al > .25) & (al < .8) & (n @ pal > .5))[0]; len(q) >= few and s.pads.append((d, k, q))
        s.palm = []
        for y0 in (625, 640, 655, 670):
            for z0 in (78, 92, 106, 120):
                q = np.where((w[:, 5] > .5) & (n[:, 0] < -.55) & (r[:, 1] >= y0) & (r[:, 1] < y0 + 15) & (r[:, 2] >= z0) & (r[:, 2] < z0 + 14) & ~g.sleeve)[0]
                if len(q) > few: s.palm.append((y0, z0, q))
        pick = rng.permutation(np.where((g.sleeve | (r[:, 2] > 40)) & real)[0] if few < 6 else np.where(body)[0])[:5200]; own = [q for *_, q in s.rings + s.pads + s.palm]; cuff = np.where(cuff)[0] if cuff is not None else np.where(g.sleeve & (np.abs(hand.Glove.glove(r)[:, 1] - 176) < .1))[0]; own.append(cuff); own.append(np.where(w[:, 2] > .5)[0])
        s.sel = np.unique(np.concatenate([pick] + own)); at = -np.ones(len(r), int); at[s.sel] = np.arange(len(s.sel)); s.body = body[s.sel]
        re = lambda L: [(*a, at[q]) for *a, q in L]
        s.rings, s.pads, s.palm, s.cuff = re(s.rings), re(s.pads), re(s.palm), at[cuff]; s.part = np.argmax(w[s.sel], 1)
        s.normals = n[s.sel]; s.rest_of = np.where((s.part != 1) & (w[s.sel, 1] < .02))[0]
    def joints(s, p): J = {}; [J.setdefault(d, []).append(p[q].mean(0)) for d, k, q in s.rings]; return {d: np.array(v) for d, v in J.items()}
    @staticmethod
    def seg(a, b, c, d):
        """Distance of two segments, sampled finely enough for fingers."""
        t = np.linspace(0, 1, 7)[:, None]; P, Q = a + (b - a) * t, c + (d - c) * t; return np.sqrt(((P[:, None] - Q[None]) ** 2).sum(2)).min()
    def pad_normal(s, p, q, d, k):
        """Which way a pad looks: from the bone out to the pad."""
        J = s.J[d]; c = p[q].mean(0); a = J[k]; ax = J[k + 1] - J[k]; ax = ax / np.linalg.norm(ax); v = c - a; v = v - ax * (v @ ax); return c, v / np.linalg.norm(v)
    def residuals(s, q, goal, only=None):
        p = s.g.pose(q, s.sel); s.p = p; J = s.J = s.joints(p); kw = goal["state"]; D = s.F.all(p, **kw); stat = np.minimum(D["body"], D["paddle"]); al = np.minimum.reduce([D[k] for k in D]); r = []
        for t in (.5, 1.):                              # the other fingers leave room for the trigger's whole way
            b = p[s.rest_of]; b[:, 1:] = hand.cc.bend(b[:, 1:], hand.HINGE, -.20 * t); al[s.rest_of] = np.minimum(al[s.rest_of], s.F.one("trigger", b) - .5)
        pen = np.maximum(0, goal.get("margin", .25) - al) * s.body; r.append(pen * goal.get("wpen", 1.6) / 1.0)
        for d, k, i in s.pads:
            if d in ("thumb", "index") and k == 2: continue
            if only and d not in only: continue
            w = {("index", 1): .25, ("index", 0): .35, ("thumb", 0): .3, ("thumb", 1): .0}.get((d, k), (.7, 1.3, 1.3)[k]); m = np.sort(al[i])[:max(4, len(i) // 5)].mean(); r.append(np.array([w * np.clip(m - .2, 0, 9)]))
        if not only:
            for y0, z0, i in s.palm: m = np.sort(al[i])[:max(4, len(i) // 5)].mean(); r.append(np.array([.55 * min(6, max(0, m - .2))]))
            r.append((p[s.cuff].mean(0) - goal["cuff"]) / 9.)
        for d in ("index", "thumb"):
            if only and d not in only: continue
            i = next(q for a, k, q in s.pads if a == d and k == 2); c, n = s.pad_normal(p, i, d, 2); t, look = goal[d]
            low = np.sort(D[goal["on"][d]][i])[:max(5, len(i) // 4)].mean(); r += [np.array([2.2 * (low - goal.get("touch", {}).get(d, .15))]), (c - t - look * 0) / goal.get("wat", 1.6), (n - look) * 5.5]
        for a, b in (("index", "middle"), ("middle", "ring"), ("ring", "little"), ("thumb", "index"), ("thumb", "middle")):
            if only and a not in only and b not in only: continue
            for i in range(3):
                for j in range(3):
                    if a != "thumb" and i == j == 0: continue
                    need = RAD[a][i] + RAD[b][j] - ((-1.4 if b == "little" else 0 if b == "ring" else .6) if a != "thumb" else 1.5); v = need - s.seg(J[a][i], J[a][i + 1], J[b][j], J[b][j + 1])
                    if a == "thumb" and i == 0: continue
                    r.append(np.array([1.4 * max(0, v)]))
        return np.concatenate(r)
    def solve(s, q, free, prior, goal, steps=24, only=None, say=True):
        keys = list(free); x = np.array([q[k] for k in keys]); x0 = np.array([prior[k][0] for k in keys]); sg = np.array([prior[k][1] for k in keys]); h = np.array([.25 if k in ("dx", "dy", "dz") else .006 for k in keys]); lam = .02
        def full(x):
            c = dict(q); c.update(zip(keys, x)); r = s.residuals(c, goal, only); ex = [(x - x0) / sg]
            for d in NAMES[1:]:                         # the last joint of a finger does not bend alone
                if only and d not in only: continue
                f1, f2 = c[d + "1"] + REST[d][1], c[d + "2"] + REST[d][2]; ex.append(np.array([(f2 - .62 * f1) / .16, max(0, -f2 + .03) / .03, max(0, -f1 + .1) / .03, max(0, f1 - 1.85) / .05, max(0, f2 - 1.35) / .05]))
            t1, t2 = c["t1"], c["t2"]; ex.append(np.array([max(0, -t2 - .35) / .05, max(0, t2 - .9) / .05, max(0, t1 - .8) / .05, max(0, -t1 - .35) / .05, max(0, -c["cup"]) / .02]))
            return np.concatenate([r] + ex)
        r = full(x); e = r @ r
        for it in range(steps):
            A = np.empty((len(r), len(x)))
            for j in range(len(x)): y = x.copy(); y[j] += h[j]; A[:, j] = (full(y) - r) / h[j]
            H, g = A.T @ A, A.T @ r; ok = False
            for _ in range(6):
                dx = -np.linalg.solve(H + lam * np.diag(np.diag(H)) + 1e-9 * np.eye(len(x)), g); y = x + dx; rr = full(y); ee = rr @ rr
                if ee < e: x, ok, gain, r, e = y, True, e - ee, rr, ee; lam = max(1e-4, lam * .4); break
                lam *= 4
            if not ok or gain < 1e-3 * e and it > 6: break
        q = dict(q); q.update(zip(keys, map(float, x)))
        if say: print(f"  {it+1} steps, {e:.1f}")
        return q, e


def rest_angles():
    R = {}
    for d in NAMES:
        J = CHAIN[d]; a = np.diff(J, axis=0); a /= np.linalg.norm(a, axis=1, keepdims=True); R[d] = [0] + [float(np.arccos(np.clip(a[k] @ a[k + 1], -1, 1))) for k in range(2)]
    return R


REST = rest_angles()
TRIG = np.array((362., 677.5, 187.3))
HATTOP = HAT + OUT * 7.4


def goals(trigger=0., stick=(0, 0), click=False, a=0., b=0.):
    t = TRIG.copy(); t[1:] = hand.cc.bend(t[None, 1:], hand.HINGE, .20 * trigger)[0]
    if a > .5: top = np.array((359.9, 711.1, 135.9)) + OUT * (2.6 - 2 * a); on = "A"
    elif b > .5: top = np.array((334.9, 732.8, 148.9)) + OUT * (2.6 - 2 * b); on = "B"
    else: top = HATTOP + (np.array((3.2 * stick[0], 0, 0)) + UP * 3.2 * stick[1] - OUT * (1.2 if click else 0)); on = "hat"
    look = np.array((-.25, .0, -.97)); return {"state": dict(trigger=trigger, stick=stick, click=click, a=a, b=b), "cuff": np.array((374., 647, 20)), "index": (t, look / np.linalg.norm(look)), "thumb": (top, -OUT), "on": {"index": "trigger", "thumb": on}}


def report(s, q, goal):
    s.residuals(q, goal); p = s.p; D = s.F.all(p, **goal["state"]); al = np.minimum.reduce([D[k] for k in D])
    bad = al * s.body
    print("  deepest", bad.min().round(2), "points deeper than 1 mm", int((bad < -1).sum()), "of", int(s.body.sum()), "by part", {n: float(bad[(s.part == i)].min().round(1)) for i, n in enumerate(NAMES + ("palm",))})
    print("  pads", {f"{d}{k}": float(np.sort(al[i])[:max(4, len(i) // 5)].mean().round(1)) for d, k, i in s.pads}); print("  palm", {f"{a}/{b}": float(np.sort(al[i])[:max(4, len(i) // 5)].mean().round(1)) for a, b, i in s.palm})
    print("  cuff", p[s.cuff].mean(0).round(1), "joints", {d: v.round(0).tolist() for d, v in s.J.items()})


START = dict.fromkeys(hand.Glove.KEYS, 0.); START.update(dx=-9., dy=-17., dz=6., cup=.05, wf=.45, thumb=0)
for d_ in NAMES[2:]: START.update({d_ + "0": .15, d_ + "1": .1, d_ + "2": .1})


def prior_of(q):
    P = {}
    for k in hand.Glove.KEYS:
        sg = {"dx": 20, "dy": 14, "dz": 20, "rx": .22, "ry": .25, "rz": .25, "wf": .35, "wd": .25, "cup": .15, "tx": .45, "ty": .45, "tz": .35, "t1": .45, "t2": .45, "ty1": .18}.get(k, .13 if k.endswith("a") else .5); P[k] = (q[k], sg)
    return P


if __name__ == "__main__":
    t = time.time(); g = hand.Glove(); F = hand.Field(); s = Fit(g, F); print(len(s.sel), "points", f"{time.time()-t:.1f}s"); q = dict(START); P = prior_of(START); goal = goals()
    print("start"); report(s, q, goal)
    for wp, mar in ((.25, 0.), (.8, .1), (1.8, .2)):
        goal["wpen"], goal["margin"] = wp, mar; q, e = s.solve(q, hand.Glove.KEYS, P, goal, 16)
    report(s, q, goal); print({k: round(v, 3) for k, v in q.items()}); json.dump(q, open(hand.W + "/work/neutral.json", "w")); print(f"{time.time()-t:.1f}s")
