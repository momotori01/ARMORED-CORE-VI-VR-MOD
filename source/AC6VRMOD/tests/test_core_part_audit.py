"""Unit and optional archived negative controls. No writes to the recording."""
from pathlib import Path
import unittest,sys
import numpy as np
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import core_part_audit as a
def fields(names,*values):
    return dict(zip(names.split(),map(str,values),strict=True))
def passrow():
    return fields(a.PASSES,2,100,10,1,69,152128,1819392,'Gbuf','Gbuf',0,1,5,1920,1080,1920,1080,1,1920,1080,0,0,0)
def drawrow():
    return fields('sample frame list draw vb vb_offset stride ib ib_offset index_size first_index index_count vertex_offset instance_count first_instance truncated',
                  2,100,10,1,69,152128,44,69,0,2,0,42309,0,1,0,0)
def copyrow():
    return fields('frame submit copy dst src_heap dst_heap src_size src_offset dst_size dst_offset bytes truncated',
                  70,8,1,69,2,1,1819392,0,1819392,0,1819392,0)
def boxes():
    return [fields(a.BOXES,70,8,1,69,152128,'candidate',k,42309,1,5,-2,3,9,1) for k in [-1,11]]
class TestAudit(unittest.TestCase):
    def test_pass(self):
        self.assertEqual(a.bindpass(passrow(),drawrow()),'gbuf')
        for k in 'frame sample list draw generation offset capacity'.split():
            with self.assertRaises(ValueError):a.bindpass({**passrow(),k:'13'},drawrow())
        for k in 'partial incomplete'.split():
            self.assertEqual(a.bindpass({**passrow(),k:'1'},drawrow()),'unknown')
        for k in 'targetKnown viewKnown'.split():
            self.assertEqual(a.bindpass({**passrow(),k:'0'},drawrow()),'unknown')
        for k in 'ownerKnown suppressed'.split():
            with self.assertRaises(ValueError):a.bindpass({**passrow(),k:'1'},drawrow())
        for k in 'truncated stride ib vertex_offset first_instance'.split():
            with self.assertRaises(ValueError):a.bindpass(passrow(),{**drawrow(),k:'5'})
    def test_depth(self):
        r=dict(passrow(),vs='Dpt',ps='unknown',rtCount='0',rtW='0',rtH='0',
               depthW='8192',depthH='8192',vw='2048',vh='2048')
        self.assertEqual(a.target(r),'depth8192')
        self.assertEqual(a.target(dict(r,rtCount='1')),'unknown')
        self.assertEqual(a.target(dict(r,depthH='0')),'unknown')
        self.assertEqual(a.target(dict(r,vw='nan')),'unknown')
        self.assertEqual(a.target(dict(passrow(),rtCount='1',vs='Velo',ps='Velo')),'velocity')
        self.assertEqual(a.target(dict(passrow(),vs='ACParts',ps='ACParts')),'unclassified')
    def test_box(self):
        def calc(rows,cpy):return a.box(rows,cpy,1819392,100,152128,69)
        self.assertEqual(set(calc(boxes(),[copyrow()])),{-1,11})
        for r in [[],boxes()[:1],boxes()+boxes()[1:]]:
            with self.assertRaises(ValueError):calc(r,[copyrow()])
        for k,v in [('generation','3'),('lane','64'),('refs','0'),('loZ','nan'),('hiY','1'),('hiY','7'),
                    ('submit','2'),('uploadFrame','4'),('offset','81808'),('status','weights')]:
            r=boxes();r[1][k]=v
            with self.assertRaises(ValueError):calc(r,[copyrow()])
        for k,v in [('truncated',1),('bytes',10),('dst_offset',2),('frame',100),('src_offset',10),('src_heap',1),('dst',0)]:
            with self.assertRaises(ValueError):calc(boxes(),[{**copyrow(),k:str(v)}])
        for c in [[],[copyrow(),copyrow()]]:
            with self.assertRaises(ValueError):calc(boxes(),c)
    def test_time(self):
        p=dict(coreFrame='99',qpc='1000')
        c=dict(coreFrame='100',qpc='1200')
        s=dict(model='8070',coreFrame='100',sample='9',generation='69',ticket='2',paired='1')
        t=dict(s,valid='1',b4BindQpc='1000',b4BeginQpc='1030',b4EndQpc='1040',submitQpc='1080',qpcFrequency='10000000')
        self.assertEqual(a.checked_time(c,p,t,s),.012)
        for k,v in [('submitQpc','1201'),('submitQpc','1000'),('b4EndQpc','1029'),('ticket','3'),('sample','10'),('generation','4')]:
            with self.assertRaises(ValueError):a.checked_time(c,p,{**t,k:v},s)
    def test_position_only(self):
        p=dict(boxes()[0],status='position-only')
        geom=a.box([p],[copyrow()],1819392,100,152128,69)
        self.assertEqual(set(geom),{-1})
        self.assertEqual(a.b5coverage([],geom,303728,None,None,None,None)['state'],'position-only')
        with self.assertRaises(ValueError):a.box([p,boxes()[1]],[copyrow()],1819392,100,152128,69)
        with self.assertRaises(ValueError):a.box([dict(p,status='lane')],[copyrow()],1819392,100,152128,69)
    def test_incomplete_capture(self):
        dirs=list((a.ROOT/'offline/addons').glob('ac-test-*-15816'))
        if not dirs:self.skipTest('optional local capture')
        out=a.replay(dirs[0])
        self.assertEqual(out['mode'],'incomplete')
        self.assertIsNone(out['seatFrames'])
        self.assertFalse(out['records'])
        self.assertEqual(out['failure'],'unconfirmed trainer landing')
    def test_overlap(self):
        cam=np.vstack([np.zeros(3),np.eye(3)])
        points=dict(seat=np.array([[0,0,1.5],[4,5,6]]))
        front=np.array([[-1,-1,1],[1,1,2]])
        box=a.overlap(front,cam,cam,points)
        self.assertTrue(box['centerRay'] and box['possibleInFrustum'])
        self.assertEqual(box['relation'],'seat-sample-in-box')
        self.assertEqual(box['nearestSeatSampleM'],0)
        self.assertEqual(box['insideSamples']['seat'],1)
        self.assertFalse(box['eyeInBox'])
        self.assertEqual(box['eyeGapM'],1)
        back=a.overlap(front-[0,0,4],cam,cam,points)
        self.assertFalse(back['centerRay'] or back['possibleInFrustum'])
        edge=np.tile(np.array([[82.],[82.]]),(1,360))
        left=np.array([[-1.,-.25,1.],[-.45,.25,1.4]])
        one=a.overlap(left,cam,cam,points,edge)
        self.assertEqual(one['edgeRayHitsOf81'],[81,0])
        self.assertEqual(one['cameraXSide'],'left')
        self.assertGreater(one['nearestSeatSampleM'],0)
        self.assertFalse(one['edgeNonDiscriminating'])
        other=cam.copy();other[1,0]=other[3,2]=-1
        two=a.overlap(left,other,other,points,edge)
        self.assertEqual(two,one)
        both=a.overlap(front-[0,0,1.5],cam,cam,points,edge)
        self.assertTrue(both['edgeNonDiscriminating'])
    def test_unrelated_palette(self):
        for off in [152128,1064192,416144]:
            self.assertEqual(a.b5coverage([],{},off,{},None,None,None)['state'],'no-part-palette')
        self.assertEqual(a.b5coverage([],{},303728,{},None,None,None)['state'],'no-equal-references')
    def test_separating_plane(self):
        m=np.vstack([np.zeros(3),np.eye(3)])
        boxes={8:np.array([[-1.5,-1,-5],[-1,1,1.5]]),11:np.array([[-2.2,-2,1],[-2,2,2.5]])}
        edge=np.full((2,360),82.)
        cap=a.horizontal_limit(boxes,m,m,edge)
        self.assertEqual(cap['side'],'left')
        self.assertEqual(cap['excludedRowsOf81'],81)
        self.assertAlmostEqual(cap['inwardLimitPx'],30.294,places=2)
        boxes[8][1,0]=.1
        self.assertIsNone(a.horizontal_limit(boxes,m,m,edge))
    def test_acceptance_flags(self):
        self.assertEqual(a.camtype(None),'?')
        c=dict(valid='1',reads='1',writes='1',verticalRad='0.7853982',py='9.375')
        self.assertEqual(a.camtype(c),'9.3750')
        for k,v in [('py','9.380'),('verticalRad','nan'),('writes','0'),('valid','0')]:
            self.assertEqual(a.camtype({**c,k:v}),'?')
        with self.assertRaises(ValueError):a.unique([drawrow(),drawrow()],a.key)
        r={k+j:'0' for k in 'pruf' for j in 'xyz'}
        r.update(rx='1',uy='1',fz='-1')
        with self.assertRaises(ValueError):a.matrix(r)
        self.assertTrue(a.signature(drawrow()))
    def test_capture(self):
        dirs=list((a.ROOT/'offline/addons').glob('ac-test-*-57800'))
        if not dirs:self.skipTest('optional local capture')
        d,=dirs
        legacy=a.replay(d)
        self.assertEqual(legacy['exactPhotos'],1)
        self.assertFalse(legacy['newPassFile'])
        self.assertEqual(legacy['boxSamples'],{'303728/legacy-whole-buffer-only':9})
        self.assertTrue(next(r for r in legacy['records'] if r['frame']==9449)['candidates'][303728]['bindOnly']['edgeNonDiscriminating'])
if __name__=='__main__':unittest.main()
