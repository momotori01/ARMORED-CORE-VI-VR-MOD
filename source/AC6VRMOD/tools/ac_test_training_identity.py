"""Replay only. Test one observed AC TEST 8070 -> 8070 + 1010 layout.

Upload generations identify buffers, not owners. Slot numbers are conditional
mesh references, not named bones. No pose, runtime identity or target export.
"""
import argparse
from collections import Counter
import csv
from itertools import groupby
import json
import math
from pathlib import Path
import re
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ac_test_actors as draws
import ac_test_actor_branches as branches
from ac_test_actor_branches import B4, B5, require, rigid

FLAGS = dict(training_only=True, owner_known=False, hypothesis_only=True, live_publish=False)
LAYOUTS = {layout: (model, lod) for model, levels in draws.PAIRS.items()
           for lod, pair in levels.items() for layout in pair}
# Observed pass counts, not a count of individuals. The low shadow pass shares
# the medium G-buffer pose. Do not accept a second G-buffer or a second pose.
PLAYER = {('8070', 'full'): (4, 1)}
SHAPES = [PLAYER | extra for extra in (
    {('1010', 'medium'): (2, 1), ('1010', 'low'): (1, 0)},
    {('1010', 'low'): (3, 1)})]


def stamp(folder, moving_seat=False):
    files = draws.snapshot(folder)
    names = ('AC6VR.log', 'core-b5-hypothesis.tsv', 'core-actors.tsv',
             'core-actors-b5.tsv', 'display.ac6hud')
    if moving_seat:
        names += ('view-timing.tsv', 'seat-probe.tsv')
    for name in names:
        s = (folder/name).stat()
        require(0 < s.st_size <= 128 << 20, 'invalid capture size')
        if name.endswith('.tsv'):
            with (folder/name).open('rb') as stream:
                stream.seek(-1, 2)
                require(stream.read() == b'\n', 'unfinished capture')
        files.append((s.st_size, s.st_mtime_ns))
    return files


def session(folder):
    require(re.fullmatch(r'ac-test-\d{8}-\d{6}-[1-9]\d*', folder.name), 'not an AC TEST capture')
    log = (folder/'AC6VR.log').read_text(encoding='utf8', errors='replace')
    created = re.findall(r'AC TEST directory created: (\S+)', log)
    accepted = re.findall(r'AC TEST (?:manual recording accepted image=\d+ frame=|'
                          r'recording accepted on image \d+ frame )(\d+)', log)
    require(created == [folder.name] and len(accepted) == 1, 'mixed or unaccepted recording')
    return int(accepted[0])


def generations(copies, bounds):
    known = draws.uploads(copies, bounds)
    sequence = sorted(known, key=lambda v: known[v][1])
    require(len(bounds) == 3 and [known[v][0] for v in sequence] == [8070, 8070, 1010],
            'expected one garage core, one reloaded core and one trainer')
    garage, player, trainer = sequence
    require(known[garage][1] < known[player][1] < known[trainer][1], 'ambiguous upload order')
    sizes = {key[2] for key in draws.UPLOADS}
    for row in copies:
        require(row['truncated'] == '0', 'partial upload log')
        if int(row['dst_size']) in sizes:
            require(int(row['dst']) in known and row['dst_heap'] == '1', 'unmatched core-sized upload')
    boxes = {int(r['dst']): tuple(float(r[p+'_'+a]) for p in ('min','max') for a in 'xyz')
             for r in bounds}
    require(boxes[garage] == boxes[player], 'garage and reloaded bounds differ')
    return known, garage, player, trainer


# AC TEST flat-seat trial. Repeated low shadows can accompany a single
# medium G-buffer pose. This exception never adds a new G-buffer or actor.
EXTRA = PLAYER | {('1010','medium'):(2,1), ('1010','low'):(2,0)}
TAIL = {('8070','full'):3, ('1010','medium'):1, ('1010','low'):1}


def extra_frames(folder):
    log=(folder/'AC6VR.log').read_text(encoding='utf8', errors='replace')
    rows = re.findall(r'AC TEST static seat frame=(\d+) elapsed=\d+ from=(\d+) next=(\d+) readAtSeat=(\d+)', log)
    if not rows:
        return set()
    start = int(rows[0][0])
    require(len(rows)>2 and start>0 and all(
        (int(f),int(src),int(nxt),int(read)) ==
        (start+i,start+i-1 if i else 0,int(i<len(rows)-1),int(i>0))
        for i,(f,src,nxt,read) in enumerate(rows)), 'fragmented static seat')
    # The second low pass starts on the draw following the first seat
    # read, and ends on the first restored view in the flat trial.
    return set(range(start+2,start+len(rows)+1))


def moving_events(log):
    # A final "next=1" can expire before its write. Only a confirmed from=k-1
    # and readAtSeat=1 can justify inspecting the low pass one draw later.
    require('AC TEST static seat frame=' not in log, 'mixed seat trials')
    events = {}
    for line in log.splitlines():
        if 'AC TEST moving seat frame=' not in line:
            continue
        match = re.search(r'AC TEST moving seat frame=(\d+) elapsed=(\d+) from=(\d+) next=([01]) readAtSeat=([01])$', line)
        require(match, 'malformed moving seat')
        frame, ms, source, arm, read = map(int, match.groups())
        require(frame > 0 and ms >= 4000 and (not arm or ms < 9000), 'moving seat window')
        if not events:
            require((source, arm, read) == (0, 1, 0), 'missing moving seat start')
        else:
            prev = next(reversed(events))
            require(frame == prev+1 and source == prev and read and events[prev][2] and
                    0 <= ms-events[prev][0] <= 100, 'fragmented moving seat')
        events[frame] = ms, source, arm
    require(len(events) > 1, 'no applied moving seat')
    return events


def moving_frames(folder):
    import ac_test_timing_join as timing
    events = moving_events((folder/'AC6VR.log').read_text(encoding='utf8', errors='replace'))
    cams = timing.cameras(folder/'manual-camera.tsv')
    views, _, _ = timing.read_views(folder/'view-timing.tsv', cams, target_camera=True)
    def indexed(name, field):
        result = {}
        with (folder/name).open(encoding='ascii', newline='') as f:
            for row in csv.DictReader(f, delimiter='\t', strict=True):
                k = int(row[field])
                require(k not in result and None not in row and None not in row.values(), 'bad moving seat row')
                result[k] = row
        return result
    probes = indexed('seat-probe.tsv', 'frame')
    manual = indexed('manual-camera.tsv', 'coreFrame')
    extra = set()
    for k, (ms, source, _) in events.items():
        require(k in views and views[k]['candidateSameFrame'] and cams[k]['ms'] == ms,
                'moving seat clock mismatch')
        if not source:
            continue
        p, c = probes[source], manual[k]
        require(p['valid'] == '1' and p['ownerKnown'] == '0' and p['model'] == '8070' and
                p['xrTime'] == '0' and float(p['unitsPerMetre']) == 1 and
                int(p['qpc']) == cams[source]['qpc'] and int(c['qpc']) == cams[k]['qpc'] and
                abs(float(c['verticalRad'])-.7853982) < .001, 'moving seat source mismatch')
        for axis in 'pruf':
            vec = [float(p[axis+d]) for d in 'xyz']
            require(math.dist(vec, [float(c[axis+d]) for d in 'xyz']) <= .0001,
                    'moving seat pose mismatch')
        require(abs(float(c['px'])) < 75 and abs(float(c['py'])-7.260576) < .035 and
                abs(float(c['pz'])-.323) < 1, 'moving seat outside trial range')
        extra.add(k+1)
    return extra


def sparse(draw, known, allow_extra=False, after_window=False):
    status, evidence = draws.classify(draw, known)
    require(status in ('unconfirmed', 'co_draw'), 'incomplete or ambiguous draw')
    seen, counts = {}, {}
    for key, vb, offset, _, _, first, *_ in draw.bindings:
        signature = offset, key[2], first, key[0]
        if signature not in LAYOUTS:
            continue
        model, lod = LAYOUTS[signature]
        require(vb in known and known[vb][0] == model and seen.setdefault(model, vb) == vb,
                'unknown or duplicate matching resource')
        pair = str(model), lod
        require(lod in evidence.get(model, ()) and
                counts.setdefault(pair, draw.counts[key]) == draw.counts[key], 'partial mesh pair')
    if 1010 in seen:
        shapes = SHAPES + ([EXTRA] if allow_extra else [])
        require((after_window and counts == TAIL) or
                any(counts == {k: v[0] for k, v in shape.items()} for shape in shapes),
                'unexpected co-draw multiplicity')
    elif seen:
        require(counts[('8070', 'full')] in (1, 2, 3, 4), 'unexpected player multiplicity')
    return seen, counts


class MissingPair(ValueError):
    def __init__(self, sample, frame, camera_ms, seen, following_draw):
        super().__init__('missing paired meshes in combat')
        self.context = dict(sample=sample, frame=frame, camera_ms=camera_ms,
                            seen_models=sorted(seen), follows_seat_read=following_draw)


def scan(folder, known, garage, player, trainer, camera, extra=(), single=()):
    last_camera = max(camera, default=0)
    frames, phases = {}, [[], [], []]
    deltas = []
    previous = 0
    with (folder/'core-draw.csv').open('rb') as stream:
        for draw in draws.samples(stream, closed=True):
            sample, frame, ms = draw.stamp
            require(previous < frame and 0 < sample <= 600 and ms >= 0, 'invalid draw order')
            previous = frame
            seen, shape = sparse(draw, known, frame in extra, bool(extra) and frame > last_camera)
            if frame in single:
                # Only the separate continuity audit may supply these exact frames.
                # An absent trainer must never be presented as paired evidence.
                require(frame in camera and frame in extra and phases[2] and
                        seen == {8070: player} and shape == {('8070', 'full'): 4},
                        'wrong single-draw generation or shape')
                deltas.append(ms-camera[frame])
                frames[frame] = sample, 3, shape
                continue
            if frame in camera:
                if 1010 not in seen:
                    raise MissingPair(sample, frame, camera[frame], seen, frame in extra)
                deltas.append(ms-camera[frame])
            if not seen:
                continue  # no identity inference during loading or occlusion
            phase = 2 if 1010 in seen else int(seen[8070] == player)
            require(not any(phases[phase+1:]) and (not phase or phases[phase-1]), 'role reversal')
            require(phase != 2 or seen == {8070: player, 1010: trainer}, 'wrong co-draw generations')
            require(phase or (seen == {8070: garage} and frame < known[player][1]), 'garage draw after reload')
            phases[phase].append((frame, ms))
            frames[frame] = sample, phase, shape
    require(len(deltas) >= 2 and max(deltas)-min(deltas) <= 100, 'draw and combat clocks disagree')
    require(all(len(p) >= 2 for p in phases), 'missing garage, solo or paired draws')
    before, after = phases[1][-1], phases[2][0]
    gap=after[1]-before[1]
    require(before[0] > known[trainer][1] and 0 < gap <= 1000,
            f'no adjacent solo to paired transition: 8070 alone F{before[0]}, '
            f'8070+1010 F{after[0]}, gap {gap} ms; require a solo sample after '
            f'trainer upload F{known[trainer][1]} and a paired sample within 1..1000 ms')
    return frames, before[0], after[0]


def hypotheses(folder, frames, diagnostics=None):
    matched, heights = {}, [[], []]
    with (folder/'core-b5-hypothesis.tsv').open(encoding='ascii', newline='') as stream:
        reader = csv.DictReader(stream, delimiter='\t', strict=True)
        require(reader.fieldnames and len(set(reader.fieldnames)) == len(reader.fieldnames), 'bad slot header')
        for f, group in groupby(reader, lambda r: int(r['frame'])):
            rows = list(group)
            require(f in frames and f not in matched and len(rows) == 4 and
                    {r['slot'] for r in rows} == branches.SLOTS['8070'], 'missing/duplicate garage slots')
            sample, phase, _ = frames[f]
            comparison = rows[0]['comparison']
            require(comparison in ('same-references', 'other-unresolved', 'different-references'),
                    'unknown selector')
            matched[f] = {}
            for r in rows:
                slot = r['slot']
                require(None not in r and None not in r.values() and int(r['sample']) == sample and
                        r['model'] == '8070' and r['refs'] == '26' and r['hypothesisOnly'] == '1'
                        and r['status'] == 'rigid' and r['comparison'] == comparison and
                        r['case0'] == 'in-range' and r['index0'] == slot, 'slot or sample changed')
                world, bone = rigid(r, B4), rigid(r, B5)
                matched[f][slot] = comparison, world + bone
                if comparison == 'same-references':
                    require(r['case1'] == 'in-range' and r['index1'] == slot, 'selector disagreement')
                    if phase < 2 and slot == '4':
                        heights[phase].append(sum((bone[i]-world[i])*world[6+i] for i in range(3)))
    # Compare the resting local offset only before co-draw. This value moves
    # during animations and is never used as a combat position or tracking key.
    resting = (len(heights[0]) >= 2 and max(heights[0])-min(heights[0]) < .01 and
               abs(heights[0][0]-2.172) < .01 and
               sum(abs(h-heights[0][0]) < .05 for h in heights[1]) >= 2)
    if diagnostics is None:
        require(resting, 'no resting slot continuity')
    else:
        diagnostics.update(resting_match=resting, garage_count=len(heights[0]),
                           reloaded_count=len(heights[1]),
                           within_50mm=sum(abs(h-heights[0][0]) < .05 for h in heights[1])
                                       if heights[0] else 0)
    return matched


def pair(actors, bones, tickets, reference, allow_extra=False):
    shape, positions = {}, {}
    for row in actors:
        m, lod = row['model'], row['lod']
        require((m, lod) not in shape and row['paired'] == row['valid'] == '1' and
                row['main'] == row['other'] == row['validB4'], 'ambiguous actor mesh')
        shape[m, lod] = int(row['main']), int(row['gbuffer'])
        pose = rigid(row, B4)
        require(positions.setdefault(m, pose) == pose, 'second pose for same model')
    require(shape in SHAPES or (allow_extra and shape == EXTRA), 'unobserved actor multiplicity')
    require(math.dist(positions['8070'][:3], positions['1010'][:3]) > .01, 'indistinguishable poses')
    states = {}
    for r in bones:
        m, slot = r['model'], r['slot']
        require((int(r['generation']), int(r['ticket'])) == tickets[m] and
                r['status'] == 'rigid' and slot == r['index'], 'wrong upload or matrix index')
        states[m] = r['comparison']
        if m == '8070' and reference is not None:
            comparison, values = reference[slot]
            require(comparison == states[m] and all(abs(x-y) <= .0001 for x,y in
                    zip(values, rigid(r, B4)+rigid(r, B5))), 'sparse/dense slot mismatch')
    require(states.keys() == tickets.keys(), 'missing actor')
    if 'different-references' in states.values():
        return 'rejected'
    return 'same_references' if set(states.values()) == {'same-references'} else 'unresolved'


def audit(folder, moving_seat=False):
    initial = stamp(folder, moving_seat)
    accepted = session(folder)
    known, garage, player, trainer = generations(list(draws.table(folder/'core-copy.csv')),
                                                list(draws.table(folder/'core-bounds.csv')))
    origin, start, end, cameras, _ = draws.timeline(folder, 'combat')
    require(origin > 0 and end-start in (30000, 180000), 'unexpected combat window')
    camera = {origin+f: t-start for f, (t, _) in cameras.items()}
    extra = moving_frames(folder) if moving_seat else extra_frames(folder)
    require(extra <= camera.keys(), "moving seat outside combat" if moving_seat else "static seat outside combat")
    frames, before, after = scan(folder, known, garage, player, trainer, camera, extra)
    reference = hypotheses(folder, frames)
    dense = branches.audit(folder)
    require(dense['hud_actor_frame'] and dense['paired_complete_frames'] == dense['actor_frames'],
            'unpaired recording')
    tickets = {'8070': (player, 2), '1010': (trainer, 3)}
    segments, counts, rejected = [], Counter(), []
    actors = branches.groups(folder/'core-actors.tsv', branches.ACTORS)
    slots = branches.groups(folder/'core-actors-b5.tsv', branches.BRANCHES)
    overlaps = 0
    repeated = []
    for n, ((f, rows), (g, bones)) in enumerate(zip(actors, slots, strict=True), 1):
        require(f == g and f >= max(after, accepted) and f in camera and
                int(rows[0]['sample']) == n, 'frame outside combat or missing samples')
        if f in frames:
            require({(r['model'], r['lod']):int(r['main']) for r in rows} == frames[f][2], 'sparse/dense LOD mismatch or different count')
        state = pair(rows, bones, tickets, reference.get(f), f in extra)
        if moving_seat and any(r['model'] == '1010' and r['lod'] == 'low' and
                               r['main'] == '2' and r['gbuffer'] == '0' for r in rows):
            repeated.append(f)
        overlaps += f in reference
        counts[state] += 1
        if state == 'rejected':
            rejected.append(f)
            continue
        if not segments or f != segments[-1][1]+1:
            segments.append([f, f])
        else:
            segments[-1][1] = f
    require(overlaps >= 2 and counts['same_references'] >= 2 and initial == stamp(folder, moving_seat),
            'insufficient or changing recording')
    result = dict(**FLAGS, status='training_candidates', garage_generation=garage,
                player_candidate=dict(model=8070, generation=player, ticket=2),
                trainer_candidate=dict(model=1010, generation=trainer, ticket=3),
                last_solo_sample_frame=before, first_co_draw_sample_frame=after,
                cross_checked_frames=overlaps, mesh_segments=segments,
                selector_counts=dict(counts), rejected_frames=rejected)
    if moving_seat:
        runs = []
        for k in repeated:
            if runs and runs[-1][1]+1 == k:
                runs[-1][1] = k
            else:
                runs.append([k, k])
        result['moving_seat'] = dict(verified_readbacks=len(extra), repeated_low_passes=len(repeated),
            repeated_low_ranges=runs, sparse_matches=sum(k in frames for k in repeated))
    return result


def gap_summary(first, sparse_frames, samples, seat):
    """The paired combat test remains rejected. Timing evidence has a narrower scope."""
    import ac_test_moving_seat as moving
    dense = {r['frame']: r for r in samples}
    require(dense and len(dense) == len(samples), 'duplicate continuity frames')
    single = {f for f, r in dense.items() if not r['paired']}
    missing = sorted(single & sparse_frames)
    require(missing and missing[0] == first['frame'] and first['seen_models'] == [8070] and
            dense[missing[0]]['ms'] == first['camera_ms'], 'different sparse gap')
    writes = {f for f, r in dense.items() if 'source' in r}
    rejected = set(seat['rejected'])
    verified = writes-rejected
    require(rejected <= writes and len(writes) == seat['writes'] and
            len(verified) == seat['verified'] and moving.runs(verified) == seat['verified_runs'] and
            all(dense[f]['source'] == f-1 and dense[f]['paired'] and
                dense.get(f-1, {}).get('paired') for f in verified), 'different seat observations')
    hud = seat['hud']
    frame = hud['frame'] if hud['synchronized_seat'] else None
    require(frame is None or frame in verified, 'HUD outside verified seat interval')
    return dict(scope='observed draws only', trainer_draw_absent=moving.runs(single),
                trainer_draw_absent_count=len(single), sparse_absent_frames=missing,
                paired_draws=moving.runs(dense.keys()-single),
                seat_writes=len(writes), seat_verified=moving.runs(verified),
                seat_rejected=moving.runs(rejected), seat_reasons=dict(Counter(seat['rejected'].values())),
                synchronized_hud_frame=frame, hud_immediately_before_gap=frame is not None and frame+1 in single,
                marker_approved=False, owner_known=False, live_publish=False)


def explain_gap(folder, first):
    # Separate diagnostics only. Never pass a missing model to the identity
    # selector as a valid pair or fill it in from a neighbouring frame.
    import ac_test_moving_seat as moving
    import ac_test_pose_continuity as continuity

    def snapshot():
        return stamp(folder, True), moving.stamps(folder), [
            (s.st_size, s.st_mtime_ns, s.st_ino) for s in
            ((folder/name).stat() for name in ('present-cost.tsv', 'pose-access.tsv', 'pose-receipt.tsv',
                                                'seat-views.tsv', 'core-joints.txt'))]

    before = snapshot()
    _, samples = continuity.audit(folder, present_clock=True)
    seat, _ = moving.analyze(folder)
    with (folder/'core-draw.csv').open('rb') as stream:
        sparse_frames = {d.stamp[1] for d in draws.samples(stream, closed=True)}
    summary = gap_summary(first, sparse_frames, samples, seat)
    require(snapshot() == before, 'changed gap recording')
    return summary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('recording', type=Path)
    parser.add_argument('--moving-seat', action='store_true',
                        help='check moving-seat readbacks and count observed duplicate low passes')
    parser.add_argument('--diagnose-gaps', action='store_true',
                        help='on moving-seat pair rejection, compare independent draw and seat coverage')
    args = parser.parse_args()
    if args.diagnose_gaps and not args.moving_seat:
        parser.error('--diagnose-gaps requires --moving-seat')
    try:
        if args.diagnose_gaps:
            original = stamp(args.recording, True)
        print(json.dumps(audit(args.recording, args.moving_seat)))
        return 0
    except (OSError, ValueError, KeyError, TypeError, csv.Error, struct.error, draws.Pending) as exc:
        result = dict(**FLAGS, status='rejected', reason=str(exc))
        if isinstance(exc, MissingPair):
            result['first_missing_pair'] = exc.context
            if args.diagnose_gaps:
                try:
                    summary = explain_gap(args.recording, exc.context)
                    require(original == stamp(args.recording, True), 'changed identity recording')
                    result['gap_diagnostics'] = summary
                except (OSError, ValueError, KeyError, TypeError, csv.Error, struct.error, draws.Pending,
                        StopIteration, IndexError, OverflowError) as why:
                    result['gap_diagnostic_error'] = str(why)
        print(json.dumps(result))
        return 2


if __name__ == '__main__':
    sys.exit(main())
