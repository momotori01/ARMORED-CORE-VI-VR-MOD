"""DptA replay synthetic turn and causality regressions. No graphics device."""
import math
from pathlib import Path
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_depth_offer as sim


def body(degrees):
    c=math.cos(math.radians(degrees));s=math.sin(math.radians(degrees))
    return ((0.,0.,0.),(c,0.,s),(0.,1.,0.),(-s,0.,c))


def seat(degrees):
    c=math.cos(math.radians(degrees));s=math.sin(math.radians(degrees))
    return ((-.157*s,7.260576,.157*c),(-c,0.,-s),(0.,1.,0.),(s,0.,-c))


def offer(degrees):
    v=[101,61,2,3000,3100,3200,3600,11,3700,1]
    return dict(zip(sim.OFFER,map(str,v+[x for vec in body(degrees) for x in vec])))


class OfferTest(unittest.TestCase):
    def setUp(self):
        self.previous=dict(frame=100,generation=61,ticket=2,submission=10,end=2000,
                           eye=sim.seed(body(0),seat(0)))

    def pick(self,row):
        return sim.pick(101,10000,1000000,self.previous,row,100)

    def test_turn_and_stop(self):
        old=seat(0)
        for degrees in (0,45,90,-90,179):
            for source in (0,45,-135):
                self.previous["eye"]=sim.seed(body(source),seat(source))
                status,draft=self.pick(offer(degrees))
                self.assertEqual(status,"draft")
                self.assertLess(max(sim.gap(draft,seat(degrees))),1e-9)
        self.assertEqual(sim.stage(sim.gap(old,seat(90))),"turn")
        self.assertEqual(sim.stage(sim.gap(old,old)),"settled")
        _,mid=self.pick(offer(45))
        self.assertAlmostEqual(sim.gap(old,seat(90))[1]-sim.gap(mid,seat(90))[1],45)
        self.assertAlmostEqual(sim.gap(seat(90),seat(90))[1],0)

    def test_no_future_input(self):
        decision=self.pick(offer(45))
        injected=dict(offer(45),valid="0",paired="0",count="2",gbufSubmission="0",
                      futureSeatYaw="123",rootEqual="0")
        self.assertEqual(decision,self.pick(injected))
        self.assertEqual(self.pick(None),("not-recorded",None))
        self.previous["frame"]=99
        self.assertEqual(self.pick(offer(45)),("stale",None))

    def test_age_and_readiness_use_different_clocks(self):
        r=offer(0)
        self.assertEqual(sim.clock_status(r,10000,1000000,100,8000),"inside-window")
        self.assertEqual(self.pick(dict(r,readyQpc="9900"))[0],"late")
        self.assertEqual(self.pick(dict(r,readyQpc="9899"))[0],"draft")
        self.previous["end"]=1
        stale=dict(r,bindQpc="120",beginQpc="160",endQpc="1999")
        self.assertEqual(self.pick(stale)[0],"too-old")
        self.assertEqual(sim.clock_status(stale,10000,1000000,100,8000),"too-old")
        self.assertEqual(self.pick(dict(stale,endQpc="2000"))[0],"draft")

    def test_fail_closed(self):
        r=offer(0)
        for key,value,want in (("ticket","5","stale"),("generation","8","stale"),
                              ("submission","10","order"),("available","0","missing"),
                              ("submitQpc","3800","order"),("bindQpc","2000","order"),
                              ("rx",".5","nonrigid"),("px","40","outside")):
            self.assertEqual(self.pick(dict(r,**{key:value})),(want,None))
        self.assertIsNone(sim.seed(body(0),seat(45)))
        self.previous["eye"]=None
        self.assertEqual(self.pick(r),("unseeded",None))


if __name__=="__main__":
    unittest.main()
