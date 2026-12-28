"""Read-only replay of PID 30620 and optional PIDs 4432/33176, plus in-memory faults."""
import csv
import io
import itertools
from pathlib import Path
import runpy
import struct
import sys
import unittest
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[1]
H = runpy.run_path(str(ROOT/"tools/ac_test_hud_draws.py"))
SELECT = H["select"]
CAPTURE = Path("offline/addons/ac-test-20261222-011535-30620")
CONTROL = Path("offline/addons/ac-test-20261221-222420-62352")
FRAMES = (10039,10095,10096)
EXPECTED = (94,95,*range(97,113))
WRITES = [101,102,103,104,105,107,108,109]


def renumber(rows):
    # Preserve command ordering after inserting, dropping or swapping draws.
    # This prevents malformed ordinals from trivially detecting a mutated case.
    return [dict(row,ordinal=str(i)) for i,row in enumerate(rows,1)]


class HUDDraws(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cases = [H["load"](CAPTURE/f"hud-passes-{frame}.tsv") for frame in FRAMES]

    def test_measured_target_and_drift(self):
        self.assertEqual(sorted(p.name for p in CAPTURE.glob("hud-passes-*.tsv")),
                         [f"hud-passes-{n}.tsv" for n in FRAMES])
        for (meta,rows),present,target in zip(self.cases,(4,60,61),(230,230,229)):
            actual = SELECT(meta,rows)
            self.assertEqual(meta["present"],present)
            self.assertEqual(tuple(x["ui"] for x in actual),EXPECTED)
            self.assertEqual([x["ui"] for x in actual if x["stencil_mask"]],WRITES)
            self.assertEqual({x["target"] for x in actual},{target})
            self.assertEqual({x["object_id"] for x in actual},{None})
            on_target = [i for i,r in enumerate(rows,1) if r["rt"]==str(target)]
            self.assertEqual(len(on_target),130)
            self.assertEqual([x["row"] for x in actual],[on_target[n-1] for n in EXPECTED])
            self.assertEqual(rows[on_target[95]-1]["instances"],"4")
            shifts = [x["ordinal"]-x["ui"] for x in actual]
            self.assertEqual(shifts,[3]*4+[4]+[5]*13 if present==4 else [0]*18)
            if present==4:
                other = [i for i,r in enumerate(rows,1) if r["list"]=="16" and r["rt"]!="230"]
                self.assertEqual(other,[240,250,260,301,303])
                self.assertEqual(actual[-1]["ordinal"],117)
                self.assertNotEqual(actual[-1]["row"],on_target[0]+111)

    def test_measured_packet(self):
        meta,_ = self.cases[-1]
        path = CAPTURE/"display.ac6hud"
        header = struct.Struct("<8s7I2q13f")
        with path.open("rb") as f:
            magic,w,h,fmt,frame,present,reads,writes,qpc,hz,*_ = header.unpack(f.read(header.size))
        self.assertEqual((magic,w,h,fmt,reads,writes),(b"AC6DSP01",1920,1080,28,1,1))
        self.assertGreater(hz,0)
        self.assertEqual((frame,present,qpc),(meta["coreFrame"],meta["present"],meta["qpc"]))
        self.assertEqual(path.stat().st_size,header.size+8*w*h)

    def test_control_has_only_the_112_common_draws(self):
        if not CONTROL.exists():
            self.skipTest("local enemy-free control unavailable")
        for index,frame in enumerate((5456,5512,5513)):
            with (CONTROL/f"hud-passes-{frame}.tsv").open(encoding="ascii",newline="") as f:
                meta = dict(pair.split("=") for pair in f.readline().strip()[2:].split("\t"))
                meta = {k:int(v) for k,v in meta.items()}
                rows = list(csv.DictReader(f,delimiter="\t",quoting=csv.QUOTE_NONE))
            control = H["ui_writers"](meta,rows)
            measured = H["ui_writers"](*self.cases[index])
            self.assertEqual(len(control),112)
            self.assertEqual([H["shape"](r) for _,r in control],
                             [H["shape"](r) for j,(_,r) in enumerate(measured,1) if j not in EXPECTED])
            self.assertEqual(SELECT(meta,rows),[])

    def test_no_partial_selection(self):
        # All 18 draws and the intervening common draw are mandatory.
        for meta,rows in self.cases:
            group = H["ui_writers"](meta,rows)
            window = [i-1 for i,_ in group[93:112]]
            for i in window:
                for bad in (rows[:i]+rows[i+1:], rows[:i]+[rows[i]]+rows[i:]):
                    self.assertEqual(SELECT(dict(meta,rows=len(bad)),renumber(bad)),[])
                # Wrong destination but same width, height and format.
                wrong = rows.copy()
                wrong[i] = dict(rows[i],rt="99999")
                self.assertEqual(SELECT(meta,wrong),[])
            for i,j in itertools.combinations(window,2):
                swapped = rows.copy()
                swapped[i],swapped[j] = swapped[j],swapped[i]
                self.assertEqual(SELECT(meta,renumber(swapped)),[],(meta["coreFrame"],i,j))
                # Balanced duplication with a missing command. The count stays 130.
                duplicate = rows.copy()
                duplicate[j] = rows[i]
                self.assertEqual(SELECT(meta,renumber(duplicate)),[],(meta["coreFrame"],i,j))

    def test_present_four_profiles_are_atomic(self):
        early_meta,early = self.cases[0]
        settled_meta,settled = self.cases[1]
        early_group = H["ui_writers"](early_meta,early)
        settled_group = H["ui_writers"](settled_meta,settled)
        meta = dict(settled_meta,present=4)
        self.assertEqual(tuple(x["ui"] for x in SELECT(meta,settled)),EXPECTED)
        self.assertEqual(SELECT(dict(early_meta,present=60),early),[])
        # First six signatures differ. All 62 nontrivial splices must fail.
        for mask in range(1,63):
            mixed = settled.copy()
            for k in range(6):
                if mask & (1<<k):
                    i,row = settled_group[93+k]
                    mixed[i-1] = dict(row,boundPixelSRVs=early_group[93+k][1]["boundPixelSRVs"])
            self.assertEqual(SELECT(meta,mixed),[],mask)
        split = settled.copy()
        i,row = settled_group[98]
        split.insert(i,dict(row,rt="90001"))
        self.assertEqual(SELECT(dict(meta,rows=len(split)),renumber(split)),[])
        # A complete profile is insufficient if another target is substituted.
        wrong = settled.copy()
        wrong[i-1] = dict(row,rt="90001")
        self.assertEqual(SELECT(meta,wrong),[])

    def test_measured_81_columns(self):
        folder = CAPTURE.parent/"ac-test-20261222-013402-4432"
        if not folder.is_dir():
            self.skipTest("local PID 4432 recording unavailable")
        for n,stage in ((9680,4),(9736,60),(9737,61)):
            meta,rows = H["load"](folder/f"hud-passes-{n}.tsv")
            self.assertEqual(meta["present"],stage)
            got = SELECT(meta,rows)
            self.assertEqual(tuple(x["ui"] for x in got),EXPECTED)
            self.assertEqual([x["ui"] for x in got if x["stencil_mask"]],WRITES)
            def where(field,value):
                return [x["ui"] for x in got if x["extended"][field]==value]
            self.assertEqual(where("psoStencilOpWrite",1),[101,102,104,107,108])
            self.assertEqual(where("psoStencilCompareRead",1),[102,103,104,105,108,109])
            self.assertEqual(where("rt0WriteMask",0),[101,102,104,107,108])
            self.assertEqual(where("rt0WriteMask",15),[i for i in EXPECTED if i not in where("rt0WriteMask",0)])
            self.assertEqual(where("depthEnable",0),list(EXPECTED))
            self.assertTrue(all(x["object_id"] is None for x in got))

    def test_full_early_route_on_matched_present(self):
        folder = CAPTURE.parent/"ac-test-20261222-015920-33176"
        if not folder.is_dir():
            self.skipTest("local PID 33176 recording unavailable")
        early = H["load"](folder/"hud-passes-9772.tsv")
        pending = H["load"](folder/"hud-passes-9828.tsv")
        meta,rows = H["load"](folder/"hud-passes-9829.tsv")
        self.assertEqual(tuple(x["ui"] for x in SELECT(*early)),EXPECTED)
        self.assertEqual(SELECT(*pending),[])  # different textures and PS b1 on 99/100
        selected = SELECT(meta,rows)
        self.assertEqual(tuple(x["ui"] for x in selected),EXPECTED)
        self.assertEqual([x["ui"] for x in selected if x["stencil_mask"]],WRITES)
        self.assertEqual(selected[-1]["ordinal"],117)
        self.assertEqual(SELECT(dict(meta,present=60,matched=0),rows),[])
        self.assertEqual(SELECT(dict(self.cases[0][0],present=61,matched=1),self.cases[0][1]),[])
        group = H["ui_writers"](meta,rows)
        settled = H["ui_writers"](*early)
        # Include the complete six-entry substitution on the wrong route.
        for mask in range(1,64):
            mixed = rows.copy()
            for k in range(6):
                if mask & (1<<k):
                    i,x = group[93+k]
                    mixed[i-1] = dict(x,boundPixelSRVs=settled[93+k][1]["boundPixelSRVs"])
            self.assertEqual(SELECT(meta,mixed),[],mask)
        for i in (239,249,259,300,302):
            for bad in (rows[:i]+rows[i+1:],rows[:i]+[rows[i]]+rows[i:]):
                self.assertEqual(SELECT(dict(meta,rows=len(bad)),renumber(bad)),[])
            for field,value in (("rt","90001"),("w","127"),("dsv","2"),("psoDepthWrite","1"),
                                ("frontRef","-1"),("kind","indexed"),("slotLimit","1")):
                bad = rows.copy()
                bad[i] = dict(rows[i],**{field:value})
                self.assertEqual(SELECT(meta,bad),[],(i,field))
            # Keep dimensions and resource counts, break the local t0 producer link.
            bad = rows.copy()
            binding = rows[i+1]["boundPixelSRVs"].replace("="+rows[i]["rt"]+":","=90002:",1)
            bad[i+1] = dict(rows[i+1],boundPixelSRVs=binding)
            self.assertEqual(SELECT(meta,bad),[])
        for n,field,value in ((99,"psCB01","sm4-5:0:80"),(101,"rt0WriteMask","15"),
                              (103,"frontRef","-1"),(105,"backPass","2"),(111,"depthEnable","1")):
            i,x = group[n-1]
            bad = rows.copy()
            bad[i-1] = dict(x,**{field:value})
            self.assertEqual(SELECT(meta,bad),[],(n,field))
        self.assertEqual(SELECT(meta,rows),selected)

    def test_same_size_foreign_draw_and_local_ids(self):
        for meta,rows in self.cases:
            group = H["ui_writers"](meta,rows)
            i,original = group[98]
            decoy = dict(original,rt="90001")
            mixed = renumber(rows[:i-1]+[decoy]+rows[i-1:])
            got = SELECT(dict(meta,rows=len(mixed)),mixed)
            self.assertEqual(tuple(x["ui"] for x in got),EXPECTED)
            self.assertEqual(got[4]["row"],i+1)
            self.assertTrue(all(x["target"]!=90001 for x in got))
            # No target ID may be carried over to a different frame.
            changed = [dict(r) for r in rows]
            old = original["rt"]
            for r in changed:
                if r["rt"]==old:
                    r.update(rt="90002",rtTag="ab",pso=str(int(r["pso"])+500))
                r["boundPixelSRVs"] = r["boundPixelSRVs"].replace("="+old+":","=90002:")
            self.assertEqual({x["target"] for x in SELECT(meta,changed)},{90002})

    def test_appended_diagnostics(self):
        # Simulated suffix only. The recorded 61-column data stays unchanged.
        path = CAPTURE/"hud-passes-10096.tsv"
        original = path.read_text(encoding="ascii").splitlines()
        self.assertEqual(len(H["HEADER"]),61)
        self.assertEqual(len(H["EXTRA"]),20)
        lines = [original[0],original[1]+"\t"+"\t".join(H["EXTRA"])]
        lines += [line+"\t-1"*20 for line in original[2:]]
        with patch.object(Path,"open",return_value=io.StringIO("\n".join(lines))):
            meta,rows = H["load"](path)
        result = SELECT(meta,rows)
        self.assertEqual(tuple(x["ui"] for x in result),EXPECTED)
        self.assertEqual(result[-1]["extended"]["frontRef"],-1)
        self.assertIsNone(SELECT(*self.cases[-1])[-1]["extended"])
        i = result[0]["row"]-1
        rows[i]["psoStencilOpWrite"] = "1"
        self.assertEqual(SELECT(meta,rows),[])
        rows[i].update(psoStencilOpWrite="0",backRef="256")
        self.assertEqual(SELECT(meta,rows),[])
        with patch.object(Path,"open",return_value=io.StringIO("\n".join(lines).replace("frontRef","badRef"))):
            with self.assertRaises(ValueError):
                H["load"](path)

    def test_ambiguous_route_and_unobserved_fields(self):
        meta,rows = self.cases[-1]
        self.assertEqual(SELECT(dict(meta,dropped=1),rows),[])
        self.assertEqual(SELECT(dict(meta,matched=0),rows),[])
        for i in (-1,-2):
            duplicated = rows[:i]+[rows[i]]+rows[i:]
            self.assertEqual(SELECT(dict(meta,rows=len(duplicated)),renumber(duplicated)),[])
        group = H["ui_writers"](meta,rows)
        i,r = group[100]
        for changes in (dict(psoDepthWrite="1"),dict(psoStencilMaskWrite="-1"),dict(dsv="0"),
                        dict(vsCB01=""),dict(psCB01="sm4-5:0:0"),dict(slotLimit="1"),
                        dict(boundPixelSRVs=r["boundPixelSRVs"]+";"+r["boundPixelSRVs"].split(";")[0])):
            mutated = rows.copy()
            mutated[i-1] = dict(r,**changes)
            self.assertEqual(SELECT(meta,mutated),[])
        # A duplicated signature elsewhere in the same HUD must not be
        # accepted, even when the expected window still appears intact.
        bad = rows.copy()
        earlier = group[20][0]-1
        bad[earlier] = dict(group[110][1],ordinal=rows[earlier]["ordinal"])
        self.assertEqual(SELECT(meta,bad),[])
        self.assertEqual(len(SELECT(meta,rows)),18)


if __name__=="__main__":
    if len(sys.argv)>1:
        CAPTURE = Path(sys.argv.pop(1))
    if len(sys.argv)>1:
        CONTROL = Path(sys.argv.pop(1))
    unittest.main(verbosity=2)
