"""tools/hmd_session.py from start to finish against a fake game. No AC6, no headset, no lock file."""
from pathlib import Path
import contextlib
import io
import json
import math
import os
import re
import signal
import subprocess
import sys
import tempfile
import time
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import hmd_session as h

COLUMNS=('ms frame stage armed sent flat pairs frames slowest_ms display_time cinema '
    'head_x head_y head_z head_qx head_qy head_qz head_qw seat_qx seat_qy seat_qz seat_qw '
    'eye_x eye_y eye_z eye_fx eye_fy eye_fz eye_ux eye_uy eye_uz '
    'cam_x cam_y cam_z cam_fx cam_fy cam_fz cam_ux cam_uy cam_uz cam_fov '
    'body core_exterior near_fade pad lx ly rx ry lt rt buttons').split()

# The launcher and the game in one: writes what the add-on writes, then ends (or stays).
FAKE='''
import os,sys,time
from pathlib import Path
root,columns,mode=Path(sys.argv[1]),sys.argv[2].split(),sys.argv[3]
if mode=="nolaunch": sys.exit(1)
addons=root/"offline/addons"
(root/"game.pid").write_text(str(os.getpid()))
(root/"env.txt").write_text("\\n".join(k for k in os.environ if k.startswith("AC6VR_")))
for n in ("seat","decks"): (root/(n+".txt")).write_text((addons/("AC6VR.%s.ini"%n)).read_text() if (addons/("AC6VR.%s.ini"%n)).exists() else "no")
m=addons/"AC6VR.mission.txt"
(root/"missions.txt").write_bytes(m.read_bytes() if m.exists() else b"none")
(addons/"AC6VR.log").write_text("12:00:00:000 [1] | INFO  | Core exterior: idle -> hidden\\n12:00:01:000 [1] | WARN  | thing\\n",encoding="utf-8")
if mode!="norecord":
    d=addons/("hmd-20270101-120000-%d"%os.getpid()); d.mkdir()
    images=["ms\\tfile\\tdisplay_time"]; rows=["ms\\t"+"\\t".join(columns[1:])]
    for i in range(120):
        ms=1000000+i*100
        v=dict.fromkeys(columns,"0")
        v.update(ms=str(ms),stage="2" if i<40 else "4",flat="1" if i<40 else "0",armed="1",frames="9",
                 slowest_ms="120" if i==77 else "11.2",head_qw="1",seat_qw="1",body="torso",
                 core_exterior="held" if i>=40 else "idle",near_fade="held",pad="0")
        if i>=80: v.update(head_qy="-0.5",head_qw="0.8660254")
        rows.append("\\t".join(v[c] for c in columns))
        if i%20==0:
            names=["menu-%04d.jpg"%i] if i<40 else ["eye-%04d-L.jpg"%i,"eye-%04d-R.jpg"%i]
            for n in names:
                (d/n).write_bytes(b"jpg"); images.append("%d\\t%s\\t5"%(ms,n))
    images.append("1099999\\tlost.jpg\\t5")
    (d/"images.tsv").write_text("\\n".join(images)+"\\n")
    (d/"session.tsv").write_text("\\n".join(rows)+"\\n1012")   # the last line cut off
    (d/"eyes.tsv").write_text("ms\\teye\\tleft\\tright\\tup\\tdown\\n5\\tL\\t-0.959\\t0.735\\t0.769\\t-0.925\\n5\\tR\\t-0.742\\t0.95\\t0.759\\t-0.933\\n")
time.sleep(float(sys.argv[4]))
if mode=="stays":                       # the window is gone, the process is not
    (root/"gone").write_text("x")
    time.sleep(60)
while (root/"game.pid").exists():
    try: (root/"game.pid").unlink()
    except OSError: time.sleep(.002)
'''


class Fake(h.World):
    seconds=.03

    def __init__(self,root,mode='play',length=1.0):
        self.mod=root
        super().__init__()
        self.addons.mkdir(parents=True)
        for name in h.INSTALLED: (root/name).write_text(name)
        h.approve(self,'41x')
        (root/'fake.py').write_text(FAKE,encoding='utf-8')
        self.launcher=[sys.executable,'-I','-B',str(root/'fake.py'),str(root),' '.join(COLUMNS),mode,str(length)]
        self.calls=[]
        self.paused=self.locked=False
        self.busy=2            # tries until a background run has ended
        self.answer=''
        self.turn='READY: claude'
        self.guards=0
        self.waiting=[]
        self.steam=True
        self.stuck=False
        self.verify=0,'{}'
        self.saving=0          # how often a save was still being written
        self.ended=[]

    def pids(self,name):
        if name=='vrserver.exe': return [1] if self.steam else []
        try: return [int((self.mod/'game.pid').read_text())] if name==h.GAME else []
        except (OSError,ValueError): return []

    def windows(self,pid): return 0 if (self.mod/'gone').exists() else 1
    def dump(self,pid,path): path.write_text(str(pid)); return ''
    def quiet(self):
        self.saving-=1
        return 100 if self.saving<0 else 5
    def end(self,pid):
        assert pid in self.pids(h.GAME) and self.saving<0
        self.ended.append(pid)
        os.kill(pid,signal.SIGTERM)     # on Windows this ends the process at once
        (self.mod/'game.pid').unlink()

    def lock(self,*args):
        self.calls.append('lock '+args[0])
        if args[0]=='take':
            assert '--user' in args
            self.waiting.append((self.mod/'build/tmp/LIVE_QUEUE/user-waits.txt').exists())
            if self.busy: self.busy-=1; return 2,'BUSY'
            assert not self.locked
            self.locked=True
        elif args[0]=='status':
            return 0,json.dumps(dict(lock=dict(who='strafe') if self.busy else None))
        elif args[0]=='release':
            assert self.locked
            self.locked=False
        else: assert self.locked,args
        if args[0]=='verify':
            if isinstance(self.verify,Exception): raise self.verify
            return self.verify
        return 0,'{}'

    def heavy(self,*args):
        self.calls.append('heavy '+args[0])
        if args[0]=='pause': self.paused=True
        if args[0]=='resume': self.paused=False
        return ('PAUSED\n' if self.paused else '')+'slot1: ac6-live-hmd [take] x'

    def screen(self,command):
        self.calls.append('screen '+command)
        return self.turn if command=='take' else 'RELEASED'

    def reader(self,who,command,log):
        self.calls.append('reader '+who)
        assert '{out}' not in ' '.join(command) and f'ws-{who}' in command[1]
        return subprocess.Popen([sys.executable,'-c','print("reader")'],stdout=log,stderr=log)

    def hung(self): return self.stuck
    def guard(self): self.guards+=1
    def enter(self): return self.turn.startswith('BUSY')
    def ask(self,question): return self.answer


class Session(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory()
        self.root=Path(self.temp.name)
        self.addCleanup(self.temp.cleanup)

    def run_session(self,world):
        text=io.StringIO()
        with contextlib.redirect_stdout(text): code=h.session(world)
        return code,text.getvalue()

    def folder(self,world): return Path(h.load(world)['folder'])

    def test_seat_set_in_the_headset_stays(self):        # and the next check begins there (185): the user had set it anew three times
        world=Fake(self.root)
        seat=world.addons/'AC6VR.seat.ini'
        seat.write_text('height=0.1')
        real=world.pids
        def pids(name):
            if name==h.GAME and real(name) and (self.root/'seat.txt').exists(): seat.write_text('height=0.3')
            return real(name)
        world.pids=pids
        code,text=self.run_session(world)
        self.assertEqual(code,0,text)
        self.assertEqual((self.root/'seat.txt').read_text(),'height=0.1')
        self.assertEqual(seat.read_text(),'height=0.3')
        self.assertEqual(list(world.addons.glob('AC6VR.seat.before-*.ini')),[])

    def test_seat_put_aside_by_an_earlier_version(self):  # 42r and before, and the PC ended in the middle
        world=Fake(self.root)
        aside=world.addons/'AC6VR.seat.before-20261226-073208.ini'
        aside.write_text('height=0.1')
        for now in (None,'height=0.3'):
            seat=world.addons/'AC6VR.seat.ini'
            aside.write_text('height=0.1')
            if now: seat.write_text(now)
            else: seat.unlink(missing_ok=True)
            state=dict(status='open',version='42r',owner=0,started='2026-12-26T07:32:08',before=[],paused=False,locked=False,screen=False,seat=aside.name,pid=0,readers=[])
            h.store(world,state)
            h.finish(world,state)
            self.assertEqual(seat.read_text(),now or 'height=0.1')

    def test_power_on_from_the_start(self):
        for own in (b'2100 cold  # mine\r\n',None):
            with self.subTest(own=own):
                root=self.root/('a' if own else 'b'); root.mkdir()
                world=Fake(root); world.powered=True
                mine=world.addons/'AC6VR.mission.txt'
                if own: mine.write_bytes(own)
                code,text=self.run_session(world)
                self.assertEqual(code,0,text)
                self.assertNotIn('AC6VR_COLD_TEST',(root/'env.txt').read_text())
                seen=(root/'missions.txt').read_bytes().split(b'\r\n')
                self.assertEqual(seen,([b'2100 cold  # mine'] if own else [])+[b'1000-8999 running',b'9100-9399 running',b''])    # the last line about a mission wins
                self.assertEqual(mine.read_bytes() if mine.exists() else None,own)          # and the player's own list is back
                self.assertEqual(list(world.addons.glob('AC6VR.mission.user*')),[])

    def test_power_on_that_the_pc_ended(self):
        world=Fake(self.root); world.powered=True
        mine=world.addons/'AC6VR.mission.txt'; mine.write_bytes(b'2100 cold')
        h.light(world,{})                                       # and then the PC went off
        self.assertIn(b'running',mine.read_bytes())
        world.powered=False
        code,text=self.run_session(world)                       # the next one, from the dark
        self.assertEqual(code,0,text)
        self.assertEqual((self.root/'missions.txt').read_bytes(),b'2100 cold')
        self.assertEqual((self.root/'env.txt').read_text(),'AC6VR_COLD_TEST')
        self.assertEqual(mine.read_bytes(),b'2100 cold')

    def test_how_it_began_is_in_the_summary(self):
        line='12:00:00:000 [1] | INFO  | '
        self.assertEqual(h.how([line+'thing']),'')              # a version that does not say
        self.assertIn('電源の切れた',h.how([line+'Mission starts: 3 lines of the player, 0 skipped',line+'AC TEST begins dark: a start for a test']))
        self.assertIn('電源入り',h.how([line+'Mission starts: 5 lines of the player, 0 skipped']))

    def test_places_of_the_decks_stay(self):
        world=Fake(self.root)
        (world.addons/'AC6VR.decks.user.ini').write_text('left=0.02')       # a test run was killed before it put them back
        code,text=self.run_session(world)
        self.assertEqual(code,0,text)
        self.assertEqual((world.addons/'AC6VR.decks.ini').read_text(),'left=0.02')
        self.assertEqual(list(world.addons.glob('AC6VR.decks.*before*')),[])

    def test_held_back_says_why(self):
        world=Fake(self.root); world.state.mkdir(parents=True,exist_ok=True)
        (world.state/'held.txt').write_text('調べています。',encoding='utf-8')
        code,text=self.run_session(world)
        self.assertIn('調べています。',text)
        self.assertFalse((self.root/'env.txt').exists())                    # nothing was started
        h.approve(world,'9z')                                                # cleared again: gone
        self.assertFalse((world.state/'held.txt').exists())

    def test_settings_of_the_player_come_back(self):
        world=Fake(self.root)                                                # a test run was killed before it put them back
        (world.addons/'AC6VR.voice.user.ini').write_text('microphone=1');(world.addons/'AC6VR.voice.ini').write_text('microphone=0')
        (world.mod/'AC6VR.cockpit.user.ini').write_text('VOICE_VOL=6')
        (world.addons/'AC6VR.coop.user.ini.none').touch();(world.addons/'AC6VR.coop.ini').write_text('of the run')
        code,text=self.run_session(world)
        self.assertEqual(code,0,text)
        self.assertEqual((world.addons/'AC6VR.voice.ini').read_text(),'microphone=1')
        self.assertEqual((world.mod/'AC6VR.cockpit.ini').read_text(),'VOICE_VOL=6')
        self.assertFalse((world.addons/'AC6VR.coop.ini').exists())
        self.assertEqual([p.name for f in (world.addons,world.mod) for p in f.glob('*.user.ini*')],[])
        self.assertEqual(sorted(p.name.split('-of-')[0] for p in world.state.glob('*-of-a-killed-run-*')),['coop','voice'])

    def test_whole_session(self):
        world=Fake(self.root)
        os.environ['AC6VR_TEST_MARKER']='1'
        self.addCleanup(os.environ.pop,'AC6VR_TEST_MARKER',None)
        for n in ('seat','decks'): (world.addons/f'AC6VR.{n}.ini').write_text(n+' as the user left it')
        (world.addons/'hmd-20260101-000000-1').mkdir()          # an earlier session
        (self.root/'preflight.log').write_text('old')
        os.utime(self.root/'preflight.log',(1,1))
        code,text=self.run_session(world)
        self.assertEqual(code,0,text)
        self.assertFalse(world.paused or world.locked)
        self.assertEqual(world.guards,1)
        self.assertEqual(world.waiting,[True]*3)                 # the queue is told, and told again
        self.assertFalse((self.root/'build/tmp/LIVE_QUEUE/user-waits.txt').exists())
        self.assertEqual((self.root/'env.txt').read_text(),'AC6VR_COLD_TEST')   # no option of a test run gets through but this one: AC TEST begins dark (s117, comment 101)
        for n in ('seat','decks'):                               # the check begins where the user left the seat, and leaves it there (185)
            self.assertEqual((self.root/f'{n}.txt').read_text(),n+' as the user left it')
            self.assertEqual((world.addons/f'AC6VR.{n}.ini').read_text(),n+' as the user left it')
        self.assertEqual(list(world.addons.glob('AC6VR.seat.before-*.ini')),[])
        self.assertEqual([c for c in world.calls if c.startswith('reader')],['reader strafe','reader markers','reader bodycam'])
        order=[world.calls.index(c) for c in ('heavy pause','lock take','lock prepare','lock pid','lock verify','lock release','heavy resume')]
        self.assertEqual(order,sorted(order))
        folder=self.folder(world)
        self.assertIn('20270101',folder.name)
        self.assertTrue((folder/'AC6VR.log').exists() and not (folder/'preflight.log').exists())
        summary=(folder/'まとめ.txt').read_text(encoding='utf-8-sig')
        for part in ('00:00〜00:03  平面の画面 平面','00:04〜00:11  両眼表示','目 8、HUD の板 0、平面 2',
                     '100 ms 超え 1','■ コア透過（1 行）','■ 警告とエラー（1 行）','120 ms','左目 -0.959 0.735 0.769 -0.925','右目 -0.742 0.95 0.759 -0.933'):
            self.assertIn(part,summary)
        state=(folder/'images-state.tsv').read_text(encoding='utf-8').splitlines()
        self.assertEqual(len(state),11)                          # ten images and the header
        self.assertEqual(state[-1].split('\t')[4:8],['60.0','0.0','torso','held'])
        page=(folder/'index.html').read_text(encoding='utf-8')
        self.assertEqual(page.count('<figure>'),6)               # left eyes and flat panels only

    def test_mark_for_the_others(self):
        # Put while the other work is paused, whoever paused it; it stays after the check. Not put when the other work may go on.
        for index,(answer,before,there) in enumerate((('',False,True),('',True,True),('n',False,False))):
            world=Fake(self.root/str(index))
            world.answer,world.paused=answer,before
            self.assertEqual(self.run_session(world)[0],0)
            self.assertEqual((world.mod/'build/tmp/BUILD_LANE/hmd.txt').exists(),there,(answer,before))

    def test_not_paused_when_refused_or_already_paused(self):
        for index,(answer,before) in enumerate((('n',False),('',True))):
            world=Fake(self.root/str(index))
            world.answer,world.paused=answer,before
            self.assertEqual(self.run_session(world)[0],0)
            self.assertNotIn('heavy pause',world.calls)
            self.assertNotIn('heavy resume',world.calls)
            self.assertEqual(world.paused,before)

    def test_pause_left_by_a_frozen_pc_is_given_back(self):
        for index,(earlier,given) in enumerate(((dict(status='open',owner=5,paused=True),True),
                                                (dict(status='open',owner=5,paused=False),False),
                                                (dict(status='done',owner=5,paused=True),False))):
            world=Fake(self.root/str(index))
            world.alive=lambda pid: False
            world.paused=True
            h.store(world,earlier)
            code,text=self.run_session(world)
            self.assertEqual(code,0,text)
            self.assertNotIn('heavy pause',world.calls)
            self.assertEqual(world.paused,not given)
            self.assertEqual('止まったままでした' in text,given)

    def test_everything_given_back_when_the_comparison_fails(self):
        for index,(verify,said) in enumerate(((subprocess.TimeoutExpired('x',300),'今回はできませんでした'),
                                              ((1,'no prepare record'),'今回はできませんでした'),
                                              ((4,'{"config_restored": false,"ordinary_unchanged": true}'),'始める前と違います'),
                                              ((0,'{}'),None))):
            world=Fake(self.root/str(index))
            world.verify=verify
            code,text=self.run_session(world)
            self.assertEqual(code,0,text)
            self.assertFalse(world.paused or world.locked)
            for words in ('今回はできませんでした','始める前と違います'): self.assertEqual(words in text,words==said,text)

    def test_reason_of_a_failed_start_is_shown(self):
        world=Fake(self.root,'nolaunch')
        launch=world.launch
        def fails():
            (self.root/'preflight.log').write_text('unsupported game version\n',encoding='utf-8')
            return launch()
        world.launch=fails
        code,text=self.run_session(world)
        self.assertEqual(code,1)
        self.assertIn('unsupported game version',text)

    def test_a_game_that_hangs_gets_one_hint(self):
        world=Fake(self.root,length=4.0)
        world.stuck=True
        code,text=self.run_session(world)
        self.assertEqual((code,text.count('タスクの終了')),(0,1),text)

    def test_a_game_that_stays_without_its_window_is_closed(self):
        for index,pressed in enumerate((True,False)):
            world=Fake(self.root/str(index),'stays',length=.5)
            world.seconds,world.saving,asked=.01,3,[]
            world.enter=lambda: (asked.append(1) or pressed) and len(asked)>1    # the first call only forgets earlier presses
            code,text=self.run_session(world)
            self.assertEqual(code,0,text)
            self.assertEqual(text.count('後片付けで止まっています'),1,text)
            self.assertIn('この窓は閉じて大丈夫です',text)
            self.assertFalse(world.paused or world.locked)
            self.assertEqual((len(world.ended),world.saving),(1,-1))         # only once no save was being written
            folder=self.folder(world)
            left=json.loads((folder/'session.json').read_text(encoding='utf-8'))['left_behind']
            self.assertEqual(left['closed'].endswith('Enter'),pressed,left)
            self.assertEqual(Path(left['dump']).read_text(),str(left['pid']))
            self.assertIn('■ ゲームの終わり方',(folder/'まとめ.txt').read_text(encoding='utf-8-sig'))

    def test_a_game_without_a_window_for_a_moment_is_left_alone(self):
        for index,shown in enumerate((lambda n: 0,lambda n: 0 if 5<n<9 else 1)):      # never one yet; away for a few looks
            world=Fake(self.root/str(index),length=1.5)
            world.seconds,seen=.01 if index==0 else .03,[]
            world.windows=lambda pid: seen.append(1) or shown(len(seen))
            code,text=self.run_session(world)
            self.assertEqual((code,world.ended),(0,[]),text)
            self.assertNotIn('後片付けで止まっています',text)
            self.assertGreater(len(seen),9)

    def test_guard_closes_a_game_that_stays(self):
        world=Fake(self.root,'stays',length=.2)
        world.seconds=.01
        with contextlib.redirect_stdout(io.StringIO()):
            state=h.begin(world)
            game=world.launch()
            end=time.monotonic()+10
            while not world.pids(h.GAME) and time.monotonic()<end: time.sleep(.01)
            state.update(pid=world.pids(h.GAME)[0],window=True)
            h.store(world,state)
            world.alive=lambda pid: False
            h.guard(world,1)
        game.wait(10)
        self.assertEqual(len(world.ended),1)
        self.assertFalse(world.paused or world.locked)
        self.assertTrue((self.folder(world)/'まとめ.txt').exists())

    def test_the_real_windows_and_dump(self):
        world=h.World()
        self.assertGreaterEqual(world.windows(os.getpid()),0)
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(world.dump(os.getpid(),Path(d)/'a.dmp'),'')
            import exit_dump
            threads=exit_dump.read(Path(d)/'a.dmp')
        self.assertTrue(threads and any('.dll+' in at for _,at,_ in threads))
        self.assertNotEqual(world.dump(0,Path(tempfile.gettempdir())/'none.dmp'),'')

    def test_enter_does_not_skip_steamvr(self):
        world=Fake(self.root)
        world.steam=False
        presses=[]
        def enter():
            presses.append(1)
            if len(presses)>3: world.steam=True
            return True
        world.enter=enter
        code,text=self.run_session(world)
        self.assertEqual(code,0,text)
        self.assertGreater(len(presses),3)

    def test_screen_turn_given_back_only_when_taken(self):
        for index,(turn,given) in enumerate((('READY: claude',1),('BUSY: codex',0))):
            world=Fake(self.root/str(index))
            world.turn,world.busy=turn,0
            self.assertEqual(self.run_session(world)[0],0)
            self.assertEqual(world.calls.count('screen release'),given)

    def test_game_never_starts(self):
        world=Fake(self.root,'nolaunch')
        code,_=self.run_session(world)
        self.assertEqual(code,1)
        self.assertFalse(world.paused or world.locked)
        self.assertIn('norecord',self.folder(world).name)

    def test_no_headset_record(self):
        world=Fake(self.root,'norecord')
        self.assertEqual(self.run_session(world)[0],0)
        folder=self.folder(world)
        self.assertIn('Core exterior',(folder/'まとめ.txt').read_text(encoding='utf-8-sig'))
        self.assertFalse(world.paused or world.locked)

    def test_already_running(self):
        world=Fake(self.root)
        (self.root/'game.pid').write_text('5')
        world.busy=0                                             # nobody's test: the user's own game
        self.assertEqual(self.run_session(world)[0],1)
        self.assertEqual(world.calls,['lock status'])

    def test_waits_for_a_background_run(self):
        world=Fake(self.root)
        pid=self.root/'game.pid'
        pid.write_text('5')
        lock=world.lock
        def held(*args):
            result=lock(*args)
            if args[0]=='take' and not result[0]: pid.unlink()   # that run ends with its lock
            return result
        world.lock=held
        code,text=self.run_session(world)
        self.assertEqual(code,0,text)
        self.assertIn('裏で AC6 の試験が動いています',text)

    def test_version_not_cleared(self):
        world=Fake(self.root)
        (self.root/'AC6VR.exe').write_text('a later deployment')
        code,text=self.run_session(world)
        self.assertEqual((code,world.calls),(1,[]))
        self.assertIn('まだ始められません',text)
        (world.state/'ready.json').unlink()
        self.assertEqual(self.run_session(world)[0],1)
        self.assertEqual(world.calls,[])

    def test_version_replaced_while_waiting(self):
        world=Fake(self.root)
        lock=world.lock
        def deployed(*args):
            result=lock(*args)
            if args[0]=='take' and not result[0]: (self.root/'AC6VR.exe').write_text('a deployment ended just now')
            return result
        world.lock=deployed
        code,text=self.run_session(world)
        self.assertIn('新しい版に入れ替わりました',text)
        self.assertNotIn('ゲームを起動します',text)
        self.assertNotIn('lock prepare',world.calls)
        self.assertFalse(world.locked or world.paused)
        self.assertFalse(any(c.startswith('reader') for c in world.calls))

    def test_mission_coverage_in_the_summary(self):
        folder,out=self.root/'hmd-x',self.root/'markers'
        folder.mkdir();out.mkdir()
        self.assertEqual(h.coverage(folder),[])
        (folder/'session.json').write_text(json.dumps(dict(readers=[dict(who='bodycam',out='x'),dict(who='markers',out=str(out))])),encoding='utf-8')
        self.assertEqual(h.coverage(folder),[])                 # the reader never saved anything
        (out/'coverage.txt').write_text('waypoint at a place                    18:20:01\n',encoding='utf-8')
        h.report(folder)
        text=(folder/'まとめ.txt').read_text(encoding='utf-8-sig')
        self.assertIn('■ 任務で記録できた種類',text)
        self.assertIn('waypoint at a place',text)

    def test_second_window(self):
        world=Fake(self.root)
        world.alive=lambda pid: pid==77
        h.store(world,dict(status='open',owner=77))
        self.assertEqual(self.run_session(world)[0],1)
        self.assertEqual(world.calls,[])

    def test_guard_cleans_up_after_a_closed_console(self):
        # The console disappears right after the launch: only the state file is left.
        world=Fake(self.root,length=.6)
        with contextlib.redirect_stdout(io.StringIO()):
            state=h.begin(world)
            game=world.launch()
        end=time.monotonic()+10
        while not world.pids(h.GAME) and time.monotonic()<end: time.sleep(.01)
        self.assertTrue(world.pids(h.GAME) and world.paused and world.locked)
        world.alive=lambda pid: False
        h.guard(world,1)
        game.wait(10)
        self.assertFalse(world.paused or world.locked)
        self.assertTrue((self.folder(world)/'まとめ.txt').exists())
        calls=len(world.calls)
        h.guard(world,1)                                         # a second one finds nothing to do
        self.assertEqual(len(world.calls),calls)

    def test_guard_leaves_a_finished_session_alone(self):
        world=Fake(self.root)
        self.run_session(world)
        calls=list(world.calls)
        world.alive=lambda pid: False
        h.guard(world,1)
        self.assertEqual(world.calls,calls)

    def test_both_hands_in_the_summary(self):
        names=('ms time deck toggle ax ay az aqx aqy aqz aqw hx hy hz hqx hqy hqz hqw '+' '.join(
            f'{s}_{n}' for s in 'LR' for n in 'is unseen x y z qx qy qz qw grip fingers trigger sx sy right ahead'.split())+' '+' '.join(
            f'{s}_{n}' for s in 'LR' for n in 'tx ty tz presses px py pz'.split())+' feel seat_x seat_y seat_z lean_x lean_y lean_z lean_w').split()
        self.assertEqual('\t'.join(names[1:]),''.join(re.findall(r'"([^"]*)"',(Path(__file__).resolve().parents[1]/'src/hand_line.hpp').read_text(encoding='utf-8')
                         .split('columns[]=')[1].split(';')[0])).replace('\\t','\t'))
        with tempfile.TemporaryDirectory() as t:
            path=Path(t)/'hands.tsv'
            self.assertEqual(h.hands(path,0),[])
            lines=['\t'.join(names)]
            for n in range(100):   # the left hand holds from 10 to 60, 30 cm off and 40 degrees over at the end, and is lost with closed fingers
                held,turn=64*(10<=n<60),math.radians(40*min(1,max(0,n-10)/40))
                left=[3+held,0,-.3-.3*min(1,max(0,n-10)/40),1,-.4,0,0,math.sin(turn/2),math.cos(turn/2),.6,1,0,0,0,0,0]
                right=[3 if n<50 else 0,0,.3,1,-.4,0,0,0,1,0,0,0,0,0,0,0]
                lines.append('\t'.join(map(str,[1000+n*20,n+1,1,0,*[0]*14,*left,*right,*[0]*7,*([0,.7,.4,1,0,.7,.42] if n>70 else [0,.7,.4,0,0,0,0]),1,0,0,.1,0,0,0,1])))
            path.write_text('\n'.join(lines)+'\n1020\t5\t',encoding='utf-8')   # cut off
            text='\n'.join(h.hands(path,0))
        for part in ('100 行','左手: 見えていた 100%、桿を握っていた 00:01、握った所からの一番大きいずれ 30 cm・傾き 40 度、追跡が切れた 0 回',
                     '指を閉じたまま桿が離れた 1 回: 00:02','右手: 見えていた 50%、桿を握っていた 00:00','追跡が切れた 1 回',
                     '押した 1 回。その時の、描いた指先から押した物の真ん中まで: 半分が 20 mm 以下、遠い順に 20 mm（00:02）'):
            self.assertIn(part,text)

    def test_columns_match_the_add_on(self):
        source=(Path(__file__).resolve().parents[1]/'src/addon.cpp').read_text(encoding='utf-8')
        text=''.join(re.findall(r'"([^"]*)"',source.split('kRecordColumns[]=')[1].split(';')[0]))
        self.assertEqual(['ms']+text.split('\\t'),COLUMNS)

    def test_head_angles(self):
        def row(q,s=(0,0,0,1)): return {**{f'head_q{a}':str(v) for a,v in zip('xyzw',q)},**{f'seat_q{a}':str(v) for a,v in zip('xyzw',s)}}
        c,s=math.cos(math.radians(15)),math.sin(math.radians(15))
        for q,right,up in (((0,-s,0,c),30,0),((0,s,0,c),-30,0),((s,0,0,c),0,30)):
            got=h.head(row(q))
            self.assertAlmostEqual(got[0],right,3)
            self.assertAlmostEqual(got[1],up,3)
        self.assertAlmostEqual(h.head(row((0,-s,0,c),(0,-s,0,c)))[0],0,3)   # turned with the seat
        self.assertIsNone(h.head({'head_qx':'-'}))


if __name__=='__main__': unittest.main()
