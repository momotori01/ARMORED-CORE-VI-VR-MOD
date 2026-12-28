"""py -I -B tests/test_game_data.py [game folder]: what AC6VR.exe makes from the player's own game (docs/game_data.md), made here from the game of this PC and compared with
the answers that were checked by hand. Only reads the game. The answers are fingerprints: the files themselves are the game's data and are in no package.
Another version of the game: exit 4, and the results are to be looked at before their fingerprints go into ANSWERS."""
import hashlib, os, pathlib, shutil, subprocess, sys, tempfile
TOOLS = pathlib.Path(__file__).resolve().parents[1]/'tools'
GAME = '1.9.0.0'
ANSWERS = {                              # Data0-3.bhd of the game -> file: (size, SHA-256)
    'f7ed2eaafe37f4f8e4437f043c5468b5': {'sparks-metal.ac6tex': (2795540, '0c771df3286751557671fa24f46f04e4fa49a6dcba5ddb1ed64dbdd91ecb3a21'),      # the same as tools/cockpit_spark_sheets.py
                'switch-clicks.ac6pcm': (50440, '5ace692d3092989ae8de0aa8ced49cc57256442b49673c06e803ef5f4ebe0bc0'),      # what ffmpeg makes of the three recordings, to one step of 16 bits
                'catch-up.txt': (7355, '16e67fca2b4c76d9b1849c2c0274958473852742c093b4ebb03888109aa12ad7')}}                # the same as the Python that the rules were made with
PROGRAM = r'''using System; using System.Collections.Generic; using System.Diagnostics; using System.IO; using System.Security.Cryptography;
static partial class GameData {
  static byte[] Table() {              // 10 and 11 (without a text), 21
    var b=new List<byte>(); Action<int> i=v=>b.AddRange(BitConverter.GetBytes(v)); Action<long> l=v=>b.AddRange(BitConverter.GetBytes(v));
    i(0x20000); i(0); i(1); i(2); i(3); i(255); l(72); l(0); i(0); i(10); i(11); i(0); i(2); i(21); i(21); i(0); l(96); l(0); l(100);
    b.AddRange(System.Text.Encoding.Unicode.GetBytes("題\0B c\0")); return b.ToArray(); }
  static string Hex(byte[] b) { using(var h=SHA256.Create()) return BitConverter.ToString(h.ComputeHash(b)).Replace("-","").ToLowerInvariant(); }
  static int Main(string[] a) {
    Process.GetCurrentProcess().PriorityClass=ProcessPriorityClass.BelowNormal;
    var game=new Source(a[0]);
    foreach(var k in new Dictionary<string,Func<Source,byte[]>>{{"sparks-metal.ac6tex",Sparks},{"catch-up.txt",CatchUp},{"switch-clicks.ac6pcm",Clicks}}) {
      var t=Stopwatch.StartNew(); byte[] b=k.Value(game); Console.WriteLine(k.Key+" "+b.Length+" "+Hex(b)+" "+t.ElapsedMilliseconds); }
    // Another shape of the files must end in an error, never in a wrong table.
    byte[] ev=game.File("/event/m01_00_70_00.emevd.dcx"), cut=new byte[ev.Length/2]; Buffer.BlockCopy(ev,0,cut,0,cut.Length); int no=0;
    try { new EventScript(cut); } catch(Exception) { ++no; }
    try { new FlowScript(ev); } catch(InvalidDataException) { ++no; }
    try { EventScript.Load(game,"m01_99_99_00"); } catch(InvalidDataException) { ++no; }
    byte[] bank=Read(a[0],"sd\\sd",Index(a[0],"sd\\sd","/fe_menu.bnk"),"/fe_menu.bnk"), wem=Recording(bank,232190872), exe=Shared(Path.Combine(a[0],"armoredcore6.exe"));
    try { Recording(bank,1); } catch(InvalidDataException) { ++no; }
    Array.Resize(ref wem,wem.Length/2);
    try { new Vorbis(wem,exe); } catch(InvalidDataException) { ++no; }
    try { var p=(byte[])Array.CreateInstance(typeof(byte),200); p[0]=66;p[1]=78;p[2]=68;p[3]=52;p[12]=255;p[13]=255; Source.Part(p,"x"); } catch(InvalidDataException) { ++no; }      // many entries of no length
    // The titles of the missions, for AC6VR.mission.txt: from a table made up here, and how many this game has. None is shown.
    var t1=Texts(Table()); if(t1.Count!=2 || t1[10]!="題" || t1[21]!="B c") { Console.WriteLine("a table of texts"); return 1; }
    if(Titled("10 cold\r\n21 running\n11 cold\n10 cold # x",t1,new Dictionary<int,string>{{10,"A"}})!="10 cold  # 題 / A\r\n21 running  # B c\n11 cold\n10 cold # x") { Console.WriteLine("titles"); return 1; }
    foreach(int where in new[]{2,12,16,24,44,72}) try { var bad=Table(); bad[where]=0xF0; bad[where+1]=0x7F; Texts(bad); } catch(InvalidDataException) { ++no; }
    int ja=MissionNames(game,"jpnjp").Count, en=MissionNames(game,"engus").Count;
    Console.WriteLine("titles "+ja+" "+en); if(ja<60 || en<60) return 1;
    // Steam must be able to replace the game's library afterwards.
    foreach(ProcessModule m in Process.GetCurrentProcess().Modules) if(m.ModuleName.StartsWith("oo2core")) { Console.WriteLine("the library is still held"); return 1; }
    Console.WriteLine("refused "+no); return 0; } }'''

def main():
    game = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else next(p for p in pathlib.Path(__file__).resolve().parents if (p/'Game/Data0.bhd').exists())/'Game')
    heads = hashlib.sha256()
    for n in range(4): heads.update((game/f'Data{n}.bhd').read_bytes())
    want = ANSWERS.get(heads.hexdigest()[:32])
    work = pathlib.Path(tempfile.mkdtemp(prefix='ac6vr game data '))
    try:
        (work/'p.cs').write_text(PROGRAM, encoding='utf-8')
        csc = pathlib.Path(os.environ['WINDIR'])/'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
        r = subprocess.run([str(csc), '/nologo', '/platform:x64', '/codepage:65001', '/optimize+', '/reference:System.Numerics.dll', '/reference:System.Core.dll', f'/out:{work/"p.exe"}', str(work/'p.cs'),
                            *(str(TOOLS/n) for n in ('GameFiles.cs', 'GamePictures.cs', 'GameScripts.cs', 'GameSounds.cs', 'CatchUp.cs'))], capture_output=True, text=True, errors='replace')
        if r.returncode: print(r.stdout); return 1
        before = [(p.name, p.stat().st_size, p.stat().st_mtime_ns) for p in sorted(game.iterdir())]
        r = subprocess.run([str(work/'p.exe'), str(game)], capture_output=True, text=True, errors='replace', timeout=170)
        print(r.stdout+r.stderr, end='')
        if r.returncode: return 1
        rows = [l.split() for l in r.stdout.splitlines()]
        same = before == [(p.name, p.stat().st_size, p.stat().st_mtime_ns) for p in sorted(game.iterdir())]
        if want is None: print('another version of the game:', heads.hexdigest()[:32], 'instead of', GAME); return 4
        bad = [f for f, a in want.items() if [str(a[0]), a[1]] not in [x[1:3] for x in rows if x[0] == f]]
        print('game data:', 'WRONG '+', '.join(bad) if bad else f'{len(want)} of {len(want)} as checked', '' if same else 'and the Game folder CHANGED')
        return 1 if bad or not same or rows[-1] != ['refused', '12'] else 0
    finally: shutil.rmtree(work, ignore_errors=True)
if __name__ == '__main__': sys.exit(main())
