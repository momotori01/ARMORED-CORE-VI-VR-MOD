"""Compare native garage draw inputs in closed AC TEST logs. No image or input access."""
import argparse
from collections import Counter
import csv
from difflib import SequenceMatcher
import json
import math
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import garage_selection_review as menu

g, need = menu.garage, menu.need
BASE = g.hud.HEADER + g.hud.EXTRA
EXTRA = 'cbPrefix inputStatus xyDigest attributeDigest bounds quadCount quadBounds'.split()
KEY = 'kind count instances stride0 input stencilEnable rt0WriteMask'.split()
HEADER = (r'# (garage|garageMotion)=(\d+)\tcoreFrame=(\d+)\tqpc=(\d+)\tfrequency=(\d+)'
          r'\tpresent=(\d+)\trows=(\d+)\tdropped=0\tback=(\d+)\n')
FAILURES = ('unmeasured instance layout vertex-heap index vertex-range unstable-index nonfinite '
            'vertex-read format index-heap index-range index-read').split()


def bounds(text):
    b = tuple(map(float, text.split(',')))
    need(len(b) == 4 and all(map(math.isfinite, b)) and b[0] <= b[2] and b[1] <= b[3],
         'invalid input bounds')
    return b


def boxes(row):
    state = row['inputStatus']
    if not state:
        need(not any(row[k] for k in EXTRA), 'orphan input data')
        return []
    need((row['w'], row['h'], row['fmt'], row['rtCount'], row['topology'], row['vb1']) ==
         ('1920', '1080', '28', '1', '4', '0') and row['kind'] in ('draw', 'indexed')
         and row['input'].split(';')[0] == 'SV_Position0@0:0:16', 'unexpected draw layout')
    if state != 'input':
        need(state in FAILURES and not any(row[k] for k in EXTRA[2:]), 'bad input status')
        return []
    n, vertices = int(row['quadCount']), int(row['count'])
    need(0 < vertices <= 8192 and vertices % 3 == 0 and 0 <= n <= vertices//6 and
         row['stride0'] in ('8','12','16','20','24') and row['instances'] == '1' and
         row['firstInstance'] == '0' and
         all(re.fullmatch('[0-9a-f]{8}', row[k]) for k in EXTRA[2:4]), 'bad input digest')
    outer = bounds(row['bounds'])
    rects = [bounds(b) for b in row['quadBounds'].split(';')] if row['quadBounds'] else []
    need(len(rects) == min(64, n) and all(
        outer[0] <= x < u <= outer[2] and outer[1] <= y < v <= outer[3]
        for x,y,u,v in rects), 'invalid quad list')
    return rects


def read(path, image, frame, log, motion):
    with g.regular(path, 16*1024*1024).open(encoding='ascii', newline='') as stream:
        match = re.fullmatch(HEADER, stream.readline())
        need(match and match[1] == ('garageMotion' if motion else 'garage'), 'metadata type')
        number, core, qpc, hz, present, n, back = map(int, match.groups()[1:])
        need(number == image and core == frame and min(core,qpc,hz,present,n,back) > 0
             and n <= 1024, 'wrong sample')
        table = csv.DictReader(stream, delimiter='\t', quoting=csv.QUOTE_NONE, strict=True)
        need(table.fieldnames == (BASE+EXTRA if motion else BASE), 'unknown draw schema')
        rows = list(table)
    need(len(rows) == n and all(None not in r and None not in r.values() for r in rows),
         'incomplete draw list')
    if motion:
        marker = (f'Garage motion image={image} frame={frame} present={present} '
                  f'qpc={qpc} frequency={hz} rows={n}')
        need(sum(line.endswith(marker) for line in log.splitlines()) == 1 and
             0 <= log.find(f'Inspection {image-1} ready frame=') < log.find(marker)
             < log.find(f'Inspection {image} ready frame={frame} stage=0'), 'motion log mismatch')
        for row in rows:
            boxes(row)
    try:
        g.chain(rows, str(back))
        final = next(r for r in rows if r['rt'] == str(back))
        post = g.hud.source(final, 1, 28)
        target = g.hud.source(next(r for r in rows if r['rt'] == post), 0, 28)
    except (KeyError, StopIteration) as exc:
        raise ValueError('missing garage producer') from exc
    return (core, qpc, hz, present, n, back), rows, [r for r in rows if r['rt'] == target]


def key(row):
    return tuple(row[k] for k in KEY)


def compare(a, b):
    # A command number is local to this stream. Equal structure does not prove identity.
    changed = {k: [] for k in ('xyDigest','attributeDigest','cbPrefix')}
    edits = []
    for tag,i,j,u,v in SequenceMatcher(None, list(map(key,a)), list(map(key,b)),
                                       autojunk=False).get_opcodes():
        if tag != 'equal':
            edits.append(dict(op=tag, before=list(range(i+1,j+1)), after=list(range(u+1,v+1)),
                              added=[dict(zip(KEY,key(r))) for r in b[u:v]]))
            continue
        for x,y in zip(range(i,j),range(u,v)):
            for k in changed:
                left, right = a[x].get(k), b[y].get(k)
                if left and right and left != right:
                    changed[k].append([x+1,y+1])
    return dict(structural_edits=edits, aligned_changes=changed)


def candidates(rows):
    result = dict(status=dict(Counter(r['inputStatus'] or 'skipped' for r in rows)),
                  truncated=[], rail=[], band=[], coop_footprint=[])
    for index,r in enumerate(rows, 1):
        if int(r['quadCount'] or 0) > 64:
            result['truncated'].append(index)
        for x,y,u,v in boxes(r):
            if x < 443 and u > 113 and y < 498 and v > 450:
                result['coop_footprint'].append([index, x, y, u, v])
            # Compare raw input against the measured 1920x1080 reference only.
            if v-y != 48:
                continue
            which = {(90,92):'rail', (113,443):'band'}.get((x,u))
            if which:
                result[which].append([index,y])
    return result


def pair(a,b):
    first, second = candidates(a), candidates(b)
    evidence = {}
    for name in ('rail','band'):
        left, right = first[name], second[name]
        if (len(left) == len(right) == 1 and left[0][1] == 133 and right[0][1] == 513
                and not first['truncated'] and not second['truncated']
                and set(first['status']) == set(second['status']) == {'input'}):
            evidence[name] = dict(before=left[0][0], after=right[0][0], delta_input_y=380)
    return dict(before=first, after=second, input_space_only=evidence, **compare(a,b))


def movement(entries):
    """Allow one passive recheck, never a failed or repeated action."""
    n = 5 if entries[1]['result']=='none' else 4
    need(len(entries)>=n and all(e['stage']==0 for e in entries[:n]) and
         entries[n-3]['result']=='accepted' and entries[n-3]['next_stage']==0 and
         entries[n-2]['result']=='none', 'missing or interrupted movement')
    return n


def inspect(folder):
    need(folder.is_dir() and not folder.is_symlink(), 'regular archive required')
    log = g.regular(folder/'AC6VR.log', 32*1024*1024).read_text(encoding='utf8',errors='replace')
    entries = menu.records(folder,log)
    f = entries[1]['frame']
    menu.hud_record(folder,log,f)
    base, rows, ui = read(folder/f'garage-hud-{f}.tsv',2,f,log,False)
    report = dict(run=folder.name, frame=f, ui=len(ui), strides=dict(Counter(r['stride0'] for r in ui)),
                  metadata_only=not any(r['geometry'] or r['constantChanges'] for r in ui),
                  selection='unresolved', motion=None)
    sides = set(folder.glob('garage-motion-*'))
    if not sides and 'Garage motion image=' not in log:
        return report, ui
    last = movement(entries)
    need(log.count('Garage motion image=')==2, 'unexpected motion count')
    tickets = [menu.stock.ticket(folder,n,True) for n in range(1,last+1)]
    need(all(t.frame==e['frame'] and t.stage=='OPERATION' and t.tick>0
             for t,e in zip(tickets,entries)) and all(1200<=b.tick-a.tick<=12000
             for a,b in zip(tickets,tickets[1:])), 'inconsistent motion tickets')
    files = [folder/f'garage-motion-{t.frame}.tsv' for t in (tickets[1],tickets[-1])]
    need(sides==set(files), 'unexpected motion files')
    m, saved, left = read(files[0],2,f,log,True)
    n, _, right = read(files[1],last,tickets[-1].frame,log,True)
    need(base==m and all(x[k]==y[k] for x,y in zip(rows,saved) for k in BASE),
         'garage census and motion sample disagree')
    need(m[2]==n[2] and m[3]<n[3] and m[3]-m[0]==n[3]-n[0]
         and 0<n[1]-m[1]<=24*m[2], 'mixed clock or Present')
    report['motion'] = dict(image=last, frame=n[0], elapsed_ms=(n[1]-m[1])*1000/m[2], **pair(left,right))
    return report, ui


def review(folders):
    data = [inspect(p) for p in folders]
    need(data and len({d['run'] for d,_ in data})==len(data), 'unique archives required')
    shape = lambda rows: tuple(map(key,rows))
    common, count = Counter(shape(ui) for _,ui in data).most_common(1)[0]
    cohort = [ui for _,ui in data if shape(ui)==common]
    changed = {k:sum(len({r[k] for r in line})>1 for line in zip(*cohort)) for k in BASE}
    for report,ui in data:
        report['deviation_from_mode'] = compare(cohort[0],ui)['structural_edits']
    return dict(mode='offline-input-space', reference_writers=len(common), reference_runs=count,
                varied_positions={k:v for k,v in changed.items() if v},
                archives=[r for r,_ in data])


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folders', nargs='+', type=Path)
    try:
        print(json.dumps(review(parser.parse_args().folders),indent=2,allow_nan=False))
    except (ValueError,OSError,csv.Error) as exc:
        parser.exit(2,f'garage draw observation unavailable: {exc}\n')
