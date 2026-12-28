"""Trainer route tests. Only local fixtures. No input, launch or desktop calls."""
from contextlib import redirect_stdout, redirect_stderr
from pathlib import Path
import io
import sys
import tempfile
import unittest
from unittest.mock import patch

import numpy as np

HERE = Path(__file__).resolve().parent
ROOT = next(p for p in HERE.parents if (p/'tools/ac_test_arrival.py').is_file())
sys.path[:0] = [str(HERE),str(ROOT/'tools'),str(ROOT/'tests')]
import auto_ac_test as auto
import ac_test_arrival as arrival
from test_auto_ac_test import synthetic

# The ordinary route uses modes 0..5. Test the opt-in route from the first
# fresh LOCKED observation onward. Each observed transition uses two tickets.
def frame(n,stage):
    return auto.Ticket(n,n*72,n*1550,stage)


def new_route(refs):
    r = auto.Route([],arrival,trainer=refs)
    r.step = 6
    r.last = frame(16,'AC_TEST_CONFIRM')
    return r


class Protocol(unittest.TestCase):
    def test_opt_in_only(self):
        for args in ([], ['--live','--pid','5']):
            with patch.object(sys,'argv',['auto','fake','--reference','none','--trainer-reference','none',*args]), \
                    redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
                auto.main()

    def test_ticket_bounds(self):
        with tempfile.TemporaryDirectory() as directory:
            d = Path(directory)
            for n in (40,41,80,81):
                (d/f'inspect-{n:03}.txt').write_bytes(b'41\n700\nTRAINER_DONE\n')
                if n>40:
                    with self.assertRaises(ValueError):
                        auto.ticket(d,n)
                if n<=80:
                    self.assertEqual(auto.ticket(d,n,True).stage,'TRAINER_DONE')
                else:
                    with self.assertRaises(ValueError):
                        auto.ticket(d,n,True)

    def test_signature_regions(self):
        a = np.zeros((1080,1920,3),np.uint8)
        q = auto.signature(a,auto.HUD_AREAS)
        self.assertEqual(len(q),16)
        a[0,0]=255
        self.assertEqual(auto.signature(a,auto.HUD_AREAS),q)
        a[840,120,0]=1
        self.assertNotEqual(auto.signature(a,auto.HUD_AREAS),q)
        a[840,120,0]=0
        a[937,1244,2]=1
        self.assertNotEqual(auto.signature(a,auto.HUD_AREAS),q)

    def test_wrong_stage_and_late(self):
        img = np.zeros((1080,1920,3),np.uint8)
        for t in (frame(17,'TRAINER_PAUSE'),frame(18,'LOCKED'),frame(16,'LOCKED')):
            with self.assertRaises(ValueError):
                new_route({}).observe(t,img)

    def test_never_advance_blindly(self):
        img = np.zeros((1080,1920,3),np.uint8)
        for i,(verb,state,_) in enumerate(auto.TRAINER[1:],1):
            r = new_route({})
            r.trainer.step = i
            with patch.object(auto,'trainer_label',side_effect=[state,'unknown']):
                self.assertEqual(r.observe(frame(17,verb),img),'CAPTURE')
                with self.assertRaises(ValueError):
                    r.observe(frame(18,verb),img)

    def test_target_required(self):
        img = np.zeros((1080,1920,3),np.uint8)
        r = new_route({})
        r.trainer.step=len(auto.TRAINER)-1
        with patch.object(auto,'trainer_label',return_value='reticle_only'):
            for n in range(17,23):
                self.assertEqual(r.observe(frame(n,'TRAINER_DONE'),img),'CAPTURE')
            with self.assertRaises(ValueError):
                r.observe(frame(23,'TRAINER_DONE'),img)


class Recordings(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        candidates = sorted((ROOT/'offline/addons').glob('ac-test-*'))
        for folder in candidates:
            try:
                cls.refs=auto.trainer_reference(folder)
            except (ValueError,OSError):
                continue
            cls.folder=folder
            break
        else:
            raise unittest.SkipTest('optional reviewed local reference is unavailable')
        cls.menus,cls.arrivals=synthetic()
        cls.trainer = [70,70,71,80,73,75,76,77,78,79,79,80,85]

    def image(self,n):
        a=self.refs[n]
        return a.repeat(3,0).repeat(3,1)

    def bright_pause(self):
        # The reviewed PAUSE/ENEMY frame is mid-fade. Simulate the fully
        # visible title from PAUSE/ASSEMBLY, leaving the selection unchanged.
        a=self.image(80)
        title=auto.PAUSE_AREAS[0]
        auto.crop(a,title)[:]=auto.crop(self.image(71),title)
        return a

    def test_pause_fade(self):
        dark=self.image(80)
        bright=self.bright_pause()
        title=auto.PAUSE_AREAS[0]
        self.assertFalse(auto.readable(auto.crop(dark,title)))
        self.assertTrue(auto.readable(auto.crop(bright,title)))
        for i in (3,11):
            verb=auto.TRAINER[i][0]
            r=new_route(self.refs)
            r.trainer.step=i
            for n,a in enumerate((dark,bright,dark,bright),17):
                self.assertEqual(r.observe(frame(n,verb),a),'CAPTURE')
            self.assertEqual(r.observe(frame(21,verb),bright),verb+' '+auto.signature(bright,auto.PAUSE_AREAS))
            r=new_route(self.refs)
            r.trainer.step=i
            for n in (17,18):
                self.assertEqual(r.observe(frame(n,verb),dark),'CAPTURE')
            with self.assertRaisesRegex(ValueError,'unreadable trainer menu'):
                r.observe(frame(19,verb),dark)

    def test_native_contrast_threshold(self):
        # Native matches() counts RGB sums strictly above 495 and below 360.
        a=np.full((8,16,3),165,np.uint8)
        a[:4]=119
        self.assertFalse(auto.readable(a))
        a[4:,:,0]=166
        self.assertTrue(auto.readable(a))
        a[0,0]=120
        self.assertFalse(auto.readable(a))

    def test_reference(self):
        self.assertEqual(auto.trainer_label(self.image(83),self.refs,arrival),'reticle_only')
        for n,(_,label,_) in zip(self.trainer,auto.TRAINER,strict=True):
            self.assertEqual(auto.trainer_label(self.image(n),self.refs,arrival),label)
        for n,box in ((71,(53,70,80,8)),(73,(354,175,56,10)),(76,(304,178,41,8)),
                      (79,(374,193,15,9)),(79,(354,175,56,10)),(85,(309,174,22,28))):
            a = self.refs[n].copy()
            auto.crop(a,box)[:]=0
            self.assertNotEqual(auto.trainer_label(a,self.refs,arrival),
                                auto.trainer_label(self.refs[n],self.refs,arrival))

    def test_apply_followup(self):
        r = new_route(self.refs)
        r.trainer.step=9
        self.assertEqual(r.observe(frame(17,'TRAINER_APPLY'),self.image(79)),'CAPTURE')
        self.assertTrue(r.observe(frame(18,'TRAINER_APPLY'),self.image(79)).startswith('TRAINER_APPLY '))
        # No observation of the original interval after confirmation. The
        # actual next image must still show that same, highlighted AI OFF.
        for n in (77,78,80,82):
            with self.assertRaises(ValueError):
                r.observe(frame(r.last.number+1,'TRAINER_BACK'),self.image(n))

    def test_selected_rows(self):
        # Match the selected-vs-adjacent guard in the native reader.
        for step,n in enumerate(self.trainer[2:-1],2):
            a=self.image(n)
            pause=step in (2,3,11)
            x,y=(429,144) if pause else (834,534) if step in (5,6) else (1044,528)
            line=lambda y: int(a[y:y+24,x:x+36,:].mean())
            delta=line(y)-line(y+(63 if pause else 51))
            self.assertGreaterEqual(delta if step in (2,4,6,7) else -delta,60 if pause else 28)

    def test_closed_loop(self):
        # Synthetic ticket / log exchange only, with original local UI samples
        # at 3x nearest scaling. The AI OFF followup is explicitly simulated.
        with tempfile.TemporaryDirectory() as tmp, patch.object(auto,'ADDONS',Path(tmp).resolve()):
            folder=auto.ADDONS/'ac-test-20000101-000001-7'
            folder.mkdir()
            log=auto.ADDONS/'AC6VR.log'
            log.write_text('AC TEST directory created: '+folder.name+'\nAC TEST OPERATION route, test\n')
            sequence=[(auto.STAGES[i],i) for i in range(6) for _ in range(2)]
            sequence += [('LOCKED' if not i else verb,n)
                         for i,((verb,_,_),n) in enumerate(zip(auto.TRAINER[:-1],self.trainer[:-1]))
                         for _ in range(2)]
            sequence += [('TRAINER_DONE',n) for n in (70,70,82,83,84,85)]
            self.assertGreater(len(sequence),40)
            n=0
            commands=[]

            def game(_):
                nonlocal n
                with log.open('a') as stream:
                    if n:
                        start=n==len(sequence)
                        name='ac-test.start' if start else f'inspect-{n:03}-{n*1550}.req'
                        path=folder/name
                        if not path.exists():
                            return
                        body=path.read_text()
                        path.rename(folder/(name+'.used'))
                        if start:
                            self.assertEqual(body,str(n*1550))
                            stream.write(f'AC TEST recording accepted on image {n} frame {72*n}\n')
                            return
                        if body!='CAPTURE':
                            commands.append(body.split()[0])
                            stream.write(f'Inspection accepted one step on frame {72*n} stage=3\n')
                    n+=1
                    stage=sequence[n-1][0]
                    (folder/f'inspect-{n:03}.txt').write_bytes(f'{72*n}\n{1550*n}\n{stage}\n'.encode())
                    stream.write(f'Inspection {n} ready frame={72*n} stage={min(3,(n-1)//4)}\n')

            def pixels(path):
                idx=sequence[n-1][1]
                if idx==80:
                    return self.bright_pause()
                return self.arrivals[idx] if idx<6 else self.image(idx)

            with patch.object(auto.time,'sleep',game),patch.object(auto,'foreground',lambda _:1550*n+5), \
                    patch.object(auto,'read_image',pixels),redirect_stdout(io.StringIO()):
                report=auto.live(folder,self.menus,7,arrival,trainer=self.refs)
            self.assertEqual(report,dict(result='accepted',image=len(sequence)))
            self.assertEqual(commands,list(auto.VERBS)+[v for v,_,_ in auto.TRAINER[:-1]])
            self.assertTrue((folder/'ac-test.start.used').is_file())


if __name__=='__main__':
    unittest.main()
