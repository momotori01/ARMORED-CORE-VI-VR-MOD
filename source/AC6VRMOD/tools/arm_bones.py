"""The made-up skeleton of tests/ac6_arms.cpp. Nothing in it comes from the game but the names that src/ac6_arms.hpp looks for.

usage: arm_bones.py [--check] tests/ac6_arms_bones.hpp     writes that file, or says whether it is what this script writes
       arm_bones.py --sample FILE                          the same rules on real poses (a local file, never in a package): how far off, in degrees

Everything is computed here on its own way, with directions and matrices, so that the test does not compare src/ac6_arms.hpp with itself:
  an arm from its four angles, and the helper bones that carry the armour by the rule of the game's animations (docs/body_camera.md).
Axes of the chest: +X left, +Y up, -Z forward. Bone X runs along the upper arm and the forearm, bone Y is the hinge of the elbow."""
import math, sys
from pathlib import Path

# ---- 3x3 matrices, rows; columns are the turned axes
ONE = ((1., 0., 0.), (0., 1., 0.), (0., 0., 1.))
def mul(*ms):
    out = ms[0]
    for m in ms[1:]: out = tuple(tuple(sum(out[i][k]*m[k][j] for k in range(3)) for j in range(3)) for i in range(3))
    return out
def inv(m): return tuple(zip(*m))
def at(m, v): return tuple(sum(m[i][k]*v[k] for k in range(3)) for i in range(3))
def cross(a, b): return (a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0])
def dot(a, b): return sum(x*y for x, y in zip(a, b))
def norm(v): n = math.sqrt(dot(v, v)); return tuple(x/n for x in v)
def about(axis, angle):                                     # Rodrigues
    x, y, z = norm(axis); c, s = math.cos(angle), math.sin(angle); d = 1-c
    return ((c+x*x*d, x*y*d-z*s, x*z*d+y*s), (y*x*d+z*s, c+y*y*d, y*z*d-x*s), (z*x*d-y*s, z*y*d+x*s, c+z*z*d))
def turn(m):                                                # axis and angle of a rotation
    v = (m[2][1]-m[1][2], m[0][2]-m[2][0], m[1][0]-m[0][1]); s = math.sqrt(dot(v, v))/2; a = math.atan2(s, (m[0][0]+m[1][1]+m[2][2]-1)/2)
    if s >= 1e-7: return norm(v), a
    if a < 1: return (1., 0., 0.), 0.
    k = max(range(3), key=lambda i: m[i][i]); return norm(tuple(m[i][k]+(i == k) for i in range(3))), math.pi          # half a turn: m+1 = 2 axis axis^T
def part(m, k): axis, a = turn(m); return about(axis, a*k)  # that share of the turn
def to(a, b):                                               # the shortest turn from direction a to b
    c = cross(a, b); s = math.sqrt(dot(c, c)); return ONE if s < 1e-9 else about(c, math.atan2(s, dot(a, b)))
def quat(m):
    q = [math.sqrt(max(0., 1+a*m[0][0]+b*m[1][1]+c*m[2][2]))/2 for a, b, c in ((1, -1, -1), (-1, 1, -1), (-1, -1, 1), (1, 1, 1))]; k = max(range(4), key=lambda i: q[i])
    x, y, z = ((m[2][1]-m[1][2], m[0][2]-m[2][0], m[1][0]-m[0][1]) if k == 3 else [m[k][i]+m[i][k] for i in range(3)])
    w = m[(k+2) % 3][(k+1) % 3]-m[(k+1) % 3][(k+2) % 3]; f = 1/(4*q[k])
    return [x*f, y*f, z*f, q[3]] if k == 3 else [q[k] if i == k else (x, y, z)[i]*f for i in range(3)]+[w*f]
def matrix(q):
    x, y, z, w = (v/math.sqrt(dot(q, q)) for v in q)
    return ((1-2*(y*y+z*z), 2*(x*y-z*w), 2*(x*z+y*w)), (2*(x*y+z*w), 1-2*(x*x+z*z), 2*(y*z-x*w)), (2*(x*z-y*w), 2*(y*z+x*w), 1-2*(x*x+y*y)))
def euler(x, y, z): return mul(about((0, 1, 0), math.radians(y)), about((1, 0, 0), math.radians(x)), about((0, 0, 1), math.radians(z)))
def off(a, b): return math.degrees(turn(mul(inv(a), b))[1])

# ---- an arm. Angles in degrees: outward and forward swing of the upper arm, inward twist, bend of the elbow
def arm(angles, side):
    """the upper arm seen from the chest, and the forearm seen from the upper arm"""
    outward, forward, inward, bend = (math.radians(a) for a in angles); left = -1. if side else 1.; down = (0., -1., 0.)
    swing = math.hypot(outward, forward); where = (left*outward/swing, 0., -forward/swing); along = tuple(math.cos(swing)*d+math.sin(swing)*w for d, w in zip(down, where))
    front = (-left*math.sin(inward), 0., -math.cos(inward))          # where the bent forearm of the hanging arm points
    lift = to(down, along); x, front = along, at(lift, front); y = cross(x, front); z = cross(x, y)          # the bend turns bone X away from bone Z: it points to the front
    return tuple(zip(x, y, z)), about((0, 1, 0), bend)
MOST = math.radians(80)                                     # the armour links of the shoulder go no farther from the arm (kArmour)
def helpers(ref, root, upper, fore, own=False):
    """the helper bones of one arm for these three rotations; ref: the reference rotations by short name.
    All seen from the arm joint, as turns away from the reference: T the swing of the upper arm, C what its root adds, D from C to T"""
    x = (1., 0., 0.); u0, u = mul(ref['root'], ref['upper']), mul(root, upper); c = mul(root, inv(ref['root'])); t = to(at(u0, x), at(u, x)); d = mul(inv(c), t)
    assert not own or turn(d)[1] < MOST, 'a pose of the animations never needs more than that: what the root adds could not be read back from it'
    if turn(d)[1] > MOST: d = part(d, MOST/turn(d)[1]); c = mul(t, inv(d))
    link = lambda turned, k: mul(inv(u), turned, u0, ref[k])
    return {'twist': link(t, 'twist'), 'upperA': link(mul(c, part(d, .5)), 'upperA'), 'upperB': link(mul(c, part(d, .25)), 'upperB'),
            'clavicleA': mul(part(d, .5), ref['clavicleA']), 'clavicleB': mul(part(d, .25), ref['clavicleB']), 'elbow': mul(ref['elbow'], part(mul(inv(fore), ref['fore']), .5))}
NAMES = {'root': 'Root_%s_UpperArm', 'upper': '%s_UpperArm', 'fore': '%s_ForeArm', 'twist': '%s_UpArmTwist', 'upperA': '%s_UpArmEX_A', 'upperB': '%s_UpArmEX_B',
         'clavicleA': '%s_ClavicleEX_A', 'clavicleB': '%s_ClavicleEX_B', 'elbow': '%s_Elbow'}

def sample(path):
    rows = {}
    for l in open(path, encoding='utf-8'):
        w = l.split()
        if w and w[0] == 'bone': v = list(map(float, w[3:])); rows[w[1]] = [matrix(v[4*i:4*i+4]) for i in range(4)]
    for side in 'LR':
        ref = {k: rows[n % side][0] for k, n in NAMES.items()}
        for p in (1, 2, 3):
            h = helpers(ref, *(rows[NAMES[k] % side][p] for k in ('root', 'upper', 'fore'))); print(side, 'pose', p-1, ' '.join('%s %.2f' % (k, off(m, rows[NAMES[k] % side][p])) for k, m in h.items()))

# ---- the made-up AC: three poses, the angles of its arms in degrees (left, right). Left and right differ everywhere.
POSES = (((18, -15, -10, 60), (22, -8, -6, 72)),            # both arms hang
         ((12, 95, 6, 30), (26, 12, -15, 64)),              # the left arm is stretched out
         ((14, 84, 2, 45), (9, 72, 9, 36)))                 # both are
REST = ((8, 4, 3, 50), (11, -3, -5, 56))                    # the reference pose
ROOT = (((0, 0, 0), (4, -3, 2)), ((-17, -2, 24), (3, 8, -5)), ((4, -7, 24), (23, 18, 4)))     # what the root of the arm adds in each pose, seen from the arm joint
WAVE = (20, 80, -20, 100)                                   # where the test takes the arms
LINKS = {'L': ['Made_L_Link'], 'R': ['Made_R_Link', 'Made_R_Plate']}; WRIST = {'L': ['Made_L_Wrist'], 'R': ['Made_R_Wrist', 'Made_R_Grip']}
def some(i, k, most): return tuple(most*(((i*37+k*53+n*71) % 101)/50.-1) for n in range(3))      # small turns without a meaning
def build():
    rows, where = [], {}
    def add(name, parent, ref, poses): where[name] = len(rows); rows.append((name, where.get(parent, -1), ref, poses)); return ref, poses
    def loose(name, parent, ref, most): n = len(rows); return add(name, parent, ref, [mul(ref, euler(*some(n, p, most))) for p in range(3)])
    loose('Made_Base', '', ONE, 0); loose('Made_Hip', 'Made_Base', euler(0, 90, 0), 25); loose('Made_Waist', 'Made_Hip', euler(-70, 0, 20), 12); loose('Spine1', 'Made_Waist', euler(15, -65, 100), 6)
    chest = mul(*(r[2] for r in rows)); loose('Made_Neck', 'Spine1', euler(10, 0, 0), 20); shoulders = loose('Made_Shoulders', 'Spine1', euler(80, 30, -45), 0); moved = [[None, None] for _ in range(3)]
    for side, s in enumerate('LR'):
        chain, last = [shoulders], 'Made_Shoulders'
        for n in LINKS[s]: chain.append(loose(n, last, euler(*((0, 180, 0) if n == 'Made_R_Link' else (170, 10, 0) if n == 'Made_R_Plate' else (5, -20, 35))), 4)); last = n
        chain.append(loose(f'{s}_ArmJoint', last, euler(0, 6, 0), 0)); joint = f'{s}_ArmJoint'
        above = lambda p: mul(chest, *(c[0] if p < 0 else c[1][p] for c in chain))          # the arm joint, with the chest at rest
        whole, fore = arm(REST[side], side); ref = {'root': euler(0, 0, 180) if side else euler(3, 0, 0), 'fore': fore, 'elbow': euler(0, -25, 0), 'twist': euler(2 if side else 0, 0, 0),
            'upperA': euler(0, 0, 4), 'upperB': euler(0, 3, -5), 'clavicleA': euler(12, -4, 80), 'clavicleB': euler(-9, 6, 75)}
        ref['upper'] = mul(inv(mul(above(-1), ref['root'])), whole); poses = []
        for p in range(3):
            root = mul(euler(*ROOT[p][side]), ref['root']); whole, fore = arm(POSES[p][side], side); upper = mul(inv(mul(above(p), root)), whole); poses.append({'root': root, 'upper': upper, 'fore': fore, **helpers(ref, root, upper, fore, True)})
            whole, fore = arm(WAVE, side); moved[p][side] = helpers(ref, root, mul(inv(mul(above(p), root)), whole), fore)
        one = lambda k, parent: add(NAMES[k] % s, parent, ref[k], [q[k] for q in poses])
        one('clavicleA', joint); one('clavicleB', joint); one('root', joint); one('upper', NAMES['root'] % s); one('fore', NAMES['upper'] % s); fore = NAMES['fore'] % s; one('elbow', fore)
        for n, a in (('ForeArmTwist', 0), ('HandTwist', 85)): r = euler(a, 0, 0); add(f'{s}_{n}', fore, r, [mul(r, euler((9, -24, 31)[p]*(-1 if side else 1), 0, 0)) for p in range(3)])
        last = fore
        for n in WRIST[s]: loose(n, last, euler(-60, 20, 10), 8); last = n
        loose(f'{s}_Hand', last, euler(40, -70, 25), 40); loose(f'Made_{s}_Tool', f'{s}_Hand', euler(0, 15, 0), 10)
        for k in ('upperA', 'upperB', 'twist'): one(k, NAMES['upper'] % s)
    return rows, moved
def text():
    rows, moved = build(); f = lambda q: '{'+','.join('%.7ff' % (round(v, 7)+0.) for v in q)+'}'
    def rot(m, minus=False): q = quat(m); n = math.sqrt(dot(q, q)); return f([(-v if minus else v)/n for v in q])      # q and -q are the same turn: both occur
    out = ['// Written by tools/arm_bones.py: a made-up skeleton with the names that ac6_arms.hpp looks for, three made-up poses of it, and what that', '// script computes for them on its own way. Nothing here comes from the game.', '#pragma once',
           'struct Row { const char* name; int parent; Rot reference, pose[3]; };', 'constexpr Row kMadeBones[] = {']
    out += ['    {"%s",%d,%s,{%s}},' % (n, p, rot(r), ','.join(rot(m, (i*5+k*3) % 7 < 3) for k, m in enumerate(ms))) for i, (n, p, r, ms) in enumerate(rows)]
    angle = lambda a: '{'+','.join('%.7ff' % math.radians(v) for v in a)+'}'
    out += ['};', '// The arms in these poses: left, right. Outward, forward, inward, bend.', 'constexpr at::Angles kMadeAngles[3][2] = {'] + ['    { %s, %s },' % tuple(map(angle, p)) for p in POSES]
    out += ['};', '// Where the helper bones belong when an arm goes from each pose to %s degrees: the order of kHelpers in the test.' % (WAVE,), 'constexpr Rot kMadeMoved[3][2][6] = {']
    out += ['    { %s },' % ', '.join('{'+','.join(rot(moved[p][s][k]) for k in ('twist', 'upperA', 'upperB', 'clavicleA', 'clavicleB', 'elbow'))+'}' for s in (0, 1)) for p in range(3)]+['};']
    return '\n'.join(out)+'\n'
if __name__ == '__main__':
    if len(sys.argv) == 2 and not sys.argv[1].startswith('-'): Path(sys.argv[1]).write_bytes(text().encode('utf-8'))
    elif len(sys.argv) != 3: sys.exit(__doc__)
    elif sys.argv[1] == '--sample': sample(sys.argv[2])
    elif sys.argv[1] == '--check':
        if Path(sys.argv[2]).read_text(encoding='utf-8') != text(): sys.exit(f'{sys.argv[2]} is not what this script writes')
        print('ok')
    else: sys.exit(__doc__)
