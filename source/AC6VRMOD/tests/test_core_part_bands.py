"""CPU-only tests for aggregate band evidence. No capture required."""
from pathlib import Path
import sys,unittest
import numpy as np
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import core_part_bands as b
import tempfile
def fixture():
    first=dict(uploadFrame='70',submit='20',copy='1',generation='63',offset='416144',status='position-only')
    rows=[dict(first,band=str(i),refs='0',centerGroups='0',centerZMask='0'*16,
               loX='',loY='',loZ='',hiX='',hiY='',hiZ='',minAbsX='') for i in range(66)]
    for j,y,n in [(25,7.1,1),(29,7.5,2)]:
        rows[j].update(loX='-.15',loY=str(y),loZ='.1',hiX='.15',hiY=str(y),hiZ='.25',minAbsX='.1',refs=str(n))
    for i in range(25,30):
        rows[i].update(centerGroups='1',centerZMask=f'{15<<33:016x}')
    whole=np.array([[-.15,7.1,.1],[.15,7.5,.25]])
    return rows,first,whole,3
class TestBands(unittest.TestCase):
    def test_side_masks(self):
        r=fixture()
        for row in r[0]:
            row.update(negXGroups='0',negXZMask='0'*16,posXGroups='0',posXZMask='0'*16)
        # The synthetic group straddles all three strips.
        for j in range(25,30):
            r[0][j].update(negXGroups='1',negXZMask=f'{15<<33:016x}',posXGroups='1',posXZMask=f'{15<<33:016x}')
        row=b.decode(*r)[27]
        self.assertEqual(b.strip(row,.125),'center')
        self.assertEqual(b.strip(row,.169331),'posX')
        self.assertEqual(b.strip(row,-.25),'negX')
        self.assertEqual(b.evidence(row,.169331,.172750),'possible')
        self.assertEqual(b.evidence(row,-.25,.172750),'possible')
        self.assertEqual(b.evidence(row,.250001,.172750),'outside-grid')
        self.assertEqual(b.evidence(row,.17,2),'outside-grid')
        self.assertEqual(b.evidence(row,.22,1.5),'clear-in-proxy')
        neg=dict(row,negX=dict(groups=0,mask='0'*16))
        self.assertEqual(b.evidence(neg,-.17,.172750),'clear-in-proxy')
        self.assertEqual(b.evidence(neg,.17,.172750),'possible')
        for k,val in [('posXGroups','2'),('negXGroups','-1'),('posXZMask','XYZ'),('negXGroups','0')]:
            orig=r[0][27][k];r[0][27][k]=val
            with self.assertRaises(ValueError):b.decode(*r)
            r[0][27][k]=orig
        del r[0][20]['posXZMask']
        with self.assertRaises(ValueError):b.decode(*r)
    def test_schema(self):
        with tempfile.TemporaryDirectory() as tmp:
            path=Path(tmp)/'core-part-bands.tsv'
            for header in (b.HEADER,b.EXTENDED,b.HEADER+' bad',b.EXTENDED+' posXGroups'):
                path.write_text(header.replace(' ','\t')+'\n')
                if header in (b.HEADER,b.EXTENDED):self.assertEqual(list(b.records(path.parent)),[])
                else:
                    with self.assertRaises(ValueError):b.records(path.parent)
    def test_pitch(self):
        self.assertEqual([b.band(x) for x in [-1,4,4.125,7.260576,11.999,12]],[0,1,2,27,64,65])
        with self.assertRaises(ValueError):b.band(float('nan'))
    def test_span_without_vertices(self):
        v=b.decode(*fixture())
        self.assertEqual(v[27]['refs'],0)
        self.assertEqual(b.evidence(v[27],0,.157),'possible')
        self.assertEqual(b.evidence(v[27],.125,.952),'clear-in-proxy')
        self.assertEqual(b.evidence(v[27],.12501,.952),'outside-grid')
        self.assertEqual(b.evidence(v[27],0,2),'outside-grid')
    def test_bad_input(self):
        for k,val in [('generation','62'),('submit','7'),('copy','4'),('uploadFrame','71'),('band','13'),
                      ('refs','1'),('centerZMask','bad'),('centerGroups','0'),('minAbsX','0')]:
            r=fixture()
            r[0][27][k]=val
            with self.assertRaises(ValueError):b.decode(*r)
        for k,val in [('refs','2'),('loY','7.6'),('loX','-4'),('hiZ','nan'),('minAbsX','1')]:
            r=fixture();r[0][25][k]=val
            with self.assertRaises(ValueError):b.decode(*r)
        r=fixture();r[0].pop()
        with self.assertRaises(ValueError):b.decode(*r)
    def test_transform(self):
        bands=b.decode(*fixture())
        m=np.array([[5.,0.,0.],[0,0,1],[0,1,0],[-1,0,0]])
        c=np.array([[4.843,7.260576,0],[0,0,-1],[0,1,0],[1,0,0]])
        r=b.sample(bands,m,c)
        self.assertEqual(r['eyeBand'],27)
        self.assertEqual(r['centerSamples'][0]['state'],'possible')
        self.assertEqual(r['centerSamples'][1]['state'],'clear-in-proxy')
    def test_empty_or_wrong_topology(self):
        root=b.ROOT/'offline/addons'
        if not root.is_dir():self.skipTest('no local capture folder')
        paths=list(root.glob('ac-test-*-21276'))
        if not paths:self.skipTest('no optional archive')
        self.assertEqual(b.topology(paths[0])[416144],[4])
        with self.assertRaisesRegex(ValueError,'no-band-record'):b.replay(paths[0])
if __name__=='__main__':unittest.main()
