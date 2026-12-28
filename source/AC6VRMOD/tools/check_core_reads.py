"""Correlate offline garage telemetry. No game files or part IDs needed."""
import argparse
import csv
from collections import Counter, defaultdict
from pathlib import Path


def rows(path, name):
    with (path / ('core-' + name + '.csv')).open(encoding='ascii', newline='') as f:
        yield from csv.DictReader(f)


def requests(records):
    # Strict, complete sequences only. Interleaving causes a miss, never stitch
    # across another header or across offset gaps. Older runs lack offsets.
    pending = {}
    for row in records:
        archive = row['archive']
        ms, pos, n = (int(row[k]) for k in ('ms', 'requested_offset', 'requested_bytes'))
        if int(row['dropped']):
            pending.clear()
        if n == 80:
            pending[archive] = ms, pos, n
            continue
        if archive not in pending:
            continue
        t, start, total = pending.pop(archive)
        if (pos != (start+total if start >= 0 else -1) or ms<t or ms-t>2000 or
                n <= 0 or n>65536 or (total==80 and n!=65520)):
            continue
        if total==80 or n==65536:
            pending[archive] = t, start, total+n
        else:
            yield t, archive, start, total+n


def draws(path):
    streams = {}
    ends = defaultdict(set)
    for row in rows(path,'draw'):
        if int(row['truncated']) or row['vb']!=row['ib'] or row['vb']=='0':
            continue
        if any(int(row[k]) for k in ('ib_offset','vertex_offset')) or row['index_size']!='2':
            continue
        vb, offset, stride, first, count, ms = (int(row[k]) for k in
            ('vb','vb_offset','stride','first_index','index_count','ms'))
        if first:
            if first*2 > 0 and first*2 < offset:
                ends[vb].add(first*2)
            continue
        if stride==44 and count>7000 and offset>=count*2:
            key=vb,offset,count
            if key not in streams:
                streams[key]=[ms,ms]
            streams[key][1]=ms
    return streams, ends


def measurements(path, streams, ends):
    if not (path/'core-bounds.csv').exists():
        return
    copies = Counter((int(c['dst']),int(c['ms']),int(c['bytes'])) for c in rows(path,'copy')
                     if c['dst_offset']=='0' and c['truncated']=='0' and c['src_heap']=='2')
    sections=defaultdict(list)
    if (path/'core-sections.csv').exists():
        for r in rows(path,'sections'):
            sections[int(r['dst']),int(r['ms']),int(r['vb_offset'])].append(r)
    for b in rows(path,'bounds'):
        vb, t, start, n = (int(b[k]) for k in ('dst','ms','vb_offset','vertices'))
        stop=start+n*44
        if not any(dst==vb and ms==t and size>=stop for dst,ms,size in copies):
            continue
        matches=[k for k,(first,_) in streams.items() if k[:2]==(vb,start) and first>=t]
        # Some packed streams end with up to 15 bytes of alignment padding.
        if len(matches)!=1 or not any(stop<=off<stop+16 for off in ends[vb]):
            continue
        bands=sorted(sections[vb,t,start],key=lambda r:int(r['band']))
        if bands and ([int(r['band']) for r in bands]!=list(range(24)) or
                      sum(int(r['count']) for r in bands)!=n):
            raise ValueError('Incomplete or duplicate section rows')
        yield matches[0], b, bands


def intervals(path, signatures):
    # Separate a re-used buffer from a continuous draw. Previewing another
    # part can leave the equipped buffer alive but invisible for many seconds.
    samples=defaultdict(set)
    for r in rows(path,'draw'):
        k=int(r['vb_offset']),int(r['index_count'])
        if (r['truncated']=='0' and r['vb']==r['ib']!='0' and r['first_index']=='0'
                and r['stride']=='44' and k in signatures):
            samples[int(r['ms'])].add(k)
    active=None
    for ms,keys in sorted(samples.items()):
        key=next(iter(keys)) if len(keys)==1 else None
        if active and (key!=active[0] or ms-active[2]>950):
            if active[2]-active[1]>=1000:
                yield active
            active=None
        if key:
            active=key,active[1] if active else ms,ms
    if active and active[2]-active[1]>=1000:
        yield active


def report(path, recurring, reference, timeline=False):
    streams,ends=draws(path)
    events=list(requests(rows(path,'reads')))
    hits=defaultdict(Counter)
    offsets=defaultdict(set)
    for (_,offset,count),(first,_) in streams.items():
        nearby=[(a,n,pos) for t,a,pos,n in events if 0<=first-t<=1600 and (a,n) in recurring]
        if len(nearby)>1 and (offset,count) in reference:
            nearby=[r for r in nearby if r[:2] in reference[offset,count]]
        if len(nearby)==1:
            a,n,pos=nearby[0]
            hits[offset,count][a,n]+=1
            if pos>=0:
                offsets[a,n].add(pos)
    print(path.name,'- unique nearby requests, not file identifications')
    for (offset,count),counter in sorted(hits.items()):
        for (a,n),times in counter.most_common():
            print(f'vb={offset} indices={count} {a} bytes={n} repeats={times} positions={sorted(offsets[a,n])}')
    signatures=set(hits)
    for key,b,bands in measurements(path,streams,ends):
        signatures.add(key[1:])
        dims=[float(b['max_'+i])-float(b['min_'+i]) for i in 'xyz']
        print('copy + draw + end matched',key,'vertices',b['vertices'],
              'extents',*(round(x,4) for x in dims),'bands',len(bands))
    if timeline:
        for (offset,count),start,end in intervals(path,signatures):
            print(f'{start/1000:7.2f} .. {end/1000:7.2f} s    vb={offset} indices={count}')
    return hits


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folders',type=Path,nargs='+')
    parser.add_argument('--timeline',action='store_true')
    parser.add_argument('--after',type=float,default=40.,help='Start of manual switching, seconds')
    args=parser.parse_args()
    folders=args.folders
    counts=Counter((a,n) for p in folders for t,a,_,n in requests(rows(p,'reads'))
                   if t>=1000*args.after and n>=1000000)
    recurring={k for k,c in counts.items() if c>=2}
    reference=report(folders[0],recurring,{},args.timeline)
    for folder in folders[1:]:
        report(folder, recurring, reference,args.timeline)
