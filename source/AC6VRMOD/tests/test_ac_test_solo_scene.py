from pathlib import Path
import sys
import unittest
from unittest.mock import MagicMock, patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_solo_scene as solo


class SoloSceneTest(unittest.TestCase):
    def setUp(self):
        self.native = ((0,12.8,27.173),(-1,0,0),(0,1,0),(0,0,-1))
        self.view = dict(coreFrame=15,qpc=121,frequency=1000,intervalId=7,writeQpc=110,readQpc=115,clean=0)
        self.record = {k:str(v) for k,v in self.view.items()}
        self.record.update(sourceQpc="90",source="14",flat="1",draw="",lens="",
                           original="-1,0,0,0,1,0,0,0,-1,0,12.8,27.173,.7853982",
                           readback="-1,0,0,0,1,0,0,0,-1,0,7.26,.323,.7853982")
        self.record.update(dict.fromkeys(("generation","ticket","submission","bindQpc","beginQpc",
                           "endQpc","submitQpc","ordered","mode"), "0"))

    def test_solo_no_paired_metadata(self):
        solo.seat_copy(self.record,self.view,90,self.native)
        for changed in (dict(sourceQpc="91"),dict(coreFrame="14"),dict(writeQpc="100"),
                        dict(generation="61"),dict(mode="2"),dict(draw="1"),dict(flat="0"),
                        dict(lens="2,3,0,0"),dict(original=self.record["readback"])):
            with self.subTest(change=changed),self.assertRaises(ValueError):
                solo.seat_copy(self.record|changed,self.view,90,self.native)

    def test_transition_cannot_bridge_gaps(self):
        rows={i:dict(frame=i,reason="unverified",matches=[]) for i in (8,9,10)}
        self.assertEqual([r["frame"] for r in solo.transition(rows,9)],[8,9,10])
        del rows[9]
        with self.assertRaises(ValueError):
            solo.transition(rows,9)

    @patch.object(solo.identity,"session",return_value=77)
    def test_explicit_dispatch_log(self,_):
        folder=MagicMock()
        folder.name="ac-test-20261222-061410-50280"
        log="AC TEST OPERATION route, reviewed keyboard steps only\nAC TEST recording accepted on image 8 frame 77"
        folder.__truediv__.side_effect=lambda f: MagicMock(
            read_text=MagicMock(return_value=log if f=="AC6VR.log" else "50280"),
            is_file=MagicMock(return_value=True))
        def paths(verbs):
            for i,verb in enumerate(verbs,1):
                p=MagicMock()
                p.name=f"inspect-{i:03}-999.req.used"
                p.__lt__.side_effect=lambda other,p=p:p.name<other.name
                p.stat.return_value.st_size=len(verb)
                p.read_text.return_value=verb
                yield p
        folder.glob.return_value=list(paths(["CAPTURE"]+solo.VERBS))
        self.assertEqual(solo.route(folder),77)
        for verbs in (solo.VERBS,solo.VERBS+["TRAINER_HUD"],["UP"]+solo.VERBS):
            folder.glob.return_value=list(paths(verbs))
            with self.assertRaises(ValueError):
                solo.route(folder)


if __name__=="__main__":
    unittest.main()
