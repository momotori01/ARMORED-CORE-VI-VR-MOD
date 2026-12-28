from pathlib import Path
import sys
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_scene_audit as s


class SceneAudit(unittest.TestCase):
    def setUp(self):
        self.row = dict.fromkeys(s.FIELDS,0)
        self.row.update(coreFrame=50,qpc=240,source=49,writeQpc=200,readQpc=205,
                        unmatched=2,nullWrites=1,otherWrites=1,generation=61,ticket=2,
                        submission=6515,bindQpc=130,beginQpc=140,endQpc=145,submitQpc=190,ordered=1,
                        mode=0,stage=5,extended=2,finite=7,perspective=3,affine=1,lens=3,compatible=1,
                        rigid=1,viewInverse=1,projectionInverse=1,vpInverse=1,orientation=1,clipSign=1,
                        focalY=3,inversePose="1,0,0,0,1,0,0,0,1,5,7,15")
        self.seat = self.row | dict(original=self.row["inversePose"]+",1",
                                    readback="1,0,0,0,1,0,0,0,1,5,7,6,1")
        self.previous = s.vector(self.seat["original"],13)
        self.latest = s.vector(self.seat["readback"],13)
        self.v = dict(coreFrame=50,qpc=240,writeQpc=200,readQpc=205,unmatchedWrites=2,
                      intervalValid=1,switches=0,reads=1,writes=1,writeOrder=3,readOrder=4,
                      clean=0,frequency=1000,beginQpc=100)
        self.actor = dict(coreFrame=50,generation=61,ticket=2,submission=6515,submitQpc=190,
                          model="8070",lod="full",paired="1",valid="1",b4EndQpc=132,b5BeginQpc=150)

    def check_row(self, **kwargs):
        return s.compare(self.row | kwargs,self.v,self.actor,self.previous,self.latest,self.seat)

    def test_prior_and_original_ambiguous(self):
        r = self.check_row()
        self.assertEqual(r["matches"], ["previous","original"])
        self.assertEqual(r["read_sequence"],"before_write")
        self.assertEqual(r["reason"],"ambiguous_lens")
        self.assertFalse(r["native_clean"])
        self.assertEqual(r["lead_ms"],55)
        self.assertEqual(r["errors"]["readback"]["position_mm"],9000)

    def test_reject_mixed(self):
        for changed in (dict(qpc=241),dict(ordered=0),dict(orientation=2),dict(extended=0),
                        dict(nullWrites=0),dict(submission=6516),dict(inversePose="nan"),
                        dict(orientation=0),dict(clipSign=0),dict(stage=1)):
            with self.subTest(changed=changed),self.assertRaises(ValueError):
                self.check_row(**changed)

    def test_nonmatches_must_be_prefix(self):
        self.v["writeOrder"]=2
        with self.assertRaises(ValueError):
            self.check_row()

    def test_solo(self):
        self.actor["paired"]="0"
        with self.assertRaises(ValueError):
            self.check_row()
        for key in ("generation","ticket","submission","mode","bindQpc","beginQpc","endQpc",
                    "submitQpc","ordered"):
            self.seat[key] = 0
        self.assertFalse(self.check_row()["paired"])

    def test_statuses(self):
        self.assertEqual(s.classify(self.row|dict(mode=2)),"relative_hypothesis")
        for i,name in enumerate(s.STAGES[:5]):
            self.assertEqual(s.classify(dict.fromkeys(s.FIELDS,0)|dict(stage=i)),name)


if __name__ == "__main__":
    unittest.main()
