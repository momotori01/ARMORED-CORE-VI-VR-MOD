"""Compare CAB03 samples with horizontal convex sections of measured core points."""
import numpy as np
from PIL import Image, ImageDraw, ImageFont

from review_cores import cockpit, monitor
from verify_registration import fit

STEP = .1
INK = dict(seat="#ffc161", console="#64cdd9", controls="#70e4b3", monitor="#a29af4")
OUTSIDE, UNKNOWN = "#ff7064", "#bcbfc7"


def samples():
    console, seat, controls = [np.unique(t.reshape(-1, 3), axis=0) for t, _ in cockpit()]
    # Follow the six corners between consecutive heights of the monitor envelope.
    a, b, c = monitor().reshape(3, 6, 3)
    rim = np.vstack((np.linspace(a, b, 73)[:-1], np.linspace(b, c, 16)))
    return dict(seat=seat, console=console, controls=controls, monitor=rim.reshape(-1, 3))


def hull(xz):
    """CCW monotone chain. No polygon if all samples are collinear."""
    def chain(seq):
        out = []
        for x, z in seq:
            while len(out) > 1:
                (a, b), (c, d) = out[-2:]
                if (c-a)*(z-b) > (d-b)*(x-a):
                    break
                out.pop()
            out.append((x, z))
        return out[:-1]

    points = sorted(set(map(tuple, xz.tolist())))
    return np.array(chain(points)+chain(reversed(points))).reshape(-1, 2)


def band(y, origin):
    return np.floor((y-origin)/STEP).astype(int)


def sections(xyz, origin):
    bins = band(xyz[:, 1], origin)
    result = {}
    for i in np.unique(bins):
        points = xyz[bins == i][:, [0, 2]]
        poly = hull(points)
        if len(poly) >= 3:
            result[int(i)] = poly
    return result


def evaluate(parts, eye, origin, polygons):
    """Minimum signed perpendicular margin to the polygon's supporting lines."""
    results = {}
    marks = {}
    for name, local in parts.items():
        xyz = local+eye
        ids = band(xyz[:, 1], origin)
        margin = np.full(len(xyz), np.nan)
        for i in np.unique(ids):
            if i not in polygons:
                continue
            poly = polygons[i]
            edge = np.roll(poly, -1, axis=0)-poly
            normal = edge[:, [1, 0]]*[-1., 1.]/np.linalg.norm(edge, axis=1)[:, None]
            selected = ids == i
            xz = xyz[selected][:, [0, 2]]
            limit = np.sum(poly*normal, axis=1)
            # Keep dense bands bounded even for thousands of convex samples.
            batch = max(1, 500000 // len(poly))
            margin[selected] = np.concatenate([
                (xz[j:j+batch]@normal.T-limit).min(axis=1) for j in range(0, len(xz), batch)])
        valid = np.isfinite(margin)
        worst = np.nanargmin(margin) if valid.any() else None
        results[name] = dict(samples=len(xyz), unknown=int((~valid).sum()),
                             outside=int((margin < 0).sum()),
                             min_margin=float(margin[worst]) if worst is not None else None,
                             worst_xyz=xyz[worst].tolist() if worst is not None else None)
        marks[name] = xyz, margin
    return dict(eye=eye.tolist(), parts=results), marks


def compare(report, xyz, joints, parts):
    model = report["id"]
    origin = float(joints[0, 1])
    polygons = sections(xyz, origin)
    eye = fit(joints, model)[0]
    current, marks = evaluate(parts, eye, origin, polygons)
    result = dict(method="sampled XZ convex hulls, Y bands from BD_Root", step=STEP,
                  origin_y=origin, collision_verified=False, current=current)
    common = fit(joints, model, common=True)[0]
    if not np.array_equal(common, eye):
        result["common"] = evaluate(parts, common, origin, polygons)[0]
    report["cabin"] = result
    return diagram(report, xyz, joints, eye, origin, polygons, marks)


def diagram(report, xyz, joints, eye, origin, polygons, marks):
    img = Image.new("RGB", (1600, 1080), "#09151f")
    draw = ImageDraw.Draw(img)

    def label(x, y, s, color="#bed1e0", size=19):
        draw.text((x, y), s, color, font=ImageFont.truetype("consola.ttf", size))

    label(25, 15, f"{report['id']}   {report['name']}    /    {report['source']}    /    CAB03", size=28)
    label(26, 62, "0.10 m bands   /   bind pose   /   monitor = outer envelope")
    for i, (key, ink) in enumerate({**INK, "outside": OUTSIDE, "unknown": UNKNOWN}.items()):
        label(798+127*i, 62, key, ink)
    values = report["cabin"]["current"]["parts"]
    worst = values["seat"]["worst_xyz"]
    levels = [("PEDAL", eye[1]-.95), ("SEAT MIN", worst[1]) if worst is not None else
              ("SEAT", eye[1]-.5), ("EYE", eye[1]), ("NECK", joints[2, 1])]
    lo = np.minimum.reduce([p.min(0) for p in [xyz, joints, *[a for a, _ in marks.values()]]])
    hi = np.maximum.reduce([p.max(0) for p in [xyz, joints, *[a for a, _ in marks.values()]]])
    centre = (lo+hi)/2
    w, h, d = hi-lo
    scale = min(714/d, 714/w, 300/h)
    for i, (name, x) in enumerate((("SIDE    +Z RIGHT", 2), ("REAR    +X RIGHT", 0))):
        offset = 22+784*i
        draw.rectangle((offset, 102, offset+770, 475), "#102535")
        label(offset+16, 115, name)
        base = np.array([offset+385, 305])

        def project(p):
            return np.rint(base+(p[..., [x, 1]]-centre[[x, 1]])*[scale, -scale]).astype(int)

        draw.point(project(xyz).ravel().tolist(), "#618096")
        for key, (points, margin) in marks.items():
            for mask, color in ((margin >= 0, INK[key]), (np.isnan(margin), UNKNOWN), (margin < 0, OUTSIDE)):
                draw.point(project(points[mask]).ravel().tolist(), color)
        for pixel in project(joints):
            draw.ellipse([*(pixel-4), *(pixel+4)], "#071520", "#eaeff6", 2)
        pos = project(eye)
        draw.ellipse([*(pos-5), *(pos+5)], "#fff17c")
    # Horizontal slices share the same X/Z scale. Show samples separately
    # from interpolated hull edges and never synthesize an absent slice.
    bins = band(xyz[:, 1], origin)
    magnification = min(350/w, 290/d)
    for col, (title, y) in enumerate(levels):
        k = int(band(y, origin))
        left = 22+392*col
        draw.rectangle((left, 492, left+378, 856), "#102535")
        label(left+12, 506, f"{title}    Y {origin+k*STEP:.2f} - {origin+(k+1)*STEP:.2f}   +Z UP", size=17)
        base = np.array([left+189, 697])

        def top(xz):
            return np.rint(base+(xz-centre[[0, 2]])*[magnification, -magnification]).astype(int)

        if k in polygons:
            draw.polygon(top(polygons[k]).ravel().tolist(), "#193749", "#739cb8", 2)
        else:
            label(left+12, 541, "INSUFFICIENT POINTS", UNKNOWN)
        draw.point(top(xyz[bins == k][:, [0, 2]]).ravel().tolist(), "#a1c2d6")
        for key, (points, margin) in marks.items():
            select = band(points[:, 1], origin) == k
            for p, m in zip(top(points[select][:, [0, 2]]), margin[select]):
                ink = UNKNOWN if np.isnan(m) else OUTSIDE if m < 0 else INK[key]
                draw.rectangle([*(p-1), *(p+1)], ink)
        for p in joints[band(joints[:, 1], origin) == k]:
            pixel = top(p[[0, 2]])
            draw.ellipse([*(pixel-4), *(pixel+4)], "#071520", "#eaeff6", 2)
        if title == "EYE":
            pos = top(eye[[0, 2]])
            draw.ellipse([*(pos-5), *(pos+5)], "#fff17c")
    label(25, 874, "Current fit     /     minimum signed margin to hull planes     /     missing bands excluded")
    for i, (name, rec) in enumerate(values.items()):
        margin = rec["min_margin"]
        value = "n/a" if margin is None else f"{margin*100:+.1f} cm"
        label(27+i*392, 916, f"{name.upper()}   {value}", INK[name], 23)
        label(27+i*392, 954, f"{rec['outside']} outside   {rec['unknown']} unknown", size=17)
    label(26, 1015, "White rings = joints    Yellow = eye    /    Hulls may bridge gaps or miss surfaces. No collision test.")
    return img
