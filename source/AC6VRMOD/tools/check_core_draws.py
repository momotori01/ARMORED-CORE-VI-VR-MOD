"""Inspect garage A/B/A indexed draw samples. Reads a fixed prefix of a live CSV.

python -I tools/check_core_draws.py path/to/core-draw.csv
python -I tools/check_core_draws.py path/to/core-draw.csv --windows 1:4 6:9 11:14
python -I tools/check_core_draws.py --self-test
"""
import argparse
from collections import Counter
from decimal import Decimal, InvalidOperation
from io import BytesIO
from pathlib import Path


HEADER = ("sample,frame,ms,list,draw,vb,vb_offset,stride,ib,ib_offset,index_size,"
          "first_index,index_count,vertex_offset,instance_count,first_instance,"
          "vb1,vb1_offset,stride1,truncated")
LABELS = ("A1", "B", "A2")


def window(spec):
    def millis(token):
        value = Decimal(token[:-2]) if token.endswith("ms") else Decimal(token)*1000
        if not value.is_finite() or value < 0 or value != int(value):
            raise ValueError
        return int(value)
    try:
        start, end = map(millis, spec.split(":"))
        if start < end:
            return start, end
    except (InvalidOperation, ValueError):
        pass
    raise argparse.ArgumentTypeError("Expected START:END in seconds, e.g. 1.5:4 or 1500ms:4000ms")


class Sample:
    def __init__(self, stamp):
        self.stamp = stamp
        self.counts = Counter()
        self.bindings = set()
        self.skipped = 0
        self.error = ""

    def add(self, fields):
        if int(fields[19]):
            self.error = "truncated"
        if self.error:
            return
        (vb, offset, stride, ib, ib_offset, size, first, count, base,
         instances, first_instance, vb1, offset1, stride1) = map(int, fields[5:19])
        if not vb or not ib or not stride or size not in (2, 4) or count <= 0 or instances <= 0:
            self.skipped += 1
            return
        # Layout is deliberately insensitive to IDs and placement in packed buffers.
        # Repeated passes with the same layout are counted separately.
        key = count, size, stride, stride1 if vb1 else 0
        self.counts[key] += 1
        self.bindings.add((key, vb, offset, ib, ib_offset, first, base, instances,
                           first_instance, vb1, offset1 if vb1 else 0))


def samples(stream, closed=False):
    stream.seek(0, 2)
    end = stream.tell()
    stream.seek(0)
    header = stream.readline(4096).decode("utf-8-sig").strip()
    if header != HEADER:
        raise ValueError("unexpected or incomplete core-draw.csv header")
    current = None
    line = 1
    remaining = end-stream.tell()
    while remaining > 0:
        raw = stream.readline(min(4096, remaining))
        remaining -= len(raw)
        line += 1
        if not raw.endswith(b"\n"):
            if remaining:
                raise ValueError(f"line {line}: oversized row or file replaced during read")
            # Without a newline even a plausible last integer could be incomplete.
            if current is not None:
                current.error = current.error or "unfinished tail"
            break
        fields = raw.rstrip(b"\r\n").split(b",")
        try:
            stamp = tuple(map(int, fields[:3]))
            if len(stamp) != 3:
                raise ValueError
        except ValueError:
            raise ValueError(f"line {line}: missing sample/frame/ms") from None
        if current is None or current.stamp != stamp:
            if current is not None:
                if stamp[0] <= current.stamp[0] or stamp[2] < current.stamp[2]:
                    raise ValueError(f"line {line}: mixed sessions or inconsistent sample times")
                yield current
            current = Sample(stamp)
        if len(fields) != 20:
            current.error = f"malformed line {line}"
        else:
            try:
                current.add(fields)
            except ValueError:
                current.error = f"malformed line {line}"
    if current is not None:
        # A newline ends a draw, not necessarily the entire sample.
        if not closed:
            current.error = current.error or "unconfirmed tail"
        yield current


class Interval:
    """Retain only layout ranges and bindings common to the whole interval."""
    def __init__(self):
        self.used = self.dropped = 0
        self.low = Counter()
        self.high = Counter()
        self.fixed = set()

    def add(self, sample):
        if sample.error or not sample.counts:
            self.dropped += 1
            return
        if self.used:
            self.low &= sample.counts
            self.fixed.intersection_update(sample.bindings)
        else:
            self.low = sample.counts.copy()
            self.fixed = sample.bindings.copy()
        for key, value in sample.counts.items():
            if value > self.high[key]:
                self.high[key] = value
        self.used += 1


def candidates(groups):
    a, b, c = groups
    # Require disjoint count ranges across *all* accepted samples. A layout
    # seen only transiently in the opposite window cannot be called exclusive.
    for key in sorted(a.low.keys() & c.low.keys() | b.low.keys(), reverse=True):
        if min(a.low[key], c.low[key]) > b.high[key]:
            yield "A only" if not b.high[key] else "A more", key
        if b.low[key] > max(a.high[key], c.high[key]):
            yield "B only" if not a.high[key] and not c.high[key] else "B more", key


def describe(key):
    count, size, stride, stride1 = key
    return f"indices={count} index_bytes={size} strides={stride}/{stride1}"


def report(stream, windows=None, closed=False, limit=20):
    groups = [Interval() for _ in LABELS]
    prev = None
    total = good = 0
    if not windows:
        print("time(s) sample frame draws skipped layouts layout(+/-) draws(+/-) bindings(+/-)")
    for item in samples(stream, closed):
        total += 1
        n, frame, ms = item.stamp
        if windows:
            for pair, group in zip(windows, groups):
                if pair[0] <= ms < pair[1]:
                    group.add(item)
        if item.error or not item.counts:
            print(f"{ms/1000:9.3f} {n:6} {frame:7} SKIP {item.error or 'no usable indexed draws'}")
            prev = None
            continue
        good += 1
        if windows:
            continue
        delta = "baseline"
        if prev is not None:
            a, b = item.counts, prev.counts
            delta = (f"+{len(a.keys()-b.keys())}/-{len(b.keys()-a.keys())} "
                     f"+{sum((a-b).values())}/-{sum((b-a).values())} "
                     f"+{len(item.bindings-prev.bindings)}/-{len(prev.bindings-item.bindings)}")
        print(f"{ms/1000:9.3f} {n:6} {frame:7} {sum(item.counts.values()):6} "
              f"{item.skipped:5} {len(item.counts):6} {delta}")
        prev = item
    print(f"samples={total} accepted={good} skipped={total-good}")
    if not windows:
        return
    for label, span, g in zip(LABELS, windows, groups):
        print(f"{label} [{span[0]/1000:g},{span[1]/1000:g})s samples={g.used} "
              f"skipped={g.dropped} persistent_layouts={len(g.low)} fixed_bindings={len(g.fixed)}")
    if any(g.used < 2 for g in groups):
        raise ValueError("need at least two complete usable samples per window")
    found = list(candidates(groups))
    print(f"candidates={len(found)} (layout collisions possible; buffer IDs can change on reload)")
    for kind, key in found[:limit]:
        counts = " ".join(f"{label}={g.low[key]}..{g.high[key]}" for label, g in zip(LABELS, groups))
        print(f"{kind} {describe(key)} {counts}")
        for label, g in zip(LABELS, groups):
            if not g.low[key]:
                continue
            fixed = sorted(v for v in g.fixed if v[0] == key)
            print(f"  {label} fixed_bindings={len(fixed)}", end="")
            if fixed:
                _, vb, off, ib, iboff, first, base, instances, inst, vb1, off1 = fixed[0]
                print(f" example vb={vb}+{off} ib={ib}+{iboff} first_index={first} "
                      f"vertex_offset={base} instances={instances}@{inst} vb1={vb1}+{off1}")
            else:
                print()
    if len(found)>limit:
        print(f"{len(found)-limit} more candidates; increase --limit")


def self_test():
    assert window("1.25:2")==window("1250ms:2000ms")==(1250, 2000)
    def draw(n, count, vb=5, cut=0):
        return f"{n},{n*30},{n*500},0,1,{vb},12,32,10,8,2,5,{count},-3,1,0,0,0,42,{cut}\r\n"
    log = HEADER+"\r\n"
    for i in range(6):
        a = i not in (2, 3)
        log += draw(i, 123 if a else 321, 42 if i<4 else 43)
        log += draw(i, 900, 0) + draw(i, 111)*(2 if a else 1)
        if i!=3:
            log += draw(i, 444)
    log += draw(6, 777) + draw(6, 888, cut=1) + draw(7, 123)
    groups = [Interval() for _ in LABELS]
    rows = list(samples(BytesIO(log.encode())))
    for item in rows[:6]:
        groups[item.stamp[0]//2].add(item)
        assert item.skipped==1
    assert rows[-2].error=="truncated" and rows[-1].error=="unconfirmed tail"
    assert {key[0]:kind for kind, key in candidates(groups)}=={123:"A only", 321:"B only", 111:"A more"}
    assert not list(samples(BytesIO(log.encode()), True))[-1].error
    assert list(samples(BytesIO(log.encode()+b"7,210,3500,"), True))[-1].error
    print("Core draw self-test passed")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    cli.add_argument("log", type=Path, nargs="?")
    cli.add_argument("--windows", type=window, nargs=3, metavar=LABELS,
                     help="A/B/A ranges in elapsed seconds, start inclusive and end exclusive")
    cli.add_argument("--closed", action="store_true", help="include last sample of a completed capture")
    cli.add_argument("--limit", type=int, default=20)
    cli.add_argument("--self-test", action="store_true")
    args = cli.parse_args()
    if args.self_test:
        self_test()
    elif not args.log or args.limit<1:
        cli.error("provide a CSV file and a positive --limit")
    elif args.windows and any(a[1]>b[0] for a,b in zip(args.windows, args.windows[1:])):
        cli.error("A1, B and A2 must be ordered and non-overlapping")
    else:
        try:
            with args.log.open("rb") as csv:
                report(csv, args.windows, args.closed, args.limit)
        except (OSError, ValueError) as exc:
            cli.error(str(exc))
