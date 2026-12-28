"""Offline seat evidence tests; all shifted positions are synthetic and stay in memory."""
from pathlib import Path
import runpy
import sys
import unittest
from unittest.mock import patch

ROOT=Path(__file__).resolve().parents[1]
T=runpy.run_path(str(ROOT/"tools/ac_test_seat_hud.py"))
FIX=runpy.run_path(str(ROOT/"tests/test_ac_test_reticle_layer.py"))
LAYER=T["LAYER"]
OLD=None
EVENTS="""AC TEST seat HUD requested armMs=6000
AC TEST OPERATION combat window frame=9962 ms=200000 duration=30000
AC TEST seat HUD qualified core=10022 qpc=168828524199
AC TEST static seat frame=10207 elapsed=6000 from=10206 next=1 readAtSeat=1
AC TEST seat HUD armed core=10207 elapsed=6000 qualified=10022
AC TEST static seat frame=10208 elapsed=6015 from=10207 next=1 readAtSeat=1
AC TEST matched dual HUD core=10208 present=61 qpc=168873340101
AC TEST seat HUD sample core=10208 elapsed=6015 source=10207 qpc=168873340101 accepted=1
"""


class SeatHud(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        raw,_,_,report,_=FIX["synthetic"]()
        cls.layer=LAYER["decode"](raw)
        cls.measured=report["measured"]

    def test_diagnostic_slot_is_not_camera_index(self):
        for mode in ("static","moving"):
            t=T["timeline"](EVENTS.replace("static",mode))
            self.assertEqual((t["slot"],t["core"]-t["origin"],t["gap_from_learning"]),(61,246,186))
        for old,new in (("accepted=1","accepted=0"),("6000 from","6101 from"),("source=10207","source=10206"),
                        ("present=61","present=247"),("next=1","next=0"),("elapsed=6015","elapsed=6101"),
                        ("qualified=10022","qualified=10021"),("readAtSeat=1","readAtSeat=0")):
            with self.subTest(edit=old),self.assertRaises(ValueError):
                T["timeline"](EVENTS.replace(old,new))
        with self.assertRaises(ValueError):
            T["timeline"](EVENTS*2)

    def test_turn_option(self):
        text=EVENTS.replace("static","moving").replace("armMs=6000","trigger=first-turn yawDeg=5")
        text+="AC TEST seat HUD turn reason=first-turn core=10207 qpc=168873100000 elapsed=6000 source=10206 pairFrame=10207 sample=41 player=90 trainer=91\n"
        text+="AC TEST seat HUD turn reason=confirmed core=10208 qpc=168873340101 elapsed=6015 source=10207 pairFrame=10208 sample=42 player=92 trainer=93\n"
        turn=T["timeline"](text)
        self.assertIsNone(turn["request_ms"])
        self.assertEqual(turn["trigger"],"first-turn")
        for old,new in [("pairFrame=10208","pairFrame=10207"),("sample=42","sample=41"),
                        ("trainer=93","trainer=91"),("trigger=first-turn yawDeg=5","armMs=6000"),
                        ("moving","static"),("reason=confirmed","reason=sample-pair")]:
            with self.subTest(old=old),self.assertRaises(ValueError):
                T["timeline"](text.replace(old,new))

    def test_missing_raw_diagnosis(self):
        cases=[("",{},"dual-not-published"),("",{"display.partial":{}},"partial-dual"),
               ("AC TEST HUD delta rejected",{"display.ac6hud":{}},"delta-rejected"),
               ("AC TEST reticle layer rejected",{"display.ac6hud":{}},"layer-rejected"),
               ("AC TEST layer file incomplete",{"display.ac6hud":{}},"layer-file-error")]
        for event,files,expected in cases:
            self.assertEqual(T["reason"](EVENTS+event,files),expected)
        self.assertEqual(T["reason"]("",{}),"no-seat-request")

    def test_distance_does_not_substitute_for_a_missing_layer(self):
        files={"display.ac6hud":{}}
        self.assertEqual(T["reason"](EVENTS,files),"layer-not-published")
        dist=EVENTS+"AC TEST HUD distance core=10208"
        self.assertEqual(T["reason"](dist,files),"distance-not-published")
        files["distance.ac6probe"]={}
        self.assertEqual(T["reason"](dist,files),"files-present")
        self.assertEqual(T["reason"](dist+"\nAC TEST HUD group core=10208",files),"mixed-hud-modes")
        files["reticle.ac6layer"]={}
        self.assertEqual(T["reason"](dist,files),"mixed-hud-modes")

    def test_distance_probe_checks_both_draw_ordinals(self):
        rows=[dict(command_list=13,ordinal=n,pso=3086) for n in (129,111)]
        probe=dict(verified_probe=True,exclusive=False,removed_from_hud=False,frame=10208,
                   followup_frame=10217,qpc=168873340101,later_changes=0,command=rows[0],witness=rows[1])
        text="AC TEST HUD distance core=10208\n"+"\n".join(
            f"AC TEST distance probe core={f} list=13 rank=111 ordinal={n} pso=3086 "
            "enable=1 rgb=6,7,0 alpha=0,7,0 logic=-1 atoc=0" for f,n in ((10208,129),(10217,111)))
        check=lambda log:T["distance_evidence"](ROOT,log,T["timeline"](EVENTS))
        with patch.dict(T["DISTANCE"],audit=lambda *a,**kw:probe):
            self.assertIs(check(text),probe)
            for bad in (text+text,text.replace("ordinal=129","ordinal=111"),
                        text.replace("ordinal=111","ordinal=129"),text.replace("alpha=0","alpha=1")):
                with self.assertRaises(ValueError):check(bad)
            probe["later_changes"]=1
            with self.assertRaises(ValueError):check(text)

    def test_distance_separate_seat_clocks_and_pose(self):
        t=T["timeline"](EVENTS)
        times=(6000,6015,6400,6450)
        stamps=(t["qpc"]-1,t["qpc"],t["qpc"]+40,t["qpc"]+41)
        probe=dict(followup_frame=10217,followup_present=70,followup_qpc=stamps[-1])
        logs=EVENTS
        cams,seats=[],[]
        for f,ms,qpc in zip((10207,10208,10216,10217),times,stamps):
            pose={a+b:float(a=="p") for a in "pruf" for b in "xyz"}
            cams.append(dict(frame=f-t["origin"],coreFrame=f,ms=ms,qpc=qpc,
                             valid="1",reads="1",writes="1",**pose))
            seats.append(dict(frame=f,qpc=qpc,refQpc=qpc-1,refFrame=f-1,valid="1",
                              unitsPerMetre=1,model="8070",**pose))
            if f>10208:
                logs+=f"AC TEST static seat frame={f} elapsed={ms} from={f-1} next=1 readAtSeat=1\n"
        def check():
            return T["distance_clocks"](ROOT,logs,t,probe)
        with patch.dict(T["distance_clocks"].__globals__,read_rows=lambda p:cams if p.name=="manual-camera.tsv" else seats):
            result=check()
            self.assertEqual(result["sample"]["frame"],10208)
            self.assertEqual(result["witness"]["source"],10216)
            for row,key,bad in ((probe,"followup_qpc",stamps[-1]+1),(probe,"followup_present",61),
                                (seats[-1],"refFrame",10207),(seats[-1],"refQpc",stamps[0]),
                                (cams[1],"px",7),(cams[-1],"valid","0"),(cams[-1],"ms",6500)):
                with self.subTest(key=key),patch.dict(row,{key:bad}),self.assertRaises(ValueError):
                    check()
        self.assertEqual(T["reason"](EVENTS.splitlines()[0],{}),"no-combat-window")
        self.assertEqual(T["reason"](EVENTS.replace("accepted=1","accepted=0"),{}),"sample-rejected")
        self.assertEqual(T["reason"](EVENTS.split("AC TEST seat HUD armed")[0]+
                                     "AC TEST seat HUD not armed core=10207 elapsed=6000",{}),"arm-gate-rejected")

    def test_position_uses_absolute_draw_keys(self):
        baseline=T["profile"](self.layer)
        T["check_groups"](self.layer,baseline,self.measured)
        for dx,dy in ((-460,34),(470,-288),(0,122)):
            step=dy*1920+dx
            moved=self.layer._replace(pixels=tuple((i+step,v) for i,v in self.layer.pixels))
            profile=T["profile"](moved)
            self.assertEqual(profile["center"],[baseline["center"][0]+dx,baseline["center"][1]+dy])
            with self.assertRaises(ValueError):
                T["check_groups"](moved,profile,self.measured)
            expected={}
            outer,inside,ticks=FIX["fake_pixels"]()
            for k,points in (("9495",outer|inside),("96",ticks)):
                expected[k]=dict(self.measured[k],**FIX["reference"]({i+step for i in points}))
            T["check_groups"](moved,profile,expected)

    def test_no_offscreen_or_unknown_profile(self):
        for pixel in ((0,128),(1,0x000000ff),(1921,0x00ffffff)):
            with self.assertRaises(ValueError):
                T["profile"](self.layer._replace(pixels=(pixel,)+self.layer.pixels))

    def test_seat_and_camera(self):
        t=T["timeline"](EVENTS)
        seat=[dict(frame=10207,qpc=168873092520,model="8070",valid="1"),
              dict(frame=10208,qpc=t["qpc"],refQpc=168873092520,refFrame=10207,
                   ownerKnown=0,model="8070",valid="1")]
        cam=[dict(coreFrame=f,frame=f-9962,qpc=t["learned_qpc"]+f-t["learned"],ms=0,
                  reads="1",writes="1",valid="1") for f in range(10022,10209)]
        cam[-2].update(ms=6000,qpc=168873092520)
        cam[-1].update(ms=6015,qpc=t["qpc"])
        for name,rows in (("camera",cam),("seat_join",seat)):
            with patch.dict(T[name].__globals__,read_rows=lambda _:rows):
                T[name](ROOT,t)
                rows.pop(0)
                with self.assertRaises(ValueError):
                    T[name](ROOT,t)

    def test_previous_raw_is_not_new_seat(self):
        if OLD is None:
            self.skipTest("pass PID52932 to verify the earlier baseline")
        report=T["audit"](OLD)
        self.assertFalse(report["verified"])
        self.assertEqual(report["status"],"no-seat-request")
        t=dict(core=10022,qpc=168828524199)
        text=T["read_log"](OLD/"AC6VR.log",OLD)
        sample=T["inspect_layer"](OLD/"reticle.ac6layer",text,t)
        data=T["dual"](OLD/"display.ac6hud",t,None)
        self.assertEqual(LAYER["check_final"](sample,data)["white_vs_over"],370)
        pos=T["profile"](sample)
        cmd=T["passes"](OLD,t,{})
        T["check_groups"](sample,pos,T["RET"]["parse_measurement"](text,t["core"],cmd)[1])
        self.assertEqual(pos["offset_from_F10022"],[0,0])
        with self.assertRaises(ValueError):
            T["dual"](OLD/"display.ac6hud",T["timeline"](EVENTS),None)

    def test_report_join_and_missing_publication(self):
        # Only the files/transport are mocked. Keep the actual event parser,
        # absolute mask check, sparse data, dual comparison and rejection paths.
        import struct
        raw,hud,line,_,group=FIX["synthetic"]()
        stamp=T["timeline"](EVENTS)
        raw=bytearray(raw)
        for data,frame_off,qpc_off in ((raw,8,20),(hud,20,36)):
            struct.pack_into("<I",data,frame_off,stamp["core"])
            struct.pack_into("<q",data,qpc_off,stamp["qpc"])
        layer=LAYER["decode"](raw)
        n=len(layer.pixels)
        ev=f"AC TEST layer evidence core=10208 final=1 sink=1 compared={n} blackMismatch=0 whiteMismatch=0 whiteVsOver={n-layer.additive}"
        text=EVENTS+"\n".join((group,line,ev,"AC TEST display: saved")).replace(
            "core=9950","core=10208").replace("qpc=146991408106","qpc=168873340101")
        files={"display.ac6hud":{}, "reticle.ac6layer":{}}
        cam={"frame":"246","ms":"6015","coreFrame":"10208"}
        def transport(*args):
            if "display.ac6hud" not in files:
                raise FileNotFoundError("display.ac6hud")
            return hud
        LAYER["check_log"](text,layer)
        with patch.dict(T["audit"].__globals__,inventory=lambda _: files,read_log=lambda *_:text,blend=lambda *_:{"94":"additive"},
                        camera=lambda *_:cam,seat_join=lambda *_:{},passes=lambda *_:16,
                        dual=transport,inspect_layer=lambda *_:layer),patch.dict(T["RET"],follow_up=lambda *_:10217):
            result=T["audit"](ROOT)
            self.assertTrue(result["verified"],result)
            self.assertEqual(result["comparison"]["white_vs_blend"],0)
            offset=T["RET"]["HEADER"].size+4*(T["RET"]["SIZE"]+layer.pixels[-1][0])
            hud[offset]^=1
            self.assertEqual(T["replay_white"](layer,hud),1)
            hud[offset]^=1
            text=text.replace("whiteMismatch=0","whiteMismatch=1")
            self.assertIn("evidence",T["audit"](ROOT)["errors"])
            del files["display.ac6hud"]
            result=T["audit"](ROOT)
            self.assertFalse(result["verified"])
            self.assertEqual(result["status"],"dual-not-published")
            self.assertIn("dual",result["errors"])
            self.assertIn("groups",result)
            self.assertEqual(result["layer_pixels"],n)

    def test_blend_matches_ordinal_not_rank(self):
        rows=[dict(list=16,ordinal=i,pso=200+i) for i in range(108,112)]
        text="\n".join(f"AC TEST layer blend core=9458 list=16 ordinal={i} pso={200+i} enable=1 " +
                      ("rgb=6,1,0 alpha=0,1,0" if i==108 else "rgb=5,1,0 alpha=1,7,0")+
                      " logic=-1 atoc=0" for i in range(108,111))
        self.assertEqual(T["blend"](text,dict(core=9458),rows)["96"],"screen")
        for invalid in (text.replace("ordinal=108","ordinal=94"),text.replace("5,1,0","1,7,0"),text+"\n"+text):
            with self.assertRaises(ValueError):
                T["blend"](invalid,dict(core=9458),rows)


if __name__=="__main__":
    if len(sys.argv)>1 and not sys.argv[1].startswith("-"):
        OLD=Path(sys.argv.pop(1)).resolve()
    unittest.main(verbosity=2)
