"""Synthetic event strings and clocks, with no game/HUD image dependencies."""
from pathlib import Path
import sys
import unittest
import tempfile
from contextlib import ExitStack
from unittest.mock import patch

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_native_strafe as n

LOG=n.MODE+"""
AC TEST OPERATION route, reviewed keyboard steps only
AC TEST seat HUD requested armMs=5900
AC TEST OPERATION combat window frame=200 ms=1000 duration=30000
AC TEST strafe trial elapsed=0 consumed=0 pads=0 eligible=1 valid=0 spawn=0
AC TEST seat HUD qualified core=260 qpc=100
AC TEST strafe trial elapsed=5016 consumed=1 pads=0 eligible=1 valid=1 spawn=1
AC TEST strafe trial elapsed=5616 consumed=3 pads=0 eligible=1 valid=1 spawn=0
AC TEST native strafe frame=422 elapsed=5906 source=0 checked=421 pair=1 sample=181 ready=1 mask=3
AC TEST seat HUD armed core=422 elapsed=5906 qualified=260
AC TEST native strafe frame=423 elapsed=5938 source=0 checked=422 pair=1 sample=182 ready=1 mask=3
AC TEST matched dual HUD core=423 present=61 qpc=300
AC TEST seat HUD sample core=423 elapsed=5938 source=0 qpc=300 accepted=1
AC TEST OPERATION recording stopped, camera=1 steam=1150
Inspection closed after 44 images
"""


def witnesses():
    t=n.timeline(LOG,n.mode(LOG)[0])
    cams={421:dict(qpc="200")}
    seats={}
    actors=[]
    for i in range(2):
        k=422+i
        q=250+50*i
        cams[k]=dict(qpc=str(q),**dict(zip(n.span.CAM,
            [-1,0,0,0,.9998477,-.0174524,0,-.0174524,-.9998477,6,12.8,27.1,.7853982])))
        seats[k]=dict(qpc=str(q),valid="1",model="8070",ownerKnown="0",xrTime="0",
                      px=6,py=7.26,pz=.3)
        for model,lod in (("8070","full"),("1010","medium")):
            actors.append(dict(coreFrame=k,model=model,lod=lod,generation=int(model),ticket=int(model),
                               sample=181+i,submission=4+i,valid="1",paired="1",b5Candidate="1",
                               b4BindQpc=q-25,b5BindQpc=q-24,submitQpc=q-1))
    return t,cams,seats,actors


class Validate(unittest.TestCase):
    def test_mode(self):
        pulses,stopped=n.mode(LOG)
        self.assertFalse(stopped)
        self.assertEqual(n.timeline(LOG,pulses)["samples"],[181,182])

    def test_no_seat_or_mixed_trial(self):
        for replacement in ("",n.MODE+"\n"+n.MODE,n.MODE+"\nAC TEST moving seat frame=420"):
            with self.assertRaises(ValueError):
                n.mode(LOG.replace(n.MODE,replacement))

    def test_no_partial_hud(self):
        for old,new in (("source=0","source=421"),("checked=422","checked=423"),("ready=1","ready=0"),
                        ("pair=1","pair=0"),("mask=3","mask=1"),("sample=182","sample=183"),
                        ("qpc=300 accepted=1","qpc=301 accepted=1"),("pads=0 eligible=1 valid=1","pads=1 eligible=1 valid=1"),
                        ("elapsed=5938","elapsed=6020"),("accepted=1","accepted=0")):
            with self.subTest(old=old),self.assertRaises(ValueError):
                log=LOG.replace(old,new)
                n.timeline(log,n.mode(log)[0])

    def test_pair(self):
        self.assertEqual(len(n.pair_checks(*witnesses())),2)
        for key in ("ticket","submission","generation","sample","valid","paired","b5Candidate",
                    "submitQpc","b4BindQpc","coreFrame"):
            t,c,s,a=witnesses()
            a[-1][key]=0
            with self.subTest(key=key),self.assertRaises(ValueError):
                n.pair_checks(t,c,s,a)

    def test_native_classification(self):
        # Headers / pixels / matrices are independently checked by their own
        # validators. Simulate their typed results here, including failure cases.
        t,c,s,a=witnesses()
        raw=dict(raw_verified=True,verified=False,errors={"timeline":"seat source mismatch"},
                 raw_only=dict(core=423,qpc=300,slot=61),profile=dict(center=[960,548.5]),layer_pixels=712)
        item=dict(matrices={"P":True},camera=dict(paired=True),clocks=dict(qpc=300,source=0,frequency=1000))
        seat_rows=[]
        def read(path,fields):
            return {"manual-camera.tsv":[dict(r,coreFrame=k) for k,r in c.items()],
                    "scene-audit.tsv":[dict(source=0)],"seat-views.tsv":seat_rows,
                    "core-actor-timing.tsv":a}[path.name]
        with tempfile.TemporaryDirectory() as path,ExitStack() as stack:
            for obj,name,kw in ((n.hud,"read_log",dict(return_value=LOG)),(n.hud,"camera",dict(return_value={})),
                    (n.hud,"audit",dict(return_value=raw)),(n.vp.scene.timing,"read",dict(side_effect=read)),
                    (n.hud,"read_rows",dict(return_value=[dict(r,frame=k) for k,r in s.items()])),
                    (n.vp,"audit",dict(return_value=dict(status="diagnostic_only",frame=item))),
                    (n.geometry,"actors",dict(return_value=(None,None,dict(sample=182))))):
                stack.enter_context(patch.object(obj,name,**kw))
            result=n.inspect(path)
            self.assertTrue(result["native_capture_verified"] and result["no_seat_writes_verified"])
            for key in ("human_input_proven","tracking_proven","seat_capture_verified","owner_proven",
                        "projection_authorized","live_publish","eligible_for_projection"):
                self.assertFalse(result[key])
            item["clocks"]["qpc"]=299
            self.assertFalse(n.inspect(path)["native_capture_verified"])
            item["clocks"]["qpc"]=300
            raw["verified"]=True
            self.assertFalse(n.inspect(path)["native_capture_verified"])
            raw["verified"]=False
            seat_rows.append({"source":422})
            self.assertFalse(n.inspect(path)["native_capture_verified"])

    def test_reject_tracker_and_calibration(self):
        for key,value in (("ownerKnown","1"),("xrTime","3"),("py",12.8),("model","1010"),("qpc","299")):
            t,c,s,a=witnesses()
            s[423][key]=value
            with self.assertRaises(ValueError):
                n.pair_checks(t,c,s,a)
        t,c,s,a=witnesses()
        c[423]["py"]=7.26
        with self.assertRaises(ValueError):
            n.pair_checks(t,c,s,a)

    def reference(self):
        t,c,s,a=witnesses()
        c[423]["px"]=6.15
        pair=n.pair_checks(t,c,s,a)
        cam=pair[0]["camera"]
        older=dict(frame=421,qpc=200,camera=cam[:9]+[5.9]+cam[10:])
        clock=dict(coreFrame=423,source=0,qpc=300,generation=8070,ticket=8070,submission=5,
                   bindQpc=275,beginQpc=276,endQpc=278,writeQpc=290,readQpc=292,submitQpc=299)
        view=dict(frame=423,source=0,paired=True,native_clean=False,matches=["previous"],
                  read_sequence="before_write",view_reciprocal=True,rotation_only=False)
        iv=cam[:3]+[0]+cam[3:6]+[0]+cam[6:9]+[0]+cam[9:12]+[1]
        item=dict(camera=view,clocks=clock,previous_frame=422,matrices=dict(IV=iv))
        trainer=dict(sample=182,generation=1010,ticket=1010,branch="same-references")
        return item,pair,older,trainer

    def test_distinct_native_read_only(self):
        args=self.reference()
        ref=n.bind_reference(*args)
        self.assertEqual(ref["status"],"unique_previous")
        self.assertAlmostEqual(ref["errors"]["readback"]["position_mm"],150)
        for name in ("clean","marker_time_proven","target_identity_verified","projection_authorized"):
            self.assertFalse(ref[name])
        item,pair,older,trainer=args
        older["camera"]=pair[0]["camera"]
        self.assertEqual(n.bind_reference(*args)["status"],"not_unique_previous")
        pair[1]["camera"]=pair[0]["camera"]
        item["camera"]["matches"].append("readback")
        self.assertEqual(n.bind_reference(*args)["matches"],["older","previous","readback"])
        item["camera"]["matches"]=["previous"]
        with self.assertRaises(ValueError):n.bind_reference(*args)

    def test_reference_cannot_cross_actor_or_interval(self):
        for field in ("generation","ticket","submission","submitQpc","coreFrame","qpc",
                      "bindQpc","endQpc","writeQpc","source"):
            args=self.reference()
            args[0]["clocks"][field]=900
            with self.subTest(field=field),self.assertRaises(ValueError):n.bind_reference(*args)
        for field,value in (("generation",8070),("ticket",8070),("sample",181),("branch","different-references")):
            args=self.reference()
            args[3][field]=value
            with self.subTest(field=field),self.assertRaises(ValueError):n.bind_reference(*args)
        args=self.reference()
        args[0]["previous_frame"]=None
        with self.assertRaises(ValueError):n.bind_reference(*args)
        args=self.reference()
        args[0]["matrices"]["IV"][12]=5.9
        with self.assertRaises(ValueError):n.bind_reference(*args)

    def test_stop(self):
        row=dict(fx=0,fy=0,fz=-1,px=0,py=7.26,pz=.3)
        stop=n.step(row,dict(row,fx=1,fz=0))
        self.assertTrue(stop["over_forward_limit"])
        self.assertAlmostEqual(stop["angle_deg"],90)
        self.assertFalse(stop["over_position_limit"])
        self.assertFalse(n.step(row,row)["over_forward_limit"])
        with self.assertRaises(ValueError):
            n.step(row,dict(row,fx=2))

    def test_stop_order(self):
        seats={i:dict(frame=i,model="8070",valid="1",qpc=str(i),
                      fx=0,fy=0,fz=-1,px=0,py=7.26,pz=.3) for i in (10,11,12)}
        cams={i:dict(ms=5000+i*20,qpc=str(i)) for i in seats}
        pulse=(5240,-1,0,1,0,0)
        with patch.object(n.hud,"read_rows",return_value=list(seats.values())),patch.object(Path,"is_file",return_value=False):
            seats[12].update(fx=1,fz=0)
            at=n.stop_reason(Path("."),pulse,cams)
            self.assertTrue(at["over_forward_limit"])
            self.assertEqual(at["reason"],"forward-step exceeds 1.3 at denial")
            seats[11].update(fx=1,fz=0)
            prior=n.stop_reason(Path("."),pulse,cams)
            self.assertFalse(prior["over_forward_limit"])
            self.assertTrue(prior["preceding_step"]["over_forward_limit"])
            self.assertFalse(prior["exclusive_cause_proven"])
            cams[11]["ms"]=5240
            self.assertEqual(n.stop_reason(Path("."),pulse,cams)["reason"],"no unique stop frame")


if __name__=="__main__":
    unittest.main()
