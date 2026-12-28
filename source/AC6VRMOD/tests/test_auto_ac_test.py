"""Synthetic auto-route tests. No game, screen, live writer, or template files."""
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch
from contextlib import redirect_stdout
import io
import json

import numpy as np

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import auto_ac_test as auto


class HUD:
    @staticmethod
    def is_ac_test_hud(image):
        return image.getpixel((0,0)) == (255,255,255)

    @staticmethod
    def has_arrived(first,second):
        return first is not second and all(map(HUD.is_ac_test_hud,(first,second)))


def synthetic():
    random = np.random.default_rng(25)
    refs, images = [], []
    def pattern(a,box,base,mask=None):
        p = auto.crop(a,box)
        if mask is None:
            mask = random.random(p.shape[:2])<.22
        p[:] = np.where(mask[...,None],230,base)
        return mask
    for i,box in enumerate(auto.ROWS):
        a = np.full((1080,1920,3),38,np.uint8)
        auto.crop(a,box)[:] = 94
        for b in (auto.REGIONS[0],auto.REGIONS[i+1],auto.REGIONS[-1]):
            pattern(a,b,94)
        images.append(a)
        refs.append([auto.crop(a,b) for b in auto.REGIONS])
    masks = []
    for i in range(2):
        a = np.zeros_like(a)
        for j,x in enumerate((1005,614)):
            auto.crop(a,(x,575,276,37))[:] = 150 if j==i else 80
        for j,box in enumerate(auto.DIALOG):
            base = int(np.median(auto.crop(a,box))) if j else 70
            m = pattern(a,box,base,masks[j] if i else None)
            if not i:
                masks.append(m)
        images.append(a)
    refs.append([auto.crop(images[4],b) for b in auto.DIALOG])
    return refs,images


class AutoTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.refs, cls.images = synthetic()

    def setUp(self):
        self.route = auto.Route(self.refs,HUD)
        self.n = 0

    def see(self,step,image=None):
        self.n += 1
        t = auto.Ticket(self.n,30*self.n,1500*self.n,auto.STAGES[step])
        return self.route.observe(t, self.images[step] if image is None else image)

    def advance(self,n=6):
        for i in range(n):
            self.assertEqual(self.see(i),'CAPTURE')
            self.assertEqual(self.see(i).split()[0],auto.VERBS[i])

    def test_once(self):
        self.advance()
        self.assertEqual(self.see(6,np.zeros_like(self.images[0])),'CAPTURE')
        hud = np.full_like(self.images[0],255)
        self.assertEqual(self.see(6,hud),'CAPTURE')
        self.assertEqual(self.see(6,hud),'START')
        with self.assertRaises(ValueError):
            self.see(6,hud)

    def test_refuse_wrong(self):
        for i,a in enumerate(self.images):
            self.assertEqual(auto.identify(a,self.refs),auto.STATES[i])
            b = a.copy()
            auto.crop(b,auto.REGIONS[-1] if i<4 else auto.DIALOG[0])[:] = 55
            self.assertIsNone(auto.identify(b,self.refs))
        self.advance(4)
        with self.assertRaises(ValueError):
            self.see(4,self.images[5])

    def test_no_repeat_on_delay(self):
        self.advance(1)
        for _ in range(2):
            self.assertEqual(self.see(1,self.images[0]),'CAPTURE')
        with self.assertRaises(ValueError):
            self.see(1,self.images[0])

    def test_initial_loading_frames_need_fresh_pair(self):
        black=np.zeros_like(self.images[0])
        garage=np.full_like(black,44)
        garage[700:900,1300:1500]=253
        for image in (black,black,garage,garage):
            self.assertEqual(self.see(0,image),'CAPTURE')
            self.assertIsNone(self.route.previous)
            self.assertEqual(self.route.step,0)
        self.advance()

    def test_first_design_title_and_description_without_rows(self):
        faded=np.full_like(self.images[0],43)
        for k in (0,5):
            auto.crop(faded,auto.REGIONS[k])[:]=self.refs[0][k]
        self.assertIsNone(auto.identify(faded,self.refs))
        self.assertEqual(self.see(0,faded),'CAPTURE')
        self.assertIsNone(self.route.previous)
        self.assertEqual(self.see(0),'CAPTURE')
        self.assertEqual(self.see(0),auto.garage_command(0))
        blank=np.zeros_like(faded)
        partial=faded.copy()
        auto.crop(partial,auto.REGIONS[5])[:]=self.refs[1][5]
        dialog=faded.copy()
        auto.crop(dialog,auto.DIALOG[0])[:]=self.refs[4][0]
        row=faded.copy()
        auto.crop(row,auto.ROWS[1])[0,0,0]=160
        for previous,bad in (([],partial),([],dialog),([],row),([blank],faded),([faded],blank),
                             ([faded],faded),([faded],self.images[1]),([faded,self.images[0]],faded)):
            self.route=auto.Route(self.refs,HUD)
            self.n=0
            for image in previous:
                self.assertEqual(self.see(0,image),'CAPTURE')
            with self.assertRaisesRegex(ValueError,'expected design'):
                self.see(0,bad)

    def test_initial_loading_budget_and_ambiguity(self):
        black=np.zeros_like(self.images[0])
        partial=black.copy()
        auto.crop(partial,auto.REGIONS[0])[0,0,0]=160
        dialog=black.copy()
        auto.crop(dialog,auto.DIALOG[0])[:]=self.refs[4][0]
        for previous,bad in (([black]*4,black),([],partial),([],dialog),([self.images[0]],black),
                             *[([black],m) for m in self.images[1:]]):
            self.route=auto.Route(self.refs,HUD)
            self.n=0
            for image in previous:
                self.assertEqual(self.see(0,image),'CAPTURE')
            with self.assertRaisesRegex(ValueError,'expected design'):
                self.see(0,bad)
        self.route=auto.Route(self.refs,HUD)
        self.n=0
        self.advance(1)
        with self.assertRaisesRegex(ValueError,'expected operation'):
            self.see(1,black)

    def test_stale_ticket(self):
        self.see(0)
        for bad in [(1,60,3000,'OPERATION'),(2,30,3000,'OPERATION'),
                    (2,60,1501,'OPERATION'),(2,60,3000,'AC_TEST')]:
            with self.assertRaises(ValueError):
                self.route.observe(auto.Ticket(*bad),self.images[0])

    def test_hud_disappears(self):
        self.advance()
        self.see(6,np.full_like(self.images[0],255))
        with self.assertRaises(ValueError):
            self.see(6,np.zeros_like(self.images[0]))

    def test_ticket_guard(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(auto,'ADDONS',Path(tmp).resolve()):
            p = auto.ADDONS/'ac-test-20261221-210000-123'
            p.mkdir()
            txt = p/'inspect-001.txt'
            txt.write_bytes(b'99\n120000\nOPERATION\n')
            log = (f'AC TEST directory created: {p.name}\nAC TEST OPERATION route, test\n'
                   'Inspection 1 ready frame=99 stage=0\n')
            t = auto.ticket(p,1)
            auto.check_ready(p,123,t,log,120101,{})
            for pid,now,msg in ((12,120200,log),(123,119800,log),(123,125000,log),
                                (123,120200,log+'Inspection rejected'),(123,120200,'')):
                with self.assertRaises(ValueError):
                    auto.check_ready(p,pid,t,msg,now,{})
            (p/t.request).touch()
            with self.assertRaises(ValueError):
                auto.check_ready(p,123,t,log,120201,{})
            txt.write_bytes(b'99\n120000')
            with self.assertRaises(ValueError):
                auto.ticket(p,1)

    @unittest.skipUnless(sys.platform=='win32','Windows atomic rename')
    def test_foreground_failure(self):
        for states in ([ValueError('no foreground')], [1610, ValueError('focus changed')]):
            with tempfile.TemporaryDirectory() as tmp, patch.object(auto,'ADDONS',Path(tmp).resolve()):
                p = auto.ADDONS/'ac-test-20261221-210000-123'
                p.mkdir()
                (p/'inspect-001.txt').write_bytes(b'30\n1500\nOPERATION\n')
                (auto.ADDONS/'AC6VR.log').write_text(
                    f'AC TEST directory created: {p.name}\nAC TEST OPERATION route, test\n'
                    'Inspection 1 ready frame=30 stage=0\n')
                with patch.object(auto.time,'sleep'), patch.object(auto,'foreground',side_effect=states), \
                        patch.object(auto,'read_image',return_value=self.images[0]):
                    with self.assertRaisesRegex(ValueError,'no foreground|focus changed'):
                        auto.live(p,self.refs,123,HUD)
                self.assertFalse(list(p.glob('*.pending')))
                self.assertFalse(list(p.glob('*.req')))

    @unittest.skipUnless(sys.platform=='win32','Windows atomic rename')
    def test_local_ticket_exchange(self):
        # All files are sandbox fixtures. No Windows foreground queries.
        with tempfile.TemporaryDirectory() as tmp, patch.object(auto,'ADDONS',Path(tmp).resolve()):
            p = auto.ADDONS/'ac-test-20261221-210000-123'
            p.mkdir()
            log = auto.ADDONS/'AC6VR.log'
            log.write_text(f'AC TEST directory created: {p.name}\nAC TEST OPERATION route, test\n')
            photos = [a for a in self.images for _ in range(2)]+[np.full_like(self.images[0],255)]*2
            n = 0
            def game(_):
                nonlocal n
                with log.open('a') as stream:
                    if n:
                        start = n==len(photos)
                        name = 'ac-test.start' if start else f'inspect-{n:03}-{1500*n}.req'
                        path = p/name
                        if not path.exists():
                            return
                        body = path.read_text()
                        path.rename(p/(name+'.used'))
                        if start:
                            self.assertEqual(body,str(n*1500))
                            stream.write(f'AC TEST recording accepted on image {n} frame {n*30}\n')
                            return
                        if body!='CAPTURE':
                            stream.write(f'Inspection accepted one step on frame {n*30} stage=0\n')
                    n += 1
                    i = (n-1)//2
                    (p/f'inspect-{n:03}.txt').write_bytes(f'{30*n}\n{1500*n}\n{auto.STAGES[i]}\n'.encode())
                    stream.write(f'Inspection {n} ready frame={30*n} stage={i//2}\n')
            with patch.object(auto.time,'sleep',game), patch.object(auto,'foreground',lambda _:n*1500+100), \
                    patch.object(auto,'read_image',lambda _:photos[n-1]), redirect_stdout(io.StringIO()):
                report = auto.live(p,self.refs,123,HUD)
            self.assertEqual(report,dict(result='accepted',image=14))
            self.assertEqual(len(list(p.glob('*.req.used'))),13)
            self.assertTrue((p/'ac-test.start.used').is_file())
            self.assertFalse(list(p.glob('*.pending')))


class GarageRetryTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.refs,cls.images=synthetic()

    def exchange(self,step=5,error=None):
        from contextlib import ExitStack
        from types import SimpleNamespace
        with tempfile.TemporaryDirectory() as tmp, ExitStack() as stack:
            root=Path(tmp).resolve()
            p=root/'ac-test-20261221-210000-123'
            p.mkdir()
            log=root/'AC6VR.log'
            prefix='04:53:19:971 [ 1234] | INFO  | '
            log.write_text(prefix+f'AC TEST directory created: {p.name}\nAC TEST OPERATION route, test\n')
            run=SimpleNamespace(pid=123,hwnd=77,born=5,folder=p,validate_lock=Mock())
            hud=np.full_like(self.images[0],255)
            order=[i for i in range(7) for _ in range(2)]
            j=2*(step+1)
            order[j:j]=[step,step]
            n=0
            issued=[]
            def game(_):
                nonlocal n
                with log.open('a') as out:
                    if n:
                        start=n==len(order)
                        name='ac-test.start' if start else f'inspect-{n:03}-{n*1500}.req'
                        req=p/name
                        if not req.exists():
                            return
                        body=req.read_text()
                        used=p/(name+'.used')
                        req.rename(used)
                        issued.append(body)
                        if start:
                            out.write(prefix+f'AC TEST recording accepted on image {n} frame {n*30}\n')
                            return
                        if n==j or (n==j+2 and error=='twice'):
                            frame=n*30+int(error=='wrong_frame')
                            warn=prefix.replace('INFO','WARN')
                            if error=='wrong_owner':
                                warn=warn.replace('[ 1234]','[ 1235]')
                            if error!='missing':
                                out.write(warn+f'Inspection rejected stale or changed game image {frame}\n')
                            if error=='accepted':
                                out.write(prefix+f'Inspection accepted one step on frame {n*30} stage=3\n')
                            if error=='tamper':
                                used.write_bytes(b'CAPTURE')
                        elif body!='CAPTURE':
                            out.write(prefix+f'Inspection accepted one step on frame {n*30} stage={order[n]//2}\n')
                    n+=1
                    i=order[n-1]
                    (p/f'inspect-{n:03}.txt').write_bytes(f'{30*n}\n{1500*n}\n{auto.STAGES[i]}\n'.encode())
                    out.write(prefix+f'Inspection {n} ready frame={n*30} stage={i//2}\n')
            def image(_):
                i=order[n-1]
                if (error=='changed' and n==j+1) or (error=='second' and n==j+2):
                    i=4
                return self.images[i] if i<6 else hud
            for owner,key,value in ((auto,'ADDONS',root),(auto.time,'sleep',game),
                    (auto,'startup_focus',Mock(return_value={})),(auto,'foreground',lambda _:1500*n+30),
                    (auto.GarageFocus,'observe',Mock()),(auto,'read_image',image),
                    (auto,'check_game',lambda _:5),(auto,'game_window',lambda _:77),
                    (auto,'startup_window',lambda:(77,123)),(auto,'input_idle',lambda:error!='active')):
                stack.enter_context(patch.object(owner,key,value))
            stack.enter_context(redirect_stdout(io.StringIO()))
            def execute():
                return auto.live(p,self.refs,123,HUD,launched=auto.time.monotonic(),identity=run)
            if error:
                with self.assertRaises(ValueError):
                    execute()
                limit=j+(2 if error=='twice' else 1 if error=='second' else 0)
                self.assertLessEqual(len(issued),limit)
                self.assertFalse((p/'ac-test.start').exists())
            else:
                self.assertEqual(execute(),dict(result='accepted',image=16))
                self.assertEqual(issued[j-1:j+2],[auto.garage_command(step),'CAPTURE',auto.garage_command(step)])
            self.assertFalse(list(p.glob('*.pending')))
            self.assertFalse(list(p.glob('*.req')))

    def test_native_refusal_needs_two_new_images(self):
        for step in range(6):
            with self.subTest(step=step):
                self.exchange(step)

    def test_ambiguous_or_repeated_refusal_does_not_reissue(self):
        for error in ('missing','wrong_frame','wrong_owner','accepted','tamper','changed','second','twice','active'):
            with self.subTest(error=error):
                self.exchange(error=error)


class TrainerTimeoutTest(unittest.TestCase):
    def setUp(self):
        from types import SimpleNamespace
        tmp=tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        p=Path(tmp.name).resolve()/'ac-test-20261222-060557-52584'
        p.mkdir()
        self.run_info=SimpleNamespace(pid=52584,folder=p,hwnd=77,born=1,validate_lock=Mock())
        addons=patch.object(auto,'ADDONS',p.parent)
        addons.start()
        self.addCleanup(addons.stop)
        self.verb='TRAINER_AI_ROW'
        self.route=auto.Route([],HUD,{})
        self.route.step=6
        self.route.trainer.step=8
        self.route.last=old=auto.Ticket(33,8013,10000,self.verb)
        self.first=auto.Ticket(34,8201,12600,self.verb)
        self.second=auto.Ticket(35,8380,14200,self.verb)
        self.prefix='06:05:57:000 [ 53104] | INFO  | '
        self.log=self.prefix+f'AC TEST directory created: {p.name}\nAC TEST OPERATION route, test\n'
        self.ready(old)
        self.log+=self.prefix.replace('INFO','WARN')+(
            'Inspection trainer discarded image=33 frame=8013 step=7 reason=verify-timeout queuedMs=156 verifyMs=875\n')
        self.ready(self.first)
        self.sub=auto.Submissions()
        self.consume(old,self.verb+' 39aa4979e8441773')

    def ready(self,t):
        (self.run_info.folder/f'inspect-{t.number:03}.txt').write_bytes(f'{t.frame}\n{t.tick}\n{t.stage}\n'.encode())
        self.log+=self.prefix+f'Inspection {t.number} ready frame={t.frame} stage=3\n'

    def consume(self,t,cmd):
        name=t.request+'.used'
        (self.run_info.folder/name).write_bytes(cmd.encode())
        self.sub[name]=t.frame,cmd

    def test_no_action_until_two_new_menu_images(self):
        image=np.zeros((1080,1920,3),np.uint8)
        for box in auto.SETTING_AREAS:
            auto.crop(image,box)[:4]=255
        image[528:552,1044:1080]=139
        image[579:603,1044:1080]=100
        with patch.object(auto,'trainer_label',return_value='trainer_on'):
            for t in (self.first,self.second):
                self.assertTrue(self.sub.trainer_recheck(self.run_info,self.route,t,lambda:self.log))
                cmd=self.route.observe(t,image.copy())
                auto.check_ready(self.run_info.folder,52584,t,self.log,t.tick+100,self.sub,True)
                if t==self.first:
                    self.assertEqual(cmd,'CAPTURE')
                    self.consume(t,cmd)
                    self.ready(self.second)
                else:
                    self.assertEqual(cmd,self.verb+' '+auto.signature(image,auto.SETTING_AREAS))
                    self.consume(t,cmd)
        self.assertEqual(self.route.trainer.step,8)
        self.assertFalse(self.sub.trainer_recheck(self.run_info,self.route,
                         auto.Ticket(36,8500,16000,self.verb),lambda:self.log))

    def test_requires_unique_native_precommit_proof(self):
        for bad in ('',self.log+self.log,self.log+'Inspection accepted one step on frame 8013 stage=3\n',
                    self.log+'Inspection trainer stopped image=34 reason=focus phase=1\n',
                    self.log.replace('53104] | WARN','4422] | WARN'),self.log.replace('step=7','step=8'),
                    self.log.replace('875','249'),self.log.replace('875','2000'),self.log.replace('156','4125'),
                    self.log.replace('verify-timeout','signature-or-row'),self.log.replace('frame=8201','frame=8202')):
            with self.assertRaises(ValueError):
                auto.Submissions(self.sub).trainer_recheck(self.run_info,self.route,self.first,lambda:bad)
        with self.assertRaises(ValueError):
            self.sub.trainer_recheck(None,self.route,self.first,lambda:self.log)
        self.assertEqual(self.route.trainer.step,8)
        (self.run_info.folder/(self.route.last.request+'.used')).write_bytes(b'CAPTURE')
        with self.assertRaises(ValueError):
            self.sub.trainer_recheck(self.run_info,self.route,self.first,lambda:self.log)

    def test_no_changed_session_focus_input_or_expired_ticket(self):
        self.sub.trainer_recheck(self.run_info,self.route,self.first,lambda:self.log)
        t=self.first
        for born,handle,idle,age in ((2,77,True,50),(1,78,True,50),(1,77,False,50),(1,77,True,5000)):
            with patch.object(auto,'check_game',return_value=born), patch.object(auto,'game_window',return_value=77), \
                    patch.object(auto,'startup_window',return_value=(handle,52584)), \
                    patch.object(auto,'input_idle',return_value=idle), patch.object(auto,'foreground',return_value=t.tick+age), \
                    self.assertRaises(ValueError):
                auto.check_submission(self.run_info.folder,52584,t,'CAPTURE',self.route,lambda:self.log,
                                      self.sub,True,Mock(),float('inf'),self.run_info,0)


class TrainerArrivalTest(unittest.TestCase):
    def setUp(self):
        ref=np.random.default_rng(4272).integers(48,136,(360,640),dtype=np.uint8)
        ref=np.repeat(ref[:,:,None],3,axis=2)
        ref[0,0]=255
        self.refs={n:np.zeros_like(ref) for n in (71,73,75,82,83,85)}
        self.refs[70]=ref
        self.good=ref.repeat(3,0).repeat(3,1)
        self.early=self.good.copy()
        auto.crop(self.early[1::3,1::3],(275,115,90,35))[:]=80
        self.route=auto.Route([],HUD,self.refs)
        self.route.step=6
        self.route.last=auto.Ticket(16,160,24000,'LOCKED')

    def see(self,image):
        n=self.route.last.number+1
        stage='LOCKED' if not self.route.trainer.step else 'TRAINER_PAUSE'
        return self.route.observe(auto.Ticket(n,n*10,n*1500,stage),image)

    def stops(self,image):
        """Never acted on: at most looked at again, and the third look at the latest stops the route."""
        self.setUp()
        with self.assertRaisesRegex(ValueError,'got unknown|did not settle'):
            for _ in range(3):
                self.assertEqual(self.see(image),'CAPTURE')
                self.assertIsNone(self.route.trainer.previous)
                self.assertEqual(self.route.trainer.step,0)
        self.setUp()

    def test_background_only_never_counts(self):
        self.assertEqual(auto.trainer_label(self.early,self.refs,HUD),'unknown')
        self.assertEqual(auto.trainer_label(self.good,self.refs,HUD),'hud')
        for image in (self.early,self.good,self.early,self.good):
            self.assertEqual(self.see(image),'CAPTURE')
            self.assertEqual(self.route.trainer.step,0)
        self.assertEqual(self.see(self.good),'TRAINER_HUD '+auto.signature(self.good,auto.HUD_AREAS))
        with self.assertRaisesRegex(ValueError,'TRAINER_PAUSE'):
            self.see(self.early)

    def spawn(self):
        flash,landing,target=(self.good.copy() for _ in range(3))
        auto.crop(flash[1::3,1::3],(293,150,18,8))[:]=(255,0,0)
        auto.crop(landing[1::3,1::3],(313,184,12,16))[:]=220
        auto.crop(target[1::3,1::3],(293,150,8,8))[:]=(255,0,0)
        body=auto.crop(target[1::3,1::3],(309,174,22,28))
        body[:]=255-body
        self.refs[85]=target[1::3,1::3].copy()
        self.route.trainer.step=len(auto.TRAINER)-1
        return flash,landing,target

    def done(self,image):
        n=self.route.last.number+1
        return self.route.observe(auto.Ticket(n,n*10,n*1500,'TRAINER_DONE'),image)

    def test_spawn_transients_never_count_as_target(self):
        flash,landing,target=self.spawn()
        self.assertEqual(auto.trainer_label(landing,self.refs,HUD),'unknown')
        for image in (flash,landing,landing):
            self.assertEqual(self.done(image),'CAPTURE')
            self.assertIsNone(self.route.trainer.previous)
        self.assertEqual(self.done(target),'CAPTURE')
        self.assertEqual(self.done(target.copy()),'START')

    def test_mark_missing_for_a_moment_drops_the_pair_only(self):
        _,_,target=self.spawn()
        self.assertEqual(auto.trainer_label(self.good,self.refs,HUD),'hud')
        for image in (target,self.good,target):          # seen, gone, seen: one image alone never starts
            self.assertEqual(self.done(image),'CAPTURE')
            self.assertFalse(self.route.done)
        self.assertEqual(self.done(target.copy()),'START')

    def test_mark_that_comes_and_goes_runs_out(self):
        _,_,target=self.spawn()
        for _ in range(6):
            self.assertEqual(self.done(target),'CAPTURE')
            self.assertEqual(self.done(self.good),'CAPTURE')
        self.assertEqual(self.done(target),'CAPTURE')
        with self.assertRaisesRegex(ValueError,'trainer target timeout'):
            self.done(self.good)

    def ember_pair(self):
        _,landing,target=self.spawn()
        flare=self.good.copy()
        thumb=flare[1::3,1::3]
        auto.crop(thumb,(312,181,8,8))[:]=(225,128,38)
        auto.crop(thumb,(322,189,7,6))[:]=(245,234,169)
        auto.crop(landing,(976,466,3,3))[:]=(219,108,39)
        landing[467,977]=(250,193,68)
        return flare,landing,target

    def test_fading_pair_capture_only(self):
        flare,spark,target=self.ember_pair()
        self.assertEqual(auto.trainer_label(flare,self.refs,HUD),'reticle_only')
        self.assertEqual(auto.trainer_label(spark,self.refs,HUD),'unknown')
        for n,image in enumerate((flare,spark),1):
            self.assertEqual(self.done(image),'CAPTURE')
            t=self.route.trainer
            self.assertEqual(t.wait,n)
            self.assertFalse(self.route.done or t.unmarked)
            self.assertIsNone(t.previous)
            self.assertIsNone(t.flash)
        self.assertEqual(self.done(target),'CAPTURE')
        self.assertEqual(self.done(target.copy()),'START')

    def test_fading_pair_needs_first_adjacent_observations(self):
        flare,spark,_=self.ember_pair()
        with self.assertRaisesRegex(ValueError,'unconfirmed landing spark'):
            self.done(spark)
        self.assertEqual(self.done(self.good),'CAPTURE')
        self.assertEqual(self.done(flare),'CAPTURE')
        with self.assertRaisesRegex(ValueError,'unconfirmed landing spark'):
            self.done(spark)

    def test_fading_pair_cannot_follow_positive_or_start_normal_landing(self):
        flare,spark,target=self.ember_pair()
        _,landing,_=self.spawn()
        self.done(flare)
        self.done(spark)
        with self.assertRaisesRegex(ValueError,'unconfirmed trainer landing'):
            self.done(landing)
        self.assertEqual(self.done(target),'CAPTURE')
        with self.assertRaisesRegex(ValueError,'got unknown'):
            self.done(spark)

    def test_fading_pair_no_generic_dot_or_changed_scene(self):
        flare,spark,_=self.ember_pair()
        self.done(flare)
        for rect,value in (((976,466,1,1),(255,0,0)), ((977,467,1,1),(219,108,39)),
                           ((980,468,1,1),(230,90,30)), ((0,0,1,1),0),
                           ((144,357,450,246),0), ((927,522,66,18),0)):
            bad=spark.copy()
            auto.crop(bad,rect)[:]=value
            with self.subTest(rect=rect),self.assertRaisesRegex(ValueError,'got unknown'):
                self.done(bad)

    def test_red_bracket_cannot_authorize_spark(self):
        flare,spark,_=self.ember_pair()
        auto.crop(flare[1::3,1::3],(312,181,8,8))[:]=(255,0,0)
        self.done(flare)
        with self.assertRaisesRegex(ValueError,'unconfirmed landing spark'):
            self.done(spark)

    def test_fading_pair_uses_original_budget(self):
        flare,spark,_=self.ember_pair()
        for image in (flare,spark,self.good,self.good,self.good,self.good):
            self.assertEqual(self.done(image),'CAPTURE')
        with self.assertRaisesRegex(ValueError,'trainer target timeout'):
            self.done(self.good)

    def test_landing_needs_flare_and_contiguous_short_window(self):
        flash,landing,target=self.spawn()
        with self.assertRaisesRegex(ValueError,'unconfirmed'):
            self.done(landing)
        for image in (flash,landing,landing):
            self.assertEqual(self.done(image),'CAPTURE')
        changed=landing.copy()
        auto.crop(changed[1::3,1::3],(313,184,12,16))[:]=255
        self.assertEqual(auto.trainer_label(changed,self.refs,HUD,report_spawn=True),'landing')
        with self.assertRaisesRegex(ValueError,'unconfirmed'):
            self.done(changed)
        self.assertEqual(self.done(target),'CAPTURE')
        with self.assertRaisesRegex(ValueError,'got unknown'):
            self.done(landing)

    def test_stationary_no_marker_does_not_start_or_extend_timeout(self):
        flash,landing,_=self.spawn()
        for image in [flash]+[landing]*5:
            self.assertEqual(self.done(image),'CAPTURE')
            self.assertIsNone(self.route.trainer.previous)
            self.assertFalse(self.route.done)
        with self.assertRaisesRegex(ValueError,'target timeout'):
            self.done(landing)

    def test_marker_after_stationary_sequence_needs_two_positives(self):
        flash,landing,target=self.spawn()
        for image in (flash,landing,landing,landing,landing,target):
            self.assertEqual(self.done(image),'CAPTURE')
        self.assertEqual(self.done(target.copy()),'START')

    def test_landing_requires_unchanged_hud_and_empty_bracket(self):
        flash,landing,_=self.spawn()
        self.assertEqual(self.done(flash),'CAPTURE')
        for rect in ((290,46,60,46),(48,119,150,82),(433,119,150,82),
                     (275,115,90,35),(309,174,22,6),(293,150,1,1)):
            bad=landing.copy()
            auto.crop(bad[1::3,1::3],rect)[:]=(255,0,0) if rect[2]==1 else 0
            with self.subTest(rect=rect),self.assertRaisesRegex(ValueError,'got unknown'):
                self.done(bad)

    def test_landing_uses_existing_target_timeout(self):
        flash,landing,_=self.spawn()
        self.route.trainer.wait=5
        self.assertEqual(self.done(flash),'CAPTURE')
        with self.assertRaisesRegex(ValueError,'target timeout'):
            self.done(landing)

    def test_background_wait_bounded(self):
        for _ in range(2):
            self.assertEqual(self.see(self.early),'CAPTURE')
        with self.assertRaisesRegex(ValueError,'did not settle'):
            self.see(self.early)

    def grid(self):
        image=self.good.copy()
        thumb=image[1::3,1::3]
        for box in ((290,46,60,46),(48,119,150,82),(433,119,150,82)):
            auto.crop(thumb,box)[:]+=(np.array([0,10,26],dtype=np.uint8))
        head=auto.crop(thumb,(290,46,60,46))
        head[::3]=head[::3,::-1].copy()
        return image

    def test_entry_grid_only_waits(self):
        image=self.grid()
        self.assertEqual(auto.trainer_label(image,self.refs,HUD),'unknown')
        self.assertEqual(self.see(image),'CAPTURE')
        self.assertIsNone(self.route.trainer.previous)
        self.assertEqual(self.see(self.good),'CAPTURE')
        with self.assertRaisesRegex(ValueError,'got entry_grid'):
            self.see(image)

    def fading_grid(self):
        image=self.good.copy()
        thumb=image[1::3,1::3]
        head=auto.crop(thumb,(290,46,60,46))
        head[::12]=head[::12,::-1].copy()
        auto.crop(thumb,(302,166,36,8))[:]=80
        for box in ((290,83,60,7),(48,169,150,11),(433,169,150,11)):
            auto.crop(thumb,box)[::3,::6]+=np.array([0,15,40],dtype=np.uint8)
        return image

    def test_fading_grid_requires_new_pair_and_shares_budget(self):
        image=self.fading_grid()
        self.assertEqual(auto.trainer_label(image,self.refs,HUD),'unknown')
        for x in (self.grid(),image):
            self.assertEqual(self.see(x),'CAPTURE')
            self.assertIsNone(self.route.trainer.previous)
        with self.assertRaisesRegex(ValueError,'did not settle'):
            self.see(image)

    def test_fading_grid_requires_two_normal_frames(self):
        self.assertEqual(self.see(self.fading_grid()),'CAPTURE')
        self.assertEqual(self.see(self.good),'CAPTURE')
        self.assertEqual(self.see(self.good),'TRAINER_HUD '+auto.signature(self.good,auto.HUD_AREAS))

    def test_fading_grid_rejects_bad_regions_and_second_observation(self):
        for box in ((290,83,60,7),(48,169,150,11),(433,169,150,11),(302,166,36,16)):
            image=self.fading_grid()
            auto.crop(image[1::3,1::3],box)[:]=auto.crop(self.refs[70],box)
            self.stops(image)
        for box in ((309,174,22,28),(275,115,90,35),(292,150,1,1),(48,119,150,82),(433,119,150,82)):
            image=self.fading_grid()
            auto.crop(image[1::3,1::3],box)[:]=(255,0,0)
            self.stops(image)
        self.assertEqual(self.see(self.good),'CAPTURE')
        with self.assertRaisesRegex(ValueError,'got entry_grid'):
            self.see(self.fading_grid())

    def test_grid_and_background_share_budget(self):
        for image in (self.grid(),self.early):
            self.assertEqual(self.see(image),'CAPTURE')
        with self.assertRaisesRegex(ValueError,'did not settle'):
            self.see(self.grid())

    def test_grid_rejects_missing_region_or_marker(self):
        for box in ((48,119,150,82),(433,119,150,82),(309,174,22,28),
                    (275,115,90,35),(290,46,60,46),(292,150,1,1)):
            image=self.grid()
            auto.crop(image[1::3,1::3],box)[:]=(255,0,0)
            self.stops(image)

    def test_unknown_body_or_header_stops(self):
        for box in ((309,174,22,28),(290,46,60,46)):
            image=self.early.copy()
            auto.crop(image[1::3,1::3],box)[:]=80
            self.stops(image)
        image=self.early.copy()
        auto.crop(image[1::3,1::3],(292,150,8,4))[:]=(255,0,0)
        with self.assertRaisesRegex(ValueError,'got reticle_only'):
            self.see(image)

    def test_no_arrival_extension(self):
        self.route.wait=13
        self.assertEqual(self.see(self.early),'CAPTURE')
        self.assertEqual(self.see(self.good),'CAPTURE')
        with self.assertRaisesRegex(ValueError,'arrival timeout'):
            self.see(self.good)

    def test_pair_verification_unchanged(self):
        self.assertEqual(self.see(self.early),'CAPTURE')
        self.assertEqual(self.see(self.good),'CAPTURE')
        with patch.object(HUD,'has_arrived',return_value=False):
            with self.assertRaisesRegex(ValueError,'trainer HUD changed'):
                self.see(self.good)


class CaptureFocusTest(unittest.TestCase):
    def setUp(self):
        from contextlib import ExitStack
        stack=ExitStack()
        self.addCleanup(stack.close)
        root=Path(stack.enter_context(tempfile.TemporaryDirectory())).resolve()
        stack.enter_context(patch.object(auto,'ADDONS',root))
        self.folder=root/'ac-test-20261222-011008-53508'
        self.folder.mkdir()
        lock=self.folder/'auto-ac-test.lock'
        lock.write_bytes(b'53508')
        self.id=auto.Operation(self.folder,53508,321,77,self.folder.stat().st_ino,lock.stat().st_ino)
        self.t=auto.Ticket(17,5665,8154640,'LOCKED')
        self.file=self.folder/'inspect-017.txt'
        self.file.write_bytes(b'5665\n8154640\nLOCKED\n')
        self.log=lambda:(f'AC TEST directory created: {self.folder.name}\nAC TEST OPERATION route, test\n'
                         'Inspection 17 ready frame=5665 stage=3\n')
        self.route=auto.Route([],HUD,{})
        self.route.last=self.t
        self.route.step=6
        self.route.trainer.previous=object()
        self.now=0
        self.guard=Mock()
        self.u=Mock()
        stack.enter_context(patch.object(auto.ctypes,'windll',Mock(user32=self.u),create=True))
        self.game=stack.enter_context(patch.object(auto,'check_game',return_value=321))
        self.window=stack.enter_context(patch.object(auto,'game_window',return_value=77))
        self.active=stack.enter_context(patch.object(auto,'startup_window',return_value=(88,999)))
        self.strict=stack.enter_context(patch.object(auto,'foreground',side_effect=ValueError('strict')))
        self.clock=stack.enter_context(patch.object(auto,'clock_ms',side_effect=lambda:8154700+int(self.now*1000)))
        stack.enter_context(patch.object(auto.time,'monotonic',lambda:self.now))
        def wait(seconds):
            self.now+=seconds
        stack.enter_context(patch.object(auto.time,'sleep',wait))

    def tearDown(self):
        self.assertEqual(self.u.mock_calls,[])
        self.assertFalse(list(self.folder.glob('*.req')))

    def validate(self,cmd='CAPTURE',expanded=False,deadline=170):
        return auto.check_submission(self.folder,53508,self.t,cmd,self.route,self.log,{},expanded,
                                     self.guard,deadline,self.id,min(1.5,deadline))

    def test_return_during_publication_invalidates_pair(self):
        self.active.side_effect=[(77,53508),(88,999),(None,0),(77,53508)]
        self.validate()
        self.assertIsNotNone(self.route.trainer.previous)
        self.validate()
        self.assertIsNone(self.route.trainer.previous)
        self.assertAlmostEqual(self.now,.10)
        self.assertEqual(self.guard.call_count,4)
        img=np.full((1080,1920,3),255,np.uint8)
        with patch.object(auto,'trainer_label',return_value='hud'):
            first=self.route.observe(auto.Ticket(18,5750,8156240,'LOCKED'),img)
            second=self.route.observe(auto.Ticket(19,5850,8157840,'LOCKED'),img)
        self.assertEqual(first,'CAPTURE')
        self.assertTrue(second.startswith('TRAINER_HUD '))

    def test_shared_budget(self):
        self.active.side_effect=[(88,999)]*20+[(77,53508)]+[(77,999)]*20
        self.validate()
        with self.assertRaisesRegex(ValueError,'capture foreground timeout'):
            self.validate()
        self.assertLess(self.now,1.56)

    def test_deadline_and_nonreturn(self):
        with self.assertRaisesRegex(ValueError,'session timeout'):
            self.validate(deadline=.25)
        self.assertLessEqual(self.now,.3)

    def test_short_remaining_lifetime(self):
        self.clock.side_effect=[self.t.tick+4950,self.t.tick+5000]
        with self.assertRaisesRegex(ValueError,'expired or replaced'):
            self.validate()

    def test_late_final_check(self):
        self.active.return_value=(77,53508)
        self.clock.side_effect=[self.t.tick+4999,self.t.tick+5000]
        with self.assertRaisesRegex(ValueError,'expired capture ticket'):
            self.validate()

    def test_newer_image(self):
        (self.folder/'inspect-018.ppm').touch()
        with self.assertRaisesRegex(ValueError,'not the latest'):
            self.validate()

    def test_replaced_ticket(self):
        self.file.write_bytes(b'5666\n8154640\nLOCKED\n')
        with self.assertRaisesRegex(ValueError,'expired or replaced'):
            self.validate()

    def test_lease_and_identity(self):
        self.guard.side_effect=[None,ValueError('lease lost')]
        with self.assertRaisesRegex(ValueError,'lease lost'):
            self.validate()
        self.guard.side_effect=None
        self.game.return_value=322
        with self.assertRaisesRegex(ValueError,'process or window changed'):
            self.validate()
        self.game.return_value=321
        self.window.return_value=78
        with self.assertRaisesRegex(ValueError,'process or window changed'):
            self.validate()
        self.window.return_value=77
        (self.folder/'inspect.stop').touch()
        with self.assertRaisesRegex(ValueError,'stop or competing'):
            self.validate()

    def test_ineligible_commands_do_not_wait(self):
        for cmd in ('START','TRAINER_HUD abc','TRAINER_PAUSE abc','UP 1 2 3 4','CAPTURE '):
            with self.assertRaisesRegex(ValueError,'strict'):
                self.validate(cmd)
        with self.assertRaisesRegex(ValueError,'strict'):
            self.validate(expanded=True)
        self.route.trainer.step=1
        with self.assertRaisesRegex(ValueError,'strict'):
            self.validate()
        self.route.trainer=None
        with self.assertRaisesRegex(ValueError,'strict'):
            self.validate()
        self.route=auto.Route([],HUD,{})
        self.route.step=6
        self.route.last=self.t=auto.Ticket(17,5665,8154640,'OPERATION')
        with self.assertRaisesRegex(ValueError,'strict'):
            self.validate()
        self.id=None
        self.route.last=self.t=auto.Ticket(17,5665,8154640,'LOCKED')
        with self.assertRaisesRegex(ValueError,'strict'):
            self.validate()
        self.active.assert_not_called()
        self.assertEqual(self.now,0)


class TrainerRowTest(unittest.TestCase):
    def test_dim_none_row_never_authorizes_input(self):
        rng=np.random.default_rng(6828)
        small=np.full((360,640,3),35,np.uint8)
        upper,lower=auto.LIST_BANDS
        auto.crop(small,upper)[:]=80
        auto.crop(small,lower)[:]=119
        for area in auto.LIST_TEXT:
            patch_=auto.crop(small,area)
            patch_[rng.random(patch_.shape[:2])<.30]=240
        refs={71:np.zeros_like(small),75:small.copy()}
        good=small.repeat(3,0).repeat(3,1)
        def faded(delta):
            image=good.copy()
            band=auto.crop(image,tuple(x*3 for x in lower))
            band[band==119]=80+delta
            return image
        weak=faded(27)
        self.assertEqual(auto.trainer_label(weak,refs,HUD),'unknown')
        t=auto.Trainer(refs,HUD)
        t.step=5
        def see(n,image):
            return t.observe(auto.Ticket(n,n*70,n*1500,auto.TRAINER[t.step][0]),image)
        with self.assertRaisesRegex(ValueError,'unknown'):see(27,weak)
        for n,image in enumerate((good,weak,good),28):
            self.assertEqual(see(n,image),'CAPTURE')
            if n==29:self.assertIsNone(t.previous)
        self.assertEqual(see(31,good),'TRAINER_PICK_ROW '+auto.signature(good,auto.LIST_AREAS))
        t.previous=good
        with self.assertRaisesRegex(ValueError,'unknown'):see(32,weak)
        t.step=5
        wrong=weak.copy()
        wrong[585:609,834:870]=50
        for image in (wrong,faded(-27),faded(0),faded(25)):
            with self.assertRaisesRegex(ValueError,'unknown'):see(33,image)
        for n in (34,36):
            t.previous=good
            self.assertEqual(see(n,weak),'CAPTURE')
        t.previous=good
        with self.assertRaisesRegex(ValueError,'unreadable'):see(38,weak)

    def test_native_row_boundaries(self):
        for step in range(2,12):
            pause=step in (2,3,11)
            x,y=(429,144) if pause else (834,534) if step in (5,6) else (1044,528)
            low=y+(63 if pause else 51)
            selected,other=(y,low) if step in (2,4,6,7) else (low,y)
            minimum=60 if pause else 28
            image=np.zeros((1080,1920,3),np.uint8)
            target=image[selected:selected+24,x:x+36]
            neighbor=image[other:other+24,x:x+36]
            neighbor[:]=101
            neighbor[0,0,0]=100
            target[:]=100+minimum
            self.assertEqual(auto.trainer_row(image,step),(minimum,minimum))
            target[0,0,0]-=1
            self.assertEqual(auto.trainer_row(image,step),(minimum-1,minimum))

    def test_new_pair_before_submission_only(self):
        t=auto.Trainer({},HUD)
        t.step=5
        verb='TRAINER_PICK_ROW'
        good=np.zeros((1080,1920,3),np.uint8)
        for box in auto.LIST_AREAS:
            auto.crop(good,box)[:4]=255
        good[534:558,834:870]=100
        good[585:609,834:870]=139
        weak=good.copy()
        weak[585:609,834:870]=126
        def see(n,image):
            return t.observe(auto.Ticket(n,n*70,n*1500,verb),image)
        with patch.object(auto,'trainer_label',return_value='list_none'):
            for n,image in enumerate((good,weak,good),28):
                self.assertEqual(see(n,image),'CAPTURE')
                if n==29:
                    self.assertIsNone(t.previous)
            self.assertEqual(see(31,good),verb+' '+auto.signature(good,auto.LIST_AREAS))
            with self.assertRaisesRegex(ValueError,'unexpected trainer stage'):
                see(32,good)
            t.step=5
            for n in (33,34):
                self.assertEqual(see(n,weak),'CAPTURE')
            with self.assertRaisesRegex(ValueError,'unreadable trainer menu'):
                see(35,weak)
            weak[585:609,834:870]=0
            with self.assertRaisesRegex(ValueError,'opposite trainer row'):
                see(36,weak)


class TrainerResumeTest(unittest.TestCase):
    def test_native_change_limits(self):
        x=np.zeros((1080,1920,3),np.uint8)
        for box in auto.PAUSE_AREAS:
            y=x.copy()
            part=auto.crop(y,box)
            n=box[2]*box[3]//200
            part[:,:,0]=75
            self.assertTrue(auto.stable_resume(x,y))
            part[:,:,0].flat[:n]=76
            self.assertTrue(auto.stable_resume(x,y))
            part[:,:,0].flat[n]=76
            self.assertFalse(auto.stable_resume(x,y))

    def test_resume_requires_consecutive_stable_frames(self):
        first=np.zeros((1080,1920,3),np.uint8)
        for box in auto.PAUSE_AREAS:
            auto.crop(first,box)[:4]=255
        first[207:231,429:465]=90
        second=first.copy()
        auto.crop(second,auto.PAUSE_AREAS[1])[6:12]=140
        def run(images,labels):
            t=auto.Trainer({},HUD)
            t.step=11
            commands=[]
            with patch.object(auto,'trainer_label',side_effect=labels):
                for i,image in enumerate(images,40):
                    commands.append(t.observe(auto.Ticket(i,i*70,i*1500,'TRAINER_RESUME'),image).split()[0])
            return commands
        self.assertEqual(run([first,second,second],['pause_enemy']*3),
                         ['CAPTURE']*2+['TRAINER_RESUME'])
        self.assertEqual(run([first,second,first,second,first,first],['pause_enemy']*6),
                         ['CAPTURE']*5+['TRAINER_RESUME'])
        with self.assertRaisesRegex(ValueError,'unstable resume'):
            run([first,second]*3,['pause_enemy']*6)
        unreadable=second.copy()
        unreadable[207:231,429:465]=30
        self.assertEqual(run([first,second,unreadable,second,second],['pause_enemy']*5),
                         ['CAPTURE']*4+['TRAINER_RESUME'])
        for bad in ('unknown','pause_assembly'):
            with self.assertRaisesRegex(ValueError,'expected pause_enemy'):
                run([first,second],['pause_enemy',bad])
            with self.assertRaisesRegex(ValueError,'expected pause_enemy'):
                run([first,second,second],['pause_enemy','pause_enemy',bad])

    def test_wait_for_slow_ticket_close(self):
        with tempfile.TemporaryDirectory() as tmp:
            base=Path(tmp)/'inspect-016'
            base.with_suffix('.txt').touch()
            now=[0.]
            def advance(dt):
                now[0]+=dt
            def log():
                if now[0]<.524:
                    return 'Inspection 15 ready frame=5248 stage=3\n'
                base.with_suffix('.txt').write_bytes(b'5319\n16052031\nLOCKED\n')
                return 'Inspection 16 ready frame=5319 stage=3\n'
            with patch.object(auto.time,'monotonic',lambda:now[0]),patch.object(auto.time,'sleep',advance):
                auto.await_capture(base,16,10,lambda:None,log,auto.Trainer({},HUD))
                self.assertEqual(auto.ticket(base.parent,16).frame,5319)
                self.assertLess(now[0],.55)
                with self.assertRaisesRegex(ValueError,'timed out'):
                    auto.await_capture(base,16,.65,lambda:None,lambda:'',None)
                with self.assertRaisesRegex(ValueError,'missing inspection ready'):
                    auto.await_capture(base,16,10,lambda:None,lambda:'',None)
                (base.parent/'inspect.stop').touch()
                with self.assertRaisesRegex(ValueError,'stopped'):
                    auto.await_capture(base,16,10,lambda:None,log,None)

    def test_final_resume_ticket_wait(self):
        with tempfile.TemporaryDirectory() as tmp:
            base=Path(tmp)/'inspect-041'
            base.with_suffix('.txt').touch()
            t=auto.Trainer({},HUD)
            t.step=11
            t.previous=object()
            now=[0.]
            def advance(dt):
                now[0]+=dt
            with patch.object(auto.time,'monotonic',lambda:now[0]),patch.object(auto.time,'sleep',advance):
                log=Mock(side_effect=['','Inspection 41 ready frame=9508 stage=3\n'])
                auto.await_capture(base,41,1,lambda:None,log,t)
                self.assertAlmostEqual(now[0],.005)
                with self.assertRaisesRegex(ValueError,'missing resume ready'):
                    auto.await_capture(base,41,1,lambda:None,lambda:'Inspection 40 ready frame=1',t)
                (base.parent/'inspect.stop').touch()
                with self.assertRaisesRegex(ValueError,'stopped'):
                    auto.await_capture(base,41,1,lambda:None,lambda:'Inspection 41 ready frame=1',t)


class GarageFocusTest(unittest.TestCase):
    def exercise(self,case,step=1,key=False):
        from contextlib import ExitStack
        with ExitStack() as stack:
            root=Path(stack.enter_context(tempfile.TemporaryDirectory())).resolve()
            folder=root/'ac-test-20261222-015525-53484'
            folder.mkdir()
            lock=folder/'auto-ac-test.lock'
            lock.write_bytes(b'53484')
            run=auto.Operation(folder,53484,22,77,folder.stat().st_ino,lock.stat().st_ino)
            t=auto.Ticket(3,4881,10848343,'LOCKED' if case=='locked' else auto.STAGES[step])
            (folder/'inspect-003.txt').write_bytes(f'4881\n10848343\n{t.stage}\n'.encode())
            used=t.request+'.used'
            cmd=auto.garage_command(step) if key else 'CAPTURE'
            if case!='not_used':
                (folder/used).write_bytes(cmd.encode())
            history={used:(4881,'UP' if case=='input' else cmd)}
            route=auto.Route([],HUD)
            route.step=step+int(key)
            route.last=t
            route.previous=object()
            ack=''
            if key and case!='unconfirmed':
                ack=f'Inspection accepted one step on frame 4881 stage={9 if case=="wrong_stage" else route.step//2}\n'
            log=lambda:(f'AC TEST directory created: {folder.name}\nAC TEST OPERATION route, test\n'
                        f'Inspection 3 ready frame=4881 stage={step//2}\n'+ack)
            u=Mock()
            u.IsIconic.return_value=case=='minimized'
            u.SetForegroundWindow.return_value=0
            now=[0]
            stack.enter_context(patch.object(auto,'ADDONS',root))
            stack.enter_context(patch.object(auto.ctypes,'windll',Mock(user32=u),create=True))
            stack.enter_context(patch.object(auto.time,'monotonic',lambda:now[0]))
            window=stack.enter_context(patch.object(auto,'startup_window',return_value=(11,999)))
            if case=='focused':
                window.return_value=(77,53484)
            stack.enter_context(patch.object(auto,'input_idle',return_value=case!='busy'))
            stack.enter_context(patch.object(auto,'game_window',return_value=77))
            stack.enter_context(patch.object(auto,'check_game',return_value=33 if case=='pid' else 22))
            stack.enter_context(patch.object(auto,'clock_ms',return_value=t.tick+(5000 if case=='expired' else 2100)))
            watcher=auto.GarageFocus(run)
            if case=='used_budget':
                watcher.used=True
                watcher.reset()
            guard=Mock()
            watcher.observe(route,history,log,guard,10)
            now[0]=.7
            if case in ('inspect.stop','inspect-004.ppm','other.req','ac-test.start'):
                (folder/case).touch()
            if case=='lease':
                guard.side_effect=ValueError('lost lease')
            if case in ('inspect.stop','other.req','ac-test.start','pid','lease'):
                with self.assertRaises(ValueError):
                    watcher.observe(route,history,log,guard,10)
            else:
                for _ in range(3):
                    watcher.observe(route,history,log,guard,10)
            if case=='recover':
                u.SetForegroundWindow.assert_called_once()
                self.assertEqual(u.SetForegroundWindow.call_args.args[0].value,77)
                self.assertIsNone(route.previous)
            else:
                u.SetForegroundWindow.assert_not_called()
            if case in ('recover','focused','used_budget'):
                with redirect_stdout(io.StringIO()) as output:
                    watcher.report(t)
                wait=auto.json.loads(output.getvalue())
                self.assertEqual(wait['garage_wait_after'],3)
                self.assertEqual(wait['foreground_lost'],case!='focused')
                self.assertEqual(watcher.used,case!='focused')
                self.assertEqual(watcher.checks,0)
                self.assertFalse(watcher.lost)
            self.assertFalse((folder/t.request).exists())

    def test_all_six_garage_steps(self):
        for step in range(6):
            for key in (False,True):
                with self.subTest(step=step,key=key):
                    self.exercise('recover',step,key)

    def test_select_yes_after_commit_only(self):
        for case in ('unconfirmed','wrong_stage','not_used','busy','expired','minimized',
                     'inspect.stop','inspect-004.ppm','other.req','ac-test.start','pid',
                     'lease','focused','used_budget'):
            with self.subTest(case=case):
                self.exercise(case,4,True)

    def test_one_garage_recovery_even_if_denied(self):
        self.exercise('recover')

    def test_no_recovery(self):
        for case in ('locked','not_used','input','busy','expired','minimized','inspect.stop',
                     'inspect-004.ppm','other.req','ac-test.start','pid','lease'):
            with self.subTest(case=case):
                self.exercise(case)


class StartupFocusTest(unittest.TestCase):
    initial = (15,21)

    def setUp(self):
        self.u = Mock()
        self.hwnd = 0x100001234
        self.pid = 123
        self.u.FindWindowW.return_value = self.hwnd
        def owner(hwnd,out):
            self.assertEqual(hwnd.value,self.hwnd)
            out._obj.value = self.pid
            return 99
        self.u.GetWindowThreadProcessId.side_effect = owner
        self.u.IsWindowVisible.return_value = self.u.IsWindowEnabled.return_value = True
        self.u.IsIconic.return_value = False
        self.guard = Mock()
        self.game = Mock()
        self.window = Mock(return_value=self.initial)
        self.idle = Mock(return_value=True)
        self.pending = Mock(return_value=True)
        self.now = 0

    def run_focus(self,**kwargs):
        def wait(seconds):
            self.now += seconds
        with patch.object(auto.ctypes,'windll',Mock(user32=self.u),create=True), \
             patch.object(auto,'foreground_window',self.window), patch.object(auto,'check_game',self.game), \
             patch.object(auto,'input_idle',self.idle), \
             patch.object(auto.time,'sleep',wait),patch.object(auto.time,'monotonic',lambda:self.now):
            return auto.startup_focus(123,0,self.guard,self.pending,**kwargs)

    def test_late_loss_until_first_capture(self):
        self.window.side_effect = lambda:(self.hwnd,123) if self.now<55 else self.initial
        self.pending.side_effect = lambda:self.now<63
        self.assertEqual(self.run_focus(end=135)['focus_requests'],1)
        self.u.SetForegroundWindow.assert_called_once()
        self.assertLess(self.now,64)

    def test_no_extra_request_after_camera(self):
        self.pending.side_effect=lambda:self.now<70
        self.assertEqual(self.run_focus(end=135)['focus_requests'],1)
        self.u.SetForegroundWindow.assert_called_once()

    def test_delayed_ready_and_capture_during_wait(self):
        self.pending.side_effect=lambda:self.now<51.5
        self.assertEqual(self.run_focus(end=135,allowed=lambda:self.now>=51)['focus_requests'],0)
        self.u.SetForegroundWindow.assert_not_called()

    def test_single_request(self):
        # The game was active at startup, but lost focus after two confirmations.
        self.window.side_effect = lambda:(self.hwnd,123) if self.now<34 else self.initial
        requested = []
        self.u.SetForegroundWindow.side_effect = lambda _:requested.append(self.now)
        report = self.run_focus()
        self.assertEqual(report['focus_requests'],1)
        self.assertEqual(report['title_active'],48)
        self.assertEqual(requested,[34.6])
        self.assertEqual(self.u.SetForegroundWindow.call_count,1)
        self.assertEqual(self.u.SetForegroundWindow.call_args.args[0].value,self.hwnd)
        self.game.assert_called_once_with(123)

    def test_no_retry(self):
        self.u.SetForegroundWindow.return_value = 0
        self.assertEqual(self.run_focus()['focus_requests'],1)
        self.u.SetForegroundWindow.assert_called_once()

    def test_natural_activation(self):
        self.window.side_effect = lambda:(self.hwnd,123) if self.now>=22.4 else self.initial
        report = self.run_focus()
        self.assertEqual(report['title_active'],report['title_checks']-1)
        self.u.SetForegroundWindow.assert_not_called()

    def test_user_active_during_wait(self):
        self.idle.side_effect = lambda:self.now<22.4
        self.assertEqual(self.run_focus()['focus_requests'],0)
        self.u.SetForegroundWindow.assert_not_called()

    def test_no_stable_foreground(self):
        self.window.side_effect = lambda:(self.window.call_count,99)
        self.assertEqual(self.run_focus()['focus_requests'],0)
        self.u.SetForegroundWindow.assert_not_called()

    def test_deadline(self):
        self.now = 44.5
        self.assertEqual(self.run_focus()['focus_requests'],0)
        self.u.SetForegroundWindow.assert_not_called()

    def test_camera_arrival(self):
        self.pending.side_effect = [True,False,False]
        self.assertEqual(self.run_focus()['focus_requests'],0)
        self.u.SetForegroundWindow.assert_not_called()

    def test_input_idle(self):
        k = Mock()
        def last_input(out):
            out._obj.dwTime = 0xfffffffe
            return True
        with patch.object(auto.ctypes,'windll',Mock(user32=self.u,kernel32=k),create=True):
            self.u.GetLastInputInfo.return_value = False
            self.assertFalse(auto.input_idle())
            self.u.GetLastInputInfo.side_effect = last_input
            for tick,expected in ((4997,False),(4998,True),(-4,False)):
                k.GetTickCount.return_value = tick
                self.assertEqual(auto.input_idle(),expected)

    def test_title_pending(self):
        with tempfile.TemporaryDirectory() as tmp,patch.object(auto,'ADDONS',Path(tmp)/'addons'):
            folder = auto.ADDONS/'ac-test-20000101-000001-123'
            folder.mkdir(parents=True)
            boot = Path(tmp)/'boot.log'
            log = auto.ADDONS/'AC6VR.log'
            log.write_text('AC TEST directory created: '+folder.name+'\nAC TEST OPERATION route, test\n')
            self.assertFalse(auto.focus_allowed(folder,123))
            ready = b'Garage keyboard simulation ready'
            boot.write_bytes(ready+b'\ngarage test confirms stopped on camera after 4')
            self.assertFalse(auto.focus_allowed(folder,123))
            with log.open('a') as fp:
                fp.write('Core garage camera detected, no further input\n')
            self.assertTrue(auto.focus_allowed(folder,123))
            boot.write_bytes(ready)
            self.assertTrue(auto.focus_allowed(folder,123))
            (folder/'inspect-001.ppm').touch()
            self.assertFalse(auto.focus_allowed(folder,123))
            (folder/'inspect-001.ppm').unlink()
            (folder/'inspect-001.txt').touch()
            self.assertFalse(auto.focus_allowed(folder,123))

    def test_no_visible_target(self):
        self.u.IsIconic.return_value = True
        self.assertEqual(self.run_focus()['focus_requests'],0)
        self.u.SetForegroundWindow.assert_not_called()

    def test_target_gone(self):
        self.u.FindWindowW.side_effect = lambda *_:self.hwnd if self.now<22.5 else None
        self.assertEqual(self.run_focus()['focus_requests'],0)
        self.u.SetForegroundWindow.assert_not_called()

    def test_pid_mismatch(self):
        self.pid = 99
        with self.assertRaisesRegex(ValueError,'PID mismatch'):
            self.run_focus()
        self.u.SetForegroundWindow.assert_not_called()

    def test_guard_and_process(self):
        for gate in (self.guard,self.game):
            self.now = 22
            gate.side_effect = [None,ValueError('lost')] if gate is self.guard else ValueError('lost')
            with self.assertRaisesRegex(ValueError,'lost'):
                self.run_focus()
            gate.side_effect = None
            self.u.SetForegroundWindow.assert_not_called()


@unittest.skipUnless(sys.platform=='win32','Windows launcher')
class OnceTest(unittest.TestCase):
    def exercise(self,failure=''):
        from types import SimpleNamespace
        from contextlib import ExitStack
        with tempfile.TemporaryDirectory() as tmp, ExitStack() as patches:
            root = Path(tmp).resolve()
            addons = root/'offline/addons'
            addons.mkdir(parents=True)
            build = root/'build/Release'
            build.mkdir(parents=True)
            for f in (root/'AC6VR.exe',addons/'AC6VR.addon64',root/'offline/AC6VRBoot.dll'):
                (build/f.name).write_bytes(b'AC_TEST_SELECT_YES AC TEST OPERATION combat window')
                f.write_bytes((build/f.name).read_bytes())
            if failure=='deployment':
                (root/'AC6VR.exe').write_bytes(b'wrong')
            profile = root/'123'
            profile.mkdir()
            (profile/'AC60000.ac6vr').write_bytes(b'x'*1024)
            (profile/'AC60000.ac6vr.bak').write_bytes(b'b'*1024)
            normal = profile/'AC60000.sl2'
            normal.write_bytes(b'unchanged')
            helper = root/'desktop_turn.py'
            helper.touch()
            config = root/'GraphicsConfig.xml'
            cfg = ('<ScreenMode>WINDOW</ScreenMode>'
                   '<Resolution-WindowScreenWidth>1920</Resolution-WindowScreenWidth>'
                   '<Resolution-WindowScreenHeight>1080</Resolution-WindowScreenHeight>')
            config.write_text(cfg,encoding='utf-16-le')
            folder = addons/'ac-test-20000101-000001-123'
            commands = []
            now = [0]
            app = SimpleNamespace(returncode=None)
            app.poll = lambda:app.returncode
            def run(argv,**kwargs):
                if argv[0]=='powershell.exe':
                    return SimpleNamespace(returncode=int(failure=='active'))
                self.assertEqual(argv[3],helper)
                self.assertEqual(argv[4],'claude')
                commands.append(argv[-1])
                busy = failure=='busy' or (failure=='renew' and commands.count('take')>1)
                return SimpleNamespace(returncode=0,stdout='BUSY' if busy else 'READY: claude (120s)')
            def launch(argv,**kwargs):
                self.assertEqual(argv,[root/'AC6VR.exe','--ac-test-operation'])
                commands.append('launch')
                folder.mkdir()
                (addons/'AC6VR.log').write_text('AC TEST directory created: '+folder.name+
                                               '\nAC TEST OPERATION route, test\n')
                if failure=='window':
                    config.write_text(cfg.replace('1920','640'),encoding='utf-16-le')
                return app
            def sleep(_):
                now[0] += 1
                if (folder/'inspect.stop').exists() and failure!='timeout':
                    config.write_text(cfg,encoding='utf-16-le')
                    app.returncode=0
            def backup(path):
                self.assertEqual(path,config)
                commands.append('backup')
                if failure=='backup':
                    raise ValueError('backup failed')
                return 'generation-1'
            def record(p,refs,pid,arrival,guard,trainer=None,launched=None,identity=None):
                self.assertEqual((p,pid),(folder,123))
                self.assertEqual((identity.folder,identity.pid,identity.hwnd),(folder,123,77))
                self.assertEqual(launched,0)
                now[0] += 51
                guard()
                commands.append('record')
                if failure in ('record','timeout'):
                    raise ValueError('mock failure')
                if failure in ('exit_pending','still_recording'):
                    if failure=='exit_pending':
                        with (addons/'AC6VR.log').open('a') as stream:
                            stream.write('AC TEST OPERATION recording stopped, camera=1\n'
                                         'Inspection closed after 45 images\n')
                    return dict(result='accepted',image=17)
                app.returncode=0
                if failure=='restore':
                    normal.write_bytes(b'changed')
                if failure=='truncated':
                    (profile/'AC60000.ac6vr').write_bytes(b'bad')
                if not failure:
                    (profile/'AC60000.ac6vr').write_bytes(b'y'*1024)
                with (addons/'AC6VR.log').open('a') as stream:
                    stream.write('AC TEST OPERATION recording stopped, camera=1\nInspection closed\n')
                return dict(result='accepted',image=17)
            patches.enter_context(patch.dict(auto.os.environ,{'AC6VR_DESKTOP_SIDE':'claude'}))
            for target,key,value in ((auto,'ROOT',root),(auto,'ADDONS',addons),
                    (auto.subprocess,'run',run),(auto.subprocess,'Popen',launch),
                    (auto.time,'monotonic',lambda:now[0]),(auto.time,'sleep',sleep),
                    (auto,'foreground_window',lambda:(77,int(failure!='desktop'))),
                    (auto,'backup_generation',backup),(auto,'game_window',lambda pid:77),
                    (auto,'stop_launched_game',Mock()),
                    (auto.time,'time_ns',lambda:100000),
                    (auto,'check_game',lambda pid:1 if failure=='old' else auto.FILETIME_EPOCH+2000),
                    (auto,'live',record)):
                patches.enter_context(patch.object(target,key,value))
            if failure:
                with self.assertRaises(ValueError):
                    auto.live_once([],HUD,helper,config)
                if failure in ('exit_pending','still_recording'):
                    frozen=auto.diagnose(folder)
                    self.assertEqual(frozen['failure']['reason'],
                        'launcher exit timeout after recording closed' if failure=='exit_pending'
                        else 'recording timeout')
                    self.assertTrue(frozen['checks']['launcher_exited'])
                    self.assertTrue(frozen['checks']['settings_and_ordinary_saves_verified'])
                if failure in ('record','timeout'):
                    import json
                    error=json.loads((folder/'auto-ac-test-error.json').read_text())
                    self.assertEqual((error['pid'],error['reason'],error['latest_image'],error['requests_used']),
                                     (123,'mock failure',0,0))
            else:
                self.assertEqual(auto.live_once([],HUD,helper,config)['result'],'finished')
                self.assertFalse((folder/'auto-ac-test-error.json').exists())
                frozen=auto.diagnose(folder)
                self.assertTrue(frozen['recorded'] and frozen['closed'])
                self.assertEqual(frozen['checks']['dedicated_changed'],['AC60000.ac6vr'])
                self.assertTrue(frozen['checks']['settings_and_ordinary_saves_verified'])
            if failure in ('record','restore','truncated'):
                frozen=auto.diagnose(folder)
                checks=frozen['checks']
                self.assertEqual(checks['settings_and_ordinary_saves_verified'],failure!='restore')
                self.assertEqual(checks['dedicated_files_verified'],failure!='truncated')
                if failure=='record':
                    self.assertEqual(frozen['failure']['reason'],'mock failure')
            if failure=='timeout':
                self.assertFalse((folder/'auto-ac-test-summary.json').exists())
            return commands,(folder/'inspect.stop').exists()

    def test_start_once_and_release(self):
        self.assertEqual(self.exercise(),(['backup','take','launch','take','record','release'],False))

    def test_exit_pending_is_still_a_failure_and_cleanup_is_retained(self):
        for error in ('exit_pending','still_recording'):
            with self.subTest(error=error):
                history,stopped=self.exercise(error)
                self.assertEqual(history.count('launch'),1)
                self.assertEqual(history[-1],'release')
                self.assertTrue(stopped)

    def test_preexisting_pid(self):
        history,stopped = self.exercise('old')
        self.assertNotIn('record',history)
        self.assertFalse(stopped)

    def test_stop_and_restore(self):
        for error in ('window','record','renew','timeout','restore','truncated'):
            with self.subTest(error=error):
                history,stopped = self.exercise(error)
                self.assertEqual(history.count('launch'),1)
                self.assertEqual(history[-1],'release')
                self.assertEqual(stopped,error not in ('restore','truncated'))
                if error=='renew':
                    self.assertNotIn('record',history)

    def test_refuse_before_launch(self):
        for error in ('desktop','busy','active','deployment','backup'):
            with self.subTest(error=error):
                history,stopped = self.exercise(error)
                self.assertNotIn('launch',history)
                self.assertFalse(stopped)


class BackupTest(unittest.TestCase):
    def test_sibling_integration_with_synthetic_saves_only(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            tools = root/'AC6VRMOD'/'tools'
            tools.mkdir(parents=True)
            config = root/'ArmoredCore6'/'GraphicsConfig.xml'
            profile = config.parent/'123'
            profile.mkdir(parents=True)
            config.write_bytes(b'test')
            for suffix in ('ac6vr','ac6vr.bak','sl2','sl2.bak'):
                (profile/('AC60000.'+suffix)).write_bytes(b'x'*2048)
            source = Path(auto.__file__).resolve().with_name('ac6_save_backup.py')
            (tools/source.name).write_bytes(source.read_bytes())
            with patch.object(auto,'__file__',str(tools/'auto_ac_test.py')), \
                 patch.dict(auto.os.environ,APPDATA=str(root)), \
                 patch.object(auto.subprocess,'run',return_value=Mock(returncode=0)):
                name=auto.backup_generation(config)
                self.assertRegex(name,r'^\d{8}-\d{6}-\d{6}$')
                self.assertTrue((root/'AC6VR_SaveBackups'/'123'/name/'manifest.json').is_file())
                (profile/'AC60000.sl2').unlink()
                with self.assertRaisesRegex(ValueError,'save backup failed'):
                    auto.backup_generation(config)

    def test_explicit_sibling_and_private_errors(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            sibling = root/'ac6_save_backup.py'
            config = root/'GraphicsConfig.xml'
            (root/'20261222-005100-000001').mkdir()
            sibling.write_text("def backup_before_launch(config):\n"
                               "    if config.name!='GraphicsConfig.xml': raise ValueError('secret')\n"
                               "    return config.parent/'20261222-005100-000001'\n")
            with patch.object(auto,'__file__',str(root/'auto_ac_test.py')):
                self.assertEqual(auto.backup_generation(config),'20261222-005100-000001')
                with self.assertRaisesRegex(ValueError,'^save backup failed: ValueError$'):
                    auto.backup_generation(root/'other')
                sibling.unlink()
                with self.assertRaisesRegex(ValueError,'save backup failed'):
                    auto.backup_generation(config)


class RecoveryTest(unittest.TestCase):
    """All Win32 API calls go to fakes, including the final process handle."""
    def setUp(self):
        from contextlib import ExitStack
        from types import SimpleNamespace
        stack = ExitStack()
        self.addCleanup(stack.close)
        root = Path(stack.enter_context(tempfile.TemporaryDirectory())).resolve()
        addons = root/'offline'/'addons'
        folder = addons/'ac-test-20000101-000001-123'
        folder.mkdir(parents=True)
        self.log = addons/'AC6VR.log'
        self.base = 'AC TEST directory created: '+folder.name+'\nAC TEST OPERATION route, test\n'
        self.log.write_text(self.base)
        self.k,self.u = Mock(),Mock()
        self.app = SimpleNamespace(poll=lambda:0 if self.now>=self.exit_at else None)
        self.now,self.exit_at = 0,41
        self.turn = SimpleNamespace(failed=False,acquired=0,guard=Mock())
        self.pid,self.born,self.hwnd = 123,123456,0x100001234
        self.executable=root.parent/'Game'/'armoredcore6.exe'
        self.k.OpenProcess.return_value=0x1000012345
        self.k.WaitForSingleObject.side_effect=[258,0]
        self.k.TerminateProcess.return_value=True
        def path(h,flags,p,size):
            p.value=str(self.executable)
            return 1
        def times(h,created,*unused):
            created._obj.value=self.born
            return 1
        self.k.QueryFullProcessImageNameW.side_effect=path
        self.k.GetProcessTimes.side_effect=times
        def owner(h,p):
            p._obj.value=self.pid
            return 1
        self.u.GetWindowThreadProcessId.side_effect=owner
        self.u.FindWindowW.return_value=self.hwnd
        self.u.IsIconic.side_effect=lambda h:self.u.ShowWindowAsync.call_count==0
        self.u.IsWindowVisible.return_value=self.u.IsWindowEnabled.return_value=True
        self.u.ShowWindowAsync.return_value=self.u.PostMessageW.return_value=1
        def sleep(t):
            self.now+=t
        stack.enter_context(patch.object(auto.ctypes,'windll',Mock(user32=self.u,kernel32=self.k),create=True))
        stack.enter_context(patch.object(auto,'ROOT',root))
        stack.enter_context(patch.object(auto,'ADDONS',addons))
        stack.enter_context(patch.object(auto.time,'monotonic',lambda:self.now))
        stack.enter_context(patch.object(auto.time,'sleep',sleep))
        self.output=stack.enter_context(redirect_stdout(io.StringIO()))
        self.run_id=auto.new_operation(set(),123455)
        self.log.write_text(self.base+'Inspection closed after 0 images\n')

    def wait(self):
        auto.wait_for_launcher(self.run_id,self.app,self.turn)
        self.u.SetForegroundWindow.assert_not_called()
        self.u.FindWindowW.assert_called_with(auto.GAME_CLASS,None)
        self.assertTrue((self.run_id.folder/'inspect.stop').is_file())
        self.assertLessEqual(self.now,50)

    def none(self):
        self.u.ShowWindowAsync.assert_not_called()
        self.u.PostMessageW.assert_not_called()
        self.k.TerminateProcess.assert_not_called()

    def test_normal_exit(self):
        self.exit_at=2
        self.wait()
        self.none()

    def test_archive_matches_owner_and_time_and_never_overwrites(self):
        folder=self.run_id.folder
        self.log.write_text('[  45] | INFO | '+self.base+'Inspection closed after 43 images\n')
        boot=self.log.parent.parent/'boot.log'
        boot.write_text('[  45] | INFO | Garage keyboard simulation ready\n')
        other=self.log.parent.parent/'ReShade.log'
        other.write_text("[  54] | INFO | Initializing crosire's ReShade\n")
        self.assertEqual(auto.archive_logs(self.run_id),['AC6VR.log','boot.log'])
        self.assertEqual((folder/'boot.log').read_bytes(),boot.read_bytes())
        self.assertFalse((folder/'ReShade.log').exists())
        with self.assertRaises(FileExistsError):
            auto.archive_logs(self.run_id)
        self.log.write_text('stale')
        with self.assertRaises(ValueError):
            auto.archive_logs(self.run_id)
        self.assertTrue(auto.diagnose(folder)['closed'])

    def test_failure_can_be_identified_without_images(self):
        folder=self.run_id.folder
        (folder/'inspect-001.txt').touch()
        image=folder/'inspect-001.ppm'
        image.write_bytes(auto.HEADER+b'\0'*(1920*1080*3))
        auto.record_route_failure(self.run_id,ValueError('expected design, got None'))
        auto.archive_logs(self.run_id)
        image.unlink()
        failure=auto.diagnose(folder)['failure']
        self.assertTrue(failure['all_black'])
        self.assertEqual(failure['bright_menu_pixels'],0)

    def test_auxiliary_logs_require_freshness(self):
        import os
        folder=self.run_id.folder
        self.log.write_text('[  45] | INFO | '+self.base)
        boot=self.log.parent.parent/'boot.log'
        boot.write_text('[  45] | INFO | Garage keyboard simulation ready\n')
        os.utime(boot,(100,100))
        other=self.log.parent.parent/'ReShade.log'
        other.write_text("[  45] | INFO | Initializing crosire's ReShade\n")
        from dataclasses import replace
        session=replace(self.run_id,born=auto.FILETIME_EPOCH+200*10000000)
        self.assertEqual(auto.archive_logs(session),['AC6VR.log','ReShade.log'])

    def test_replay_archived_strafe_without_live_access(self):
        folder=self.run_id.folder
        (folder/'AC6VR.log').write_text(self.base+
            'AC TEST recording accepted on image 46 frame 9388\n'
            'AC TEST strafe trial elapsed=0 consumed=0 pads=0 eligible=1 valid=0 spawn=0\n'
            'AC TEST strafe trial elapsed=2531 consumed=-1 pads=0 eligible=1 valid=0 spawn=1\n'
            'AC TEST display: saved, passes=61 camera=60 hud=1\n'
            'AC TEST OPERATION recording stopped, camera=1 steam=923\nInspection closed after 46 images\n')
        out=io.StringIO()
        with patch.object(sys,'argv',['auto','--diagnose',str(folder)]),\
             patch.object(auto,'reference',side_effect=AssertionError),\
             patch.object(auto,'live_once',side_effect=AssertionError),redirect_stdout(out):
            self.assertEqual(auto.main(),0)
        report=json.loads(out.getvalue())
        self.assertEqual(report['strafe']['stop_context'],'display not ready')
        self.assertTrue(report['accepted'] and report['recorded'])
        (folder/'auto-ac-test-error.json').write_text('{"pid":999}')
        with self.assertRaisesRegex(ValueError,'mismatched'):
            auto.diagnose(folder)

    def test_timeout_markers_require_session_and_order(self):
        stop='AC TEST OPERATION recording stopped, camera=1\n'
        closed='Inspection closed after 45 images\n'
        for body in (self.base+stop,self.base+closed,self.base+closed+stop,
                     self.base.replace('123','321')+stop+closed,
                     self.base+stop.replace('=1','=10')+closed):
            self.log.write_text(body)
            self.assertEqual(auto.recording_timeout_reason(self.run_id),'recording timeout')
        self.log.write_text(self.base+stop+closed)
        self.assertEqual(auto.recording_timeout_reason(self.run_id),'launcher exit timeout after recording closed')
        auto.record_route_failure(self.run_id,ValueError('recording timeout'))
        auto.archive_logs(self.run_id)
        report=auto.diagnose(self.run_id.folder)
        self.assertEqual(report['failure']['reason'],'recording timeout')
        self.assertIn('launcher',report['timeout_context'])

    def test_first_strafe_denial_requires_matching_boot_owner(self):
        folder=self.run_id.folder
        (folder/'AC6VR.log').write_text('[ 45] | INFO | '+self.base+
            'AC TEST strafe trial elapsed=0 consumed=-1 pads=0 eligible=1 valid=0 spawn=0\n')
        ready='[ 45] | INFO | Garage keyboard simulation ready\n'
        deny='[ 45] | INFO | Garage strafe denied reason=key-active\n'
        for data in (ready,deny,ready+deny.replace('45','54'),ready+deny+deny,deny+ready):
            (folder/'boot.log').write_text(data)
            report=auto.diagnose(folder)['strafe']
            self.assertNotIn('boot_reason',report)
            self.assertEqual(report['prior_mask'],0)
            self.assertEqual(report['stop_context'],'boot or input guard before movement')
        (folder/'boot.log').write_text(ready+deny)
        self.assertEqual(auto.diagnose(folder)['strafe']['boot_reason'],'key-active')

    def test_failure_log_is_exclusive_and_redacted(self):
        folder=self.run_id.folder
        path=folder/'auto-ac-test-error.json'
        (folder/'inspect-016.txt').touch()
        (folder/'inspect-015-16050218.req.used').touch()
        auto.record_route_failure(self.run_id,PermissionError('private'))
        saved=path.read_text()
        self.assertIn('"latest_image": 16',saved)
        self.assertIn('"requests_used": 1',saved)
        self.assertIn('PermissionError',saved)
        self.assertNotIn('private',saved)
        auto.record_route_failure(self.run_id,ValueError('second'))
        self.assertEqual(path.read_text(),saved)

    def test_minimized_recovery(self):
        self.exit_at=7
        self.wait()
        self.u.ShowWindowAsync.assert_called_once()
        hwnd,mode=self.u.ShowWindowAsync.call_args.args
        self.assertEqual((hwnd.value,mode),(self.hwnd,4))
        self.u.PostMessageW.assert_called_once()
        hwnd,msg,w,l=self.u.PostMessageW.call_args.args
        self.assertEqual((hwnd.value,msg,w,l),(self.hwnd,0x10,0,0))
        self.k.TerminateProcess.assert_not_called()

    def test_hung_after_close(self):
        self.wait()
        self.u.ShowWindowAsync.assert_called_once()
        self.u.PostMessageW.assert_called_once()
        self.k.TerminateProcess.assert_called_once()
        h=self.k.TerminateProcess.call_args.args[0]
        self.assertEqual(h.value,self.k.OpenProcess.return_value)
        self.assertIs(self.k.QueryFullProcessImageNameW.call_args.args[0],h)
        self.assertIs(self.k.GetProcessTimes.call_args.args[0],h)
        self.assertIs(self.k.WaitForSingleObject.call_args.args[0],h)
        self.assertIs(self.k.CloseHandle.call_args.args[0],h)
        self.assertIn('dedicated_game_exit_confirmed',self.output.getvalue())

    def test_no_close_log_never_restores_window(self):
        self.log.write_text(self.base)
        self.exit_at=25
        self.wait()
        self.none()

    def test_unresponsive_no_window_actions(self):
        self.log.write_text(self.base)
        self.wait()
        self.u.ShowWindowAsync.assert_not_called()
        self.u.PostMessageW.assert_not_called()
        self.k.TerminateProcess.assert_called_once()

    def test_late_close_ack_gets_recovery_grace(self):
        self.log.write_text(self.base)
        def guard():
            if self.now==30:
                self.log.write_text(self.base+'Inspection closed after 0 images\n')
        self.turn.guard.side_effect=guard
        self.exit_at=34
        self.wait()
        self.u.ShowWindowAsync.assert_called_once()
        self.u.PostMessageW.assert_called_once()
        self.k.TerminateProcess.assert_not_called()

    def test_lost_turn_after_nonactivating_show(self):
        def guard():
            if self.u.ShowWindowAsync.called:
                self.turn.failed=True
                raise ValueError('lost')
        self.turn.guard.side_effect=guard
        self.wait()
        self.u.ShowWindowAsync.assert_called_once()
        self.u.PostMessageW.assert_not_called()
        self.k.TerminateProcess.assert_not_called()

    def test_failed_show_is_not_repeated(self):
        self.u.ShowWindowAsync.return_value=0
        self.wait()
        self.u.ShowWindowAsync.assert_called_once()
        self.u.PostMessageW.assert_not_called()
        self.k.TerminateProcess.assert_called_once()

    def test_replaced_window_after_show(self):
        def swap(*args):
            self.u.FindWindowW.return_value=self.hwnd+1
            return True
        self.u.ShowWindowAsync.side_effect=swap
        self.wait()
        self.u.ShowWindowAsync.assert_called_once()
        self.u.PostMessageW.assert_not_called()
        self.k.TerminateProcess.assert_not_called()

    def test_preexisting_stop(self):
        (self.run_id.folder/'inspect.stop').touch()
        self.wait()
        self.none()

    def test_lease_loss(self):
        def renew():
            if self.now>=3.5:
                self.turn.failed=True
                raise ValueError('expired')
        self.turn.guard.side_effect=renew
        self.wait()
        self.none()

    def test_changed_log(self):
        self.log.write_text(self.base.replace('123','124')+'Inspection closed after 0 images\n')
        self.wait()
        self.none()

    def test_wrong_pid(self):
        self.pid=124
        self.wait()
        self.none()

    def test_transient_minimize(self):
        self.u.IsIconic.side_effect=lambda h:self.now<3.75
        self.exit_at=10
        self.wait()
        self.none()

    def test_deferred_pid_reuse(self):
        self.turn.guard.side_effect=lambda:setattr(self,'born',123457) if self.now>=28 else None
        self.wait()
        self.k.TerminateProcess.assert_not_called()

    def test_path_changed_on_final_open(self):
        def opened(mask,*args):
            if mask&1:
                self.executable=Path('different.exe')
            return 123
        self.k.OpenProcess.side_effect=opened
        self.wait()
        self.k.TerminateProcess.assert_not_called()

    def test_session_changed_on_final_open(self):
        def opened(mask,*args):
            if mask&1:
                (self.run_id.folder/'auto-ac-test.lock').write_text('321')
            return 123
        self.k.OpenProcess.side_effect=opened
        self.wait()
        self.k.TerminateProcess.assert_not_called()

    def test_already_exited(self):
        self.k.WaitForSingleObject.side_effect=[0]
        self.wait()
        self.k.TerminateProcess.assert_not_called()

    def test_termination_denied(self):
        self.k.TerminateProcess.return_value=0
        self.wait()
        self.k.TerminateProcess.assert_called_once()
        self.assertNotIn('dedicated_game_exit_confirmed',self.output.getvalue())

    def test_exit_timeout(self):
        self.exit_at=60
        self.k.WaitForSingleObject.side_effect=[258,258]
        with self.assertRaisesRegex(ValueError,'launcher still running'):
            self.wait()
        self.k.TerminateProcess.assert_called_once()
        self.assertNotIn('dedicated_game_exit_confirmed',self.output.getvalue())


class DesktopSideTest(unittest.TestCase):
    def test_side_selection(self):
        for env,side in (({},'claude'),({'CLAUDE_CODE_SESSION_ID':'s'},'claude'),
                         ({'CODEX_THREAD_ID':'t'},'codex'),
                         ({'CODEX_THREAD_ID':'t','CLAUDE_CODE_SESSION_ID':'s'},'claude'),
                         ({'CODEX_THREAD_ID':'t','AC6VR_DESKTOP_SIDE':'claude'},'claude'),
                         ({'AC6VR_DESKTOP_SIDE':'codex'},'codex')):
            with self.subTest(env=env):
                self.assertEqual(auto.desktop_side(env),side)
        for bad in ('','Claude','gpt'):
            with self.subTest(bad=bad),self.assertRaisesRegex(ValueError,'AC6VR_DESKTOP_SIDE'):
                auto.desktop_side({'AC6VR_DESKTOP_SIDE':bad})

    def test_other_side_ready_is_refused(self):
        from types import SimpleNamespace
        outputs={'take':'READY: codex (120s)','release':'Released manual lease: claude'}
        def run(argv,**kwargs):
            self.assertEqual(argv[4:],['claude',argv[-1]])
            return SimpleNamespace(returncode=0,stdout=outputs[argv[-1]])
        turn=auto.DesktopTurn('desktop_turn.py','claude')
        with patch.object(auto.subprocess,'run',run):
            with self.assertRaisesRegex(ValueError,'desktop turn unavailable: take'):
                turn.guard()
            self.assertTrue(turn.failed)
            outputs['take']='READY: claude (120s)'
            turn.failed=False
            turn.guard()
            self.assertIsNotNone(turn.acquired)
            turn.release()
            self.assertIsNone(turn.acquired)


if __name__=='__main__':
    unittest.main()
