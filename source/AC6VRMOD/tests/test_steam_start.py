"""What "Play" in Steam starts while the MOD is on or off (tools/SteamStart.cs, docs/launcher.md): the real programs, run in a
made-up game folder whose path has spaces. Nothing of the installed game, of Steam or of the player is touched, no window opens.
A power cut is played by killing the program between two steps. Windows only (csc of .NET 4), about 20 s."""
import ctypes
import concurrent.futures, hashlib, os, pathlib, shutil, subprocess, sys, tempfile, time

TOOLS = pathlib.Path(os.environ.get('AC6VR_TOOLS') or pathlib.Path(__file__).resolve().parents[1]/'tools')
CSC = pathlib.Path(os.environ['WINDIR'])/'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
REFS = ['System.Windows.Forms', 'System.Drawing', 'System.Numerics', 'System.Web.Extensions', 'System.IO.Compression', 'System.IO.Compression.FileSystem']
NAME = 'start_protected_game.exe'
KEPT, NEW, OLD = NAME+'.ac6vr-original', NAME+'.ac6vr-new', NAME+'.ac6vr-old'

# AC6VR.exe itself, but that its windows, Steam's links and the session with the game are written down instead.
HARNESS = r'''
using System; using System.Collections; using System.Diagnostics; using System.IO; using System.Reflection; using System.Text; using System.Threading;
static class Harness {
  const BindingFlags Any=BindingFlags.NonPublic|BindingFlags.Static;
  static readonly string log=Environment.GetEnvironmentVariable("FAKE_LOG");
  static string Given(string name) { return Environment.GetEnvironmentVariable("FAKE_"+name); }
  static void Say(string what) { File.AppendAllText(log,what.Replace("\r","").Replace("\n"," / ")+"\n",new UTF8Encoding(false)); }
  static void Set(Type of,string field,object value) { of.GetField(field,Any).SetValue(null,value); }
  static int Told(string start) {   // how many lines of the log begin so. Another program may be writing it
    int n=0;
    using(var f=new FileStream(log,FileMode.OpenOrCreate,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete)) using(var r=new StreamReader(f)) for(string l;(l=r.ReadLine())!=null;) if(l.StartsWith(start)) n++;
    return n;
  }
  [STAThread] static int Main(string[] a){
    string root=AppDomain.CurrentDomain.BaseDirectory;
    if(a.Length>0 && a[0].StartsWith("--session-")){
      Say("session "+a[0]);
      foreach(DictionaryEntry e in Environment.GetEnvironmentVariables()) if(((string)e.Key).StartsWith("AC6VR_")) Say("session env "+e.Key+"="+e.Value);
      if(Given("LAST")!=null) File.WriteAllText(Path.Combine(root,"AC6VR.last-start.txt"),Given("LAST").Replace("|","\r\n"),new UTF8Encoding(false));
      int before=Given("UNTIL")==null?0:Told(Given("UNTIL"));
      Thread.Sleep(int.Parse(Given("MS")??"300"));
      if(Given("UNTIL")!=null) { for(int i=0;i<300 && Told(Given("UNTIL"))==before;++i) Thread.Sleep(100); Thread.Sleep(1000); }   // what it waits for, then a second more: it may come only once
      if(Given("LINE")!=null) File.AppendAllText(Path.Combine(root,"offline","addons","AC6VR.log"),Given("LINE")+"\n");
      Say("session over");
      return int.Parse(Given("EXIT")??"0");
    }
    Set(typeof(Launcher),"Config",Path.Combine(root,"..","AppData","GraphicsConfig.xml"));   // never the player's own
    Set(typeof(Launcher),"player",(Func<uint>)delegate{ return 0; });
    Set(typeof(Launcher),"alarm",(Action<string>)delegate(string t){ Say("window "+t); });
    Set(typeof(Launcher),"instead",(Func<string,bool>)delegate(string t){ Say("question "+t);return Given("NO")==null; });
    Set(typeof(Launcher),"playing",(Func<bool>)delegate{ return Given("PLAYING")!=null; });
    Set(typeof(Launcher),"found",(Func<int>)delegate{ return Given("PLAYING")!=null?Process.GetCurrentProcess().Id:0; });
    Set(typeof(Launcher),"outside",(Func<bool,bool,string>)delegate{ return Given("OUTSIDE")??""; });      // Steam and the headset's software of this PC
    Set(typeof(Launcher),"data",(Action<System.Windows.Forms.Form,bool>)delegate(System.Windows.Forms.Form f,bool start){ Say("game data "+(f==null?"alone":"window")+(start?" start":"")); });
    if(Given("CHECK")!=null) Set(typeof(Launcher),"check",(Action)delegate{});
    Faults.NoHeadset=delegate{ return Given("FLAT")!=null; };      // not what this PC has
    Set(typeof(SteamSwitch),"known",Given("KNOWN").Split(','));
    Set(typeof(SteamSwitch),"open",(Action<string>)delegate(string t){ Say("open "+t); });
    Set(typeof(SteamSwitch),"step",(Action<string>)delegate(string t){ if(t==Given("CUT")) Process.GetCurrentProcess().Kill(); if("fail "+t==Given("CUT")) throw new IOException("made to fail"); });
    if(a.Length>0 && a[0]=="--do"){
      var o=new SteamSwitch(Path.GetFullPath(Path.Combine(root,"..","Game")),Path.Combine(root,"AC6VR.exe"),false);
      try { if(a[1]=="on") o.On(); if(a[1]=="off") o.Off();Say(a[1]+" "+o.Look()); return 0; } catch(IOException e) { Say(a[1]+" refused "+e.GetType().Name+" "+e.Message);return 1; }
    }
    if(a.Length>0 && a[0]=="--others"){   // start programs of another folder that end all the time: how often one is taken for this game
      string game=Path.GetFullPath(Path.Combine(root,"..","Game"));
      bool over=false;
      int ended=0, taken=0, looks=0;
      var makers=new Thread[3];
      for(int i=0;i<makers.Length;++i){
        var start=new ProcessStartInfo(Path.Combine(a[1],SteamSwitch.Name)){UseShellExecute=false,CreateNoWindow=true};
        start.EnvironmentVariables["FAKE_LOG"]=Path.Combine(a[1],"log"+i+".txt");start.EnvironmentVariables["FAKE_MS"]="10";
        makers[i]=new Thread((ThreadStart)delegate{ while(!Volatile.Read(ref over)) { using(var p=Process.Start(start)) p.WaitForExit(); Interlocked.Increment(ref ended); } });
        makers[i].Start();
      }
      for(var clock=Stopwatch.StartNew();clock.ElapsedMilliseconds<6000 || clock.ElapsedMilliseconds<45000 && (Volatile.Read(ref ended)<=20 || looks<=20);++looks) if(SteamSwitch.Starting(game)) taken++;
      Volatile.Write(ref over,true);
      foreach(var m in makers) m.Join();
      Say("others "+(ended>20 && looks>20?"enough":"too few: "+ended+" ended, "+looks+" looks")+", taken "+taken);
      return 0;
    }
    if(a.Length>0 && a[0]=="--follow"){   // the window, open while a game runs for 100 s and ends: what it says then. FAKE_WORKER: with the MOD
      bool runs=false;
      Set(typeof(Launcher),"playing",(Func<bool>)delegate{ return runs; });
      Set(typeof(Launcher),"worker",(Func<bool>)delegate{ return runs && Given("WORKER")!=null; });
      Set(typeof(Launcher),"found",(Func<int>)delegate{ return Process.GetCurrentProcess().Id; });
      using(var w=(IDisposable)Activator.CreateInstance(typeof(Launcher),BindingFlags.NonPublic|BindingFlags.Instance,null,new object[]{false},null)) {
        var follow=typeof(Launcher).GetMethod("Follow",BindingFlags.NonPublic|BindingFlags.Instance,null,Type.EmptyTypes,null);
        var state=(System.Windows.Forms.Control)typeof(Launcher).GetField("state",BindingFlags.NonPublic|BindingFlags.Instance).GetValue(w);
        runs=true;
        for(int i=0;i<100;++i) follow.Invoke(w,null);
        Say("running "+state.Text);
        runs=false;
        follow.Invoke(w,null);
        Say("ended "+state.Text);
      }
      return 0;
    }
    if(a.Length>0 && a[0]=="--window"){   // the program's window, made but never shown: what it does when it opens, and what it says
      using(var w=(IDisposable)Activator.CreateInstance(typeof(Launcher),BindingFlags.NonPublic|BindingFlags.Instance,null,new object[]{false},null)) for(int i=0;i<a.Length;++i) {        // and what it says after each press of "MOD on" or "MOD off"
        if(i>0) ((Pick)typeof(Launcher).GetField("mode",BindingFlags.NonPublic|BindingFlags.Instance).GetValue(w)).Checked=a[i]=="on";
        foreach(string f in new[]{"fromSteam","normal","state"}) { var c=(System.Windows.Forms.Control)typeof(Launcher).GetField(f,BindingFlags.NonPublic|BindingFlags.Instance).GetValue(w);Say(f+" "+c.Text); }
        }
      return 0;
    }
    return (int)typeof(Launcher).GetMethod("Main",Any).Invoke(null,new object[]{a});
  }
}'''
# The game's own start program: writes down how it was started, and lives on for a while.
ORIGINAL = r'''
using System; using System.Collections; using System.IO; using System.Text; using System.Threading;
static class Original { static int Main(){
  string log=Environment.GetEnvironmentVariable("FAKE_LOG"), o="original "+Environment.CommandLine+"\noriginal in "+Environment.CurrentDirectory+"\n";
  foreach(DictionaryEntry e in Environment.GetEnvironmentVariables()) if(((string)e.Key).StartsWith("AC6VR_")) o+="original env "+e.Key+"\n";
  File.AppendAllText(log,o,new UTF8Encoding(false)); Thread.Sleep(int.Parse(Environment.GetEnvironmentVariable("FAKE_MS")??"300")); return 0; } }'''


def csc(work, name, main, text, *files):
    source = work/(name+'.cs')
    source.write_text(text, encoding='utf-8')
    subprocess.run([str(CSC), '/nologo', '/target:winexe', '/platform:x64', '/codepage:65001', f'/main:{main}', *[f'/reference:{r}.dll' for r in REFS],
                    f'/out:{work/(name+".exe")}', str(source), *map(str, files)], check=True)

class World:
    """A game folder with the MOD beside it."""
    def __init__(self, work, name, choices='MOD=1\nLANGUAGE=en\n'):
        self.base = work/'worlds'/name/'steamapps/common/ARMORED CORE VI'
        self.game, self.mod, self.log = self.base/'Game', self.base/'AC6VRMOD', work/'worlds'/name/'log.txt'
        self.tmp = work/'worlds'/name/'tmp'
        for d in (self.game, self.mod/'offline/addons', self.base/'AppData', self.tmp): d.mkdir(parents=True)
        (self.mod/'offline/addons/cockpit.ac6mesh').write_bytes(b'')
        shutil.copy(work/'harness.exe', self.mod/'AC6VR.exe')
        shutil.copy(work/'original.exe', self.game/NAME)
        os.utime(self.game/NAME, (1700000000, 1700000000))
        (self.game/'armoredcore6.exe').write_bytes(b'the game')
        (self.mod/'AC6VR.launcher.ini').write_text(choices)
        self.genuine = (self.game/NAME).read_bytes()
        self.first = self.shot()
        self.known = hashlib.sha256(self.genuine).hexdigest().upper()
    def shot(self):
        end = time.monotonic()+5
        while True:
            try: return {p.name: (p.stat().st_size, hashlib.sha256(p.read_bytes()).hexdigest(), p.stat().st_mtime_ns) for p in self.game.iterdir()}
            except FileNotFoundError: time.sleep(.02)       # the copy's own file went away between the list and the look: the folder changed, look again
            except PermissionError:                         # or it is just going away: still in the list, but refused. One that stays refused is a fault
                if time.monotonic() > end: raise
                time.sleep(.02)
    def start(self, exe, tail='', **env):
        e = {k: v for k, v in os.environ.items() if not k.startswith(('AC6VR_', 'FAKE_'))}
        e.update(FAKE_LOG=str(self.log), FAKE_KNOWN=self.known, TMP=str(self.tmp), TEMP=str(self.tmp), **{'FAKE_'+k: str(v) for k, v in env.items()})
        before = len(self.said())
        self.began = time.monotonic()
        # One string, as Steam passes it: the quotation marks must arrive as they are.
        self.code = subprocess.Popen(f'"{exe}" {tail}'.rstrip(), cwd=self.game, env=e, creationflags=0x08000000).wait(60)
        self.took = time.monotonic()-self.began
        return self.said()[before:]
    def said(self): return self.log.read_text(encoding='utf-8').splitlines() if self.log.exists() else []
    def do(self, what, **env): return self.start(self.mod/'AC6VR.exe', '--do '+what, **env)
    def play(self, tail='-a "b  c"', **env): return self.start(self.game/NAME, tail, **env)
    def settled(self, wanted, wait=8):
        """The folder, once the copy's own file is gone too."""
        end = time.monotonic()+wait
        while self.shot() != wanted and time.monotonic() < end: time.sleep(.1)
        return self.shot() == wanted
    def place(self):
        """What stands in the place: 'original', 'copy' or something wrong."""
        if not (self.game/NAME).exists(): return 'NOTHING'
        now = (self.game/NAME).read_bytes()
        return 'original' if now == self.genuine else 'copy' if b'AC6VR stands here' in now[-300:] and now.startswith((self.mod/'AC6VR.exe').read_bytes() if (self.mod/'AC6VR.exe').exists() else b'MZ') else 'WRONG'
    def normal(self, said):
        """The original was started exactly as Steam asked."""
        return [s for s in said if s.startswith('original')] == [f'original "{self.game/NAME}" -a "b  c"', f'original in {self.game}']


def on_off(w, need):
    need(w.do('on') == ['on On'] and w.place() == 'copy' and set(w.shot()) == {*w.first, KEPT}, 'on: the copy in the place, the original beside it, nothing else')
    need(w.shot()[KEPT] == w.first[NAME], 'the kept original: same bytes, same date')
    there = w.shot()
    need(w.do('on') == ['on On'] and w.shot() == there, 'on twice changes nothing')
    need(w.do('off') == ['off Normal'] and w.shot() == w.first, 'off: every file as before, byte for byte')
    need(w.do('off') == ['off Normal'] and w.shot() == w.first, 'off twice changes nothing')
def other_mods(w, need):
    """Other mods from Steam, with the window never opened: on at first, so that a loader in the folder Game is let through. Switched off, it is refused, with the way out in the reason."""
    ini, file = w.mod/'AC6VR.mods.ini', w.game/'dinput8.dll'
    w.do('on'); file.write_bytes(b'')
    said = w.play()
    need(said[0].startswith('question') and 'me3.exe' in said[0], 'a file of the MOD that is missing comes first')
    parts = {n: b'x' for n in ('me3/bin/me3.exe', 'me3/bin/me3_mod_host.dll', 'me3/bin/me3-launcher.exe', 'AC6VRBoot.dll', 'addons/AC6VR.addon64', 'ReShade64.dll')}
    parts.update({'ReShade.ini': b'[ADDON]\r\nAddonPath=.\\addons\r\n', 'offline.me3': (TOOLS/'offline.me3').read_bytes()})
    for n, data in parts.items(): (w.mod/'offline'/n).parent.mkdir(parents=True, exist_ok=True); (w.mod/'offline'/n).write_bytes(data)
    ini.write_text('MODS=0\nFROM=\n'); w.do('on'); said = w.play()
    need(said[0].startswith('question') and 'dinput8.dll' in said[0] and 'Other mods' in said[0], 'off: refused, and it says that they can be used together')
    ini.unlink(); w.do('on'); said = w.play()
    need(not any('dinput8.dll' in s for s in said) and 'version' in said[0] and not ini.exists(), 'at first: let through, and the next check is asked')
    (w.base/'Mods').mkdir(); (w.base/'Mods/broken.me3').write_text('[['); w.do('on'); said = w.play()
    need(not any('broken.me3' in s for s in said) and 'version' in said[0], 'at first: a damaged one that nobody chose does not stop the start')
    ini.write_text('MODS=1\nFROM='+str(w.base/'Mods/broken.me3')+'\n'); w.do('on'); said = w.play()
    need('broken.me3' in said[0] and str(w.base) not in said[0], 'on: a damaged one that was chosen does'); ini.unlink()
    (w.game/'dxgi.dll').write_bytes(b''); w.do('on'); said = w.play()      # still without a choice
    need('dxgi.dll' in said[0] and 'dinput8.dll' not in said[0] and 'Other mods' not in said[0], 'on: one that draws is still refused'); (w.game/'dxgi.dll').unlink()
    ini.write_text('MODS=1\nFROM='+str(w.base/'gone.me3')+'\n'); w.do('on'); said = w.play()
    need('gone.me3' in said[0] and str(w.base) not in said[0], 'on: what was chosen is gone, and it is said by its name')
def first_time(w, need):
    """Opened for the first time: the mod is on without a press. What the player chooses then stays."""
    ini, settings = w.mod/'AC6VR.launcher.ini', w.mod/'AC6VR.cockpit.ini'
    ini.unlink()
    said = w.start(w.mod/'AC6VR.exe', '--window', CHECK=1)
    need(w.place() == 'copy' and set(w.shot()) == {*w.first, KEPT} and w.shot()[KEPT] == w.first[NAME], 'the first opening: on, the original kept beside the copy')
    need(not settings.exists(), 'with a headset\'s software on the PC: nothing is chosen for the player')
    need('session --session-replay-hd-hud' in w.play(CHECK=1), 'Play in Steam: the session with the mod')
    w.start(w.mod/'AC6VR.exe', '--window off', CHECK=1)
    need(w.shot() == w.first and 'MOD=0' in ini.read_text(), 'MOD off: every file as before, byte for byte')
    w.start(w.mod/'AC6VR.exe', '--window', CHECK=1)
    need(w.shot() == w.first and 'MOD=0' in ini.read_text(), 'opened again: it stays off')
    ini.unlink()
    w.start(w.mod/'AC6VR.exe', '--window', CHECK=1, FLAT=1)
    need(settings.read_text() == 'DISPLAY=1\n', 'without a headset\'s software: on the monitor')
    said = w.play(CHECK=1)
    need('session --session-replay-hud' in said and 'session env AC6VR_DISPLAY=1' in said, 'and Play in Steam does the same')
    settings.write_text('VIEW=1\n'); w.start(w.mod/'AC6VR.exe', '--window off', CHECK=1, FLAT=1)
    need(settings.read_text() == 'VIEW=1\n' and w.shot() == w.first, 'settings that are there already stay as they are')
def with_mod(w, need):
    w.do('on')
    (w.mod/'AC6VR.cockpit.ini').write_text('BODY=1\nVIEW=1\nHITS=0\n')
    there = w.shot()
    said = w.play(CHECK=1, MS=2500, LAST='AT=2026-12-23 15:00|MODE=vr|END=ok|STAGE=4|PAIRS=9|REASON=')
    need('session --session-replay-hd-hud' in said and said[-1] == 'session over' and w.code == 0, 'Play with the MOD on: the session of the button, and there until it ends')
    need(said.count('game data alone start') == 1 and said.index('game data alone start') < said.index('session --session-replay-hd-hud'), 'what the MOD takes from the game comes before the session')
    need(all(f'session env AC6VR_{v}' in said for v in ('COCKPIT=1', 'BODY=1', 'VIEW=1', 'HITS=1', 'FILTER=1')), 'with the player\'s settings')
    need(not any(s.startswith(('original', 'window', 'question')) for s in said) and w.shot() == there, 'the anti-cheat\'s program is not started, no window')
def mod_off_elsewhere(w, need):
    w.do('on')
    (w.mod/'AC6VR.launcher.ini').write_text('MOD=0\n')
    said = w.play(MS=20000)
    need(w.normal(said) and not any(s.startswith(('session', 'window', 'question', 'game data')) for s in said) and w.took < 15, f'off in the file only: the normal start, and the copy is gone while the game goes on ({w.took:.1f} s)')
    need(w.settled(w.first), 'and the folder is as before')
def folder_gone(w, need):
    w.do('on')
    shutil.rmtree(w.mod)
    said = w.play()
    need(w.normal(said) and len(said) == 2 and w.code == 0, 'the MOD\'s folder deleted: the normal start, without a word')
    need(w.settled(w.first), 'and the folder is as before')
    need(w.normal(w.play()) and w.shot() == w.first, 'the next Play is the game\'s own')
def program_broken(w, need):
    w.do('on')
    (w.mod/'AC6VR.exe').write_bytes((w.mod/'AC6VR.exe').read_bytes()[:3000])
    there = w.shot()
    said = w.play(NO=1)
    need(len(said) == 1 and said[0].startswith('question AC6VR.exe') and w.code == 1 and w.shot() == there, 'AC6VR.exe damaged: a question, and no means no')
    said = w.play()
    need(w.normal(said) and w.settled(w.first), 'yes: the normal start, and the folder is as before')
def install_broken(w, need):
    w.do('on')
    said = w.play()
    need('me3.exe' in said[0] and said[0].startswith('question') and w.normal(said) and w.settled(w.first), 'a file of the MOD is missing: the reason, then the normal start')
def not_started(w, need):
    w.do('on')
    said = w.play(CHECK=1, EXIT=1, LAST='AT=2026-12-23 15:00|MODE=vr|END=failed|STAGE=0|PAIRS=0|REASON=me3 ended with 1')
    need(any(s.startswith('question') and 'me3 ended with 1' in s for s in said) and w.normal(said) and w.settled(w.first), 'the game did not start with the MOD: the reason, then the normal start')
def no_headset(w, need):
    w.do('on')
    log = w.mod/'offline/addons/AC6VR.log'
    log.write_text('1 | ERROR | AC6 and headset are using different GPUs\n')
    said = w.play(CHECK=1, MS=3000, UNTIL='window', LAST='AT=2026-12-23 15:00|MODE=vr|END=running|STAGE=-2|PAIRS=0|REASON=')
    need(sum(s.startswith('window AC6 and the headset are on different graphics cards') for s in said) == 1 and w.code == 0, 'a headset that cannot be used: the cause, once')
    log.write_text('1 | ERROR | OpenXR xrGetSystem result=-35\n')
    for _ in range(3):      # after 15 s the message is right (Trouble.Alone): a run that took 15 s for its 8 says nothing
        said = w.play(CHECK=1, MS=8000, LAST='AT=2026-12-23 15:00|MODE=vr|END=running|STAGE=5|PAIRS=0|REASON=')
        if w.took < 15: break
    need(w.took < 15 and not any(s.startswith('window') for s in said), f'a few seconds without a headset: no message ({w.took:.0f} s)')
    said = w.play(CHECK=1, MS=22000, UNTIL='window', LAST='AT=2026-12-23 15:00|MODE=vr|END=running|STAGE=5|PAIRS=0|REASON=')
    need(sum(s.startswith(('window No headset was found', 'window SteamVR is not running', 'window No VR software')) for s in said) == 1 and said[-1] == 'session over' and w.code == 0 and w.place() == 'copy', 'no headset: told once, the game goes on')
def driver_stopped(w, need):
    w.do('on')
    (w.mod/'offline/addons/AC6VR.log').write_text('1 | INFO | x\n')
    said = w.play(CHECK=1, LAST='AT=2026-12-23 15:00|MODE=vr|END=failed|STAGE=4|PAIRS=9|REASON=me3 stopped', LINE='2 | ERROR | DEVICE REMOVED reason=887a0006')
    need([s for s in said if s.startswith(('window', 'question'))] == ['window The graphics driver stopped. Update it, and undo any overclocking.'], 'the graphics driver stops and the game goes down at once: the cause')
def no_steam(w, need):
    w.do('on')
    said = w.play(CHECK=1, OUTSIDE='No VR software is set')
    need(said[0].startswith('question') and 'No VR software is set' in said[0] and not any(s.startswith('session') for s in said) and w.normal(said), 'no VR software on this PC: the reason, then the normal start')
def running_already(w, need):
    w.do('on')
    said = w.play(PLAYING=1)
    need(len(said) == 1 and said[0].startswith('window AC6 is') and w.code == 1 and w.place() == 'copy', 'the game runs already: told, nothing started, nothing changed')
def cut(step, how):
    def one(w, need):
        """The power goes between two steps of the change."""
        if how == 'on':
            w.do('on', CUT=step)
            need(w.place() in ('original', 'copy'), f'cut at "{step}" of on: {w.place()} in the place')
            if w.place() == 'copy': need(w.shot()[KEPT] == w.first[NAME], 'and the original is kept')
            need(w.do('on') == ['on On'] and w.place() == 'copy' and set(w.shot()) == {*w.first, KEPT}, 'on again: complete')
        else:
            w.do('on')
            (w.mod/'AC6VR.launcher.ini').write_text('MOD=0\n')
            if how == 'off': w.do('off', CUT=step)
            else: w.play(CUT=step)
            need(w.place() in ('original', 'copy'), f'cut at "{step}" of {how}: {w.place()} in the place')
            if w.place() == 'copy': need(w.shot()[KEPT] == w.first[NAME], 'and the original is kept')
            need(w.normal(w.play()), 'the next Play: the normal start')
        need(w.do('off') == ['off Normal'] and w.shot() == w.first, 'off: as before')
    return one
def fails(w, need):
    for step in ('kept', 'written'):
        need('refused IOException made to fail' in w.do('on', CUT='fail '+step)[0] and w.place() == 'original', f'on fails at "{step}": the original stays')
        need(w.do('off') == ['off Normal'] and w.shot() == w.first, 'off: as before')
def kept_broken(w, need):
    w.do('on')
    for what in ('damaged', 'missing'):
        if what == 'damaged': (w.game/KEPT).write_bytes(w.genuine[:-7])
        else: (w.game/KEPT).unlink()
        there = w.shot()
        need(all('refused AskSteam' in w.do(k)[0] for k in ('on', 'off')) and w.shot() == there, f'the kept original is {what}: on and off refuse, nothing changes')
        (w.mod/'AC6VR.launcher.ini').write_text('MOD=0\n')
        said = w.play()
        need(len(said) == 2 and said[0].startswith('window') and said[1] == 'open steam://validate/1888160' and w.code == 1, 'Play: Steam is asked for the original')
        (w.mod/'AC6VR.launcher.ini').write_text('MOD=1\n')
    # Steam brings it.
    (w.game/NAME).write_bytes(w.genuine); os.utime(w.game/NAME, (1700000000, 1700000000))
    need(w.do('off') == ['off Normal'] and w.shot() == w.first, 'after Steam: as before')
def updated(w, need):
    w.do('on')
    other = w.genuine+b'a newer one'
    w.known += ','+hashlib.sha256(other).hexdigest().upper()
    (w.game/(NAME+'.steam')).write_bytes(other); os.replace(w.game/(NAME+'.steam'), w.game/NAME)
    need(w.do('look') == ['look Stale'], 'Steam updated the program: noticed')
    w.genuine = other; w.first = {**w.first, NAME: w.shot()[NAME]}
    need(w.do('on') == ['on On'] and w.shot()[KEPT] == w.first[NAME], 'on again: the new original is kept, not the old one')
    need(w.do('off') == ['off Normal'] and w.shot() == w.first, 'off: the new original')
    w.do('on')
    (w.game/(NAME+'.steam')).write_bytes(other); os.replace(w.game/(NAME+'.steam'), w.game/NAME)
    os.utime(w.game/NAME, ns=(0, w.first[NAME][2]))
    need(w.do('off') == ['off Normal'] and w.shot() == w.first, 'off right after an update: nothing of ours stays')
def verified(w, need):
    """Steam's check of the files puts the same original back, over the copy, while the MOD is on."""
    for turn in (1, 2):
        w.do('on')
        (w.game/(NAME+'.steam')).write_bytes(w.genuine); os.replace(w.game/(NAME+'.steam'), w.game/NAME)
        os.utime(w.game/NAME, ns=(0, w.first[NAME][2]))
        need(w.do('look') == ['look Stale'], f'verified by Steam ({turn}): noticed')
        need(w.do('on') == ['on On'] and w.place() == 'copy' and w.shot()[KEPT] == w.first[NAME], f'on again ({turn}): the copy in the place, the original kept')
        need(w.do('off') == ['off Normal'] and w.shot() == w.first, f'off ({turn}): every file as before, byte for byte')
def in_use(w, need):
    """Another program holds a file open and lets nobody else have it."""
    k = ctypes.WinDLL('kernel32', use_last_error=True); k.CreateFileW.restype = ctypes.c_void_p
    def held(path):
        h = k.CreateFileW(str(path), 0x80000000, 0, None, 3, 0, None)
        assert h not in (None, ctypes.c_void_p(-1).value), path
        return ctypes.c_void_p(h)
    lock = held(w.game/NAME)
    said = w.do('on')
    k.CloseHandle(lock)
    need('refused' in said[0] and w.place() == 'original' and w.shot() == w.first, 'on while the original is in use: refused, every file as before')
    need(w.do('on') == ['on On'], 'let go: on')
    for name in (NAME, KEPT):
        there = w.shot()
        lock = held(w.game/name)
        said = w.do('off')
        k.CloseHandle(lock)
        now = w.shot()
        whole = w.first[NAME] in (now.get(NAME), now.get(KEPT))
        need(whole and ('refused' in said[0] and now == there or said == ['off Normal'] and now[NAME] == w.first[NAME]), f'off while {"the copy" if name == NAME else "the kept original"} is in use: the original is there, {said[0][:12]}')
        need(w.do('off') == ['off Normal'] and w.shot() == w.first, 'let go, off: every file as before, byte for byte')
        w.do('on')
def normal_starting(w, need):
    """The normal game between Play and its own program: only Steam's start program runs, and its file must stay what it was."""
    there = w.shot()
    e = {k: v for k, v in os.environ.items() if not k.startswith(('AC6VR_', 'FAKE_'))}
    e.update(FAKE_LOG=str(w.log), FAKE_MS='150000')      # until it is ended below: the two looks may take a minute each
    game = subprocess.Popen(f'"{w.game/NAME}"', cwd=w.game, env=e, creationflags=0x08000000)
    try:
        for _ in range(50):
            if w.said(): break
            time.sleep(.1)
        said = w.start(w.mod/'AC6VR.exe', '--window', CHECK=1)
        need('normal AC6 is running.' in said and w.shot() == there, 'the window opens while the normal game starts: nothing is changed')
        need('refused IOException' in w.do('on')[0] and w.shot() == there, 'and a switch at that moment is refused by the file itself')
    finally: game.kill(); game.wait()
    need(w.do('on') == ['on On'] and w.place() == 'copy', 'after it: on')
def others_ending(w, need):
    """Another game's start program ends just now: this game does not run."""
    other = w.tmp/'other'; other.mkdir(); shutil.copy(w.game/NAME, other/NAME)
    said = w.start(w.mod/'AC6VR.exe', f'--others "{other}"')
    need(said == ['others enough, taken 0'], f'start programs of another folder, ending all the time: none is taken for this game ({said[-1] if said else "nothing said"})')
def new_save(w, need):
    """The save of the mod (205): a new one at first, a copy only when that was chosen, and one that is there stays. The normal save is only read."""
    note, player = w.mod/'AC6VR.new-save.txt', w.base/'AppData/76561197960265735'
    w.do('on')
    said = w.play(CHECK=1)
    need('session --session-replay-hd-hud' in said and len(note.read_text().strip()) == 16 and not any(s.startswith(('window', 'question')) for s in said), 'no save on the PC: the session starts, and that the save begins as a new one is written down')
    player.mkdir(); (player/'AC60000.sl2').write_bytes(b'a save')
    ini = w.mod/'AC6VR.launcher.ini'; keep = ini.read_bytes() if ini.exists() else None
    files = lambda: {p.name: p.read_bytes() for p in player.iterdir()}
    said = w.play(CHECK=1, OUTSIDE='A part is missing: AC6VRBoot.dll', NO=1)
    need(not any(s.startswith('session') for s in said) and files() == {'AC60000.sl2': b'a save'}, f'the part that guards the save is missing: no start, and nothing is put beside the save ({said})')
    (w.mod/'AC6VR.last-start.txt').unlink(missing_ok=True)      # the session of this test is a stand-in and does not write its own
    for _ in range(2): need('session --session-replay-hd-hud' in w.play(CHECK=1) and note.exists() and files() == {'AC60000.sl2': b'a save', 'AC60000.ac6vr': b''}, 'a normal save and none of the mod: a new one begins, the normal one is not copied')
    ini.write_text('MOD=1\nSAVE=copy\n')
    need('session --session-replay-hd-hud' in w.play(CHECK=1) and not note.exists() and files() == {'AC60000.sl2': b'a save', 'AC60000.ac6vr': b'a save'} and 'SAVE=new' in ini.read_text(), 'chosen in the window: copied at the next start, once')
    (player/'AC60000.sl2').write_bytes(b'further on'); (player/'AC60000.ac6vr').write_bytes(b'played')
    for said in ('SAVE=copy', 'SAVE=new'):
        ini.write_text(f'MOD=1\n{said}\n'); need('session --session-replay-hd-hud' in w.play(CHECK=1) and not note.exists() and files() == {'AC60000.sl2': b'further on', 'AC60000.ac6vr': b'played'}, f'{said}, and the mod has a save: nothing in the folder is touched')
    shutil.rmtree(player); player.mkdir(); ini.write_text('MOD=1\nSAVE=copy\n'); said = w.play(CHECK=1)
    need(not any(s.startswith('session') for s in said) and files() == {} and not note.exists(), f'to be copied, and there is none: it says so and does not start ({said})')
    ini.unlink() if keep is None else ini.write_bytes(keep)
def options_back(w, need):
    """A session with the MOD was cut off: its graphics options must not stay for the normal game that Play goes on to."""
    before = '<config><Antialiasing>HIGH</Antialiasing><ScreenMode>FULLSCREEN</ScreenMode></config>'.encode('utf-16')
    config = w.base/'AppData/GraphicsConfig.xml'
    kept = config.with_name(config.name+'.ac6vr-original')
    for how in ('off in the file', 'yes to the question', 'folder gone', 'the game runs'):
        w.do('on')
        config.write_bytes(before.decode('utf-16').replace('HIGH', 'DISABLE').encode('utf-16')); kept.write_bytes(before)
        (w.mod/'AC6VR.launcher.ini').write_text('MOD=0\n' if how in ('off in the file', 'the game runs') else 'MOD=1\n')
        if how == 'folder gone': shutil.move(w.mod, w.base/'gone')
        said = w.play(**({'PLAYING': 1} if how == 'the game runs' else {}))
        if how == 'folder gone': shutil.move(w.base/'gone', w.mod)
        if how == 'the game runs': need(kept.exists(), 'not while a game runs')
        else: need(w.normal(said) and config.read_bytes() == before and not kept.exists(), f'{how}: the normal start, with the player\'s own graphics options')
        w.settled(w.first)
        for f in (config, kept): f.unlink(missing_ok=True)
def unknown_game(w, need):
    """Steam has updated the game, and the MOD does not know the new one: nothing of the MOD waits in the folder."""
    w.do('on')
    (w.game/(NAME+'.steam')).write_bytes(w.genuine); os.replace(w.game/(NAME+'.steam'), w.game/NAME)
    os.utime(w.game/NAME, ns=(0, w.first[NAME][2]))
    said = w.start(w.mod/'AC6VR.exe', '--window')      # the check of the made-up folder fails: files of the MOD are missing
    need(said[0].startswith('fromSteam The game cannot be started with the mod.') and 'me3.exe' in said[0] and w.shot() == w.first, 'the reason in the window, and the folder as Steam made it')
    said = [s for s in w.start(w.mod/'AC6VR.exe', '--window off on off') if s.startswith('fromSteam')]
    need(['cannot be started' in s for s in said] == [True, False, True, False] and 'starts the normal game too' in said[1] and w.shot() == w.first, 'pressing MOD off and on: the window tells what came of this press, not of the one before')
    said = w.start(w.mod/'AC6VR.exe', '--window on off', CHECK=1)
    need(any('is changed' in s or 'Changed in the game' in s for s in said) and 'game data window' in said and w.shot() == w.first, 'pressing MOD on where it can start: the data from the game, then off again leaves nothing')
    w.do('on'); (w.game/'armoredcore6.exe').unlink()
    said = w.start(w.mod/'AC6VR.exe', '--window')
    need(said[0].startswith('fromSteam armoredcore6.exe is missing in the folder "Game".'), 'the game itself is gone, as while Steam updates it: told to wait, not that the folder is in the wrong place')
def window_open(w, need):
    """The window stays open while the game is started from Steam."""
    record = w.mod/'AC6VR.last-start.txt'
    before = 'AT=2026-12-22 15:00\r\nMODE=vr\r\nEND=failed\r\nSTAGE=0\r\nPAIRS=0\r\nREASON=me3 ended with 1\r\n'
    for ini, words in (('MOD=0\nLANGUAGE=en\n', 'AC6 is running (MOD off).'), ('MOD=1\nLANGUAGE=en\n', 'AC6 is running without the mod. Close it and start it again to play with the mod.')):
        (w.mod/'AC6VR.launcher.ini').write_text(ini); record.write_text(before); os.utime(record, (1700000000, 1700000000))
        said = w.start(w.mod/'AC6VR.exe', '--follow', CHECK=1)
        need([s for s in said if s.startswith('running')] == ['running '+words], f'the normal game, the window open: said to be that, also after 100 s ({words[:26]})')
        need(not any('me3 ended' in s or 'stopped early' in s for s in said if s.startswith('ended')), 'and after it nothing about an earlier start with the MOD')
    said = w.start(w.mod/'AC6VR.exe', '--follow', CHECK=1, WORKER=1)
    need(any(s.startswith('running The mod did not start.') for s in said) and any(s.startswith('ended') and 'me3 ended with 1' in s for s in said), 'a game with the MOD whose add-on says nothing for 100 s: told')
def cannot_open(w, need):
    """An antivirus or an update holds the files: the window opens all the same and says why."""
    addon = w.mod/'offline/addons/AC6VR.addon64'
    addon.write_bytes(b'x')
    k = ctypes.WinDLL('kernel32', use_last_error=True); k.CreateFileW.restype = ctypes.c_void_p
    for ini in ('MOD=0\nLANGUAGE=en\n', 'MOD=1\nLANGUAGE=en\n'):
        (w.mod/'AC6VR.launcher.ini').write_text(ini)
        there = w.shot()
        locks = [ctypes.c_void_p(k.CreateFileW(str(p), 0x80000000, 0, None, 3, 0, None)) for p in (addon, w.game/NAME)]
        assert all(l.value != ctypes.c_void_p(-1).value for l in locks)
        said = w.start(w.mod/'AC6VR.exe', '--window', CHECK=1)
        for l in locks: k.CloseHandle(l)
        need(w.code == 0 and any(s.startswith('fromSteam') and len(s) > 20 for s in said) and any(s.startswith('normal The normal game could not be checked') for s in said) and w.shot() == there, 'files that cannot be opened: the window opens and says so, nothing is changed')
def new_program(w, need):
    w.do('on')
    (w.mod/'AC6VR.exe').write_bytes((w.mod/'AC6VR.exe').read_bytes()+b'a newer version')
    need(w.do('look') == ['look Outdated'] and w.do('on') == ['on On'] and w.place() == 'copy' and w.shot()[KEPT] == w.first[NAME], 'a new version of the MOD: only the copy changes')
    need(w.do('off') == ['off Normal'] and w.shot() == w.first, 'off: as before')
def foreign(w, need):
    (w.game/NAME).write_bytes(b'another tool')
    there = w.shot()
    need('refused AskSteam' in w.do('on')[0] and 'refused AskSteam' in w.do('off')[0] and w.shot() == there, 'a program of another tool: left alone')
def signature(w, need):
    real = pathlib.Path(__file__).resolve().parents[2]/'Game'/NAME
    real = pathlib.Path(os.environ.get('AC6VR_REAL_START') or real)
    if not real.is_file(): return need(True, 'signature: SKIPPED, no installed game beside this folder')
    # A copy of the game's own program, only looked at, never started.
    shutil.copy2(real, w.game/NAME); w.genuine = real.read_bytes(); first = w.shot(); w.known = 'none'
    need(w.do('on') == ['on On'] and w.do('off') == ['off Normal'] and w.shot() == first, 'an unknown version with the valid signature is taken for an original')
    (w.game/NAME).write_bytes(w.genuine[:200000]+b'\x01'+w.genuine[200001:])
    need('refused AskSteam' in w.do('on')[0], 'the same with one byte changed is not')

CASES = {'first time': first_time, 'on and off': on_off, 'other mods': other_mods, 'play with the mod': with_mod, 'off elsewhere': mod_off_elsewhere, 'folder gone': folder_gone, 'program broken': program_broken,
         'install broken': install_broken, 'not started': not_started, 'no headset': no_headset, 'driver stopped': driver_stopped, 'no software': no_steam, 'running': running_already, 'fails': fails, 'normal game starting': normal_starting, 'others ending': others_ending, 'options back': options_back, 'new save': new_save, 'unknown game': unknown_game, 'kept broken': kept_broken,
         'updated': updated, 'verified': verified, 'in use': in_use, 'new program': new_program, 'window open': window_open, 'cannot open': cannot_open, 'foreign': foreign, 'signature': signature,
         **{f'cut on {s}': cut(s, 'on') for s in ('kept', 'written', 'placed')}, 'cut off back': cut('back', 'off'),
         **{f'cut play {s}': cut(s, 'play') for s in ('moved', 'back')}}

def main():
    work = pathlib.Path(tempfile.mkdtemp(prefix='ac6vr steam '))
    try:
        csc(work, 'harness', 'Harness', HARNESS, *[TOOLS/f for f in ('Launcher.cs', 'Faults.cs', 'OtherMods.cs', 'SettingsView.cs', 'GuideView.cs', 'GuideText.cs', 'Session.cs', 'SteamStart.cs', 'Graphics.cs', 'GameData.cs', 'GameFiles.cs', 'GamePictures.cs', 'GameDataView.cs', 'GameScripts.cs', 'GameSounds.cs', 'CatchUp.cs', 'HdTextures.cs', 'Support.cs', 'Package.cs')])
        csc(work, 'original', 'Original', ORIGINAL)
        def run(name):
            out = []
            try: CASES[name](World(work, name), lambda ok, what: out.append((bool(ok), what)))
            except Exception as e: out.append((False, f'{type(e).__name__}: {e}'))
            return name, out
        bad = count = 0
        with concurrent.futures.ThreadPoolExecutor(6) as pool:
            for name, out in pool.map(run, CASES):
                for ok, what in out:
                    count += 1; bad += not ok
                    print(('ok    ' if ok else 'WRONG ')+f'{name}: {what}')
                    if not ok: print('      said:', *World.said(type('W', (), {'log': work/'worlds'/name/'log.txt'})())[-8:], sep='\n        ')
        print(f'steam start: {count-bad} of {count}')
        return 1 if bad else 0
    finally:
        for _ in range(20):
            shutil.rmtree(work, ignore_errors=True)
            if not work.exists(): break
            time.sleep(.5)
if __name__ == '__main__': sys.exit(main())
