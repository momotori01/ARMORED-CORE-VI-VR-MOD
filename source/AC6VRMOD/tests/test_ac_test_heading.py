import math
import sys
import unittest
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
from ac_test_heading import classify,windows,leg,simulation,FIELDS

class Heading(unittest.TestCase):
    def test_simulation_turning_sight(self):
        records=[]
        x=z=0.
        for i in range(1,161):
            aim=170+i
            x+=.15*math.cos(math.radians(aim))
            z-=.15*math.sin(math.radians(aim))
            record=[3,i,i*20,1000,5,9,1,1,0,0,x,z,math.remainder(aim,360),aim,
                    "released" if i<=80 else "locked"]
            records.append(dict(zip(FIELDS,record)))
        result=simulation(records)
        self.assertEqual([r["reported_lock"] for r in result],["released","locked"])
        self.assertEqual([r["sight_strafe"] for r in result],[True,True])
        records[-1]["rootYaw"]+=25
        self.assertFalse(simulation(records)[-1]["sight_strafe"])
        records[100]["eligible"]=0
        self.assertEqual(len(simulation(records)),3)
        records[90]["actor"]=0
        with self.assertRaises(ValueError):
            simulation(records)
    def test_turn_and_recover_is_not_constant_facing(self):
        data=[dict(zip(FIELDS,[2,i,i*20,1000,7,9,1,-1,0,0,-i,0,0,0,"unknown"])) for i in range(1,61)]
        data[9]["rootYaw"]=25
        result=simulation(data)[0]
        self.assertTrue(result["sight_strafe"])
        self.assertFalse(result["held_facing_and_strafed"])
        self.assertEqual(result["reported_lock"],"unknown")
        data[9]["rootYaw"]=0
        self.assertTrue(simulation(data)[0]["held_facing_and_strafed"])
        data[9]["aimYaw"]=170
        self.assertIsNone(simulation(data)[0]["sight_strafe"])
        data[9]["update"]=9
        with self.assertRaises(ValueError):
            simulation(data)
    def test_short_attempt_is_unknown(self):
        data=[dict(zip(FIELDS,[2,i,i*10,1000,7,9,1,-1,0,0,-i,0,0,0,"unknown"])) for i in range(1,36)]
        self.assertIsNone(simulation(data)[0]["sight_strafe"])
        data[9]["qpc"]=data[8]["qpc"]
        with self.assertRaises(ValueError):
            simulation(data)
    def test_sides_and_forward(self):
        for side in (-1,1):
            seq=[(i*25,side*i*.3,0.,0.) for i in range(51)]
            self.assertEqual(classify(seq,side)["motion"],"strafe")
            self.assertEqual(classify(seq,-side)["motion"],"opposite_side")
            rotate=[(t,x,z,side*min(90,t*.25)) for t,x,z,_ in seq]
            self.assertEqual(classify(rotate,side)["motion"],"turn_then_forward")
            back=[(t,x,z,side*max(0,90-t*.25)) for t,x,z,_ in seq]
            self.assertEqual(classify(back,side)["motion"],"turn_then_strafe")
            self.assertEqual(classify(seq[:15],side)["motion"],"insufficient")
    def test_wrap_gap_cut(self):
        seq=[(i*25,-i*.1,0,math.remainder(179+i*.04,360)) for i in range(51)]
        self.assertEqual(classify(seq,1)["motion"],"strafe")
        self.assertEqual(classify(seq[:2]+seq[10:],1)["motion"],"gap")
        seq[1]=(25,-.1,0,1)
        self.assertEqual(classify(seq,1)["motion"],"cut")
        seq[1]=(25,math.nan,0,1)
        self.assertEqual(classify(seq,1)["motion"],"invalid")
    def test_stationary(self):
        self.assertEqual(classify([(i*25,0,0,0) for i in range(61)],1)["motion"],"stationary_or_short")
    def test_unique_motion_without_ownership(self):
        row=dict(LX="1",LY="0",RX="0",RY="0",A="0",R3="0")
        samples={i:(dict(row,phase_ms=str(i*25)),dict(rx="1",rz="0")) for i in range(51)}
        track={i:{"a":(i*.3,0,0),"b":(0,0,0)} for i in samples}
        edges,legs=windows(samples)
        self.assertEqual(len(legs),1)
        result=leg(samples,track,set(),edges,*legs[0])
        self.assertEqual(result["motion"],"strafe")
        self.assertEqual(result["lock"],"unknown")
        for i in samples:
            track[i]["b"]=track[i]["a"]
        self.assertEqual(leg(samples,track,set(),edges,*legs[0])["motion"],"ambiguous_or_static")
        self.assertEqual(leg(samples,track,{10},edges,*legs[0])["motion"],"ambiguous_or_gap")
        del track[22]
        self.assertEqual(leg(samples,track,set(),edges,*legs[0])["motion"],"ambiguous_or_gap")
        samples[23][0]["R3"]="1"
        samples[24][0]["R3"]="1"
        edges,legs=windows(samples)
        self.assertEqual((edges,len(legs)),([23],2))
        del samples[22]
        self.assertFalse(windows(samples)[0]) # no rising edge across a gap

if __name__=="__main__":
    unittest.main()
