"""Synthetic AC TEST recordings only. No game, session or capture required."""
import csv
from pathlib import Path
from unittest.mock import patch
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
import ac_test_training_identity as tool
from check_ac_test_input import CAMERA, ORIGIN, WINDOW
from check_core_draws import HEADER


def pose(fields, x, y):
    return dict(zip(fields, [x, y, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1]))


class TrainingIdentity(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)/'ac-test-20261222-024304-9999'
        self.folder.mkdir()
        (self.folder/'AC6VR.log').write_text('AC TEST directory created: '+self.folder.name+
            '\nAC TEST manual recording accepted image=1 frame=10\n', encoding='ascii')
        header = struct.pack('<8s7Iqq', b'AC6DSP01', 1, 1, 28, 11, 1, 1, 1, 100, 1000)
        (self.folder/'display.ac6hud').write_bytes(header+bytes(60))
        self.write('menu-origin.tsv', ORIGIN.split(), [[11, 100]])
        self.write('manual-window.tsv', WINDOW.split(), [[0, 0, 30000, 100, 30100, 1, 37]])
        self.write('manual-camera.tsv', CAMERA.split(), [[i, 20*i, i+1, 11+i, 1, 1, 1,
                   0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 1] for i in (0, 1, 2, 4)])
        self.copies, self.boxes, self.draws = [], [], []
        self.slots, self.actors, self.bones = [], [], []
        for vb, frame, model in [(3, 1, 8070), (61, 5, 8070), (83, 6, 1010)]:
            offset, count, size = next(k for k,v in tool.draws.UPLOADS.items() if v == model)
            self.copies.append(dict(dst=vb, frame=frame, ms=20*frame, bytes=size, src_size=size,
                    src_offset=0, dst_size=size, dst_offset=0, src_heap=2, dst_heap=1, truncated=0))
            self.boxes.append(dict(dst=vb, ms=20*frame, vb_offset=offset, vertices=count,
                    min_x=-1, min_y=3, min_z=-1, max_x=1, max_y=5, max_z=1))
        for frame in (2, 3, 7, 8, 10, 11, 12, 13, 15):
            self.draw(frame, 3 if frame < 5 else 61, 8070, 'full', 4)
            if frame >= 10:
                self.draw(frame, 83, 1010, 'low', 3)
            for slot in tool.branches.SLOTS['8070']:
                self.slots.append(dict(sample=frame, frame=frame, model=8070, refs=26,
                        hypothesisOnly=1, status='rigid', comparison='same-references', slot=slot,
                        case0='in-range', case1='in-range', index0=slot, index1=slot,
                        **pose(tool.B4, 0, 0), **pose(tool.B5, 0, 2.172)))
        for n, frame in enumerate((11, 12, 13, 15), 1):
            for m, vb, ticket, lod, count, x in [('8070', 61, 2, 'full', 4, 0), ('1010', 83, 3, 'low', 3, 20)]:
                base = dict(sample=n, coreFrame=frame, model=m, lod=lod, ownerKnown=0,
                            paired=1, **pose(tool.B4, x, 0))
                self.actors.append(dict(**base, reason='b4', valid=1, main=count, other=count,
                                        validB4=count, gbuffer=1))
                for slot in sorted(tool.branches.SLOTS[m]):
                    self.bones.append(dict(**base, generation=vb, ticket=ticket, hypothesisOnly=1,
                            comparison='same-references', slot=slot, index=slot, status='rigid',
                            **pose(tool.B5, x, 2.172)))

    def draw(self, frame, vb, model, lod, passes):
        for offset, stride, first, count in tool.draws.PAIRS[model][lod]*passes:
            self.draws.append([frame, frame, frame*20, 1, len(self.draws), vb, offset, stride, vb,
                               0, 2, first, count, 0, 1, 0, 0, 0, 0, 0])

    def write(self, name, fields, rows):
        with (self.folder/name).open('w', encoding='ascii', newline='') as stream:
            writer = csv.writer(stream, delimiter='\t' if name.endswith('tsv') else ',')
            writer.writerow(fields)
            for row in rows:
                writer.writerow([row[k] for k in fields] if isinstance(row, dict) else row)

    def audit(self):
        self.write('core-copy.csv', self.copies[0].keys(), self.copies)
        self.write('core-bounds.csv', self.boxes[0].keys(), self.boxes)
        self.write('core-draw.csv', HEADER.split(','), self.draws)
        self.write('core-b5-hypothesis.tsv', self.slots[0].keys(), self.slots)
        self.write('core-actors.tsv', tool.branches.ACTORS, self.actors)
        self.write('core-actors-b5.tsv', tool.branches.BRANCHES, self.bones)
        return tool.audit(self.folder)

    def test_pair_gap_is_a_rejection_with_context(self):
        self.draws = [r for r in self.draws if not (r[1] == 12 and r[5] == 83)]
        with self.assertRaisesRegex(tool.MissingPair, 'missing paired meshes in combat') as error:
            self.audit()
        first = error.exception.context
        self.assertEqual((first['frame'], first['sample'], first['seen_models']), (12, 12, [8070]))

    def test_transition_error_reports_frames_and_threshold(self):
        for row in self.draws:
            if row[1]>=10:row[2]+=961
        with self.assertRaisesRegex(ValueError,r"8070 alone F8, 8070\+1010 F10, gap 1001 ms; .*F6.*1\.\.1000 ms"):
            self.audit()
        for row in self.draws:
            if row[1]>=10:row[2]-=1
        self.audit()

    def test_gap_does_not_authorize_a_marker(self):
        samples = [dict(frame=f, paired=f != 12, ms=f*10) for f in range(10, 14)]
        for r in samples[1:]:
            r['source'] = r['frame']-1
        first = dict(frame=12, seen_models=[8070], camera_ms=120)
        seat = dict(verified=1, verified_runs=[[11, 11]], writes=3,
                    rejected={12: "missing", 13: "missing source"},
                    hud=dict(synchronized_seat=True, frame=11))
        gap = tool.gap_summary(first, {10, 12}, samples, seat)
        self.assertTrue(gap['hud_immediately_before_gap'])
        self.assertFalse(gap['owner_known'] or gap['marker_approved'] or gap['live_publish'])
        self.assertEqual(gap['trainer_draw_absent'], [[12, 12]])
        self.assertEqual(gap['seat_rejected'], [[12, 13]])
        self.assertRaises(ValueError, tool.gap_summary, first, {10}, samples, seat)
        self.assertRaises(ValueError, tool.gap_summary, dict(first, camera_ms=119), {12}, samples, seat)
        seat['hud']['frame'] = 12
        self.assertRaises(ValueError, tool.gap_summary, first, {12}, samples, seat)
        seat.update(verified=3, verified_runs=[[11, 13]], rejected={})
        self.assertRaises(ValueError, tool.gap_summary, first, {12}, samples, seat)

    def test_transition_and_gap(self):
        data = self.audit()
        self.assertEqual(data['mesh_segments'], [[11, 13], [15, 15]])
        self.assertEqual(data['last_solo_sample_frame'], 8)
        self.assertEqual(data['first_co_draw_sample_frame'], 10)
        self.assertEqual(data['player_candidate']['generation'], 61)
        self.assertEqual(data['trainer_candidate']['generation'], 83)
        self.assertTrue(data['hypothesis_only'] and data['training_only'])
        self.assertFalse(data['owner_known'] or data['live_publish'])

    def test_conflict_breaks_track_and_unresolved_not_counted(self):
        self.bones[9]['comparison'] = 'different-references'
        self.bones[14]['comparison'] = 'other-unresolved'
        info = self.audit()
        self.assertEqual(info['mesh_segments'], [[11, 11], [13, 13], [15, 15]])
        self.assertEqual(info['selector_counts'], dict(same_references=2, rejected=1, unresolved=1))
        self.assertEqual(info['rejected_frames'], [12])

    def test_extra_trainer_generation(self):
        self.copies.append(dict(self.copies[-1], dst=84))
        self.boxes.append(dict(self.boxes[-1], dst=84))
        with self.assertRaises(ValueError):
            self.audit()

    def test_extra_draw_same_buffer_or_unknown_generation(self):
        for vb in (83, 86):
            with self.subTest(vb=vb), self.assertRaises(ValueError):
                self.draw(15, vb, 1010, 'low', 3)
                self.audit()
            del self.draws[-6:]

    def test_single_medium_and_low_shadow_are_one_candidate(self):
        self.actors[1].update(gbuffer=0, main=1, other=1, validB4=1)
        self.actors.insert(2, dict(self.actors[1], lod='medium', gbuffer=1, main=2, other=2, validB4=2))
        self.bones[4]['lod'] = 'medium'
        with self.assertRaisesRegex(ValueError, 'LOD mismatch'):
            self.audit()
        self.draws = [r for r in self.draws if not (r[1] == 11 and r[5] == 83)]
        self.draw(11, 83, 1010, 'medium', 2)
        self.draw(11, 83, 1010, 'low', 1)
        self.draws.sort(key=lambda r: r[1])
        self.audit()
        self.actors[1]['b4PosX'] = 40
        with self.assertRaises(ValueError):
            self.audit()

    def test_session_not_accepted(self):
        (self.folder/'AC6VR.log').write_text('garage session\n', encoding='ascii')
        with self.assertRaises(ValueError):
            self.audit()

    def test_reject_bad_links_and_ambiguities(self):
        for row, key, value in [(self.boxes[0], 'min_x', -2), (self.copies[0], 'truncated', 1),
                                (self.slots[0], 'refs', 1), (self.slots[0], 'index1', 58),
                                (self.slots[-1], 'b5PosX', 15), (self.bones[4], 'generation', 3),
                                (self.bones[4], 'ticket', 8), (self.actors[1], 'gbuffer', 2),
                                (self.actors[1], 'main', 6), (self.bones[0], 'index', 10),
                                (self.bones[0], 'ownerKnown', 1)]:
            old = row[key]
            with self.subTest(key=key), self.assertRaises(ValueError):
                row[key] = value
                self.audit()
            row[key] = old

    def test_shadow_window(self):
        path = self.folder/'AC6VR.log'
        start = path.read_text(encoding='ascii')
        self.assertEqual(tool.extra_frames(self.folder), set())
        for i in range(4):
            start += (f'AC TEST static seat frame={50+i} elapsed={4000+i*25} '
                      f'from={49+i if i else 0} next={int(i<3)} readAtSeat={int(i>0)}\n')
        path.write_text(start, encoding='ascii')
        self.assertEqual(tool.extra_frames(self.folder), {52, 53, 54})
        path.write_text(start.replace('from=51', 'from=49'), encoding='ascii')
        with self.assertRaises(ValueError):
            tool.extra_frames(self.folder)

    def test_single_trainer_shadow(self):
        tickets = {'8070': (61, 2), '1010': (83, 3)}
        p, e = [{k:str(v) for k,v in r.items()} for r in self.actors[:2]]
        bones = [dict(r, lod='medium') if r['model']=='1010' else r
                 for r in self.bones if r['coreFrame']==11]
        medium = dict(e, lod='medium', main=2, other=2, validB4=2)
        shadow = dict(medium, lod='low', gbuffer=0)
        self.assertEqual(tool.pair([p, medium, shadow], bones, tickets, None, True), 'same_references')
        with self.assertRaises(ValueError):
            tool.pair([p, medium, shadow], bones, tickets, None)
        for change in (dict(gbuffer=1),dict(b4PosX=25),dict(main=3,other=3,validB4=3)):
            with self.assertRaises(ValueError):
                tool.pair([p, medium, dict(shadow, **change)], bones, tickets, None, True)

    def test_no_solo_evidence(self):
        self.draws = [r for r in self.draws if r[1] not in (7, 8)]
        with self.assertRaises(ValueError):
            self.audit()

    def test_moving_events_require_confirmed_source(self):
        start = ('AC TEST moving seat frame=11 elapsed=4000 from=0 next=1 readAtSeat=0\n'
                 'AC TEST moving seat frame=12 elapsed=4020 from=11 next=1 readAtSeat=1\n'
                 'AC TEST moving seat frame=13 elapsed=4040 from=12 next=1 readAtSeat=1\n')
        self.assertEqual(list(tool.moving_events(start)), [11, 12, 13])
        for bad in [start.replace('from=12', 'from=11'), start.replace('4040', '4190'),
                    start.replace('readAtSeat=1', 'readAtSeat=0'), start.replace('4000', '3999'),
                    start.replace('next=1', 'next=0'), start.splitlines()[0],
                    start+'AC TEST static seat frame=14']:
            with self.assertRaises(ValueError):
                tool.moving_events(bad)

    def test_moving_readback_shift_and_expired_last_arm(self):
        import ac_test_timing_join as timing
        path = self.folder/'AC6VR.log'
        path.write_text('AC TEST moving seat frame=11 elapsed=8960 from=0 next=1 readAtSeat=0\n'
                        'AC TEST moving seat frame=12 elapsed=8980 from=11 next=1 readAtSeat=1\n')
        camera = {11:dict(ms=8960,qpc=100),12:dict(ms=8980,qpc=110)}
        views = {k:dict(candidateSameFrame=1) for k in camera}
        fields = [a+d for a in 'pruf' for d in 'xyz']
        row = dict(zip(fields, [0,7.260576,.323,-1,0,0,0,1,0,0,0,-1]))
        probe = dict(frame=11,qpc=100,model=8070,ownerKnown=0,xrTime=0,unitsPerMetre=1,valid=1,**row)
        read = dict(coreFrame=12,qpc=110,verticalRad=.7853982,**row)
        self.write('manual-camera.tsv',read.keys(),[read])
        self.write('seat-probe.tsv',probe.keys(),[probe])
        with patch.object(timing,'cameras',return_value=camera), \
             patch.object(timing,'read_views',return_value=(views,{},10000000)):
            self.assertEqual(tool.moving_frames(self.folder), {13})
            self.assertEqual(tool.extra_frames(self.folder),set())
            for change in [dict(qpc=110),dict(model=1010),dict(px=.002),dict(fz=0),dict(valid=0)]:
                self.write('seat-probe.tsv',probe.keys(),[dict(probe,**change)])
                with self.assertRaises(ValueError):
                    tool.moving_frames(self.folder)


if __name__ == '__main__':
    unittest.main()
