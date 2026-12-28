using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Windows.Forms;

// The AC6VR.exe that is given out: one file, put into the game's folder beside "Game" and opened (docs/setup.md). It carries the whole
// package, lays it out as the folder AC6VRMOD beside itself, opens the program in there and is gone. Later it only opens that program.
// A newer one in its place is the update. It never writes into "Game", and it asks for no rights that the player does not have.

// A reason for the player, with what to do.
sealed class Stopped : IOException { public Stopped(string why):base(why) {} }

// What changes on the disk. No window here: SetupWindow has it.
//   AC6VRMOD.unpacking\   the first time: everything is written and compared here, then one rename makes it AC6VRMOD
//   AC6VRMOD\update\      an update: new\ has the files that differ. ready.txt, written last, says what goes where. From then on it is
//                         only renames, and whoever finds ready.txt goes on with them, so a cut leaves nothing between two versions
//   AC6VRMOD\backup\      what an update has replaced, of the last three
sealed class Layer
{
    public enum Need { Open, Files }
    public enum Wait { No, Game, Window, Work }
    const int BackupsKept=3;
    const string List="ready.txt", End="end";
    public readonly string Root, Game, Exe;
    public string Version { get; private set; }
    public string Release { get; private set; }
    public string LabelVersion { get { return Package.Code(Release)>0?Release:Version; } }
    public bool Restart;
    public bool Half { get; private set; }           // it stopped between two renames: the next time goes on from there
    public volatile bool Stop;                       // the player closed the window; heard until the renames begin
    public Action<float> Far=delegate {};            // 0..1
    public bool Moved;                               // the program was opened somewhere else: the window names the place
    readonly string top, fresh, update;
    public string Top { get { return top; } }
    readonly bool ja;
    readonly Func<Stream> package;
    byte[] record;
    Dictionary<string,object> contents;
    List<Package.Item> items;
    internal static Action<string> step=delegate {}; // for the tests: stops here
    internal static Func<string,long> room=Room;     // another in the tests
    string L(string j,string e) { return ja?j:e; }

    public Layer(string folder,Func<Stream> zip,bool japanese)
    {
        top=Path.GetFullPath(folder).TrimEnd('\\');
        Root=Path.Combine(top,Package.Folder);
        Game=Path.Combine(top,"Game");
        Exe=Path.Combine(Root,Package.Program);
        fresh=Root+".unpacking";
        update=Path.Combine(Root,"update");
        package=zip;
        ja=japanese;
        try { ReadList(); }
        catch(InvalidDataException) { throw Damaged(); } catch(ArgumentException) { throw Damaged(); } catch(InvalidOperationException) { throw Damaged(); }
    }
    Stopped Damaged() { return new Stopped(L("この AC6VR.exe は壊れている。もう一度ダウンロードし、置き換えてから開く。","This AC6VR.exe is damaged. Download it again, replace this one, then open it.")); }
    // The archive and its list have to name the same files, each with a name that can be used as it is.
    void ReadList()
    {
        using(var zip=new ZipArchive(package(),ZipArchiveMode.Read)) {
            var seen=new Dictionary<string,long>(StringComparer.OrdinalIgnoreCase);
            foreach(var e in zip.Entries) {
                if(!e.FullName.StartsWith(Package.Folder+"/",StringComparison.Ordinal) || !Package.Safe(Short(e))) throw new InvalidDataException(e.FullName);
                seen.Add(Short(e),e.Length);
            }
            if(!seen.ContainsKey(Package.Record)) throw new InvalidDataException(Package.Record);
            record=Bytes(zip.GetEntry(Package.Folder+"/"+Package.Record));
            contents=Package.Json(Encoding.UTF8.GetString(record));
            items=Package.Items(contents);
            Version=Package.Text(contents,"version");
            Release=Package.Text(contents,"release");
            long size;
            if(Version=="" || items.Count+1!=seen.Count || items.Any(i=>!seen.TryGetValue(i.Name,out size) || size!=i.Size || i.Sum.Length!=64) || !items.Any(i=>i.Name==Package.Program))
                throw new InvalidDataException(Package.Record);
        }
    }
    static string Short(ZipArchiveEntry e) { return e.FullName.Substring(Package.Folder.Length+1); }
    static byte[] Bytes(ZipArchiveEntry e) { using(var from=e.Open()) using(var to=new MemoryStream()) { from.CopyTo(to);return to.ToArray(); } }

    // ---- the game's folder for this program, wherever it was put: here, one step up (it is inside Game, or in a folder of its own beside
    // it), or where Steam has the game. Else here, and Place says what is wrong. Not from inside AC6VRMOD, where this program would have
    // to replace itself, and not past a game that Steam is just updating.
    public static string Home(string here,Func<string> known)
    {
        Func<string,bool> game=folder=>!string.IsNullOrEmpty(folder) && File.Exists(Path.Combine(folder,"Game","armoredcore6.exe"));
        here=Path.GetFullPath(here);
        if(here.Length>3) here=here.TrimEnd('\\');
        string up=Path.GetDirectoryName(here);
        if(game(here) || File.Exists(Path.Combine(here,"Game","Data0.bdt")) || File.Exists(Path.Combine(here,"Game","start_protected_game.exe"))) return here;
        if(game(up)) return Path.GetFileName(here).Equals(Package.Folder,StringComparison.OrdinalIgnoreCase)?here:up;
        string steam=known();
        return game(steam)?Path.GetFullPath(steam).TrimEnd('\\'):here;
    }
    // ---- where this program stands, or ""
    public static string Place(string folder,bool ja)
    {
        const string exe="armoredcore6.exe";
        string here=Path.GetFullPath(folder).TrimEnd('\\'), up=Path.GetDirectoryName(here);
        string way=ja?"Steam のライブラリで AC6 を右クリックし、「管理 → ローカルファイルを閲覧」を選ぶと開くフォルダ（中に「Game」がある）":"the folder that opens in Steam with a right click on AC6, Manage, \"Browse local files\" (it has \"Game\" in it)";
        if(File.Exists(Path.Combine(here,"Game",exe))) return "";
        if(File.Exists(Path.Combine(here,"Game","Data0.bdt")) || File.Exists(Path.Combine(here,"Game","start_protected_game.exe")))
            return ja?"「Game」フォルダに armoredcore6.exe が無い。Steam がゲームを更新中なら、終わるのを待つ。そうでなければ、Steam の「ゲームファイルの整合性を確認」で元に戻す。":
                "armoredcore6.exe is missing in the folder \"Game\". If Steam is updating the game, wait until it is done. If not, let Steam put it back: \"Verify integrity of game files\".";
        if(File.Exists(Path.Combine(here,exe)))
            return ja?"「Game」フォルダの中に置いてある。この AC6VR.exe を 1 つ上（「Game」フォルダの隣）へ移して開く。":"This is inside the folder \"Game\". Move this AC6VR.exe one step up, beside \"Game\", and open it there.";
        if(up!=null && File.Exists(Path.Combine(up,"Game",exe)))
            return ja?"「"+Path.GetFileName(here)+"」フォルダの中に置いてある。この AC6VR.exe を 1 つ上（「Game」フォルダの隣）へ移して開く。":
                "This is inside the folder \""+Path.GetFileName(here)+"\". Move this AC6VR.exe one step up, beside the folder \"Game\", and open it there.";
        return ja?"ここには AC6 が無い。この AC6VR.exe をゲームのフォルダへ移して開く。\n場所："+way+"。":"AC6 is not here. Move this AC6VR.exe into the game's folder and open it there.\nThat is "+way+".";
    }

    // ---- what there is to do
    public Need Look()
    {
        if(File.Exists(Root)) throw new Stopped(L("「AC6VRMOD」という名前のファイルがあるため、フォルダを作れない。そのファイルを別の場所へ移す。","A file has the name \"AC6VRMOD\", so the folder cannot be made. Move that file somewhere else."));
        if(!Directory.Exists(Root) || Empty(Root)) return Need.Files;
        Developed();
        if(File.Exists(Path.Combine(update,List))) return Need.Files;
        string there=Package.Installed(Root);
        if(Package.Ahead(Root,Version,Release)) {
            if(File.Exists(Exe)) return Need.Open;
            throw new Stopped(L("AC6VRMOD は、この AC6VR.exe（"+Version+"）より新しい版（"+there+"）。"+there+" 以降の AC6VR.exe に置き換えて開く。",
                "AC6VRMOD is a newer version ("+there+") than this AC6VR.exe ("+Version+"). Replace this one with an AC6VR.exe of "+there+" or later and open it."));
        }
        return Plan().Count==0?Need.Open:Need.Files;
    }
    // Before anything is written, also where the folder is only a link to the other one.
    void Developed()
    {
        if(Package.Built(Root)) throw new Stopped(L("AC6VRMOD は開発用のフォルダなので、何も変更しない。その中の AC6VR.exe を開く。","AC6VRMOD is the folder in which the mod is made. Nothing is changed. Open the AC6VR.exe in it."));
    }
    sealed class Step { public bool Away; public string Name; }
    List<Step> Plan()
    {
        var plan=new List<Step>();
        var before=new Dictionary<string,string>(StringComparer.OrdinalIgnoreCase);
        var had=Package.Contents(Root);
        foreach(var i in Package.Items(had)) before[i.Name]=i.Sum;
        foreach(var i in items) {
            string file=Package.At(Root,i.Name), was;
            if(File.Exists(file)) {
                string now=Package.Digest(file);
                if(now==i.Sum) continue;
                if(i.Name==Package.Missions && !Default(file,had)) continue;
                // ReShade writes into its own file at every start, and the player may have set something there: it stays as it is. A new one only
                // where the MOD brings another than before and this one does not find the MOD.
                if(i.Name==Package.Reshade && (!before.TryGetValue(i.Name,out was) || was==i.Sum || Package.AddonConfigured(File.ReadAllText(file)))) continue;
            }
            plan.Add(new Step{Name=i.Name});
        }
        // What the version before brought and this one does not, still as it came. The translated shaders have their hash for a name, so
        // every version would leave its own behind.
        var stays=new HashSet<string>(items.Select(i=>i.Name),StringComparer.OrdinalIgnoreCase);
        foreach(var old in before) {
            string file=Package.At(Root,old.Key);
            if(!stays.Contains(old.Key) && old.Key!=Package.Record && File.Exists(file) && Package.Digest(file)==old.Value) plan.Add(new Step{Away=true,Name=old.Key});
        }
        // The list itself last: until then the folder says that it is the version before.
        string list=Path.Combine(Root,Package.Record);
        if(plan.Count>0 || !File.Exists(list) || Package.Digest(list)!=Package.Digest(record)) plan.Add(new Step{Name=Package.Record});
        return plan;
    }
    // Whether the list of missions is only that of the version before, with or without titles, and may give way to a new one.
    // One that says the same as the new one stays, for its titles.
    bool Default(string file,Dictionary<string,object> had)
    {
        try {
            if(new FileInfo(file).Length>1<<20) return false;
            string now=Package.MissionSum(File.ReadAllText(file));
            return now!=Package.Text(contents,"missions") && (now==Package.Text(had,"missions") || Package.Text(contents,"missions_before").Contains(now));
        } catch(IOException) { return false; }
    }
    static bool Empty(string folder) { return !Directory.EnumerateFileSystemEntries(folder).Any(); }

    // ---- who else has a hand on it
    public Wait Busy()
    {
        foreach(string name in new[]{@"Game\armoredcore6.exe",@"Game\start_protected_game.exe",@"AC6VRMOD\offline\me3\bin\me3.exe",@"AC6VRMOD\offline\me3\bin\me3-launcher.exe"})
            if(Package.Running(Path.Combine(top,name)).Count>0) return Wait.Game;
        var own=Package.Running(Exe);
        if(own.Count==0) return Wait.No;
        if(own.Any(p=>Window(p)!=IntPtr.Zero)) return Wait.Window;
        HaltPictures();
        return Wait.Work;
    }
    // The making of larger pictures goes on beside the window, for half an hour. It stops at this sign and goes on from there later
    // (tools/HdTextures.cs, Halt).
    void HaltPictures()
    {
        string folder=Path.Combine(Root,"offline","hdtex"), busy=Path.Combine(folder,"busy.lock");
        if(!File.Exists(busy)) return;
        try { using(new FileStream(busy,FileMode.Open,FileAccess.ReadWrite,FileShare.None)) return; }
        catch(FileNotFoundException) { return; } catch(IOException) {} catch(UnauthorizedAccessException) {}
        try { File.WriteAllText(Path.Combine(folder,"stop.txt"),""); } catch(IOException) {} catch(UnauthorizedAccessException) {}
    }
    static IntPtr Window(int process)
    {
        try { using(var p=Process.GetProcessById(process)) return p.MainWindowHandle; } catch(ArgumentException) { return IntPtr.Zero; } catch(InvalidOperationException) { return IntPtr.Zero; }
    }
    [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr window);
    [DllImport("user32.dll")] static extern bool ShowWindow(IntPtr window,int how);
    [DllImport("user32.dll")] static extern bool IsIconic(IntPtr window);
    [DllImport("user32.dll")] static extern IntPtr GetLastActivePopup(IntPtr window);
    // The window of a program that runs already, or the question that it has open.
    public static bool Front(IEnumerable<int> programs)
    {
        foreach(int p in programs) {
            IntPtr w=Window(p);
            if(w==IntPtr.Zero) continue;
            if(IsIconic(w)) ShowWindow(w,9);             // SW_RESTORE
            SetForegroundWindow(GetLastActivePopup(w));
            return true;
        }
        return false;
    }
    // Already open and nothing newer here: at once, without a look at the files.
    public bool Shown() { return !Restart && !Package.Later(Release,Package.Published(Root)) && !Package.Newer(Version,Package.Installed(Root)) && !File.Exists(Path.Combine(update,List)) && Front(Package.Running(Exe)); }

    // ---- the change
    public void Go()
    {
        Half=false;
        Far(0);
        Developed();
        if(File.Exists(Path.Combine(update,List))) { Half=true;Commit(); }     // the rest of the one that was cut off, whichever version it was
        if(Look()==Need.Open) return;
        bool first=!Directory.Exists(Root) || Empty(Root);
        var plan=first?items.Select(i=>new Step{Name=i.Name}).Concat(new[]{new Step{Name=Package.Record}}).ToList():Plan();
        var put=new HashSet<string>(plan.Where(s=>!s.Away).Select(s=>s.Name));
        long size=items.Where(i=>put.Contains(i.Name)).Sum(i=>i.Size)+record.Length, free=room(top), need=size+(first?96L<<20:32L<<20);
        if(free<need) throw new Stopped(L("このドライブの空き容量が足りない。あと "+Mb(need-free)+" MB 空けてから、もう一度開く。","There is not enough free space on this drive. Free another "+Mb(need-free)+" MB, then open this again."));
        string stage=first?fresh:Path.Combine(update,"new"), label=Path.GetFileName(Label());
        int longest=plan.Max(s=>Math.Max(Package.At(stage,s.Name).Length,first?0:Package.At(Path.Combine(Root,"backup",label),s.Name).Length));
        if(longest>258) throw new Stopped(L("ゲームのフォルダの場所の名前が長すぎる（"+(longest-258)+" 文字）。Steam のライブラリを、浅い場所へ移す。","The path of the game's folder is too long (by "+(longest-258)+" letters). Move the Steam library to a shorter one."));
        if(!first) { Links(plan);Free(plan); }
        string work=first?fresh:update;
        try {
            Clear(work);
            Write(stage,put,size);
            step("written");
            if(!first) {
                string list=Path.Combine(update,List);
                Put(list+".new",Encoding.UTF8.GetBytes(label+"\n"+string.Concat(plan.Select(s=>(s.Away?"away ":"put ")+s.Name+"\n"))+End+"\n"));
                Package.Rename(list+".new",list);
            }
        } catch(Exception) {
            try { Clear(work); } catch(IOException) {} catch(UnauthorizedAccessException) {}
            throw;
        }
        step("ready");
        if(first) {
            if(Directory.Exists(Root)) Directory.Delete(Root);      // an empty one; this does not take one with anything in it
            Package.Rename(fresh,Root);
        } else Commit();
        if(Look()!=Need.Open) { Half=true;throw new Stopped(Gone); }           // taken away between the comparison and the rename
        Far(1);
        step("done");
    }
    const string Labels="^[0-9a-z]{1,12}-[0-9]{8}-[0-9]{6}$";      // what Label gives
    static string Mb(long bytes) { return Math.Max(1,(bytes+(1<<20)-1)>>20).ToString("N0",CultureInfo.InvariantCulture); }
    string Label() { string was=Package.Installed(Root);return (Regex.IsMatch(was,"^[0-9a-z]{1,12}$")?was:"unknown")+"-"+DateTime.Now.ToString("yyyyMMdd-HHmmss",CultureInfo.InvariantCulture); }
    // Every file is read back from the disk and compared before anything counts.
    void Write(string stage,HashSet<string> names,long size)
    {
        long done=0;
        var sums=items.ToDictionary(i=>i.Name,i=>i.Sum);
        using(var zip=new ZipArchive(package(),ZipArchiveMode.Read))
            foreach(var e in zip.Entries) {
                string name=Short(e);
                if(!names.Contains(name)) continue;
                if(Stop) throw new OperationCanceledException();
                byte[] all;
                try { all=Bytes(e); } catch(InvalidDataException) { throw Damaged(); }
                if(name!=Package.Record && Package.Digest(all)!=sums[name]) throw Damaged();
                string file=Package.At(stage,name);
                Directory.CreateDirectory(Path.GetDirectoryName(file));
                Put(file,all);
                string now="";
                try { now=Package.Digest(file); } catch(FileNotFoundException) {}
                if(now!=Package.Digest(all)) throw new Stopped(L("書いたファイルが、元の物と違う："+name+"。ウイルス対策ソフトの隔離の記録と、ドライブの状態を確認する。",
                    "A file is not as it was written: "+name+". Check the quarantine of your antivirus, and the drive."));
                Far((float)((done+=all.Length)/(double)size)*.95f);
                step(name);
            }
    }
    static void Put(string file,byte[] all)
    {
        using(var f=new FileStream(file,FileMode.Create,FileAccess.Write,FileShare.None)) { f.Write(all,0,all.Length);f.Flush(true); }
    }
    // Nothing is written through a link into another folder.
    void Links(List<Step> plan)
    {
        var folders=new HashSet<string>(StringComparer.OrdinalIgnoreCase){Root,update,Path.Combine(Root,"backup")};
        foreach(var s in plan) for(string f=Path.GetDirectoryName(Package.At(Root,s.Name));f.Length>Root.Length;f=Path.GetDirectoryName(f)) folders.Add(f);
        foreach(string f in folders)
            if(Directory.Exists(f) && (File.GetAttributes(f)&FileAttributes.ReparsePoint)!=0)
                throw new Stopped(L("「"+f.Substring(top.Length+1)+"」が別の場所へのリンクになっているため、変更しない。本物のフォルダに戻してから開く。","\""+f.Substring(top.Length+1)+"\" is a link to another place, so nothing is changed. Make it a folder of its own, then open this again."));
    }
    // Whether each file can be replaced, before the first one is.
    void Free(List<Step> plan)
    {
        foreach(var s in plan) {
            string file=Package.At(Root,s.Name);
            for(int i=0;File.Exists(file);++i) {
                try {
                    if((File.GetAttributes(file)&FileAttributes.ReadOnly)!=0) File.SetAttributes(file,FileAttributes.Normal);
                    using(new FileStream(file,FileMode.Open,FileAccess.ReadWrite,FileShare.None)) break;
                } catch(IOException) { if(i>19) throw new Stopped(L("使用中のファイルがある：","A file is in use: ")+s.Name+L("。ゲームと、開いているほかのプログラムを閉じてから、もう一度開く。",". Close the game and other programs that have it open, then open this again.")); }
                Thread.Sleep(150);
            }
        }
    }
    // From here on only renames, each of them whole. Done once more from the start, it goes on where it was.
    void Commit()
    {
        string list=Path.Combine(update,List), label=null;
        var plan=new List<Step>();
        string[] lines=File.ReadAllLines(list);
        if(lines.Length>1 && lines[lines.Length-1]==End && Regex.IsMatch(lines[0],Labels)) {
            label=lines[0];
            foreach(string l in lines.Skip(1).Take(lines.Length-2)) {
                var s=new Step{Away=l.StartsWith("away ",StringComparison.Ordinal),Name=l.Substring(l.IndexOf(' ')+1)};
                if(!s.Away && !l.StartsWith("put ",StringComparison.Ordinal) || !Package.Safe(s.Name)) { label=null;break; }
                plan.Add(s);
            }
        }
        if(label==null) { File.Delete(list);Clear(update);Half=false;return; }     // not one of ours: what is missing is found again by Plan
        Links(plan);
        Free(plan);
        Half=true;
        string backup=Path.Combine(Root,"backup",label);
        for(int i=0;i<plan.Count;++i) {
            var s=plan[i];
            string to=Package.At(Root,s.Name), from=Package.At(Path.Combine(update,"new"),s.Name), kept=Package.At(backup,s.Name);
            if(!s.Away && !File.Exists(from)) continue;              // done before the cut
            if(File.Exists(to)) {
                Directory.CreateDirectory(Path.GetDirectoryName(kept));
                Package.Rename(to,kept);
            }
            step("away "+s.Name);
            if(!s.Away) {
                Directory.CreateDirectory(Path.GetDirectoryName(to));
                Package.Rename(from,to);
            }
            step("put "+s.Name);
        }
        File.Delete(list);
        Half=false;
        try {
            Clear(update);
            // Only what has a name as this program gives it: a folder that the player has put there is not ours.
            foreach(var old in new DirectoryInfo(Path.Combine(Root,"backup")).GetDirectories().Where(d=>Regex.IsMatch(d.Name,Labels) && (d.Attributes&FileAttributes.ReparsePoint)==0)
                .OrderByDescending(d=>d.CreationTimeUtc).Skip(BackupsKept)) old.Delete(true);
        } catch(IOException) {} catch(UnauthorizedAccessException) {}
    }
    // One of the two work folders and nothing else. Never one in which the MOD is made, and a link goes as a link.
    void Clear(string folder)
    {
        if(folder!=fresh && folder!=update) throw new ArgumentException(folder);
        if(!Directory.Exists(folder)) return;
        if(Package.Built(folder)) throw new Stopped(L("「"+Path.GetFileName(folder)+"」フォルダに、この MOD の物ではないファイルがある。別の場所へ移してから開く。","The folder \""+Path.GetFileName(folder)+"\" has files that are not this mod's. Move it somewhere else, then open this again."));
        if((File.GetAttributes(folder)&FileAttributes.ReparsePoint)!=0) Directory.Delete(folder);
        else Directory.Delete(folder,true);
    }
    // What a cut before the renames left behind. Not needed for anything.
    public void Tidy()
    {
        foreach(string f in new[]{fresh,update}) if(f!=update || !File.Exists(Path.Combine(update,List))) try { Clear(f); } catch(IOException) {} catch(UnauthorizedAccessException) {}
    }
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)] static extern bool GetDiskFreeSpaceEx(string folder,out long mine,out long all,out long free);
    static long Room(string folder) { long mine, all, free;return GetDiskFreeSpaceEx(folder,out mine,out all,out free)?mine:long.MaxValue; }

    public void Open()
    {
        bool again=Restart && Package.Code(Release)>0 && Package.Published(Root)==Release && !Package.Built(Root);
        using(Process.Start(new ProcessStartInfo(Exe,again?"--updated "+Release:""){UseShellExecute=false,WorkingDirectory=Root})) {}
    }
    string Gone { get { return L("書いたファイルが消えた。ウイルス対策ソフトの隔離の記録を確認する。","A file was gone after it was written. Check the quarantine of your antivirus."); } }
    public string Words(Exception e)
    {
        var windows=e as Win32Exception;
        int code=windows!=null?windows.NativeErrorCode:(e.HResult>>16&0xFFFF)==0x8007?e.HResult&0xFFFF:0;
        string why=e is Stopped?e.Message:
            code==112 || code==39?L("ドライブの空き容量が足りない。空けてから、もう一度開く。","The drive is full. Free some space, then open this again."):
            code==225 || code==226?L("ウイルス対策ソフトがファイルを止めた。隔離の記録を確認し、配布元の AC6VR.exe をダウンロードし直す。","Your antivirus blocked a file. Check its quarantine, and download AC6VR.exe from its own page again."):
            code==5 || e is UnauthorizedAccessException?L("ゲームのフォルダに書き込めない。フォルダへの書き込みの許可と、ウイルス対策ソフトの「フォルダーの保護」の記録を確認する。","The game's folder cannot be written to. Check who may write into it, and whether your antivirus protects it."):
            code==32 || code==33?L("ほかのプログラムがファイルを使用中。ゲームを閉じ、少し待ってから、もう一度開く。","Another program has a file open. Close the game, wait a moment, then open this again."):
            e is FileNotFoundException?Gone:e.Message;
        return why+"\n"+(Half?L("更新は途中で止まった。もう一度開くと、続きから行う。","The update stopped halfway. Open this again, and it goes on from there."):L("何も変更していない。","Nothing was changed."));
    }

    // Every way, in a folder made for it, with a package of a few letters.
    public static void Test()
    {
        Action<bool,string> need=delegate(bool ok,string what) { if(!ok) throw new Exception("Setup: "+what); };
        string dir=Path.Combine(Path.GetTempPath(),"ac6vr-setup-"+Guid.NewGuid().ToString("N")), top=Path.Combine(dir,"AC6"), root=Path.Combine(top,"AC6VRMOD");
        Func<string,string> at=name=>Package.At(root,name);
        Func<string,string> read=name=>File.Exists(at(name))?File.ReadAllText(at(name)):null;
        // version, then name and text in turns. `lie`: a text that is not the one of the list; `more`: a file that is not on it.
        string past="";
        Func<string,string[],string,string,Func<Stream>> pack=delegate(string version,string[] files,string lie,string more) {
            var lines=new List<string>();
            string missions="";
            using(var to=new MemoryStream()) {
                using(var zip=new ZipArchive(to,ZipArchiveMode.Create,true)) {
                    Action<string,string> add=delegate(string name,string text) { using(var w=zip.CreateEntry("AC6VRMOD/"+name).Open()) { var b=Encoding.UTF8.GetBytes(text);w.Write(b,0,b.Length); } };
                    for(int i=0;i<files.Length;i+=2) {
                        var b=Encoding.UTF8.GetBytes(files[i+1]);
                        if(files[i]==Package.Missions) missions=Package.MissionSum(files[i+1]);
                        lines.Add("{\"path\":\""+files[i]+"\",\"bytes\":"+b.Length+",\"sha256\":\""+Package.Digest(b)+"\"}");
                        add(files[i],files[i]==lie?new string('?',files[i+1].Length):files[i+1]);
                    }
                    if(more!=null) add(more,"x");
                    add(Package.Record,"{\"version\":\""+version+"\",\"missions\":\""+missions+"\",\"missions_before\":\""+past+"\",\"files\":["+string.Join(",",lines)+"]}");
                }
                var all=to.ToArray();
                return ()=>new MemoryStream(all,false);
            }
        };
        Func<Func<Stream>,Layer> with=zip=>new Layer(top,zip,true);
        Func<Action,Exception> fails=delegate(Action what) { try { what(); } catch(Exception e) { return e; } return null; };
        // Everything below the game's folder: name, text.
        Func<string> all_=()=>string.Join("\n",Directory.GetFileSystemEntries(top,"*",SearchOption.AllDirectories).OrderBy(f=>f,StringComparer.Ordinal).Select(f=>f.Substring(top.Length)+"="+(File.Exists(f)?File.ReadAllText(f):"")));
        Action<string,string> write=delegate(string name,string text) { Directory.CreateDirectory(Path.GetDirectoryName(at(name)));File.WriteAllText(at(name),text); };
        Action wipe=delegate { if(Directory.Exists(root)) Directory.Delete(root,true); };
        const string M=Package.Missions, R=Package.Reshade;
        var one=pack("42k",new[]{"AC6VR.exe","one","offline/a.dll","a1","offline/same.dll","s","offline/addons/x/past.cso","p",M,"2010 cold\n2020 cold\n",R,"ini1"},null,null);
        var two=pack("42l",new[]{"AC6VR.exe","two","offline/a.dll","a2","offline/same.dll","s","offline/new/n.dll","n",M,"2010 cold\n2020 running\n",R,"ini1"},null,null);
        try {
            Directory.CreateDirectory(Path.Combine(top,"Game"));
            // ---- the place
            need(Place(top,true).Contains("ここには AC6 が無い") && Place(top,false).Contains("Browse local files"),"no game");
            File.WriteAllText(Path.Combine(top,"Game","Data0.bdt"),"");
            need(Place(top,false).Contains("Verify integrity"),"a game without its program");
            File.WriteAllText(Path.Combine(top,"Game","armoredcore6.exe"),"game");
            need(Place(top,true)=="" && Place(top+"\\",true)=="","the right place");
            // ---- the same from anywhere
            Func<string> none=()=>"", never=()=>{ throw new Exception("Setup: Steam was asked for nothing"); };
            string inner=Path.Combine(top,"AC6VR (1)"), away=Path.Combine(dir,"Downloads"), old=Path.Combine(dir,"old");
            foreach(string f in new[]{inner,away,Path.Combine(old,"Game")}) Directory.CreateDirectory(f);
            need(Home(top,never)==top && Home(top+"\\",never)==top,"from the right place");
            need(Home(Path.Combine(top,"Game"),never)==top,"from inside Game");
            need(Home(inner,never)==top,"from a folder of its own beside Game");
            need(Home(away,()=>top)==top && Home(Path.Combine(inner,"x"),()=>top)==top,"from the downloads, the game is known to Steam");
            need(Home(away,none)==away && Home(away,()=>null)==away && Home(away,()=>away)==away && Place(Home(away,none),true).Contains("ここには AC6 が無い") && Home("Q:\\",none)=="Q:\\","nowhere");
            need(Home(root,never)==root && Place(root,true)!="","from inside AC6VRMOD");
            File.WriteAllText(Path.Combine(old,"Game","Data0.bdt"),"");
            need(Home(old,()=>top)==old,"a game that Steam is updating");
            foreach(string f in new[]{inner,away}) Directory.Delete(f);
            Directory.Delete(old,true);
            need(Place(Path.Combine(top,"Game"),true).Contains("「Game」フォルダの中") && Place(Path.Combine(top,"AC6VRMOD"),false).Contains("inside the folder \"AC6VRMOD\"") && Place("Q:\\",false).Contains("not here"),"one step beside it");
            string before=all_();

            // ---- damaged programs: known before anything is written
            string[] f1={"AC6VR.exe","one"};
            foreach(var bad in new[]{pack("42k",f1,null,"more.dll"),pack("",f1,null,null),pack("42k",new[]{"AC6VR.exe","one","../up.dll","x"},null,null),pack("42k",new[]{"AC6VR.exe","one","con.dll","x"},null,null),
                pack("42k",new[]{"AC6VR.exe","one","ac6vr.EXE","x"},null,null),pack("42k",new[]{"a.dll","one"},null,null),()=>new MemoryStream(new byte[50]),()=>new MemoryStream(new byte[0])})
                need(fails(()=>with(bad)) is Stopped,"a damaged package is taken");
            var lying=with(pack("42k",new[]{"AC6VR.exe","one","offline/a.dll","a1"},"offline/a.dll",null));
            need(lying.Look()==Need.Files && fails(lying.Go) is Stopped && all_()==before,"a file that is not the one of the list");

            // ---- no room, no rights
            room=delegate { return 50; };
            var full=with(one);
            var why=fails(full.Go);
            need(why is Stopped && full.Words(why).Contains("何も変更していない") && all_()==before,"no room");
            room=Room;

            // ---- the first time; cut off anywhere before the rename there is no AC6VRMOD, and the next one starts anew
            foreach(string cut in new[]{"AC6VR.exe","offline/same.dll","contents.json","written","ready"}) {
                step=delegate(string s) { if(s==cut) throw new ThreadInterruptedException(); };
                need(fails(with(one).Go) is ThreadInterruptedException && !Directory.Exists(root),"cut at "+cut);
                step=delegate {};
            }
            Directory.CreateDirectory(root+".unpacking\\offline");File.WriteAllText(root+".unpacking\\offline\\junk","as after a power cut");
            Directory.CreateDirectory(root);                                              // an empty folder made by hand
            var first=with(one);
            float far=0;
            first.Far=x=>{ need(x>=far && x<=1,"the bar goes back");far=x; };
            need(first.Look()==Need.Files,"nothing there yet");
            first.Go();
            need(far==1 && first.Look()==Need.Open && read("AC6VR.exe")=="one" && read("offline/addons/x/past.cso")=="p" && Directory.GetDirectories(top).Length==2 && Directory.GetFileSystemEntries(root).Length==3,"unpacked");
            var gone=with(one);gone.Stop=true;wipe();
            need(fails(gone.Go) is OperationCanceledException && all_()==before,"closed by the player");
            with(one).Go();

            // ---- what the player and the MOD have written
            Action mine=delegate {
                write("AC6VR.cockpit.ini","mine");write("offline/addons/AC6VR.seat.ini","seat");write("offline/addons/AC6VR.decks.ini","decks");write("offline/addons/sparks-metal.ac6tex","made");write("offline/hdtex/mod/x","large");write("offline/addons/x/other.cso","player's");
                write(R,"ini1 and what ReShade wrote");write(M,"2010 cold  # 題\n2020 cold  # 題\n");
            };
            Action<string> kept=delegate(string what) {
                need(read("AC6VR.cockpit.ini")=="mine" && read("offline/addons/AC6VR.seat.ini")=="seat" && read("offline/addons/AC6VR.decks.ini")=="decks" && read("offline/addons/sparks-metal.ac6tex")=="made" && read("offline/hdtex/mod/x")=="large" && read("offline/addons/x/other.cso")=="player's" && read(R)=="ini1 and what ReShade wrote",what+": what is the player's stays");
            };
            mine();
            need(with(one).Look()==Need.Open,"titles in the list, and ReShade's own lines, are no damage");
            File.Delete(at("offline/a.dll"));write("offline/same.dll","broken");
            need(with(one).Look()==Need.Files,"a file is gone");
            with(one).Go();
            need(read("offline/a.dll")=="a1" && read("offline/same.dll")=="s" && with(one).Look()==Need.Open && read(M).Contains("題"),"put back");
            kept("repair");
            // A file is open somewhere: nothing changes.
            using(new FileStream(at("AC6VR.exe"),FileMode.Open,FileAccess.Read,FileShare.Read)) {
                var held=with(two);
                need(fails(held.Go) is Stopped && !held.Half && Package.Installed(root)=="42k" && !Directory.Exists(at("update")),"in use");
            }

            // ---- the update, cut off at every single step: the next one goes on, also when it is another version
            var names=new List<string>();
            step=s=>names.Add(s);
            wipe();with(one).Go();mine();names.Clear();with(two).Go();
            step=delegate {};
            Action<string> updated=delegate(string what) {
                need(read("AC6VR.exe")=="two" && read("offline/a.dll")=="a2" && read("offline/new/n.dll")=="n" && read("offline/addons/x/past.cso")==null && read(M)=="2010 cold\n2020 running\n" && Package.Installed(root)=="42l",what+": the new version");
                need(!Directory.Exists(at("update")) && !Directory.Exists(root+".unpacking") && with(two).Look()==Need.Open,what+": nothing left to do");
                string b=Directory.GetDirectories(at("backup")).Single();
                need(Path.GetFileName(b).StartsWith("42k-") && File.ReadAllText(Path.Combine(b,"AC6VR.exe"))=="one" && File.ReadAllText(Path.Combine(b,"offline","addons","x","past.cso"))=="p" && !File.Exists(Path.Combine(b,"offline","same.dll")),what+": the backup");
                kept(what);
            };
            updated("update");
            need(names.Count>12 && names.Last()=="done" && names[names.Count-2]=="put "+Package.Record,"the order "+string.Join(", ",names));
            for(int n=0;n<names.Count;++n) foreach(bool other in new[]{false,true}) {
                wipe();with(one).Go();mine();
                int k=0;
                bool late=n>=names.IndexOf("ready");
                step=delegate { if(k++==n) throw new ThreadInterruptedException(); };
                need(fails(with(two).Go) is ThreadInterruptedException,"cut "+n);
                step=delegate {};
                need(late || read("AC6VR.exe")=="one" && read("offline/a.dll")=="a1" && Package.Installed(root)=="42k","cut "+n+": still the version before");
                if(other && late) {                                                          // the one that was given out before is opened next
                    var older=with(one);
                    if(older.Look()==Need.Files) older.Go();
                    updated("cut "+n+", then the older program");
                } else { var next=with(two);if(next.Look()==Need.Files) next.Go();next.Tidy();updated("cut "+n+" "+names[n]); }
            }
            // ---- a file that is taken away after the comparison is told, and put back the next time
            foreach(string lost in new[]{"offline/new/n.dll","offline/a.dll"}) {
                wipe();with(one).Go();mine();
                step=delegate(string s) { if(s=="ready") File.Delete(Package.At(at("update/new"),lost)); };
                var l=with(two);
                var said=fails(l.Go);
                step=delegate {};
                need(said is Stopped && l.Words(said).Contains("隔離") && l.Words(said).Contains("途中で止まった"),"taken away: "+lost);
                with(two).Go();
                need(read("offline/a.dll")=="a2" && read("offline/new/n.dll")=="n" && with(two).Look()==Need.Open,"put back: "+lost);
                kept("taken away");
            }
            // ---- cut in the middle, then a file is in use: it is not said that nothing was changed
            wipe();with(one).Go();mine();
            step=s=>{ if(s=="put AC6VR.exe") throw new ThreadInterruptedException(); };
            need(fails(with(two).Go) is ThreadInterruptedException,"cut in the middle");
            step=delegate {};
            using(new FileStream(at("offline/a.dll"),FileMode.Open,FileAccess.Read,FileShare.Read)) {
                var l=with(two);
                var said=fails(l.Go);
                need(said is Stopped && l.Words(said).Contains("途中で止まった") && !l.Words(said).Contains("何も変更"),"half done, and in use");
            }
            with(two).Go();updated("half done, then in use");
            // ---- a newer one stays; its program gone, an older one cannot help
            need(with(one).Look()==Need.Open,"an older program changes nothing");
            string newer=all_();
            with(one).Go();
            need(all_()==newer,"an older program puts nothing back");
            File.Delete(at("AC6VR.exe"));
            need(fails(()=>with(one).Look()) is Stopped,"the newer program is gone");
            // ---- the player's own list of missions, and another ReShade.ini of the MOD
            wipe();with(one).Go();write(M,"2010 running # 題\n2020 cold\n");write(R,"ini1 and more");
            with(pack("43",new[]{"AC6VR.exe","3",M,"2010 cold\n",R,"ini2"},null,null)).Go();
            need(read(M).StartsWith("2010 running") && read(R)=="ini2" && Package.Installed(root)=="43" && read("offline/same.dll")==null,"a changed list of missions stays");
            string set="[INPUT]\r\nKeyOverlay=36,0,0,0\r\n[ADDON]\r\nAddonPath=.\\addons\r\n[OVERLAY]\r\nTutorialProgress=2\r\n";
            wipe();with(one).Go();write(R,set);
            foreach(string v in new[]{"43","44"}) {
                var l=with(pack(v,new[]{"AC6VR.exe",v,R,"ini"+v},null,null));
                l.Go();
                need(read(R)==set && read("AC6VR.exe")==v && l.Look()==Need.Open,"the ReShade settings of the player stay: "+v);
            }
            // ---- only the last three backups
            write("backup/my own/save.txt","mine");write("backup/42k-old/save.txt","mine");
            for(int v=44;v<49;++v) with(pack(v.ToString(),new[]{"AC6VR.exe",v.ToString()},null,null)).Go();
            need(Directory.GetDirectories(at("backup")).Count(d=>Regex.IsMatch(Path.GetFileName(d),Labels))<=BackupsKept && read("AC6VR.exe")=="48","backups");
            need(read("backup/my own/save.txt")=="mine" && read("backup/42k-old/save.txt")=="mine","a folder of the player beside the backups");
            // ---- a list of what to do that is not whole
            foreach(string bad in new[]{"","48-20261224-000000\nput AC6VR.exe\n","48-20261224-000000\nput ../x\nend\n","..\nend\n","48-20261224-000000\nrun x\nend\n"}) {
                write("update/ready.txt",bad);write("update/new/AC6VR.exe","half");
                var l=with(pack("48",new[]{"AC6VR.exe","48"},null,null));
                l.Go();
                need(read("AC6VR.exe")=="48" && !Directory.Exists(at("update")),"a broken list of steps");
            }
            // ---- the zip of an earlier version, unpacked by hand: no sums of the missions in its list
            wipe();write("AC6VR.exe","zip");write("AC6VR.launcher.ini","MOD=1");write(M,"2010 cold # t\n2020 running\n");write(Package.Record,"{\"version\":\"42k\",\"files\":[{\"path\":\"AC6VR.exe\",\"sha256\":\""+Package.Digest(Encoding.UTF8.GetBytes("zip"))+"\"}]}");
            with(two).Go();
            need(read("AC6VR.exe")=="two" && read("AC6VR.launcher.ini")=="MOD=1" && read(M).Contains("# t"),"from the zip");
            past="0 "+Package.MissionSum("2010 cold")+" 1";
            foreach(bool own in new[]{false,true}) {
                write(M,own?"2010 running\n":"2010 cold # t\n");
                with(pack("43",new[]{"AC6VR.exe","3",M,"2010 cold\n2020 cold\n"},null,null)).Go();
                need(read(M)==(own?"2010 running\n":"2010 cold\n2020 cold\n"),"a list of missions that was given out before");
                wipe();
            }
            // ---- where the MOD is made
            write("CMakeLists.txt","");write("AC6VR.exe","dev");
            string made=all_();
            need(fails(()=>with(two).Look()) is Stopped && fails(with(two).Go) is Stopped && all_()==made,"the development folder");
            write("update/ready.txt","42k-20261224-000000\nput AC6VR.exe\nend\n");write("update/new/AC6VR.exe","two");
            made=all_();
            need(fails(with(two).Go) is Stopped && all_()==made,"the development folder, with a list of steps in it");
            wipe();write("src/x.cpp","");
            made=all_();
            need(fails(with(two).Go) is Stopped && all_()==made,"the development folder, src");
            wipe();File.WriteAllText(root,"a file");
            need(fails(with(two).Go) is Stopped && File.ReadAllText(root)=="a file","a file of that name");
            File.Delete(root);
            need(all_()==before,"the game's folder is as before");
        } finally { step=delegate {};room=Room;Directory.Delete(dir,true); }
    }
}

// A few seconds of it the first time and at an update: how far, or why not and what to do.
sealed class SetupWindow : Form
{
    sealed class Bar : Control
    {
        float part;
        public float Part { get { return part; } set { if(part==value) return;part=value;Invalidate(); } }
        public Bar() { SetStyle(ControlStyles.AllPaintingInWmPaint|ControlStyles.OptimizedDoubleBuffer|ControlStyles.UserPaint|ControlStyles.ResizeRedraw,true);TabStop=false; }
        protected override void OnPaint(PaintEventArgs e)
        {
            e.Graphics.Clear(Look.Line);
            using(var b=new SolidBrush(Look.Accent)) e.Graphics.FillRectangle(b,0,0,(int)(Width*part+.5f),Height);
        }
    }
    const int Side=24, Wide=560;
    readonly bool ja;
    readonly Layer layer;
    readonly Label head=new Label(), text=new Label(), legal=new Label();
    readonly Bar bar=new Bar();
    readonly Push go=new Push(), close=new Push();
    readonly System.Windows.Forms.Timer look=new System.Windows.Forms.Timer{Interval=200};
    readonly Font large;
    BackgroundWorker work;
    volatile float far;
    public bool Done { get; private set; }
    string L(string j,string e) { return ja?j:e; }

    // `why`: nothing to do but to say this. `elsewhere`: because of the place; `folder`: the game's folder, for a button that opens it, or "".
    public SetupWindow(Layer layer,bool ja,string why="",bool elsewhere=false,string folder="")
    {
        this.layer=layer;
        this.ja=ja;
        Text="AC6VR";
        AutoScaleMode=AutoScaleMode.Dpi;
        FormBorderStyle=FormBorderStyle.FixedSingle;
        MaximizeBox=false;
        StartPosition=FormStartPosition.CenterScreen;
        BackColor=Look.Back;
        ForeColor=Look.Text;
        Font=new Font(Look.Face(ja),9.75f);
        large=new Font(Look.Face(ja),13f,FontStyle.Bold);
        head.Font=large;
        legal.ForeColor=Look.Note;
        foreach(var l in new[]{head,text,legal}) { l.UseMnemonic=false;l.AutoSize=false;Controls.Add(l); }
        legal.Text=L("ファンメイドMOD。操作はゲーム内マニュアル、またはGITで確認してください。",
            "Fan-made mod. For the controls, see the in-game manual or Git.");
        Controls.Add(bar);
        foreach(var b in new[]{go,close}) Controls.Add(b);
        close.Text=L("閉じる","Close");
        close.Click+=delegate { Close(); };
        look.Tick+=delegate { Tick(); };
        if(why!="") {
            Say(elsewhere?L("ここでは開けない","It cannot be opened here"):L("AC6VR を準備できない","AC6VR could not be made ready"),why,folder==""?"":L("ゲームのフォルダを開く","Open the game's folder"),-1);
            go.Click+=delegate { try { using(Process.Start("explorer.exe","\""+folder+"\"")) {} } catch(Win32Exception) {} };
        } else {
            Say(L("AC6VR "+layer.LabelVersion+" を準備中","Getting AC6VR "+layer.LabelVersion+" ready"),"","",0);
            go.Click+=delegate { Begin(); };
            Shown+=delegate { Begin(); };
        }
        FormClosing+=delegate(object s,FormClosingEventArgs e) { if(work!=null) { layer.Stop=true;e.Cancel=true; } };       // it ends by itself, after the file it is at or the last rename
        FormClosed+=delegate { look.Stop(); };
    }
    int Tall(Label l,string s) { return s==""?0:TextRenderer.MeasureText(s,l.Font,new Size(Wide-Side*2,9999),TextFormatFlags.WordBreak|TextFormatFlags.NoPrefix).Height+4; }
    // `part`: how far, or -1 without a bar.
    public void Say(string title,string words,string button,float part)
    {
        head.Text=title;text.Text=words;
        go.Text=button;
        go.Visible=button!="";
        bool shows=part>=0;                    // asked of the control, it would be "no" until the window is on the screen
        bar.Visible=shows;
        bar.Part=Math.Max(0,part);
        text.ForeColor=part<0?Look.Warn:Look.Text;
        int w=Wide-Side*2, y=22;
        head.SetBounds(Side,y,w,Tall(head,title));y=head.Bottom+10;
        if(shows) { bar.SetBounds(Side,y,w,6);y=bar.Bottom+14; }
        text.SetBounds(Side,y,w,Math.Max(22,Tall(text,words)));y=text.Bottom+16;
        close.SetBounds(Wide-Side-120,y,120,36);
        go.SetBounds(Side,y,260,36);y=close.Bottom+18;
        legal.SetBounds(Side,y,w,Tall(legal,legal.Text));y=legal.Bottom+14;
        ClientSize=new Size(Wide,y);
    }
    string Title { get { return L("AC6VR "+layer.LabelVersion+" を準備中","Getting AC6VR "+layer.LabelVersion+" ready"); } }
    void Begin()
    {
        layer.Stop=false;
        far=0;
        look.Start();
        Tick();
    }
    void Tick()
    {
        if(work!=null) { bar.Part=far;return; }
        Layer.Wait wait;
        try { wait=Directory.Exists(layer.Root)?layer.Busy():Layer.Wait.No; } catch(Exception e) { Failed(e);return; }
        if(wait!=Layer.Wait.No) {
            Say(L("AC6VR "+layer.LabelVersion+" へ更新する","Update to AC6VR "+layer.Version),
                wait==Layer.Wait.Game?L("ゲームの終了を待っている。終了すると、自動で更新が始まる。","Waiting for the game to close. The update then starts by itself."):
                wait==Layer.Wait.Window?L("前のバージョンの設定の窓が開いている。閉じると、自動で更新が始まる。","The settings window of the version before is open. Close it, and the update starts by itself."):
                    L("前のバージョンの処理が終わるのを待っている。終わると、自動で更新が始まる。","Waiting for the version before to finish what it is doing. The update then starts by itself."),"",0);
            return;
        }
        Say(Title,L("ゲームのフォルダに「AC6VRMOD」を用意している。ゲームのファイルは変更しない。設定と、作成済みのデータは残る。",
            "The folder \"AC6VRMOD\" is being made in the game's folder. The game's own files are not changed. Settings and data that are there already stay.")+
            (layer.Moved?"\n"+L("入れる場所：","Into: ")+layer.Top:""),"",0);
        layer.Far=x=>far=x;
        work=new BackgroundWorker();
        work.DoWork+=delegate { layer.Go(); };
        work.RunWorkerCompleted+=delegate(object s,RunWorkerCompletedEventArgs e) {
            work=null;
            if(e.Error is OperationCanceledException) { Close();return; }
            if(e.Error!=null) { Failed(e.Error);return; }
            look.Stop();
            bar.Part=1;
            try { layer.Open(); } catch(Exception bad) { Failed(bad);return; }
            Done=true;
            Close();
        };
        work.RunWorkerAsync();
    }
    void Failed(Exception e)
    {
        look.Stop();
        Say(L("AC6VR "+layer.LabelVersion+" を準備できない","AC6VR "+layer.LabelVersion+" could not be made ready"),layer.Words(e),L("もう一度行う","Try again"),-1);
    }
    protected override void Dispose(bool all) { if(all) { look.Dispose();large.Dispose(); }base.Dispose(all); }
}

static class Setup
{
    const string Zip="package.zip";
    internal static Func<Stream> package=()=>Assembly.GetExecutingAssembly().GetManifestResourceStream(Zip)??new MemoryStream();
    // The language of the program in AC6VRMOD where that is known, else Steam's for the game, else Windows' (SettingsView.cs).
    internal static bool Japanese(string top)
    {
        string own="", seen="", then="";
        try {
            string file=Path.Combine(top,Package.Folder,"AC6VR.launcher.ini");
            if(File.Exists(file) && new FileInfo(file).Length<1024) foreach(string line in File.ReadAllLines(file)) {
                int at=line.IndexOf('=');
                if(at<0) continue;
                string key=line.Substring(0,at), value=line.Substring(at+1);
                if(key=="LANGUAGE") own=value;
                if(key=="GAME_LANGUAGE" && (value=="ja" || value=="en")) seen=value;
                if(key=="STEAM_LANGUAGE") then=value;
            }
        } catch(IOException) {} catch(UnauthorizedAccessException) {}
        return own=="ja" || own!="en" && GameLanguage.Japanese(seen,then,GameLanguage.SteamOf(Path.Combine(top,"Game")),CultureInfo.CurrentUICulture.TwoLetterISOLanguageName=="ja");
    }
    // The game's folder that Steam knows, for the button of a program in the wrong place.
    internal static string Known()
    {
        try {
            string steam=SteamText.Installed(), game=steam==""?"":SteamText.Game(steam);
            return game!="" && File.Exists(Path.Combine(game,"armoredcore6.exe"))?Path.GetDirectoryName(game):"";
        } catch(Exception) { return ""; }
    }
    [STAThread] static int Main(string[] args)
    {
        string me=Assembly.GetExecutingAssembly().Location, here=Path.GetDirectoryName(me), top=args.Length==1 && args[0]=="--setup-test"?here:Layer.Home(here,Known);
        // For scripts: the same without a window, and the program is not opened. 0: AC6VRMOD is this version (or a newer one).
        if(args.Length==1 && args[0]=="--unpack") {
            Layer quiet=null;
            try {
                string where=Layer.Place(top,false);
                if(where!="") throw new Stopped(where);
                quiet=new Layer(top,package,false);
                var need=quiet.Look();
                var wait=need==Layer.Need.Files && Directory.Exists(quiet.Root)?quiet.Busy():Layer.Wait.No;
                if(wait!=Layer.Wait.No) { Console.Out.WriteLine("busy: "+wait);return 3; }
                if(need==Layer.Need.Files) quiet.Go();
                quiet.Tidy();
                Console.Out.WriteLine((need==Layer.Need.Files?"ready: ":"as it was: ")+Package.Installed(quiet.Root));
                return 0;
            } catch(Exception e) { Console.Out.WriteLine(quiet==null?e.Message:quiet.Words(e));return 1; }
        }
        if(args.Length==1 && args[0]=="--setup-test") {
            try { Package.Test();Layer.Test();new Layer(top,package,false);return 0; }
            catch(Exception e) { File.WriteAllText(Path.Combine(Path.GetTempPath(),"ac6vr-setup-test.txt"),e.ToString());return 1; }
        }
        bool first;
        using(new Mutex(true,@"Local\AC6VR.Setup",out first)) {
            if(!first) { Layer.Front(Package.Running(me).Where(p=>p!=Process.GetCurrentProcess().Id));return 0; }
            bool ja=Japanese(top);
            Application.EnableVisualStyles();
            Layer layer=null;
            string why=Layer.Place(top,ja);
            bool elsewhere=why!="";
            try {
                if(why=="") {
                    layer=new Layer(top,package,ja){Moved=!top.Equals(here.TrimEnd('\\'),StringComparison.OrdinalIgnoreCase)};
                    layer.Restart=args.Length==1 && args[0]=="--restart-updated" && !layer.Moved;
                    if(layer.Shown()) return 0;
                    if(layer.Look()==Layer.Need.Open) { layer.Tidy();layer.Open();return 0; }
                }
            } catch(Exception e) { why=layer==null?e.Message:layer.Words(e); }
            using(var w=new SetupWindow(layer,ja,why,elsewhere,elsewhere?Known():"")) { Application.Run(w);return w.Done?0:1; }
        }
    }
}
