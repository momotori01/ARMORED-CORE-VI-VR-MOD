"""Synthetic, image-free AC TEST archive. No game, screen, device or controls."""
import csv
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import garage_draw_review as d


def draw(rt, fmt, ps='', refs=''):
    row = dict.fromkeys(d.BASE, '0')
    row.update(list='1', ordinal=str(rt), kind='draw', rt=str(rt), w='1920', h='1080',
               fmt=str(fmt), back=str(int(rt==4)), rtCount='1', ps=ps, boundPixelSRVs=refs,
               topology='4', count='6', instances='1', input='SV_Position0@0:0:16',
               stride0='8', geometry='', constantChanges='')
    return row


def rows(image):
    a = [draw(1,28), draw(2,24,'ToneMap_PostOETFPS.ppo.pdb'),
         draw(3,28,refs='2.0:t0.0=1:1920x1080:28'),
         draw(4,24,'GXSimple_BlendUI_SDR2SDR_F.ppo.pdb',
              '2.0:t0.0=2:1920x1080:24;2.1:t1.0=3:1920x1080:28')]
    if image:
        for r in a:
            r.update(dict.fromkeys(d.EXTRA,''))
        y = 133 if image==2 else 513
        b = f'90,{y},92,{y+48}'
        a[0].update(inputStatus='input', xyDigest=f'{image:08x}', attributeDigest='01234567',
                    bounds=b,quadCount='1',quadBounds=b,cbPrefix='1:b1.0=observed:4:0:01234567')
    return a


class Observe(unittest.TestCase):
    def setUp(self):
        self.make_fixture(4)

    def make_fixture(self,last):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)/'ac-test-20261222-060000-5000'
        self.folder.mkdir()
        self.log = self.folder/'AC6VR.log'
        lines = [f'AC TEST directory created: {self.folder.name}','AC TEST OPERATION route,']
        for n in range(1,last+1):
            (self.folder/f'inspect-{n:03}.txt').write_bytes(f'{n*20}\n{n*1500}\nOPERATION\n'.encode())
            if n==2:
                lines.append(self.save(n,False))
            if n in (2,last):
                lines.append(self.save(n,True))
            lines.append(f'Inspection {n} ready frame={20*n} stage=0')
            if n==last-2:
                lines.append(f'Inspection accepted one step on frame {20*n} stage=0')
        lines.append(f'Inspection closed after {last} images')
        self.log.write_text('\n'.join(lines),encoding='utf8')
        self.second = self.folder/'garage-motion-80.tsv'

    def save(self,n,motion):
        f = 20*n
        p = self.folder/f'garage-{"motion" if motion else "hud"}-{f}.tsv'
        with p.open('w',encoding='ascii',newline='') as out:
            kind = 'garageMotion' if motion else 'garage'
            out.write(f'# {kind}={n}\tcoreFrame={f}\tqpc={n*1500}\tfrequency=1000\tpresent={f}'
                      '\trows=4\tdropped=0\tback=4\n')
            csvout = csv.DictWriter(out,d.BASE+d.EXTRA if motion else d.BASE,
                                    delimiter='\t',lineterminator='\n')
            csvout.writeheader()
            csvout.writerows(rows(n if motion else None))
        label = 'motion' if motion else 'command candidate'
        return f'Garage {label} image={n} frame={f} present={f} qpc={n*1500} frequency=1000 rows=4'

    def test_no_image(self):
        report = d.review([self.folder])['archives'][0]
        self.assertEqual(report['selection'],'unresolved')
        result = report['motion']
        self.assertEqual(result['input_space_only']['rail']['delta_input_y'],380)
        self.assertEqual(result['aligned_changes']['xyDigest'],[[1,1]])
        self.assertEqual(result['aligned_changes']['attributeDigest'],[])
        self.assertFalse(list(self.folder.glob('*.req')))

    def test_delayed(self):
        self.make_fixture(5)
        r = d.inspect(self.folder)[0]
        self.assertEqual(r['motion']['image'],5)
        self.assertEqual(r['motion']['input_space_only']['rail']['delta_input_y'],380)
        self.log.write_bytes(self.log.read_bytes().replace(b'on frame 60 stage=0',b'on frame 60 stage=1'))
        with self.assertRaisesRegex(ValueError,'interrupted'):
            d.inspect(self.folder)

    def test_reference(self):
        a = rows(2)[0]
        b = rows(4)[0]
        for before,after in (([a,a],[b]),([a],[a]),([a],[b,a]),
                             ([a],[dict(b,inputStatus='',**dict.fromkeys(d.EXTRA[2:],''),
                                         cbPrefix='')])):
            self.assertFalse(d.pair(before,after)['input_space_only'])
        overlay = dict(a, bounds='113,450,443,498',quadBounds='113,450,443,498')
        self.assertEqual(d.candidates([overlay])['coop_footprint'],[[1,113,450,443,498]])
        self.assertFalse(d.candidates([a,b])['coop_footprint'])

    def test_malformed(self):
        data = self.second.read_bytes()
        for old,new in [(b'dropped=0',b'dropped=1'),(b'frequency=1000',b'frequency=1001'),
                        (b'90,513',b'nan,513'),(b'coreFrame=80',b'coreFrame=40'),
                        (b'90,513,92,561\n',b'90,513,92,999\n'),(b'UI_SDR',b'UI_HDR')]:
            with self.subTest(old=old):
                self.assertIn(old,data)
                self.second.write_bytes(data.replace(old,new))
                with self.assertRaises(ValueError):
                    d.inspect(self.folder)

    def test_changed_census(self):
        f = self.folder/'garage-motion-40.tsv'
        f.write_bytes(f.read_bytes().replace(b'1920\t1080\t28\t0\t1\t0\t0\t',
                                              b'1920\t1080\t28\t0\t1\t0\t6\t'))
        with self.assertRaisesRegex(ValueError,'disagree'):
            d.inspect(self.folder)

    def test_rejected(self):
        self.log.write_bytes(self.log.read_bytes().replace(
            b'accepted one step on frame 40 stage=0',b'rejected stale or changed game image 40'))
        with self.assertRaisesRegex(ValueError,'interrupted'):
            d.inspect(self.folder)

    def test_orphans(self):
        (self.folder/'garage-motion-80.tsv.partial').write_bytes(b'test')
        with self.assertRaisesRegex(ValueError,'unexpected'):
            d.inspect(self.folder)

    def test_sequence(self):
        a = rows(2)[0]
        value = d.compare([a,a],[dict(a,pso='789'),dict(a,count='30'),a])
        self.assertEqual(value['structural_edits'][0]['after'],[2])


if __name__=='__main__':
    unittest.main()
