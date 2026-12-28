"""Synthetic wait classification, plus optional explicitly supplied closed archives."""
import os
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import ac_test_capture_wait as capture


class Wait(unittest.TestCase):
    def decide(self,**changed):
        fields=dict(stop=None,timeout=True,next_ready=False,began=False,request='CAPTURE',
                    used_ms=173,wait=10067,samples=dict(covered=True),locked=True)
        return capture.classify(**(fields|changed))

    def test_distinguish(self):
        self.assertEqual(self.decide(),'settle-with-present-progress')
        for change,expected in [
            (dict(next_ready=True),'next-image-ready'),
            (dict(began=True),'next-image-started'),
            (dict(request='absent'),'no-passive-request'),
            (dict(stop='focus'),'native-focus'),
            (dict(stop='verify-timeout'),'native-verify-timeout'),
            (dict(timeout=False),'other-stop'),
            (dict(locked=False),'outside-entry'),
            (dict(used_ms=None),'unverified-request-time'),
            (dict(used_ms=5000),'unverified-request-time'),
            (dict(wait=None),'other-deadline'),
            (dict(wait=7900),'other-deadline'),
            (dict(samples=None),'insufficient-present-evidence'),
            (dict(samples=dict(covered=False)),'insufficient-present-evidence')]:
            with self.subTest(change=change):
                self.assertEqual(self.decide(**change),expected)

    def test_midnight(self):
        samples=[(i,5000+10*i,500*i) for i in range(1,22)]
        anchors={(i,f):(ms-1000)%capture.DAY for i,f,ms in samples if i in (1,21)}
        clock=capture.align(samples,anchors)
        self.assertTrue(capture.progress(clock,capture.DAY-1000,1380,10070,5000)['covered'])
        sparse=capture.align(samples[:6]+samples[-4:],anchors)
        self.assertFalse(capture.progress(sparse,capture.DAY-1000,1380,10070,5000)['covered'])
        anchors[21,5210]+=26
        self.assertIsNone(capture.align(samples,anchors))
        self.assertIsNone(capture.align(samples[:15],anchors))

    def test_closed_identity(self):
        run='ac-test-20261222-082556-16172'
        header='08:27:15:399 [41596] | INFO  | '
        rows=['AC TEST directory created: '+run,'AC TEST OPERATION route, reviewed keyboard steps only',
              'Inspection 1 ready frame=5511 stage=3','Inspection closed after 1 images']
        def parse(lines):
            return capture.parse('\n'.join(header+x for x in lines),run)
        self.assertEqual(parse(rows)[0][0][:3],(1,5511,3))
        for bad in [rows[:-1],rows+rows[-1:],rows[1:],rows+rows[2:3],rows[:2]+rows[2:3]*2+rows[3:]]:
            with self.assertRaises(ValueError):parse(bad)

    @unittest.skipUnless(os.environ.get('AC6_CAPTURE_ARCHIVES'),'optional archives')
    def test_archives(self):
        root=Path(os.environ['AC6_CAPTURE_ARCHIVES'])
        entry=root/'ac-test-20261222-082556-16172'
        x=capture.review(entry)
        self.assertEqual((x['image'],x['frame'],x['request'],x['next_ticket_gap_ms']),(16,5511,'CAPTURE',None))
        self.assertFalse(x['focus_loss_logged'])
        if x['change_age_ms']==173:
            self.assertEqual(x['diagnosis'],'settle-with-present-progress')
            self.assertEqual((x['progress']['count'],x['progress']['frame_delta']),(17,362))
        with patch.object(capture,'changed',return_value=None):
            self.assertEqual(capture.review(entry)['diagnosis'],'unverified-request-time')
        for suffix,expected in [('47720',1640),('47612',1594)]:
            y=capture.review(next(root.glob('ac-test-*-'+suffix)),16)
            self.assertEqual(y['diagnosis'],'next-image-ready')
            self.assertEqual(y['next_ticket_gap_ms'],expected)
        for suffix,reason in [('52584','native-verify-timeout'),('38112','native-focus'),
                              ('50872','no-passive-request')]:
            self.assertEqual(capture.review(next(root.glob('ac-test-*-'+suffix)))['diagnosis'],reason)
        skew=capture.review(next(root.glob('ac-test-*-60308')),15)
        self.assertEqual((skew['next_ticket_gap_ms'],skew['publication_skew_ms']),(1813,533))


if __name__=='__main__':
    unittest.main()
