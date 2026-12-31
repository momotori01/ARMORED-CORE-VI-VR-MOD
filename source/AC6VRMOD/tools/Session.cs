using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Diagnostics.Eventing.Reader;
using System.Globalization;
using System.IO;
using System.IO.MemoryMappedFiles;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

// AC6VR.last-start.txt: how the last start went, for the window.
static class Disk
{
    // Another program, or this one's other process, may have the file open for a moment. False: it stayed so.
    public static bool Patient(Action work)
    {
        for(int n=0;;++n) {
            try { work();return true; }
            catch(IOException) {} catch(UnauthorizedAccessException) {}
            if(n==5) return false;
            Thread.Sleep(50);
        }
    }
}
sealed class LastStart
{
    public string At="", Mode="", End="", Reason="";   // Mode: vr, desktop, plain. End: running, ok, failed, steam
    public int Stage, Pairs;
    public bool Save;                                  // the player's own save is another one than at the start
    const string Time="yyyy-MM-dd HH:mm";
    static readonly string[] Modes={"vr","desktop","plain"}, Ends={"running","ok","failed","steam"};
    public static LastStart Now(string mode,string end) { return new LastStart{At=DateTime.Now.ToString(Time,CultureInfo.InvariantCulture),Mode=mode,End=end}; }
    public DateTime Begin { get { DateTime at;return DateTime.TryParseExact(At,Time,CultureInfo.InvariantCulture,DateTimeStyles.None,out at)?at:DateTime.MaxValue; } }
    public static LastStart Load(string path)
    {
        var o=new LastStart();
        try {
            if(!File.Exists(path) || new FileInfo(path).Length>4096) return null;
            foreach(string line in File.ReadAllLines(path,Encoding.UTF8)){
                int sep=line.IndexOf('=');
                if(sep<1) continue;
                string key=line.Substring(0,sep), value=line.Substring(sep+1);
                if(key=="AT") o.At=value;
                if(key=="MODE") o.Mode=value;
                if(key=="END") o.End=value;
                if(key=="REASON") o.Reason=value;
                if(key=="STAGE") int.TryParse(value,out o.Stage);
                if(key=="PAIRS") int.TryParse(value,out o.Pairs);
                if(key=="SAVE") o.Save=value=="changed";
            }
        } catch(IOException) { return null; } catch(UnauthorizedAccessException) { return null; }
        return o.At=="" || Array.IndexOf(Modes,o.Mode)<0 || Array.IndexOf(Ends,o.End)<0?null:o;
    }
    public void Write(string path)
    {
        string reason=Reason.Replace("\r"," ").Replace("\n"," / ");
        Disk.Patient(delegate { File.WriteAllText(path,"AT="+At+"\r\nMODE="+Mode+"\r\nEND="+End+"\r\nSTAGE="+Stage+"\r\nPAIRS="+Pairs+(Save?"\r\nSAVE=changed":"")+"\r\nREASON="+(reason.Length>500?reason.Substring(0,500):reason)+"\r\n",new UTF8Encoding(false)); });
    }
    // The MOD never came to life in the game.
    public bool Nothing { get { return Stage==0 && Pairs==0; } }
    // Size and date of every AC60000.sl2, the save of the normal game. me3 sends the game to AC60000.ac6vr instead; should that ever
    // fail, the player has to know before going online.
    public static string Saves(string folder)
    {
        string all="";
        try {
            if(Directory.Exists(folder)) foreach(string one in Directory.GetDirectories(folder)) {
                var save=new FileInfo(Path.Combine(one,"AC60000.sl2"));
                if(save.Exists) all+=save.FullName+" "+save.Length+" "+save.LastWriteTimeUtc.Ticks+"\n";
            }
        } catch(IOException) {} catch(UnauthorizedAccessException) {}
        return all;
    }
    public static string Changed(bool ja)
    {
        return ja?"普段のセーブ（AC60000.sl2）が、この起動の間に書き換わった。MOD は書かないはずのファイル。オンラインにつなぐ前に、「問題を報告」で知らせること。":
            "Your normal save (AC60000.sl2) changed during this session. The mod should never do that. Please report it before you go online.";
    }
    // `playing`: the game runs now.
    public string Words(bool ja,bool playing)
    {
        string why=(Reason==""?"":"\n"+Reason)+(Save?"\n"+Changed(ja):"");
        if(Mode=="plain") return At+"  "+(End=="failed"?(ja?"MOD オフ：起動できなかった。":"MOD off: not started."):(ja?"MOD オフで起動。":"Started with the MOD off."))+why;
        bool vr=Mode=="vr";
        string start=At+"  "+(ja?(vr?"VR で起動。":"デスクトップで起動。"):(vr?"Started in VR. ":"Started on the desktop. "));
        if(End=="running" && playing) return start+(ja?"動作中。":"It is running now.");
        if(Nothing) return End=="failed"?At+"  "+(ja?"MOD オン：起動できなかった。":"MOD on: not started.")+why:
            start+(ja?"MOD の準備が終わる前に終了。":"It ended before the MOD was ready.")+why;
        string text=start+(End=="running"?(ja?"終了を確認できていない。":"How it ended is not known."):End=="ok"?(ja?"正常に終了。":"It ended normally."):(ja?"異常終了。":"It stopped early."));
        if(vr) text+="\n"+(Pairs>0?(ja?"HMD に送った両眼の映像："+Pairs.ToString("N0",CultureInfo.InvariantCulture)+" 組":"Pictures sent to the headset: "+Pairs.ToString("N0",CultureInfo.InvariantCulture)+" pairs."):
            Stage==1?(ja?"HMD の追跡が始まらなかった。":"The headset's tracking did not start."):
            Stage==-2 || Stage==5?(ja?"HMD に接続できなかった。HMD のソフト（SteamVR など）と、HMD の電源・接続を確認すること。":"The headset could not be reached. Check its software (SteamVR for example), its power and its connection."):
            ja?"両眼の映像は出ていない（平らな画面のみ）。":"No picture for both eyes was shown (the flat screen only).");
        return text+why;
    }
    public static void Test()
    {
        Action<bool,string> need=delegate(bool ok,string what) { if(!ok) throw new Exception("Last start: "+what); };
        string file=Path.GetTempFileName();
        try {
            need(Load(file)==null,"empty file");
            var a=Now("vr","ok");
            a.Stage=-2;a.Pairs=1234;a.Reason="a\r\nb=c";
            a.Save=true;
            a.Write(file);
            var b=Load(file);
            need(b!=null && b.Save && b.Words(false,false).Contains("AC60000.sl2") && b.At==a.At && b.Mode=="vr" && b.End=="ok" && b.Stage==-2 && b.Pairs==1234 && b.Reason=="a  / b=c","round trip");
            need((DateTime.Now-b.Begin).TotalMinutes<2 && new LastStart{At="x"}.Begin==DateTime.MaxValue,"time");
            need(b.Words(true,false).Contains("1,234") && b.Words(false,false).Contains("1,234"),"words");
            foreach(string mode in Modes) foreach(string end in Ends) for(int stage=-2;stage<6;++stage) foreach(int pairs in new[]{0,5}) foreach(bool playing in new[]{false,true}){
                var c=new LastStart{At="2026-12-23 15:00",Mode=mode,End=end,Stage=stage,Pairs=pairs};
                string en=c.Words(false,playing), ja=c.Words(true,playing);
                need(ja!=en,"two languages");
                need(mode=="vr" || !ja.Contains("HMD") && !en.Contains("headset"),"a headset nobody asked for");
                foreach(char k in en) need(k<0x3000 || k>0x9FFF,"Japanese in the English text");
            }
            a.Save=false;a.Write(file);
            need(!Load(file).Save && !Load(file).Words(true,false).Contains(".sl2"),"the normal save is as it was");
            string saves=file+".saves", own=Path.Combine(saves,"1");
            Directory.CreateDirectory(own);
            try {
                string none=Saves(saves);
                File.WriteAllText(Path.Combine(own,"AC60000.sl2"),"mine");
                string first=Saves(saves);
                File.WriteAllText(Path.Combine(own,"AC60000.ac6vr"),"the mod's");
                need(none=="" && first!="" && Saves(saves)==first && Saves(saves+"x")=="","the VR save is not the player's own");
                File.AppendAllText(Path.Combine(own,"AC60000.sl2"),"!");
                need(Saves(saves)!=first,"a written save");
            } finally { Directory.Delete(saves,true); }
            File.WriteAllText(file,"AT=x\nMODE=other\nEND=ok\n");
            need(Load(file)==null,"unknown mode");
            File.Delete(file);
            need(Load(file)==null,"no file");
        } finally { File.Delete(file); }
    }
}

// The MOD's own save, AC60000.ac6vr, beside the ordinary AC60000.sl2. It begins as a new one (205, 12-26). me3 would copy the ordinary one wherever there is
// none of the MOD yet, so an empty file is put there (Fresh), which the game does not see (src/save_guard.hpp) and fills. Here: what there is, and
// the copy when the player asks for it, at the first start or later. The ordinary save is only read. What the MOD had is given another name, never deleted.
sealed class ModSave
{
    public const string Normal="AC60000.sl2", Mod="AC60000.ac6vr", Before=".kept-", Blank=".blank";
    const string Stamp="yyyyMMdd-HHmmss", Bak=".bak";       // the game itself writes a .bak beside each
    public readonly string Folder;
    public readonly bool HasNormal, HasMod;                 // an empty one of the MOD is none: the game has not written it yet
    readonly bool blank;
    public readonly DateTime NormalAt, ModAt, KeptAt;       // last written, on the clock of this PC
    public readonly string[] Kept;                          // the newest last
    string At(string name) { return Path.Combine(Folder,name); }
    ModSave(string folder)
    {
        Folder=folder;
        var normal=new FileInfo(At(Normal));
        var mod=new FileInfo(At(Mod));
        HasNormal=normal.Exists && normal.Length>0;
        HasMod=mod.Exists && mod.Length>0;
        blank=mod.Exists && !HasMod && !File.Exists(At(Mod)+Bak);
        if(HasNormal) NormalAt=normal.LastWriteTime;
        if(HasMod) ModAt=mod.LastWriteTime;
        Kept=Array.FindAll(Directory.GetFiles(folder,Mod+Before+"*"),n=>!n.EndsWith(Bak,StringComparison.OrdinalIgnoreCase));
        Array.Sort(Kept,StringComparer.Ordinal);
        if(Kept.Length>0) KeptAt=File.GetLastWriteTime(Kept[Kept.Length-1]);
    }
    // One folder for each Steam account that has played here. `user`: the account of Steam now, 0: not known.
    static List<string> Folders(string top)
    {
        ulong id;
        var all=new List<string>();
        if(Directory.Exists(top)) foreach(string one in Directory.GetDirectories(top)) if(UInt64.TryParse(Path.GetFileName(one),out id)) all.Add(one);
        return all;
    }
    static string Name(uint user) { return (76561197960265728UL+user).ToString(CultureInfo.InvariantCulture); }
    // The save of who is playing. Not known: the one that was played last. null: there is none.
    public static ModSave Find(string top,uint user)
    {
        ModSave found=null;
        foreach(string one in Folders(top)) {
            var s=new ModSave(one);
            if(!s.HasNormal && !s.HasMod || user!=0 && Path.GetFileName(one)!=Name(user)) continue;
            if(found==null || s.Played>found.Played) found=s;
        }
        return found;
    }
    DateTime Played { get { return NormalAt>ModAt?NormalAt:ModAt; } }
    // The next start with the MOD begins a new game: there is neither a save of the MOD nor an ordinary one to copy.
    public static bool Begins(string top,uint user)
    {
        foreach(string one in Folders(top)) {
            if(user!=0 && Path.GetFileName(one)!=Name(user)) continue;
            var s=new ModSave(one);
            if(s.HasNormal || s.HasMod) return false;
        }
        return true;
    }
    // Before a start that begins a new save: me3 finds one and copies nothing. Only where the ordinary one is and none of the MOD, and never over a file.
    public static void Fresh(string top,uint user)
    {
        foreach(string one in Folders(top)) {
            if(user!=0 && Path.GetFileName(one)!=Name(user) || !new ModSave(one).HasNormal) continue;
            string path=Path.Combine(one,Mod);
            if(!File.Exists(path)) try { using(new FileStream(path,FileMode.CreateNew,FileAccess.Write)) {} } catch(IOException) { if(!File.Exists(path)) throw; }
        }
    }
    static void Move(string from,string to,List<string[]> done) { if(!File.Exists(from)) return;File.Move(from,to);done.Add(new[]{from,to}); }
    static void Undo(List<string[]> done)
    {
        for(int i=done.Count;i-->0;) try { File.Move(done[i][1],done[i][0]); } catch(IOException) {} catch(UnauthorizedAccessException) {}
    }
    void Aside(DateTime now,List<string[]> done)
    {
        if(blank) { Drop(At(Mod)+Blank);Move(At(Mod),At(Mod)+Blank,done);return; }       // nothing in it to keep
        string name=At(Mod)+Before+now.ToString(Stamp,CultureInfo.InvariantCulture), to=name;
        for(int n=2;File.Exists(to) || File.Exists(to+Bak);++n) to=name+"-"+n;
        Move(At(Mod),to,done);
        Move(At(Mod)+Bak,to+Bak,done);
    }
    static void Drop(string path) { if(File.Exists(path)) { File.SetAttributes(path,FileAttributes.Normal);File.Delete(path); } }       // a copy of a read-only file is read-only
    // All of it, or nothing has changed and it throws.
    public void Renew(DateTime now)
    {
        string from=At(Normal), fresh=At(Mod)+".new";
        var done=new List<string[]>();
        try {
            Drop(fresh);                                    // left by one that was cut off
            File.Copy(from,fresh,true);
            File.SetAttributes(fresh,FileAttributes.Normal);
            if(new FileInfo(fresh).Length==0 || Package.Digest(fresh)!=Package.Digest(from)) throw new IOException(Normal+": the copy is another one");
            Aside(now,done);
            Move(fresh,At(Mod),done);
            // Windows gives a new file the "made" of one that had the same name a moment ago, and the bug report shows it.
            try { File.SetCreationTime(At(Mod),now); } catch(IOException) {} catch(UnauthorizedAccessException) {}
            Clean();
        } catch(Exception) {
            Undo(done);
            try { Drop(fresh); } catch(IOException) {} catch(UnauthorizedAccessException) {}
            throw;
        }
    }
    void Clean() { try { Drop(At(Mod)+Blank); } catch(IOException) {} catch(UnauthorizedAccessException) {} }
    // The newest of those that were put aside comes back, and the one of now goes aside: pressed twice, it is as before.
    public void Back(DateTime now)
    {
        string kept=Kept[Kept.Length-1];
        var done=new List<string[]>();
        try { Aside(now,done);Move(kept,At(Mod),done);Move(kept+Bak,At(Mod)+Bak,done);Clean(); } catch(Exception) { Undo(done);throw; }
    }
    // For the bug report. No name of a folder: that is the number of the player's Steam account.
    public static string Report(string top,string began)
    {
        var all=new StringBuilder();
        try {
            foreach(string one in Folders(top)) {
                foreach(string name in new[]{Normal,Mod}) {
                    var f=new FileInfo(Path.Combine(one,name));
                    all.Append(all.Length==0?"Save     ":"         ").Append(name==Normal?"normal ":"MOD    ").AppendLine(!f.Exists?"none":
                        f.Length+" bytes, made "+f.CreationTime.ToString("yyyy-MM-dd HH:mm:ss",CultureInfo.InvariantCulture)+", written "+f.LastWriteTime.ToString("yyyy-MM-dd HH:mm:ss",CultureInfo.InvariantCulture));
                }
                int kept=new ModSave(one).Kept.Length;
                if(kept>0) all.AppendLine("         "+kept+" kept from before");
            }
        } catch(IOException) {} catch(UnauthorizedAccessException) {}
        if(all.Length==0) all.AppendLine("Save     none on this PC");
        if(began!="") all.AppendLine("         the MOD's began as a new one, "+began);
        return all.ToString();
    }
    public static void Test()
    {
        Action<bool,string> need=delegate(bool ok,string what) { if(!ok) throw new Exception("The MOD's save: "+what); };
        string top=Path.Combine(Path.GetTempPath(),"ac6vr-save-"+Guid.NewGuid().ToString("N")), one=Path.Combine(top,Name(7)), two=Path.Combine(top,Name(8));
        string normal=Path.Combine(one,Normal), mod=Path.Combine(one,Mod);
        var now=new DateTime(2026,12,26,17,1,2);
        Func<string,string> read=delegate(string path) { return File.Exists(path)?File.ReadAllText(path):"-"; };
        Func<string> names=delegate { var all=Directory.GetFiles(one);for(int i=0;i<all.Length;++i) all[i]=Path.GetFileName(all[i]);Array.Sort(all,StringComparer.Ordinal);return string.Join(" ",all); };
        Action<Action,string> fails=delegate(Action work,string what) { bool bad=false;try { work(); } catch(IOException) { bad=true; } catch(UnauthorizedAccessException) { bad=true; }need(bad,what+" must fail"); };
        try {
            need(Find(top,0)==null && Begins(top,0) && Begins(top,7),"nothing there");
            Directory.CreateDirectory(one);Directory.CreateDirectory(Path.Combine(top,"other"));File.WriteAllText(Path.Combine(top,"other",Normal),"no player's");
            need(Find(top,0)==null && Begins(top,0) && Report(top,"").Contains("normal none"),"a folder without a save");
            File.WriteAllText(normal,"");need(Begins(top,7),"an empty ordinary save is none");
            File.WriteAllText(normal,"garage");File.WriteAllText(normal+Bak,"garage-");
            File.SetLastWriteTime(normal,now.AddHours(-3));File.SetCreationTime(normal,now.AddDays(-3));
            string was=LastStart.Saves(top);
            var s=Find(top,0);
            need(s!=null && s.HasNormal && !s.HasMod && s.Kept.Length==0 && s.NormalAt==now.AddHours(-3) && !Begins(top,0) && !Begins(top,7) && Begins(top,8),"the ordinary one alone");
            s.Renew(now);
            need(read(mod)=="garage" && names()=="AC60000.ac6vr AC60000.sl2 AC60000.sl2.bak","the first copy: "+names());
            // A new save (205): an empty file, only where there is none, and only for who is playing.
            Fresh(top,7);Fresh(top,0);need(read(mod)=="garage","never over a save of the MOD");
            File.Delete(mod);Fresh(top,8);need(!File.Exists(mod),"another account");
            Fresh(top,7);need(File.Exists(mod) && read(mod)=="" && names()=="AC60000.ac6vr AC60000.sl2 AC60000.sl2.bak" && !Find(top,7).HasMod && !Begins(top,7),"an empty one: "+names());
            Fresh(top,0);need(read(mod)=="" && LastStart.Saves(top)==was,"a second start before the game has saved");
            using(File.Open(normal,FileMode.Open,FileAccess.Read,FileShare.None)) { fails(()=>Find(top,7).Renew(now),"copying over the empty one with the ordinary one in use");need(read(mod)=="" && names()=="AC60000.ac6vr AC60000.sl2 AC60000.sl2.bak","still empty: "+names()); }
            Find(top,7).Renew(now);need(read(mod)=="garage" && names()=="AC60000.ac6vr AC60000.sl2 AC60000.sl2.bak" && Find(top,7).Kept.Length==0,"copied after all, and the empty one is not kept: "+names());
            // The case of 202: the MOD's began too early, the ordinary one is further on.
            File.WriteAllText(mod,"first mission");File.WriteAllText(mod+Bak,"first mission-");
            s=Find(top,7);s.Renew(now);s=Find(top,7);
            string kept=mod+Before+"20261226-170102";
            need(read(mod)=="garage" && !File.Exists(mod+Bak) && s.Kept.Length==1 && read(kept)=="first mission" && read(kept+Bak)=="first mission-","once more: "+names());
            need(File.GetCreationTime(mod)==now && s.ModAt==s.NormalAt,"the dates of the copy");
            s.Back(now.AddMinutes(1));s=Find(top,7);
            need(read(mod)=="first mission" && read(mod+Bak)=="first mission-" && s.Kept.Length==1 && read(s.Kept[0])=="garage","and back: "+names());
            s.Back(now.AddMinutes(2));s=Find(top,7);
            need(read(mod)=="garage" && !File.Exists(mod+Bak) && s.Kept.Length==1 && read(s.Kept[0])=="first mission" && read(s.Kept[0]+Bak)=="first mission-","and forth: "+names());
            s.Renew(now.AddMinutes(2));Find(top,7).Renew(now.AddMinutes(2));s=Find(top,7);
            need(s.Kept.Length==3 && read(mod)=="garage","twice in one second, and nothing is lost: "+names());
            // Whatever is in the way: everything stays as it was.
            File.WriteAllText(mod,"played");File.WriteAllText(mod+Bak,"played-");
            string before=names();
            foreach(string busy in new[]{normal,mod,mod+Bak,s.Kept[2]}) using(File.Open(busy,FileMode.Open,FileAccess.Read,FileShare.None)) {
                if(busy!=s.Kept[2]) fails(()=>s.Renew(now.AddHours(1)),"copying with "+Path.GetFileName(busy)+" in use");
                if(busy!=normal) fails(()=>s.Back(now.AddHours(1)),"going back with "+Path.GetFileName(busy)+" in use");
                need(names()==before,Path.GetFileName(busy)+" in use: "+names());
            }
            need(read(mod)=="played" && read(mod+Bak)=="played-","what was played");
            File.WriteAllText(mod+".new","half");File.SetAttributes(mod+".new",FileAttributes.ReadOnly);
            File.SetAttributes(normal,FileAttributes.ReadOnly);s.Renew(now.AddHours(2));need(!File.Exists(mod+".new"),"what was left of a copy that was cut off");File.SetAttributes(normal,FileAttributes.Normal);
            File.AppendAllText(mod,"!");need(read(mod)=="garage!","the game can write into the copy");
            need(read(normal)=="garage" && read(normal+Bak)=="garage-" && LastStart.Saves(top)==was,"the ordinary save is as it was");
            // Two accounts on one PC.
            Directory.CreateDirectory(two);File.WriteAllText(Path.Combine(two,Normal),"brother's");File.SetLastWriteTime(Path.Combine(two,Normal),DateTime.Now.AddYears(1));
            need(Find(top,7).Folder==one && Find(top,8).Folder==two && Find(top,0).Folder==two && Find(top,9)==null && Begins(top,9) && !Begins(top,0),"two accounts");
            string told=Report(top,"2026-12-26 15:34");
            need(told.Contains("Save     normal 6 bytes, made ") && told.Contains("         MOD    7 bytes, made ") && told.Contains("kept from before") && told.Contains("MOD    none") && told.Contains("a new one, 2026-12-26 15:34") && !told.Contains("7656"),"the report: "+told);
        } finally { if(Directory.Exists(top)) Directory.Delete(top,true); }
    }
}

// One start with the MOD, and what it wrote down. The game's side begins its logs anew at every start: before that, those of the start
// before are copied into offline\sessions\<when it ended>, so that a crash can still be reported after the game was started again.
sealed class Session
{
    const int Kept=8;
    const long Most=300L<<20;
    public const string CrashNote="offline/addons/AC6VR.crash.txt";       // src/crash_note.hpp
    const string Log="offline/addons/AC6VR.log", Went="AC6VR.last-start.txt", LoaderLog="me3.log";
    public static readonly string[] Files={Log,CrashNote,"offline/addons/game-data.log","offline/boot.log","offline/ReShade.log","preflight.log",
                                           "garage-session.log",Went,"AC6VR.cockpit.ini","AC6VR.picture.ini","AC6VR.launcher.ini",OtherMods.Said};
    public static string Flat(string name) { return name.Replace('/','_'); }
    readonly string root, folder;                      // folder: null for the last start, whose files lie where they were written
    public DateTime From, To;                          // of the log; the same when nothing is known
    public LastStart Start;                            // how it went, if that is known
    public bool Silent;                                // the MOD wrote no log in it: the one that is there is of the start before
    public bool Last { get { return folder==null; } }
    public string PathOf(string name) { return folder==null?Path.Combine(root,name.Replace('/','\\')):Path.Combine(folder,Flat(name)); }
    // The log of the loader: of the last start it is where me3 put it.
    public string Loader { get { return folder==null?Support.Loader():Path.Combine(folder,LoaderLog); } }

    Session(string root,string folder)
    {
        this.root=root;this.folder=folder;
        string log=PathOf(Log);
        Start=LastStart.Load(PathOf(Went));
        if(Start!=null && Start.Mode=="plain") Start=null;             // the normal game was started since then
        if(File.Exists(log)) Times(log,out From,out To);
        // Kept before this start, and not written anew since.
        Silent=folder==null && Directory.Exists(Path.Combine(Store(root),To.ToString(Stamp,CultureInfo.InvariantCulture)));
        if(Silent) From=To=Start==null?DateTime.MinValue:Start.Begin;
        else if(Start!=null && From!=DateTime.MinValue && !Near(Start.Begin,From)) Start=null;                // of another start
    }
    static bool Near(DateTime start,DateTime log) { return start!=DateTime.MaxValue && log>start.AddMinutes(-2) && log<start.AddMinutes(15); }
    // The lines have the time of the day only. The day is that of the last change of the file.
    static void Times(string log,out DateTime from,out DateTime to)
    {
        from=to=DateTime.MinValue;
        try {
            to=from=File.GetLastWriteTime(log);
            using(var f=new FileStream(log,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete)){
                TimeSpan? first=Time(f,0,false), last=Time(f,Math.Max(0,f.Length-8192),true);
                if(first==null || last==null) return;
                var took=last.Value-first.Value;
                from=to-(took<TimeSpan.Zero?took+TimeSpan.FromDays(1):took);
            }
        } catch(IOException) {} catch(UnauthorizedAccessException) {}
    }
    static TimeSpan? Time(FileStream f,long at,bool last)
    {
        var data=new byte[8192];
        f.Position=at;
        int got=0;
        for(int r;got<data.Length && (r=f.Read(data,got,data.Length-got))>0;) got+=r;
        TimeSpan? found=null;
        foreach(string line in Encoding.ASCII.GetString(data,0,got).Split('\n')) {
            TimeSpan one;
            if(line.Length<12 || line[8]!=':' || !TimeSpan.TryParseExact(line.Substring(0,8),"hh\\:mm\\:ss",CultureInfo.InvariantCulture,out one)) continue;
            found=one;
            if(!last) break;
        }
        return found;
    }
    static string Store(string root) { return Path.Combine(root,"offline","sessions"); }
    static List<string> Stored(string root)
    {
        string store=Store(root);
        var all=new List<string>();
        try {
            if(Directory.Exists(store)) foreach(string one in Directory.GetDirectories(store)) {
                DateTime when;
                if(DateTime.TryParseExact(Path.GetFileName(one),Stamp,CultureInfo.InvariantCulture,DateTimeStyles.None,out when)) all.Add(one);
            }
        } catch(IOException) {} catch(UnauthorizedAccessException) {}
        all.Sort((a,b)=>string.CompareOrdinal(Path.GetFileName(b),Path.GetFileName(a)));
        return all;                                                    // the newest first
    }
    const string Stamp="yyyyMMdd-HHmmss";

    // Before a start. A full disk, a file in use, a folder that cannot be written: then there is less to report later, and the game starts.
    public static void Keep(string root)
    {
        try {
            string log=Path.Combine(root,Log.Replace('/','\\'));
            if(File.Exists(log) && new FileInfo(log).Length<Most) {
                string to=Path.Combine(Store(root),File.GetLastWriteTime(log).ToString(Stamp,CultureInfo.InvariantCulture)), half=to+".new";
                if(!Directory.Exists(to)) {
                    if(Directory.Exists(half)) Directory.Delete(half,true);
                    Directory.CreateDirectory(half);
                    try {
                        var last=new Session(root,null);
                        foreach(string name in Files) Copy(last.PathOf(name),Path.Combine(half,Flat(name)),name==Log);
                        Copy(last.Loader,Path.Combine(half,LoaderLog),false);
                        Directory.Move(half,to);
                    } catch(Exception) { Directory.Delete(half,true); }     // half a log would look like a whole one
                }
            }
            long size=0;
            int count=0;
            foreach(string one in Stored(root)) {
                foreach(string file in Directory.GetFiles(one)) size+=new FileInfo(file).Length;
                if(++count>Kept || count>1 && size>Most) Directory.Delete(one,true);
            }
        } catch(Exception) {}
    }
    static void Copy(string from,string to,bool needed)
    {
        try { if(from!=null && File.Exists(from)) File.Copy(from,to); }
        catch(Exception) { if(needed) throw; }
    }
    // The last start, then those before it.
    public static List<Session> All(string root)
    {
        var all=new List<Session>{new Session(root,null)};
        foreach(string one in Stored(root)) all.Add(new Session(root,one));
        return all;
    }
    public string Words(bool ja,bool playing)
    {
        if(From==DateTime.MinValue) return ja?"記録なし":"Nothing recorded";
        string time=From.ToString("MM-dd HH:mm",CultureInfo.InvariantCulture)+(To>From?(ja?"～":" to ")+To.ToString("HH:mm",CultureInfo.InvariantCulture):"");
        string end=Last && playing?(ja?"動作中":"running now"):Start==null || Start.End=="running"?(ja?"終わり方は不明":"how it ended is not known"):
            Start.End=="ok"?(ja?"正常に終了":"ended normally"):Start.Nothing?(ja?"起動できなかった":"not started"):(ja?"異常終了":"stopped early");
        return time+(ja?"　":"  ")+end;
    }

    // ---- what Windows wrote about a program that crashed or stood still: the place, in words. No folders and no names are taken from it.
    public sealed class Fault { public DateTime At; public string Text; }
    static readonly string[] Ours={"armoredcore6.exe","AC6VR.exe","me3.exe","me3-launcher.exe"};
    static string Reason(string code)
    {
        switch(code) {
            case "c0000005": return " (access violation)";
            case "c0000094": return " (division by zero)";
            case "c00000fd": return " (stack overflow)";
            case "c000001d": return " (illegal instruction)";
            case "c0000374": return " (heap corruption)";
            case "c0000409": return " (fail fast)";
            case "e06d7363": return " (C++ exception)";
            case "80000003": return " (breakpoint)";
            default: return "";
        }
    }
    static string Plain(object value)                  // a file name, a number, a version: nothing else has a place here
    {
        string text=value==null?"":value.ToString();
        foreach(char c in text) if(!(c<128 && char.IsLetterOrDigit(c) || c=='.' || c=='_' || c=='-')) return "?";
        return text.Length==0 || text.Length>64?"?":text;
    }
    public static Fault Told(int id,DateTime at,IList<object> values)
    {
        if(id!=1000 && id!=1002 || values.Count<(id==1000?9:3) || Array.IndexOf(Ours,(values[0]??"").ToString())<0) return null;
        string who=Plain(values[0])+" "+Plain(values[1]);
        if(id==1002) return new Fault{At=at,Text=who+"  did not answer any more and was closed"};
        string code=Plain(values[6]).ToLowerInvariant(), place=Plain(values[7]).TrimStart('0').ToLowerInvariant();
        return new Fault{At=at,Text=who+"  crashed in "+Plain(values[3])+" "+Plain(values[4])+" at +0x"+(place==""?"0":place)+", "+code+Reason(code)};
    }
    // Null: Windows does not tell.
    public static List<Fault> Faults(DateTime from,DateTime to)
    {
        var all=new List<Fault>();
        try {
            Func<DateTime,string> utc=t=>t.ToUniversalTime().ToString("yyyy-MM-dd'T'HH:mm:ss.fff'Z'",CultureInfo.InvariantCulture);
            var query=new EventLogQuery("Application",PathType.LogName,"*[System[(EventID=1000 or EventID=1002) and TimeCreated[@SystemTime>='"+utc(from)+"' and @SystemTime<='"+utc(to)+"']]]");
            using(var reader=new EventLogReader(query))
                for(EventRecord one;all.Count<20 && (one=reader.ReadEvent())!=null;) using(one) {
                    var values=new List<object>();
                    foreach(var value in one.Properties) values.Add(value.Value);
                    var fault=Told(one.Id,one.TimeCreated??from,values);
                    if(fault!=null) all.Add(fault);
                }
        } catch(Exception) { return null; }
        return all;
    }
    public List<Fault> Faults() { return From==DateTime.MinValue?new List<Fault>():Faults(From.AddMinutes(-3),Last && !Silent?To.AddMinutes(10):To.AddMinutes(3)); }

    public static void Test()
    {
        Action<bool,string> need=delegate(bool ok,string what) { if(!ok) throw new Exception("Sessions: "+what); };
        var values=new List<object>{"armoredcore6.exe","1.9.0.0","66","AC6VR.addon64","0.0.0.0","67","C0000005","0000000000012aB0","0xe934","x",@"S:\Someone\armoredcore6.exe",@"S:\Someone\AC6VR.addon64"};
        need(Told(1000,DateTime.Now,values).Text=="armoredcore6.exe 1.9.0.0  crashed in AC6VR.addon64 0.0.0.0 at +0x12ab0, c0000005 (access violation)","a crash");
        values[3]=@"Q:\Someone\x.dll";values[7]="0000";
        need(Told(1000,DateTime.Now,values).Text.Contains("in ? 0.0.0.0 at +0x0,"),"a folder in the place of a name");
        values[0]="another.exe";
        need(Told(1000,DateTime.Now,values)==null && Told(1002,DateTime.Now,new List<object>{"armoredcore6.exe"})==null && Told(1001,DateTime.Now,values)==null,"another program");
        need(Told(1002,DateTime.Now,new List<object>{"armoredcore6.exe","1.9.0.0","1"}).Text.Contains("did not answer"),"a game that stood still");
        need(Faults(DateTime.Now.AddMinutes(-1),DateTime.Now)!=null,"the log of Windows");

        string root=Path.Combine(Path.GetTempPath(),"ac6vr-sessions-"+Guid.NewGuid().ToString("N")), log=Path.Combine(root,"offline","addons","AC6VR.log");
        try {
            Directory.CreateDirectory(Path.GetDirectoryName(log));
            Keep(root);
            need(!Directory.Exists(Store(root)) && All(root).Count==1 && All(root)[0].Words(false,false)=="Nothing recorded","before the first start");
            var day=new DateTime(2026,12,24,0,30,0);
            Action<DateTime,string,string> play=delegate(DateTime end,string said,string went) {
                var begin=end.AddMinutes(-45);
                File.WriteAllText(log,begin.ToString("HH:mm:ss")+":001 [1] | INFO  | "+said+"\n"+end.ToString("HH:mm:ss")+":999 [1] | INFO  | end\n");
                File.SetLastWriteTime(log,end);
                File.WriteAllText(Path.Combine(root,Went),"AT="+begin.ToString("yyyy-MM-dd HH:mm")+"\r\nMODE=vr\r\nEND="+went+"\r\nSTAGE=4\r\nPAIRS=9\r\nREASON=\r\n");
            };
            play(day,"first","failed");                                // over midnight
            var one=All(root)[0];
            need(one.Last && one.From==day.AddMinutes(-45) && one.To==day && one.Words(false,false)=="12-23 23:45 to 00:30  stopped early" && one.Words(true,true).EndsWith("動作中"),"the times of a start");
            Keep(root);Keep(root);
            need(Stored(root).Count==1 && File.Exists(log),"kept once");
            play(day.AddHours(1),"second","ok");
            var two=All(root);
            need(two.Count==2 && two[0].Last && !two[1].Last && File.ReadAllText(two[1].PathOf(Log)).Contains("first") && two[1].Start.End=="failed" && two[1].From==one.From &&
                 two[0].Words(true,false)=="12-24 00:45～01:30　正常に終了","the start before");
            // A start whose MOD never spoke leaves the older log in its place.
            Keep(root);
            File.WriteAllText(Path.Combine(root,Went),"AT=2026-12-24 01:30\r\nMODE=vr\r\nEND=failed\r\nSTAGE=0\r\nPAIRS=0\r\nREASON=x\r\n");
            Keep(root);
            two=All(root);
            need(two.Count==3 && two[0].Silent && two[0].Words(false,false)=="12-24 01:30  not started" && two[1].To==day.AddHours(1) && two[1].Start.End=="ok","a start without a log");
            File.WriteAllText(Path.Combine(root,Went),"AT=2026-12-24 03:00\r\nMODE=plain\r\nEND=steam\r\nSTAGE=0\r\nPAIRS=0\r\nREASON=\r\n");
            need(All(root)[0].Start==null && All(root)[1].Start.End=="ok","the normal game was started since");
            for(int n=2;n<13;++n) { play(day.AddHours(n),"more","ok");Keep(root); }
            need(Stored(root).Count==Kept && Path.GetFileName(Stored(root)[0])=="20261224-123000" && All(root).Count==Kept+1,"only the newest are kept");
            // Whatever is in the way: no word of it, and nothing that is only a half.
            play(day.AddHours(20),"in use","ok");
            using(new FileStream(log,FileMode.Open,FileAccess.ReadWrite,FileShare.None)) Keep(root);
            need(Stored(root).Count==Kept && Directory.GetDirectories(Store(root)).Length==Kept,"a log in use");
            Directory.Delete(Store(root),true);
            File.WriteAllText(Store(root),"");
            Keep(root);
            need(All(root).Count==1,"no place for them");
        } finally { Directory.Delete(root,true); }
    }
}

// What the MOD in the running game says of itself (src/addon.cpp).
sealed class Status : IDisposable
{
    readonly int game;
    MemoryMappedFile file;
    MemoryMappedViewAccessor view;
    public int Stage, Pairs, Width, Height, Text;    // Text: the game's text language: 0 not known yet, 1 Japanese, 2 another
    public Status(int pid) { game=pid; }
    public static string Name(int pid) { return @"Local\AC6VR.Status."+pid; }
    public static bool Here(int pid) { if(pid==0) return false;using(var one=new Status(pid)) return one.Read(); }
    // False: the MOD has not said anything yet.
    public bool Read()
    {
        if(view==null) try {
            file=MemoryMappedFile.OpenExisting(Name(game),MemoryMappedFileRights.Read);
            view=file.CreateViewAccessor(0,0,MemoryMappedFileAccess.Read);
        } catch(FileNotFoundException) { return false; } catch(UnauthorizedAccessException) { return false; }
        Stage=view.ReadInt32(0);
        Pairs=view.ReadInt32(4);
        Width=view.ReadInt32(8);
        Height=view.ReadInt32(12);
        Text=view.Capacity>=20?view.ReadInt32(16):0;
        return true;
    }
    public void Dispose() { if(view!=null) view.Dispose();if(file!=null) file.Dispose(); }
}

// The game that this session started, not one that Steam starts in the same seconds. The list of the processes is enough for it:
// no handle is opened on any of them. A game in which the MOD speaks is ours as well, whoever stood between it and the loader.
sealed class Own
{
    [StructLayout(LayoutKind.Sequential,CharSet=CharSet.Unicode)] struct Entry
    {
        public uint Size, Usage, Id;
        public IntPtr Heap;
        public uint Module, Threads, Parent;
        public int Priority;
        public uint Flags;
        [MarshalAs(UnmanagedType.ByValTStr,SizeConst=260)] public string Name;
    }
    [DllImport("kernel32.dll")] static extern IntPtr CreateToolhelp32Snapshot(uint what,uint of);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode)] static extern bool Process32FirstW(IntPtr list,ref Entry one);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode)] static extern bool Process32NextW(IntPtr list,ref Entry one);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr one);
    readonly int root;
    readonly Dictionary<int,int> made=new Dictionary<int,int>();   // and who started each; also those that have ended: their children go on
    readonly Func<Dictionary<int,int>> list;
    public Own(int loader):this(loader,Running) {}
    public Own(int loader,Func<Dictionary<int,int>> running) { root=loader;list=running;made[root]=-1; }
    // Every process, with the one that started it.
    static Dictionary<int,int> Running()
    {
        var all=new Dictionary<int,int>();
        IntPtr shot=CreateToolhelp32Snapshot(2,0);
        if(shot==new IntPtr(-1)) return all;
        try {
            var one=new Entry{Size=(uint)Marshal.SizeOf(typeof(Entry))};
            for(bool more=Process32FirstW(shot,ref one);more;more=Process32NextW(shot,ref one)) all[(int)one.Id]=(int)one.Parent;
        } finally { CloseHandle(shot); }
        return all;
    }
    public bool Has(int pid)
    {
        var all=list();
        foreach(int p in new List<int>(made.Keys)) if(p!=root && all.ContainsKey(p) && all[p]!=made[p]) made.Remove(p);   // the number belongs to another process now
        for(bool more=true;more;) {
            more=false;
            foreach(var p in all) if(p.Key!=0 && !made.ContainsKey(p.Key) && made.ContainsKey(p.Value)) { made[p.Key]=p.Value;more=true; }
        }
        return made.ContainsKey(pid) || Speaks(pid);
    }
    public static bool Speaks(int pid)
    {
        try { using(MemoryMappedFile.OpenExisting(Status.Name(pid),MemoryMappedFileRights.Read)) return true; }
        catch(FileNotFoundException) { return false; } catch(UnauthorizedAccessException) { return false; }
    }
    public int Game()
    {
        int found=0;
        foreach(var p in Process.GetProcessesByName("armoredcore6")) using(p) if(Has(p.Id)) found=p.Id;
        return found;
    }
    public static void Test()
    {
        Action<bool,string> need=delegate(bool ok,string what) { if(!ok) throw new Exception("Own game: "+what); };
        var all=new Dictionary<int,int>{{4,0},{50,4},{60,50},{100,60}};     // 50: Steam, 60: the window, 100: the loader
        var own=new Own(100,()=>all);
        need(own.Has(100) && !own.Has(50) && !own.Has(60),"only what the loader starts");
        all[300]=50;
        need(!own.Has(300),"the normal game");
        all[101]=100;
        need(own.Has(101) && !own.Has(300),"a helper of the loader");
        all.Remove(101);all[200]=101;                                       // the helper has ended since
        need(own.Has(200) && !own.Has(300),"the game");
        all[101]=50;                                                        // Windows gives its number to a program of Steam
        all[102]=101;
        need(own.Has(200) && !own.Has(101) && !own.Has(102),"a number that is used again");
        all.Remove(100);
        need(own.Has(200) && !own.Has(300),"the loader has ended");
        using(MemoryMappedFile.CreateNew(Status.Name(300),20)) need(own.Has(300),"the MOD speaks in it");
        need(!own.Has(300),"and no more");
        int me=Process.GetCurrentProcess().Id;
        var real=Running();
        need(real.ContainsKey(me) && new Own(real[me]).Has(me) && new Own(me).Has(me) && !new Own(-7).Has(me),"the processes of Windows");
    }
}

// The background process of a session with the MOD goes with the game from its start to its end, with or without the window:
// it gives the stereo permit, takes F8 (flat and back, in case something is wrong in the headset) and writes down how it goes.
sealed class Watch : IDisposable
{
    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window,out uint pid);
    [DllImport("user32.dll")] static extern short GetAsyncKeyState(int key);
    public const int Beat=40;                        // ms between two steps: a short press of F8 is not missed
    const int F8=0x77;
    readonly string path;
    readonly LastStart last;
    readonly Action<bool> language;                  // the game's text is Japanese, or not
    readonly Func<int> find;                         // the game's process, or 0
    int steps, game, told;
    bool wasDown=true, taken;                        // taken: the permit went with the headset, not by F8
    EventWaitHandle permit;
    Status status;
    public Watch(LastStart start,string file,Action<bool> tell,Func<int> finder)
    {
        last=start;path=file;language=tell;find=finder;
        last.Write(path);
    }
    public int GameId { get { return game; } }
    public bool Seen { get { return game!=0; } }     // the game was there
    public static int Game()
    {
        int found=0;
        bool speaks=false;                           // two games: the one with the MOD
        foreach(var p in Process.GetProcessesByName("armoredcore6")) using(p) if(!speaks) { found=p.Id;speaks=Own.Speaks(found); }
        return found;
    }
    // The process whose window is in front: the game reads the controls only while it is its own.
    public static int Front()
    {
        uint pid;
        GetWindowThreadProcessId(GetForegroundWindow(),out pid);
        return (int)pid;
    }
    // True once in a second, for what is not needed more often.
    public bool Step()
    {
        bool second=steps++%(1000/Beat)==0;
        if(game==0){
            if(!second || (game=find())==0) return second;
            permit=new EventWaitHandle(true,EventResetMode.ManualReset,@"Local\AC6VR.Mission."+game);
            permit.Set();
            status=new Status(game);
        }
        int front=Front();
        bool down=front==game && GetAsyncKeyState(F8)<0;
        if(down && !wasDown) { taken=false;if(permit.WaitOne(0)) permit.Reset(); else permit.Set(); }
        wasDown=down || front!=game;
        if(second && status.Read()){
            if(status.Stage<0) { taken|=permit.WaitOne(0);permit.Reset(); }
            else if(taken && status.Stage>0 && status.Stage<5) { taken=false;permit.Set(); }
            if(status.Text!=told && (status.Text==1 || status.Text==2)) { told=status.Text;language(told==1); }
            // What is known, also if this process does not live to the end.
            bool turn=last.Stage!=status.Stage || last.Pairs==0 && status.Pairs>0;
            last.Stage=status.Stage;
            last.Pairs=status.Pairs;
            if(turn) last.Write(path);
        }
        return second;
    }
    public void End(string reason)
    {
        last.End=reason==""?"ok":"failed";
        last.Reason=reason;
        last.Write(path);
    }
    public void Dispose()
    {
        if(permit!=null) { permit.Reset();permit.Dispose(); }
        if(status!=null) status.Dispose();
    }
    public static void Test()
    {
        Action<bool,string> need=delegate(bool ok,string what) { if(!ok) throw new Exception("Session: "+what); };
        string file=Path.GetTempFileName();
        int pid=-Process.GetCurrentProcess().Id, found=0;   // no process has this number
        string said="";
        try {
            using(var watch=new Watch(LastStart.Now("vr","running"),file,delegate(bool ja) { said+=ja?"j":"e"; },delegate { return found; })){
                Action beat=delegate { while(!watch.Step()) {} };
                Func<LastStart> seen=delegate { return LastStart.Load(file); };
                EventWaitHandle gate;
                beat();
                need(seen().End=="running" && !EventWaitHandle.TryOpenExisting(@"Local\AC6VR.Mission."+pid,out gate),"before the game");
                found=pid;
                beat();
                need(EventWaitHandle.TryOpenExisting(@"Local\AC6VR.Mission."+pid,out gate) && gate.WaitOne(0),"the permit comes with the game");
                using(gate)
                using(var map=MemoryMappedFile.CreateNew(Status.Name(pid),20)) using(var view=map.CreateViewAccessor()){
                    view.Write(0,2);view.Write(16,1);
                    beat();
                    need(seen().Stage==2 && said=="j","the first word of the MOD");
                    view.Write(0,4);view.Write(4,900);view.Write(16,2);
                    beat();beat();
                    need(seen().Stage==4 && seen().Pairs==900 && said=="je" && gate.WaitOne(0),"stereo");
                    view.Write(0,-2);
                    beat();
                    need(seen().Stage==-2 && !gate.WaitOne(0),"a headset that cannot be used: flat");
                    view.Write(0,5);beat();
                    need(seen().Stage==5 && !gate.WaitOne(0),"looking for it: still flat");
                    view.Write(0,1);beat();
                    need(gate.WaitOne(0),"it came after all: the permit is back without F8");
                    gate.Reset();beat();beat();
                    need(!gate.WaitOne(0),"what was switched off otherwise stays off");
                    view.Write(0,-2);beat();view.Write(0,1);beat();
                    need(!gate.WaitOne(0),"also after a bad moment");
                    view.Write(0,-2);beat();
                    view.Write(4,1500);
                    beat();
                }
                watch.End("");
                need(seen().End=="ok" && seen().Pairs==1500,"the end");
                watch.End("broke");
                need(seen().End=="failed" && seen().Reason=="broke","a bad end");
            }
        } finally { File.Delete(file); }
    }
}
