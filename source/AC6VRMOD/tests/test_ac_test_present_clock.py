import sys
from pathlib import Path
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_present_clock as p
import ac_test_shadow as s


class PresentClock(unittest.TestCase):
    def setUp(self):
        self.camera={i:dict(qpc=1000+t,ms=t) for i,t in enumerate([0,100,5000,10000,15000,20000,29995])}
        self.views={i:dict(qpc=c["qpc"],poseEndQpc=c["qpc"]+2) for i,c in self.camera.items() if i}
        self.marks=[dict(coreFrame=i,hz=1000,ms=self.camera[i]["ms"],entryQpc=self.views[i]["qpc"],
                         clockQpc=self.views[i]["qpc"]+3,cameraQpc=self.views[i]["qpc"]+4) for i in (1,2,3)]
        self.draws={i:5000+c["qpc"] for i,c in self.camera.items() if i}
        self.camera[4]["ms"]+=3000
        self.views[4]["poseEndQpc"]+=2999
        self.commands={2}

    def run_check(self):
        return p.verify(self.camera,self.views,self.draws,self.marks,1000,self.commands)

    def test_bound_tail_without_applying(self):
        entry,profile=self.run_check()
        self.assertEqual(entry[4],15000)
        self.assertEqual(profile["late_after_10s"],[4])
        self.assertFalse(profile["tail_used_for_commands"])

    def test_reject_active_gap(self):
        self.commands.add(4)
        with self.assertRaises(ValueError):
            self.run_check()
        self.commands.remove(4)
        self.marks[1]["clockQpc"]+=120
        with self.assertRaises(ValueError):
            self.run_check()

    def test_reject_mismatched_present(self):
        self.draws[4]+=11
        with self.assertRaises(ValueError):
            self.run_check()

    def test_missing_entry(self):
        del self.marks[0]
        with self.assertRaises(ValueError):
            self.run_check()

    def test_contradictory_wall_clock(self):
        self.camera[4]["ms"]-=500
        with self.assertRaises(ValueError):
            self.run_check()
        self.camera[4]["ms"]+=3000
        with self.assertRaises(ValueError):
            self.run_check()

    def test_unapplied_offers_still_rejected_by_default(self):
        with self.assertRaises(ValueError):
            s.cross_check({6:{}},[dict(write=5)],{}, {5:dict(visits=0)})


if __name__=="__main__":
    unittest.main()
