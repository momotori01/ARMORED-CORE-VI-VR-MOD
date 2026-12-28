"""Check stock keys and the four orange rockers beside the left lever.

Run python -I tools/check_reach.py. Distances in mm. Both levers at rest.
Use the glove mesh and conservative sleeve envelopes for lever clearance.
"""
from math import atan2, cos, degrees, dist, hypot, isfinite, sin
from pathlib import Path
import re
import struct

ROOT = Path(__file__).resolve().parents[1]


# What StartDeck::move does to the drawn cabin: triangles, and millimetres sideways and ahead.
DECK = (ROOT/"src/start_deck.hpp").read_text(encoding="utf-8")
MOVED = [(int(a),int(b),float(x)*1000,float(z)*1000) for a,b,x,z in
         re.findall(r"\{(\d{5}),(\d{5}),\d,(-?[.\d]+)f,(-?[.\d]+)f\}",DECK)]


# GEN, ACS and FCS stand up while they are off (Ignition::tabAngle): their triangles, and the turn about their rod. The shader has the same.
_SRC = (ROOT/"src/ignition.hpp").read_text(encoding="utf-8")
TABS = range(25999,26377)
ROD = tuple(1000*float(v) for v in re.search(r"tabRod\[2\]=\{([.\d]+)f,([.\d]+)f\}",_SRC).groups())
UP = float(re.search(r"tabAngle=([.\d]+)f",_SRC)[1])
if float(re.search(r"angle=k<3u\?([.\d]+)\*\(1-t\)",(ROOT/"src/cockpit.cpp").read_text(encoding="utf-8"))[1]) != UP:
    raise SystemExit("the tabs of the shader do not stand as those of Ignition do")


def layout():
    def numbers(row):
        return tuple(float(x.strip().rstrip("f")) for x in row.split(",") if x.strip())

    def array(src,name):
        block = re.search(rf"\b{name}\s*\[\w*\]\s*=\s*\{{(.*?)\}}\s*;",src,re.S)
        if not block:
            raise ValueError(f"missing {name}")
        rows = re.findall(r"\{([^{}]+)\}",block[1])
        return [numbers(row) for row in rows] if rows else numbers(block[1])

    cases = (ROOT/"tests/pilot_cases.hpp").read_text(encoding="utf-8")
    directions = array(cases,"reachDirection")
    offsets = array(cases,"reachLean")
    # AuxSwitches shares the two scan cap centres and travel axis with ScanPanel.
    panel = (ROOT/"src/scan_panel.hpp").read_text(encoding="utf-8")
    def scan_vector(name):
        match = re.search(rf"\bconstexpr\s+Vec\s+{name}\s*(\{{[^{{}}]+\}})\s*;", panel)
        if not match:
            raise ValueError(f"missing ScanPanel::{name}")
        return match[1]

    # Widths by name: "static constexpr float tabSide=.0099f+PushSpot::seam,.." of the header; seam and round are those of finger_feel.hpp, which the
    # PushSpot of finger_push.hpp takes over. As numbers, as the compiler has them. A name that is not known stays, and the row does not count.
    def named(src):
        def floats(text):
            return dict(re.findall(r"[ ,](\w+)=([^,;]+)(?=[,;])","".join(re.findall(r"\bconstexpr float( [^;]*;)",text))))
        feel,push = (floats((ROOT/"src"/f).read_text(encoding="utf-8")) for f in ("finger_feel.hpp","finger_push.hpp"))
        for name,value in floats(src).items():
            terms = [push.get(t[10:],t) if t.startswith("PushSpot::") else t for t in value.split("+")]
            terms = [feel.get(t[12:],t) if t.startswith("fingerfeel::") else t for t in terms]
            if all(re.fullmatch(r"[.\d]+f",t) for t in terms):
                src = re.sub(rf"(?<![\w.:]){name}(?=[,}}])",f"{sum(numbers(','.join(terms))):.6f}f",src)
        return src

    # How far beside the middle a finger still means it: the narrowest way of the first row of each in `spots` (finger_push.hpp).
    # The later rows of a slot are other ways to work it. In aux_switches.hpp the keys come first, by their own names, and then the rockers
    # as Keys, Keys+1 ..: `rows` says what each of these is.
    def reaches(src,names,called={}):
        block = re.search(r"\bspots\{\{(.*?)\n    \}\};",src,re.S)
        if not block:
            raise ValueError("missing spots")
        rows = {}
        for name,sides in re.findall(r"\{(\w+(?:\+\d)?),(?:\w+\[\w+\]|ScanPanel::\w+|\{[^{}]*\}),(?:\w+\[\w+\]|ScanPanel::\w+|\{[^{}]*\}),((?:[.\d]+f,?){4})",block[1]):
            rows.setdefault(called.get(name,name),[]).append(min(numbers(sides)))
        if set(rows) != set(names):
            raise ValueError("spots do not match the slots")
        return rows

    # The keys of the right panel, top and bottom, and the rockers in the order of Slot. The slot `Scan` is the upper key.
    called = {"Detach":"Scan","Keys":"LeftArm","Keys+1":"RightArm","Keys+2":"LeftShoulder","Keys+3":"RightShoulder"}
    # A finger comes to these from above, past the right stick: desk_keys.cpp, finger_push.cpp and hand_stop.cpp check them.
    before_stick = ["DeskAccess","Auto","Repair"]
    slots = []
    for file,names in (("ignition","TabLeft TabPilot TabRight Arm Rdy BattLeft BattCentre BattRight Starter"),
                       ("aux_switches","Scan LeftArm RightArm LeftShoulder RightShoulder")):
        src = (ROOT/"src"/(file+".hpp")).read_text(encoding="utf-8")
        if file == "ignition":
            middles = re.search(r"at\[3\]=\{([^}]+)\}",DECK)[1].split(",")
            src = re.sub(r"StartDeck::at\[(\d)\]",lambda m: middles[int(m[1])],src)
            src = src.replace("StartDeck::pin",re.search(r"\bpin=([.\d]+f)",DECK)[1])
        extra = ["Tag",*before_stick] if file == "aux_switches" else []
        reach = reaches(named(src),names.split()+extra,called if extra else {})
        if file == "aux_switches":
            src = re.sub(r"\bScanPanel::(upper|lower|push)\b", lambda m: scan_vector(m[1]), src)
        slots.extend(zip(names.split(),array(src,"buttons"),array(src,"push"),[reach[n][0] for n in names.split()],strict=True))
    checks = list(zip(slots,directions,offsets,strict=True))
    # The lower key, ALLY TAG, shares the way to the upper one, LEVER DETACH.
    (_, _, push, _), direction, lean = next(c for c in checks if c[0][0] == "Scan")
    radius = reach["Tag"][0]
    lower = numbers(scan_vector("lower")[1:-1])
    checks.append((("AllyTag", lower, push, radius), direction, lean))
    return checks


def vertices(name, magic):
    # Read only the leading vertex stream. Skip textures and the closed grip.
    with (ROOT/"offline/addons"/(name+".ac6mesh")).open("rb") as f:
        tag, n = struct.unpack("<8sI", f.read(12))
        if tag != magic or not 0 < n <= 600000 or n % 3:
            raise ValueError(f"invalid {name} header")
        if name == "stick":
            f.read(4)  # the length of the closed grip
        data = f.read(36*n)
        if len(data) != 36*n:
            raise ValueError(f"truncated {name}")
    return struct.iter_unpack("<3f20xf", data)


def finger():
    # Open index, curl .15. As in cockpit.cpp and Ignition::fingertip, use
    # the distal seam as the tracking point. Both joints have full influence
    # here. Mirror the local X coordinate later for the left glove.
    def tip(x, y, z):
        a, b = -.40*1.25, -.40*1.02
        u = (y-409)*cos(a)-(z-28)*sin(a)+54
        v = (y-409)*sin(a)+(z-28)*cos(a)+24
        return ((53-u*sin(b)-v*cos(b))*.64, (97-x)*.64, (u*cos(b)-v*sin(b)+12)*.64)

    tx, ty, tz = tip(51.5, 451.01, 88.23)
    points = [tip(x,y,z) for x,y,z,part in vertices("glove", b"AC6GLV02")
              if part == 9 and x <= 105 and y-355+.48*max(z-4,0) >= 90]
    if not points or min(dist(p,(tx,ty,tz)) for p in points) > 1:
        raise ValueError("index seam missing from open glove")
    return tx,ty,tz


STICK = {1,3,12,13,14,15,*range(96,104)}  # the left one: 1, 12, 14, 96 to 98, 102


def cabin():
    stream = vertices("cockpit", b"AC6CAB03")
    a = .104719755  # controls.hpp, six degrees forward at rest
    c, s = cos(a), sin(a)
    faces = []
    drawn = [(tri,next(((x,z) for a,b,x,z in MOVED if a<=i<b),(0,0))) for i,tri in enumerate(zip(stream,stream,stream))]
    def stands(corner):
        x,y,z,part = corner
        dy,dz = y*1000-ROD[0],z*1000-ROD[1]
        return x,(ROD[0]+cos(UP)*dy-sin(UP)*dz)/1000,(ROD[1]+sin(UP)*dy+cos(UP)*dz)/1000,part
    for i in TABS:
        drawn[i] = (tuple(map(stands,drawn[i][0])),drawn[i][1])
    # The sticks as they are drawn: those of stick.ac6mesh, a bought model of its own, not the ones the cabin came with.
    if (ROOT/"offline/addons/stick.ac6mesh").exists():
        sticks = vertices("stick", b"AC6STK01")
        drawn = [case for case in drawn if case[0][0][3] not in STICK]+[(tri,(0,0)) for tri in zip(sticks,sticks,sticks)]
    else:
        print("stick.ac6mesh is not here: the new sticks are NOT checked, those of the cabin stand in for them")
    for tri,(aside,ahead) in drawn:
        face = []
        for x,y,z,part in tri:
            x,y,z = x*1000+aside,y*1000,z*1000+ahead
            if not all(map(isfinite, (x,y,z,part))):
                raise ValueError("non-finite cockpit vertex")
            if part in STICK:
                y,z = 499+c*(y-499)-s*(z-155),155+s*(y-499)+c*(z-155)
            face.append((x,y,z))
        # Broad phase, retaining long triangles that span the work area.
        bounds = tuple((min(v),max(v)) for v in zip(*face))
        faces.append((face,bounds,int(part)))
    return faces


def add(p,q):
    return tuple(a+b for a,b in zip(p,q))


def sub(p,q):
    return tuple(a-b for a,b in zip(p,q))


def scale(p,s):
    return tuple(a*s for a in p)


def unit(p):
    return scale(p,1/hypot(*p))


def dot(p,q):
    return sum(a*b for a,b in zip(p,q))


def cross(p,q):
    return (p[1]*q[2]-p[2]*q[1],p[2]*q[0]-p[0]*q[2],p[0]*q[1]-p[1]*q[0])


def first_hit(faces,start,end):
    # Two-sided segment/triangle test. Return part and distance from the end.
    direction = sub(end,start)
    x,y,z = map(min,start,end)
    X,Y,Z = map(max,start,end)
    best = 2
    part = None
    for tri,((l,r),(b,t),(n,f)),tag in faces:
        if r<x or l>X or t<y or b>Y or f<z or n>Z:
            continue
        a,u,v = tri
        u,v = sub(u,a),sub(v,a)
        h = cross(direction,v)
        det = dot(u,h)
        if abs(det)<1e-8:
            continue
        w = sub(start,a)
        i = dot(w,h)/det
        if not 0<=i<=1:
            continue
        q = cross(w,u)
        j = dot(direction,q)/det
        d = dot(v,q)/det
        if 0<=j<=1-i and 0<=d<=1 and d<best:
            best,part = d,tag
    return part,(1-best)*hypot(*direction)


def shoulder(lean,side,yaw):
    # Neutral seat height; mirrors Pilot::update before the reach assist.
    x,y,z = lean
    angle = .23*atan2(sin(yaw),max(.3,cos(yaw)))
    rise = max(0,y)
    lift = .85*rise*rise/(rise+35)
    slide = .15*lift
    height = .855+.060*rise/(rise+50)+min(0,y)*.00145
    vertical = unit((.70*x,480+.36*y,-169+.79*z-slide))
    front = unit(cross((cos(angle),0,-sin(angle)),vertical))
    hip = (.18*x,462+lift,-171+.12*z+slide)
    socket = add(scale(cross(vertical,front),side*202.785),scale(vertical,476.719*height))
    return add(hip,add(socket,scale(front,-49.944*.82)))


# First triangle of each 46-triangle island in CAB03, top to bottom.
ROCKERS = {"RightShoulder": (31408,225.80), "LeftShoulder": (31362,155.05),
           "RightArm": (31316,82.71), "LeftArm": (32616,9.58)}


def pointing_glove(tip):
    # Match cockpit.cpp's unlatched left glove with the other fingers curled.
    def smooth(t):
        t = max(0,min(1,t))
        return t*t*(3-2*t)

    xyz = []
    tx,ty,tz = tip
    for x,y,z,part in set(vertices("glove",b"AC6GLV02")):
        thumb = part==8
        u,v = (295,43) if thumb else (355-max(x-105,0)*.28,4)
        reach = y-u+.48*max(z-v,0)
        curl = (.15 if part==9 else .15+.85*.70/.8)-.55
        a = curl*(.38 if thumb else 1.02)*smooth((reach+10)/37)
        b = curl*(.12 if thumb else 1.25)*smooth((reach-48)/42)
        dy,dz = y-u-54,z-v-24
        dy,dz = dy*cos(b)-dz*sin(b)+54,dy*sin(b)+dz*cos(b)+24
        y,z = u+dy*cos(a)-dz*sin(a),v+dy*sin(a)+dz*cos(a)
        xyz.append(((z-57)*.64+tx,(97-x)*.64-ty,(y-343)*.64-tz))
    return xyz


def lever_planes(faces):
    # Lower bounds on the distance to the released lever, trigger and hat.
    # Projecting across XZ covers the entire vertical press and withdrawal.
    pts = {p for tri,_,tag in faces if tag in (1,12,14,96,97,98,102) for p in tri}
    planes = []
    for i in range(7):
        axis = (cos(i*.261799388),0,sin(i*.261799388))
        planes.append((axis,min(dot(p,axis) for p in pts)))
    return planes


def glove_gap(planes,glove,cap,right,up,forward):
    # The lateral offset is always outboard or zero after magnetic pull.
    gaps = []
    for axis,limit in planes:
        a,b,c = (dot(axis,v) for v in (right,up,forward))
        gaps.append(limit-dot(axis,cap)-max(a*x+b*y+c*z for x,y,z in glove))
    return max(gaps)


def between(p,p1,q,q1):
    # Pilot::between: from the second line to the first, the shortest way.
    u,v,w = sub(p1,p),sub(q1,q),sub(p,q)
    a,b,e,c,f = dot(u,u),dot(u,v),dot(v,v),dot(u,w),dot(v,w)
    d = a*e-b*b
    s = min(1,max(0,(b*f-c*e)/d)) if d>1e-3 else 0
    t = min(1,max(0,(b*s+f)/e))
    s = min(1,max(0,(b*t-c)/a))
    return sub(add(p,scale(u,s)),add(q,scale(v,t)))


def over_stick(socket,goal,hand,elbow):
    # Pilot::overStick for the left arm: how far the elbow turns up and outwards to take the forearm over the stick.
    foot,head = (-361,540,135),(-375,710,150)
    clamp = lambda x: min(1,max(0,x))
    off = min(clamp((dist(hand,(-385,661,121))-70)/70),clamp((goal[2]-60)/80))
    turn = inner = 0
    for k in range(8):
        gap = between(elbow(turn),goal,foot,head)
        if not k:
            inner = clamp((70+gap[0])/50)
        turn += .131*clamp((100-hypot(*gap))/30)
    return turn*off*off*(3-2*off)*inner*inner*(3-2*inner)


def rocker_arm_path(socket,cap,wrist,seat,planes,hand):
    # Solve to the sleeve ring as Pilot::update does, then bound each
    # segment by a capsule. Test seat intersections on the axes only.
    def gap(a,b,radius):
        return max(limit-max(dot(axis,a),dot(axis,b))-radius for axis,limit in planes)

    clearance = float("inf")
    for depth in range(-60,13,2):
        for lateral in (0,-3.6):
            goal = add(add(cap,wrist),(lateral,-depth,0))
            delta = sub(goal,socket)
            d = hypot(*delta)
            if not 14 <= d <= 534:
                raise ValueError("rocker requires additional torso motion")
            axis = unit(delta)
            bend = cross(unit(cross(axis,(-.48,-1,-.35))),axis)
            run = (277**2-264**2+d*d)/(2*d)
            out = cross(axis,bend)
            def joint(turn):
                way = add(scale(bend,cos(turn)),scale(out,sin(turn)))
                return add(socket,add(scale(axis,run),scale(way,(277**2-run**2)**.5)))
            elbow = joint(over_stick(socket,goal,add(goal,hand),joint))
            # The forearm bone extends 42 mm past the ring into the glove.
            end = add(goal,scale(unit(sub(goal,elbow)),42))
            if any(first_hit(seat,a,b)[0] is not None for a,b in ((socket,elbow),(elbow,end))):
                raise ValueError(f"arm centreline intersects seat at {depth} mm")
            clearance = min(clearance,gap(socket,elbow,80),gap(elbow,end,60))
    return clearance


def check_one(slot,direction,offset,faces,tip,glove,planes):
    name,centre,push,radius = slot
    p = scale(centre,1000)
    lean = scale(offset,1000)
    side = 1 if p[0]>0 else -1
    if abs(hypot(*push)-1)>.0001 or not 0<radius<.025 or dot(direction,push)<.4:
        raise ValueError(f"{name}: invalid push or approach")
    eye = add((0,1050,-280),lean)
    yaw = atan2(p[0]-eye[0],p[2]-eye[2])
    forward = unit(direction)
    right = unit(cross((0,1,0),forward))
    up = cross(forward,right)
    tx,ty,tz = tip
    wrist = add(scale(right,side*(30-tx)),add(scale(up,-ty),scale(forward,-tz-87)))
    problems = []
    rocker = name in ROCKERS
    start,end = sub(p,scale(push,60)),add(p,scale(push,2))
    part,remaining = first_hit(faces,start,end)
    if part not in (0,5) or abs(remaining-2)>1:
        problems.append(f"rest face part={part}, error={remaining-2:.2f} mm")
    if rocker:
        index,z = ROCKERS[name]
        if dist(p,(-467.18,521.2,z))>.1 or dist(push,(0,-1,0))>.0001 or abs(radius-.0137)>.00001:
            problems.append("wrong rocker order, contact, radius or direction")
        tag,contact = first_hit(faces[index:index+46],start,end)
        if tag!=0 or abs(contact-remaining)>.01 or abs(contact-2)>.25:
            problems.append("first contact is not on the intended orange rocker")

    def visible(origin,angle):
        axis = (cos(angle),0,-sin(angle))
        return sum(first_hit(faces,add(origin,scale(axis,s)),p)[1]<1 for s in (-32,32))

    neutral = visible((0,1050,-280),0)
    aimed = visible(eye,yaw)
    if aimed<2:
        problems.append("obstructed when aiming")
    # Check the distal finger and wrist centreline before the contact patch.
    for delta in (0,-6,6):
        q = add(p,scale(right,delta))
        hit,_ = first_hit(faces,add(q,wrist),sub(q,scale(forward,12)))
        if hit is not None:
            problems.append(f"approach blocked by part {hit}")
    ranges = []
    report = ""
    if rocker:
        seat = [face for face in faces if face[2]==2 and face[1][0][0]<-100]
        hand = glove_gap(planes,glove,p,right,up,forward)
        arm = float("inf")
    for angle in (0,yaw):
        socket = shoulder(lean,side,angle)
        if rocker:
            # The hand itself is 48 mm ahead of its cuff.
            arm = min(arm,rocker_arm_path(socket,p,wrist,seat,planes,add(scale(forward,48),scale(right,-10*side))))
        for travel in (-60,12):
            ranges.append(dist(socket,add(add(p,wrist),scale(push,travel))))
    if rocker:
        report = f", lever clearance >= {hand:.1f} mm glove / {arm:.1f} mm sleeve"
        if min(hand,arm)<=0:
            problems.append("left lever clearance not established")
    # Effective forearm to the sleeve ring is 264 mm. Pilot::update keeps
    # 6 mm in reserve and limits extra shoulder travel to 150 mm.
    assist = max(0,max(ranges)-534)
    if assist>150 or min(ranges)<14:
        problems.append("outside arm reach")
    print(f"{name}: yaw {degrees(yaw):+.1f}, lean {lean}, eyes neutral {neutral}/2 "
          f"aimed {aimed}/2, shoulder assist {assist:.1f} mm{report}", *problems)
    return not problems


def check():
    faces,tip = cabin(),finger()
    print(f"{len(faces)} triangles of the cockpit and its sticks")
    glove,planes = pointing_glove(tip),lever_planes(faces)
    results = [check_one(*case,faces,tip,glove,planes) for case in layout()]
    if not all(results):
        raise ValueError("review switch placement or approach")


if __name__ == "__main__":
    try:
        check()
    except (OSError,ValueError,struct.error) as error:
        raise SystemExit(f"Reach check failed: {error}")
