"""bake.npz -> the four pictures of the stick (PNG), as worn as the cabin it stands in."""
import sys, os
import numpy as np
from PIL import Image, ImageDraw, ImageFilter
W = os.path.abspath(sys.argv[1])
d = np.load(W + "/work/bake.npz"); t = d["tex"]; S = t.shape[0]
hit = t[..., 8] > 0; k = t[..., 8].astype(int) - 1; P = t[..., :3]
opened, crev, edge = t[..., 5], t[..., 6], t[..., 7]
rng = np.random.default_rng(20)


def noise(cell, seed, stretch=(1, 1, 1)):
    """Smooth value noise in the space of the stick, 0..1."""
    q = P[hit] / cell * stretch; i = np.floor(q).astype(np.int64); f = q - i; f = f * f * (3 - 2 * f)
    def h(o):
        a = i + o; v = (a[:, 0] * 374761393 + a[:, 1] * 668265263 + a[:, 2] * 2147483647 + seed * 1274126177) & 0xffffffff
        v = ((v ^ (v >> 13)) * 1274126177) & 0xffffffff
        return ((v ^ (v >> 16)) & 0xffff) / 65535.
    r = 0
    for o in np.ndindex(2, 2, 2): r = r + h(np.array(o)) * np.prod([f[:, j] if o[j] else 1 - f[:, j] for j in range(3)], axis=0)
    out = np.zeros((S, S), "f4"); out[hit] = r
    return out


def step(a, b, x): u = np.clip((x - a) / (b - a), 0, 1); return u * u * (3 - 2 * u)


n30, n8, n2 = noise(30, 1), noise(8, 2), noise(2.2, 3)
mottle = .5 * n30 + .3 * n8 + .2 * n2
grain = rng.random((S, S)).astype("f4")
soft = np.asarray(Image.fromarray((grain * 255).astype("u1")).filter(ImageFilter.GaussianBlur(1.0)), "f4") / 255 - .5
PLASTIC, RING, BELLOWS, PADDLE = {25, 16}, {9}, {26}, {28}
SCREW = {0, 29, 14, 24, 42, 45, 46, 47}; COLLAR = {8, 11, 12, 15, 19, 38}; RUBBER = {36, 27, 35, 13, 26}; RED = {32, 31, 33, 2, 20, 10}; TRIGGER = {34}
is_ = lambda s: np.isin(k, list(s)) & hit
col = np.zeros((S, S, 3), "f4"); rough = np.full((S, S), .8, "f4"); metal = np.zeros((S, S), "f4"); bump = np.zeros((S, S), "f4")


def put(m, c, r, me, g):
    col[m] = c; rough[m] = r; metal[m] = me; bump[m] = g


put(is_(PLASTIC), (.0205, .0200, .0196), .80, 0, .17); put(is_(RING), (.026, .025, .024), .60, .25, .05)
put(is_(PADDLE), (.022, .0215, .021), .66, .05, .07)
put(is_(SCREW), (.27, .26, .245), .46, .92, .03); put(is_(COLLAR), (.030, .029, .028), .56, .30, .03)
put(is_(RUBBER), (.0140, .0136, .0134), .74, 0, .09); put(is_(RED), (.250, .0135, .0085), .58, 0, .04)
put(is_(TRIGGER), (.185, .0110, .0075), .60, 0, .06)
# Where the glove has rubbed for years: the mould's grain is gone there, and it shines a little.
x, y, z = P[..., 0], P[..., 1], P[..., 2]
hand = is_(PLASTIC) * step(585, 605, y) * step(705, 680, y) * step(150, 128, np.abs(z - 150) + 95 * (1 - step(338, 350, x)))
hand = np.maximum(hand, is_({34}) * step(.25, .5, opened)); hand = np.maximum(hand, is_(RUBBER | RED) * step(.45, .75, opened))
hand = hand * step(.22, .62, .55 * n30 + .45 * n8 + .12)
rough -= hand * np.where(is_(PLASTIC), .27, .20); bump *= 1 - .75 * hand; col *= (1 + .10 * hand)[..., None]
# Edges: plastic goes grey, paint goes through to what is under it, metal shows.
e = step(.06, .30, edge * (1.35 - .5 * hand) * (.45 + 1.1 * mottle) + .10 * (n2 - .5))
bare = {"plastic": (.088, .084, .079), "steel": (.30, .29, .27), "under": (.034, .032, .030)}
for m, b, r, me, s in ((is_(PLASTIC), "plastic", .58, 0, .75), (is_(RING | COLLAR | PADDLE), "steel", .40, .88, .85), (is_(TRIGGER), "under", .55, 0, .80), (is_(RED), "under", .60, 0, .35), (is_(RUBBER), "plastic", .62, 0, .38)):
    a = (e * m * s)[..., None]; col += (np.array(b and bare[b]) - col) * a; rough += (r - rough) * a[..., 0]; metal += (me - metal) * a[..., 0]
# Scratches, most of them where things knock against it: the plate, the head, the lever.
im = Image.new("L", (S, S)); dr = ImageDraw.Draw(im); ys, xs = np.nonzero(is_(PLASTIC | PADDLE | RING) & (opened > .35)); pick = rng.choice(len(ys), 420)
for j in pick:
    a = rng.normal(.4, .7); l = rng.gamma(2., 11.); cx, cy = xs[j], ys[j]; b = rng.normal(0, .14)
    pts = [(cx + l * s * np.cos(a + b * s), cy + l * s * np.sin(a + b * s)) for s in np.linspace(-.5, .5, 7)]; dr.line(pts, fill=int(rng.integers(60, 210)), width=1)
scr = np.asarray(im.filter(ImageFilter.GaussianBlur(.45)), "f4") / 255 * is_(PLASTIC | PADDLE | RING)
a = (scr * .8)[..., None]; col += (np.array((.075, .072, .068)) - col) * a; rough += (.55 - rough) * a[..., 0]
# Dust and old grease in the corners; a thin film on what lies flat.
flat = hit * step(.35, .8, opened) * step(585, 575, y) * step(530, 560, y)
dust = np.clip(step(.10, .42, crev) * (.35 + .9 * mottle) + .16 * flat * step(.35, .75, n8 * .6 + n30 * .4), 0, 1)
clean = col.copy(); worn = col + (np.array((.066, .057, .046)) - col) * (dust * .85)[..., None]
grease = step(.55, .8, n30 * .55 + n8 * .45)[..., None]; worn *= 1 - .22 * grease
rough += (.92 - rough) * dust * .7; metal *= 1 - .8 * dust
rough += (n8 - .5) * .10 + (n2 - .5) * .05
col = clean + (worn - clean) * .55       # without the light of the game only this one is drawn
worn = clean + (worn - clean) * 1.1
ao = np.clip(.18 + 1.35 * opened, 0, 1) * (1 - .55 * np.clip(crev * 1.3, 0, 1))
gx, gy = np.roll(soft, -1, 1) - np.roll(soft, 1, 1), np.roll(soft, -1, 0) - np.roll(soft, 1, 0)
slope = t[..., 3:5] - np.stack((gx, gy), -1) * (bump * 4.2)[..., None]


def spread(a, m, n=24):
    """Carry the borders of the islands outwards for the smaller levels."""
    a = a.astype("f4").copy(); m = m.copy()
    if a.ndim == 2: a = a[..., None]
    for _ in range(n):
        s = np.zeros_like(a); c = np.zeros(m.shape, "f4")
        for ax, sh in ((0, 1), (0, -1), (1, 1), (1, -1)):
            mm = np.roll(m, sh, ax); s += np.roll(a, sh, ax) * mm[..., None]; c += mm
        new = ~m & (c > 0); a[new] = s[new] / c[new][:, None]; m |= new
    a[~m] = a[hit].mean(0)
    return a


srgb = lambda c: np.where(c <= .0031308, c * 12.92, 1.055 * np.clip(c, 1e-9, 1) ** (1 / 2.4) - .055)
allm = spread(np.dstack((srgb(col), srgb(np.clip(worn, 0, 1)), slope * .5 + .5, ao, np.clip(rough, .2, 1), np.clip(metal, 0, 1))), hit)
save = lambda a, n: Image.fromarray((np.clip(a, 0, 1) * 255 + .5).astype("u1"), "RGB").save(W + f"/work/{n}.png", compress_level=1)
save(allm[..., :3], "paint"); save(allm[..., 3:6], "worn"); save(np.dstack((allm[..., 6:8], np.ones((S, S)))), "relief"); save(allm[..., 8:11], "finish")
L = col @ np.array([.2126, .7152, .0722], "f4"); g = is_(PLASTIC)
print("plastic albedo", np.percentile(L[g], [5, 25, 50, 75, 95]).round(4), "rough", np.percentile(rough[g], [5, 50, 95]).round(3), "trigger", col[is_(TRIGGER)].mean(0).round(4))
