from pathlib import Path
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_moving_mount as a


class MovingMount(unittest.TestCase):
    def setUp(self):
        self.r=dict(zip(a.FIELDS,map(str,[
            43,42,1000,1100,10000,7,"ok",1,1,1098,1110,1060,1070,61,2,75,1,0,1,0,
            0,9.26,.16,-1,0,0,0,1,0,0,0,-1,
            0,8.4908303,.04,0,9.83,.2,0,9.91,.18,1.75,9.64,.5,-1.75,9.64,.5])))
        self.view=dict(coreFrame=43,frequency=10000,qpc=1100,poseBeginQpc=1102,poseEndQpc=1150,candidateSameFrame=1)
        self.prior=dict(coreFrame=42,qpc=1000,frequency=10000)
        self.receipt=dict(coreFrame="43",mountQpc="1098",beginQpc="1086",seatQpc="1090",pairQpc="1096",
                          playerGeneration="61",playerTicket="2",playerSubmit="75",trainerGeneration="83",
                          trainerTicket="3",trainerSubmit="76",seatSerial="75",pairSerial="76",
                          finalSeatMatch="1",finalPairMatch="1",finalMountMatch="1")
        self.player=dict(model="8070",lod="full",sample="7",coreFrame="43",generation="61",ticket="2",
                         submission="75",submitQpc="1080",b4BindQpc="1010",b5BindQpc="1020",
                         b4BeginQpc="1050",b4EndQpc="1060",b5BeginQpc="1061",b5EndQpc="1070",
                         valid="1",paired="1",b5Candidate="1")
        self.trainer=dict(self.player,model="1010",lod="medium",generation="83",ticket="3",submission="76")
        self.seat=dict(self.r,frame="43",py="7.26",model="8070",valid="1")
        self.local=a.offsets(["8070 0 5.84 0 0 6.2 0 0 7.83 -.2 0 7.91 -.18 -1.75 7.64 -.5 1.75 7.64 -.5"])
        self.parts=[]
        for n in ("4","8","11","13"):
            p=dict(self.player,slot=n,index=n,status="rigid",ownerKnown="0",hypothesisOnly="1",
                   comparison="same-references")
            for label,y in (("b4",0),("b5",2)):
                for col,xyz in zip(("Pos","Right","Up","Forward"),((0,y,0),(1,0,0),(0,1,0),(0,0,1))):
                    p.update({label+col+axis:str(v) for axis,v in zip("XYZ",xyz)})
            self.parts.append(p)

    def verify(self):
        return a.verify(self.r,self.view,self.prior,self.receipt,self.player,self.trainer)

    def geometry(self):
        return a.geometry(self.r,self.parts,self.seat,self.local)

    def test_mounted(self):
        self.assertEqual(self.verify()["b4_age_ms"],5)
        self.assertLess(self.geometry()["max_error_mm"],.0001)
        self.r["consumeQpc"]="1140"
        self.assertEqual(self.verify()["b4_age_ms"],8)

    def test_clocks_and_keys(self):
        for row,key,value in ((self.r,"consumeQpc","1141"),(self.r,"consumeQpc","1101"),(self.r,"sample","8"),
               (self.prior,"coreFrame",41),(self.prior,"qpc",999),(self.r,"sameEye","0"),(self.r,"ownerKnown","1"),
               (self.receipt,"mountQpc","1097"),(self.receipt,"finalSeatMatch","0"),
               (self.trainer,"ticket","2"),(self.trainer,"b4BindQpc","1000"),(self.player,"b5EndQpc","1071")):
            old=row[key];row[key]=value
            with self.subTest(key=key),self.assertRaises(ValueError):self.verify()
            row[key]=old

    def test_reject_no_fallback(self):
        self.r.update(status="gap",sameEye="0",consumeQpc="0")
        with self.assertRaises(ValueError):self.verify()
        self.r.update({k:"" for k in a.FIELDS[19:]})
        self.assertEqual(self.verify(),{})

    def test_wrong_axis_or_actor(self):
        for row,key,value in ((self.parts[1],"comparison","other-unresolved"),(self.parts[1],"index","4"),
                (self.parts[0],"generation","62"),(self.parts[3],"b5PosY","2.02"),(self.r,"gap",".005"),
                (self.r,"headY","nan"),(self.r,"leftZ",".6"),(self.r,"fz","1"),(self.seat,"py","7.41")):
            old=row[key];row[key]=value
            with self.subTest(key=key),self.assertRaises(ValueError):self.geometry()
            row[key]=old


if __name__=="__main__":unittest.main()
