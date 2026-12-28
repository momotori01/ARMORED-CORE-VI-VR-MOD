"""Blender: the cages of the stick -> the smooth shape (high) and what is drawn (low, with a picture layout). Cabin millimetres, right hand."""
import bpy, bmesh, sys, time
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

src, out, budget = sys.argv[sys.argv.index("--") + 1:][:3]
budget = int(budget)
SCALE, POST, HEIGHT = .76, (362., 128.), 425.
d = np.load(src)
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
t0 = time.time()
DROP = {1, 3, 4, 5, 6, 7, 17, 18, 21, 22, 23, 30, 37, 39, 40, 41, 43, 44}  # the round base with its bellows and screws
# share of the triangles; what the hand covers and what lies low gets less
SHARE = {25: 1.15, 16: 1., 9: .8, 28: .55, 0: .12, 29: .3, 26: .75, 36: 1.35, 27: 1.6, 35: 1.5, 13: 1.1, 34: 1.6}


def make(name, v, idx):
    faces, face = [], []
    for i in idx:
        face.append(int(i) if i >= 0 else int(-i - 1))
        if i < 0: faces.append(face); face = []
    me = bpy.data.meshes.new(name)
    me.from_pydata(v.tolist(), [], faces); me.validate(); me.update()
    ob = bpy.data.objects.new(name, me); scene.collection.objects.link(ob)
    return ob


def evaluated(ob, levels):
    m = ob.modifiers.new("s", "SUBSURF"); m.levels = m.render_levels = levels
    dg = bpy.context.evaluated_depsgraph_get(); dg.update()
    me = bpy.data.meshes.new_from_object(ob.evaluated_get(dg)); ob.modifiers.remove(m)
    return me


def arrays(me):
    me.calc_loop_triangles()
    v = np.empty(len(me.vertices) * 3, "f4"); me.vertices.foreach_get("co", v); v = v.reshape(-1, 3)
    lt = np.empty(len(me.loop_triangles) * 3, "i4"); me.loop_triangles.foreach_get("loops", lt); lt = lt.reshape(-1, 3)
    lv = np.empty(len(me.loops), "i4"); me.loops.foreach_get("vertex_index", lv)
    n = np.empty(len(me.loops) * 3, "f4"); me.corner_normals.foreach_get("vector", n); n = n.reshape(-1, 3)
    return v, lv[lt], n[lt], lt


def cabin(v, k):
    p = np.stack((-(v[:, 2] + 450), v[:, 1], -(v[:, 0] - 433.5)), -1)
    if k == 9: p[:, 1] = 164.9 + (p[:, 1] - 164.9) * .56     # the knurled ring is thinner: the socket is close below
    return p * SCALE + [POST[0], HEIGHT, POST[1]]


def bellows():
    """The post of the model is a stub, hidden in its own base. Here a rubber bellows goes from the ring down to the pivot of the
    stick, where it hardly moves when the stick leans."""
    seg, rings = 28, 15; v, idx = [], []
    for j in range(rings):
        t = j / (rings - 1); r = 25 - 9 * t + (1.5 if j % 2 else -1.5) * (0 < j < rings - 1); c = (361.2 + 7.8 * t, 538 - 40 * t, 128.3 + 26.7 * t)
        for i in range(seg): a = 2 * np.pi * i / seg; v.append((c[0] + r * np.cos(a), c[1], c[2] + r * np.sin(a)))
    for j in range(rings - 1):
        for i in range(seg): q = (j * seg + i, j * seg + (i + 1) % seg, (j + 1) * seg + (i + 1) % seg, (j + 1) * seg + i); idx += [q[0], q[1], q[2], -q[3] - 1]
    return np.array(v), idx


high, mids = [], {}
for k in range(int(d["count"])):
    if k in DROP: continue
    ob = make("p26", *bellows()) if k == 26 else make(f"p{k}", cabin(d[f"v{k}"], k), d[f"i{k}"])
    me = evaluated(ob, 2); me.set_sharp_from_angle(angle=np.radians(60))
    v, t, n, _ = arrays(me)
    high.append((k, v, t, n))
    mids[k] = evaluated(ob, 1)
    bpy.data.objects.remove(ob)
print("high triangles", sum(len(h[2]) for h in high), f"{time.time()-t0:.0f}s", flush=True)
HV = np.concatenate([h[1] for h in high]); base = np.cumsum([0] + [len(h[1]) for h in high])
HT = np.concatenate([h[2] + b for h, b in zip(high, base)])
OUT, UP, HAT = np.array((0, .541, -.841)), np.array((0, .841, .541)), np.array((336.9, 710.4, 139.5))


def moved(k, v, pose):
    """Pieces that move on the stick, at the ends of their travel (cockpit.cpp, NEW_STICK): what is hidden at rest may come out."""
    v = np.array(v, float)
    if not pose: return v
    if k == 34:
        c, s = np.cos(.20), np.sin(.20); y, z = v[:, 1] - 697, v[:, 2] - 172; v[:, 1], v[:, 2] = 697 + c * y - s * z, 172 + s * y + c * z
    if k in (31, 32): v -= 2.0 * OUT
    if k == 35: v += np.clip((v - HAT) @ OUT / 8.8, 0, 1)[:, None] * 3.2 * pose * (UP + [1, 0, 0])
    return v


POSES = (0, 1, -1)
trees = [BVHTree.FromPolygons(np.concatenate([moved(h[0], h[1], q) for h in high]).tolist(), HT.tolist()) for q in POSES]
g = (np.arange(26) + .5) / 26; a = np.pi * (1 + 5 ** .5) * np.arange(26)
dirs = np.stack((np.sqrt(1 - (1 - 2 * g) ** 2) * np.cos(a), 1 - 2 * g, np.sqrt(1 - (1 - 2 * g) ** 2) * np.sin(a)), -1)
dirs = [Vector(q) for q in dirs[dirs[:, 1] > -.86]]                      # nobody looks straight up from the console


def visible(tree, starts, no):
    # The coarser face lies a little inside or outside of the smooth one: look from the smooth one.
    for start in starts:
        at, an, _, far = tree.find_nearest(Vector(start))
        if at is None or far > 1.5: continue
        if an.dot(no) < 0: an = -an
        for q in dirs:
            s = q.dot(an)
            if abs(s) >= .05 and tree.ray_cast(at + an * (.06 if s > 0 else -.06), q)[0] is None: return True
    return False


total = 0; objs = []; areas = {}
for k, me in mids.items():
    bm = bmesh.new(); bm.from_mesh(me)
    gone = []
    for f in bm.faces:
        c = f.calc_center_median(); no = f.normal
        if k == 26 and c.y < 503: gone.append(f); continue    # the post below the console
        seen = any(visible(tree, moved(k, [tuple(w.co) for w in f.verts] + [tuple(c)], q), no) for tree, q in zip(trees, POSES))
        if not seen: gone.append(f)
    # keep a face whose neighbour is seen, so that no gap opens at the rim
    drop = set(gone)
    gone = [f for f in gone if all(g_ in drop for e in f.edges for g_ in e.link_faces)]
    n0 = len(bm.faces)
    bmesh.ops.delete(bm, geom=gone, context="FACES")
    areas[k] = sum(f.calc_area() for f in bm.faces)
    bm.to_mesh(me); bm.free()
    print(k, "faces", n0, "->", len(me.polygons), f"area {areas[k]:.0f}", flush=True)
w = {k: SHARE.get(k, 1.) * areas[k] ** .5 * min(1, len(mids[k].polygons) / 300) for k in mids}
tot = sum(w.values())
for k, me in mids.items():
    if not len(me.polygons): continue
    ob = bpy.data.objects.new(f"low{k}", me); scene.collection.objects.link(ob)
    n = sum(len(p.vertices) - 2 for p in me.polygons); goal = max(60, budget * w[k] / tot)
    m = ob.modifiers.new("t", "TRIANGULATE"); m2 = ob.modifiers.new("d", "DECIMATE"); m2.ratio = min(1, goal / n); m2.use_collapse_triangulate = True
    dg = bpy.context.evaluated_depsgraph_get(); dg.update()
    low = bpy.data.meshes.new_from_object(ob.evaluated_get(dg)); ob.modifiers.clear(); ob.data = low
    low.set_sharp_from_angle(angle=np.radians(48))
    at = low.attributes.new("piece", "INT", "FACE"); at.data.foreach_set("value", np.full(len(low.polygons), k, "i4"))
    print("low", k, n, "->", len(low.polygons), flush=True); total += len(low.polygons); objs.append(ob)
for ob in objs: ob.select_set(True)
bpy.context.view_layer.objects.active = objs[0]
bpy.ops.object.join()
ob = bpy.context.view_layer.objects.active; me = ob.data
me.uv_layers.new(name="UVMap")
bpy.ops.object.mode_set(mode="EDIT"); bpy.ops.mesh.select_all(action="SELECT")
bpy.ops.uv.smart_project(angle_limit=np.radians(66), island_margin=.0, area_weight=.6, correct_aspect=True, scale_to_bounds=False)
bpy.ops.uv.average_islands_scale()
bpy.ops.uv.pack_islands(rotate=True, rotate_method="ANY", scale=True, margin_method="FRACTION", margin=.0024, shape_method="CONCAVE")
bpy.ops.object.mode_set(mode="OBJECT")
v, t, n, lt = arrays(me)
uv = np.empty(len(me.loops) * 2, "f4"); me.uv_layers[0].uv.foreach_get("vector", uv); uv = uv.reshape(-1, 2)[lt]
pc = np.empty(len(me.polygons), "i4"); me.attributes["piece"].data.foreach_get("value", pc)
tp = np.empty(len(me.loop_triangles), "i4"); me.loop_triangles.foreach_get("polygon_index", tp)
a3 = np.cross(v[t[:, 1]] - v[t[:, 0]], v[t[:, 2]] - v[t[:, 0]]); u1, u2 = uv[:, 1] - uv[:, 0], uv[:, 2] - uv[:, 0]
print("low triangles", len(t), "picture used", float(np.abs(u1[:, 0] * u2[:, 1] - u1[:, 1] * u2[:, 0]).sum() / 2), "area mm2", float(np.linalg.norm(a3, axis=1).sum() / 2), f"{time.time()-t0:.0f}s")
np.savez(out, pos=v, tri=t, nor=n, uv=uv, piece=pc[tp], hpos=HV, htri=HT, hnor=np.concatenate([h[3] for h in high]),
         hpiece=np.concatenate([np.full(len(h[2]), h[0]) for h in high]))
