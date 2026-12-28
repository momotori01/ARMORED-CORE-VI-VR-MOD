using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;
using System.Text;

// "Play" in Steam follows the MOD's switch (docs/launcher.md). Steam starts Game\start_protected_game.exe. While the MOD is on, a
// copy of this program stands in its place, and the original waits beside it. The copy starts the MOD, offline and without the
// anti-cheat. Where it cannot, it puts the original back and starts that: the game can always be started.
//   start_protected_game.exe.ac6vr-original   the original, there exactly as long as the copy stands in its place
//   start_protected_game.exe.ac6vr-new, -old  for a moment, while they change places
// Every change of the place is one rename, so whenever the power goes, there is the original or the copy, never nothing.
sealed class SteamSwitch
{
    public const string Name="start_protected_game.exe";
    public const string Kept=".ac6vr-original", New=".ac6vr-new", Old=".ac6vr-old";
    // Behind the last byte of the copy: whose it is, and the MOD's folder beside Game.
    const string Mark="\nAC6VR stands here for start_protected_game.exe. Folder: ";
    // The originals looked at so far: their signature was valid. Another one has to have the signature.
    static string[] known={"41505E16657A08B14450F3002FDCF9CD67F5FFCB08DAA760CAC5A9010EA57933"};
    const string Signer="O=EasyAntiCheat Oy,";
    public enum State { Normal, On, Outdated, Stale, Broken, Foreign, Missing }
    static Action<string> step=delegate {};          // for the test: stops here

    readonly string file, exe;
    readonly bool ja;
    public SteamSwitch(string game,string launcher,bool japanese) { file=Path.Combine(game,Name);exe=launcher;ja=japanese; }
    string L(string j,string e) { return ja?j:e; }

    // ---- what is there
    static string Tail(string path)
    {
        using(var f=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete)){
            f.Seek(-Math.Min(f.Length,1024),SeekOrigin.End);
            using(var r=new StreamReader(f,Encoding.UTF8)) {
                string end=r.ReadToEnd();
                int at=end.LastIndexOf(Mark,StringComparison.Ordinal);
                return at<0?null:end.Substring(at+Mark.Length).TrimEnd('\n');
            }
        }
    }
    static byte[] Bytes(string path)
    {
        using(var f=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete)) {
            var all=new byte[f.Length];
            for(int n=0;n<all.Length;){ int got=f.Read(all,n,all.Length-n);if(got<1) throw new EndOfStreamException(path);n+=got; }
            return all;
        }
    }
    static bool Genuine(string path)
    {
        if(!File.Exists(path)) return false;
        using(var h=SHA256.Create()) if(Array.IndexOf(known,BitConverter.ToString(h.ComputeHash(Bytes(path))).Replace("-",""))>=0) return true;
        return Signed(path);
    }
    byte[] Copy()
    {
        var end=Encoding.UTF8.GetBytes(Mark+Path.GetFileName(Path.GetDirectoryName(Path.GetFullPath(exe)))+"\n");
        var all=Bytes(exe);
        Array.Resize(ref all,all.Length+end.Length);
        end.CopyTo(all,all.Length-end.Length);
        return all;
    }
    static bool Equal(byte[] a,byte[] b)
    {
        if(a.Length!=b.Length) return false;
        for(int i=0;i<a.Length;++i) if(a[i]!=b[i]) return false;
        return true;
    }
    public State Look()
    {
        if(!File.Exists(file)) return State.Missing;
        if(Tail(file)!=null) return !Genuine(file+Kept)?State.Broken:!File.Exists(exe) || Equal(Bytes(file),Copy())?State.On:State.Outdated;
        if(!Genuine(file)) return State.Foreign;
        return File.Exists(file+Kept) || File.Exists(file+New) || File.Exists(file+Old)?State.Stale:State.Normal;
    }
    // Files that the normal game does not have.
    public static List<string> Left(string game)
    {
        var found=new List<string>();
        string file=Path.Combine(game,Name);
        if(File.Exists(file) && Tail(file)!=null) found.Add("Game\\"+Name+" (AC6VR)");
        foreach(string end in new[]{Kept,New,Old}) if(File.Exists(file+end)) found.Add("Game\\"+Name+end);
        return found;
    }

    // ---- the change
    public void On()
    {
        var now=Look();
        if(now==State.On) return;
        if(now==State.Broken) throw Lost();
        if(now==State.Foreign || now==State.Missing && !Genuine(file+Kept))
            throw Not();
        Free();
        if(now==State.Normal || now==State.Stale){
            // The one in its place is the original. A second name for the same file: nothing is copied, nothing can be lost.
            File.Delete(file+Kept);
            if(!CreateHardLink(file+Kept,file,IntPtr.Zero)){
                Put(file+New,Bytes(file));
                Rename(file+New,file+Kept);
            }
            step("kept");
            if(!Genuine(file+Kept)) { File.Delete(file+Kept);throw new IOException(L("控えを作成できない。","The original could not be kept.")); }
        }
        Put(file+New,Copy());
        step("written");
        Rename(file+New,file);
        step("placed");
        if(Look()!=State.On) { Off();throw new IOException(L("切り替えを確認できない。元に戻した。","The change could not be confirmed. It was undone.")); }
    }
    // Afterwards the folder is as Steam made it, byte for byte. `running`: by the copy itself, whose own file stays until it has ended.
    public void Off(bool running=false)
    {
        var now=Look();
        if(now==State.Broken) throw Lost();
        if(now==State.On || now==State.Outdated || now==State.Missing && Genuine(file+Kept)){
            if(!running) Free();
            if(running && File.Exists(file)) {
                // A running program cannot be replaced under its only name, but under one of two.
                bool two=false;
                try { File.Delete(file+Old); } catch(UnauthorizedAccessException) { two=true; }   // cut off here the last time: this is the second name
                if(!two && !CreateHardLink(file+Old,file,IntPtr.Zero)) Rename(file,file+Old);     // a drive without second names
                step("moved");
            }
            Rename(file+Kept,file);
            step("back");
            now=Look();
        }
        if(now==State.Foreign || now==State.Missing) throw Not();
        // The original is in its place.
        foreach(string end in new[]{Kept,New,Old}) if(!running || end!=Old) File.Delete(file+end);
    }
    // Only Steam has the original now.
    public sealed class AskSteam : IOException { public AskSteam(string text):base(text) {} }
    AskSteam Not() { return new AskSteam(L("Game\\"+Name+" が本来の物ではない。","Game\\"+Name+" is not the original.")); }
    AskSteam Lost()
    {
        return new AskSteam(L("Game\\"+Name+" の控えが無いか、壊れている。","The kept original of Game\\"+Name+" is missing or damaged."));
    }
    static void Put(string path,byte[] all)
    {
        using(var f=new FileStream(path,FileMode.Create,FileAccess.Write,FileShare.None)) { f.Write(all,0,all.Length);f.Flush(true); }
        if(!Equal(Bytes(path),all)) throw new IOException(path);
    }
    // Not while the program runs, or while anything else has a hand on the file. For the start of the normal game: what the anti-cheat
    // began with must not be another file a moment later.
    void Free()
    {
        for(int i=0;File.Exists(file);++i) {
            try { using(new FileStream(file,FileMode.Open,FileAccess.ReadWrite,FileShare.Read)) return; }
            catch(IOException) { if(i>7) throw new IOException(L("Game\\"+Name+" が使用中。AC6 を終了してから、もう一度行う。","Game\\"+Name+" is in use. Close AC6, then try again.")); }
            System.Threading.Thread.Sleep(250);      // a virus scanner may be looking at it
        }
    }
    static void Rename(string from,string to)
    {
        for(int i=0;;++i) {
            if(MoveFileEx(from,to,1|8)) return;      // replace, and on the disk before it returns
            int error=Marshal.GetLastWin32Error();
            if(i>7 || error!=5 && error!=32) throw new IOException(new Win32Exception(error).Message+"  "+Path.GetFileName(to),unchecked((int)0x80070000|error));
            System.Threading.Thread.Sleep(250);      // a virus scanner may be looking at it
        }
    }
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)] static extern bool MoveFileEx(string from,string to,int how);
    [DllImport("kernel32.dll",SetLastError=true)] static extern IntPtr OpenProcess(int access,bool inherit,int pid);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr handle);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)] static extern bool QueryFullProcessImageName(IntPtr process,int how,StringBuilder name,ref int size);
    // Steam's start program of this game runs. Other games have one of the same name. One that cannot be asked counts,
    // but not one that has ended meanwhile (87), or is ending: it can be opened, but no longer says its name (31, and 5 for an instant).
    // The folder can have a second name: a junction, or a drive made with subst.
    public static bool Starting(string game)
    {
        bool found=false;
        foreach(var p in Process.GetProcessesByName(Path.GetFileNameWithoutExtension(Name))) using(p) {
            IntPtr h=OpenProcess(0x1000,false,p.Id);  // PROCESS_QUERY_LIMITED_INFORMATION
            var name=new StringBuilder(1024);
            int size=name.Capacity;
            if(h==IntPtr.Zero) found|=Marshal.GetLastWin32Error()!=87;
            else if(QueryFullProcessImageName(h,0,name,ref size)) found|=Path.GetFullPath(name.ToString()).StartsWith(Path.GetFullPath(game)+"\\",StringComparison.OrdinalIgnoreCase) || Package.Same(name.ToString(),Path.Combine(game,Name),false);
            if(h!=IntPtr.Zero) CloseHandle(h);
        }
        return found;
    }
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)] static extern bool CreateHardLink(string name,string file,IntPtr none);

    // ---- the copy, started by Steam
    public const int Normal=20;                      // AC6VR.exe --steam: the normal game, please. 0: played, 1: nothing more to do
    public static bool Stands { get { return Path.GetFileName(Me).Equals(Name,StringComparison.OrdinalIgnoreCase); } }
    static string Me { get { return System.Reflection.Assembly.GetExecutingAssembly().Location; } }
    // `ask`: a question with yes and no, `say`: a message.
    public static int Play(string line,Func<string,bool> ask,Action<string> say)
    {
        string me=Me, game=Path.GetDirectoryName(me), folder=Tail(me), launcher=folder==null?null:Path.GetFullPath(Path.Combine(game,"..",folder,"AC6VR.exe"));
        bool ja=GameLanguage.Japanese("","",GameLanguage.SteamOf(game),CultureInfo.CurrentUICulture.TwoLetterISOLanguageName=="ja");
        Func<string,string,string> t=delegate(string j,string e) { return ja?j:e; };
        int code=Normal;
        if(launcher!=null && File.Exists(launcher)){
            string why=null;
            try {
                using(var p=Process.Start(new ProcessStartInfo(launcher,"--steam"){UseShellExecute=false,WorkingDirectory=Path.GetDirectoryName(launcher)})) { p.WaitForExit();code=p.ExitCode; }
                if(code!=0 && code!=1 && code!=Normal) why="exit "+code.ToString("X",CultureInfo.InvariantCulture);
            } catch(Exception e) { why=e.Message; }
            if(why!=null && !ask(t("AC6VR.exe を起動できない。通常の AC6 を起動しますか？","AC6VR.exe could not be started. Start the normal game?")+"\n\n"+why)) return 1;
            if(why==null && code!=Normal) return code;
        }
        try { new SteamSwitch(game,launcher??me,ja).Off(true); }
        catch(Exception e) {
            say(e.Message+"\n\n"+t("Steam にファイルの確認を依頼する。終わってから、もう一度「プレイ」を押す。","Steam checks the game's files now. Press Play again when it is done."));
            Validate();
            return 1;
        }
        Launcher.Tidy();
        // The original, as Steam asked for it. Steam counts the programs that this one starts: it has a moment to see it.
        using(var p=Process.Start(new ProcessStartInfo(Path.Combine(game,Name),Arguments(line)){UseShellExecute=false,WorkingDirectory=Environment.CurrentDirectory})) p.WaitForExit(3000);
        Sweep(game);
        return 0;
    }
    // Steam's own "Verify integrity of game files": it fetches what is not as it should be.
    public static void Validate() { open("steam://validate/1888160"); }
    static Action<string> open=delegate(string link) { using(Process.Start(new ProcessStartInfo(link){UseShellExecute=true})) {} };
    // What follows the program on a command line, letter for letter.
    static string Arguments(string line)
    {
        int at=0;
        if(line.StartsWith("\"",StringComparison.Ordinal)) at=line.IndexOf('"',1)+1;
        else while(at<line.Length && line[at]!=' ') ++at;
        return at==0?"":line.Substring(at).Trim();
    }
    // The copy cannot delete its own file while it runs: another one of it, in the folder for temporary files, does it.
    static string Sweeper { get { return Path.Combine(Path.GetTempPath(),"AC6VR","sweep.exe"); } }
    static void Sweep(string game)
    {
        try {
            Directory.CreateDirectory(Path.GetDirectoryName(Sweeper));
            File.Copy(Path.Combine(game,Name+Old),Sweeper,true);
            using(Process.Start(new ProcessStartInfo(Sweeper,"--sweep \""+Path.Combine(game,Name)+"\""){UseShellExecute=false,WorkingDirectory=Path.GetTempPath()})) {}
        } catch(Exception) {}                        // a file that nobody uses stays, until the MOD's program is opened again
    }
    public static int Swept(string file)
    {
        for(int i=0;i<100;++i) {
            if(!File.Exists(file+Old)) return 0;
            try { if(Tail(file+Old)==null) return 1;File.Delete(file+Old); } catch(IOException) {} catch(UnauthorizedAccessException) {}
            System.Threading.Thread.Sleep(200);
        }
        return 1;
    }
    public static void ForgetSweeper()
    {
        try { if(Directory.Exists(Path.GetDirectoryName(Sweeper))) Directory.Delete(Path.GetDirectoryName(Sweeper),true); } catch(IOException) {} catch(UnauthorizedAccessException) {}
    }

    // ---- the signature of an original that is not among the known ones
    static bool Signed(string path)
    {
        try {
            if(!X509Certificate.CreateFromSignedFile(path).Subject.Contains(Signer)) return false;
        } catch(CryptographicException) { return false; }
        var info=new FileInfoW{Size=(uint)Marshal.SizeOf(typeof(FileInfoW)),Path=path};
        IntPtr at=Marshal.AllocHGlobal(Marshal.SizeOf(info));
        try {
            Marshal.StructureToPtr(info,at,false);
            var data=new Trust{Size=(uint)Marshal.SizeOf(typeof(Trust)),Screen=2,Union=1,File=at,Flags=0x1000|0x10};   // no window, no revocation, nothing from the net
            var action=new Guid("00AAC56B-CD44-11d0-8CC2-00C04FC295EE");
            return WinVerifyTrust(new IntPtr(-1),ref action,ref data)==0;
        } finally { Marshal.DestroyStructure(at,typeof(FileInfoW));Marshal.FreeHGlobal(at); }
    }
    [StructLayout(LayoutKind.Sequential,CharSet=CharSet.Unicode)] struct FileInfoW { public uint Size;[MarshalAs(UnmanagedType.LPWStr)] public string Path;public IntPtr Handle,Subject; }
    [StructLayout(LayoutKind.Sequential)] struct Trust { public uint Size;public IntPtr Policy,Sip;public uint Screen,Revocation,Union;public IntPtr File;public uint State;public IntPtr StateData,Url;public uint Flags,Context;public IntPtr Settings; }
    [DllImport("wintrust.dll")] static extern int WinVerifyTrust(IntPtr window,ref Guid action,ref Trust data);

    // The rest is tested with programs that really run: tests/test_steam_start.py.
    public static void Test()
    {
        Action<bool,string> need=delegate(bool ok,string what) { if(!ok) throw new Exception("Start from Steam: "+what); };
        const string path=@"S:\Steam Library\ARMORED CORE VI\Game\start_protected_game.exe";
        need(Arguments("\""+path+"\"")=="" && Arguments("\""+path+"\" -a \"b  c\"")=="-a \"b  c\"" && Arguments(@"C:\x.exe -a")=="-a" && Arguments(@"C:\x.exe")=="" && Arguments("")=="" && Arguments("\"x")=="","arguments");
        const string vdf="\"A\"\n{\n\t\"b\"\t\t\"no\"\n\t\"C\"\n\t{\n\t\t\"D\"\n\t\t{\n\t\t\t\"b\"\t\"deeper\"\n\t\t}\n\t\t\"b\"\t\t\"y\\\"\\\\s\"\n\t}\n}\n";
        need(SteamText.Value(vdf,"c","B")=="y\"\\s" && SteamText.Value(vdf,"b")=="no" && SteamText.Value(vdf,"C","x")==null,"Steam's text");
        foreach(string broken in new[]{"","}","{","\"A\"\n{\n\"C","\"A\" { \"C\" { \"b\" \"unfin","\0\0"}) need(SteamText.Value(broken,"C","b")==null,"a broken text");
        need(!Stands,"this is not the copy");
        string dir=Path.Combine(Path.GetTempPath(),"ac6vr-steam-"+Guid.NewGuid().ToString("N"));
        try {
            Directory.CreateDirectory(Path.Combine(dir,"Game"));
            var one=new SteamSwitch(Path.Combine(dir,"Game"),Me,false);
            need(one.Look()==State.Missing,"no file");
            File.WriteAllText(one.file,"something else");
            need(one.Look()==State.Foreign && Left(Path.Combine(dir,"Game")).Count==0,"another file");
            foreach(Action change in new Action[]{delegate { one.On(); },delegate { one.Off(); }}){
                bool refused=false;
                try { change(); } catch(IOException) { refused=true; }
                need(refused && Directory.GetFiles(Path.Combine(dir,"Game")).Length==1 && File.ReadAllText(one.file)=="something else","another file is left alone");
            }
        } finally { Directory.Delete(dir,true); }
    }
}
