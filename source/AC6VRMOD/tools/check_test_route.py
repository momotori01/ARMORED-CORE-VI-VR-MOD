"""Offline replay of a reviewed manual AC TEST entry. No input or game access.

Supply six visually checked image numbers in order. The labels are observations
of visible selections, never inferred button presses. The reference session
can be different. Using the replay itself is a calibration, not validation of
another run. Output contains frame numbers and metrics only.
"""
import argparse
import csv
from collections import Counter
from dataclasses import dataclass
import json
import math
from pathlib import Path
import sys

import numpy as np
from PIL import Image


NAMES = ('garage_design', 'design_assembly', 'assembly_rb', 'question_no',
         'question_yes', 'training_hud')
GARAGE, DESIGN, ASSEMBLY, NO, YES, HUD = NAMES
BLACK, UNKNOWN = 'black', 'unknown'

# Smaller independent landmarks at the manual recorder's native 640x360.
# No player text, image templates or game assets are bundled.
TITLE = (29, 15, 55, 11)
PROMPT = (288, 158, 65, 21)
CHOICES = ((245, 189, 25, 16), (372, 189, 25, 16))
REGIONS = {
    GARAGE: (TITLE, (48, 45, 62, 14)),
    DESIGN: (TITLE, (178, 45, 63, 14)),
    ASSEMBLY: ((32, 17, 84, 12), (54, 66, 72, 16), (158, 341, 45, 11)),
    NO: (PROMPT, *CHOICES),
    YES: (PROMPT, *CHOICES),
    HUD: ((39, 285, 20, 12), (39, 305, 92, 14), (94, 320, 27, 14), (520, 325, 85, 12)),
}


def crop(a, box):
    x, y, w, h = box
    return a[y:y+h, x:x+w]


def similar(a, b):
    """Normalized brightness correlation, rejecting flat and faded patches."""
    x = a.mean(2).ravel()
    y = b.mean(2).ravel()
    if min(x.max(), y.max()) < 160 or min(x.std(), y.std()) < 7:
        return 0.
    x -= x.mean()
    y -= y.mean()
    return float((x @ y) / (np.linalg.norm(x)*np.linalg.norm(y)))


def old_pixels(a, b):
    """Replay the previous RGB check on a crop scaled down 3x in both axes.

    This measures sensitivity to a reviewed region. It cannot reproduce the
    full-resolution, near-immediate live freshness check from sampled previews.
    """
    v = a.sum(axis=2)
    change = np.abs(a.astype(np.int16)-b).sum(axis=2) > 75
    return ((v > 495).sum()*9 >= 64 and (v < 360).sum()*9 >= 64
            and change.sum()*200 <= change.size)


OLD = {
    GARAGE: ((33, 42, 81, 21),),
    DESIGN: ((168, 44, 68, 18),),
    ASSEMBLY: ((34, 65, 93, 15), (159, 341, 45, 11)),
}


def selected(a, name):
    if name in (NO, YES):
        left = np.median(crop(a, (205, 189, 95, 15)))
        right = np.median(crop(a, (335, 189, 95, 15)))
        return (a.mean() < 25 and max(left, right) > 125 and
                (left-right if name == YES else right-left) > 42)
    if name == HUD:
        return True
    patch = {GARAGE: (38, 45, 12, 13), DESIGN: (169, 45, 10, 13),
             ASSEMBLY: (40, 68, 10, 12)}[name]
    return np.median(crop(a, patch)) > 78


def identify(image, refs):
    if image.max() < 20:
        return BLACK
    found = []
    for name, regions in REGIONS.items():
        if selected(image, name) and all(
                similar(crop(image, box), crop(refs[name], box)) >= (.80 if name == HUD else .90)
                for box in regions):
            found.append(name)
    return found[0] if len(found) == 1 else UNKNOWN


@dataclass
class Route:
    state: str = 'waiting'
    previous: int = -1
    count: int = 0
    wait_since: int = 0
    hud_count: int = 0
    returned: bool = False

    def stop(self, why):
        self.state = 'stopped'
        raise ValueError(why)

    def observe(self, label, ms, fov):
        if self.state in ('stopped', HUD):
            self.stop('terminal state')
        if self.previous >= 0 and not 0 < ms-self.previous <= 1500:
            self.stop('missing or reordered observation')
        self.previous = ms
        if self.state == 'waiting':
            if label in (BLACK, UNKNOWN):
                return
            if label != GARAGE:
                self.stop('wrong initial menu')
        if self.state == YES and label != YES:
            if self.count < 2:
                self.stop('YES not held across two images')
            self.state = 'departure'
            self.wait_since = ms
        if self.state == 'departure':
            # A short return to ASSEMBLY while fading must not re-arm RB.
            if label == ASSEMBLY and not self.returned:
                self.returned = True
                return
            if label != BLACK:
                self.stop('missing loading transition')
            self.state = 'loading'
            return
        if self.state == 'loading':
            if ms-self.wait_since > 30000 or label not in (UNKNOWN, BLACK, HUD):
                self.stop('unexpected screen during load')
            if label == HUD:
                if fov is None or abs(fov-45.) >= .1:
                    self.stop('camera and HUD disagree')
                self.hud_count += 1
                if self.hud_count >= 2:
                    self.state = HUD
            else:
                self.hud_count = 0
            return
        if label not in NAMES[:-1] or fov is None:
            self.stop('unknown selection or missing camera')
        if abs(fov-(28. if label == GARAGE else 45.483)) > .15:
            self.stop('camera and menu disagree')
        if label != self.state:
            if self.state != 'waiting':
                if NAMES.index(label) != NAMES.index(self.state)+1:
                    self.stop('unexpected menu order')
                if self.state != NO and self.count < 2:
                    self.stop('unstable menu')
            self.state, self.count = label, 0
        self.count += 1


def image_at(folder, index):
    path = folder / f'manual-{index:04d}.ppm'
    with Image.open(path) as im:
        if im.size != (640, 360) or im.mode != 'RGB' or im.format != 'PPM':
            raise ValueError('unexpected preview format')
        return np.asarray(im)


def tsv(folder, name):
    with (folder / (name+'.tsv')).open(encoding='utf-8-sig', newline='') as f:
        yield from csv.DictReader(f, delimiter='\t')


def camera(row):
    if row['valid'] == '0':
        return None
    if (row['valid'], row['reads'], row['writes']) != ('1','1','1'):
        raise ValueError('invalid camera counts')
    data = np.array([float(row[key]) for key in
                     'px py pz rx ry rz ux uy uz fx fy fz verticalRad'.split()])
    axes = data[3:12].reshape(3,3)
    if (not np.isfinite(data).all() or not 0.1 < data[-1] < 3.14
            or not np.allclose(axes @ axes.T, np.eye(3), atol=.002)
            or np.linalg.det(axes) < .998):
        raise ValueError('invalid camera pose')
    return math.degrees(data[-1])


def exemplars(reference, indices):
    if len(indices) != len(NAMES) or sorted(set(indices)) != indices or min(indices) < 1:
        raise ValueError('need six distinct ordered reference images')
    refs = {name:image_at(reference, n) for name,n in zip(NAMES, indices)}
    for name, arr in refs.items():
        if identify(arr, refs) != name:
            raise ValueError('ambiguous reference for '+name)
    return refs


def inspect_labels(folder, refs):
    """Independent visual-only cross-check. No transition or input is inferred.

    Prior inspection runs have 1920x1080 pixels but no manual camera timeline.
    Sample the central pixel in each 3x3 cell. Report all frames, even after a
    mismatch, as separate examples rather than continuing a rejected route.
    """
    counts = Counter()
    sequence = []
    for n, path in enumerate(sorted(folder.glob('inspect-???.ppm')), 1):
        if path.name != f'inspect-{n:03d}.ppm':
            raise ValueError('gap in inspection photos')
        with Image.open(path) as im:
            if im.size != (1920,1080) or im.mode != 'RGB' or im.format != 'PPM':
                raise ValueError('unexpected inspection format')
            label = identify(np.asarray(im)[1::3,1::3], refs)
        counts[label] += 1
        if not sequence or sequence[-1]['label'] != label:
            sequence.append(dict(first=n, label=label))
    if not counts:
        raise ValueError('no inspection photos')
    return dict(labels=counts, runs=sequence)


def verified_images(folder, refs, origin, poses):
    previous_qpc = 0
    previous_frame = 0
    previous_ticket = 0
    for n, r in enumerate(tsv(folder, 'manual-frames'), 1):
        stamp = [int(r[k]) for k in ('coreFrame','ticket','qpc','clockMs')]
        core, ticket, qpc, clock = stamp
        meta = (folder/f'manual-{n:04d}.txt').read_text('ascii').splitlines()
        pose = poses.get(r['coreFrame'])
        ms = int(r['ms'])
        if (int(r['image']) != n or list(map(int,meta)) != stamp or not pose
                or any(pose[k]!=r[k] for k in ('frame','ms','qpc','coreFrame'))
                or ms < 0 or int(r['frame']) < 0
                or core != int(origin['coreFrame'])+int(r['frame'])
                or clock != int(origin['clockMs'])+ms
                or not 0 <= ticket-clock <= 6500 or ticket <= previous_ticket
                or qpc <= previous_qpc or core <= previous_frame):
            raise ValueError(f'image {n} missing, stale or unmatched')
        previous_qpc, previous_frame, previous_ticket = qpc, core, ticket
        fov = camera(pose)
        arr = image_at(folder, n)
        label = identify(arr, refs)
        yield n, core, ms, fov, label, arr


def recorded_presses(folder, origin, poses, end):
    """Require complete neutral, press, release streams through both HUD images."""
    buttons = 'R3 L3 RB LB A B X Y up down left right start back'.split()
    presses = []
    active = None
    previous = None
    if not (folder/'manual-steam.tsv').is_file():
        raise ValueError('missing manual-steam.tsv, no recorded input evidence')
    for r in tsv(folder, 'manual-steam'):
        core, ms, qpc = (int(r[k]) for k in ('coreFrame','ms','qpc'))
        pose = poses.get(r['coreFrame'])
        if (r['phase'] != 'menu' or r['status'] != 'ok' or r['phase_ms'] != r['ms']
                or core != int(origin['coreFrame'])+int(r['frame']) or qpc <= 0 or ms<0
                or not pose or any(pose[k] != r[k] for k in ('frame','ms','qpc'))
                or None in r or any(r[b] not in ('0','1') for b in buttons)
                or any(not abs(float(r[k])) <= .36 for k in ('LX','LY','RX','RY'))):
            raise ValueError('unverified menu sample')
        held = [b for b in buttons if r[b] == '1']
        key = held[0] if held else None
        if (len(held) > 1 or (active and key and active != key)
                or (not previous and key) or (previous and (
                    core != previous[0]+1 or qpc <= previous[2] or
                    not 0 <= ms-previous[1] <= (100 if active or key else 250)))):
            raise ValueError('ambiguous or interrupted input')
        if active or key:
            if camera(pose) is None or (not active and camera(poses[str(previous[0])]) is None):
                raise ValueError('missing camera at press')
            if not active:
                start, down = core, ms
            if not key:
                if not 0 < ms-down <= 1000:
                    raise ValueError('invalid press duration')
                presses.append((active,start,core,down,ms))
        previous, active = (core,ms,qpc), key
        if core == end:
            if not held:
                return presses
            break
    raise ValueError('incomplete menu input')


def recorded_route(folder, refs, origin, poses, images):
    # This is a retrospective association, never a source of commands or
    # substitute observations for Route. UNKNOWN stays UNKNOWN.
    shots = []
    for n, core, ms, fov, label, arr in images:
        if shots and not 0 < ms-shots[-1][2] <= 1500:
            raise ValueError('missing or reordered observation')
        transient = None
        if label == UNKNOWN and fov is not None:
            if (abs(fov-28.) <= .15 and selected(arr,GARAGE) and
                    similar(crop(arr,TITLE),crop(refs[GARAGE],TITLE)) >= .90):
                transient = 'garage during press'
            elif abs(fov-45.483) <= .15 and arr.max() < 160 and all(
                    crop(arr,b).mean(2).std() >= 7 and
                    np.corrcoef(crop(arr,b).mean(2).ravel(),crop(refs[ASSEMBLY],b).mean(2).ravel())[0,1] >= .90
                    for b in REGIONS[ASSEMBLY]):
                transient = 'fade after release'
        shots.append((n,core,ms,fov,label,transient))
        if label == HUD and len(shots)>1 and shots[-2][4] == HUD:
            break
    else:
        raise ValueError('missing HUD pair')

    presses = recorded_presses(folder,origin,poses,core)
    plan = [(GARAGE,'A'),(DESIGN,'A'),(ASSEMBLY,'RB'),(NO,'left'),(YES,'A')]
    if any(p[0]=='LB' for p in presses):
        plan.insert(2,(ASSEMBLY,'LB'))
    if [p[0] for p in presses] != [k for _,k in plan]:
        raise ValueError('unexpected recorded buttons')
    observations, unresolved = [], []
    i = 0
    while i<len(shots) and shots[i][4] in (UNKNOWN, BLACK):
        i += 1
    for j, ((expected,key),(_,start,release,down,up)) in enumerate(zip(plan,presses)):
        begin = i
        while i<len(shots) and shots[i][1]<start:
            num,_,t,angle,state,_ = shots[i]
            if state != expected or angle is None or abs(angle-(28 if state==GARAGE else 45.483))>.15:
                raise ValueError(f'image {num}: unconfirmed selection before {key}')
            i += 1
        needed = 2 if expected in (GARAGE,DESIGN) or (expected==ASSEMBLY and plan[j-1][0]!=ASSEMBLY) else 1
        if (i-begin < needed or
                not 0 <= down-shots[i-1][2] <= 1500 or
                (j and shots[begin][2]-presses[j-1][4] > 1500)):
            raise ValueError('missing timely selection before '+key)
        if observations:
            observations[-1]['after'] = shots[begin][0]
        observations.append(dict(key=key, before=shots[i-1][0], down_ms=down, up_ms=up,
                                 stable_images=i-begin))
        if not j and i<len(shots) and shots[i][1]<release and shots[i][5]=='garage during press':
            unresolved.append(shots[i][0])
            i += 1
        if i>=len(shots) or shots[i][1]<release:
            raise ValueError('unresolved selection during press')
    if shots[i][5]=='fade after release':
        unresolved.append(shots[i][0])
        i += 1
    elif shots[i][4]==ASSEMBLY and shots[i][3] is not None and abs(shots[i][3]-45.483)<=.15:
        i += 1
    if i>=len(shots) or shots[i][4]!=BLACK or shots[i][2]-up>2000:
        raise ValueError('missing black after confirmation')
    observations[-1]['after'] = shots[i][0]
    route = Route(state='loading',wait_since=up)
    for _,_,t,angle,state,_ in shots[i:]:
        route.observe(state,t,angle)
    return dict(result='recorded', eligible_for_input=False, checked=n, observations=observations,
                unresolved_images=unresolved, black=shots[i][0], hud=[n-1,n])


def replay(folder, reference, indices, recorded_inputs=False):
    refs = exemplars(reference, indices)
    origin, = tsv(folder, 'menu-origin')
    poses = {}
    for r in tsv(folder, 'manual-camera'):
        if r['coreFrame'] in poses:
            raise ValueError('duplicate camera frame')
        poses[r['coreFrame']] = r
    images = verified_images(folder,refs,origin,poses)
    if recorded_inputs:
        return recorded_route(folder,refs,origin,poses,images)
    route = Route()
    transitions = []
    stats = {k:dict(other_samples=0, rgb_match=0) for k in OLD}
    for n,core,ms,fov,label,arr in images:
        if label in OLD and not (folder.resolve()==reference.resolve() and n in indices):
            info = stats[label]
            info['other_samples'] += 1
            info['rgb_match'] += int(all(old_pixels(crop(refs[label], b), crop(arr, b)) for b in OLD[label]))
        before = route.state
        try:
            route.observe(label, ms, fov)
        except ValueError as e:
            raise ValueError(f'image {n}: {e}') from None
        if before != route.state:
            transitions.append(dict(image=n, frame=core, ms=ms, state=route.state))
        if route.state == HUD:
            return dict(result='observed', same_session_reference=folder.resolve()==reference.resolve(),
                        checked=n, transitions=transitions, scaled_rgb_comparison=stats)
    raise ValueError('incomplete route')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('session', type=Path)
    parser.add_argument('--reference', type=Path)
    parser.add_argument('--recorded-inputs', action='store_true',
                        help='offline evidence only, never authorizes input; requires manual-steam.tsv')
    parser.add_argument('--prior', type=Path, action='append', default=[],
                        help='optional 1920x1080 inspection session for image labels only, repeatable')
    parser.add_argument('--examples', type=int, nargs=6, required=True,
                        help='reviewed frames: '+' '.join(NAMES))
    args = parser.parse_args()
    try:
        source = args.reference or args.session
        report = replay(args.session, source, args.examples, args.recorded_inputs)
        if args.prior:
            refs = exemplars(source, args.examples)
            report['prior_images_only'] = [inspect_labels(p,refs) for p in args.prior]
        print(json.dumps(report, indent=2))
    except (OSError, ValueError, TypeError, KeyError, csv.Error) as e:
        reason = str(e) if isinstance(e,ValueError) else type(e).__name__
        print(json.dumps(dict(result='stop', reason=reason)), file=sys.stderr)
        sys.exit(1)
