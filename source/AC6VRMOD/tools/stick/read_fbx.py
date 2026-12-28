"""The cages of the stick out of the purchased ASCII FBX. read_fbx.py in.fbx out.npz"""
import re, sys
import numpy as np


def rot(e):
    x, y, z = np.radians(e)
    c, s = np.cos, np.sin
    X = np.array([[1, 0, 0], [0, c(x), -s(x)], [0, s(x), c(x)]])
    Y = np.array([[c(y), 0, s(y)], [0, 1, 0], [-s(y), 0, c(y)]])
    Z = np.array([[c(z), -s(z), 0], [s(z), c(z), 0], [0, 0, 1]])
    return Z @ Y @ X


def mat(r=None, t=None):
    m = np.eye(4)
    if r is not None: m[:3, :3] = r
    if t is not None: m[:3, 3] = t
    return m


geo, model, links, section, cur = {}, {}, [], None, None
f = open(sys.argv[1], encoding="latin1")
want = None
for line in f:
    s = line.strip()
    m = re.match(r'(Geometry|Model|Material): (\d+), "(\w+)::([^"]*)"', s)
    if m:
        section, cur = m[1], int(m[2])
        if section == "Geometry": geo[cur] = {}
        if section == "Model": model[cur] = {"name": m[4]}
        continue
    if section == "Geometry":
        m = re.match(r"(Vertices|PolygonVertexIndex|Smoothing|UV|UVIndex|Edges|Normals): \*(\d+) \{", s)
        if m: want = m[1]; continue
        if want and s.startswith("a:"):
            buf = [s[2:]]
            for more in f:
                if more.strip() == "}": break
                buf.append(more.strip())
            text = "".join(buf)
            geo[cur][want] = np.array(text.split(","), "f8")
            want = None; continue
        m = re.match(r"(PreviewDivisionLevels|Smoothness): (\d)", s)
        if m: geo[cur][m[1]] = int(m[2])
        m = re.match(r'MappingInformationType: "(\w+)"', s)
        if m: geo[cur].setdefault("maps", []).append(m[1])
    elif section == "Model" and s.startswith("P: "):
        q = s[3:].split(",")
        k = q[0].strip('"')
        if k in ("Lcl Translation", "Lcl Rotation", "Lcl Scaling", "RotationOffset", "RotationPivot", "ScalingOffset", "ScalingPivot", "PreRotation", "GeometricTranslation"):
            model[cur][k] = np.array(q[-3:], "f8")
    m = re.match(r'C: "OO",(\d+),(\d+)', s)
    if m: links.append((int(m[1]), int(m[2])))
parent = {a: b for a, b in links if a in model or a in geo}


def world(i):
    if i not in model: return np.eye(4)
    p = model[i]; g = lambda k, d=0.: p.get(k, np.full(3, d))
    T = lambda k: mat(t=g(k)); I = lambda k: mat(t=-g(k))
    S = np.eye(4); S[:3, :3] = np.diag(g("Lcl Scaling", 1.))
    local = T("Lcl Translation") @ T("RotationOffset") @ T("RotationPivot") @ mat(rot(g("PreRotation"))) @ mat(rot(g("Lcl Rotation"))) @ I("RotationPivot") @ T("ScalingOffset") @ T("ScalingPivot") @ S @ I("ScalingPivot")
    return world(parent.get(i, 0)) @ local


out, n = {}, 0
for g, d in geo.items():
    i = parent[g]; m = world(i)
    v = d["Vertices"].reshape(-1, 3) @ m[:3, :3].T + m[:3, 3]
    lo, hi = v.min(0), v.max(0)
    inside = lo[0] > 295 and hi[2] < -355
    if not inside: continue
    idx = d["PolygonVertexIndex"].astype(int)
    print(f"{n:2d} {model[i]['name']:22s} verts {len(v):5d} faces {(idx < 0).sum():5d} box {lo.round(1)} {hi.round(1)} level {d.get('PreviewDivisionLevels')} smooth {d.get('Smoothness')} hard edges {int((d['Smoothing'] == 0).sum())}/{len(d['Smoothing'])} uv {d['UV'].reshape(-1, 2).min(0).round(2)} {d['UV'].reshape(-1, 2).max(0).round(2)} {d['maps']}" if n < 3 else f"{n:2d} {model[i]['name']:22s} verts {len(v):5d} faces {(idx < 0).sum():5d} box {lo.round(1)} {hi.round(1)} level {d.get('PreviewDivisionLevels')} smooth {d.get('Smoothness')} hard {int((d['Smoothing'] == 0).sum())}/{len(d['Smoothing'])}")
    out[f"v{n}"], out[f"i{n}"], out[f"s{n}"] = v, idx, np.array([d.get("Smoothness", 0)])
    n += 1
print("geometries", len(geo), "stick", n)
np.savez_compressed(sys.argv[2], count=n, **out)
