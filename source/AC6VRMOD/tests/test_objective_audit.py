"""Synthetic command regression. Add --recordings ADDONS to replay local reference captures."""
import contextlib
import csv
import io
import json
from pathlib import Path
import re
import runpy
import sys
import tempfile
import unittest

A = runpy.run_path(str(Path(__file__).resolve().parents[1]/"tools/objective_audit.py"))
HUD = A["HUD"]
audit = A["audit_file"]
STAMP = (17, 3201)
ADDONS = None


def by_rank(rows, rank):
    return next(x for x in rows if x["rank"] == rank)


def synthetic(enemy=False):
    """Populate independent 81-column commands with one repeated constant pair."""
    layouts = {v:k for k,v in HUD["LAYOUT"].items()}
    dimensions = {v:k for k,v in HUD["TEXTURE"].items()}
    rows = []

    def add(**fields):
        r = dict.fromkeys(HUD["HEADER"]+HUD["EXTRA"], "0")
        r.update(list="1", ordinal=str(len(rows)+1), rt="4", kind="draw", w="1920",
                 h="1080", fmt="28", rtCount="1", topology="4", vs="", ps="", vb0="9",
                 dsv="5", ib="10", indexSize="2", pso="12", rt0WriteMask="15",
                 psCB01="sm4-5:0:0", vsCB01="sm4-5:64:0", geometry="ib-not-upload")
        r.update(fields)
        rows.append(r)
        return r

    for i, form in enumerate(HUD["PROFILE"] if enemy else A["CONTROL"],1):
        kind, count, instances, off = re.fullmatch(r"([A-Z])(\d+)(?:x(\d+))?(!?)",form).groups()
        op, stride, desc = layouts[kind]
        key = "DDDD"
        r = add(kind=op, stride0=stride, input=desc, count=count, instances=instances or "1",
                blend="0" if off else "1", pso="20" if kind == "T" else "12")
        if enemy and i in HUD["WINDOW"]:
            key = HUD["LATE"][i-94]
            r.update(vsCB01=f'sm4-5:{HUD["VS_BYTES"][i-94]}:0',
                     psCB01="sm4-5:0:16" if i in HUD["PS_B1"] else "sm4-5:0:0",
                     psoStencilMaskWrite=str(int(i in HUD["STENCIL"])))
        slots = []
        for j, name in enumerate(key):
            w, h, fmt = dimensions[name]
            slots.append(f"2.{j}:t{j}.0={ord(name)}:{w}x{h}:{fmt}")
        r["boundPixelSRVs"] = ";".join(slots)
        sig = 21 if i == 22 else i
        r["constantChanges"] = f"0:b0.0=8@{i*256}:observed:64:0:12345678:abcdef01:00000000:{sig:08x}"
    add(rt="3",fmt="24",ps="ToneMap_PostOETFPS.ppo.pdb")
    add(rt="2",boundPixelSRVs="2.0:t0.0=4:1920x1080:28")
    add(rt="1",back="1",fmt="24",ps="GXSimple_BlendUI_SDR2SDR_F.ppo.pdb",
        boundPixelSRVs="2.0:t0.0=3:1920x1080:24;2.1:t1.0=2:1920x1080:28")
    meta = dict(coreFrame=STAMP[0],qpc=STAMP[1],present=61,matched=1,rows=len(rows),dropped=0,back=1)
    return meta, rows


def capture(folder):
    """Only the header is consumed. The sparse zero planes hold no game imagery."""
    folder.mkdir()
    meta, rows = synthetic()
    with (folder/"hud-passes-17.tsv").open("x",encoding="ascii",newline="") as f:
        f.write("# "+"\t".join(f"{k}={meta[k]}" for k in HUD["META"])+"\n")
        writer = csv.DictWriter(f,HUD["HEADER"]+HUD["EXTRA"],delimiter="\t")
        writer.writeheader()
        writer.writerows(rows)
    header = A["DIST"]["RET"]["HEADER"]
    with (folder/"display.ac6hud").open("xb") as f:
        f.write(header.pack(b"AC6DSP01",1920,1080,28,17,61,1,1,3201,10000,*([0.0]*12),1.0))
        f.truncate(header.size+8*1920*1080)


class Offline(unittest.TestCase):
    def test_common_pair_is_unknown_and_enemy_window_excluded(self):
        for enemy, name in ((False,"112_shape"),(True,"130_verified")):
            result, records = A["classify"](*synthetic(enemy),STAMP)
            self.assertEqual((result["profile"],result["pairs"]),(name,1))
            self.assertEqual(by_rank(records,21)["state"],"paired_unknown")
            self.assertEqual(by_rank(records,22)["peer"],21)
            if enemy:
                self.assertEqual(by_rank(records,111)["state"],"excluded_enemy_window")

    def test_third_draw_even_if_excluded_or_masked(self):
        for rank in (111,26):
            m,r = synthetic(True)
            r[rank-1]["constantChanges"] = r[20]["constantChanges"]
            if rank == 26:
                r[rank-1]["rt0WriteMask"] = "0"
            summary,records = A["classify"](m,r,STAMP)
            self.assertEqual(summary["profile"],"130_verified")
            self.assertFalse(any(x["peer"] for x in records))

    def test_mixed_pipeline_target_and_constant(self):
        for key,value in (("stencilEnable","1"),("rt0WriteMask","0"),("psoDepthWrite","1"),
                          ("pso","123"),("rt","33"),("dsv","45"),("constantChanges",""),
                          ("cbLimit","1"),("boundPixelSRVs","")):
            with self.subTest(field=key):
                m,r = synthetic()
                r[21][key] = value
                self.assertEqual(A["classify"](m,r,STAMP)[0]["pairs"],0)

    def test_interleaved_other_target_breaks_pair(self):
        m,r = synthetic()
        r.insert(21,dict(r[20],rt="33"))
        for i,row in enumerate(r,1):
            row["ordinal"] = str(i)
        report,_ = A["classify"](dict(m,rows=len(r)),r,STAMP)
        self.assertEqual((report["writes"],report["pairs"]),(112,0))

    def test_reused_digest_for_another_pair(self):
        m,r = synthetic()
        r[5]["constantChanges"] = r[6]["constantChanges"] = r[20]["constantChanges"]
        r[20]["constantChanges"] = r[21]["constantChanges"] = ""
        a,x = A["classify"](m,r,STAMP)
        b,y = A["classify"](*synthetic(True),STAMP)
        self.assertEqual(a["pairs"],1)
        combined = A["compare"]([dict(a,columns=81),dict(b,columns=81)],x+y)
        self.assertEqual(combined["stable_pairs"],0)

    def test_same_count_same_digest_different_widget_slot(self):
        groups = []
        for enemy, start in ((False,26),(True,77)):
            m,r = synthetic(enemy)
            r[start-1]["constantChanges"] = r[start]["constantChanges"] = r[20]["constantChanges"]
            r[20]["constantChanges"] = r[21]["constantChanges"] = ""
            report, records = A["classify"](m,r,STAMP)
            self.assertEqual(by_rank(records,start)["form"],"T12")
            self.assertEqual(report["pairs"],1)
            groups.append((dict(report,columns=81),records))
        (a,x),(b,y) = groups
        self.assertEqual(A["compare"]([a,b],x+y)["stable_pairs"],0)

    def test_frame_integrity(self):
        m,r = synthetic()
        for bad in (dict(m,matched=0),dict(m,dropped=1),dict(m,qpc=3199),dict(m,coreFrame=18)):
            with self.assertRaises(ValueError):
                A["classify"](bad,r,STAMP)
        r[20],r[21] = r[21],r[20]
        with self.assertRaises(ValueError):
            A["classify"](m,r,STAMP)

    def test_output_is_separate_and_no_replacement(self):
        with tempfile.TemporaryDirectory() as tmp, contextlib.redirect_stderr(io.StringIO()):
            src, out = Path(tmp)/"record", Path(tmp)/"report"
            capture(src)
            before = {p.name:p.stat().st_mtime_ns for p in src.iterdir()}
            for args in ([src],["-o",src,src],["-o",src/"nested",src]):
                with self.assertRaises(SystemExit):
                    A["main"](list(map(str,args)))
            args = ["--output",str(out),str(src)]
            with contextlib.redirect_stdout(io.StringIO()):
                A["main"](args)
            report = json.loads((out/"audit.json").read_text(encoding="utf-8"))
            self.assertEqual(report["summary"]["uv_states"]["paired_unknown"],2)
            self.assertEqual(report["summary"]["confirmed_objective_draws"],[])
            self.assertEqual(report["summary"]["confirmed_world_goals"],[])
            self.assertFalse(report["summary"]["transfer_allowed"])
            contents = {p.name:p.read_bytes() for p in out.iterdir()}
            with self.assertRaises(SystemExit):
                A["main"](args)
            self.assertEqual(contents,{p.name:p.read_bytes() for p in out.iterdir()})
            self.assertEqual(before,{p.name:p.stat().st_mtime_ns for p in src.iterdir()})


def path(pid, f):
    p, = ADDONS.glob(f"ac-test-20261222-*-{pid}/hud-passes-{f}.tsv")
    return p


def data():
    p = path(26132,9847)
    m, r = HUD["load"](p)
    return m, r, A["DIST"]["display_stamp"](p.parent/"display.ac6hud")


class Commands(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if ADDONS is None:
            raise unittest.SkipTest("optional capture replay needs --recordings ADDONS")

    def test_no_position_based_selection(self):
        m, rows, stamp = data()
        expected = A["classify"](m, rows, stamp)
        for r in rows:
            r.update(minX="42", maxX="390", minY="150", maxY="212", xyCount="6")
        self.assertEqual(expected, A["classify"](m, rows, stamp))

    def test_distance_shares_pipeline_not_identity(self):
        p, rows = audit(path(26132,9847))
        x, y = by_rank(rows,21), by_rank(rows,111)
        for k in ("atlas","pso","target","form"):
            self.assertEqual(x[k],y[k])
        self.assertNotEqual(x["b0"], y["b0"])
        self.assertEqual(x["peer"],22)
        self.assertEqual(y["state"],"excluded_distance_signature")
        self.assertEqual(p["distance_probe"],dict(changes=432,mask="c22fda4cf8c71d4f"))

    def test_ordinal_reuse_and_whole_profile(self):
        a, x = audit(path(12200,5727))
        b, y = audit(path(26132,9847))
        self.assertEqual(a["profile"],"112_shape")
        self.assertEqual(by_rank(x,111)["peer"],110)
        self.assertEqual(by_rank(x,111)["b0"],by_rank(y,129)["b0"])
        self.assertEqual(A["compare"]([a,b],x+y)["stable_pairs"],12)
        self.assertEqual(A["compare"]([a],x)["stable_pairs"],0)

    def test_unknown_window_stays_excluded(self):
        p, rows = audit(path(21276,10186))
        self.assertFalse(p["distance_signature"])
        self.assertEqual(by_rank(rows,111)["state"],"excluded_enemy_window")

    def test_changed_counts_held_even_when_digest_matches(self):
        batches = [audit(path(*ids)) for ids in ((12200,5727),(26132,9847),(53260,9740))]
        reports,rows = zip(*batches)
        self.assertEqual(reports[-1]["pairs"],0)
        d = A["compare"](reports,sum(rows,[]))["held_deviations"]
        self.assertEqual([(r["rank"],r["form"],r["control_forms"]) for r in d],
                         [(128,"T12",["T6"]),(129,"T12",["T6"])])

    def test_partial_profile_does_not_invalidate_independent_exclusion(self):
        p, rows = audit(path(57800,9493))
        self.assertEqual(p["profile"],"other")
        self.assertEqual(p["distance_probe"],dict(changes=438,mask="7a668f97230dccd1"))
        self.assertEqual(p["pairs"],0)

    def test_timestamp_and_incomplete(self):
        m, rows, stamp = data()
        for v in (dict(m,matched=0),dict(m,coreFrame=1),dict(m,qpc=m["qpc"]+1),
                  dict(m,dropped=1),dict(m,rows=len(rows)-1)):
            with self.assertRaises(ValueError):
                A["classify"](v, rows, stamp)

    def test_other_target_is_not_part_of_main_pass(self):
        m, rows, stamp = data()
        group = HUD["ui_writers"](m,rows)
        group[20][1]["rt"] = "9000000"
        p, items = A["classify"](m,rows,stamp)
        self.assertEqual((p["writes"],p["pairs"]),(129,0))
        self.assertFalse(any(r["target"]=="9000000" for r in items))

    def test_no_pair_with_stencil_or_missing_constant_or_wrong_slot(self):
        for k,v in (("stencilEnable","1"),("rt0WriteMask","0"),("constantChanges",""),
                    ("boundPixelSRVs",""),("cbLimit","1"),("psoDepthWrite","1")):
            with self.subTest(k=k):
                m,rows,stamp = data()
                HUD["ui_writers"](m,rows)[20][1][k] = v
                p, items = A["classify"](m,rows,stamp)
                self.assertFalse(by_rank(items,21)["peer"] or by_rank(items,22)["peer"])

    def test_no_pair_with_ambiguous_constant(self):
        m,rows,stamp = data()
        g = HUD["ui_writers"](m,rows)
        g[25][1]["constantChanges"] = g[20][1]["constantChanges"]
        _, items = A["classify"](m,rows,stamp)
        self.assertFalse(any(by_rank(items,i)["peer"] for i in (21,22,26,27)))

    def test_reversed_rows_rejected(self):
        m,rows,stamp = data()
        i = HUD["ui_writers"](m,rows)[20][0]
        rows[i-1],rows[i] = rows[i],rows[i-1]
        with self.assertRaises(ValueError):
            A["classify"](m,rows,stamp)

    def test_legacy_and_later_frames(self):
        self.assertEqual(audit(path(30620,10096))[0]["pairs"],0)
        follow = next(path(26132,9847).parent.glob("hud-eligibility-*.tsv"))
        self.assertEqual(audit(follow)[0]["status"],"followup_only")


def load_tests(loader, tests, pattern):
    suite = loader.loadTestsFromTestCase(Offline)
    if ADDONS is not None:
        suite.addTests(loader.loadTestsFromTestCase(Commands))
    return suite


if __name__ == "__main__":
    if len(sys.argv) >= 3 and sys.argv[1] == "--recordings":
        ADDONS = Path(sys.argv[2]).resolve()
        del sys.argv[1:3]
    unittest.main(verbosity=2)
