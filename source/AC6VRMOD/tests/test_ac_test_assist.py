"""Synthetic CPU-only tests for the AC TEST assist diagnostic."""
import math
from pathlib import Path
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_assist as m


def sample(n=65,side=1,heading=lambda i:0):
    inputs,seats,tracks={},{},{}
    for i in range(n):
        t=i*25
        r=dict.fromkeys(m.OTHER,"0")
        r.update(R3=str(int(3<=i<9)),frame=str(i),phase_ms=str(t),qpc=str(t+1000),
                 LX=str(side if i>=12 else 0),LY="0",RX="0",RY="0")
        inputs[i]=r,dict(fx="0",fz="1")
        a=heading(i)
        seats[i]=dict(valid="1",model="a",qpc=r["qpc"],refFrame=str(i-1),refQpc=str(t+975),
                      fx=str(math.sin(math.radians(a))),fz=str(math.cos(math.radians(a))))
        tracks[i]={"a":(side*max(0,i-12)*.1,0,a),"b":(0,150,180)}
    return inputs,1000,seats,tracks,set()


def leg(record):
    return m.summarize(*record)["blocks"][-1]["legs"][-1]


class Assist(unittest.TestCase):
    def test_single_press_both_directions(self):
        for side in (-1,1):
            report=m.summarize(*sample(side=side))
            for k in ("lock","assist","owner","game_aim"):self.assertIsNone(report[k])
            self.assertEqual(len(report["blocks"]),1)
            block=report["blocks"][0]
            self.assertEqual(len(block["events"]),1)
            e=block["events"][0]
            self.assertEqual((e["down"]["coreFrame"],e["up"]["coreFrame"],e["observed_ms"]),(3,9,150))
            self.assertTrue(e["complete"] and e["isolated"])
            self.assertEqual(block["legs"][0]["after_r3"],3)
            self.assertEqual(block["legs"][0]["classification"],"kept_facing")

    def test_forward_late_and_opposite(self):
        for side in (-1,1):
            self.assertEqual(leg(sample(side=side,heading=lambda i:side*90))["classification"],"faced_travel")
            self.assertEqual(leg(sample(side=side,heading=lambda i:side*max(0,90-(i-12)*10)))["classification"],"aligned_late")
            self.assertEqual(leg(sample(side=side,heading=lambda i:-side*90))["classification"],"mixed")

    def test_lost_middle_never_pairs(self):
        a=sample()
        del a[0][6]
        first,second=m.summarize(*a)["blocks"]
        self.assertIsNone(first["events"][0]["up"])
        self.assertIsNone(second["events"][0]["down"])
        self.assertIsNone(second["legs"][0]["after_r3"])

    def test_no_edge_from_initial_high_or_missing_release(self):
        a=sample()
        for i in range(3):a[0][i][0]["R3"]="1"
        self.assertIsNone(leg(a)["after_r3"])
        e=m.summarize(*sample(n=8))["blocks"][0]["events"][0]
        self.assertFalse(e["complete"])
        self.assertIsNone(e["observed_ms"])

    def test_gap_even_when_index_is_consecutive(self):
        a=sample()
        for i in range(10,len(a[0])):
            r=a[0][i][0];r["qpc"]=str(int(r["qpc"])+200)
        self.assertIsNone(leg(a)["after_r3"])

    def test_simultaneous_control(self):
        for name in ("RB","A","LX","RY"):
            a=sample()
            a[0][5][0][name]="1"
            self.assertIsNone(leg(a)["after_r3"])
        a=sample()
        a[0][21][0]["LB"]="1"
        self.assertEqual(leg(a)["reason"],"other_control")

    def test_ambiguous_or_missing_poses(self):
        a=sample();a[4].add(31)
        self.assertEqual(leg(a)["classification"],"unknown")
        for key in ("qpc","refQpc","refFrame"):
            a=sample();a[2][31][key]="0"
            self.assertEqual(leg(a)["reason"],"seat_gap")
        a=sample();del a[3][31]["b"]
        self.assertEqual(leg(a)["reason"],"ambiguous_draw")
        a=sample();a[3][31]["c"]=(0,2,0)
        self.assertEqual(leg(a)["reason"],"ambiguous_draw")
        a=sample();a[3][31]["b"]=a[3][31]["a"]
        self.assertEqual(leg(a)["reason"],"overlap")

    def test_wrap_cut_and_short(self):
        self.assertEqual(leg(sample(heading=lambda i:360 if i>20 else 0))["classification"],"kept_facing")
        self.assertEqual(leg(sample(heading=lambda i:180 if i>20 else 0))["reason"],"cut")
        self.assertEqual(leg(sample(n=30))["reason"],"short")

if __name__=="__main__":
    unittest.main()
