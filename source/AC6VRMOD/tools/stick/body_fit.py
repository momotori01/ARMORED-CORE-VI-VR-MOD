import sys, os, json, time
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hand, fit, body, grip
from hand import W, OUT, NAMES
fit.RAD.update(thumb=(12, 11.5, 10.5), index=(10.5, 10, 9), middle=(10.5, 10, 9), ring=(10.5, 10, 9), little=(10., 9, 8))
def setup():
    b = body.Body(); F = hand.Field(); fit.REST = fit.rest_angles(); d = hand.CHAIN["thumb"]; d = d[3] - d[1]; v = np.cross(d, (-.75, -.5, .4)); hand.THUMB_FLEX = v / np.linalg.norm(v); return b, F
START = dict.fromkeys(hand.Glove.KEYS, 0.)
START.update(ty=-.68, index0=.35, index1=.9, index2=.3, middle0=.68, middle1=1.07, middle2=.59, ring0=.65, ring1=.98, ring2=.62, little0=.49, little1=.95, little2=.43)
KEYS = [k for k in hand.Glove.KEYS if k not in ("wf", "wd", "cup")]
def moves_of(s, b, q):
    """Neutral -> how thumb and index go along."""
if __name__ == "__main__":
    t = time.time(); b, F = setup(); s = fit.Fit(b, F, 3, b.wrist); goal = fit.goals(); goal["cuff"] = b.pose(START)[b.wrist].mean(0); print("wrist", goal["cuff"].round(1)); s.residuals(START, goal); fit.report(s, START, goal)
    J = lambda q: s.g.pose(q, s.sel)[next(i for d, k, i in s.rings if d == "little" and k == 3)].mean(0)[1]
    side = np.sign(J({**START, "littlea": .1}) - J(START)); print("up is", side)
    q = dict(START); q.update(ty=-.5, tx=.3, tz=.3, littlea=.22 * side, ringa=.10 * side); P = fit.prior_of(q); P["littlea"] = (q["littlea"], .06); P["ringa"] = (q["ringa"], .06); g = dict(goal)
    for wp, mar in ((.25, 0.), (.8, .1), (1.8, .45), (3.5, .55)): g["wpen"], g["margin"] = wp, mar; q, e = s.solve(q, KEYS, P, g, 14, say=False)
    print(round(e, 1), f"{time.time()-t:.1f}s"); fit.report(s, q, goal)
    # then the thumb alone: its pad is made of wide faces, which bulge towards the hat between their corners
    thumb = ["tx", "ty", "tz", "t1", "t2", "ty1"]; i = np.where(b.w[:, 0] > .02)[0]; pad = s.sel[next(i_ for d, k, i_ in s.pads if d == "thumb" and k == 2)]; c0 = b.pose(q, pad).mean(0); near = np.where(np.linalg.norm(b.pose(q, i) - c0, axis=1) < 6.5)[0]; mid = i >= b.corners; q0 = q
    def rest(x): m = b.pose({**q0, **{k: q0[k] + v for k, v in zip(thumb, x)}}, i); D = F.all(m); al = np.minimum.reduce(list(D.values())); return np.concatenate((np.maximum(0, np.where(mid, .2, .5) - al) * np.where(mid, 1.5, 3), [6 * (np.sort(D["hat"][near])[:3].mean() - .3)], (m[np.searchsorted(i, pad)].mean(0) - c0) * .5, x * 2))
    x, e = grip.solve(rest, np.zeros(6), 14); q = {**q0, **{k: float(q0[k] + v) for k, v in zip(thumb, x)}}; print(f"  rest {e:.2f}", x.round(3).tolist())
    best = (q, e)
    q = best[0]; fit.report(s, q, goal); print({k: round(v, 3) for k, v in q.items()}); json.dump(q, open(W + "/work/body.json", "w"))
    # how thumb and index go along: turns added to those of the joints, and shifts of the thumb's root
    turnv = np.zeros((6, 3, 3)); shift = np.zeros((6, 3)); lift = b.matrices(q)[0][0].T @ (OUT * 5.); p0 = b.pose(q); cache = {}
    def pose(kw, sel=None):
        stick, a_, b_ = kw.get("stick", (0, 0)), kw.get("a", 0), kw.get("b", 0); on = 1 - min(1, a_ + b_); m = np.array((stick[0] * on, stick[1] * on, on if kw.get("click") else 0, a_, b_)); over = min(1, a_ + b_); tr = kw.get("trigger", 0)
        return b.pose(q, sel, {"thumb": (np.tensordot(m, turnv[:5], 1), m @ shift[:5] + 4 * over * (1 - over) * lift), "index": (tr * turnv[5], np.zeros(3))})
    pads = {d: s.sel[i] for d, k, i in s.pads if k == 2}; part = {d: np.where(b.w[:, NAMES.index(d)] > .02)[0] for d in ("thumb", "index")}
    ax = {"thumb": hand.THUMB_FLEX, "index": hand.FLEX}
    T = lambda which, x: np.array([x[:3], x[3] * ax[which], x[4] * ax[which]])
    def residual(which, kws):
        r = []; cen = p0[pads[which]].mean(0); base = fit.goals()[which][0]; i = part[which]; at = np.searchsorted(i, pads[which]); extra = i >= b.corners; close = np.where(np.linalg.norm(p0[i] - cen, axis=1) < 6.5)[0]; w = np.where(extra, 1.5, 3.); keep = np.where(extra, .2, .5)
        for kw in kws:
            m = pose(kw, i); D = F.all(m, **kw); al = np.minimum.reduce(list(D.values())); r.append(np.maximum(0, keep - al) * w); g2 = fit.goals(**kw); goal_, _ = g2[which]; press = g2["on"][which] in "AB"
            r.append(np.array([6. * (np.sort(D[g2["on"][which]][close])[:3].mean() - .3)])); dev = m[at].mean(0) - cen - (goal_ - base); 
            if which == "thumb": dev = dev - OUT * (dev @ OUT) * .7
            r.append(dev * (.45 if press else 1.6))
        return r
    cost = lambda x, w: np.concatenate((x[:3] * w, x[3:5] * w * .7)); lean = [(0, 0), (1, 0), (-1, 0), (0, 1), (0, -1)]
    def linear(x): turnv[:3] = [T("thumb", v) for v in x.reshape(3, 5)]; return np.concatenate(residual("thumb", [kw for _, kw in grip.POSES] + [dict(stick=(.7, -.7), click=c) for c in (True, False)] + [dict(stick=(-.7, .7), click=True)]) + [cost(v, 1.5) for v in x.reshape(3, 5)])
    x, e = grip.solve(linear, np.zeros(15), 10); linear(x); print(f"  hat {e:.2f}", x.reshape(3, 5).round(3).tolist())
    for k, name in ((3, "a"), (4, "b")):
        best = None
        for start in ((0, 0, 0, 0, 0), (0, 0, -.25, .3, .5), (.3, 0, .1, -.1, -.1)):
            x = np.array(start + (0, 0, 0), float)
            def one(x, kws=[{name: 1}]): turnv[k] = T("thumb", x[:5]); shift[k] = x[5:] * 10; return np.concatenate(residual("thumb", kws) + [cost(x[:5], .8), x[5:] * 3, 30 * np.maximum(0, -x[3:5] - .15 ), 8 * np.maximum(0, x[3:5] - 1.1)])
            x, e = grip.solve(one, x, 14)
            if best is None or e < best[1]: best = (x, e)
        f = lambda x: one(x, [{name: 1, "stick": v} for v in lean]); x, e = grip.solve(f, best[0], 8); f(x); print(f"  {name} {e:.2f}", x.round(3).tolist())
    def trig(x): turnv[5] = T("index", x); return np.concatenate(residual("index", [dict(trigger=v) for v in (.25, .5, .75, 1)]) + [cost(x, 1.5)])
    x, e = grip.solve(trig, np.zeros(5), 10); trig(x); print(f"  trigger {e:.2f}", x.round(3).tolist())
    for name, kw in grip.POSES + [("A", dict(a=1)), ("B", dict(b=1)), ("T.5", dict(trigger=.5)), ("T1", dict(trigger=1)), ("a.5", dict(a=.5)), ("b.5", dict(b=.5))]:
        m = pose(kw); D = F.all(m, **kw); al = np.minimum.reduce(list(D.values())); g2 = fit.goals(**kw); w = np.argmin(al)
        print("  ", name, "deepest", al.min().round(2), "in", NAMES[np.argmax(b.w[w])] if np.argmax(b.w[w]) < 5 else "palm", "thumb", g2["on"]["thumb"], D[g2["on"]["thumb"]][pads["thumb"]].min().round(2), "index", D["trigger"][pads["index"]].min().round(2))
    np.savez(W + "/work/body_moves.npz", turn=turnv, shift=shift, lift=lift)
    print(f"{time.time()-t:.1f}s")
