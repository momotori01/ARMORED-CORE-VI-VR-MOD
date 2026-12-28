"""Pure replay checks. Supplemental closed recordings via AC6_OVERLAY_ARCHIVES."""
from copy import deepcopy
import os
from pathlib import Path
import sys
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parent))
import garage_focus_archive as review


class Focus(unittest.TestCase):
    def setUp(self):
        a=dict(image=1,frame=21,tick_ms=1000,stable=False,japanese_root=True,
               result='none',candidate='design',stage='OPERATION')
        self.items=[a,dict(a,image=2,frame=41,tick_ms=2400,stable=True,result='accepted')]

    def test_boundaries(self):
        self.assertFalse(review.stable(self.items,0))
        self.assertTrue(review.stable(self.items,1))
        self.assertFalse(review.stable(self.items,2))
        self.assertIsNone(review.select(self.items,1,None,None))
        for i,k,value in [(0,'result','accepted'),(0,'stage','AC_TEST'),(0,'japanese_root',False),
                          (1,'image',3),(1,'frame',21),(1,'result','rejected'),(1,'stable',False),
                          (1,'stage','LOCKED'),(1,'candidate','operation'),(1,'tick_ms',2199),
                          (1,'tick_ms',13001),(1,'japanese_root',False)]:
            with self.subTest(k=k,i=i,value=value):
                changed=deepcopy(self.items)
                changed[i][k]=value
                self.assertFalse(review.stable(changed,1))

    def test_overlap(self):
        for stage in ('AC_TEST','AC_TEST_CONFIRM','AC_TEST_SELECT_YES','LOCKED'):
            mimic=[dict(x,stage=stage) for x in self.items]
            self.assertFalse(review.stable(mimic,1))
        for label in (None,'test','mission','yes','no','previous'):
            mimic=[dict(x,candidate=label) for x in self.items]
            self.assertFalse(review.stable(mimic,1))

    @unittest.skipUnless(os.environ.get('AC6_OVERLAY_ARCHIVES'),'closed recordings optional')
    def test_recordings(self):
        root=Path(os.environ['AC6_OVERLAY_ARCHIVES'])
        refs=review.stock.reference(root/'ac-test-20261221-205841-57012')
        events,run=review.scan(root/'ac-test-20261222-071632-48424',refs)
        _,other=review.scan(root/'ac-test-20261222-065434-36356',refs)
        self.assertEqual(len(events),13)
        self.assertEqual([e['frame'] for i,e in enumerate(events) if review.select(events,i,run,other)],
                         [4961,5021])
        self.assertIsNone(review.select(events,1,run,run))
        for k in ('image','frame'):
            bad=deepcopy(run)
            bad['draws'][2][k]+=1
            self.assertIsNone(review.select(events,1,bad,other))
        bad=deepcopy(run)
        bad['draws'][2]=deepcopy(bad['draws'][4])
        bad['draws'][2].update(image=2,frame=events[1]['frame'])
        self.assertIsNone(review.select(events,1,bad,other))


if __name__=='__main__':
    unittest.main()
