"""Read a closed AC TEST OPERATION archive. No controls, IPC or live capture."""
import argparse
import csv
import json
from pathlib import Path
import re
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import garage_hud_review as garage

# Reuse the existing format parsers and stage vocabulary only. No command
# request, click, focus operation or game object is part of this observer.
need = garage.need
stock = garage.stock
LOG_STAGES = (0, 0, 1, 1, 2, 2, 3)
LABELS = stock.STATES
RAILS = ((90, {133: 'design', 513: 'operation'}),
         (483, {133: 'mission', 323: 'test'}))


def rail(red, x, rows):
    """Two bright guide pixels, exactly 48 consecutive scanlines and both edges."""
    y = np.arange(1080)
    level = np.minimum(red[:, x], red[:, x+1])
    contrast = level - np.maximum(red[:, x-1], red[:, x+2])
    # Exclude the stationary cap at y=127..128.
    hit = np.flatnonzero((y >= 133) & (y <= 560) & (level > 135) & (contrast >= 64))
    result = dict(x=x, length=int(hit.size), top=int(hit[0]) if hit.size else None)
    if hit.size != 48 or hit[-1] - hit[0] != 47 or hit[0] not in rows:
        return result
    left = red[hit, x+24] - red[hit, x+20]
    right = red[hit, x+350] - red[hit, x+355]
    result.update(left=int((left >= 18).sum()), right=int((right >= 14).sum()),
                  both=int(((left >= 18) & (right >= 14)).sum()))
    # The moving AC partly crosses opposite sides of the secondary column.
    # Test the two sides independently there, including their median contrast.
    if x == 90:
        present = result['both'] >= 44
    else:
        present = (min(result['left'], result['right']) >= 32 and
                   np.median(left) >= 40 and np.median(right) >= 25)
    if present:
        result['candidate'] = rows[int(hit[0])]
    return result


def observe(image):
    """Measure the saved P6 frame without consulting a ticket or a request."""
    need(image.shape == (1080, 1920, 3) and image.dtype == np.uint8, 'unexpected RGB frame')
    red = image[:, :, 0].astype(np.int16)
    guides = [rail(red, x, rows) for x, rows in RAILS]
    found = [g for g in guides if g['length']]
    result = dict(rails=guides, candidate=None)
    if found:
        if len(found) == 1:
            result['candidate'] = found[0].get('candidate')
        return result
    if image.mean() >= 25:
        return result
    y = np.arange(1080)
    def sides(a, b, c, d):
        delta = np.minimum(red[:, a]-red[:, b], red[:, c]-red[:, d])
        return int(((y >= 569) & (y <= 618) & (delta > 44)).sum())
    left = sides(620, 598, 920, 944)
    right = sides(992, 980, 1312, 1322)
    result['dialog_edges'] = [left, right]
    if max(left, right) >= 44 and min(left, right) <= 2:
        result['candidate'] = 'yes' if left > right else 'no'
    return result


def records(folder, log):
    """Join publication and outcome records in order. Never read .req files."""
    run = re.fullmatch(r'ac-test-\d{8}-\d{6}-([1-9]\d{0,9})', folder.name)
    need(run and int(run[1]) < 2**32, 'expected a dedicated AC TEST directory')
    names = re.findall(r'AC TEST directory created: (.+)', log)
    need(names == [folder.name] and log.count('AC TEST OPERATION route,') == 1 and
         0 <= log.find('AC TEST directory created: ') < log.find('AC TEST OPERATION route,')
         < log.find('Inspection 1 ready frame='),
         'session / log mismatch')
    ready = []
    closed = False
    for line in log.splitlines():
        ticket = re.search(r'Inspection (\d+) ready frame=(\d+) stage=(\d+)$', line)
        accept = re.search(r'Inspection accepted one step on frame (\d+) stage=(\d+)$', line)
        reject = re.search(r'Inspection rejected stale or changed game image (\d+)$', line)
        close = re.search(r'Inspection closed after (\d+) images$', line)
        if ticket:
            n, frame, stage = map(int, ticket.groups())
            need(not closed and n == len(ready)+1 and n <= 80 and
                 frame > (ready[-1]['frame'] if ready else 0), 'discontinuous ready log')
            ready.append(dict(number=n, frame=frame, stage=stage, result='none'))
        elif accept or reject:
            event = accept or reject
            need(not closed and ready and ready[-1]['frame'] == int(event[1]) and
                 ready[-1]['result'] == 'none', 'orphan or duplicate outcome')
            ready[-1]['result'] = 'accepted' if accept else 'rejected'
            if accept:
                ready[-1]['next_stage'] = int(accept[2])
        elif close:
            need(not closed and len(ready) == int(close[1]), 'ambiguous archive closure')
            closed = True
    need(closed and len(ready) >= 2 and ready[0]['result'] == 'none',
         'closed archive with initial passive capture required')
    return ready


def hud_record(folder, log, frame):
    """TSV establishes the UI chain on image 2 only, never a selected row."""
    path = folder/f'garage-hud-{frame}.tsv'
    need(list(folder.glob('garage-hud-*.tsv')) == [path], 'missing or ambiguous garage capture')
    with garage.regular(path, 8*1024*1024).open(encoding='ascii', newline='') as src:
        header = re.fullmatch(
            r'# garage=2\tcoreFrame=(\d+)\tqpc=(\d+)\tfrequency=(\d+)\tpresent=(\d+)'
            r'\trows=(\d+)\tdropped=0\tback=(\d+)\n', src.readline())
        need(header, 'invalid or incomplete garage metadata')
        core, qpc, hz, present, count, back = map(int, header.groups())
        need(core == frame and min(core, qpc, hz, present, count, back) > 0 and count <= 1024,
             'invalid sample identity or size')
        table = csv.DictReader(src, delimiter='\t', quoting=csv.QUOTE_NONE, strict=True)
        need(table.fieldnames == garage.hud.HEADER + garage.hud.EXTRA, 'unknown garage format')
        rows = list(table)
    need(len(rows) == count and all(None not in row and None not in row.values() for row in rows),
         'incomplete command data')
    marker = (f'Garage command candidate image=2 frame={core} present={present} '
              f'qpc={qpc} frequency={hz} rows={count}')
    need(log.count('Garage command candidate ') == 1 and
         sum(line.endswith(marker) for line in log.splitlines()) == 1 and
         0 <= log.find('Inspection 1 ready frame=') < log.find(marker)
         < log.find(f'Inspection 2 ready frame={core} stage=0'), 'garage QPC / log mismatch')
    try:
        ui = garage.chain(rows, str(back))
    except KeyError as exc:
        raise ValueError('unresolved garage input') from exc
    return dict(image=2, frame=core, present=present, qpc=qpc, frequency=hz,
                rows=count, ui_writers=ui, position_source='inspect P6 only')


def timeline(items):
    """Keep visible stability separate from logged execution and screen changes."""
    step = 0
    events = []
    transitions = []
    previous = None
    for t, log, sample in items:
        need(t.number == len(events)+1 and log['number'] == t.number and
             log['frame'] == t.frame and t.frame > 0 and t.tick > 0, 'ticket / log mismatch')
        need(t.stage == stock.STAGES[step] and log['stage'] == LOG_STAGES[step],
             'ticket / route mismatch')
        if previous:
            need(t.frame > previous.frame and t.tick > previous.tick, 'stale frame or tick')
        elapsed = t.tick-previous.tick if previous else None
        label = sample['candidate']
        expected = LABELS[step] if step < 6 else None
        match = label is not None and label == expected
        consecutive = (match and previous is not None and 1200 <= elapsed <= 12000 and
                       events[-1]['result'] == 'none' and events[-1]['match'] and
                       events[-1]['candidate'] == label and t.stage == previous.stage)
        if not expected:
            reason = 'boundary'
        elif label is None:
            reason = 'unresolved'
        elif not match:
            reason = 'route-mismatch'
        elif previous and not 1200 <= elapsed <= 12000:
            reason = 'interval'
        elif consecutive:
            reason = 'two-samples'
        else:
            reason = 'first-sample'
        current = dict(image=t.number, frame=t.frame, tick_ms=t.tick, stage=t.stage, reason=reason,
                       elapsed_ms=elapsed, expected=expected, match=match,
                       stable=bool(consecutive), result=log['result'], **sample)
        if previous and (previous.stage != t.stage or label != events[-1]['candidate']):
            transitions.append(dict(image=t.number, stage=t.stage, before=events[-1]['candidate'],
                                    after=label, elapsed_ms=elapsed))
        events.append(current)
        if step == 6:
            # LOCKED means only that menu inspection ended. Do not infer a load.
            current.update(result='boundary', stable=False, match=False)
            break
        if log['result'] == 'accepted':
            step += 1
            need(log['next_stage'] == LOG_STAGES[step], 'invalid recorded stage advance')
        previous = t
    return dict(observations=events, transitions=transitions,
                stable_at=[e['image'] for e in events if e['stable']],
                accepted_at=[e['image'] for e in events if e['result'] == 'accepted'],
                unresolved_at=[e['image'] for e in events if e['expected'] and not e['match']],
                accepted_without_pair=[e['image'] for e in events
                                       if e['result'] == 'accepted' and not e['stable']],
                rejected_at=[e['image'] for e in events if e['result'] == 'rejected'],
                boundary_seen=bool(events and events[-1]['stage'] == 'LOCKED'))


def review(folder):
    need(not folder.is_symlink() and folder.is_dir(), 'regular recording directory required')
    log = garage.regular(folder/'AC6VR.log', 32*1024*1024).read_text(encoding='utf8', errors='replace')
    entries = records(folder, log)
    hud = hud_record(folder, log, entries[1]['frame'])
    def samples():
        for entry in entries:
            n = entry['number']
            t = stock.ticket(folder, n, True)
            image = stock.read_image(folder/(t.stem+'.ppm'))
            yield t, entry, observe(image)
    result = timeline(samples())
    hud['observed_selection'] = result['observations'][1]['candidate']
    hud['stable_pair'] = result['observations'][1]['stable']
    return dict(run=folder.name, mode='archive-only', hud=hud, **result)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(review(args.folder), indent=2, ensure_ascii=False))
    except (OSError, ValueError, csv.Error) as exc:
        parser.exit(2, f'garage observation unavailable: {exc}\n')


if __name__ == '__main__':
    main()
