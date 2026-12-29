using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Threading;

// What the MOD needs from the game itself is made here, on the player's PC, from the player's own AC6: game data may be neither in
// Git nor in a package. The game's files are only read, and what is made stays in the MOD's own folder (offline/addons): it goes
// with that folder, and the normal game never meets it.
//
// The list is Items. One more: its file, how it is made (Source: GameFiles.cs), what is missing without it, and Version raised by
// one whenever it is made differently. The rest is done here: made at the first start with the MOD, again after an update of the
// game or of the MOD, again when the file is gone or damaged. Together they should take less than 30 seconds; what takes longer is
// not for this list but for a choice of the player's (HdTextures.cs), with the same faults and the same words.
static partial class GameData
{
    internal sealed class Item
    {
        public string File, Ja, En, WithoutJa, WithoutEn;  // the file; what it is; what the game is like without it
        public int Version=1;
        public Func<Source,byte[]> Make;
        public Func<string,bool> Wanted;                   // by the MOD's folder "offline"; none: always
        public string Archive;                             // the one it is made from; none: Data0 to Data3
        public string Right;                               // the hash of what the game of `Known` gives (tests/test_game_data.py)
    }
    const string Known="F7ED2EAAFE37F4F8E4437F043C5468B5";      // Stamp of 1.9.0.0
    static readonly Item[] Items={
        new Item{File="sparks-metal.ac6tex",Version=2,Right="0C771DF3286751557671FA24F46F04E4",Make=Sparks,Wanted=run=>System.IO.File.Exists(Path.Combine(run,"addons","cockpit.ac6mesh")),
                 Ja="コクピットの火花・煙・電気の絵",En="Pictures of the cockpit's sparks, smoke and arcs",
                 WithoutJa="損傷した時の火花・煙・電気が、コクピットに出ない。",WithoutEn="The damaged cockpit shows no sparks, smoke or arcs."},
        // Only for an add-on that reads it (src/coop_catch_up*.hpp). Numbers of the mission scripts, so it is not in the package.
        new Item{File="catch-up.txt",Version=1,Right="16E67FCA2B4C76D9B1849C2C02749584",Make=CatchUp,Wanted=run=>Reads(run,"catch-up.txt"),
                 Ja="協力プレイで、味方に追いつくための番号の表",En="Table of numbers for catching up in co-op",
                 WithoutJa="協力プレイで、遅れたプレイヤーを先へ送る機能が動作しない。",WithoutEn="In co-op, a player who falls behind is not moved ahead."},
        // Three short recordings as plain samples (GameSounds.cs, src/click_sound.hpp).
        new Item{File="switch-clicks.ac6pcm",Archive="sd\\sd",Version=1,Right="5ACE692D3092989AE8DE0AA8CED49CC5",Make=Clicks,Wanted=run=>Reads(run,"switch-clicks.ac6pcm"),
                 Ja="コクピットのスイッチの音",En="Clicks of the cockpit's switches",
                 WithoutJa="コクピットのスイッチの音が、押してから約 0.1 秒遅れて鳴る。",WithoutEn="The clicks of the cockpit's switches come about 0.1 seconds late."}};
    static bool Reads(string run,string word)
    {
        string addon=Path.Combine(run,"addons","AC6VR.addon64");
        try {
            byte[] all=System.IO.File.Exists(addon)?System.IO.File.ReadAllBytes(addon):new byte[0];
            return Launcher.Has(all,System.Text.Encoding.ASCII.GetBytes(word)) || Launcher.Has(all,System.Text.Encoding.Unicode.GetBytes(word));
        } catch(IOException) { return false; } catch(UnauthorizedAccessException) { return false; }
    }

    // ---- why something could not be made. One list for everything that is taken from the game; Tools, Card, NoAc: HdTextures.cs.
    internal enum Fault { None, Files, Read, Version, Damaged, Room, Write, Tools, Card, NoAc, Other, ToolStart }
    internal sealed class Failure : Exception
    {
        public readonly Fault Why;
        public readonly string At;           // a file or a folder
        public readonly long Need;           // bytes
        public Failure(Fault why,string at,Exception inner=null,long need=0) : base(why+" "+at+(inner==null?"":": "+inner.Message),inner) { Why=why;At=at;Need=need; }
    }
    static bool Full(Exception e) { int code=e.HResult & 0xFFFF;return e is IOException && (code==0x70 || code==0x27); }
    static Func<string,bool> supported=exe=>Launcher.Digest(exe)==Faults.GameDigest;      // another in the test
    // While reading the game's archives.
    internal static Failure Reading(Exception e,string game,string archive=null)
    {
        string read="Game\\"+(archive??"Data*")+".bdt";
        var many=e as AggregateException;                // out of a Parallel.For
        if(many!=null && many.Flatten().InnerExceptions.Count>0) e=many.Flatten().InnerExceptions[0];
        var known=e as Failure;
        if(known!=null) return known;
        foreach(string name in new[]{"armoredcore6.exe","oo2core_8_win64.dll","Data0.bhd","Data0.bdt","Data1.bhd","Data1.bdt","Data2.bhd","Data2.bdt","Data3.bhd","Data3.bdt"})
            if(!System.IO.File.Exists(Path.Combine(game,name))) return new Failure(Fault.Files,"Game\\"+name,e);
        if(archive!=null) foreach(string end in new[]{".bhd",".bdt"})
            if(!System.IO.File.Exists(Path.Combine(game,archive+end))) return new Failure(Fault.Files,"Game\\"+archive+end,e);
        if(e is DllNotFoundException) return new Failure(Fault.Files,"Game\\oo2core_8_win64.dll",e);
        if(e is IOException && !(e is FileNotFoundException) || e is UnauthorizedAccessException) return new Failure(Fault.Read,read,e);
        if(e is OutOfMemoryException) return new Failure(Fault.Other,e.Message,e);
        try { if(supported(Path.Combine(game,"armoredcore6.exe"))) return new Failure(Fault.Damaged,read,e); }      // the right version, and it does not make sense
        catch(IOException) {} catch(UnauthorizedAccessException) {}
        return new Failure(Fault.Version,FileVersionInfo.GetVersionInfo(Path.Combine(game,"armoredcore6.exe")).FileVersion??"?",e);
    }
    internal static Failure Writing(Exception e,string file,long need) { return e as Failure??new Failure(Full(e)?Fault.Room:Fault.Write,Path.GetDirectoryName(file),e,need); }
    // The cause and what to do about it.
    internal static string Words(Failure f,bool ja)
    {
        Func<string,string,string> t=delegate(string j,string e) { return ja?j:e; };
        switch(f.Why){
        case Fault.Files: return t("ゲームのファイルが足りない：","A file of the game is missing: ")+f.At+t("。Steam の「ゲームファイルの整合性を確認」で元に戻す。",". Let Steam put it back: \"Verify integrity of game files\".");
        case Fault.Read: return t("ゲームのファイルを読めない：","A file of the game cannot be read: ")+f.At+t("。使用中のソフトがあれば閉じる。直らない時は、Steam の「ゲームファイルの整合性を確認」を行う。",". Close other programs that use it. If that does not help, let Steam check it: \"Verify integrity of game files\".");
        case Fault.Version: return t("このゲームのバージョンに未対応（","This version of the game is not supported (")+f.At+t("）。Steam でゲームを、AC6VR.exe の「更新を確認」で MOD を最新にする。","). Update the game in Steam, and the mod with \"Check for updates\" in AC6VR.exe.");
        case Fault.Damaged: return t("ゲームのファイルが壊れている可能性がある：","A file of the game may be damaged: ")+f.At+t("。Steam の「ゲームファイルの整合性を確認」で直す。直らない時は「問題を報告」。",". Let Steam check it: \"Verify integrity of game files\". If that does not help, use \"Report a problem\".");
        case Fault.Room: return t("空き容量が足りない：","Not enough free space: ")+f.At+t("。このドライブに ",". Free at least ")+(Math.Max(1,f.Need>>20)+1).ToString("N0",CultureInfo.InvariantCulture)+t(" MB 以上の空きを作る。"," MB on this drive.");
        case Fault.Write: return t("MOD のフォルダに書き込めない：","The mod's folder cannot be written to: ")+f.At+t("。ウイルス対策ソフトの「フォルダーへのアクセス制御」と、フォルダーのアクセス権を確認する。",". Check \"Controlled folder access\" of your antivirus, and the permissions of the folder.");
        // Larger pictures of the own AC (HdTextures.cs).
        case Fault.Tools: return t("絵を拡大するプログラムが無いか、壊れている：","A program that enlarges the pictures is missing or damaged: ")+f.At+t("。ウイルス対策ソフトの隔離を確認する。",". Check whether your antivirus quarantined it. ")+t(Package.Again(true),Package.Again(false));
        case Fault.ToolStart:
            return t("テクスチャ作成ツールを起動できませんでした。","Could not start the texture tool. ")+f.At;
        case Fault.Card:
            if(f.At.EndsWith(" 0xC0000135",StringComparison.OrdinalIgnoreCase))
                return f.At+t("。必要な DLL を読み込めませんでした。",". A required DLL could not be loaded.")+
                    (f.At.StartsWith("texconv.exe ",StringComparison.OrdinalIgnoreCase)?
                     t("Microsoft Visual C++ 再頒布可能パッケージ（x64）を確認してください。"," Check the Microsoft Visual C++ Redistributable (x64)."):"");
            if(f.At.EndsWith(" vk",StringComparison.Ordinal))
                return f.At.Substring(0,f.At.Length-3)+t(" で Vulkan の処理に失敗しました。他のゲームを閉じて再試行してください。"," could not complete a Vulkan operation. Close other games and try again.");
            return t("テクスチャの変換に失敗しました。","Texture conversion failed. ")+f.At;
        case Fault.NoAc: return t("今の機体が分からない。MOD オンでゲームを始め、ガレージまで進んでから終了する。","Your current AC is not known yet. Start the game with the mod, go to the garage, then close the game.");
        default: return t("データを準備できない：","The data could not be prepared: ")+f.At;
        }
    }

    // ---- what is there, and what it was made from
    // The game's own index files: any change of its archives is a change of these.
    internal static string Stamp(string game)
    {
        using(var sha=SHA256.Create()){
            for(int i=0;i<4;++i){
                byte[] b;
                try { b=Shared(Path.Combine(game,"Data"+i+".bhd")); } catch(Exception e) { throw Reading(e,game); }
                sha.TransformBlock(b,0,b.Length,null,0);
            }
            sha.TransformFinalBlock(new byte[0],0,0);
            return Hex(sha.Hash);
        }
    }
    static string Hex(byte[] b) { return BitConverter.ToString(b,0,16).Replace("-",""); }
    static string Hash(byte[] b) { using(var sha=SHA256.Create()) return Hex(sha.ComputeHash(b)); }
    // offline/addons/game-data.txt: "<file> <version> <stamp of the game> <hash of the file>", or "!<fault>" for the hash: the player
    // was told why it could not be made. A line that does not fit counts as none.
    sealed class Record
    {
        readonly string path;
        readonly Dictionary<string,string> lines=new Dictionary<string,string>();
        public Record(string addons)
        {
            path=Path.Combine(addons,"game-data.txt");
            try { foreach(string line in System.IO.File.ReadAllLines(path,Encoding.UTF8)) lines[line.Split(' ')[0]]=line; } catch(IOException) {} catch(UnauthorizedAccessException) {}
        }
        public bool Says(Item item,string stamp,string what)
        {
            string line;
            return lines.TryGetValue(item.File,out line) && line==item.File+" "+item.Version+" "+stamp+" "+what;
        }
        public void Set(Item item,string stamp,string what)
        {
            lines[item.File]=item.File+" "+item.Version+" "+stamp+" "+what;
            string temp=path+".new";
            System.IO.File.WriteAllLines(temp,lines.OrderBy(l=>l.Key,StringComparer.Ordinal).Select(l=>l.Value).ToArray(),Encoding.UTF8);
            Put(temp,path);
        }
    }
    static void Put(string temp,string path)
    {
        if(System.IO.File.Exists(path)) System.IO.File.Delete(path);
        System.IO.File.Move(temp,path);
    }
    static string Now(string file)
    {
        try { return Hash(System.IO.File.ReadAllBytes(file)); } catch(IOException) { return ""; } catch(UnauthorizedAccessException) { return ""; }
    }
    // What is still to be made. `asked`: only that which the player has not yet been told cannot be made.
    static List<Item> Missing(Item[] all,string game,string run,bool asked)
    {
        string addons=Path.Combine(run,"addons"), stamp=Stamp(game);
        var record=new Record(addons);
        return all.Where(i=>i.Wanted==null || i.Wanted(run)).Where(i=>!record.Says(i,stamp,Now(Path.Combine(addons,i.File))))
            .Where(i=>!asked || !Enum.GetNames(typeof(Fault)).Any(f=>record.Says(i,stamp,"!"+f))).ToList();
    }

    // ---- the work: in the window (GameDataView.cs), or silently before a start
    internal sealed class Job
    {
        readonly Item[] all;
        readonly string game, run;
        public volatile bool Stop;
        public volatile int Done;                // items
        public int Count { get { return items.Count; } }
        public Item At { get { return Done<items.Count?items[Done]:null; } }
        public Failure Failed;                   // the first one that could not be made
        public readonly List<Item> Without=new List<Item>();
        List<Item> items=new List<Item>();
        public Job(string gameFolder,string offline) : this(Items,gameFolder,offline) {}
        internal Job(Item[] list,string gameFolder,string offline) { all=list;game=gameFolder;run=offline; }
        // Is there anything to do? Also when that cannot be told: the reason then comes out of Run.
        public bool Due(bool asked)
        {
            try { items=Missing(all,game,run,asked); } catch(Failure) { items=all.Where(i=>i.Wanted==null || i.Wanted(run)).ToList(); }
            return items.Count>0;
        }
        public bool Run()
        {
            Failed=null;
            Done=0;
            Without.Clear();
            string addons=Path.Combine(run,"addons");
            using(var one=new Mutex(false,"Local\\AC6VR.GameData")){
                bool mine=false;
                try {
                    try { mine=one.WaitOne(60000); } catch(AbandonedMutexException) { mine=true; }
                    var source=new Source(game);
                    string stamp="?";
                    foreach(var item in items){
                        if(Stop) break;
                        string path=Path.Combine(addons,item.File), temp=path+".new";
                        try {
                            if(!mine) throw new Failure(Fault.Other,"busy");
                            if(stamp=="?") stamp=Stamp(game);
                            // What is there and does not fit must not be used either when this fails or is stopped.
                            if(!new Record(addons).Says(item,stamp,Now(path))) System.IO.File.Delete(path);
                            else { ++Done;continue; }
                            byte[] made;
                            try { made=item.Make(source); } catch(Exception e) { throw Reading(e,game,item.Archive); }
                            if(stamp==Known && item.Right!=null && Hash(made)!=item.Right) throw new Failure(Fault.Damaged,"Game\\"+(item.Archive??"Data*")+".bdt");
                            if(Stop) break;
                            try {
                                System.IO.File.WriteAllBytes(temp,made);
                                Put(temp,path);
                                new Record(addons).Set(item,stamp,Hash(made));
                            } catch(Exception e) { throw Writing(e,path,made.Length); }
                        } catch(Exception e) {
                            var f=e as Failure??Writing(e,path,0);
                            if(Failed==null) Failed=f;
                            Without.Add(item);
                            try { System.IO.File.Delete(temp); } catch {}
                            try { new Record(addons).Set(item,stamp,"!"+f.Why); } catch {}
                        }
                        ++Done;
                    }
                } finally { if(mine) one.ReleaseMutex(); }
            }
            string log=Path.Combine(addons,"game-data.log");       // for the bug report
            try { if(Failed!=null) System.IO.File.WriteAllText(log,Failed.ToString(),Encoding.UTF8); else System.IO.File.Delete(log); } catch {}
            return Failed==null && !Stop;
        }
    }
    // Before every start, also those without a window: never stops one.
    public static bool Prepare(string game,string run,bool all=false)
    {
        Titles(game,run);
        try {
            var job=all?new Job(Items.Select(i=>new Item{File=i.File,Version=i.Version,Right=i.Right,Make=i.Make}).ToArray(),game,run):new Job(game,run);
            return !job.Due(false) || job.Run();
        } catch(Exception) { return false; }
    }

    // The titles of the missions, as notes behind the numbers in the list that the player may edit. The package brings the numbers
    // alone. A line with a note stays as it is. The numbers work without titles, so nobody is told when there are none: only a line
    // in game-data.txt says why. That line also keeps a start from asking again for what this version of the game does not have.
    const string Missions="AC6VR.mission.txt";
    static Func<Source,string,Dictionary<int,string>> titleSource=MissionNames;          // others in the test
    internal static void Titles(string game,string run)
    {
        string addons=Path.Combine(run,"addons"), path=Path.Combine(addons,Missions), temp=path+".new";
        var item=new Item{File=Missions};
        string stamp="";
        try {
            byte[] was=System.IO.File.ReadAllBytes(path);
            string text=new UTF8Encoding(false,true).GetString(was);                    // any other encoding: the player's own file, not touched
            if(!Untitled.IsMatch(text)) return;
            stamp=Stamp(game);
            var record=new Record(addons);
            if(record.Says(item,stamp,Hash(was)) || new[]{Fault.Version,Fault.Damaged,Fault.Other}.Any(f=>record.Says(item,stamp,"!"+f))) return;
            var source=new Source(game);
            var found=new Dictionary<int,string>[2];
            Exception none=null;
            for(int i=0;i<2;++i) try { found[i]=titleSource(source,i==0?"jpnjp":"engus"); } catch(Exception e) { none=e; }
            if(found[0]==null && found[1]==null) throw Reading(none,game);
            byte[] now=Encoding.UTF8.GetBytes(Titled(text,found[0],found[1]));
            if(now.Length>60000) return;                                                // the MOD reads 64 KB of it (src/mission_start.hpp)
            if(!now.SequenceEqual(was)) {
                System.IO.File.WriteAllBytes(temp,now);
                if(Now(path)!=Hash(was)) return;                                        // saved in an editor meanwhile
                System.IO.File.Replace(temp,path,null);
            }
            record.Set(item,stamp,Hash(now));
        } catch(Exception e) {
            var f=e as Failure;
            if(f!=null && stamp!="") try { new Record(addons).Set(item,stamp,"!"+f.Why); } catch {}
        } finally { try { System.IO.File.Delete(temp); } catch {} }
    }

    // ---- the program's own test: a made-up game, never the real one
    static Item Fake(string file,Func<Source,byte[]> make) { return new Item{File=file,Make=make,Ja="コクピットの火花・煙・電気の絵",En="Pictures of the cockpit's sparks, smoke and arcs",WithoutJa="損傷した時の火花・煙・電気が、コクピットに出ない。",WithoutEn="The damaged cockpit shows no sparks, smoke or arcs."}; }
    internal static Job Sample()
    {
        var job=new Job(new[]{Fake("a.bin",null),Fake("b.bin",null)},Path.GetTempPath(),Path.GetTempPath());
        job.Due(false);
        job.Without.Add(Items[0]);
        job.Without.Add(Items[Items.Length-1]);
        return job;
    }
    public static void Test()
    {
        Action<bool,string> need=delegate(bool ok,string what) { if(!ok) throw new Exception("Game data: "+what); };
        string dir=Path.Combine(Path.GetTempPath(),"ac6vr-game-data-"+Guid.NewGuid().ToString("N")), game=Path.Combine(dir,"Game"), root=Path.Combine(dir,"AC6VRMOD"), run=Path.Combine(root,"offline"), addons=Path.Combine(run,"addons");
        try {
            Directory.CreateDirectory(game);
            Directory.CreateDirectory(addons);
            foreach(string n in new[]{"armoredcore6.exe","oo2core_8_win64.dll","Data0.bdt","Data1.bdt","Data2.bdt","Data3.bdt","Data0.bhd","Data1.bhd","Data2.bhd","Data3.bhd"}) System.IO.File.WriteAllText(Path.Combine(game,n),n);
            Func<string> folder=delegate { return string.Join("|",Directory.GetFiles(game,"*",SearchOption.AllDirectories).OrderBy(n=>n,StringComparer.Ordinal).Select(n=>n+Now(n)+System.IO.File.GetLastWriteTimeUtc(n).Ticks)); };
            string before=folder(), a=Path.Combine(addons,"a.bin"), b=Path.Combine(addons,"b.bin");
            int made=0;
            Exception stop=null;
            var list=new[]{Fake("a.bin",delegate { ++made;if(stop!=null) throw stop;return new byte[]{1,2,3}; }),Fake("b.bin",delegate { ++made;return new byte[]{4}; })};
            Func<Job> job=delegate { return new Job(list,game,run); };
            Func<bool,bool> due=delegate(bool asked) { return job().Due(asked); };
            Action<int,string> run1=delegate(int items,string what) { made=0;var j=job();need(j.Due(true) && j.Count==items && j.Run() && made==items && j.Done==items && !due(true) && !due(false),what); };
            run1(2,"the first time");
            need(System.IO.File.ReadAllBytes(a).Length==3 && System.IO.File.ReadAllBytes(b)[0]==4 && Directory.GetFiles(addons).Length==3 && folder()==before,"only the MOD's folder is written to");
            System.IO.File.Delete(a);run1(1,"a file that is gone");
            System.IO.File.WriteAllBytes(b,new byte[]{5});run1(1,"a damaged file");
            list[1].Version=2;run1(1,"made in another way now");
            System.IO.File.WriteAllText(Path.Combine(game,"Data2.bhd"),"after an update of the game");run1(2,"an update of the game");
            System.IO.File.WriteAllText(Path.Combine(addons,"game-data.txt"),"\0 nonsense");run1(2,"a damaged record");
            list[0].Wanted=r=>r!=run;System.IO.File.Delete(a);need(!due(false),"not wanted");list[0].Wanted=null;
            // What can go wrong. The others are made all the same, and a start does not ask about it a second time.
            Action<Exception,Fault> bad=delegate(Exception e,Fault why) {
                System.IO.File.Delete(a);System.IO.File.Delete(b);System.IO.File.Delete(Path.Combine(addons,"game-data.txt"));
                stop=e;
                var j=job();
                need(j.Due(true) && !j.Run() && j.Failed.Why==why && j.Without.Count==1 && j.Without[0]==list[0] && !System.IO.File.Exists(a) && System.IO.File.Exists(b),why+" "+j.Failed);
                need(!due(true) && due(false) && Directory.GetFiles(addons,"*.new").Length==0 && System.IO.File.ReadAllText(Path.Combine(addons,"game-data.log")).Contains(why.ToString()),"after "+why);
                foreach(bool ja in new[]{true,false}) need(Words(j.Failed,ja).Contains(j.Failed.At) && Words(j.Failed,ja).Length>20,"words for "+why);
                stop=null;
                need(j.Due(false) && j.Run() && !due(false) && !System.IO.File.Exists(Path.Combine(addons,"game-data.log")),"again after "+why);
            };
            bad(new InvalidDataException("BND4"),Fault.Version);
            bad(new IndexOutOfRangeException(),Fault.Version);
            bad(new FileNotFoundException("/sfx/none"),Fault.Version);
            bad(new IOException("in use"),Fault.Read);
            bad(new UnauthorizedAccessException(),Fault.Read);
            bad(new DllNotFoundException(),Fault.Files);
            bad(new OutOfMemoryException(),Fault.Other);
            bad(new AggregateException(new OutOfMemoryException()),Fault.Other);
            supported=exe=>true;bad(new AggregateException(new InvalidDataException("BND4")),Fault.Damaged);supported=exe=>false;
            // An older one that does not fit any more is not there while a new one cannot be made, or was not waited for.
            foreach(bool stopped in new[]{false,true}) {
                need(!due(false),"before a change");
                list[0].Version+=2;
                var j=job();
                need(j.Due(true) && j.Count==1 && System.IO.File.Exists(a),"a change of the MOD");
                if(stopped) list[0].Make=delegate { ++made;j.Stop=true;return new byte[]{9}; }; else stop=new IOException("in use");
                need(!j.Run() && !System.IO.File.Exists(a),"the old one is gone");
                stop=null;
                list[0].Make=delegate { ++made;if(stop!=null) throw stop;return new byte[]{1,2,3}; };
                need(job().Due(false),"still to be made");
                if(!stopped) { var k=job();k.Due(false);need(k.Run(),"made after all"); }
            }
            run1(1,"after a stop");
            // Told once, and once more after the game has changed.
            stop=new InvalidDataException();System.IO.File.Delete(a);{ var j=job();need(j.Due(true) && !j.Run() && !due(true),"told"); }
            System.IO.File.WriteAllText(Path.Combine(game,"Data3.bhd"),"the next update");need(due(true),"told again after an update");stop=null;run1(2,"it works after the update");
            System.IO.File.Delete(a);Directory.CreateDirectory(a+".new");{ var j=job();need(j.Due(false) && !j.Run() && j.Failed.Why==Fault.Write && j.Failed.At==addons,"cannot write"); }Directory.Delete(a+".new");
            need(Writing(new IOException("full",unchecked((int)0x80070070)),a,5L<<20).Why==Fault.Room && Words(Writing(new IOException("full",unchecked((int)0x80070070)),a,5L<<20),false).Contains("6 MB"),"no room");
            string gone=Path.Combine(game,"Data1.bhd");System.IO.File.Delete(gone);{ var j=job();need(j.Due(true) && !j.Run() && j.Failed.Why==Fault.Files && j.Failed.At=="Game\\Data1.bhd" && j.Without.Count==2,"a file of the game is missing"); }System.IO.File.WriteAllText(gone,"Data1.bhd");
            using(new FileStream(gone,FileMode.Open,FileAccess.Read,FileShare.None)) { var j=job();need(j.Due(true) && !j.Run() && j.Failed.Why==Fault.Read,"a file of the game is in use"); }
            {
                Func<Exception,string> at=e=>{ var f=Reading(e,game,"sd\\sd");return f.Why+" "+f.At; };
                string sounds=Path.Combine(game,"sd");
                need(at(new DirectoryNotFoundException())=="Files Game\\sd\\sd.bhd","the archive of the sounds is missing");
                Directory.CreateDirectory(sounds);System.IO.File.WriteAllText(Path.Combine(sounds,"sd.bhd"),"");
                need(at(new FileNotFoundException())=="Files Game\\sd\\sd.bdt","one half of it is missing");
                System.IO.File.WriteAllText(Path.Combine(sounds,"sd.bdt"),"");
                need(at(new IOException())=="Read Game\\sd\\sd.bdt" && Reading(new IOException(),game).At=="Game\\Data*.bdt","it is in use");
                Directory.Delete(sounds,true);
            }
            { var j=job();j.Due(false);j.Stop=true;need(!j.Run() && j.Failed==null,"stopped by the player"); }
            run1(2,"after all that");
            // Titles for the list of missions. These are made up.
            string list1=Path.Combine(addons,Missions), plain="\uFEFF# 2010 cold\r\n2010 cold\r\n2020 running \r\n2030 cold  # mine\r\n2040 cold#\r\n9300-9331 running\r\n9100 cold\r\n2050 off\r\n\t2010\tcold";
            int asked1=0;
            Exception ja1=null, en1=null;
            var kept=titleSource;
            titleSource=delegate(Source s,string language) {
                ++asked1;
                if(language=="jpnjp") { if(ja1!=null) throw ja1;return new Dictionary<int,string>{{2010,"題\n名"},{2020,"二"},{2030,"三"},{2040,"四"},{2050,"五"},{9300,"六"}}; }
                if(en1!=null) throw en1;
                return new Dictionary<int,string>{{2010,"One"},{2020," "},{2030,"Three"}};
            };
            try {
                Action<string> put=t=>System.IO.File.WriteAllBytes(list1,new UTF8Encoding(false).GetBytes(t));
                Func<string> has=()=>new UTF8Encoding(false).GetString(System.IO.File.ReadAllBytes(list1));
                Func<string,int> times=what=>{ asked1=0;Titles(game,run);need(!System.IO.File.Exists(list1+".new"),what+": nothing is left");return asked1; };
                string full=plain.Replace("\n2010 cold\r","\n2010 cold  # 題 名 / One\r").Replace("2020 running \r","2020 running  # 二\r").Replace("\t2010\tcold","\t2010\tcold  # 題 名 / One");
                put(plain);need(times("titles")==2 && has()==full,"titles: "+has());
                var when=System.IO.File.GetLastWriteTimeUtc(list1);
                need(times("twice")==0 && has()==full && System.IO.File.GetLastWriteTimeUtc(list1)==when,"titles are added once");
                put(full+"\r\n2020 cold");need(times("a new line")==2 && has()==full+"\r\n2020 cold  # 二","a line of the player's");
                put(plain);need(times("a newer package")==2 && has()==full,"titles after an update of the MOD");
                put(plain);ja1=new InvalidDataException();need(times("one language")==2 && has()==plain.Replace("\n2010 cold\r","\n2010 cold  # One\r").Replace("\t2010\tcold","\t2010\tcold  # One"),"one language: "+has());
                put(plain);en1=new IOException("in use");need(times("in use")==2 && has()==plain,"no titles");
                need(times("in use, again")==2,"asked again after the game was in use");
                en1=new InvalidDataException();need(times("another game")==2 && has()==plain && times("another game, again")==0,"not asked again");
                need(System.IO.File.ReadAllLines(Path.Combine(addons,"game-data.txt")).Count(l=>l.StartsWith(Missions))==1,"one line says why");
                System.IO.File.WriteAllText(Path.Combine(game,"Data3.bhd"),"an update with the texts");ja1=en1=null;need(times("an update")==2 && has()==full,"titles after an update of the game");
                byte[] other=Encoding.GetEncoding(932).GetBytes("2010 cold\r\n# 題");System.IO.File.WriteAllBytes(list1,other);need(times("another encoding")==0 && System.IO.File.ReadAllBytes(list1).SequenceEqual(other),"another encoding");
                put(plain);System.IO.File.SetAttributes(list1,FileAttributes.ReadOnly);times("read-only");System.IO.File.SetAttributes(list1,FileAttributes.Normal);need(has()==plain,"a read-only file");
                System.IO.File.Delete(list1);need(times("no file")==0 && !System.IO.File.Exists(list1),"no file");
                put(full);need(!Support.Collect(root,game,Path.Combine(dir,"none"),"").Any(p=>p.Name.Contains("mission")),"titles in a bug report");
                System.IO.File.Delete(list1);
            } finally { titleSource=kept; }
            // Nothing of it goes into a bug report.
            need(!Support.Collect(root,game,Path.Combine(dir,"none"),"").Any(p=>p.Name.Contains(".bin") || p.Name.Contains("game-data.txt") || p.Name.Contains("ac6tex")),"the bug report");
            var names=Items.Select(i=>i.File).ToList();
            need(names.Distinct().Count()==names.Count && Items.All(i=>i.File==Path.GetFileName(i.File) && i.Ja!="" && i.En!="" && i.WithoutJa.EndsWith("。") && i.WithoutEn.EndsWith(".")),"the list");
        } finally { Directory.Delete(dir,true); }
    }
}
