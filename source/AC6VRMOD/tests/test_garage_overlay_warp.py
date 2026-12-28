"""No devices or user input. Set AC6_OVERLAY_ARCHIVES to the archived addons folder."""
from copy import deepcopy
import os
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0,str(Path(__file__).resolve().parent))
import garage_overlay_warp as warp


def fixture(timestamp):
    phase=dict(row='design',points=[[91,157,.01,.01]]*6)
    sample=dict(guide_max_error=.2,band_max_error=.2)
    gap=dict(pitch=63.3,interpolated_center=[277.5,474],neighbor_alignment=True,gap_has_ink=False)
    report=dict(run=str(timestamp),first=phase,last=dict(phase,row='operation'),
                samples=[sample]*4,input_authorized=False,coop_layout=gap)
    return dict(qpc=timestamp,frequency=10000000,report=report)


class Overlay(unittest.TestCase):
    def test_independent(self):
        a,b=fixture(300),fixture(350)
        self.assertTrue(warp.compatible(a,b))
        self.assertFalse(warp.compatible(a,a))
        b['qpc']=a['qpc']
        self.assertFalse(warp.compatible(a,b))

    def test_layout_change(self):
        a=fixture(300)
        for field,value in [('pitch',64),('interpolated_center',[280,473.5]),
                            ('neighbor_alignment',False),('gap_has_ink',True)]:
            b=fixture(350)
            b['report']['coop_layout'][field]=value
            self.assertFalse(warp.compatible(a,b))
        b=fixture(350)
        b['report']['first']['points'][0][0]+=1
        self.assertFalse(warp.compatible(a,b))

    @unittest.skipUnless(os.environ.get('AC6_OVERLAY_ARCHIVES'),'optional real archives')
    def test_archives(self):
        root=Path(os.environ['AC6_OVERLAY_ARCHIVES'])
        locale=warp.stock.reference(next(root.glob('ac-test-20261221-205841-*')))
        a,b=[warp.observe(next(root.glob(f'ac-test-*-{pid}')),locale) for pid in (36356,59876)]
        for x,y in ((a,b),(b,a)):
            self.assertEqual([warp.proof(x,y,n)[-1] for n in range(1,6)],
                             [False,True,False,True,False])
        self.assertFalse(warp.proof(a,a,2)[-1])
        with patch.object(warp.stock,'identify',return_value=None):
            self.assertFalse(warp.proof(a,b,2)[-1])
        stale=deepcopy(a)
        stale['report']['samples'][1]['frame']-=1
        self.assertFalse(warp.proof(stale,b,2)[-1])
        edited=deepcopy(b)
        edited['report']['samples'][0]['pixels']['row_centers'][5]=474
        self.assertFalse(warp.proof(edited,a,2)[-1])


if __name__=='__main__':
    unittest.main()
