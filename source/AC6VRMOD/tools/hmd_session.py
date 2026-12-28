"""One headset session from start to finish (docs/hmd_check.md). HMD確認.cmd starts it.

  hmd_session.py                    the whole session: the user runs this, nobody else
  hmd_session.py --powered          the same, but every cabin has its power on from the start (HMD確認_電源入り.cmd): nobody is stuck in the dark when a
                                    switch cannot be pushed (12-25, main)
  hmd_session.py --report <folder>  build the summary of a recorded session again
  hmd_session.py --approve <version>  clear the installed files for the headset (integration only)

What it does, in this order:
  0. checks that the installed version is the one cleared for the headset (--approve <version>)
  1. waits for SteamVR (never starts it) and asks whether heavy jobs may pause meanwhile
  2. takes LIVE_LOCK, so that no background run starts AC6 at the same time
  3. backs up the saves (live_lock.py prepare). The seat, the decks and the settings stay as the user left them (185)
  4. starts AC6VR.exe --hmd-check, which records by itself (src/hmd_record.hpp)
  5. starts the read-only readers of the other workstreams (attach.py)
  6. after the game has ended: copies the logs beside the images, checks the settings and
     the ordinary save, gives everything back and writes a summary

It sends no input to the game and touches no window. If this console is closed early, a
hidden helper (--guard) waits for the game to end and does step 6.
"""
import argparse
import bisect
import csv
import ctypes
import hashlib
import html
import json
import math
import os
import re
import shutil
import subprocess
import sys
import time
from datetime import datetime
from pathlib import Path

try:
    import msvcrt
except ImportError:  # pragma: no cover
    msvcrt = None

MOD = Path(__file__).resolve().parents[1]
HIDDEN = 0x08000000  # CREATE_NO_WINDOW
GAME = 'armoredcore6.exe'
WHO = 'hmd'
MINUTES = 120  # the readers never outlive this: the checklist (15 minutes), pauses and one mission

# Read-only readers: workstream, script and arguments. {out} is a new folder of its own.
READERS = [
    ('strafe', ['build/tmp/ws-strafe/tools/turn_reader.py', '{out}', '--seconds', '3600']),
    ('markers', ['build/tmp/ws-markers/tools/mission_record.py', '{out}', '--seconds', '7200']),
    ('bodycam', ['build/tmp/ws-bodycam/tools/scene_record.py', '{out}', '--seconds', '7200']),
]

# The log lines each workstream judges by (build/tmp/ws-*/hmd-needs.md).
LINES = [
    ('起動と表示', r'OpenXR|XR |game output|Headset record|Cockpit ready|resources unavailable'),
    ('コクピット', r'Cockpit start|Seat lever|Seat home|Ejection ring|Cabin body|VR lever output|XR reset origin'),
    ('移動', r'Aim-facing movement|Vitals:|Cabin vitals'),
    ('マーカー', r'markers:|marker'),
    ('コア透過', r'Core exterior|Near fade|Core hide'),
    ('胴体視点', r'Body camera|Aim follow|Cinema|Scene:|Sortie:|View:|Mission number:|Camera calm'),
    ('警告とエラー', r'\| (WARN|ERROR)'),
]
STAGES = {-2: 'OpenXR が使えない', -1: '初期化の失敗', 0: '準備中', 1: '追跡待ち', 2: '平面の画面', 3: '両眼の準備中', 4: '両眼表示', 5: 'HMD との接続待ち'}


def say(*text):
    print(*text, flush=True)


def stamp():
    return datetime.now().strftime('%Y%m%d-%H%M%S')


class World:
    """Everything outside this script. tests/test_hmd_session.py replaces it."""
    mod = MOD
    seconds = 1.0            # one second of waiting
    launcher = [str(MOD/'AC6VR.exe'), '--hmd-check']
    powered = False          # --powered: every cabin has its power on from the start

    def __init__(self):
        self.saves = Path(os.environ.get('APPDATA', '.'))/'ArmoredCore6'
        self.addons = self.mod/'offline/addons'
        self.state = self.mod/'build/tmp/ws-hmd'

    def sleep(self, n=1):
        time.sleep(n*self.seconds)

    def pids(self, name):
        r = subprocess.run(['tasklist', '/fo', 'csv', '/nh', '/fi', f'imagename eq {name}'],
                           capture_output=True, text=True, errors='replace', creationflags=HIDDEN)
        rows = [row for row in csv.reader(r.stdout.splitlines()) if len(row) > 1 and row[0].lower() == name.lower()]
        return [int(row[1]) for row in rows]

    def hung(self):
        """Windows itself marks the game's window as not responding."""
        r = subprocess.run(['tasklist', '/fo', 'csv', '/nh', '/fi', f'imagename eq {GAME}', '/fi', 'status eq not responding'],
                           capture_output=True, text=True, errors='replace', creationflags=HIDDEN)
        return GAME in r.stdout.lower()

    def clock(self):
        return time.monotonic()/self.seconds

    def windows(self, pid):
        """How many visible windows the process has. A minimised one counts."""
        user, found = ctypes.WinDLL('user32'), []
        kind = ctypes.WINFUNCTYPE(ctypes.c_int, ctypes.c_void_p, ctypes.c_void_p)

        def visit(window, _):
            owner = ctypes.c_uint32()
            user.GetWindowThreadProcessId(ctypes.c_void_p(window), ctypes.byref(owner))
            if owner.value == pid and user.IsWindowVisible(ctypes.c_void_p(window)):
                found.append(window)
            return 1
        user.EnumWindows(kind(visit), None)
        return len(found)

    def quiet(self):
        """Seconds since the last change of a save or of the picture settings."""
        times = [f.stat().st_mtime for f in self.saves.rglob('*') if f.is_file()]
        return (time.time()-max(times, default=0))/self.seconds

    def dump(self, pid, path):
        """Where every thread of the game stands (tools/exit_dump.py). '' when that worked."""
        try:
            r = subprocess.run([sys.executable, '-I', '-B', str(Path(__file__).with_name('exit_dump.py')), str(pid), str(path)],
                               capture_output=True, text=True, errors='replace', timeout=60, creationflags=HIDDEN)
            return '' if r.returncode == 0 else (r.stdout+r.stderr).strip()[-300:]
        except (OSError, subprocess.SubprocessError) as e:
            return str(e)[-300:]

    def end(self, pid):
        """Ends this one process, and only while it is the game."""
        subprocess.run(['taskkill', '/f', '/fi', f'pid eq {pid}', '/fi', f'imagename eq {GAME}'], capture_output=True, timeout=60, creationflags=HIDDEN)

    def lock(self, *args):
        r = subprocess.run([sys.executable, '-X', 'utf8', '-I', '-B', str(self.mod/'build/tmp/ws-integrate/live_lock.py'), *args],
                           capture_output=True, text=True, encoding='utf-8', errors='replace', timeout=300,
                           creationflags=HIDDEN, env=dict(os.environ, PYTHONIOENCODING='utf-8'))
        return r.returncode, (r.stdout+r.stderr).strip()

    def heavy(self, *args):
        script = Path(os.environ['USERPROFILE'])/'.ai-heavy/heavy.ps1'
        if not script.exists():
            return ''
        r = subprocess.run(['powershell.exe', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', str(script), *args],
                           capture_output=True, text=True, errors='replace', timeout=120, creationflags=HIDDEN)
        return r.stdout.strip()

    def screen(self, command):
        """The screen reservation shared with Codex, so that it does not take the focus meanwhile."""
        script = Path(os.environ['LOCALAPPDATA'])/'CodexClaudeDesktopTurn/desktop_turn.py'
        if not script.exists():
            return 'READY'
        try:
            r = subprocess.run([sys.executable, '-I', '-S', str(script), 'claude', command],
                               capture_output=True, text=True, errors='replace', timeout=30, creationflags=HIDDEN)
            return r.stdout.strip()
        except subprocess.TimeoutExpired:
            return 'timeout'

    def launch(self):
        env = {k: v for k, v in os.environ.items() if not k.upper().startswith('AC6VR_')}
        if not self.powered:
            env['AC6VR_COLD_TEST'] = '1' # AC TEST begins dark here, so that the start-up can be tried; elsewhere its power is on
        return subprocess.Popen(self.launcher, cwd=self.mod, env=env)

    def reader(self, who, command, log):
        line = [sys.executable, '-I', '-B', str(self.mod/'build/tmp/ws-integrate/attach.py'), who, '--wait', '120',
                '--max', str(MINUTES*60), '--', *command]
        return subprocess.Popen(line, cwd=self.mod, stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT,
                                creationflags=HIDDEN)

    def guard(self):
        flags = 0x00000008 | 0x00000200  # DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP
        subprocess.Popen([sys.executable, '-I', '-B', str(Path(__file__).resolve()), '--guard', str(os.getpid())],
                         stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                         creationflags=flags, close_fds=True)

    def alive(self, pid):
        r = subprocess.run(['tasklist', '/fo', 'csv', '/nh', '/fi', f'pid eq {pid}'],
                           capture_output=True, text=True, errors='replace', creationflags=HIDDEN)
        return any(len(row) > 1 and row[1] == str(pid) for row in csv.reader(r.stdout.splitlines()))

    def enter(self):
        """True once Enter was pressed. Never waits."""
        pressed = False
        while msvcrt and sys.stdin and sys.stdin.isatty() and msvcrt.kbhit():
            pressed = msvcrt.getwch() in '\r\n' or pressed
        return pressed

    def ask(self, question):
        try:
            return input(question).strip().lower()
        except EOFError:
            return ''


# ---- state shared by the session and its guard ------------------------------------------------

def load(world):
    try:
        return json.loads((world.state/'state.json').read_text(encoding='utf-8'))
    except (OSError, ValueError):
        return {}


def store(world, state):
    world.state.mkdir(parents=True, exist_ok=True)
    temp = world.state/'state.tmp'
    temp.write_text(json.dumps(state, ensure_ascii=False, indent=1), encoding='utf-8')
    os.replace(temp, world.state/'state.json')


def folders(world):
    return {p.name for p in world.addons.glob('hmd-*') if p.is_dir()}


def running(world):
    return any(world.pids(n) for n in (GAME, 'AC6VR.exe', 'me3.exe', 'me3-launcher.exe'))


def tested(world):
    """The running game belongs to a background run of the workstreams: worth waiting for."""
    try:
        return bool(json.loads(world.lock('status')[1]).get('lock'))
    except ValueError:
        return False


def wait_until(world, ready, message, limit=None, skip=True):
    """Waits for ready(). Enter goes on without it (not with skip=False). Returns whether it became true."""
    told, waited = False, 0
    while not ready():
        if not told:
            say(message)
            told = True
        if (world.enter() and skip) or (limit is not None and waited >= limit):
            return False
        world.sleep(2)
        waited += 2
    return True


INSTALLED = ('offline/addons/AC6VR.addon64', 'offline/AC6VRBoot.dll', 'AC6VR.exe')


def installed(world):
    return {n: hashlib.sha256((world.mod/n).read_bytes()).hexdigest() for n in INSTALLED}


def approve(world, version):
    """Every later deployment takes this back by itself: the hashes no longer match."""
    world.state.mkdir(parents=True, exist_ok=True)
    (world.state/'ready.json').write_text(json.dumps(dict(version=version, files=installed(world)), indent=1), encoding='utf-8')
    (world.state/'held.txt').unlink(missing_ok=True)


def cleared(world):
    """The version cleared for the headset, or '' when the installed files are not it."""
    try:
        ready = json.loads((world.state/'ready.json').read_text(encoding='utf-8'))
        return ready['version'] if ready['files'] == installed(world) else ''
    except (OSError, ValueError, KeyError):
        return ''


MISSIONS, MISSIONS_KEPT = 'AC6VR.mission.txt', 'AC6VR.mission.user.txt'
ALL_ON = '1000-8999 running', '9100-9399 running'     # the garage (9001) is no mission


def settings_back(world):
    """What the player has set and the game keeps, back after a test run that was killed before it did so itself (queue_run.py, USERS: the same names)."""
    for name, folder in (('seat', world.addons), ('decks', world.addons), ('voice', world.addons), ('friends', world.addons), ('coop', world.addons), ('cockpit', world.mod), ('picture', world.mod)):
        is_, kept = folder/f'AC6VR.{name}.ini', folder/f'AC6VR.{name}.user.ini'
        none = kept.with_name(kept.name+'.none')          # the player had none
        if (kept.exists() or none.exists()) and is_.exists():      # left by that run: kept as evidence, not the player's
            world.state.mkdir(parents=True, exist_ok=True)
            shutil.move(is_, world.state/f'{name}-of-a-killed-run-{stamp()}.ini')
        none.unlink(missing_ok=True)
        if kept.exists():
            kept.rename(is_)


def unlight(world):
    """The player's own list of the missions, as it was. Nothing to do when no powered session is behind us."""
    kept, none, now = world.addons/MISSIONS_KEPT, world.addons/(MISSIONS_KEPT+'.none'), world.addons/MISSIONS
    if none.exists():
        now.unlink(missing_ok=True)
        none.unlink()
    if kept.exists():
        kept.replace(now)


def light(world, state):
    """--powered: each mission begins with its power on, not only AC TEST. 28 of the story begin dark, and nothing starts by itself there while a hand of VR
    is seen (124). The player's list stays under another name for the time of the game; the last line about a mission wins (mission_start.hpp)."""
    unlight(world)                   # a session that the PC ended in the middle
    state['powered'] = world.powered
    if not world.powered:
        return
    now, kept = world.addons/MISSIONS, world.addons/MISSIONS_KEPT
    own = now.read_bytes() if now.exists() else b''
    if now.exists():
        now.rename(kept)
    else:
        (world.addons/(MISSIONS_KEPT+'.none')).touch()
    now.write_bytes(own.rstrip()+(b'\r\n' if own.strip() else b'')+'\r\n'.join(ALL_ON).encode()+b'\r\n')


def how(log):
    """How the session began, from the game's own log: '' when it does not say."""
    if not any('Mission starts:' in line for line in log):
        return ''
    if any('AC TEST begins dark: a start for a test' in line for line in log):
        return '始め方: HMD確認.cmd（AC TEST は、電源の切れた操縦席から）'
    return '始め方: HMD確認_電源入り.cmd（AC TEST も任務も、電源の入った操縦席から。起動の操作は見ていない回）'


def begin(world):
    """Everything before the launch. Returns the state, or None when nothing was started."""
    held = world.state/'held.txt'          # why nobody may begin just now, written by the integration; a new clearance takes it away
    if held.exists():
        say('まだ始められません。'+held.read_text(encoding='utf-8').strip()+'\n何も起動していません。')
        return None
    version = cleared(world)
    if not version:
        say('まだ始められません。いま入っている版は、HMD で使う前の確認が済んでいません。\n'
            'Claude に「HMD の回を始めてよいか」と聞いてください。何も起動していません。')
        return None
    say('使う版: '+version)
    if running(world) and not tested(world):
        say('AC6 かランチャーがもう動いています。終わらせてから、もう一度開いてください。')
        return None
    earlier = load(world)
    if earlier.get('status') == 'open' and world.alive(earlier.get('owner', 0)):
        say('この確認は、もう別の窓で始まっています。')
        return None
    wait_until(world, lambda: world.pids('vrserver.exe'),
               'SteamVR が見つかりません。SteamVR を起動して、HMD とコントローラーが緑になるまで待ってください。\n'
               '見つかると自動で先へ進みます。やめる時は、この窓を閉じてください。', skip=False)
    state = dict(status='open', version=version, owner=os.getpid(), started=datetime.now().isoformat(timespec='seconds'), before=sorted(folders(world)),
                 paused=False, locked=False, screen=False, seat='', pid=0, readers=[])
    paused = 'PAUSED' in world.heavy('status')
    if paused and earlier.get('status') == 'open' and earlier.get('paused'):
        # That session never ended (the PC froze or restarted): the pause is its own, so this one gives it back.
        say('前の確認が途中で終わっていて、重い処理が止まったままでした。この回が終わったら、再開します。')
        state['paused'] = True
    elif not paused:
        answer = world.ask('この回の間、PC の重い処理（ビルドなど）を止めておきますか？  Enter=止める  n=止めない : ')
        if answer != 'n':
            state['paused'] = True
            store(world, state)      # before the pause: the guard must be able to undo it
            world.heavy('pause')
    store(world, state)
    if paused or state['paused']:    # also the small computations of the others wait, until the user says that the looking is over
        mark = world.mod/'build/tmp/BUILD_LANE/hmd.txt'
        try:
            mark.parent.mkdir(parents=True, exist_ok=True)
            mark.write_text('HMD の確認。始まり '+stamp()+'。終わっても残る。外すのは統合だけ\n', encoding='utf-8')
        except OSError as e:
            state['no_mark'] = str(e)
    world.guard()

    ahead = world.mod/'build/tmp/LIVE_QUEUE/user-waits.txt'

    def take():
        ahead.parent.mkdir(parents=True, exist_ok=True)
        ahead.write_text(stamp(), encoding='utf-8')   # queue_run.py stops after its current run
        code, _ = world.lock('take', WHO, '--user')
        state['locked'] = code == 0
        return state['locked']
    while not take():
        if wait_until(world, take, '裏で AC6 の試験が動いています。いまの 1 件が終わるまで待ちます（長くて 5 分ほど）。'):
            break
        say('もう少し待ちます。やめる時は、この窓を閉じてください。')
    ahead.unlink(missing_ok=True)
    wait_until(world, lambda: not running(world), '前のゲームが閉じるのを待っています。', 60)
    store(world, state)
    if cleared(world) != version:    # a deployment may have ended while this waited for the lock
        say('待っている間に、新しい版に入れ替わりました。HMD で使う前の確認がまだなので、始めずに終わります。\n'
            'Claude に「HMD の回を始めてよいか」と聞いてください。')
        state['problem'] = 'another version was installed while waiting'
        store(world, state)
        return state

    def idle():
        slots = [s for s in world.heavy('status').splitlines() if s.startswith('slot') and 'ac6-live-'+WHO not in s]
        return not slots
    if state['paused']:
        wait_until(world, idle, '動いている重い処理が終わるのを待っています。待たずに始める時は Enter。', 300)
    state['screen'] = wait_until(world, lambda: world.screen('take').startswith('READY'),
                                 'Codex が画面を操作しています。終わるのを待っています。待たずに始める時は Enter。', 300)
    code, out = world.lock('prepare', WHO)
    if code:
        say('セーブの控えを作れませんでした。始めずに終わります。\n'+out)
        state['problem'] = 'prepare: '+out
        store(world, state)
        return state
    settings_back(world)             # the seat (185), the places of the decks (141), COM and the rest stay in: that they are as the player left them is a thing to look at
    light(world, state)
    store(world, state)
    return state


HUNG = ('ゲームが 1 分ほど応答していません。もう少し待っても動かなければ、Ctrl+Shift+Esc でタスク マネージャーを開き、'
        'ARMORED CORE VI を選んで「タスクの終了」を押してください。\n画質の設定の片付けは、その後にこの窓が行います。')


LEFT = ('ゲームは終わっていますが、後片付けで止まっています。Enter を押すと閉じます。\n'
        '何も押さなくても、3 分たつと自分で閉じます。セーブの書き込みが終わっている事は、閉じる前に確かめます。')


class Leftover:
    """The game this session started has no window any more but its process stays (a background run of 2026-12-23 11:13).
    After a minute: write down where it stands and tell the user. On Enter, or after 3 more minutes, end it, once no save has
    changed for 30 seconds. step() belongs into every loop that waits for the game."""
    def __init__(self, world, state):
        self.world, self.state = world, state
        self.gone = self.told = None
        self.go = False

    def step(self):
        world, state, now = self.world, self.state, self.world.clock()
        pid = state.get('pid')
        if not pid or pid not in world.pids(GAME):
            self.gone = None
            return
        if world.windows(pid):
            self.gone, self.told, self.go = None, None, False
            if not state.get('window'):
                state['window'] = True
                store(world, state)
            return
        if not state.get('window'):          # still starting
            return
        if self.gone is None:
            self.gone = now
        if self.told is None:
            if now-self.gone < 60:
                return
            path = world.state/f'exit-{stamp()}-{pid}.dmp'
            world.state.mkdir(parents=True, exist_ok=True)
            state['left_behind'] = dict(pid=pid, noticed=datetime.now().isoformat(timespec='seconds'), dump=str(path), closed='')
            if why := world.dump(pid, path):
                state['left_behind']['dump_failed'] = why
            store(world, state)
            world.enter()                    # what was pressed before the question
            say(LEFT)
            self.told = world.clock()
            return
        self.go = world.enter() or self.go
        if (self.go or now-self.told >= 180) and world.quiet() >= 30:
            world.end(pid)
            state['left_behind']['closed'] = datetime.now().isoformat(timespec='seconds')+(' Enter' if self.go else ' by itself')
            store(world, state)


def play(world, state):
    """Launch, readers, and the wait for the end of the game."""
    say('\nゲームを起動します。HMD をかぶってください。ガレージは平らな画面で、出撃すると自動で立体になります。ガレージを立体で見る時は、F8 を 2 回押します。')
    launcher = world.launch()
    for _ in range(150):
        pids = world.pids(GAME)
        if len(pids) == 1:
            state['pid'] = pids[0]
            break
        if launcher.poll() is not None:
            break
        world.sleep()
    if not state['pid']:
        say('ゲームの起動を確認できませんでした。'+reasons(world, state))
        state['problem'] = 'no game'
        store(world, state)
        return
    world.lock('pid', WHO)
    logs = world.state/('readers-'+stamp())
    logs.mkdir(parents=True, exist_ok=True)
    readers = []
    for who, command in READERS:
        out = world.mod/'build/tmp'/f'ws-{who}'/f'hmd-{stamp()}'
        with (logs/f'{who}.txt').open('wb') as log:
            readers.append(world.reader(who, [c.replace('{out}', str(out)) for c in command], log))
        state['readers'].append(dict(who=who, out=str(out), log=str(logs/f'{who}.txt')))
    store(world, state)
    say('記録しています。手順書のとおりに進めてください。この窓はそのままで大丈夫です。')
    ticks = stuck = 0
    left = Leftover(world, state)
    while world.pids(GAME) or launcher.poll() is None:
        left.step()
        stuck = stuck+1 if world.hung() else 0
        if stuck == 20:              # a minute
            say(HUNG)
        if ticks % 20 == 0:
            state['screen'] = world.screen('take').startswith('READY')  # expires after 120 s by itself
            world.lock('renew', WHO)
        ticks += 1
        world.sleep(3)
    for r in readers:
        try:
            r.wait(15)
        except subprocess.TimeoutExpired:
            r.kill()


def reasons(world, state):
    """What the launcher wrote about a start that failed."""
    began, out = datetime.fromisoformat(state['started']).timestamp(), []
    for name in ('preflight.log', 'garage-session.log'):
        p = world.mod/name
        try:
            if p.stat().st_mtime >= began:
                out += [l.strip()[:200] for l in p.read_text(encoding='utf-8', errors='replace').splitlines() if l.strip()][-6:]
        except OSError:
            pass
    return '\n理由の記録:\n  '+'\n  '.join(out) if out else ''


def finish(world, state):
    """Gives everything back and collects the results. Safe to call twice."""
    if load(world).get('status') == 'done':
        return Path(state['folder']) if state.get('folder') else None
    left, waited = Leftover(world, state), 0
    while running(world) and (waited < 90 or left.gone is not None):
        left.step()
        world.sleep()
        waited += 1
    fresh = sorted(folders(world)-set(state['before']))
    folder = world.addons/(fresh[-1] if fresh else f'hmd-{stamp()}-norecord')
    folder.mkdir(exist_ok=True)
    began = datetime.fromisoformat(state['started']).timestamp()
    for source in (world.addons/'AC6VR.log', world.mod/'offline/boot.log', world.mod/'offline/ReShade.log',
                   world.mod/'garage-session.log', world.mod/'preflight.log'):
        try:
            if source.exists() and source.stat().st_mtime >= began:  # an older one belongs to another run
                shutil.copy2(source, folder/source.name)
        except OSError as e:
            state.setdefault('not_copied', []).append(f'{source.name}: {e}')
    try:
        if state['locked']:
            code, out = world.lock('verify', WHO)
            state['verify'] = out if code == 0 else f'NG ({code}): {out}'
    except (OSError, subprocess.SubprocessError) as e:
        state['verify'] = f'NG (not compared): {e}'
    finally:                         # whatever happened above, other work must be able to go on
        if state['locked']:
            state['locked'] = bool(world.lock('release', WHO)[0])
        if state['paused']:
            world.heavy('resume')
            state['paused'] = False
    try:
        unlight(world)
    except OSError as e:
        state['missions_kept_aside'] = str(e)
    seat = world.addons/'AC6VR.seat.ini'
    try:                             # a session of 42r or before that the PC ended had put the seat aside: back, unless a new one was set in the headset
        if state.get('seat') and (world.addons/state['seat']).is_file() and not seat.exists():
            (world.addons/state['seat']).rename(seat)
            state['seat'] = ''
    except OSError as e:
        state['seat_kept_aside'] = str(e)
    if state.get('screen'):          # never give back a turn that is not ours
        world.screen('release')
    state.update(status='done', ended=datetime.now().isoformat(timespec='seconds'), folder=str(folder))
    store(world, state)
    (folder/'session.json').write_text(json.dumps(state, ensure_ascii=False, indent=1), encoding='utf-8')
    return folder


# ---- summary -----------------------------------------------------------------------------------

def table(path):
    try:
        with path.open(encoding='utf-8', newline='') as f:
            rows = list(csv.DictReader(f, delimiter='\t'))
    except OSError:
        return []
    # The last line of a game that was killed may be cut off.
    return [r for r in rows if None not in r and None not in r.values() and r['ms'].isdigit()]


def number(row, name):
    try:
        v = float(row[name])
        return v if math.isfinite(v) else None
    except (KeyError, ValueError):
        return None


def head(row):
    """Degrees right and up of the head, seen from the seat's own front."""
    q, s = [[number(row, f'{n}_q{a}') for a in 'xyzw'] for n in ('head', 'seat')]
    if None in q or None in s:
        return None
    x, y, z, w = -s[0], -s[1], -s[2], s[3]
    X, Y, Z, W = q
    rx, ry = w*X+x*W+y*Z-z*Y, w*Y-x*Z+y*W+z*X
    rz, rw = w*Z+x*Y-y*X+z*W, w*W-x*X-y*Y-z*Z
    fx, fy, fz = -2*(rx*rz+rw*ry), -2*(ry*rz-rw*rx), -(1-2*(rx*rx+ry*ry))   # forward is -z
    return math.degrees(math.atan2(fx, -fz)), math.degrees(math.asin(max(-1, min(1, fy))))


def clock(ms, first):
    s = max(0, (ms-first)//1000)
    return f'{s//60:02d}:{s % 60:02d}'


def coverage(folder):
    """What the markers' reader caught in a real mission (its own list, first time seen)."""
    try:
        readers = json.loads((folder/'session.json').read_text(encoding='utf-8'))['readers']
        out = next(r['out'] for r in readers if r['who'] == 'markers')
        return (Path(out)/'coverage.txt').read_text(encoding='utf-8').splitlines()
    except (OSError, ValueError, KeyError, StopIteration):
        return []


def hands(path, first):
    """What both hands did (hands.tsv, every frame), one line each. Read line by line: an hour is a hundred megabytes."""
    try:
        f = path.open(encoding='utf-8', newline='')
    except OSError:
        return []
    with f:
        rows = csv.reader(f, delimiter='\t')
        at = {n: i for i, n in enumerate(next(rows, []))}
        if not {'ms', 'L_is', 'R_ahead'} <= set(at):
            return []
        count, end = 0, 0
        hand = {s: dict(seen=0, held=0, from_=None, far=0., tilt=0., lost=0, was=0, let=[], keys=None, off=[]) for s in 'LR'}
        for r in rows:
            try:
                v = {n: float(r[i]) for n, i in at.items()}
            except (ValueError, IndexError):
                break   # the last line of a game that was killed
            step = min(100, v['ms']-end) if count else 0
            count, end = count+1, v['ms']
            for s, h in hand.items():
                bits = int(v[s+'_is'])
                seen, held = bits & 1, bits & 64
                place, turn = [v[f'{s}_{a}'] for a in 'xyz'], [v[f'{s}_q{a}'] for a in 'xyzw']
                h['seen'] += seen
                h['lost'] += bool(h['was'] & 1 and not seen)
                if held:
                    h['held'] += step
                    if not h['was'] & 64 and seen:
                        h['from_'] = place, turn
                    elif h['from_'] and seen:
                        h['far'] = max(h['far'], math.dist(place, h['from_'][0]))
                        h['tilt'] = max(h['tilt'], math.degrees(2*math.acos(min(1, abs(sum(map(lambda a, b: a*b, turn, h['from_'][1])))))))
                elif h['was'] & 64:
                    closed = v[s+'_fingers'] if v[s+'_fingers'] >= 0 else v[s+'_grip']
                    if closed >= .5:
                        h['let'].append(int(v['ms']))
                    h['from_'] = None
                if s+'_presses' in v:   # where the drawn fingertip was when something went in
                    if h['keys'] is not None and v[s+'_presses'] > h['keys'] and not held:
                        h['off'].append((1000*math.dist([v[f'{s}_t{a}'] for a in 'xyz'], [v[f'{s}_p{a}'] for a in 'xyz']), int(v['ms'])))
                    h['keys'] = v[s+'_presses']
                h['was'] = bits
    if not count:
        return []
    out = ['', f'両手の動き（hands.tsv、{count} 行。毎コマの位置・向き・握り）']
    for s, name in (('L', '左手'), ('R', '右手')):
        h = hand[s]
        out.append(f"  {name}: 見えていた {100*h['seen']/count:.0f}%、桿を握っていた {clock(int(h['held']), 0)}、握った所からの一番大きいずれ {100*h['far']:.0f} cm・"
                   f"傾き {h['tilt']:.0f} 度、追跡が切れた {h['lost']} 回")
        if h['let']:
            out.append(f"    指を閉じたまま桿が離れた {len(h['let'])} 回: "+' '.join(clock(t, first) for t in h['let'][:20]))
        if h['off']:
            far = sorted(h['off'], reverse=True)
            out.append(f"    押した {len(far)} 回。その時の、描いた指先から押した物の真ん中まで: 半分が {far[len(far)//2][0]:.0f} mm 以下、遠い順に "
                       +'、'.join(f'{d:.0f} mm（{clock(t, first)}）' for d, t in far[:6]))
    return out


def report(folder):
    """まとめ.txt, images-state.tsv and index.html from a recorded folder."""
    folder = Path(folder)
    rows, images = table(folder/'session.tsv'), table(folder/'images.tsv')
    images = [i for i in images if (folder/i['file']).exists()]
    log = folder/'AC6VR.log'
    log = log.read_text(encoding='utf-8', errors='replace').splitlines() if log.exists() else []
    text = [f'HMD の回のまとめ  {folder.name}', '']
    if way := how(log):
        text += [way, '']
    first = int(rows[0]['ms']) if rows else int(images[0]['ms']) if images else 0
    if rows:
        last = int(rows[-1]['ms'])
        text += [f'長さ {clock(last, first)}（分:秒。最初の記録の行から）', '', '場面の流れ']
        runs = []
        for r in rows:
            key = (int(r['stage']), r['flat'], r['cinema'], r['armed'])
            if not runs or runs[-1][0] != key:
                runs.append([key, int(r['ms']), int(r['ms'])])
            runs[-1][2] = int(r['ms'])
        long = [r for r in runs if r[2]-r[1] >= 1000]
        for (stage, flat, cinema, armed), a, b in long[:200]:
            extra = ''.join((' 平面' if flat == '1' else '', ' 映画の画面' if cinema == '1' else '', '' if armed == '1' else ' F8 切'))
            text.append(f'  {clock(a, first)}〜{clock(b, first)}  {STAGES.get(stage, stage)}{extra}')
        text.append(f'  （1 秒未満の切り替わり {len(runs)-len(long)} 回は省いた）')
    eyes = table(folder/'eyes.tsv')
    if eyes:
        text += ['', '左右の目の画角（ラジアン、左・右・上・下。模擬の値と比べる）']
        text += [f"  {'左目' if e['eye'] == 'L' else '右目'} {e['left']} {e['right']} {e['up']} {e['down']}" for e in eyes[:8]]
        slow = [(number(r, 'slowest_ms') or 0, int(r['ms'])) for r in rows]
        frames = sum(number(r, 'frames') or 0 for r in rows)
        seconds = max(.001, (last-first)/1000)
        text += ['', f'コマ: 平均 {frames/seconds:.1f} 枚/秒。0.1 秒ごとの一番長いコマが 25 ms を超えた回数 '
                 f'{sum(v > 25 for v, _ in slow)} / {len(slow)}、100 ms 超え {sum(v > 100 for v, _ in slow)}']
        for v, at in sorted(slow, reverse=True)[:5]:
            text.append(f'  {clock(at, first)}  {v:.0f} ms')
        for name, title in (('body', '胴体視点'), ('core_exterior', 'コアの外装'), ('near_fade', '近接フェード')):
            seen = {}
            for r in rows:
                seen[r[name]] = seen.get(r[name], 0)+1
            text.append(f'{title}: '+'、'.join(f'{k} {100*n/len(rows):.0f}%' for k, n in sorted(seen.items(), key=lambda i: -i[1])[:6]))
    else:
        text.append('状態の行（session.tsv）がない。両眼表示まで進まなかったか、記録が始まらなかった。')
    text += hands(folder/'hands.tsv', first)
    kinds = {k: sum(i['file'].startswith(k) for i in images) for k in ('eye-', 'hud-', 'menu-')}
    busiest = 0
    times = sorted(int(i['ms']) for i in images)
    for k, t in enumerate(times):
        busiest = max(busiest, bisect.bisect_left(times, t+1000)-k)
    text += ['', f"画像: 目 {kinds['eye-']}、HUD の板 {kinds['hud-']}、平面 {kinds['menu-']}。どの 1 秒でも多くて {busiest} 枚。"]

    at = [int(r['ms']) for r in rows]
    cards = []
    with (folder/'images-state.tsv').open('w', encoding='utf-8', newline='') as f:
        out = csv.writer(f, delimiter='\t', lineterminator='\n')
        out.writerow(['file', 'ms', 'time', 'stage', 'right_deg', 'up_deg', 'body', 'core_exterior', 'near_fade', 'buttons'])
        for i in images:
            ms = int(i['ms'])
            k = bisect.bisect_left(at, ms)
            near = min((rows[j] for j in (k-1, k) if 0 <= j < len(rows)), key=lambda r: abs(int(r['ms'])-ms), default=None)
            if near is not None and abs(int(near['ms'])-ms) > 1000:
                near = None
            turn = head(near) if near else None
            line = [i['file'], ms, clock(ms, first), near['stage'] if near else '-',
                    *([f'{v:.1f}' for v in turn] if turn else ['-', '-']),
                    *([near[n] for n in ('body', 'core_exterior', 'near_fade', 'buttons')] if near else ['-']*4)]
            out.writerow(line)
            if not i['file'].endswith('-R.jpg'):
                cards.append(line)
    text += ['', '各担当の行（AC6VR.log から。それぞれ最初の 40 行。全部は同じフォルダのログに）']
    for title, pattern in LINES:
        found = [s for s in log if re.search(pattern, s)]
        text += ['', f'■ {title}（{len(found)} 行）', *('  '+s[:240] for s in found[:40])]
    try:
        left = json.loads((folder/'session.json').read_text(encoding='utf-8')).get('left_behind')
    except (OSError, ValueError):
        left = None
    if left:
        text += ['', '■ ゲームの終わり方', f"  窓が消えた後もゲームが残っていたので、閉じた（{left['closed'] or '閉じられなかった'}）。",
                 f"  止まった場所の記録: {left.get('dump_failed') or left['dump']}"]
    seen = coverage(folder)
    if seen:
        text += ['', '■ 任務で記録できた種類（マーカーの読み取り係。- はまだ取れていない）', *('  '+s for s in seen if s.strip())]
    (folder/'まとめ.txt').write_text('\n'.join(text)+'\n', encoding='utf-8-sig')
    page = ['<!doctype html><meta charset="utf-8"><title>'+html.escape(folder.name)+'</title><style>'
            'body{background:#14181d;color:#dde;font:13px "Yu Gothic UI",sans-serif;margin:16px}'
            'main{display:grid;grid-template-columns:repeat(auto-fill,minmax(300px,1fr));gap:10px}'
            'img{width:100%;display:block}figure{margin:0;background:#1f262e}figcaption{padding:4px 6px}</style>'
            f'<h1>{html.escape(folder.name)}</h1><main>']
    for file, _, when, stage, right, up, body, core, fade, _ in cards:
        stage = STAGES.get(int(stage), stage) if stage.lstrip('-').isdigit() else '-'
        note = f'{when} {file} {stage} 右 {right}° 上 {up}° 外装 {core} フェード {fade} 胴体 {body}'
        page.append(f'<figure><a href="{file}"><img loading="lazy" src="{file}"></a><figcaption>{html.escape(note)}</figcaption></figure>')
    (folder/'index.html').write_text('\n'.join(page)+'</main>\n', encoding='utf-8')
    return dict(rows=len(rows), images=len(images), busiest=busiest, kinds=kinds)


def compared(verify):
    """What the comparison of the settings and the ordinary save says, in the user's words."""
    if not verify.startswith('NG'):
        return ''
    if '"config_restored": false' in verify or '"ordinary_unchanged": false' in verify:
        return '注意: 画質の設定か通常のセーブが、始める前と違います。このことを Claude に伝えてください。'
    return '画質の設定と通常のセーブの見比べは、今回はできませんでした。違いが見つかったわけではありません。Claude に伝えてください。'


def no_select():
    """A click into the black window must not hold it up (Windows' quick edit: a selection stops every output)."""
    try:
        kernel = ctypes.WinDLL('kernel32')
        kernel.GetStdHandle.restype = ctypes.c_void_p
        window, mode = ctypes.c_void_p(kernel.GetStdHandle(-10)), ctypes.c_uint32()
        if kernel.GetConsoleMode(window, ctypes.byref(mode)):
            kernel.SetConsoleMode(window, (mode.value | 0x80) & ~0x40)   # extended flags on, quick edit off
    except (AttributeError, OSError):
        pass


def session(world):
    say('AC6 VR の HMD 確認\n手順書: '+str(world.mod/'docs/hmd_check.md')+'\n')
    if world.powered:
        say('電源の入った操縦席から始めます（AC TEST も任務も）。起動の操作を試す時は HMD確認.cmd から。\n')
    state = begin(world)
    if state is None:
        return 1
    try:
        if not state.get('problem'):
            play(world, state)
    except KeyboardInterrupt:
        say('中断しました。ゲームが動いていれば、終わった後の片付けは裏で行います。')
        return 1
    say('\n終わりました。記録をまとめています…')
    folder = finish(world, state)
    result = report(folder)
    say(f"画像 {result['images']} 枚、状態 {result['rows']} 行を保存しました。\n{folder}")
    say(compared(state.get('verify', '')))
    say('\nこの窓は閉じて大丈夫です。Claude に「HMD の回が終わった」と伝えてください。')
    return 0 if not state.get('problem') else 1


def guard(world, pid):
    """Hidden helper: cleans up when the session's own console went away first."""
    while world.alive(pid):
        world.sleep(3)
    state = load(world)
    if state.get('status') != 'open':
        return 0
    left = Leftover(world, state)
    while running(world):
        if state['locked']:
            world.lock('renew', WHO)
        left.step()
        world.sleep(5)
    folder = finish(world, state)
    if folder:
        report(folder)
    return 0


def main(argv=None):
    cli = argparse.ArgumentParser(description='AC6VRMOD headset session')
    cli.add_argument('--report', type=Path)
    cli.add_argument('--approve', metavar='VERSION')
    cli.add_argument('--powered', action='store_true')
    cli.add_argument('--guard', type=int, help=argparse.SUPPRESS)
    options = cli.parse_args(argv)
    if options.report:
        say(json.dumps(report(options.report)))
        return 0
    world = World()
    if options.approve:
        approve(world, options.approve)
        say('cleared for the headset: '+cleared(world))
        return 0
    if options.guard:
        return guard(world, options.guard)
    no_select()
    world.powered = options.powered
    return session(world)


if __name__ == '__main__':
    sys.exit(main())
