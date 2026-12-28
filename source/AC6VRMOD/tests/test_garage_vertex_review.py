"""Read archived files only. Sidecar fixtures and mutations stay in a temporary copy."""
import csv
import os
from pathlib import Path
import shutil
import sys
import tempfile
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import garage_vertex_review as v

d=v.draw


def mock(row,y):
    r={k:row[k] for k in v.FIELDS[:6]}
    spans=v.spans(row)
    lo,hi=spans['vb_range'] or (0,0)
    il,ih=spans['ib_range'] or (0,0)
    stride=int(row['stride0'])
    off=32 if stride>=20 else 0
    cb=int(row['vsCB01'].split(':')[1])
    r.update(vbBytes='500000',vbBegin=str(lo),vbEnd=str(hi),ibBytes='100000' if ih else '0',
             ibBegin=str(il),ibEnd=str(ih),cbSample=str(cb if stride==24 else min(64,cb)),
             originHypotheses=f'{off},113,{y},1,1')
    return r


class Vertex(unittest.TestCase):
    def setUp(self):
        self.row=dict(kind='indexed',list='18',ordinal='5',first='4816',count='30',base='0',
                      stride0='16',off0='24128',ibOffset='0',indexSize='2',inputStatus='vertex-heap',
                      cbPrefix='0:b0.0=observed:32:0:1aa25d7f:45e5d32c',vsCB01='sm4-5:32:0')

    def test_address(self):
        item=v.observe(self.row,mock(self.row,133))
        self.assertEqual(item['ib_range'],[9632,9692])
        self.assertIsNone(item['vb_range'])
        r=dict(self.row,kind='draw',indexSize='0',first='0',count='6',stride0='12',off0='0')
        self.assertEqual(v.observe(r,mock(r,133))['vb_range'],[0,72])
        with self.assertRaises(ValueError):
            v.spans(dict(self.row,ibOffset=str(2**64-1)))

    def test_bad(self):
        s=mock(self.row,133)
        for k,x in [('first','4'),('ibEnd','8000'),('vbBegin','24128'),('vbEnd','999999'),
                    ('vbBytes','3'),('cbSample','1536'),('originHypotheses','0,nan,30,1,1'),
                    ('originHypotheses','0,1,2,1,1;0,2,3,1,1'),('originHypotheses','32,1,1,1,1')]:
            with self.subTest(key=k):
                with self.assertRaises(ValueError):
                    v.observe(self.row,dict(s,**{k:x}))

    def test_missing(self):
        r=dict(self.row,cbPrefix='')
        item=v.observe(r,dict(mock(r,133),cbSample='0',originHypotheses=''))
        self.assertFalse(item['origin_scale_by_offset'])

    @unittest.skipUnless(os.environ.get('AC6_VERTEX_ARCHIVE'),'optional closed PID 50280')
    def test_recording(self):
        root=Path(os.environ['AC6_VERTEX_ARCHIVE'])
        original=v.review(root)
        self.assertEqual(original['source'],'legacy-addresses')
        self.assertEqual(original['hypotheses'],[])
        self.assertEqual([f['frame'] for f in original['frames']],[4953,5023])
        with tempfile.TemporaryDirectory() as tmp:
            folder=Path(tmp)/root.name
            folder.mkdir()
            for pattern in ('AC6VR.log','garage-*.tsv','inspect-00[1-4].txt'):
                for p in root.glob(pattern):
                    shutil.copyfile(p,folder/p.name)
            log=(folder/'AC6VR.log').read_text(encoding='utf8',errors='replace')
            for image,frame,top in ((2,4953,133),(4,5023,513)):
                meta,_,ui=d.read(folder/f'garage-motion-{frame}.tsv',image,frame,log,True)
                _,qpc,hz,present,count,_=meta
                target=folder/f'garage-vertex-{frame}.tsv'
                with target.open('w',encoding='ascii',newline='') as out:
                    out.write(f'# garageVertex={image}\tcoreFrame={frame}\tqpc={qpc}\tfrequency={hz}'
                              f'\tpresent={present}\trows={count}\n')
                    table=csv.DictWriter(out,v.FIELDS,delimiter='\t',lineterminator='\n')
                    table.writeheader()
                    for j,i in enumerate(v.targets(ui,image==4)):
                        table.writerow(mock(ui[i],top if j<5 else 760))
                if image==2:
                    with self.assertRaisesRegex(ValueError,'incomplete vertex pair'):
                        v.review(folder)
            simulated=v.review(folder)
            self.assertEqual([x['near_rail_shift'] for x in simulated['hypotheses']],[True]*5+[False])
            self.assertEqual(simulated['screen_position'],'unverified')
            raw=target.read_bytes()
            target.write_bytes(raw.replace(b'coreFrame=5023',b'coreFrame=4953'))
            with self.assertRaisesRegex(ValueError,'wrong vertex frame'):
                v.review(folder)
            target.write_bytes(raw+raw.splitlines(keepends=True)[-1])
            with self.assertRaisesRegex(ValueError,'ambiguous vertex'):
                v.review(folder)


if __name__=='__main__':
    unittest.main()
