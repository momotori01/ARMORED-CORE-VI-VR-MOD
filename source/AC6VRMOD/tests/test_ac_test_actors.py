"""Synthetic draw and clock tests. No local capture or game is required."""
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
import ac_test_actors as actors
from check_core_draws import HEADER, Sample
from check_ac_test_input import CAMERA, ORIGIN, WINDOW


KNOWN = {1: (8070, 5, 500), 2: (1010, 6, 600)}


def binding(buffer, fields, instances=1):
    offset, stride, first, count = fields
    return [buffer, offset, stride, buffer, 0, 2, first, count, 0, instances, 0, 0, 0, 0, 0]


def pair(buffer, model, level):
    return [binding(buffer, fields) for fields in actors.PAIRS[model][level]]


def draw(rows):
    group = Sample((1, 15, 700))
    for row in rows:
        group.add([1, 15, 700, 1, 1]+row)
    return group


A, B = pair(1, 8070, 'full'), pair(2, 1010, 'low')


class DrawTests(unittest.TestCase):
    def test_every_level_and_repeated_passes(self):
        for level in ('full', 'medium', 'low'):
            rows = pair(2, 1010, level)
            status, models = actors.classify(draw(A+A+rows+rows), KNOWN)
            self.assertEqual(status, 'co_draw')
            self.assertEqual(models, {8070: ['full'], 1010: [level]})

    def test_multiple_levels_one_frame(self):
        rows = A+B+pair(2, 1010, 'medium')
        self.assertEqual(actors.classify(draw(rows), KNOWN)[1][1010], ['medium', 'low'])

    def test_upload_or_partial_pair_never_suffices(self):
        for rows in (A, B, A+A, A+B[:1], A+B[1:], A[:1]+B,
                     A+B[:1]+pair(2, 1010, 'medium')[1:]):
            self.assertEqual(actors.classify(draw(rows), KNOWN)[0], 'unconfirmed')
        self.assertEqual(actors.classify(draw(A+B), {1: KNOWN[1]})[0], 'unconfirmed')

    def test_ambiguous_or_split_sources(self):
        known = dict(KNOWN)
        known[3] = known[2]
        for rows in (A+B+pair(3, 1010, 'low'), A+B[:1]+pair(3, 1010, 'low')[1:]):
            self.assertNotEqual(actors.classify(draw(rows), known)[0], 'co_draw')

    def test_invalid_or_incomplete(self):
        for field, value in ((3, 3), (4, 1), (5, 4), (8, 5), (9, 2), (10, 1), (14, 1)):
            rows = A+pair(2, 1010, 'low')
            rows[-1][field] = value
            self.assertNotEqual(actors.classify(draw(rows), KNOWN)[0], 'co_draw')
        for frame, ms in ((15, 600), (6, 701)):
            known = {1: KNOWN[1], 2: (1010, frame, ms)}
            self.assertEqual(actors.classify(draw(A+B), known)[0], 'invalid_order')

    def test_bad_or_duplicate_transfer(self):
        cp = dict(dst=2, frame=6, ms=600, bytes=990464, src_size=990464, src_offset=0,
                  dst_size=990464, dst_offset=0, src_heap='2', truncated='0')
        box = dict(dst=2, ms=600, vb_offset=100880, vertices=12958,
                   min_x=-1, min_y=3, min_z=-1, max_x=1, max_y=5, max_z=1)
        self.assertEqual(actors.uploads([cp], [box]), {2: KNOWN[2]})
        for key, value in (('bytes', 1), ('dst_size', 1), ('ms', 599), ('src_offset', 1),
                           ('truncated', '1'), ('src_heap', '1'), ('dst_offset', 10)):
            self.assertFalse(actors.uploads([dict(cp, **{key: value})], [box]))
        for boxes in ([box, box], [dict(box, min_x='nan')], [dict(box, vertices=100)]):
            self.assertFalse(actors.uploads([cp], boxes))
        self.assertFalse(actors.uploads([cp, cp], [box]))


def fixture(folder, groups):
    def write(name, data):
        (folder/name).write_bytes(data.encode('ascii'))

    def tsv(name, header, rows):
        write(name+'.tsv', header.replace(' ', '\t')+'\n'+''.join(
            '\t'.join(map(str, row))+'\n' for row in rows))

    tsv('menu-origin', ORIGIN, [[10, 100]])
    tsv('manual-window', WINDOW, [[0, 0, 30000, 100, 30100, 1, 37]])
    tsv('manual-camera', CAMERA, [[i, 20*i, i+1, 10+i, 1, 1, 1, 0, 0, 0,
                                   1, 0, 0, 0, 1, 0, 0, 0, 1, 1] for i in range(7)])
    write('core-copy.csv',
          'dst,frame,ms,bytes,src_size,src_offset,dst_size,dst_offset,src_heap,truncated\n'
          '1,5,500,1753344,1753344,0,1753344,0,2,0\n2,6,600,990464,990464,0,990464,0,2,0\n')
    write('core-bounds.csv', 'dst,ms,vb_offset,vertices,min_x,min_y,min_z,max_x,max_y,max_z\n'
          '1,500,303728,30945,-1,3,-1,1,5,1\n2,600,100880,12958,-1,3,-1,1,5,1\n')
    write('core-draw.csv', HEADER+'\n'+''.join(
        ','.join(map(str, [n, frame, ms, 1, i]+row))+'\n'
        for n, (frame, ms, bindings) in enumerate(groups, 1) for i, row in enumerate(bindings, 1)))


class SessionTests(unittest.TestCase):
    def test_window_and_no_cross_frame_pair(self):
        with tempfile.TemporaryDirectory() as t:
            folder = Path(t)
            fixture(folder, [(9, 660, A+B), (15, 700, A), (16, 720, B)])
            report = actors.audit(folder)
            self.assertEqual(report['matched_samples'], 2)
            self.assertEqual(report['status'], 'unconfirmed')
            self.assertFalse(report['owner_known'])
            fixture(folder, [(15, 700, A+B+B), (16, 720, A)])
            report = actors.audit(folder, True)
            self.assertEqual(report['co_draw_samples'], 1)
            self.assertEqual(report['frames'][0]['combat_ms'], 100)
            self.assertFalse(report['owner_known'])

    def test_torn_or_unordered_session(self):
        with tempfile.TemporaryDirectory() as t:
            folder = Path(t)
            for rows in ([(15, 700, A+B), (15, 700, A+B)], [(15, 700, A+B), (16, 920, A)]):
                fixture(folder, rows)
                with self.assertRaises(ValueError):
                    actors.audit(folder)
            fixture(folder, [(15, 700, A+B)])
            with (folder/'core-draw.csv').open('ab') as f:
                f.write(b'2,')
            with self.assertRaises(ValueError):
                actors.audit(folder)


if __name__ == '__main__':
    unittest.main()
