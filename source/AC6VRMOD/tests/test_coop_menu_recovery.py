"""Optional archived AC TEST UI regression. No actual input, request or launch.
AC TEST is evidence about capture and confirmation, not a networked co-op run.
Set AC6_MENU_ARCHIVE to the folder holding the completed recording folders.
"""
import os
import sys
import tempfile
import unittest
from contextlib import ExitStack
from pathlib import Path
from unittest.mock import Mock, patch

root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'tools'))
import auto_ac_test as auto
import ac_test_arrival as hud

archive=Path(os.environ.get('AC6_MENU_ARCHIVE',root/'offline/addons')).resolve()


def fixture(pid):
    paths=list(archive.glob(f'ac-test-*-{pid}'))
    if not paths:raise unittest.SkipTest(f'optional archive {pid} unavailable')
    if len(paths)!=1:raise ValueError('ambiguous archive')
    return paths[0]


def photo(pid,n):
    return auto.read_image(fixture(pid)/f'inspect-{n:03}.ppm')


def follow(route,pid,n):
    # Mixed-session images are counterfactuals only. Never reuse the source
    # tickets, and never call live(), a Windows function or the request writer.
    last=route.last
    stage=auto.TRAINER[route.trainer.step][0] if route.trainer.step else auto.STAGES[route.step]
    tick=auto.Ticket(last.number+1,last.frame+40,last.tick+1600,stage)
    return route.observe(tick,photo(pid,n)).split()[0]


class Recordings(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.refs=auto.reference(fixture(57012))
        cls.trainer=auto.trainer_reference(fixture(58728))

    def setUp(self):
        stack=ExitStack()
        self.addCleanup(stack.close)
        self.stack=stack
        stack.enter_context(patch.object(auto,'ADDONS',archive))
        self.os_mock=stack.enter_context(patch.object(auto.ctypes,'windll',Mock(),create=True))
        stack.enter_context(patch.object(auto.subprocess,'Popen',side_effect=AssertionError('no processes')))

    def prefix(self,pid,n,changed=False):
        f=fixture(pid)
        log=(f/'AC6VR.log').read_text(encoding='utf8')
        auto.validate_run(f,pid,log)
        route=auto.Route(self.refs,hud,self.trainer)
        submitted={}
        for i in range(1,n+1):
            t=auto.ticket(f,i,True)
            cmd=route.observe(t,photo(pid,i))
            used=f/(t.request+'.used')
            if i==n and changed:
                self.assertEqual(cmd,'CAPTURE')
                break
            if cmd=='START':
                self.assertEqual(i,n)
                self.assertEqual((f/'ac-test.start.used').read_bytes(),str(t.tick).encode())
                self.assertIn(f'AC TEST recording accepted on image {i} frame {t.frame}\n',log)
                break
            self.assertEqual(used.read_bytes(),cmd.encode())
            submitted[used.name]=(t.frame,cmd)
            if cmd!='CAPTURE' and not (pid==12660 and i==41):
                self.assertIn(f'Inspection accepted one step on frame {t.frame} ',log)
        return route,submitted,log

    def mock_session(self,pid,route,submitted,log):
        # Isolate a snapshot strictly before the subsequent recorded stop.
        f=fixture(pid)
        t=route.last
        temp=Path(self.stack.enter_context(tempfile.TemporaryDirectory())).resolve()
        p=temp/f.name
        p.mkdir()
        self.stack.enter_context(patch.object(auto,'ADDONS',temp))
        for name in ['auto-ac-test.lock',t.stem+'.txt',*submitted]:
            (p/name).write_bytes((f/name).read_bytes())
        op=auto.Operation(p,pid,99,77,p.stat().st_ino,(p/'auto-ac-test.lock').stat().st_ino)
        for name,value in [('game_window',77),('check_game',99),('input_idle',True),('clock_ms',t.tick+2100)]:
            self.stack.enter_context(patch.object(auto,name,return_value=value))
        self.os_mock.user32.IsIconic.return_value=False
        return op,lambda:log.split('Inspection closed')[0]

    def garage(self,pid,n,pair,expected):
        r,submitted,log=self.prefix(pid,n)
        self.assertIn(f'Inspection closed after {n} images',log)
        op,prior=self.mock_session(pid,r,submitted,log)
        guard=Mock()
        watch=auto.GarageFocus(op)
        with patch.object(auto.time,'monotonic',side_effect=[0,.7,.8,1.2]), \
             patch.object(auto,'startup_window',return_value=(11,999)):
            for _ in range(3):watch.observe(r,submitted,prior,guard,10)
        self.os_mock.user32.SetForegroundWindow.assert_called_once()
        self.assertFalse(list(op.folder.glob('*.req')))
        self.assertIsNone(r.previous)
        self.assertEqual([follow(r,51644,i) for i in pair],['CAPTURE',expected])

    def test_garage_after_capture(self):
        self.garage(53484,3,(3,4),'OPERATION')

    def test_garage_after_accepted_yes(self):
        self.garage(12440,10,(11,12),'AC_TEST_CONFIRM')

    def test_short_loss_before_hud_capture(self):
        r,submitted,log=self.prefix(53508,17,True)
        op,prior=self.mock_session(53508,r,submitted,log)
        with patch.object(auto.time,'monotonic',return_value=0),patch.object(auto.time,'sleep'), \
             patch.object(auto,'startup_window',side_effect=[(11,999),(77,53508)]):
            auto.check_submission(op.folder,53508,r.last,'CAPTURE',r,prior,submitted,False,
                                  Mock(),10,op,1.5)
        self.os_mock.user32.SetForegroundWindow.assert_not_called()
        self.assertIsNone(r.trainer.previous)
        self.assertEqual([follow(r,51644,i) for i in (18,19)],['CAPTURE','TRAINER_HUD'])

    def test_loading(self):
        for pid,n in ((4272,17),(44800,17),(60308,16)):
            with self.subTest(pid=pid):
                r,_,_=self.prefix(pid,n,True)
                self.assertIsNone(r.trainer.previous)
                self.assertEqual([follow(r,51644,i) for i in (18,19)],['CAPTURE','TRAINER_HUD'])

    def test_weak_row(self):
        for pid,n,step,replacement in [(4488,29,5,(28,29)),(56884,33,7,(32,33))]:
            with self.subTest(pid=pid):
                r,_,_=self.prefix(pid,n,True)
                self.assertEqual(auto.trainer_row(photo(pid,n),step),(26,28))
                self.assertIsNone(r.trainer.previous)
                self.assertEqual([follow(r,51644,i) for i in replacement],['CAPTURE',auto.TRAINER[step][0]])

    def test_native_rejection_is_terminal(self):
        route,_,log=self.prefix(12660,41)
        self.assertIn('stale or changed game image 41',log)
        self.assertNotIn('Inspection accepted one step on frame 9508 ',log)
        with self.assertRaises(ValueError):
            auto.validate_session(fixture(12660),12660,log)
        with self.assertRaises(ValueError):
            route.observe(route.last,photo(12660,41))
        self.assertFalse((fixture(12660)/'ac-test.start.used').exists())

    def test_accepted(self):
        for pid,n in [(35064,43),(30620,43),(4432,44),(33176,44),(59056,43),
                      (58076,43),(51644,43),(52932,44)]:
            with self.subTest(pid=pid):
                route,submitted,_=self.prefix(pid,n)
                self.assertTrue(route.done)
                self.assertEqual(sum(cmd!='CAPTURE' for _,cmd in submitted.values()),18)


if __name__=='__main__':unittest.main()
