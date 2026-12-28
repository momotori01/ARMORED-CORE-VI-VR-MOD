"""Read-only checks for the local TECI pilot bind mesh. Run with python -I."""
from collections import Counter, defaultdict
from math import dist, isfinite
from pathlib import Path
import struct


MESH = Path(__file__).resolve().parents[1]/"offline/addons/pilot.ac6mesh"
HEADER = struct.Struct("<8sI")
VERTEX = struct.Struct("<9f")
PANELS = {16: "torso", 17: "sleeves", 18: "pants"}


def read_mesh(path=MESH):
    with path.open("rb") as stream:
        header = stream.read(HEADER.size)
        if len(header) != HEADER.size:
            raise ValueError("truncated header")
        magic, count = HEADER.unpack(header)
        if magic not in (b"AC6PLT01",b"AC6PLT02") or not 0 < count <= 150000 or count % 3:
            raise ValueError(f"invalid pilot header {magic!r}, {count} vertices")
        size = count * VERTEX.size
        data = stream.read(size + 1)
        if len(data) != size:
            raise ValueError(f"expected exactly {size} payload bytes for {count} vertices")
    return VERTEX.iter_unpack(data)


def decode(ids, packed, index, hands=False):
    bits = 6 if hands else 4
    if not (ids.is_integer() and 0 <= ids < 2**(4*bits) and
            packed.is_integer() and 0 <= packed < 2**24):
        raise ValueError(f"vertex {index}: invalid packed skin codes {ids}, {packed}")
    bones = [(int(ids) >> (i*bits)) & ((1<<bits)-1) for i in range(4)]
    a, b, c = [(int(packed) >> shift) & 255 for shift in (0, 8, 16)]
    d = 255 - a - b - c
    # prepare_pilot.influences sorts before flooring three weights. The
    # fourth absorbs their rounding errors, even on a three-bone vertex.
    if max(bones) >= (44 if hands else 12) or len(set(bones)) != 4 or not (a >= b >= c and 0 <= d <= c+3):
        raise ValueError(f"vertex {index}: bones {bones}, weights {a,b,c,d}")
    return bones, (a, b, c, d)


def islands(faces):
    # Triangle soup has no source indices. Weld coincident corners, ignoring
    # split normals and shading at UV seams.
    graph = defaultdict(set)
    for face in faces:
        for point in face:
            graph[point].update(face)
    sizes = []
    while graph:
        pending = {next(iter(graph))}
        size = 0
        while pending:
            point = pending.pop()
            if point in graph:
                pending.update(graph.pop(point))
                size += 1
        sizes.append(size)
    return sorted(sizes)


def check(path=MESH):
    with path.open('rb') as stream:
        hands=stream.read(8)==b"AC6PLT02"
    counts = Counter()
    dominant = defaultdict(set)
    sleeves = defaultdict(list)
    problems = []
    high = low = 0.
    wrong_side = 0
    invalid_normals = 0
    outside = 0
    for i, vertex in enumerate(read_mesh(path)):
        if not all(map(isfinite, vertex)):
            raise ValueError(f"vertex {i}: non-finite value")
        point = vertex[:3]
        x, y, z = point
        if not .99 <= sum(t*t for t in vertex[3:6]) <= 1.01:
            invalid_normals += 1
        bones, weights = decode(vertex[6], vertex[7], i, hands)
        panel = int(vertex[8])
        if panel not in PANELS or not .07499 <= vertex[8]-panel <= .90001:
            raise ValueError(f"vertex {i}: unexpected material or tone {vertex[8]}")
        if i % 3 == 0:
            face, material = [], panel
        if panel != material:
            raise ValueError(f"triangle {i//3}: mixed materials")
        face.append(point)
        if i % 3 == 2:
            counts[panel] += 1
            if panel == 17:
                if min(p[0] for p in face) <= 0 <= max(p[0] for p in face):
                    raise ValueError(f"triangle {i//3}: sleeve crosses centre")
                sleeves[x > 0].append(face)
        high, low = max(high, y), min(low, y)
        if abs(x) > (.73 if hands and panel==17 else .69) or y < -1.10 or abs(z) > .36:
            outside += 1
        dominant[panel, bones[0]].add(point)
        # Ignore pelvis blending near the centre and rounding on the last slot.
        opposite = (*range(7,12),*range(28,44)) if x < 0 else (*range(2,7),*range(12,28))
        if abs(x) > .09 and any(j in opposite and w > 3 for j, w in zip(bones, weights)):
            wrong_side += 1

    print(", ".join(f"{name} {counts[tag]}" for tag, name in PANELS.items()),
          f"triangles, bind Y {low:.3f}..{high:.3f} m")
    if any(counts[tag] < 300 for tag in PANELS):
        problems.append("missing or incomplete suit panels")
    if high > .65:
        problems.append("geometry above collar, possible head or helmet")
    if outside or invalid_normals:
        problems.append(f"{outside} corners outside suit bounds, {invalid_normals} invalid normals")
    if wrong_side:
        problems.append(f"{wrong_side} corners influenced by the opposite limb")
    if not dominant[18, 0] or not dominant[16, 1]:
        problems.append("missing pelvis or spine weights")

    # Joint centres from Pilot::update, in right/up/forward metres. Check
    # fabric near each segment as well as the extremities of the limbs.
    for side, sign, base in (("left", -1, 2), ("right", 1, 7)):
        sizes = islands(sleeves[sign > 0])
        limbs = [dominant[17 if k < 2 else 18, base+k] for k in range(5)]
        print(f"{side}: sleeve islands {sizes}, dominant vertices", list(map(len, limbs)))
        expected = [131,141,167]+([25,25,25,25,50,2349] if hands else [])
        if sizes!=sorted(expected):
            problems.append(f"{side}: unexpected arm islands, check armour or missing gloves")
        if hands:
            start=12 if sign<0 else 28
            if any(len(dominant[17,j])<10 for j in range(start,start+16)):
                problems.append(f"{side}: missing palm or finger weights")
        for k, name, centre, radius in (
            (0, "upper arm", (.290, .380, -.067), .135),
            (1, "forearm", (.482, .175, -.079), .115),
            (1, "cuff", (.586532, .065954, -.074236), .110),
            (2, "thigh", (.127, -.263, .010), .155),
            (3, "shin", (.155, -.678, -.032), .130),
            (4, "boot", (.169634, -.888631, -.082694), .135),
        ):
            goal = (sign*centre[0], *centre[1:])
            points = limbs[k]
            near = sum(dist(p, goal) <= radius for p in points)
            if near < 3:
                problems.append(f"{side}: missing or misplaced {name} on bone {base+k}")
        foot = limbs[4]
        if foot:
            span = max(p[2] for p in foot) - min(p[2] for p in foot)
            print(f"{side}: boot depth {span:.3f} m")
            if span < .15 or min(p[1] for p in foot) >= -.915:
                problems.append(f"{side}: incomplete foot or sole")
    if problems:
        raise ValueError("\n".join(problems))
    print("Pilot bind mesh OK")


if __name__ == "__main__":
    try:
        import argparse
        parser=argparse.ArgumentParser()
        parser.add_argument('mesh',nargs='?',type=Path,default=MESH)
        check(parser.parse_args().mesh)
    except (OSError, ValueError) as error:
        raise SystemExit(f"Pilot check failed: {error}")
