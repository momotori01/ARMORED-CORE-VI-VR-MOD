"""Offline evidence of simultaneous AC TEST core draws. Never establishes a player."""
import argparse
from collections import Counter, defaultdict
import csv
import json
import math
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from check_ac_test_input import Pending, timeline
from check_core_draws import samples

# Observed layouts only. Key is (vertex start, vertex count, complete upload size).
# Each level requires the main 44-byte stream AND a 36-byte companion on
# the same resource. Fields are vertex offset, stride, first index, index count.
UPLOADS = {(303728, 30945, 1753344): 8070, (100880, 12958, 990464): 1010}
PAIRS = {
    8070: {'full': ((303728, 44, 0, 82758), (1665808, 36, 832656, 240))},
    1010: {'full': ((100880, 44, 0, 26646), (723920, 36, 335520, 16032)),
           'medium': ((100880, 44, 26648, 17847), (723920, 36, 351552, 7785)),
           'low': ((100880, 44, 44496, 5940), (723920, 36, 359344, 2616))},
}
FILES = ('core-copy.csv', 'core-bounds.csv', 'core-draw.csv',
         'menu-origin.tsv', 'manual-window.tsv', 'manual-camera.tsv')


def table(path):
    with path.open('r', encoding='ascii', newline='') as stream:
        rows = csv.DictReader(stream, strict=True)
        if not rows.fieldnames or len(set(rows.fieldnames)) != len(rows.fieldnames):
            raise ValueError('bad header')
        for row in rows:
            if None in row or None in row.values():
                raise ValueError('incomplete row')
            yield row


def uploads(copies, bounds):
    by_dst, boxes = defaultdict(list), defaultdict(list)
    for row in copies:
        by_dst[int(row['dst'])].append(row)
    for row in bounds:
        boxes[int(row['dst'])].append(row)
    accepted = {}
    for dst, rows in boxes.items():
        if dst <= 0 or len(rows) != 1 or len(by_dst[dst]) != 1:
            continue
        box, copy = rows[0], by_dst[dst][0]
        frame, ms, size = (int(copy[k]) for k in ('frame', 'ms', 'bytes'))
        model = UPLOADS.get((int(box['vb_offset']), int(box['vertices']), size))
        if (not model or frame <= 0 or ms < 0 or ms != int(box['ms'])
                or copy['truncated'] != '0' or copy['src_heap'] != '2'
                or int(copy['dst_size']) != size or int(copy['dst_offset']) != 0
                or not 0 <= int(copy['src_offset']) <= int(copy['src_size']) - size):
            continue
        extents = [(float(box['min_'+axis]), float(box['max_'+axis])) for axis in 'xyz']
        if all(math.isfinite(lo) and math.isfinite(hi) and -30 < lo < hi < 30 for lo, hi in extents):
            accepted[dst] = model, frame, ms
    return accepted


def classify(draw, known):
    """Positive evidence only. A missing match is never an absence observation."""
    if draw.error or draw.skipped:
        return 'incomplete', {}
    _, frame, ms = draw.stamp
    groups = defaultdict(set)
    for key, vb, offset, ib, ib_offset, first, base, n, start, *_ in draw.bindings:
        if vb not in known:
            continue
        model, upload_frame, upload_ms = known[vb]
        if frame <= upload_frame or ms < upload_ms:
            return 'invalid_order', {}
        if vb != ib or ib_offset or base or n != 1 or start or key[1] != 2:
            return 'ambiguous', {}
        groups[vb].add((offset, key[2], first, key[0]))
    evidence = {}
    for vb, bindings in groups.items():
        model = known[vb][0]
        if model in evidence:
            return 'ambiguous', {}
        levels = [name for name, pair in PAIRS[model].items() if all(b in bindings for b in pair)]
        if levels:
            evidence[model] = levels
    if 8070 in evidence and 1010 in evidence:
        return 'co_draw', evidence
    return 'unconfirmed', evidence


def snapshot(folder):
    out = []
    for name in FILES:
        path = folder/name
        stat = path.stat()
        limit = 128 if name == 'core-draw.csv' else 32
        if not 0 < stat.st_size <= limit << 20:
            raise ValueError('empty or oversized input')
        with path.open('rb') as stream:
            stream.seek(-1, 2)
            if stream.read(1) != b'\n':
                raise ValueError('unfinished log')
        out.append((stat.st_size, stat.st_mtime_ns))
    return out


def audit(folder, frames=False):
    initial = snapshot(folder)
    origin, start, end, camera, _ = timeline(folder, 'combat')
    if origin <= 0 or end - start not in (30000, 180000) or not camera:
        raise ValueError('expected a recorded AC TEST window')
    known = uploads(table(folder/'core-copy.csv'), table(folder/'core-bounds.csv'))
    counts, levels = Counter(), Counter()
    details, deltas = [], []
    previous = 0
    with (folder/'core-draw.csv').open('rb') as stream:
        for draw in samples(stream, closed=True):
            num, frame, ms = draw.stamp
            if frame <= previous or num <= 0 or num > 600 or ms < 0:
                raise ValueError('inconsistent draw order')
            previous = frame
            if frame-origin not in camera:
                continue
            elapsed = camera[frame-origin][0] - start
            deltas.append(ms - elapsed)
            status, evidence = classify(draw, known)
            counts[status] += 1
            if status == 'co_draw':
                levels.update(evidence[1010])
            if frames:
                details.append(dict(frame=frame, combat_ms=elapsed, status=status, levels=evidence))
    if snapshot(folder) != initial:
        raise ValueError('recording changed during review')
    # The two logs have different clock origins. Reject unstable relative timing.
    if deltas and max(deltas) - min(deltas) > 100:
        raise ValueError('draw and camera clocks disagree')
    result = dict(owner_known=False, simultaneous_models=bool(counts['co_draw']),
                  status='co_draw' if counts['co_draw'] else 'unconfirmed',
                  uploaded_models=sorted({item[0] for item in known.values()}),
                  matched_samples=len(deltas), co_draw_samples=counts['co_draw'],
                  status_counts=dict(counts), model_1010_co_draw_levels=dict(levels))
    if frames:
        result['frames'] = details
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('recording', type=Path)
    parser.add_argument('--frames', action='store_true')
    args = parser.parse_args()
    try:
        report = audit(args.recording, args.frames)
    except (OSError, ValueError, KeyError, csv.Error, Pending) as exc:
        report = dict(owner_known=False, status='invalid', reason=type(exc).__name__)
        print(json.dumps(report))
        return 2
    print(json.dumps(report))
    return 0 if report['simultaneous_models'] else 1


if __name__ == '__main__':
    sys.exit(main())
