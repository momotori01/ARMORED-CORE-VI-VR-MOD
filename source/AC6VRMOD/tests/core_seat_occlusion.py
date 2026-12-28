import sys,unittest
from pathlib import Path
import numpy as np
sys.path.insert(0,str(Path(__file__).resolve().parent.parent/'tools'))
import core_seat_occlusion as a
class Test(unittest.TestCase):
    def test_gradient(self):
        y=np.full((360,640),10.);y[:,:94]=190
        w,s=a.contour(y,np.full(360,91.))
        self.assertEqual(s,1)
        self.assertLessEqual(abs(w[180]-94),1)
        self.assertIsNone(a.contour(y,np.full(360,130.))[0])
        self.assertIsNone(a.contour(np.zeros_like(y),np.full(360,94.))[0])
    def test_profile(self):
        for bad in [np.zeros((4,2)),a.LOW[::-1],a.LOW[:-1]]:
            with self.assertRaises(ValueError):a.prior(bad)
    def test_transition(self):
        row=dict(valid='1',reads='1',writes='1',py='9.424',verticalRad='.7853982',rx='-1',uy='1',fz='-1')
        cams={i:row for i in range(5)}
        self.assertEqual(a.stable(cams,2),'mount')
        cams[0]=row|dict(py='7.260576')
        self.assertEqual(a.stable(cams,2),'transition')
    def test_polygon(self):
        rect=[[240,135],[400,135],[400,225],[240,225]]
        widths=np.full((2,360),80.)
        v=a.combined(widths,[rect,rect])
        self.assertTrue(v['aimCovered'])
        self.assertEqual(v['combinedPct'],31.25)
        self.assertEqual(v['centerPct'],100.)
        self.assertEqual(a.combined(widths,[[[0,0],[60,0],[60,80],[0,80]]])['combinedPct'],25.)
        with self.assertRaises(ValueError):a.front_mask([[[0,0],[4,4],[690,2]]])
    def test_horizon(self):
        ar=np.zeros((360,640))
        self.assertIsNone(a.horizon(ar)['row'])
        ar[190:]=100
        self.assertEqual(a.horizon(ar)['columns'],160)
if __name__=='__main__':unittest.main()
