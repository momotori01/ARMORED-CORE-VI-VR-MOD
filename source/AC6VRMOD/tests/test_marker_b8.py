"""Offline actor draw clock joins. No HUD imagery, runtime or capture needed."""
import csv
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_marker_turn as turn


class DrawJoin(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.directory = Path(temp.name)
        self.b8 = dict(zip(turn.b8.FIELDS, ("1 42 medium 61 62 43 100 121 122 5 2 "
                                             "83 84 44 100 141 142 5 2 63 1 same").split(), strict=True))
        self.view = dict(coreFrame=42, intervalId=8, beginQpc=99, candidateFrame=42, candidateSameFrame=1,
                         intervalValid=1, frequency=10000000, qpc=151)
        self.actors = [dict(model=m, paired=1, valid=1, b5Candidate=1, coreFrame=42, sample=1,
                            lod=lod, generation=g, ticket=t, submission=s, submitQpc=150,
                            qpcFrequency=10000000, b4BindQpc=100, b4BeginQpc=110, b4EndQpc=120,
                            b5BindQpc=101, b5BeginQpc=130, b5EndQpc=140)
                       for m, lod, g, t, s in ((8070, "full", 61, 62, 43), (1010, "medium", 83, 84, 44))]
        self.camera = [-1.,0.,0., 0.,1.,0., 0.,0.,-1., 0.,0.,0., .785398]
        self.hud = dict(session=self.directory.name, frame=42, hud_qpc=151, marker=[960.,540.],
                        actor=dict(generation=83, ticket=84, lod="medium", sample=1),
                        clocks=dict(coreFrame=42, qpc=151, intervalId=8, frequency=10000000,
                                    generation=61, ticket=62, submission=43, submitQpc=150,
                                    bindQpc=100, beginQpc=121, endQpc=122),
                        anchors=dict(b4=dict(point=[0.,0.,-50.], relative=dict(pixel=[960.,539.75]),
                                             world=dict(pixel=[960.,539.75]), without_lens_offset=[960.,540.],
                                             readback_pixel=[960.,540.])))

    def evidence(self, extra=()):
        for filename, rows in (("actor-b8.tsv", [self.b8, *extra]), ("view-timing.tsv", [self.view]),
                               ("core-actor-timing.tsv", self.actors)):
            with (self.directory/filename).open("w", newline="") as f:
                writer = csv.DictWriter(f, fieldnames=rows[0], delimiter="\t")
                writer.writeheader()
                writer.writerows(rows)
        return turn.b8.at_hud(self.directory, self.hud)

    def project(self, evidence):
        return turn.trainer_projection(self.hud, evidence, self.camera, self.camera)

    def test_equality_uses_draw_without_correcting_lens(self):
        for same_bytes in (0, 1):
            self.b8.update(sameBytes=same_bytes)
            evidence = self.evidence()
            self.assertFalse(evidence["comparison"]["same_submission"])
            self.assertFalse(evidence["projection_authorized"])
            self.assertEqual(evidence["trainer"]["submission"], 44)
            self.assertEqual(self.project(evidence)["b4"]["delta_px"], [0., -.25])

    def test_full_and_low(self):
        for lod, begin in (("low",141), ("full",121)):
            self.b8.update(lod=lod, trainerBegin=begin, trainerEnd=begin+1)
            self.hud["actor"]["lod"] = self.actors[1]["lod"] = lod
            self.assertIn("b4", self.project(self.evidence()))

    def test_missing_or_partial(self):
        empty = turn.b8.at_hud(self.directory, self.hud)
        self.assertEqual(empty["status"], "not_recorded")
        self.assertEqual(self.project(empty), {})
        for bit in range(6):
            self.b8.update(status="different", equalMask=63^(1<<bit), sameBytes=0)
            self.assertEqual(self.project(self.evidence()), {})
        for status in ("clock","actor","lod","incomplete"):
            self.b8.update(status=status, equalMask=0)
            self.assertEqual(self.project(self.evidence()), {})
        self.b8.update(status="same", coreFrame=41, equalMask=63)
        self.assertEqual(self.evidence()["status"], "not_at_hud")
        self.assertEqual(self.project(self.evidence()), {})

    def test_draw_and_present_mismatch(self):
        for row, key, bad in (
                (self.view,"intervalId",9), (self.view,"qpc",152), (self.view,"candidateFrame",41),
                (self.view,"intervalValid",0), (self.hud,"hud_qpc",150), (self.b8,"sample",2),
                (self.b8,"trainerTicket",85), (self.b8,"trainerGeneration",85),
                (self.b8,"trainerSubmission",43), (self.b8,"playerSubmission",44),
                (self.b8,"trainerBind",111), (self.b8,"trainerBegin",139),
                (self.actors[0],"b5BeginQpc",121), (self.actors[1],"b5EndQpc",142),
                (self.actors[1],"b5BindQpc",111), (self.actors[1],"submitQpc",152),
                (self.actors[1],"sample",2), (self.hud["actor"],"ticket",85)):
            with self.subTest(key=key):
                old, row[key] = row[key], bad
                self.assertRaises(ValueError, self.evidence)
                row[key] = old
        self.assertRaises(ValueError, self.evidence, [self.b8])
        self.assertRaises(ValueError, self.project, dict(self.evidence(), session="other"))
        self.assertRaises(ValueError, self.project, dict(self.evidence(), qpc=150))


if __name__ == "__main__":
    unittest.main()
