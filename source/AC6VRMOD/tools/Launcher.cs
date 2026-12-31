using System;
using System.IO;
using System.IO.MemoryMappedFiles;
using System.Runtime.InteropServices;
using System.Text;
using System.Drawing;
using System.Diagnostics;
using System.Globalization;
using System.Security.Cryptography;
using System.Threading;
using System.Windows.Forms;

// The settings window and everything that starts the game (docs/launcher.md). The window's parts: SettingsView.cs, a session
// with the MOD: Session.cs, what "Play" in Steam starts: SteamStart.cs.
// AC6VR.cockpit.ini, what the player has chosen: lines NAME=digit, every name once. A name gets its line when it is chosen, so
// that a better first value of a later version still counts. The pause menu of the game changes the same file (src/pause_settings.hpp).
sealed class PlayerSettings
{
    public const string BodySize="BODY_SIZE", Body="BODY", HideHead="HIDE_HEAD", Startup="STARTUP", Filter="FILTER", Toggle="TOGGLE", StickPitch="STICK_PITCH", StickTurn="STICK_TURN", AllyTag="ALLY_TAG", StickDetach="STICK_DETACH", SenseLeft="SENSE_LEFT", SenseRight="SENSE_RIGHT", SeeThrough="SEE_THROUGH", Cutscenes="CUTSCENES", Light="LIGHT", View="VIEW", Display="DISPLAY", Mirror="MIRROR",
        Steady="STEADY", HeadBob="HEAD_BOB", HideArms="HIDE_ARMS", HideLegs="HIDE_LEGS", NearArms="NEAR_ARMS", PitchLock="PITCH_LOCK";        // src/view_choice.hpp
    sealed class Kind { public string Name; public int First, Least, Most=1; public bool Cabin, Told; }        // Told: the game hears of it also where nobody has chosen
    static readonly Kind[] Kinds={
        new Kind{Name=Body,Cabin=true,First=1}, new Kind{Name=Startup,Cabin=true,First=1}, new Kind{Name=Filter,Cabin=true,First=1}, new Kind{Name=Toggle,Cabin=true},
        new Kind{Name=HideHead}, new Kind{Name=StickPitch}, new Kind{Name=StickTurn}, new Kind{Name=AllyTag}, new Kind{Name=SeeThrough}, new Kind{Name=StickDetach},         // 0: as a fighter's, pulled back looks up; tilted to the side turns
        new Kind{Name=SenseLeft,First=2,Most=3}, new Kind{Name=SenseRight,First=1,Most=3},         // 3, 0, 1, 2 are the stages 1 to 4: viewchoice::stageOf
        new Kind{Name=Cutscenes,First=1,Told=true}, new Kind{Name=View}, new Kind{Name=Display}, new Kind{Name=Mirror,First=2,Most=2},
        new Kind{Name=Steady,First=1,Most=3}, new Kind{Name=HeadBob,First=3,Most=3,Told=true}, new Kind{Name=HideArms}, new Kind{Name=HideLegs}, new Kind{Name=NearArms}, new Kind{Name=PitchLock,First=1,Told=true},
        new Kind{Name=BodySize,First=3,Most=6}, new Kind{Name=Light,First=1,Least=1,Most=2}};           // src/light_level.hpp: 1 leaves out what nobody sees, 2 also the edge coarser
    // Always on now, or gone for good. Files of older versions have them.
    static readonly string[] Gone={"GAUGES","SHARPEN","AIM_FOLLOW","SPLIT","HITS","BOOT_SOUND","HIDE_WEAPONS","STICK_SWAP"};
    static readonly string[] AlwaysOn={"GAUGES","AIM_FOLLOW","SPLIT","HITS"};
    readonly System.Collections.Generic.Dictionary<string,int> chosen=new System.Collections.Generic.Dictionary<string,int>();
    static Kind Of(string name) { return Array.Find(Kinds,k=>k.Name==name); }

    // The lines of the file, those of a later version too. A damaged file is refused.
    static System.Collections.Generic.List<string> Lines(string path)
    {
        var lines=new System.Collections.Generic.List<string>();
        if(!File.Exists(path)) return lines;
        if(new FileInfo(path).Length>1024) throw new InvalidDataException();
        foreach(string line in File.ReadAllLines(path)){
            if(line=="") continue;
            int n=line.Length-2;
            bool ok=n>0 && line[n]=='=' && line[n+1]>='0' && line[n+1]<='9';
            for(int i=0;ok && i<n;++i) ok=line[i]>='A' && line[i]<='Z' || line[i]=='_';
            if(!ok || lines.Exists(l=>l.StartsWith(line.Substring(0,n+1),StringComparison.Ordinal))) throw new InvalidDataException();
            lines.Add(line);
        }
        return lines;
    }
    public static PlayerSettings Read(string path)
    {
        var o=new PlayerSettings();
        foreach(string line in Lines(path)){
            var k=Of(line.Substring(0,line.Length-2));
            int value=line[line.Length-1]-'0';
            if(k!=null && value<=k.Most) o.chosen[k.Name]=Math.Max(k.Least,value);
        }
        return o;
    }
    // A broken file must not leave every option off for good: it is set aside and the first values count.
    public static PlayerSettings Load(string path)
    {
        try { return Read(path); }
        catch(InvalidDataException) {
            File.Delete(path+".broken");
            File.Move(path,path+".broken");
            return new PlayerSettings();
        }
    }
    public int this[string name] { get { int value;return chosen.TryGetValue(name,out value)?value:Of(name).First; } set { chosen[name]=value; } }
    // The first time, on a PC without anything for a headset: on the monitor. Nothing that was ever kept is touched.
    public static void Begin(string path,Func<bool> none) { if(!File.Exists(path) && none()) Keep(path,Display,1); }
    // Changes one line and leaves the others as they are.
    public static void Keep(string path,string name,int value)
    {
        var lines=Lines(path);
        lines.RemoveAll(l=>Array.IndexOf(Gone,l.Substring(0,l.Length-2))>=0);
        string line=name+"="+value.ToString(CultureInfo.InvariantCulture);
        int at=lines.FindIndex(l=>l.StartsWith(name+"=",StringComparison.Ordinal));
        if(at<0) lines.Add(line); else lines[at]=line;
        string temp=path+"."+Guid.NewGuid().ToString("N")+".tmp";
        try {
            using(var s=new FileStream(temp,FileMode.CreateNew)){      // on the disk before it takes the old one's place: the PC may stop here
                byte[] all=Encoding.ASCII.GetBytes(string.Join("\r\n",lines)+"\r\n");
                s.Write(all,0,all.Length);
                s.Flush(true);
            }
            if(File.Exists(path)) File.Replace(temp,path,null);
            else File.Move(temp,path);
        } finally { File.Delete(temp); }
    }
    // For the game. What nobody has chosen is left to the game's own first value, but for the cabin's, which it takes as off, and those that are always told.
    public void Apply(ProcessStartInfo child,bool cabin)
    {
        var env=child.EnvironmentVariables;
        env["AC6VR_COCKPIT"]=cabin?"1":"0";
        foreach(string name in AlwaysOn) env["AC6VR_"+name]=cabin?"1":"0";   // read by versions before 42b
        env["AC6VR_SHARPEN"]=cabin?"1":"0";
        foreach(var k in Kinds)
            if(k.Cabin) env["AC6VR_"+k.Name]=cabin?this[k.Name].ToString(CultureInfo.InvariantCulture):"0";
            else if(k.Told || chosen.ContainsKey(k.Name)) env["AC6VR_"+k.Name]=this[k.Name].ToString(CultureInfo.InvariantCulture);
    }
    public static void Test()
    {
        Action<bool,string> need=delegate(bool ok,string what) { if(!ok) throw new Exception("Settings: "+what); };
        string path=Path.GetTempFileName();
        Func<bool,ProcessStartInfo> given=delegate(bool cabin) {
            var child=new ProcessStartInfo{UseShellExecute=false};
            foreach(var k in Kinds) child.EnvironmentVariables.Remove("AC6VR_"+k.Name);
            Load(path).Apply(child,cabin);
            return child;
        };
        try {
            var o=Read(path);
            need(o[Body]==1 && o[HideHead]==0 && o[Startup]==1 && o[Filter]==1 && o[Toggle]==0 && o[StickPitch]==0 && o[StickTurn]==0 && o[AllyTag]==0 && o[SeeThrough]==0 && o[StickDetach]==0 && o[SenseLeft]==2 && o[SenseRight]==1 && o[Cutscenes]==1 && o[Light]==1 && o[View]==0 && o[Display]==0 && o[Steady]==1 && o[HeadBob]==3 && o[HideArms]==0 && o[HideLegs]==0 && o[NearArms]==0 && o[PitchLock]==1 && o[Mirror]==2,"first values");
            need(o[BodySize]==3,"first size of the body");
            var env=given(true).EnvironmentVariables;
            need(env["AC6VR_BODY_SIZE"]==null,"no size chosen");
            need(env["AC6VR_COCKPIT"]=="1" && env["AC6VR_FILTER"]=="1" && env["AC6VR_BODY"]=="1" && env["AC6VR_HITS"]=="1" && env["AC6VR_SHARPEN"]=="1" &&
                 env["AC6VR_LIGHT"]==null && env["AC6VR_HIDE_HEAD"]==null && env["AC6VR_STICK_PITCH"]==null && env["AC6VR_STICK_TURN"]==null && env["AC6VR_ALLY_TAG"]==null && env["AC6VR_SEE_THROUGH"]==null && env["AC6VR_STICK_DETACH"]==null && env["AC6VR_SENSE_LEFT"]==null && env["AC6VR_SENSE_RIGHT"]==null && env["AC6VR_VIEW"]==null && env["AC6VR_DISPLAY"]==null && env["AC6VR_CUTSCENES"]=="1" &&
                 env["AC6VR_STEADY"]==null && env["AC6VR_HEAD_BOB"]=="3" && env["AC6VR_HIDE_ARMS"]==null && env["AC6VR_PITCH_LOCK"]=="1" && env["AC6VR_MIRROR"]==null,"nothing chosen");
            File.WriteAllText(path,"BODY=0\r\nCUTSCENES=0\r\nHEAD_BOB=1\r\nPITCH_LOCK=1\r\n");                 // chosen with an earlier version
            env=given(true).EnvironmentVariables;
            need(env["AC6VR_BODY"]=="0" && env["AC6VR_CUTSCENES"]=="0" && env["AC6VR_HEAD_BOB"]=="1" && env["AC6VR_PITCH_LOCK"]=="1","what was chosen before");
            foreach(string eye in new[]{"0","1"}) {                 // an eye chosen while there were only the two
                File.WriteAllText(path,"MIRROR="+eye+"\r\n");
                need(given(true).EnvironmentVariables["AC6VR_MIRROR"]==eye && Read(path)[Mirror]==eye[0]-'0',"the eye as chosen: "+eye);
            }
            File.WriteAllText(path,"HEAD_BOB=2\r\nPITCH_LOCK=0\r\nSTEADY=0\r\n");                 // the first values of before 42s, but chosen: they stay
            env=given(true).EnvironmentVariables;
            need(env["AC6VR_HEAD_BOB"]=="2" && env["AC6VR_PITCH_LOCK"]=="0" && env["AC6VR_STEADY"]=="0" && File.ReadAllText(path)=="HEAD_BOB=2\r\nPITCH_LOCK=0\r\nSTEADY=0\r\n","chosen like the first values of before");
            File.Delete(path);
            foreach(int grip in new[]{1,0}) foreach(int body in new[]{0,1}) {                 // no key in the game changes these two any more (42s)
                Keep(path,Toggle,grip);Keep(path,Body,body);
                env=given(true).EnvironmentVariables;
                need(env["AC6VR_TOGGLE"]==grip.ToString() && env["AC6VR_BODY"]==body.ToString(),"the grip and the pilot as chosen: "+grip+" "+body);
            }
            File.Delete(path);
            env=given(false).EnvironmentVariables;
            need(env["AC6VR_COCKPIT"]=="0" && env["AC6VR_SHARPEN"]=="0" && env["AC6VR_FILTER"]=="0" && env["AC6VR_HITS"]=="0","no cabin");
            File.WriteAllText(path,"BODY=1\r\nHIDE_WEAPONS=1\r\nSTICK_SWAP=1\r\nHIDE_ARMS=1\r\n");                 // the setting that was there for a day
            need(Read(path)[Body]==1 && Read(path)[HideArms]==1,"a file with the weapons");
            Keep(path,Body,0);
            need(File.ReadAllText(path).IndexOf("WEAPONS",StringComparison.Ordinal)<0 && Read(path)[HideArms]==1 && Read(path)[Body]==0,"the weapons are gone from the file");
            File.Delete(path);
            foreach(bool none in new[]{false,true}) {
                bool bare=none;
                Begin(path,()=>bare);
                need(File.Exists(path)==none && Read(path)[Display]==(none?1:0) && Read(path)[View]==0,"the first time");
            }
            foreach(string had in new[]{"","BODY=1\r\n","DISPLAY=0\r\n"}) { File.WriteAllText(path,had);Begin(path,()=>true);need(File.ReadAllText(path)==had,"not the first time"); }
            File.Delete(path);
            foreach(var k in Kinds) for(int value=k.Least;value<=k.Most;++value){
                Keep(path,k.Name,value);
                need(Read(path)[k.Name]==value && given(true).EnvironmentVariables["AC6VR_"+k.Name]==value.ToString(),"round trip "+k.Name);
            }
            need(File.ReadAllLines(path).Length==Kinds.Length,"every name once");
            // As version 41z and its pause menu wrote it, with a line of a later version.
            File.WriteAllText(path,"BODY=1\r\nSTARTUP=0\r\nFILTER=0\r\nGAUGES=0\r\nTOGGLE=1\r\nSHARPEN=1\r\nAIM_FOLLOW=0\r\nSPLIT=0\r\nHITS=0\r\nLIGHT=0\r\nBOOT_SOUND=2\r\nLATER_ONE=7\r\n");
            o=Load(path);
            env=given(true).EnvironmentVariables;
            need(o[Body]==1 && o[Startup]==0 && o[Filter]==0 && o[Toggle]==1 && o[Light]==1 && File.Exists(path),"an older file");
            need(env["AC6VR_HITS"]=="1" && env["AC6VR_SPLIT"]=="1" && env["AC6VR_GAUGES"]=="1" && env["AC6VR_AIM_FOLLOW"]=="1" && env["AC6VR_SHARPEN"]=="1" && env["AC6VR_LIGHT"]=="1","always on");
            Keep(path,View,1);
            need(File.ReadAllText(path)=="BODY=1\r\nSTARTUP=0\r\nFILTER=0\r\nTOGGLE=1\r\nLIGHT=0\r\nLATER_ONE=7\r\nVIEW=1\r\n","one line changed");
            const string Panel="MASTER_VOL=2\r\nVOICE_MUTE=1\r\nVOICE_VOL=6\r\nVOICE_VOL_LOW=9\r\n";          // the left panel of the cabin (src/panel_memory.hpp)
            File.WriteAllText(path,"BODY=1\r\n"+Panel);
            Keep(path,Light,2);Keep(path,Body,0);
            need(Read(path)[Light]==2 && File.ReadAllText(path)=="BODY=0\r\n"+Panel+"LIGHT=2\r\n","the lines of the cabin's panel");
            foreach(string bad in new[]{"BODY=1\nBODY=0","BODY","BODY=","BODY=12","body=1","=1","BODY =1","LIGHT=-1",new string('A',1100)+"=1","\0\0\0=1"}){
                File.WriteAllText(path,bad);
                bool refused=false;
                try { Read(path); } catch(InvalidDataException) { refused=true; }
                need(refused,"accepted "+bad.Substring(0,Math.Min(20,bad.Length)));
                need(Load(path)[Filter]==1 && !File.Exists(path) && File.Exists(path+".broken"),"a broken file is set aside");
            }
            foreach(string kept in new[]{"0","1","2","3"}) { File.WriteAllText(path,"STEADY="+kept+"\r\n");need(Read(path)[Steady]==kept[0]-'0',"the Stabilizer as it was kept: "+kept); }
            File.WriteAllText(path,"BODY=5\n");
            need(Read(path)[Body]==1,"a value that does not exist");
        } finally { File.Delete(path);File.Delete(path+".broken"); }
    }
}

// AC6VR.launcher.ini: what the window showed last. Unknown or damaged lines count as the default.
sealed class WindowChoices
{
    public bool CopySave;                // the next start copies the ordinary save, once (205). Off at first: a new save
    public bool Mod, High=true;          // Mod: on, also for a start from Steam (SteamSwitch). On at the first opening, without a file; a file counts as it is
    public string Language="";                                  // "" follows the game (GameLanguage)
    public string Seen="", Then="";                             // the text language the game had when it last ran, and Steam's then
    string path;
    static bool IsWord(string s) { return s.Length<=20 && Array.TrueForAll(s.ToCharArray(),c=>c>='a' && c<='z'); }
    public bool Read { get; private set; }                      // false: these are the first values only because the file could not be read
    public WindowChoices(string file) { path=file;Reload(); }
    // The window and the background process of a session both write the file.
    // False: it is there and cannot be read now. Then nothing changes here, and nothing may be written over it.
    public bool Reload()
    {
        string[] lines={};
        bool first=false;
        if(!Disk.Patient(delegate { first=!File.Exists(path);if(!first && new FileInfo(path).Length<1024) lines=File.ReadAllLines(path); })) return false;
        Read=true;
        Mod=first;
        High=true;
        CopySave=false;
        Language=Seen=Then="";
        foreach(string line in lines){
            int sep=line.IndexOf('=');
            if(sep<0) continue;
            string key=line.Substring(0,sep), value=line.Substring(sep+1);
            if(key=="LANGUAGE" && (value=="ja" || value=="en")) Language=value;
            if(key=="GAME_LANGUAGE" && (value=="ja" || value=="en")) Seen=value;
            if(key=="STEAM_LANGUAGE" && IsWord(value)) Then=value;
            if(key=="MOD") Mod=value=="1";
            if(key=="HIGH") High=value!="0";
            if(key=="SAVE") CopySave=value=="copy";
        }
        return true;
    }
    public bool Save()
    {
        return Read|=Disk.Patient(delegate { File.WriteAllText(path,"MOD="+(Mod?1:0)+"\r\nHIGH="+(High?1:0)+"\r\nLANGUAGE="+Language+"\r\nGAME_LANGUAGE="+Seen+"\r\nSTEAM_LANGUAGE="+Then+"\r\nSAVE="+(CopySave?"copy":"new")+"\r\n",Encoding.ASCII); });
    }
    public static void Test()
    {
        string file=Path.GetTempFileName();
        try {
            File.Delete(file);
            var c=new WindowChoices(file);
            if(!c.Mod || !c.High || c.CopySave || c.Language!="" || c.Seen!="" || c.Then!="") throw new Exception("Window defaults");
            c.Mod=false;
            if(!c.Save() || new WindowChoices(file).Mod) throw new Exception("Window off stays off");
            foreach(string older in new[]{"","LANGUAGE=en\r\n","MOD=0\r\nHIGH=1\r\nSAVE=yes\r\n"}) { File.WriteAllText(file,older);if(new WindowChoices(file).Mod || new WindowChoices(file).CopySave) throw new Exception("Window file of before"); }
            c.Mod=true;c.High=false;c.CopySave=true;c.Language="en";c.Seen="ja";c.Then="english";
            if(!c.Save()) throw new Exception("Window save");
            c=new WindowChoices(file);
            if(!c.Mod || c.High || !c.CopySave || c.Language!="en" || c.Seen!="ja" || c.Then!="english") throw new Exception("Window round trip");
            using(File.Open(file,FileMode.Open,FileAccess.Read,FileShare.None)) if(c.Reload() || !c.Mod || c.High || c.Seen!="ja" || new WindowChoices(file).Read) throw new Exception("Window file in use");
            if(!c.Reload() || !c.Mod) throw new Exception("Window file free again");
            File.WriteAllText(file,"MOD\nLANGUAGE=../x\nHIGH=maybe\nCOCKPIT=0\nVR=1\nMOD=yes\nGAME_LANGUAGE=fr\nSTEAM_LANGUAGE=../x\n");
            c=new WindowChoices(file);
            if(c.Mod || !c.High || c.Language!="" || c.Seen!="" || c.Then!="") throw new Exception("Window damaged file");
        } finally { File.Delete(file); }
    }
}

sealed class Launcher : Form
{
    static readonly string Root = AppDomain.CurrentDomain.BaseDirectory;
    static readonly string Run = Path.Combine(Root, "offline");
    static readonly string Game = Path.GetFullPath(Path.Combine(Root, "..", "Game"));
    static readonly string Loader = Path.Combine(Run, "me3", "bin", "me3.exe");
    static string Config = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData),"ArmoredCore6","GraphicsConfig.xml");
    static readonly WindowChoices choices = new WindowChoices(Path.Combine(Root,"AC6VR.launcher.ini"));
    static readonly string SizePath=Path.Combine(Root,"AC6VR.picture.ini");
    static readonly string SettingsPath=Path.Combine(Root,"AC6VR.cockpit.ini");
    static readonly string LastPath=Path.Combine(Root,"AC6VR.last-start.txt");
    static readonly string LogPath=Path.Combine(Root,"offline","addons","AC6VR.log");
    static bool Ja { get { return choices.Language==""?GameLanguage.Japanese(choices.Seen,choices.Then,GameLanguage.SteamOf(Root),CultureInfo.CurrentUICulture.TwoLetterISOLanguageName=="ja"):choices.Language=="ja"; } }
    readonly bool ja;        // the language of this window: the same from top to bottom, whatever changes meanwhile
    string L(string j, string e) { return ja ? j : e; }
    static string S(string j, string e) { return Ja ? j : e; }
    // Fixed at the top: the MOD on or off, and where and how the game is seen. Fixed at the bottom: the state and the start.
    // Between them the rest, in groups: a tab for each group, and the page of one of them, scrolling where it has to.
    // On a low screen (FHD at 150 %: 640 lines) the MOD's part, the tabs and the page scroll as one, in `middle`: else a page would have 40 lines.
    readonly Panel head=new Panel(), top=new Panel(), bar=new Panel(), list=new Panel(), bottom=new Panel(), middle=new Panel();
    static Func<int> room=delegate { return Screen.PrimaryScreen.WorkingArea.Height-SystemInformation.CaptionHeight-16; };      // others in the test
    readonly bool low;
    enum Group { Handling, OwnAc, Picture, More }        // the first three as in VR MENU (src/pause_settings.hpp)
    readonly Panel[] pages=new Panel[4];
    readonly int[] filled=new int[4];                    // how far down each page has something
    static Group shown;                                  // the window in another language opens on the same page
    Group into;                                          // where Row() puts the next one
    readonly Pick tabs;
    readonly Pick mode, language, size;
    readonly System.Collections.Generic.Dictionary<string,Pick> options = new System.Collections.Generic.Dictionary<string,Pick>();
    readonly Label state, normal, fromSteam, settingHint, news, sizeNote, lastText=new Label(), saveText=new Label(), finerText=new Label(), finerNote=new Label();
    readonly Push launch=new Push(), update=new Push(), report=new Push(), logs=new Push(), reset=new Push(), terms=new Push(), repair=new Push(), guide=new Push(), saveCopy=new Push(), saveBack=new Push(), finerDo=new Push(), finerTop=new Push();
    readonly Pick others;                // the player's other mods, beside this one (OtherMods.cs)
    readonly Push othersPick=new Push();
    readonly Label othersText=new Label();
    readonly Pick saveFirst;             // at the top, only while the MOD has no save: a new one, or a copy of the ordinary one
    readonly string[] cards;  // what stands beside MOD on and MOD off
    readonly string onCard;
    readonly int steamY;
    // A row for something that a part of the MOD has to know is there only with a MOD that knows it.
    static bool everyRow;    // for the test of the window's texts
    static byte[] mod;
    static bool Knows(string word)
    {
        if(everyRow) return true;
        string path=Path.Combine(Run,"addons","AC6VR.addon64");
        if(mod==null){
            mod=new byte[0];
            try { if(File.Exists(path)) mod=File.ReadAllBytes(path); } catch(IOException) {} catch(UnauthorizedAccessException) {}   // Faults says why
        }
        return Has(mod,Encoding.ASCII.GetBytes(word)) || Has(mod,Encoding.Unicode.GetBytes(word));
    }
    internal static bool Has(byte[] all,byte[] want)
    {
        for(int at=Array.IndexOf(all,want[0]);at>=0 && at+want.Length<=all.Length;at=Array.IndexOf(all,want[0],at+1)){
            int n=1;
            while(n<want.Length && all[at+n]==want[n]) ++n;
            if(n==want.Length) return true;
        }
        return false;
    }
    PlayerSettings settings=new PlayerSettings();
    bool saved=true;         // the settings could be written to the disk
    Support.Release latest;
    bool again;              // the same window in the other language
    enum Net { Nothing, Asks, Installs, Installed }
    Net net;                 // the update. While its files change and until the new program runs, nothing else can be done here
    bool locked;             // the game runs or starts: nothing here can be changed
    bool modded;             // and with the MOD: a session's background process was seen
    DateTime began;          // when that was noticed
    int seconds;             // since the start button
    LastStart last;
    readonly System.Windows.Forms.Timer watch = new System.Windows.Forms.Timer();
    Process session;         // started here
    Status status;           // of the running game
    Trouble trouble;         // what does not come up in it (Faults.cs)
    int game;
    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();

    internal static string Digest(string path)
    {
        using (var f = File.OpenRead(path))
        using (var h = SHA256.Create())
            return BitConverter.ToString(h.ComputeHash(f)).Replace("-", "");
    }
    static void Check()
    {
        string bad=new Faults(Root,Game,Config,Ja).First();
        if(bad!="") throw new Exception(bad);
        if (Process.GetProcessesByName("armoredcore6").Length>0)
            throw new Exception(S("AC6 は既に動作中。","AC6 is already running."));
    }
    static Process StartGame(string mode,bool cabin,PlayerSettings chosen,string pixels)
    {
        // The worker outlives the window so closing the GUI cannot strand VR settings.
        var child=new ProcessStartInfo(Exe,"--session-"+mode)
            {UseShellExecute=false,CreateNoWindow=true,WorkingDirectory=Root};
        chosen.Apply(child,cabin);
        child.EnvironmentVariables["AC6VR_GAME_SIZE"]=pixels;
        if(afterUpdate) child.EnvironmentVariables["AC6VR_UPDATED"]=Package.Published(Root);
        else child.EnvironmentVariables.Remove("AC6VR_UPDATED");
        afterUpdate=false;
        // Where the pause menu of the game keeps a changed value. A test run names its own file or none.
        if(mode.StartsWith("replay",StringComparison.Ordinal)) child.EnvironmentVariables["AC6VR_SETTINGS"]=SettingsPath;
        return Process.Start(child);
    }
    // A LIVE_QUEUE slot (build/tmp/ws-integrate/queue_run.py) already played the
    // one tone and waited 5 s, and holds the desktop turn for all its launches.
    // Only a live slot file with the same token, younger than 30 minutes, counts.
    static bool QueueSlot()
    {
        string token=Environment.GetEnvironmentVariable("AC6VR_QUEUE_SLOT");
        if(string.IsNullOrEmpty(token) || token.Length<16) return false;
        try {
            var slot=new FileInfo(Path.Combine(Root,"build","tmp","LIVE_QUEUE","slot.json"));
            return slot.Exists && (DateTime.Now-slot.LastWriteTime).TotalMinutes<30 &&
                   File.ReadAllText(slot.FullName).Contains("\"token\": \""+token+"\"");
        } catch { return false; }
    }
    // --test-headset: the headset path against our own OpenXR runtime
    // (tests/paced_runtime.cpp), to time it without a headset or SteamVR.
    // AC6VR_TEST_HEADSET names its manifest below build/. The loader ignores
    // XR_RUNTIME_JSON in an elevated process and would then start the
    // registered runtime, so an elevated launcher refuses.
    static bool testHeadset;
    static bool PrepareTestHeadset()
    {
        string name=Environment.GetEnvironmentVariable("AC6VR_TEST_HEADSET");
        if(string.IsNullOrEmpty(name)) return false;
        string file=Path.GetFullPath(Path.Combine(Root,name));
        string below=Path.GetFullPath(Path.Combine(Root,"build"))+Path.DirectorySeparatorChar;
        if(!file.StartsWith(below,StringComparison.OrdinalIgnoreCase) || !File.Exists(file) ||
           !File.ReadAllText(file).Contains("ac6vr_paced_runtime.dll")) return false;
        using(var me=System.Security.Principal.WindowsIdentity.GetCurrent())
            if(new System.Security.Principal.WindowsPrincipal(me).IsInRole(
                System.Security.Principal.WindowsBuiltInRole.Administrator)) return false;
        Environment.SetEnvironmentVariable("AC6VR_TEST_HEADSET",file);
        Environment.SetEnvironmentVariable("XR_RUNTIME_JSON",file);
        return testHeadset=true;
    }
    static GarageUpdate garageUpdate;
    const int UpdatingAfterExit=77;
    static bool afterUpdate;
    static int RunSession(string mode)
    {
        if(!testHeadset) Environment.SetEnvironmentVariable("AC6VR_TEST_HEADSET",null);
        using(var gate=new Mutex(false,@"Local\AC6VR.Launch")){
            try { if(!gate.WaitOne(0)) return 3; }
            catch(AbandonedMutexException) {}
            try {
                bool play=mode.StartsWith("replay",StringComparison.Ordinal);
                using(garageUpdate=play?new GarageUpdate(Root,Environment.GetEnvironmentVariable("AC6VR_UPDATED")==Package.Published(Root)):null) {
                    if(garageUpdate!=null) garageUpdate.Command(1); // Before the game reads the garage menu.
                    int code=LaunchAndWait(mode); // All game processes have exited and graphics settings have been restored.
                    if(garageUpdate!=null && garageUpdate.Pending && code==0 && record!=null && record.End=="ok" && Watch.Game()==0 &&
                       Support.CleanEnd(Root) && choices.Reload() && choices.Mod) {
                        string setup=garageUpdate.Finish(true);
                        if(setup!=null) {
                            using(Process.Start(new ProcessStartInfo(setup,"--restart-updated"){UseShellExecute=false,WorkingDirectory=Path.GetDirectoryName(setup)})) {}
                            return UpdatingAfterExit;
                        }
                    }
                    return code;
                }
            } finally { garageUpdate=null;gate.ReleaseMutex(); }
        }
    }
    // AC6VR_TEST_SAVE=1: a test that may finish a mission plays on its own copy of the VR save. The queue of the test
    // runs makes the copy and takes it away again; without one nothing starts.
    static string SessionProfile(string chosen)
    {
        if(Environment.GetEnvironmentVariable("AC6VR_TEST_SAVE")!="1") return chosen;
        string saves="";
        foreach(string folder in Directory.GetDirectories(Path.GetDirectoryName(Config)))
            if(File.Exists(Path.Combine(folder,"AC60000.ac6vrtest"))) saves+=folder;
        string text=File.ReadAllText(chosen), named=text.Replace("savefile = \"AC60000.ac6vr\"","savefile = \"AC60000.ac6vrtest\"");
        if(named==text || saves=="") throw new InvalidDataException("AC6VR_TEST_SAVE needs a copy of the save");
        string test=Path.Combine(Path.GetDirectoryName(chosen),"offline-test.me3");
        File.WriteAllText(test,named);
        return test;
    }
    // What this session's save is called, from the profile that me3 is given.
    internal static string SaveName(string profile)
    {
        foreach(string line in profile.Split('\n')){
            string one=line.Trim();
            if(!one.StartsWith("savefile",StringComparison.Ordinal)) continue;
            int from=one.IndexOf('"'), to=one.LastIndexOf('"');
            if(from>0 && to>from && one.Substring(8,from-8).Trim()=="=") return one.Substring(from+1,to-from-1);
        }
        return "";
    }
    static int LaunchAndWait(string mode)
    {
        Check();
        // What the MOD takes from the player's own game: there already, unless it could not be made or this start has no window.
        GameData.Prepare(Game,Run);
        string config=Config;
        string session=SessionProfile(OtherMods.Profile(Root,Game,HdTextures.Profile(Run)));
        var p = new ProcessStartInfo(Loader, "launch --profile \""+session+"\"");
        p.EnvironmentVariables["AC6VR_FINE_PARTS"]=HdTextures.ActivePack;
        p.WorkingDirectory=Run;
        p.UseShellExecute=false;
        p.CreateNoWindow=true;
        bool vrGarage=mode=="vr-garage";
        bool garage=mode=="garage-test" || vrGarage;
        // A foreground run must be declared before launch. Background
        // measurements stay silent and must not be promoted mid-session.
        bool operation=mode=="ac-test-operation";
        bool manual=mode=="ac-test-manual";
        bool acTest=mode=="ac-test" || operation || manual;
        bool inspect=mode=="core-inspect" || acTest;
        bool notify=mode=="core-garage-front" || inspect;
        // Memory research: silent, kept behind other windows, closed by the
        // lock holder (live_lock.py close) or after AC6VR_HOLD_MINUTES (max 20).
        bool hold=mode=="memory-garage";
        bool coreGarage=mode=="core-garage" || hold || notify;
        // AC6VR_BACKGROUND=1: the same mode entirely behind other windows
        // (AC6VRBoot focus answers and input isolation). No tone, no 5 s.
        bool behind=Environment.GetEnvironmentVariable("AC6VR_BACKGROUND")=="1" &&
                    ((garage && (!vrGarage || testHeadset)) || coreGarage);
        bool coreLog=coreGarage || mode=="core-log";
        if(garage || coreLog){
            string[] profiles=Directory.GetDirectories(Path.GetDirectoryName(config));
            int count=0;
            foreach(string profile in profiles){
                ulong id;
                if(!UInt64.TryParse(Path.GetFileName(profile),out id)) continue;
                var save=new FileInfo(Path.Combine(profile,"AC60000.ac6vr"));
                if(!save.Exists || save.Length<1024) throw new Exception("Garage test requires an existing VR save.");
                ++count;
            }
            if(count!=1) throw new Exception("Garage test requires a single local profile.");
        }
        bool high=garage || mode=="mock-hd" || mode=="replay-hd" || mode=="replay-hd-hud";
        bool panel=vrGarage || mode=="replay-hud" || mode=="replay-hd-hud";
        p.EnvironmentVariables["AC6VR_OFFLINE_PROFILE"]=coreGarage?"mock":vrGarage?"replay":garage?"motion":mode=="mock-hd"?"mock":mode.StartsWith("replay")?"replay":mode;
        // AC6VRBoot.dll keeps the game from the ordinary save by itself too (src/save_guard.hpp).
        p.EnvironmentVariables["AC6VR_SAVEFILE"]=SaveName(File.ReadAllText(session));
        p.EnvironmentVariables["AC6VR_CORE_GARAGE"]=coreGarage?"1":"0";
        p.EnvironmentVariables["AC6VR_CORE_INSPECT"]=inspect?"1":"0";
        p.EnvironmentVariables["AC6VR_AC_TEST"]=acTest?"1":"0";
        p.EnvironmentVariables["AC6VR_AC_TEST_OPERATION"]=operation?"1":"0";
        p.EnvironmentVariables["AC6VR_AC_TEST_MANUAL"]=manual?"1":"0";
        p.EnvironmentVariables["AC6VR_GARAGE_TEST"]=garage || coreGarage?"1":"0";
        p.EnvironmentVariables["AC6VR_MEMORY_HOLD"]=hold?"1":"0";
        p.EnvironmentVariables["AC6VR_BACKGROUND"]=behind?"1":"0";
        if(hold || behind) p.EnvironmentVariables["AC6VR_RETURN_FOCUS"]=GetForegroundWindow().ToInt64().ToString("X");
        else p.EnvironmentVariables.Remove("AC6VR_RETURN_FOCUS");
        string pixels=GraphicsSession.Size(Environment.GetEnvironmentVariable("AC6VR_GAME_SIZE"));
        p.EnvironmentVariables["AC6VR_HD"]=high?"1":"0";
        p.EnvironmentVariables["AC6VR_GAME_SIZE"]=pixels;
        p.EnvironmentVariables["AC6VR_HUD"]=panel?"1":"0";
        p.EnvironmentVariables["RESHADE_BASE_PATH_OVERRIDE"]=Run;
        p.EnvironmentVariables["ME3_TELEMETRY_ENABLED"]="false";
        bool stereo=mode!="probe" && mode!="passes" && !coreLog;
        // For a player, and in the headset check. A test run gives its own permit and leaves no record.
        bool played=mode.StartsWith("replay",StringComparison.Ordinal) || vrGarage && !testHeadset;
        // The game writes its logs anew. A recording whose zip nobody could make still needs those that are there now.
        if(played) { Support.Pack(Root,Game,config,true);Session.Keep(Root); }
        OtherMods.Note(Root,Game);
        try {
            // AC6VR_TEST_HMD_PICTURE=1: an AC TEST with the headset's picture (no antialiasing, no motion blur), in the
            // window size its driver expects. Restored after the game like every other session.
            if(coreLog && Environment.GetEnvironmentVariable("AC6VR_TEST_HMD_PICTURE")=="1") GraphicsSession.Begin(config,true,"1920x1080");
            else if(coreLog) GraphicsSession.BeginWindow(config);
            else if(stereo) GraphicsSession.Begin(config,high,pixels);
            else GraphicsSession.Restore(config);
            // Only an unattended AC TEST operation may suppress the foreground cue.
            // Keep all measurement and save isolation flags identical to an attended run.
            // Foreground runs: one tone, then 5 s for the user to stop before the
            // game starts (user rule, 2026-12-22). Background modes stay silent.
            if(notify && !behind && !(operation && Environment.GetEnvironmentVariable("AC6VR_QUIET")=="1") && !QueueSlot()){
                string tone=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Windows),"Media","Windows Notify.wav");
                if(File.Exists(tone)){
                    using(var player=new System.Media.SoundPlayer(tone)) player.PlaySync();
                } else System.Media.SystemSounds.Asterisk.Play();
                Thread.Sleep(5000);
            }
            string saves=LastStart.Saves(Path.GetDirectoryName(config));
            Own own=null;                                 // the normal game may start from Steam in the same seconds
            using(var watch=played?new Watch(record=LastStart.Now(How,"running"),LastPath,Speaks,delegate { return own==null?0:own.Game(); }):null)
            using(var proc=Process.Start(p)) {
                try {
                    own=new Own(proc.Id);
                    Follow(proc,watch,config);
                    // Some loader versions return before the game process does.
                    foreach(var game in Process.GetProcessesByName("armoredcore6")) using(game) if(!played || own.Has(game.Id)) Follow(game,watch,config);
                } finally {
                    if(record!=null) record.Save=saves!=LastStart.Saves(Path.GetDirectoryName(config));
                    if(watch!=null) watch.End(!proc.HasExited || proc.ExitCode!=0?S("MOD を読み込む me3 が止まった（終了コード ","me3, which loads the mod, stopped (code ")+(proc.HasExited?proc.ExitCode.ToString(CultureInfo.InvariantCulture):"?")+S("）。「問題を報告」の zip に、me3 の記録が入る。","). Its log is in the zip of \"Report a problem\"."):
                        watch.Seen?"":S("ゲームが始まらなかった。Steam が動作しているか確認すること。","The game did not start. Check that Steam is running."));
                }
                return proc.ExitCode;
            }
        } finally {
            if(stereo || coreLog) GraphicsSession.Restore(config);
            Support.Pack(Root,Game,config,true);   // also of a recording that the game did not finish
        }
    }
    static string How { get { return Environment.GetEnvironmentVariable("AC6VR_DISPLAY")=="1"?"desktop":"vr"; } }
    static void Follow(Process one,Watch watch,string config)
    {
        if(watch==null) while(!one.WaitForExit(1000)) Support.Pack(Root,Game,config,false);
        else while(!one.WaitForExit(Watch.Beat)) {
            if(watch.Step()) Support.Pack(Root,Game,config,false);
            if(garageUpdate!=null) garageUpdate.Poll(watch.GameId);
        }
    }
    // The language of the texts in the game, for the window's next start.
    static void Speaks(bool japanese)
    {
        string seen=japanese?"ja":"en", then=GameLanguage.SteamOf(Root);
        if(!choices.Reload() || choices.Seen==seen && choices.Then==then) return;
        choices.Seen=seen;
        choices.Then=then;
        choices.Save();
    }
    static bool? everyMesh;                 // the own test: as with every model, and as without any
    static bool Mesh(string name) { return everyMesh ?? File.Exists(Path.Combine(Run,"addons",name+".ac6mesh")); }
    static string Exe { get { return Path.Combine(Root,"AC6VR.exe"); } }
    bool Headset { get { return settings[PlayerSettings.Display]==0; } }
    // What can be chosen now. The chosen values stay in sight also where they do nothing.
    void RefreshOptions()
    {
        bool on=mode.Checked, still=locked || net>Net.Asks, open=on && !still;
        mode.Enabled=language.Enabled=reset.Enabled=!still;
        // On the monitor the window stays as the player has it in the game, and the row says so. The choice for VR is kept.
        size.Enabled=open && Headset;
        size.Instead=Headset?-1:0;
        sizeNote.Text=Headset?L("大きいほど外の景色が細かくなり、負荷も増える。操縦席の細かさは SteamVR の解像度で決まる。","Higher: sharper world outside, lower FPS. SteamVR's resolution sets how sharp the cockpit is."):
            L("デスクトップでは選択できない。ゲーム本体の画面設定の大きさで表示する。","Not used on the desktop: there the game keeps the size set in its own options.");
        foreach(var pair in options) pair.Value.Enabled=open && Usable(pair.Key);
        launch.Enabled=update.Enabled=!locked && net==Net.Nothing;
        launch.Text=locked?L("AC6 は動作中","AC6 is running"):!on?L("通常の AC6 を起動（Steam）","Start the normal game (Steam)"):
            Headset?L("VR で起動","Start in VR"):L("デスクトップで起動","Start on the desktop");
        launch.BackColor=on?Look.Accent:Color.FromArgb(232,236,241);
        launch.ForeColor=Look.Dark;
        settingHint.Text=!saved?L("設定を保存できない。今回の起動にのみ適用する。","Could not save. The settings count for this start only."):
            locked?InPause?L("ゲームの動作中。出撃中は、ポーズメニューの「VR MENU」で一部を変更できる。","The game is running. During a mission, VR MENU in the pause menu changes some of the settings."):
                L("ゲームの動作中は変更できない。","The game is running. Close it to change settings."):
            !on?L("MOD オフの間は適用されない。","Not used while the mod is off."):
            !Mesh("cockpit")?L("コクピットの素材が無い。コクピットなしで動作する。","The cockpit model is not installed, so the mod runs without it."):
            L("変更は即時保存。次回の起動から適用する。","Saved at once. Used from the next start.")+
                (InPause?L("出撃中は、ポーズメニューの「VR MENU」でも一部を変更できる。"," In a mission: pause menu, VR MENU."):"");
        settingHint.ForeColor=saved?Look.Note:Look.Warn;
        ShowSwitch();
        ShowFiner(open);
        ShowSave(!still);
        ShowOthers(open);
        if(!said) state.Text=locked?"":!on?L("Steam から通常の AC6 を起動する。","Starts the game through Steam, without the mod."):
            Headset?L("HMD を接続してから起動する。","Connect your headset before you start."):L("HMD は使用しない。モニターに表示する。","No headset needed: the picture is on your monitor.");
    }
    // On the monitor there are no VR controllers, no edge of the view and no second picture.
    static readonly string[] HeadsetOnly={PlayerSettings.PitchLock,PlayerSettings.Light,PlayerSettings.Toggle,PlayerSettings.StickPitch,PlayerSettings.StickTurn,PlayerSettings.SenseLeft,PlayerSettings.SenseRight,PlayerSettings.StickDetach,PlayerSettings.Mirror};
    static readonly string[] CockpitOnly={PlayerSettings.BodySize,PlayerSettings.HideHead,PlayerSettings.HideArms,PlayerSettings.HideLegs,PlayerSettings.NearArms,PlayerSettings.Steady,PlayerSettings.HeadBob,PlayerSettings.PitchLock,PlayerSettings.AllyTag,PlayerSettings.SeeThrough};
    bool Usable(string name)
    {
        if(!Headset && Array.IndexOf(HeadsetOnly,name)>=0) return false;
        if(Array.IndexOf(CockpitOnly,name)>=0 && settings[PlayerSettings.View]!=0) return false;      // the normal view shows the AC from outside
        return name==PlayerSettings.Display || name==PlayerSettings.Light || name==PlayerSettings.Mirror ||
               Mesh("cockpit") && (name!=PlayerSettings.Body || Mesh("pilot")) && (name!=PlayerSettings.Startup || Mesh("glove"));
    }
    bool said;       // the state line tells of something that happened
    bool showing;
    bool unread;            // they could not be read when the window opened
    void ShowChoices()
    {
        bool before=showing;
        showing=true;
        try { mode.Checked=choices.Mod;size.Value=choices.High?Array.IndexOf(GraphicsSession.Sizes,StoredSize())+1:0; }
        finally { showing=before; }
    }
    // The cockpit has a menu of its own for these (src/pause_settings.hpp). The normal view has only few of them there.
    bool InPause { get { return Knows("VR CONTROLS") && settings[PlayerSettings.View]==0; } }
    void ShowSaved()
    {
        settings=PlayerSettings.Load(SettingsPath);
        showing=true;
        try { foreach(var pair in options) pair.Value.Value=settings[pair.Key]; }
        finally { showing=false; }
    }
    static string StoredSize()
    {
        string stored=null;
        try { if(File.Exists(SizePath)) stored=File.ReadAllText(SizePath).Trim(); }
        catch(IOException) {} catch(UnauthorizedAccessException) {}
        return GraphicsSession.Sizes[Math.Max(0,Array.IndexOf(GraphicsSession.Sizes,stored))];
    }
    void Unsaved() { saved=false;RefreshOptions(); }
    void Keep(string name)
    {
        if(showing) return;
        settings[name]=options[name].Value;
        try { PlayerSettings.Keep(SettingsPath,name,settings[name]); }
        catch(IOException) { Unsaved(); } catch(UnauthorizedAccessException) { Unsaved(); } catch(InvalidDataException) { Unsaved(); }
        RefreshOptions();
    }
    void KeepChoices()
    {
        if(showing) return;
        choices.Mod=mode.Checked;
        choices.High=size.Value>0;
        bool ok=choices.Save();
        if(size.Value>0)
            try { File.WriteAllText(SizePath,GraphicsSession.Sizes[size.Value-1],Encoding.ASCII); }
            catch(IOException) { ok=false; } catch(UnauthorizedAccessException) { ok=false; }
        if(!ok) Unsaved();
        RefreshOptions();
    }
    // ---- larger pictures of the AC's parts (HdTextures.cs). A second program makes them beside this window, and goes on when the window is closed.
    const int FinerFew=2;                       // minutes. All 239 parts: 30 measured with an RTX 4080, 50 reckoned for a card with 10 to 12 GB
    Pick finer;                                 // null: no such row
    HdTextures.State pictures=new HdTextures.State();
    internal enum Making { None, Halt, Go, Remove, On, Off }
    Making todo, topDo;                         // of the row's button, and of the one at the top
    double left=-1;                             // seconds still to go as the window counts them, and the minutes it shows
    int minutes, leftAt;
    bool halting;                               // told to stop, and not stopped yet
    int soon;                                   // the program was just started: seconds until it is taken for one that did not
    static Func<HdTextures.State> larger=delegate { return HdTextures.Look(Run); };        // others in the test
    // This package brings the programs that enlarge. When they are gone all the same, an antivirus has them, and the row says so.
    static Func<bool> withTools=delegate {
        string list=Path.Combine(Root,"contents.json");
        try { return File.Exists(list) && File.ReadAllText(list).Contains("\"offline/hdtex/bin/"); } catch(IOException) {} catch(UnauthorizedAccessException) {}
        return false;
    };
    static Action<bool> useLarger=delegate(bool on) { HdTextures.Use(Run,on); };
    static Action<bool> makeLarger=delegate(bool all) { HdTextures.Begin(Exe,Run,all); };
    static Action haltLarger=delegate { HdTextures.Halt(Run); };
    static bool Wanted(HdTextures.State s) { return s.On && !s.Short; }
    // Everything that this card can use is there. An AC has about ten parts, so a list longer than that was the one of all parts.
    static bool Whole(HdTextures.State s) { return s.Made>0 && !s.Old && (s.Few?s.Missing==0:s.Ended==HdTextures.End.Ready && s.All>20); }
    // The time left goes down by the clock, and gently towards what was measured, so that it does not jump about.
    internal static double Calm(double shown,int measured,double passed)
    {
        if(measured<1) return -1;
        if(shown<0) return measured;
        shown-=passed;
        return Math.Max(1,shown+(measured-shown)*Math.Min(1,passed/20));
    }
    // The button at the top: what it does, the two short lines below it, and how much is done (below 0: no bar).
    internal static string AtTop(HdTextures.State s,bool soon,bool halting,bool ja,out Making todo,out string press,out double part,out bool warn)
    {
        Func<string,string,string> t=delegate(string j,string e) { return ja?j:e; };
        string size=(s.Size/1073741824.0).ToString("0.0",CultureInfo.InvariantCulture)+" GB", more=t("\n詳細は下の「映像」にある。","\nSee Picture below."), first=t("テクスチャ生成","Make textures"), on=t("続きから生成","Continue");
        int all=s.All>0?s.All:s.Few?10:239, done=s.Busy && s.All>0?s.Done:s.Made, rest=Math.Max(1,all-done);
        // All 239: 30 minutes measured with an RTX 4080, 50 reckoned for a card with 10 to 12 GB.
        int least=(int)Math.Ceiling(rest*30/239.0), most=(int)Math.Ceiling(rest*50/239.0);
        string about=s.Few?t("約 ","about ")+FinerFew+t(" 分"," min"):t("約 ","about ")+(least==most?"":least+t("〜","–"))+most+t(" 分"," min");
        todo=Making.None;
        press=first;
        part=-1;
        warn=false;
        if(s.Held && !s.Busy) return t("不具合を調査中。\nこの版では使えない。","Off in this version\nbecause of a fault.");
        if(s.Busy || soon) {
            press=halting?t("中断中","Stopping"):t("中断","Stop");
            part=s.Busy && s.All>0?s.Done/(double)s.All:0;
            if(s.Busy && !halting) todo=Making.Halt;
            if(!s.Busy || s.All<1) return t("作成の準備中\n目安 ","Getting ready\n")+about;
            return s.Done+(ja?"／":" / ")+s.All+(ja?"　":"   ")+Math.Min(99,(int)Math.Round(100*part))+" %\n"+(s.Left<1?t("目安 ","")+about:t("残り 約 ","about ")+Math.Max(1,(s.Left+30)/60)+t(" 分"," min left"));
        }
        bool whole=Whole(s);
        if(whole && s.On && !s.Short && !s.Small) { todo=Making.Off;press=t("高精細 使用中","In use");return s.Made+t(" 個・"," parts, ")+size+t("\n押すと標準に戻る。","\nPress for Standard."); }
        if(s.Small) { warn=true;return t("ビデオメモリが足りない。","Not enough graphics\nmemory."); }
        if(whole) {
            todo=Making.On;
            press=t("高精細を使用","Use them");
            warn=s.Short;
            return s.Short?t("ビデオメモリが不足し、\n標準に戻した。","Graphics memory ran\nshort: Standard now."):s.Made+t(" 個・"," parts, ")+size+t("\n今は標準で表示。","\nStandard is used now.");
        }
        if(!s.Tools) { warn=true;return t("作成プログラムが無い。","A program is missing.")+more; }
        if(s.Failed!=null) {
            todo=Making.Go;
            press=t("もう一度","Try again");
            warn=true;
            GameData.Fault why=s.Failed.Why;
            if(why==GameData.Fault.Card || why==GameData.Fault.ToolStart || why==GameData.Fault.Tools) {
                string tool=s.Failed.At.StartsWith("waifu2x",StringComparison.OrdinalIgnoreCase)?"waifu2x":
                    s.Failed.At.StartsWith("texconv",StringComparison.OrdinalIgnoreCase)?"texconv":"";
                if(why==GameData.Fault.Tools) return t("ツールを確認。","Check the tool.")+more;
                if(why==GameData.Fault.ToolStart) return t("ツール起動失敗。","Tool start failed.")+more;
                return (tool==""?t("画像の変換失敗。","Conversion failed."):tool+t(" で失敗。"," failed."))+more;
            }
            return (why==GameData.Fault.Room?t("空き容量が足りない。","The drive is too full."):why==GameData.Fault.Write?t("フォルダに書き込めない。","The folder is locked."):
                t("ゲームのデータの異常。","Game data problem."))+more;
        }
        long need=s.Few?s.NeedWorn:s.NeedAll;
        if(need>s.Free) { warn=true;return t("空き容量が足りない。\n約 ","The drive is too full:\n")+((need>>30)+1)+t(" GB が必要。"," GB are needed."); }
        todo=Making.Go;
        if(s.Old) { press=on;return t("ゲームの更新で、\n一部を作り直す。","The game was updated:\nsome are made again."); }
        if(done>0) { press=on;return done+(ja?"／":" / ")+all+t(" まで済み\n残り "," are done\n")+about+t(""," left"); }
        return s.Few?t("今の機体を高精細にする。\n約 "+FinerFew+" 分・2 GB","Finer parts for your AC:\nabout "+FinerFew+" min, 2 GB"):t("自機の部品を高精細に。\n約 30〜50 分・約 14 GB","Finer AC parts:\n30–50 min, 14 GB");
    }
    // How it stands, and what the button is for.
    internal static string Finer(HdTextures.State s,bool ja,out Making todo,out string press,out bool warn)
    {
        Func<string,string,string> t=delegate(string j,string e) { return ja?j:e; };
        string size=(s.Size/1073741824.0).ToString("0.0",CultureInfo.InvariantCulture)+" GB", of=s.Done+"／"+s.All;
        if(!ja) of=s.Done+" of "+s.All;
        todo=Making.None;
        press="";
        warn=false;
        if(s.Busy) {
            todo=Making.Halt;
            press=t("作成を中断","Stop making them");
            string left=s.Left<1?"":s.Left<90?t("（残り 1 分ほど）"," (about a minute left)"):t("（残り約 "," (about ")+(s.Left+30)/60+t(" 分）"," minutes left)");
            return (s.All<1?t("作成の準備中。","Getting ready."):t("作成中：","Being made: ")+of+left+t("。","."))+
                t("この画面を閉じても続く。\nゲームを始めると中断する。後で続きから作成できる。"," It goes on when this window is closed.\nIt stops when the game starts. You can make the rest later.");
        }
        if(s.Held) {
            if(s.Size>0) { todo=Making.Remove;press=t("作成した画像を削除","Delete the pictures"); }
            return t("不具合を調査中のため、この版では使えない。標準で表示する。","Off in this version because of a fault that is being looked into. Standard is used.")+
                (s.Size>0?t("\n作成した画像（"+size+"）は残っている。"," The pictures that were made are still there ("+size+")."):"");
        }
        string gone=s.Tools || Whole(s)?"":GameData.Words(new GameData.Failure(GameData.Fault.Tools,"offline\\hdtex\\bin"),ja);
        if(!Wanted(s)) {
            if(s.Size>0) { todo=Making.Remove;press=t("作成した画像を削除","Delete the pictures"); }
            warn=s.Short || s.Small || gone!="";
            return gone!="" && !s.Small?gone:s.Short?t("プレイ中にビデオメモリが不足したため、標準に戻した。\n「高精細」を選ぶと、もう一度使用する。","The graphics memory ran short while playing, so it is back to Standard.\nChoose High detail to use them again."):
                s.Small?t("このグラフィックボードでは、ビデオメモリが足りない。","This graphics card does not have enough memory for High detail."):
                s.Size>0?t("作成した画像（"+size+"）は残っている。","The pictures that were made are still there ("+size+")."):"";
        }
        if(s.Small) {
            warn=true;
            if(s.Size>0) { todo=Making.Remove;press=t("作成した画像を削除","Delete the pictures"); }
            return t("このグラフィックボードでは、ビデオメモリが足りない。標準で表示する。","This graphics card does not have enough memory for High detail. Standard is used.");
        }
        if(gone!="") { warn=true;return gone; }
        if(Whole(s)) return s.Few?t("今の機体の分を作成済み（"+size+"）。次回の起動から使用する。","Those of your current AC are ready ("+size+") and used from the next start."):t("作成済み（"+size+"）。次回の起動から使用する。","They are ready ("+size+") and used from the next start.");
        todo=Making.Go;
        press=s.Failed!=null?t("もう一度作成","Try again"):s.Old || s.Made>0?t("続きを作成","Make the rest"):t("作成を開始","Make them");
        if(s.Failed!=null) {
            warn=true;
            return GameData.Words(s.Failed,ja)+t("\n「問題を報告」で作成ログを保存できます。","\nUse \"Report a problem\" to save the texture logs.");
        }
        if(s.Old) return t("ゲームが更新された。変わったパーツだけを作り直す。それまでは標準で表示する。","The game was updated. Only the parts that changed are made again. Standard is used until then.");
        if(s.Few && s.Made>0 && s.Missing>0) return t("今の機体に、まだ作成していないパーツがある（"+s.Missing+" 個）。作成済みのパーツにだけ使用する。","Your current AC has parts that are not made yet ("+s.Missing+"). The finished ones are used.");
        return s.Made>0?t("作成は途中（","Not all of them are made (")+of+t("）。作成済みのパーツにだけ使用する。","). The finished ones are used."):t("まだ作成していない。標準で表示する。","They are not made yet. Standard is used.");
    }
    void ShowFiner(bool open)
    {
        if(finer==null) return;
        pictures=larger();
        string press;
        bool warn;
        int now=Environment.TickCount;
        left=pictures.Busy?Calm(left,pictures.Left,Math.Max(0,(now-leftAt)/1000.0)):-1;
        leftAt=now;
        if(left<0) minutes=0;
        else if(minutes==0 || Math.Abs(left/60-minutes)>.75) minutes=Math.Max(1,(int)Math.Round(left/60));
        if(pictures.Busy) pictures.Left=left<0?-1:minutes*60;
        else halting=false;
        string text=Finer(pictures,ja,out todo,out press,out warn);
        if(pictures.Busy) soon=0;
        else if(soon>0) { --soon;todo=Making.None;warn=false;text=L("作成の準備中。","Getting ready."); }
        ShowTop(open);
        if(finerText.Text!=text) finerText.Text=text;
        Grow(finerText,text==""?0:Tall(finerText,finerText.Width));
        finerText.ForeColor=warn?Look.Warn:Look.Text;
        if(todo!=Making.None && finerDo.Text!=press) finerDo.Text=press;
        finerDo.Visible=todo!=Making.None;
        finerDo.Enabled=open;
        bool before=showing;
        showing=true;
        try { finer.Checked=Wanted(pictures); } finally { showing=before; }
        finer.Enabled=open && !pictures.Held && (Wanted(pictures) || !pictures.Small && (pictures.Tools || pictures.Made>0));
    }
    void ShowTop(bool open)
    {
        string press;
        double part;
        bool warn;
        finerNote.Text=AtTop(pictures,soon>0,halting,ja,out topDo,out press,out part,out warn);
        finerNote.ForeColor=warn?Look.Warn:Look.Note;
        finerTop.Text=press;
        finerTop.Part=part;
        finerTop.Enabled=open && topDo!=Making.None;
        finerTop.BackColor=topDo==Making.Off?Look.Accent:Color.FromArgb(44,54,66);
        finerTop.ForeColor=topDo==Making.Off?Look.Dark:Look.Text;
        if(watch.Enabled && IsHandleCreated) TaskbarBar.Show(Handle,part);
    }
    void DoTop()
    {
        if(topDo==Making.Halt) { halting=true;todo=Making.Halt;DoFiner(); }
        else if(topDo!=Making.None) UseFiner(topDo!=Making.Off);
    }
    // A row whose text comes and goes: everything below it moves.
    void Grow(Label text,int height)
    {
        int more=height-text.Height, under=text.Bottom;
        if(more==0) return;
        var page=text.Parent;
        page.SuspendLayout();
        foreach(Control c in page.Controls) if(c!=text && c.Top>under) c.Top+=more;
        text.Height=height;
        page.ResumeLayout(true);
        Reach();
    }
    // ---- the player's other mods (OtherMods.cs)
    static string othersRoot=Root, othersGame=Game;      // others in the test
    OtherMods together;                                  // null: off
    string othersFrom="";                                // what is chosen, also while it is off
    void LookOthers()
    {
        together=OtherMods.Kept(othersRoot,out othersFrom)?OtherMods.Of(othersRoot,othersGame):null;
    }
    void ShowOthers(bool open)
    {
        bool was=showing, on=together!=null, warn=false;
        showing=true;
        others.Checked=on;
        showing=was;
        others.Enabled=open;
        othersPick.Enabled=open && on;
        string text=on?together.Words(ja,out warn):L("ほかの MOD は読み込まない。","No other mods are loaded.");
        if(othersText.Text!=text) othersText.Text=text;
        othersText.ForeColor=warn?Look.Warn:Look.Text;
        Grow(othersText,Tall(othersText,othersText.Width));
    }
    void KeepOthers(bool on,string from)
    {
        if(!OtherMods.Keep(othersRoot,on,from)) Tell(L("設定を保存できない。","Could not save."));
        LookOthers();
        RefreshOptions();
    }
    void ResetOthers() { KeepOthers(true,""); }
    // Whether the game can be started with the MOD depends on it.
    void AskAgain()
    {
        if(choices.Mod && !locked) Switch(true);
        ShowNormal();
    }
    ContextMenuStrip othersMenu;
    void PickOthers()
    {
        if(othersMenu!=null) othersMenu.Dispose();
        othersMenu=new ContextMenuStrip{Font=Font};
        Action<string> take=delegate(string from) { KeepOthers(true,from);AskAgain(); };
        foreach(var one in OtherMods.Find(othersRoot,othersGame)) {
            string from=one[0];
            othersMenu.Items.Add(new ToolStripMenuItem((OtherMods.Short(from)+"  ("+(one[1]=="folder"?L("フォルダ","folder"):one[1])+")").Replace("&","&&"),null,delegate { take(from); }){ToolTipText=from,Checked=together!=null && from==together.From});
        }
        if(othersMenu.Items.Count>0) othersMenu.Items.Add(new ToolStripSeparator());
        othersMenu.Items.Add(L("設定ファイルを選ぶ…","Choose a settings file..."),null,delegate {
            using(var d=new OpenFileDialog{Title=L("me3 か ModEngine 2 の設定ファイル","Settings of me3 or ModEngine 2"),Filter="me3, ModEngine 2 (*.me3; *.toml)|*.me3;*.toml"}) if(d.ShowDialog(this)==DialogResult.OK) take(d.FileName);
        });
        othersMenu.Items.Add(L("フォルダを選ぶ…","Choose a folder..."),null,delegate {
            using(var d=new FolderBrowserDialog{Description=L("差し替えファイル（regulation.bin、parts など）が入ったフォルダ","The folder with the changed files (regulation.bin, parts and so on)"),ShowNewFolderButton=false}) if(d.ShowDialog(this)==DialogResult.OK) take(d.SelectedPath);
        });
        if(othersFrom!="") othersMenu.Items.Add(L("自動に戻す","Back to automatic"),null,delegate { take(""); });
        othersMenu.Show(othersPick,new Point(0,othersPick.Height));
    }
    // On a low screen the page is as tall as what is on it.
    void Reach()
    {
        if(!low) return;
        int end=0;
        foreach(Control c in pages[(int)shown].Controls) end=Math.Max(end,c.Bottom);
        list.Height=end+14;
    }
    void UseFiner(bool on)
    {
        if(on && pictures.Held) { RefreshOptions();return; }
        try {
            useLarger(on);
            var now=larger();
            if(!on) { soon=0;if(now.Busy) haltLarger(); }
            else if(!now.Busy && now.Tools && !now.Small && !Whole(now)) { MakeFiner();return; }
        } catch(Exception e) { Tell(Faults.Words(e,ja)); }
        RefreshOptions();
    }
    void MakeFiner()
    {
        if(pictures.Held) return;
        try { makeLarger(!pictures.Few);soon=6; } catch(Exception e) { Tell(Faults.Words(e,ja)); }
        RefreshOptions();
    }
    void DoFiner()
    {
        if(todo==Making.Go) { MakeFiner();return; }
        try {
            if(todo==Making.Halt) haltLarger();
            else if(todo==Making.Remove && MessageBox.Show(this,L("作成した画像を削除しますか？\n\n高精細をもう一度使う時は、作り直しになる。","Delete the pictures that were made?\n\nTo use High detail again, they have to be made again."),
                "AC6VR",MessageBoxButtons.YesNo,MessageBoxIcon.Question,MessageBoxDefaultButton.Button2)==DialogResult.Yes) HdTextures.Remove(Run);
        } catch(Exception e) { Tell(Faults.Words(e,ja)); }
        RefreshOptions();
    }
    // ---- the MOD's own save (Session.cs, ModSave)
    static uint SteamUser()
    {
        try { using(var key=Microsoft.Win32.Registry.CurrentUser.OpenSubKey(@"Software\Valve\Steam\ActiveProcess")) return key==null?0:unchecked((uint)Convert.ToInt32(key.GetValue("ActiveUser",0),CultureInfo.InvariantCulture)); }
        catch(Exception) { return 0; }
    }
    static Func<string> savesAt=delegate { return Path.GetDirectoryName(Config); };          // others in the test
    static Func<uint> player=SteamUser;
    static string NewSavePath=Path.Combine(Root,"AC6VR.new-save.txt");                       // when the MOD's save began as a new one
    static ModSave SaveNow() { try { return ModSave.Find(savesAt(),player()); } catch(IOException) { return null; } catch(UnauthorizedAccessException) { return null; } }
    // Before every start with the MOD, from the window and from Steam. A save of the MOD is left as it is. Without one the start begins a new save, or
    // copies the ordinary one when that was chosen. It throws, and nothing starts, where the choice cannot be carried out.
    static void BeginSave()
    {
        var s=ModSave.Find(savesAt(),player());
        if(s!=null && s.HasMod) return;
        if(choices.CopySave) {
            if(s==null || !s.HasNormal) throw new IOException(S("普段のセーブが、この PC に無いので写せない。MOD オフで AC6 を 1 度起動すると、Steam のクラウドにあるセーブが届く。",
                "There is no normal save on this PC to copy. Start AC6 once with the mod off: a save in the Steam Cloud arrives then."));
            s.Renew(DateTime.Now);
            ForgetNewSave();
            choices.CopySave=false;       // once: a save of the MOD that is taken away later begins as a new one again
            choices.Save();
            return;
        }
        ModSave.Fresh(savesAt(),player());
        Disk.Patient(delegate { File.WriteAllText(NewSavePath,DateTime.Now.ToString("yyyy-MM-dd HH:mm",CultureInfo.InvariantCulture)+"\r\n",Encoding.ASCII); });
    }
    static void ForgetNewSave() { Disk.Patient(delegate { File.Delete(NewSavePath); }); }
    internal static string SaveBegan(string path)
    {
        string when="";
        DateTime at;
        try { if(File.Exists(path) && new FileInfo(path).Length<100) when=File.ReadAllText(path).Trim(); } catch(IOException) {} catch(UnauthorizedAccessException) {}
        return DateTime.TryParseExact(when,"yyyy-MM-dd HH:mm",CultureInfo.InvariantCulture,DateTimeStyles.None,out at)?when:"";
    }
    static string Day(DateTime at) { return at.ToString("yyyy-MM-dd HH:mm",CultureInfo.InvariantCulture); }
    static Func<Form,string,bool> sure=delegate(Form on,string text) { return MessageBox.Show(on,text,"AC6VR",MessageBoxButtons.YesNo,MessageBoxIcon.Question,MessageBoxDefaultButton.Button2)==DialogResult.Yes; };
    string SaveWords(ModSave s,bool began)
    {
        bool normal=s!=null && s.HasNormal, mod=s!=null && s.HasMod;
        return L("普段のセーブ：","Normal save: ")+(normal?Day(s.NormalAt):L("この PC に無い。","none on this PC."))+"\n"+
            L("MOD 用のセーブ：","The mod's save: ")+(mod?Day(s.ModAt):normal && choices.CopySave?L("まだ無い。最初の起動の時に、普段のセーブを写す。","none yet. The first start copies the normal one."):L("まだ無い。最初の起動の時に、新しく始まる。","none yet. The first start begins a new one."))+
            (mod && normal && began?"\n"+L("MOD 用のセーブは、普段のセーブの写しではない。最初から始まった物。","The mod's save is not a copy: it began as a new game."):"")+
            (s!=null && s.Kept.Length>0?"\n"+L("控え：","Kept from before: ")+Day(s.KeptAt)+(s.Kept.Length>1?L("（ほか "," (and ")+(s.Kept.Length-1)+L(" 個）"," more)"):""):"");
    }
    void ShowSave(bool free)
    {
        var s=SaveNow();
        bool began=SaveBegan(NewSavePath)!="";
        string text=SaveWords(s,began);
        if(saveText.Text!=text) saveText.Text=text;
        if(saveFirst!=null) {
            bool was=showing;
            showing=true;
            saveFirst.Value=choices.CopySave?1:0;
            showing=was;
            saveFirst.Enabled=free && s!=null && s.HasNormal && !s.HasMod;
        }
        Grow(saveText,Tall(saveText,saveText.Width));
        saveCopy.Enabled=free && s!=null && s.HasNormal;
        saveBack.Enabled=free && s!=null && s.Kept.Length>0;
    }
    void CopySave()
    {
        var s=SaveNow();
        if(locked || Playing() || s==null || !s.HasNormal) return;
        if(!sure(this,L("普段のセーブを、MOD 用のセーブへ写しますか？","Copy the normal save to the mod's save?")+"\n\n"+
                L("普段のセーブ：","Normal save: ")+Day(s.NormalAt)+"\n"+L("今の MOD 用のセーブ：","The mod's save now: ")+(s.HasMod?Day(s.ModAt):L("無い","none"))+
                (s.HasMod && s.ModAt>s.NormalAt?"\n"+L("MOD 用のセーブの方が新しい。","The mod's save is the newer one."):"")+"\n\n"+
                L("MOD の進行は、普段のセーブと同じになる。\n今の MOD 用のセーブは控えに残り、「前のセーブに戻す」で戻せる。\n普段のセーブは変更しない。",
                  "The mod then goes on from where the normal save is.\nThe mod's save of now is kept: \"Back to the one before\" brings it back.\nThe normal save is not changed."))) return;
        ChangeSave(delegate { s.Renew(DateTime.Now);ForgetNewSave(); },L("普段のセーブを写した。次の起動から使用する。","The normal save was copied. The next start uses it."));
    }
    void UndoSave()
    {
        var s=SaveNow();
        if(locked || Playing() || s==null || s.Kept.Length==0) return;
        if(!sure(this,L("MOD 用のセーブを、控えに戻しますか？","Bring back the mod's save that was kept?")+"\n\n"+
                L("控え：","Kept from before: ")+Day(s.KeptAt)+"\n"+L("今の MOD 用のセーブ：","The mod's save now: ")+(s.HasMod?Day(s.ModAt):L("無い","none"))+"\n\n"+
                L("今の MOD 用のセーブも、控えに残る。普段のセーブは変更しない。","The one of now is kept, too. The normal save is not changed."))) return;
        ChangeSave(delegate { s.Back(DateTime.Now); },L("MOD 用のセーブを、控えに戻した。","The mod's save of before is back."));
    }
    void ChangeSave(Action work,string done)
    {
        try { work();Tell(done);if(choices.CopySave) { choices.CopySave=false;choices.Save(); } }
        catch(IOException e) { Tell(L("セーブを変更できない。変更はない。","The save could not be changed. Nothing was changed.")+"\n"+Faults.Words(e,ja)); }
        catch(UnauthorizedAccessException e) { Tell(L("セーブを変更できない。変更はない。","The save could not be changed. Nothing was changed.")+"\n"+Faults.Words(e,ja)); }
        RefreshOptions();
    }
    void ResetAll()
    {
        if(MessageBox.Show(this,L("MOD の設定を、すべて初期値に戻しますか？\n\n言語と MOD オン／オフは変わらない。",
                                  "Set the mod's settings back to the defaults?\n\nThe language and MOD on/off stay as they are."),
                           "AC6VR",MessageBoxButtons.YesNo,MessageBoxIcon.Question,MessageBoxDefaultButton.Button2)!=DialogResult.Yes) return;
        try { File.Delete(SettingsPath);File.Delete(SizePath); }
        catch(IOException) { Unsaved();return; } catch(UnauthorizedAccessException) { Unsaved();return; }
        showing=true;
        try { size.Value=1; } finally { showing=false; }
        saved=true;
        ShowSaved();
        KeepChoices();
        if(finer!=null) UseFiner(false);
        ResetOthers();
        AskAgain();
        Tell(L("設定を初期値に戻した。","The settings are back to the defaults."));
    }

    // ---- the parts of the window
    static Label Say(Control on,int x,int y,int w,string text,Font font,Color colour,int h=0)
    {
        var label=new Label{Text=text,Font=font,ForeColor=colour,UseCompatibleTextRendering=false,UseMnemonic=false,AutoSize=false};
        label.SetBounds(x,y,w,h>0?h:Tall(label,w));
        on.Controls.Add(label);
        return label;
    }
    static int Tall(Label label,int w)
    {
        return TextRenderer.MeasureText(label.Text==""?" ":label.Text,label.Font,new Size(w,0),TextFormatFlags.WordBreak|TextFormatFlags.TextBoxControl|TextFormatFlags.NoPrefix).Height+2;
    }
    const int Side=24, Text1=404, Column=452, Span=268, Broad=Column+Span-Side;
    int rowY { get { return filled[(int)into]; } set { filled[(int)into]=value; } }
    readonly Font bold, large;
    void Show(Group group)
    {
        shown=group;
        for(int i=0;i<pages.Length;++i) pages[i].Visible=i==(int)group;
        Reach();
    }
    // One setting: a bold name, what it does, and its choices at the right.
    // `result`: room for a line or two that says how it went (`tall`: its height), before the dividing line.
    T Row<T>(string title,string note,T choice,int height=34,Label result=null,Control second=null,int tall=42) where T:Control
    {
        var page=pages[(int)into];
        Say(page,Side,rowY+10,Text1,title,bold,Look.Text);
        var text=Say(page,Side,rowY+33,Text1,note.TrimEnd('\n'),Font,Look.Note);
        if(choice!=null) {
            choice.SetBounds(Column,rowY+14,Span,height);
            choice.AccessibleName=title;
            page.Controls.Add(choice);
        }
        rowY=Math.Max(text.Bottom,choice==null?0:choice.Bottom);
        if(second!=null) {
            second.SetBounds(Column,choice.Bottom+6,Span,34);
            page.Controls.Add(second);
            rowY=Math.Max(rowY,second.Bottom);
        }
        if(result!=null) {
            result.Font=Font;
            result.UseCompatibleTextRendering=result.UseMnemonic=false;
            result.SetBounds(Side,rowY+6,Broad,tall);
            page.Controls.Add(result);
            rowY=result.Bottom-6;
        }
        rowY+=12;
        page.Controls.Add(new Panel{BackColor=Look.Line,Bounds=new Rectangle(Side,rowY,Broad,1)});
        return choice;
    }
    Pick Option(string key,string title,string note,params string[] names)
    {
        var values=new int[names.Length];
        int least=key==PlayerSettings.Light?1:0;
        for(int i=0;i<names.Length;++i) values[i]=key==PlayerSettings.Steady?new[]{0,3,1,2}[i]:key==PlayerSettings.Mirror?new[]{0,2,1}[i]:key==PlayerSettings.SenseLeft || key==PlayerSettings.SenseRight?new[]{3,0,1,2}[i]:i+least;       // kSteadyOrder in src/pause_settings.hpp: 1 and 2 are older than low
        // Side by side, or one above the other when a name needs the whole width.
        bool wide=Array.Exists(names,n=>TextRenderer.MeasureText(n,bold,Size.Empty,TextFormatFlags.NoPrefix).Width>(Span-4*(names.Length-1))/names.Length);
        var pick=new Pick(names,values,wide?1:0);
        options.Add(key,pick);
        return Row(title,note,pick,wide?38*names.Length-4:34);
    }
    // On, then off.
    Pick Switch(string key,string title,string note,string on,string off)
    {
        var pick=new Pick(new[]{on,off},new[]{1,0});
        options.Add(key,pick);
        return Row(title,note,pick);
    }
    // The two choices under the MOD's switch.
    int Wide2(string key,int x,int y,int w,string title,string note,params string[] names)
    {
        Say(top,x,y,w,title,bold,Look.Text);
        var pick=new Pick(names,new[]{0,1}){Font=Font,AccessibleName=title};
        pick.SetBounds(x,y+24,w,36);
        top.Controls.Add(pick);
        options.Add(key,pick);
        return Say(top,x,y+64,w,note,Font,Look.Note).Bottom;
    }
    // `test`: only the texts matter, nothing is read or put back.
    Launcher(bool test=false)
    {
        Support.Japanese=ja=Ja;
        Text="AC6VR";
        Font=new Font(Look.Face(ja),10);
        bold=new Font(Font.FontFamily,10.5f,FontStyle.Bold);
        large=new Font(Font.FontFamily,14,FontStyle.Bold);
        BackColor=Look.Back;
        ForeColor=Look.Text;
        AutoScaleMode=AutoScaleMode.Dpi;
        FormBorderStyle=FormBorderStyle.FixedSingle;
        MaximizeBox=false;
        StartPosition=FormStartPosition.CenterScreen;
        // The whole height of the screen helps here, but never more than there is.
        ClientSize=new Size(Side*2+Broad+SystemInformation.VerticalScrollBarWidth,Math.Min(990,room()));
        low=ClientSize.Height<800;
        int wide=ClientSize.Width-Side*2;

        // ---- the very top: the version, the language, and the update and the bug report, in sight without scrolling
        head.Dock=DockStyle.Top;
        head.BackColor=Look.Bar;
        string version=Package.Label(Root);
        var title=new Font("Segoe UI",18,FontStyle.Bold);
        var name=Say(head,Side-4,12,TextRenderer.MeasureText("AC6VR",title).Width,"AC6VR",title,Look.Text);
        Say(head,name.Right+4,23,240,version==""?new Faults(Root,Game,Config,ja).Place()!=""?"":Package.Built(Root)?L("開発用のフォルダ","Development folder"):L("バージョン不明","Unknown version"):L("バージョン ","Version ")+version,Font,Look.Note);
        language=new Pick(new[]{L("自動","Auto"),"日本語","English"},new[]{0,1,2}){AccessibleName=L("言語","Language"),Value=choices.Language==""?0:choices.Language=="ja"?1:2};
        language.SetBounds(ClientSize.Width-Side-246,18,246,28);
        head.Controls.Add(language);
        language.CheckedChanged+=delegate {
            choices.Language=language.Value==0?"":language.Value==1?"ja":"en";
            choices.Save();
            again=true;
            BeginInvoke(new Action(Close));
        };
        update.SetBounds(Side,58,164,36);
        report.SetBounds(update.Right+8,58,164,36);
        head.Controls.Add(update);
        head.Controls.Add(report);
        Say(head,report.Right+14,57,wide-(report.Right+14-Side),L("更新：設定とセーブは変わらない。\n報告：記録と設定を zip にまとめる。送信はしない。","Update: your settings and saves are kept.\nReport: logs and settings in a zip. Nothing is sent."),Font,Look.Note);
        news=Say(head,Side,NewsY,wide,"",Font,Look.Text);
        logs.SetBounds(Side+wide-196,NewsY,196,34);
        head.Controls.Add(logs);
        News(Package.Wrong(Root,"AC6VR.exe")!=""?L("AC6VRMOD の AC6VR.exe が、このバージョンの物と違う。この窓を閉じる。",
            "The AC6VR.exe in AC6VRMOD is not the one of this version. Close this window. ")+Package.Again(ja):"","","",true);

        // ---- the MOD on or off, and where and how the game is seen
        top.Dock=DockStyle.Top;
        top.BackColor=Look.Bar;
        onCard=L("公式のオンラインは使用できず、\nこのMODのCOOPのみ使用できます。\nMOD 専用のセーブを使用。\n初めは新しいセーブで始まる。","Official online play is not\navailable, only this mod's COOP.\nThe mod uses a save of its own,\nwhich begins as a new one.");
        cards=new[]{onCard,L("通常の AC6 を起動。\nオンラインも使用できる。","The normal game.\nOnline works as usual.")};
        mode=new Pick(new[]{L("MOD オン","MOD on"),L("MOD オフ","MOD off")},new[]{1,0},2,cards){Font=Font,AccessibleName=L("MOD のオン／オフ","MOD on or off")};
        mode.SetBounds(Side,2,wide,Math.Max(46,TextRenderer.MeasureText(onCard,Font,Size.Empty,TextFormatFlags.NoPrefix).Height+8));
        top.Controls.Add(mode);
        int half=(wide-20)/2, under=mode.Bottom+12, y=under;
        bool screens=Knows("Display: desktop"), views=Knows("AC6VR_VIEW");
        pictures=larger();
        bool makes=pictures.Tools || withTools();      // else the programs that enlarge are not part of this package
        int narrow=screens && makes?(half-10)/2:half;     // beside it: the button that makes the larger pictures
        if(screens) y=Math.Max(y,Wide2(PlayerSettings.Display,Side,under,narrow,L("表示先","Shown on"),
            narrow<half?L("VR：HMD\nデスクトップ：モニター","VR: in the headset.\nDesktop: the monitor."):
            L("VR：HMD に表示する。\nデスクトップ：HMD なしで、モニターに表示する。","VR: in the headset.\nDesktop: on the monitor, without a headset."),L("VR","VR"),L("デスクトップ","Desktop")));
        if(narrow<half) {
            Say(top,Side+narrow+10,under,narrow,L("テクスチャ","Textures"),bold,Look.Text);
            finerTop.SetBounds(Side+narrow+10,under+24,narrow,36);
            finerTop.Click+=delegate { DoTop(); };
            top.Controls.Add(finerTop);
            finerNote.Font=Font;
            finerNote.UseCompatibleTextRendering=finerNote.UseMnemonic=false;
            finerNote.Text="1\n2";
            finerNote.SetBounds(Side+narrow+10,under+64,narrow,Tall(finerNote,narrow));
            top.Controls.Add(finerNote);
            y=Math.Max(y,finerNote.Bottom);
        }
        if(views) y=Math.Max(y,Wide2(PlayerSettings.View,screens?Side+half+20:Side,under,half,L("画面","View"),
            L("コクピット：AC の操縦席から操縦する。\n通常画面：ゲーム本来の視点と表示。"+(Knows("VR CONTROLS")?"出撃中も変更可。":""),"Cockpit: from the AC's seat. Normal view: the game's own camera and HUD."+(Knows("VR CONTROLS")?" Can be changed in a mission.":"")),L("コクピット","Cockpit"),L("通常画面","Normal view")));
        y+=screens || views?10:0;
        // The size of the picture stands here, and nowhere else: on a page of its own nobody found it.
        int beside=Side+TextRenderer.MeasureText(L("解像度","Resolution"),bold).Width+6;
        Say(top,Side,y,beside-Side,L("解像度","Resolution"),bold,Look.Text);
        sizeNote=Say(top,beside,y+1,Side+wide-beside,"",Font,Look.Note,20);
        size=new Pick(new[]{L("ゲームの設定のまま","Game setting"),"2560×1440","3200×1800","3840×2160"},new[]{0,1,2,3}){Font=Font,AccessibleName=L("解像度","Resolution")};
        size.SetBounds(Side,y+24,wide,34);
        top.Controls.Add(size);
        y=size.Bottom+8;
        var before=everyRow?null:SaveNow();
        if(everyRow || before==null || !before.HasMod) {
            int from=Side+TextRenderer.MeasureText(L("MOD 用のセーブ","The mod's save"),bold).Width+10;
            Say(top,Side,y+7,from-Side,L("MOD 用のセーブ","The mod's save"),bold,Look.Text);
            saveFirst=new Pick(new[]{L("最初から","Begin a new one"),before==null || !before.HasNormal?L("今のセーブを写す（この PC に無い）","Copy your save (none on this PC)"):L("今のセーブを写す（","Copy your save (")+Day(before.NormalAt)+L("）",")")},new[]{0,1}){Font=Font,AccessibleName=L("MOD 用のセーブ","The mod's save"),Value=choices.CopySave?1:0};
            saveFirst.SetBounds(from,y,Side+wide-from,34);
            top.Controls.Add(saveFirst);
            y=saveFirst.Bottom+8;
        }
        steamY=y;
        fromSteam=Say(top,Side,y,wide,"",Font,Look.Note,22);
        repair.SetBounds(Side+wide-196,y+16,196,34);
        repair.Click+=delegate { Repair(); };
        top.Controls.Add(repair);
        normal=Say(top,Side,y+20,wide,"",Font,Look.Note,22);
        top.Height=y+50;

        // ---- middle: the settings
        list.Dock=DockStyle.Fill;
        list.BackColor=Look.Back;
        for(int i=0;i<pages.Length;++i){
            pages[i]=new Panel{Dock=DockStyle.Fill,AutoScroll=!low,BackColor=Look.Back};
            list.Controls.Add(pages[i]);
        }
        bar.Dock=DockStyle.Top;
        bar.BackColor=Look.Back;
        bar.Height=Pick.TabHeight+30;
        tabs=new Pick(new[]{L("視点と操作","Motion and controls"),L("自機の表示","Pilot and own AC"),L("映像","Picture"),L("そのほか","More")},new[]{0,1,2,3}){Font=Font,AccessibleName=L("設定のまとまり","Groups of settings"),Value=(int)shown,Tab=true,Dock=DockStyle.Top,Height=Pick.TabHeight};
        tabs.CheckedChanged+=delegate { Show((Group)tabs.Value); };
        bar.Controls.Add(tabs);
        settingHint=Say(bar,Side,Pick.TabHeight+7,wide,"",Font,Look.Note,22);
        into=Group.Picture;
        if(makes) {
            finer=Row(L("AC のテクスチャ","AC textures"),
                pictures.Few?L("AC の表面の画像。高精細：今の機体を 2 倍の細かさで表示。\n最初に選んだ時に、自分のゲームのデータから作成する。\n約 "+FinerFew+" 分と、2 GB の空き容量が必要。",
                  "The surface pictures of the AC parts. High detail: twice as fine, for your current AC. The first time, they are made from your own game data: about "+FinerFew+" minutes, 2 GB of free space."):
                L("AC の全パーツの表面の画像。高精細：2 倍の細かさで表示する。\n最初に選んだ時に、自分のゲームのデータから作成する。\n約 30〜50 分と、14 GB の空き容量が必要。",
                  "The surface pictures of all AC parts. High detail: twice as fine. The first time, they are made from your own game data: about 30 to 50 minutes, 14 GB of free space."),
                new Pick(new[]{L("標準","Standard"),L("高精細","High detail")},new[]{0,1}),34,finerText,finerDo,0);
            finerDo.Click+=delegate { DoFiner(); };
        }
        if(Knows("AC6VR_ALLY_TAG"))
            Option(PlayerSettings.AllyTag,L("僚機の名前","Ally tag"),
                L("オン：僚機の名前と AP を機体の上に表示。\n右の操作盤の ALLY TAG と同じ設定。",
                  "On: your allies' names and AP above their ACs. The same as the key ALLY TAG on the right console."),L("オフ","Off"),L("オン","On"));
        if(Knows("AC6VR_SEE_THROUGH"))
            Option(PlayerSettings.SeeThrough,L("正面モニターの透過","Centre display"),
                L("透過：正面モニターの字の後ろに、外の景色が透けて見える。\nモニターの下のボタン DISPLAY と同じ設定。",
                  "See-through: the view outside shows through behind its readouts. The same as the button DISPLAY below it."),L("通常","Normal"),L("透過","See-through"));
        Option(PlayerSettings.Light,L("視野の端を粗く描く","Coarser edges of the view"),
            L("視野の端だけを粗く描画し、負荷を下げる。\n目だけを動かして端を見ると、粗さが見える場合がある。",
              "Draws the edge of your view more coarsely to reduce the load. You may notice it if you look there without turning your head."),L("切","Off"),L("入","On"));
        into=Group.OwnAc;
        Option(PlayerSettings.Body,L("パイロット","Pilot"),
            L("コクピットに表示する自分の体。\n手だけ：手袋のみ。全身：着座した体も表示する。","Hands only: just the gloves. Full body: the seated pilot too."),L("手だけ","Hands only"),L("全身","Full body"));
        if(Knows("AC6VR_BODY_SIZE")){
            var tall=new Pick(new[]{"150 cm","160 cm","165 cm","170 cm","175 cm","180 cm","190 cm"},new[]{0,1,2,3,4,5,6},4);         // src/body_size.hpp
            options.Add(PlayerSettings.BodySize,tall);
            Row(L("体格","Body size"),
                L("操縦席の自分の体と手の大きさ。\n自分の身長に近いものを選ぶ。目の高さは変わらない。\n出撃中も、VR MENU で変更できる。",
                  "How big your own body and hands are in the cockpit. Choose the one nearest to your height. Your eyes stay where they are. Also in VR MENU during a mission."),tall,72);
        }
        if(Knows("AC6VR_HIDE_HEAD"))
            Option(PlayerSettings.HideHead,L("自機の頭部","Your AC's head"),
                L("コクピットから見える自機の頭部。\n表示：見上げると顎が視界に入る。\n非表示：自分の視界からのみ消す。",
                  "The head of your AC, seen from the cockpit. Show: its chin is in sight when you look up. Hide: gone from your own view only."),L("表示","Show"),L("非表示","Hide"));
        if(Knows("AC6VR_HIDE_ARMS"))
            Option(PlayerSettings.HideArms,L("自機の腕部と武器","Your AC's arms and weapons"),
                L("コクピットから見える自機の腕部と、手と肩の武器。\n非表示：自分の視界からのみ消す。弾と発射の光は見える。",
                  "The arms of your AC and the weapons on its hands and shoulders, seen from the cockpit. Hide: gone from your own view only. Shots and muzzle flashes stay."),L("表示","Show"),L("非表示","Hide"));
        if(Knows("AC6VR_HIDE_LEGS"))
            Option(PlayerSettings.HideLegs,L("自機の脚部","Your AC's legs"),
                L("コクピットから見える自機の脚部。\n非表示：自分の視界からのみ消す。",
                  "The legs of your AC, seen from the cockpit. Hide: gone from your own view only."),L("表示","Show"),L("非表示","Hide"));
        into=Group.Handling;
        if(Knows("AC6VR_STEADY"))
            Option(PlayerSettings.Steady,L("スタビライザー","Stabilizer"),
                L("自機の動作（近接攻撃・キック・構え撃ち・ブースト）、\n被弾、ダウンで操縦席が振られるのを抑える。\n小：最大 30 度。中：最大 20 度。大：振れを無効。",
                  "Keeps the seat from swinging with your AC: in melee attacks, kicks, braced shots and boosts, when it is hit, and while it is down. Low: 30 degrees at most. Medium: 20 degrees at most. High: no swing at all."),L("オフ","Off"),L("小","Low"),L("中","Medium"),L("大","High"));
        if(Knows("AC6VR_NEAR_ARMS"))
            Option(PlayerSettings.NearArms,L("近接時の腕","Arms in melee"),
                L("近接攻撃とキックの間、目の前に来る自機の腕の扱い。\n近い所だけ消す：目に近い所だけを、自分の視界から消す。\n「スタビライザー」がオフの時は、何も変わらない。",
                  "Your AC's arms that come close to your eyes in melee attacks and kicks. Hide near part: only what is close goes, from your own view only. Does nothing while \"Stabilizer\" is off."),L("そのまま","Shown whole"),L("近い所だけ消す","Hide near part"));
        if(Knows("AC6VR_HEAD_BOB"))
            Option(PlayerSettings.HeadBob,L("コクピット振動緩和","Cockpit vibration damping"),
                L("座席が動いて、機体の揺れを吸収する幅。\nオフ：機体と一緒に揺れる。\n10 cm・20 cm・40 cm：広いほど揺れが小さい。",
                  "How far the seat may move to take up the AC's shaking. Off: it shakes with the AC. The larger it is, the calmer the view."),L("オフ","Off"),"10 cm","20 cm","40 cm");
        if(Knows("AC6VR_PITCH_LOCK"))
            Switch(PlayerSettings.PitchLock,L("ピッチロック","Pitch lock"),
                L("酔い対策。コクピットのレバー PITCH LOCK と同じ設定。\n入：コクピットが傾いても、視点は水平のまま。\n切：視点もコクピットと一緒に傾く。",
                  "Against motion sickness; the same as the lever PITCH LOCK in the cockpit. On: your view stays level while the cockpit tilts with your AC, when you aim up or down, boost, are hit or are shot down. Off: your view tilts with the cockpit."),L("入","On"),L("切","Off"));
        Switch(PlayerSettings.Filter,L("カメラの揺れ","Camera shake"),
            L("機体のカメラの細かい揺れの扱い。\n頭の動きは、どちらでもそのまま映像に反映する。\n",
              "The small shaking of the AC's camera. Your head always moves the view directly.\n"),L("減らす","Reduced"),L("そのまま","Unchanged"));
        Option(PlayerSettings.Toggle,L("操縦桿の握り","Control stick grip"),
            L("VR コントローラーで操縦桿を握る方式。\n握っている間：ボタンを離すと手も離れる。\n握るたびに入切：一度握ると、次に握るまで離れない。",
              "How VR controllers hold the control sticks. Hold: while you squeeze. Toggle: squeeze once to hold, again to let go."),L("握っている間","Hold"),L("握るたびに入切","Toggle"));
        if(Knows("AC6VR_STICK_PITCH"))
            Option(PlayerSettings.StickPitch,L("右の操縦桿の上下","Right control stick: pitch"),
                L("右の操縦桿を前後に倒した時の、視点の向き。\n反転：引くと上、押すと下を向く。\n標準：押すと上、引くと下を向く。",
                  "Which way you look when you tilt the right control stick. Inverted: pull it back to look up. Standard: push it forward to look up."),L("反転（引くと上）","Inverted (pull up)"),L("標準（押すと上）","Standard (push up)"));
        if(Knows("AC6VR_STICK_TURN"))
            Option(PlayerSettings.StickTurn,L("旋回の操作","Turn input"),
                L("右の操縦桿で旋回する方法。\n操縦桿を倒す：左右に倒した側へ旋回する。\n操縦桿をひねる：ひねった側へ旋回する。左右には倒れない。",
                  "How the right control stick turns the AC. Tilt: lean it to the side. Twist: turn it around its own axis. It no longer leans to the side then."),L("操縦桿を倒す","Tilt stick"),L("操縦桿をひねる","Twist stick"));
        foreach(string side in new[]{PlayerSettings.SenseLeft,PlayerSettings.SenseRight}) if(Knows("AC6VR_"+side))
            Option(side,side==PlayerSettings.SenseLeft?L("左の操縦桿の感度","Left control stick: sensitivity"):L("右の操縦桿の感度","Right control stick: sensitivity"),
                side==PlayerSettings.SenseLeft?
                    L("高いほど、少し倒すだけで速く動く。\n低いほど、止まる範囲が広い。\n左の操縦桿の手前の SENS と同じ設定。",
                      "High: a small tilt is fast. Low: you tilt more, and the middle where your AC stops is wider. Same as SENS before the stick."):
                    L("高いほど、少し倒すだけで速く向く。\n4 は、動き始めも早い。\n右の操縦桿の手前の SENS と同じ設定。",
                      "High: a small tilt turns fast. At 4 the view also starts to turn sooner. Same as SENS before the stick."),
                L("1（低）","1 (low)"),"2","3",L("4（高）","4 (high)"));
        if(Knows("AC6VR_STICK_DETACH"))
            Option(PlayerSettings.StickDetach,L("操縦桿分離モード","Lever detach"),
                L("オン：握った操縦桿が基部から外れ、手に付いたままになる。\n移動と照準はスティック、GRIP で肩武器、\n右の A でジャンプ、B でクイックブースト。\n右の操作盤の LEVER DETACH と同じ設定。",
                  "On: a control stick you grip comes off its mount and stays in your hand. Move and aim with the thumbsticks; GRIP fires the shoulder weapons, right A jumps, right B is quick boost. The same as the key LEVER DETACH on the right console."),L("オフ","Off"),L("オン","On"));
        Switch(PlayerSettings.Startup,L("出撃ごとの起動操作","Manual start-up"),
            L("入：電源の落ちた状態で始まる出撃では、手動で起動する。\n自動では起動しない。起動するまで、攻撃も移動もできない。\n切：どの出撃でも、直後から操縦できる。\n起動の仕方は「操作説明」にある。",
              "On: where a sortie starts in a dark cockpit, you switch it on by hand. Nothing starts by itself, and until it runs you can neither attack nor move. Off: always ready to move at once. How to start it: see Controls."),L("入","On"),L("切","Off"));
        into=Group.Picture;
        if(Knows("Settings: the row CUTSCENES is there"))   // options::kCutscenesRow, src/pause_settings.hpp
            Option(PlayerSettings.Cutscenes,L("カットシーンの表示","Cutscenes"),
                L("自機が映る場面を操縦席から見ます。\n自機が映らない場面や格納庫からの出撃は、\nゲーム本来のカメラで表示します。",
                  "Use the cockpit when your AC appears.\nShots without your AC and the garage launch\nkeep the original camera."),L("通常の視点","Original camera"),L("コクピット","Cockpit"));
        if(Knows("AC6VR_MIRROR"))
            Option(PlayerSettings.Mirror,L("デスクトップに映す視点","View shown on the desktop"),
                L("VR の間、モニターのゲーム画面に映す視点。\n中心：左右の目の間から見た画面。両目の絵から作る。\n配信や録画に使用する。","What the game's window on the monitor shows during VR, for streaming or recording.\nCentre: seen from between the eyes, made from the pictures of both."),L("左目","Left eye"),L("中心","Centre"),L("右目","Right eye"));
        into=Group.More;
        others=Row(L("ほかの MOD","Other mods"),
            L("オン：ほかの MOD も一緒に読み込む。見つからない時と、\nいくつかある時は、「MOD を選ぶ」で指定する。\n動かない MOD もある。協力プレイは、全員が同じ MOD にする。",
              "On: your other mods are loaded too. If none or several are found, press \"Choose mods\". Some mods will not work. In co-op, everyone needs the same ones."),
            new Pick(new[]{L("オフ","Off"),L("オン","On")},new[]{0,1}),34,othersText,othersPick,0);
        Row(L("設定を初期化","Reset settings"),
            L("ほかの 3 つのタブの設定、上の表示先・画面・解像度、\n「ほかの MOD」を初期値に戻す。","Sets the other three tabs, the display, the view and the resolution at the top, and \"Other mods\" back to the defaults."),reset);
        Row(L("MOD 用のセーブ","The mod's save"),
            L("MOD は専用のセーブを使う。初めは新しいセーブで始まる。\n普段のセーブは変更しない。",
              "The mod has a save of its own, which begins as a new one. The normal one is never changed."),saveCopy,34,saveText,saveBack,0);
        Row(L("使用条件","Terms"),
            L("ファンが作った無料の MOD で、公式の物ではない。\nGPL-3.0（モデルを除く）、無保証。ソースコードは AC6VRMOD の source.zip。","A free mod made by a fan, not an official product.\nGPL-3.0, except the models. No warranty. Its source code is source.zip in AC6VRMOD."),terms);
        Row<Control>(L("直前の起動","Last start"),L("最後に起動した時の結果。","How the last start went."),null,0,lastText);

        // ---- bottom: what happens now, and the start
        bottom.Dock=DockStyle.Bottom;
        bottom.BackColor=Look.Bar;
        bottom.Height=142;
        state=Say(bottom,Side,12,wide-176,"",Font,Look.Text,50);
        guide.SetBounds(Side+wide-160,14,160,36);
        guide.Text=L("操作説明","Controls");
        guide.Click+=delegate { GuideWindow.Knows=Knows;using(var w=new GuideWindow(ja)) w.ShowDialog(this); };
        bottom.Controls.Add(guide);
        launch.Font=large;
        launch.SetBounds(Side,70,wide,56);
        bottom.Controls.Add(launch);
        state.TextChanged+=delegate { Fit(); };

        reset.Text=L("初期化","Reset to defaults");
        saveCopy.Text=L("普段のセーブを写す","Copy the normal save");
        saveBack.Text=L("前のセーブに戻す","Back to the one before");
        othersPick.Text=L("MOD を選ぶ","Choose mods");
        othersPick.Click+=delegate { PickOthers(); };
        LookOthers();
        saveCopy.Click+=delegate { CopySave(); };
        saveBack.Click+=delegate { UndoSave(); };
        terms.Text=L("LICENSE を開く","Open LICENSE");
        terms.Enabled=File.Exists(Path.Combine(Root,"LICENSE"));
        terms.Click+=delegate { using(Process.Start("notepad.exe","\""+Path.Combine(Root,"LICENSE")+"\"")) {} };
        update.Text=L("更新を確認","Check for updates");
        report.Text=L("問題を報告","Report a problem");
        launch.Click+=delegate { BeginLaunch(); };
        reset.Click+=delegate { ResetAll(); };
        report.Click+=delegate { MakeReport(); };
        update.Click+=delegate { CheckUpdate(); };
        logs.Click+=delegate {
            if(File.Exists(folder)) Process.Start("explorer.exe","/select,\""+folder+"\"");
            else if(Directory.Exists(folder)) Process.Start("explorer.exe","\""+folder+"\"");
        };
        Show(shown);
        Control parts=this;
        if(low) {
            middle.Dock=DockStyle.Fill;
            middle.AutoScroll=true;
            list.Dock=DockStyle.Top;
            Controls.Add(parts=middle);
        }
        parts.Controls.Add(list);
        parts.Controls.Add(bar);
        parts.Controls.Add(top);
        Controls.Add(head);
        Controls.Add(bottom);

        ShowChoices();
        if(!test){
            try { PlayerSettings.Begin(SettingsPath,Faults.NoHeadset); } catch(IOException) {} catch(UnauthorizedAccessException) {}
            try { ShowSaved(); } catch(IOException) { saved=false;unread=true; } catch(UnauthorizedAccessException) { saved=false;unread=true; }
            foreach(string key in options.Keys) { string one=key;options[key].CheckedChanged+=delegate { Keep(one); }; }
            size.CheckedChanged+=delegate { KeepChoices(); };
            if(saveFirst!=null) saveFirst.CheckedChanged+=delegate { if(showing) return;choices.CopySave=saveFirst.Value==1;choices.Save();RefreshOptions(); };
            if(finer!=null) finer.CheckedChanged+=delegate { if(!showing) UseFiner(finer.Checked); };
            others.CheckedChanged+=delegate { if(showing) return;KeepOthers(others.Checked,othersFrom);AskAgain(); };
            mode.CheckedChanged+=delegate { if(showing) return;said=false;KeepChoices();Switch(true);if(mode.Checked && fault==Fault.Place) { mode.Checked=false;return; }ShowNormal();if(choices.Mod && fault==Fault.None) FromGame(false); };
            // The game's pause menu may have changed the file in the meantime.
            Activated+=delegate {
                if(!choices.Read && !locked && choices.Reload()) { ShowChoices();Tell("");Switch(false);ShowNormal(); }
                if(!saved && !unread) return;
                try { ShowSaved();if(unread) { unread=false;saved=true; } } catch(IOException) {} catch(UnauthorizedAccessException) {}
                Mended();
                LookOthers();
                RefreshOptions();
            };
            last=LastStart.Load(LastPath);
            locked=Playing();
            if(!locked) SteamSwitch.ForgetSweeper();
            if(!choices.Read) Tell(L("AC6VR.launcher.ini を、ほかのプログラムが使用中のため、設定を読めない。この窓に戻ると、もう一度読む。",
                "The settings could not be read: another program has AC6VR.launcher.ini open. They are read again when you come back to this window."));
            else {
                if(!locked) Switch(false);
                ShowNormal();
            }
            // A bug report whose zip nobody could make: the PC was switched off, or the background process was ended.
            if(!locked) Shown+=delegate {
                foreach(string zip in Support.Pack(Root,Game,Config,true)) Tell(L("途中だった不具合の記録を zip にした：","A bug report that was not finished is a zip now: ")+zip);
                // What the MOD takes from the game, as soon as it is here, whether it is on or not (docs/game_data.md). What cannot be made is said once.
                if(choices.Read && fault!=Fault.Place && new GameData.Job(Game,Run).Due(true) && new Faults(Root,Game,Config,ja).Readable()) FromGame(true);
            };
            watch.Interval=1000;
            watch.Tick+=delegate { Follow(); };
            watch.Start();
        }
        ShowLast();
        RefreshOptions();
        FormClosing+=delegate(object s,FormClosingEventArgs e) { e.Cancel=net==Net.Installs; };      // not in the middle of a download
        FormClosed+=delegate { watch.Stop();Forget(); };
    }
    // What Steam's "Play" starts goes with the MOD's switch. Also when the window opens: an update by Steam puts the original back.
    // Never during play. If it cannot be done, the window says why, what still works, and has a button for what comes next.
    string stuck="";         // why it does not
    enum Fault { None, Place, Start }        // no game beside this program, or the game cannot be started with the MOD at all (Faults.cs)
    Fault fault;
    enum Next { Nothing, Steam, Again }      // the button: Steam gets the original back, or the same once more
    Next next;
    bool lost;               // the kept original, while the MOD's copy is in place
    int wait;
    void Switch(bool clicked)
    {
        stuck="";
        fault=Fault.None;
        next=Next.Nothing;
        lost=false;
        Cursor=Cursors.WaitCursor;
        try {
            stuck=new Faults(Root,Game,Config,ja).Place();
            if(stuck!="") { fault=Fault.Place;return; }
            var steam=new SteamSwitch(Game,Exe,ja);
            var was=steam.Look();
            lost=was==SteamSwitch.State.Broken;
            if(!choices.Mod) { if(was!=SteamSwitch.State.Foreign) steam.Off(); }      // another program there is not the MOD's business
            else {
                try { check(); } catch(Exception e) {        // not with a game that the MOD does not know
                    stuck=Faults.Words(e,ja);
                    fault=Fault.Start;
                    if(was==SteamSwitch.State.Stale) steam.Off();    // the original is there again: the kept one is an old one
                    return;
                }
                if(was==SteamSwitch.State.On) return;
                next=Next.Again;
                steam.On();
                next=Next.Nothing;
                if(!clicked && was==SteamSwitch.State.Stale) Tell(L("Steam の「プレイ」が通常の起動に戻っていたため、MOD の起動に直した。","\"Play\" in Steam had gone back to the normal game. It starts the mod again."));
            }
        } catch(SteamSwitch.AskSteam e) { stuck=e.Message;next=Next.Steam; }
        catch(Exception e) { stuck=Faults.Words(e,ja);next=Next.Again; }
        finally { Cursor=Cursors.Default;RefreshOptions(); }          // what came of it is in sight at once
    }
    // What the MOD takes from the game, the first time that this window opens. After that it is there, and this does nothing.
    void FromGame(bool start)
    {
        bool ticks=watch.Enabled;
        watch.Stop();                                  // Follow would take the start for over
        try { data(this,start); } finally { watch.Enabled=ticks; }
    }
    // Back in this window after the cause was dealt with: no button is needed for it.
    void Mended()
    {
        if(fault==Fault.None || locked) return;
        Switch(true);
        if(stuck=="") Tell(choices.Mod?L("問題は解決した。MOD を適用して起動できる。","The problem is solved. The game can be started with the mod."):"");
        ShowNormal();
    }
    void Repair()
    {
        if(next==Next.Steam) {
            try {
                SteamSwitch.Validate();
                Tell(L("Steam がファイルを確認中。終わると、この画面が自動で切り替える。","Steam is checking the files. This window switches by itself when it is done."));
            } catch(Exception e) { Tell(Faults.Words(e,ja)); }
            return;
        }
        Switch(true);
        RefreshOptions();
        ShowNormal();
    }
    // Steam has put the original back, by the button or by the player's own hand: go on without another press.
    void Repaired()
    {
        if(next!=Next.Steam || ++wait%3!=0) return;
        try {
            var now=new SteamSwitch(Game,Exe,ja).Look();
            if(now!=SteamSwitch.State.Normal && now!=SteamSwitch.State.Stale) return;
        } catch(IOException) { return; } catch(UnauthorizedAccessException) { return; }      // Steam is writing it
        Switch(true);
        if(stuck=="") Tell(choices.Mod?L("Steam の「プレイ」から、MOD を適用して起動できるようになった。","\"Play\" in Steam starts the mod now."):
            L("Steam の「プレイ」は、通常の起動に戻った。","\"Play\" in Steam starts the normal game again."));
        RefreshOptions();
        ShowNormal();
    }
    void ShowSwitch()
    {
        bool on=mode.Checked, bad=stuck!="";
        fromSteam.Text=!bad?on?L("Steam の「プレイ」からも、この設定で起動する。","\"Play\" in Steam starts it like this too."):
                L("Steam の「プレイ」も、通常の AC6 を起動する。","\"Play\" in Steam starts the normal game too."):
            fault==Fault.Place?stuck:
            fault==Fault.Start?L("MOD を適用して起動できない。\n原因：","The game cannot be started with the mod.\nWhy: ")+stuck.Replace("\r","").Replace("\n"," "):
            (!on?L("Steam の「プレイ」を、通常の起動に戻せない。","\"Play\" in Steam could not be put back to the normal game."):
             lost?L("このままでは、MOD オフで通常の起動に戻せない。","MOD off could not bring the normal game back now."):
                L("Steam の「プレイ」では、MOD は適用されない。","\"Play\" in Steam does not start the mod."))+"\n"+
            L("原因：","Why: ")+stuck.Replace("\r","").Replace("\n"," ")+"\n"+
            (!on || next==Next.Nothing?"":lost?L("MOD の起動は、その間も使用できる。","The mod itself still starts."):
                L("下の起動ボタンでは、MOD を適用して起動できる。","The start button below still starts the mod."));
        fromSteam.ForeColor=bad?Look.Warn:Look.Note;
        repair.Visible=bad && next!=Next.Nothing;
        repair.Enabled=!locked;
        repair.Text=next==Next.Steam?L("Steam でファイルを確認","Verify game files"):L("もう一度","Try again");
        int room=repair.Visible?repair.Left-Side-10:mode.Width, high=bad?Math.Max(62,Tall(fromSteam,room)):22;
        fromSteam.SetBounds(Side,steamY,room,high);
        normal.Visible=!bad;
        top.Height=steamY+(bad?high+10:50);
        cards[0]=bad && on && !lost && fault==Fault.None?L("この画面からの起動にのみ適用。\n公式のオンラインは使用できず、\nこのMODのCOOPのみ使用できます。\nMOD 専用のセーブを使用。","Only from this window. Official\nonline play is not available,\nonly this mod's COOP.\nIt has a save of its own."):onCard;
        mode.Invalidate();
    }
    // A running game, or a session between changing the graphics options and starting the game: its worker holds the
    // mutex as long as it lives. Only looked at: taking it here, every two seconds, could refuse a session that begins.
    static bool Playing() { return playing() || SteamSwitch.Starting(Game); }
    static bool Running()
    {
        var games=Process.GetProcessesByName("armoredcore6");
        foreach(var g in games) g.Dispose();
        return games.Length>0 || Worker();
    }
    // The background process of a session with the MOD lives.
    static bool Worker()
    {
        Mutex gate;
        try { if(!Mutex.TryOpenExisting(@"Local\AC6VR.Launch",out gate)) return false; } catch(UnauthorizedAccessException) { return true; }
        gate.Dispose();
        return true;
    }
    static System.Collections.Generic.List<string> NotNormal(string game,string config)
    {
        var left=Support.Leftovers(game,config);
        if(choices.Mod) left.RemoveAll(n=>n.StartsWith("Game\\"+SteamSwitch.Name,StringComparison.Ordinal));   // as it should be
        if(choices.Mod && OtherMods.On(othersRoot)) left.RemoveAll(n=>n.StartsWith("Game\\",StringComparison.Ordinal) && OtherMods.Loader(game,n.Substring(5)));      // the player's own, and used
        return left;
    }
    // What of the MOD is in the way of normal play, after putting back what an interrupted session left. Never during play.
    static System.Collections.Generic.List<string> PutBack(string game,string config)
    {
        var left=NotNormal(game,config);
        if(left.Exists(n=>n.IndexOf(".ac6vr-original",StringComparison.Ordinal)>=0)){
            // An interrupted session: put the game's graphics options back now, not at the next launch.
            try { GraphicsSession.Restore(config);left=NotNormal(game,config); } catch(Exception) {}
        }
        return left;
    }
    // The game's graphics options as the player has them, when Steam's "Play" goes on to the normal game after an interrupted session.
    public static void Tidy() { try { if(!playing()) GraphicsSession.Restore(Config); } catch(Exception) {} }
    // Says whether anything of the MOD is left in the way of playing without it.
    void ShowNormal() { ShowNormal(Playing()); }
    void ShowNormal(bool playing)
    {
        System.Collections.Generic.List<string> left=null;
        if(!playing) try { left=PutBack(Game,Config); }
        catch(Exception e) {
            normal.Text=L("通常の AC6 の状態を確認できない：","The normal game could not be checked: ")+e.Message;
            normal.ForeColor=Look.Warn;
            return;
        }
        normal.Text=left==null?L("AC6 は動作中。","AC6 is running."):
            left.Count==0 && choices.Mod && stuck==""?L("ゲームのフォルダで替えている物：Game\\"+SteamSwitch.Name+"（MOD オフで元に戻る）。","Changed in the game's folder: Game\\"+SteamSwitch.Name+" (MOD off puts it back)."):
            left.Count==0?L("通常の AC6：変更なし（ゲームのファイル、画質の設定とも元のまま）。","Normal game: nothing changed (its files and graphics settings)."):
            L("通常の AC6 に無い物が残っている：","Not part of the normal game: ")+string.Join(", ",left);
        normal.ForeColor=left!=null && left.Count>0?Look.Warn:Look.Note;
    }
    void Tell(string text) { said=text!="";state.Text=text; }
    // What the state line has to say may need more than its two lines: the bottom grows upwards.
    void Fit()
    {
        int more=Math.Max(0,Tall(state,state.Width)-50);
        if(bottom.Height==142+more) return;
        state.Height=50+more;
        launch.Top=70+more;
        bottom.Height=142+more;
    }
    void ShowLast()
    {
        lastText.Text=last==null?L("記録なし。","None yet."):last.Words(ja,locked);
        lastText.ForeColor=last!=null && (last.End=="failed" || last.Save)?Look.Warn:Look.Text;
        lastText.Height=Math.Max(42,Tall(lastText,lastText.Width));
        Reach();
    }
    // What came of the update or the bug report: a line under their buttons, there only when there is something to say. `at`: a file
    // or a folder that a button beside it opens.
    const int NewsY=104;
    string folder="";
    void News(string text,string at="",string open="",bool bad=false)
    {
        folder=at;
        logs.Text=open;
        logs.Visible=at!="";
        int w=ClientSize.Width-Side*2-(at==""?0:logs.Width+10);
        news.Text=text;
        news.ForeColor=bad?Look.Warn:Look.Text;
        news.SetBounds(Side,NewsY,w,text==""?0:Math.Max(at==""?0:logs.Height,Tall(news,w)));
        head.Height=text==""?NewsY:news.Bottom+10;
    }
    // One press: everything there is goes into one zip, and its folder opens with the zip chosen.
    bool making;
    void MakeReport()
    {
        if(making) return;
        making=true;report.Enabled=false;
        string now=state.Text.Replace("\n"," / ");
        News(L("zip を作成中…","Making the zip…"));
        var work=new System.ComponentModel.BackgroundWorker();
        work.DoWork+=delegate(object s,System.ComponentModel.DoWorkEventArgs e) { e.Result=Support.Write(Root,Support.Collect(Root,Game,Config,now),ja); };
        work.RunWorkerCompleted+=delegate(object s,System.ComponentModel.RunWorkerCompletedEventArgs e) {
            if(IsDisposed) return;
            making=false;report.Enabled=true;
            if(e.Error!=null) { News(L("zip を作成できない。","The zip could not be made.")+"\n"+Faults.Words(e.Error,ja),Path.Combine(Run,"addons"),L("記録のフォルダを開く","Open the log folder"),true);return; }
            string zip=(string)e.Result;
            News(Made(Path.GetFileName(zip),new FileInfo(zip).Length),zip,L("フォルダを開く","Open the folder"));
            try { using(Process.Start("explorer.exe","/select,\""+zip+"\"")) {} } catch(Exception) {}      // the zip is there, and so is the button
        };
        work.RunWorkerAsync();
    }
    string Made(string zip,long bytes) { return L("zip を作成した：","Zip made: ")+zip+L("（","  (")+Math.Max(.1,bytes/1e6).ToString("0.0",CultureInfo.InvariantCulture)+L(" MB）"," MB)"); }
    void CheckUpdate()
    {
        string repository=Package.Repository(Root);
        if(repository==""){
            News(L("未公開のため、確認先がない。","The mod is not published yet, so there is nowhere to look."));
            return;
        }
        var wanted=latest;
        if(wanted!=null && Playing()){
            News(L("ゲームを終了してから更新する。","Close the game before updating."));
            return;
        }
        net=wanted==null?Net.Asks:Net.Installs;
        RefreshOptions();
        News(wanted==null?L("新しいバージョンを確認中…","Looking for a newer version…"):L("ダウンロード中…","Downloading…"));
        var work=new System.ComponentModel.BackgroundWorker();
        work.DoWork+=delegate(object s,System.ComponentModel.DoWorkEventArgs e) {
            if(wanted==null) { e.Result=Support.Latest(repository);return; }
            e.Result=Support.Fetch(wanted,Root);
        };
        work.RunWorkerCompleted+=delegate(object s,System.ComponentModel.RunWorkerCompletedEventArgs e) {
            net=e.Error==null && wanted!=null?Net.Installed:Net.Nothing;
            RefreshOptions();
            if(e.Error!=null) News(L("更新できない。変更はない。","No update. Nothing was changed.")+"\n"+e.Error.Message,"","",true);
            else if(wanted!=null){
                latest=null;
                // It lays the new version out as soon as this window is gone (tools/Setup.cs), and opens the new program.
                try {
                    using(Process.Start(new ProcessStartInfo((string)e.Result){UseShellExecute=false,WorkingDirectory=Path.GetDirectoryName((string)e.Result)})) {}
                    Close();
                } catch(Exception bad) { News(L("ダウンロードした AC6VR.exe を開けない。","The new AC6VR.exe could not be opened.")+"\n"+Faults.Words(bad,ja),(string)e.Result,L("フォルダを開く","Open the folder"),true); }
            } else {
                var found=(Support.Release)e.Result;
                if(Package.Later(found.Version,Package.Published(Root))){
                    latest=found;
                    update.Text=L("更新する","Update now")+"  "+found.Version;
                    News(L("新しいバージョン：","Newer version: ")+found.Version+"  ("+(found.Size>>20)+" MB)"+L("。「更新する」で導入する。",". \"Update now\" installs it."));
                } else News(L("最新のバージョンを導入済み。","You have the latest version."));
            }
        };
        work.RunWorkerAsync();
    }
    // ---- without the MOD: the game as Steam starts it, once nothing of the MOD is in its way.
    // Steam starts the game. If Steam itself has to start first it is a child of this program, and the game would get our variables.
    static void ForgetVariables()
    {
        foreach(object key in new System.Collections.ArrayList(Environment.GetEnvironmentVariables().Keys))
            if(OfTheMod((string)key)) Environment.SetEnvironmentVariable((string)key,null);
    }
    static bool OfTheMod(string name)
    {
        foreach(string start in new[]{"AC6VR_","RESHADE_","ME3_","XR_RUNTIME_JSON"}) if(name.StartsWith(start,StringComparison.OrdinalIgnoreCase)) return true;
        return false;
    }
    void StartPlain()
    {
        if(Playing()) { Tell(L("AC6 は動作中。","AC6 is already running."));return; }
        last=LastStart.Now("plain","steam");
        Switch(true);
        System.Collections.Generic.List<string> left;
        try { left=PutBack(Game,Config); }
        catch(Exception e) {
            last.End="failed";
            last.Reason=Faults.Words(e,ja);
            Tell(L("起動を中止した。","Not started. ")+last.Reason);
            last.Write(LastPath);
            ShowLast();
            return;
        }
        ShowNormal();
        if(left.Count>0){
            last.End="failed";
            last.Reason=string.Join(", ",left);
            Tell(L("起動を中止した。通常の AC6 に無い物が残っている：","Not started. These files are not part of the normal game: ")+last.Reason+"\n"+
                L("ほかの MOD の物であれば、Steam から起動する。","If they belong to another mod, start the game from Steam."));
        } else {
            ForgetVariables();
            try {
                using(Process.Start(new ProcessStartInfo("steam://rungameid/1888160"){UseShellExecute=true})) {}
                Tell(L("Steam から通常の AC6 を起動中。この画面は閉じてよい。","Starting the normal game through Steam. You can close this window."));
            } catch(Exception e) {
                last.End="failed";
                last.Reason=e.Message;
                Tell(L("Steam に起動を依頼できない。Steam から起動する。","Steam could not be asked to start the game. Start it from Steam.")+"\n"+e.Message);
            }
        }
        last.Write(LastPath);
        ShowLast();
    }
    static void TestPlain()
    {
        string dir=Path.Combine(Path.GetTempPath(),"ac6vr-plain-"+Guid.NewGuid().ToString("N")), game=Path.Combine(dir,"Game"), config=Path.Combine(dir,"GraphicsConfig.xml");
        Action<bool,string> need=delegate(bool ok,string what) { if(!ok) throw new Exception("Without the MOD: "+what); };
        need(SaveName("profileVersion = \"v1\"\r\nsavefile = \"AC60000.ac6vr\"\r\nstart_online = false\r\n")=="AC60000.ac6vr" && SaveName("  savefile=\"AC60000.ac6vrtest\"")=="AC60000.ac6vrtest" &&
            SaveName("#savefile = \"x\"\nsavefiles = \"y\"\n")=="","the name of the save for its guard");
        try {
            Directory.CreateDirectory(game);
            var wide=new UnicodeEncoding(false,true);
            string before="<config><Antialiasing>HIGH</Antialiasing><MotionBlur>HIGH</MotionBlur><ScreenMode>FULLSCREEN</ScreenMode>"+
                "<Resolution-WindowScreenWidth>1280</Resolution-WindowScreenWidth><Resolution-WindowScreenHeight>720</Resolution-WindowScreenHeight></config>";
            File.WriteAllText(config,before,wide);
            byte[] first=File.ReadAllBytes(config);
            need(PutBack(game,config).Count==0,"clean");
            GraphicsSession.Begin(config,true,"3200x1800"); // and the PC stops here
            need(Support.Leftovers(game,config).Count==1 && File.ReadAllText(config,wide)!=before,"a session that was cut off");
            need(PutBack(game,config).Count==0 && BitConverter.ToString(File.ReadAllBytes(config))==BitConverter.ToString(first),"put back");
            GraphicsSession.Begin(config);
            using(File.Open(config+".ac6vr-original",FileMode.Open,FileAccess.Read,FileShare.None)) need(PutBack(game,config).Count==1,"what cannot be put back must stop the start");
            need(PutBack(game,config).Count==0,"put back later");
            string start=Path.Combine(game,SteamSwitch.Name), kept=start+SteamSwitch.Kept;
            bool was=choices.Mod;
            File.WriteAllText(start,"");File.WriteAllText(kept,"");
            try {
                foreach(bool on in new[]{false,true}) {
                    choices.Mod=on;
                    GraphicsSession.Begin(config);
                    need(PutBack(game,config).Exists(n=>n.StartsWith("Game\\"+SteamSwitch.Name,StringComparison.Ordinal))==!on,"the start program with the MOD on is no leftover, also after an interrupted session");
                }
            } finally { choices.Mod=was;File.Delete(start);File.Delete(kept); }
            File.WriteAllText(Path.Combine(game,"dxgi.dll"),"");
            need(PutBack(game,config).Count==1 && File.Exists(Path.Combine(game,"dxgi.dll")),"a file of another mod is named, not removed");
        } finally { Directory.Delete(dir,true); }
        need(OfTheMod("AC6VR_HD") && OfTheMod("RESHADE_BASE_PATH_OVERRIDE") && OfTheMod("ME3_TELEMETRY_ENABLED") && !OfTheMod("PATH") && !OfTheMod("SteamAppId"),"variables");
    }
    // Every text of the window fits, in both languages.
    // The larger pictures: what is said and offered in every state, what each choice does, and that it all has room.
    static void TestFiner()
    {
        Func<HdTextures.State> kept=larger;
        Func<bool> brings=withTools;
        Action<bool> use=useLarger, make=makeLarger;
        Action halt=haltLarger;
        string language=choices.Language;
        Action<bool,string> need=delegate(bool ok,string what) { if(!ok) throw new Exception("AC textures: "+what); };
        const HdTextures.End none=HdTextures.End.None, ready=HdTextures.End.Ready, asked=HdTextures.End.Asked, game=HdTextures.End.Game, failed=HdTextures.End.Failed;
        var said="";
        HdTextures.State s=null;
        Func<bool,int,HdTextures.End,HdTextures.State> state=delegate(bool on,int made,HdTextures.End ended) {
            return new HdTextures.State{Tools=true,On=on,Made=made,Size=(long)made<<24,Ended=ended,Done=made,All=ended==none?0:248,Missing=3,Free=1L<<40}; };
        try {
            larger=delegate { return s; };
            useLarger=delegate(bool on) { said+=on?"on ":"off ";s.On=on;if(on) s.Short=false; };
            makeLarger=delegate(bool all) { said+=all?"all ":"worn "; };
            haltLarger=delegate { said+="halt "; };
            var full=new GameData.Failure(GameData.Fault.Room,@"D:\Games of Steam\steamapps\common\ARMORED CORE VI FIRES OF RUBICON\AC6VRMOD\offline\hdtex\mod\parts",null,7L<<30);
            foreach(string l in new[]{"ja","en"}){
                choices.Language=l;
                s=new HdTextures.State();
                withTools=delegate { return false; };
                using(var w=new Launcher(true)) need(w.finer==null,"a row without the programs");
                withTools=delegate { return true; };
                using(var w=new Launcher(true)) {
                    w.locked=false;w.mode.Checked=true;said="";w.RefreshOptions();
                    need(!w.finer.Enabled && w.finerText.Text.Contains("hdtex") && w.finerText.ForeColor==Look.Warn,"the programs are gone");
                    s=state(true,50,game);s.Tools=false;w.RefreshOptions();
                    need(w.finer.Enabled && w.finer.Checked && w.todo==Making.None && w.finerText.Text.Contains("hdtex") && said=="","gone in the middle: "+said);
                    s=state(false,50,game);s.Tools=false;w.RefreshOptions();said="";w.UseFiner(true);need(said=="on ","what was made can be used: "+said);
                    s=state(true,239,ready);s.Tools=false;w.RefreshOptions();need(!w.finerText.Text.Contains("hdtex"),"finished: the programs are not needed any more");
                }
                s=state(false,0,none);
                using(var w=new Launcher(true)) {
                    int below=w.options[PlayerSettings.Light].Top-w.finerText.Bottom;
                    Action<HdTextures.State,bool,bool,Making> see=delegate(HdTextures.State now,bool open,bool on,Making button) {
                        s=now;w.soon=0;w.mode.Checked=open;w.locked=false;w.RefreshOptions();
                        string what=l+": "+w.finerText.Text;
                        need(w.finer.Checked==on && w.todo==button && w.finerDo.Enabled==open,what);
                        need(w.finerDo.Bottom<w.finerText.Top+7 && (w.finerText.Text=="" || Tall(w.finerText,w.finerText.Width)<=w.finerText.Height),"no room: "+what);
                        var next=w.options[PlayerSettings.Light];
                        need(next.Top-w.finerText.Bottom==below,"the row below moves with it: "+(next.Top-w.finerText.Bottom)+" instead of "+below);
                        if(button!=Making.None) need(TextRenderer.MeasureText(w.finerDo.Text,w.finerDo.Font).Width<w.finerDo.Width-8,"button: "+w.finerDo.Text);
                        need(w.finerTop.Enabled==(open && w.topDo!=Making.None) && w.finerTop.Parent==w.top && w.finerTop.Width==w.options[PlayerSettings.Display].Width && w.options[PlayerSettings.Display].Overflow()==null,"the button at the top: "+what);
                        need(TextRenderer.MeasureText(w.finerTop.Text,w.finerTop.Font).Width<=w.finerTop.Width-8,"no room at the top: "+w.finerTop.Text);
                        need(w.finerNote.Text.Split('\n').Length<=2 && Tall(w.finerNote,w.finerNote.Width)<=w.finerNote.Height,"more than two lines at the top: "+w.finerNote.Text);
                        foreach(Control c in w.top.Controls) if(c!=w.finerNote && c is Label && c.Text!="") need(Tall((Label)c,c.Width)<=c.Height+2,"beside the button: "+c.Text);
                    };
                    see(state(false,0,none),true,false,Making.None);need(w.finerText.Text=="" && w.finer.Enabled && w.topDo==Making.Go && w.finerNote.Text.Contains("50") && w.finerNote.Text.Contains("14 GB") && w.finerTop.Part<0,"nothing yet");
                    see(state(false,239,ready),true,false,Making.Remove);
                    need(w.topDo==Making.On,"back to High detail");
                    see(state(true,239,ready),true,true,Making.None);need(w.topDo==Making.Off && w.finerNote.Text.Contains("239"),"in use");
                    see(state(true,239,ready),false,true,Making.None);need(!w.finer.Enabled,"with the MOD off");
                    see(state(true,120,asked),true,true,Making.Go);need(w.finerText.Text.Contains("120") && w.finerText.Text.Contains("248") && w.topDo==Making.Go && w.finerNote.Text.Contains("120") && w.finerNote.Text.Contains("17"),"how far");
                    see(state(true,10,ready),true,true,Making.None);
                    var one=state(true,10,ready);one.All=10;see(one,true,true,Making.Go);              // only one AC's worth was made, with another card
                    one=state(true,10,ready);one.All=10;one.Few=true;one.Missing=0;see(one,true,true,Making.None);
                    one=state(true,10,ready);one.All=10;one.Few=true;one.Missing=2;see(one,true,true,Making.Go);need(w.finerText.Text.Contains("2"),"another AC");
                    var bad=state(true,3,failed);bad.Failed=full;see(bad,true,true,Making.Go);need(w.finerText.ForeColor==Look.Warn && w.finerNote.ForeColor==Look.Warn && w.topDo==Making.Go,"a failure in its colour");
                    foreach(string error in new[]{"texconv.exe 0xC0000135","waifu2x-ncnn-vulkan.exe vk","texconv.exe 3","texconv.exe (Win32 5) Access denied"}) {
                        bad=state(true,3,failed);
                        bad.Failed=new GameData.Failure(error.Contains("Win32")?GameData.Fault.ToolStart:GameData.Fault.Card,error);
                        see(bad,true,true,Making.Go);
                        need(w.finerText.Text.Contains(error.Replace(" vk","")) && w.finerText.Text.Contains(l=="ja"?"問題を報告":"Report a problem") &&
                             (!error.Contains("0135") || w.finerText.Text.Contains("DLL")),"tool and cause: "+error);
                    }
                    bad=state(false,0,none);bad.Free=1L<<30;bad.NeedAll=7L<<30;see(bad,true,false,Making.None);need(w.topDo==Making.None && w.finerNote.ForeColor==Look.Warn && w.finerNote.Text.Contains("8"),"not enough room, said before");
                    foreach(GameData.Fault why in Enum.GetValues(typeof(GameData.Fault))) { bad=state(true,3,failed);bad.Failed=new GameData.Failure(why,why==GameData.Fault.Room || why==GameData.Fault.Write?full.At:"Game\\Data*.bdt",null,7L<<30);see(bad,true,true,Making.Go); }
                    var old=state(true,0,ready);old.Old=true;old.Size=5L<<30;see(old,true,true,Making.Go);need(w.finerDo.Text==(l=="ja"?"続きを作成":"Make the rest") && w.finerText.ForeColor==Look.Text,"after an update of the game");
                    var small=state(false,0,none);small.Small=true;see(small,true,false,Making.None);need(!w.finer.Enabled,"a card that is too small");
                    small=state(true,239,ready);small.Small=true;see(small,true,true,Making.Remove);need(w.finer.Enabled,"back to Standard with a small card");
                    // Held back in this version: whatever there is, nothing can be made or used, and what was made can be deleted.
                    foreach(int made in new[]{0,120,239}) foreach(var end in new[]{none,ready,game,failed}) for(int way=0;way<5;++way) foreach(bool open in new[]{true,false}) {
                        var held=state(false,made,end);held.Held=true;held.Failed=end==failed?full:null;
                        held.Tools=way!=1;held.Few=way==2;held.Small=way==3;held.Short=way==4;
                        see(held,open,false,made>0?Making.Remove:Making.None);
                        need(!w.finer.Enabled && w.topDo==Making.None && w.finerTop.Part<0 && w.finerNote.ForeColor==Look.Note && w.finerText.ForeColor==Look.Text,"held back: "+w.finerNote.Text);
                        need(w.finerText.Text.Contains(l=="ja"?"この版では使えない":"Off in this version") && w.finerNote.Text.Contains(l=="ja"?"この版では使えない":"Off in this version"),"held back, and not said: "+w.finerText.Text);
                        said="";w.DoTop();w.UseFiner(true);w.MakeFiner();need(said=="" && w.soon==0 && !s.On,"held back, and still: "+said);
                        w.UseFiner(false);need(said=="off ","held back, all settings reset: "+said);
                    }
                    var late=state(false,12,none);late.Held=late.Busy=true;see(late,true,false,Making.Halt);need(w.topDo==Making.Halt,"held back while they are being made: can be stopped");
                    var off=state(true,239,ready);off.Short=true;see(off,true,false,Making.Remove);need(w.finer.Enabled,"again after it ran short");
                    var busy=state(true,12,none);busy.Busy=true;see(busy,true,true,Making.Halt);
                    need(w.finerTop.Part==0 && w.finerNote.Text.Contains("48"),"no pace yet: "+w.finerNote.Text);
                    busy.All=248;busy.Done=62;busy.Left=1500;see(busy,true,true,Making.Halt);need(w.finerText.Text.Contains("25"),"minutes left");
                    need(w.topDo==Making.Halt && w.finerTop.Part==.25 && w.finerNote.Text.Contains("62") && w.finerNote.Text.Contains("25 %") && w.finerNote.Text.Contains("25"+(l=="ja"?" 分":" min")),"the bar and the time left: "+w.finerNote.Text);
                    said="";w.DoTop();need(said=="halt " && w.topDo==Making.None,"stop: "+said);w.halting=false;w.RefreshOptions();
                    // What the choice does.
                    Action<HdTextures.State,bool,string> choose=delegate(HdTextures.State now,bool on,string then) { s=now;w.soon=0;w.RefreshOptions();said="";w.UseFiner(on);need(said==then,"choosing: "+said+"instead of "+then); };
                    w.mode.Checked=true;
                    choose(state(false,0,none),true,"on all ");need(w.todo==Making.None && w.finerText.Text!="","getting ready");
                    choose(state(false,239,ready),true,"on ");
                    choose(state(false,120,asked),true,"on all ");
                    one=state(false,0,none);one.Few=true;choose(one,true,"on worn ");
                    choose(busy,false,"off halt ");busy.On=true;
                    // The same from the button at the top.
                    Action<HdTextures.State,string> top=delegate(HdTextures.State now,string then) { s=now;w.soon=0;w.RefreshOptions();said="";w.DoTop();need(said==then,"the button at the top: "+said+"instead of "+then); };
                    top(state(false,0,none),"on all ");need(w.topDo==Making.None && w.finerTop.Part==0,"getting ready at the top");
                    top(state(true,120,game),"on all ");
                    top(state(false,120,asked),"on all ");
                    top(state(false,239,ready),"on ");
                    top(state(true,239,ready),"off ");
                    off=state(true,239,ready);off.Short=true;choose(off,true,"on ");
                    // However it ended: nothing begins by itself, neither here nor after an update of the game.
                    foreach(var end in new[]{game,HdTextures.End.Broken,asked,failed}) foreach(bool open in new[]{true,false}) {
                        s=state(true,50,end);s.Failed=end==failed?full:null;w.soon=0;said="";
                        w.mode.Checked=open;w.RefreshOptions();w.soon=0;w.RefreshOptions();
                        need(said=="","going on after "+end+": "+said);
                    }
                    foreach(var end in new[]{ready,none,game,asked,failed}) {
                        s=state(true,0,end);s.Old=true;s.Size=5L<<30;s.Failed=end==failed?full:null;w.soon=0;said="";w.mode.Checked=true;w.RefreshOptions();
                        w.soon=0;w.RefreshOptions();
                        using(var again=new Launcher(true)) { again.locked=false;again.mode.Checked=true;again.RefreshOptions(); }
                        need(said=="","an update of the game, "+end+": "+said);
                    }
                    // The time left: down with the clock, and no jumps.
                    need(Calm(-1,-1,1)<0 && Calm(-1,1500,1)==1500 && Calm(1500,-1,1)<0,"the time left begins");
                    double shown=1500;
                    for(int i=0;i<60;++i) { double was=shown;shown=Calm(shown,i%2==0?1200:1800,1);need(Math.Abs(shown-was)<45,"the time left jumps"); }
                    need(shown>1300 && shown<1700 && Calm(5,1,60)==1,"the time left: "+shown);
                }
            }
        } finally { larger=kept;withTools=brings;useLarger=use;makeLarger=make;haltLarger=halt;choices.Language=language; }
    }
    static void TestWindow()
    {
        string kept=choices.Language;
        var usual=room;
        try {
            byte[] some=Encoding.Unicode.GetBytes("xAC6VR_CUTAC6VR_CUTSCENES"), plain=Encoding.ASCII.GetBytes("AC6VR_VIE AC6VR_VIEW");
            if(Has(some,Encoding.Unicode.GetBytes("AC6VR_CUTSCENESX")) || Has(new byte[0],plain) || Has(plain,some)) throw new Exception("Row for a mod that does not know it");
            if(!Has(some,Encoding.Unicode.GetBytes("AC6VR_CUTSCENES")) || !Has(plain,Encoding.ASCII.GetBytes("AC6VR_VIEW"))) throw new Exception("Row missing for a mod that knows it");
            everyRow=true;
            // While an update changes the files, and until the new program runs: nothing starts and nothing switches, also after coming back to the window.
            using(var w=new Launcher(true)) foreach(Net n in Enum.GetValues(typeof(Net))) {
                w.locked=false;w.net=n;w.RefreshOptions();
                if(w.launch.Enabled!=(n==Net.Nothing) || w.update.Enabled!=(n==Net.Nothing) || w.mode.Enabled!=(n<Net.Installs) || w.language.Enabled!=(n<Net.Installs)) throw new Exception("Window during an update: "+n);
            }
            // The own head: in the cockpit, on the monitor too, and not in the normal view.
            everyMesh=true;
            using(var w=new Launcher(true)) for(int way=0;way<4;++way){
                w.locked=false;w.mode.Checked=true;
                w.settings[PlayerSettings.Display]=way&1;w.settings[PlayerSettings.View]=way>>1;
                w.RefreshOptions();
                if(w.options[PlayerSettings.StickDetach].Enabled!=((way&1)==0)) throw new Exception("The levers off their mounts: when it can be chosen");
                if(w.options[PlayerSettings.SenseLeft].Enabled!=((way&1)==0) || w.options[PlayerSettings.SenseRight].Enabled!=((way&1)==0)) throw new Exception("How far a stick leans: when it can be chosen");
                if(w.options[PlayerSettings.PitchLock].Enabled!=(way==0)) throw new Exception("The pitch lock: when it can be chosen");      // nothing is locked on the monitor
                foreach(string name in CockpitOnly) if(name!=PlayerSettings.PitchLock && w.options[name].Enabled!=(way<2)) throw new Exception("For the cockpit: when it can be chosen: "+name);
            }
            // Every setting is on one page, every page has some, and one page is in front.
            using(var w=new Launcher(true)) {
                foreach(Group g in Enum.GetValues(typeof(Group))) {
                    w.tabs.Value=(int)g;
                    if(shown!=g || w.pages[(int)g].Controls.Count<4) throw new Exception("Page of settings: "+g);
                }
                foreach(var pair in w.options) if(pair.Value.Parent!=w.top && Array.IndexOf(w.pages,pair.Value.Parent)<0) throw new Exception("On no page: "+pair.Key);
                if(w.options[PlayerSettings.Steady].Parent!=w.pages[0] || w.options[PlayerSettings.NearArms].Parent!=w.pages[0] || w.options[PlayerSettings.AllyTag].Parent!=w.pages[2] || w.options[PlayerSettings.SeeThrough].Parent!=w.pages[2] || w.options[PlayerSettings.StickDetach].Parent!=w.pages[0] || w.options[PlayerSettings.SenseLeft].Parent!=w.pages[0] || w.options[PlayerSettings.SenseRight].Parent!=w.pages[0] || w.options[PlayerSettings.PitchLock].Parent!=w.pages[0] || w.options[PlayerSettings.HideArms].Parent!=w.pages[1] || w.options[PlayerSettings.Light].Parent!=w.pages[2] || w.size.Parent!=w.top || w.reset.Parent!=w.pages[3])
                    throw new Exception("On another page");
                foreach(var page in w.pages) foreach(Control c in page.Controls) if(c.Text==w.L("解像度","Resolution")) throw new Exception("The resolution stands in two places");
                w.tabs.Value=0;
                // The number that is kept and the word that is shown for it: 1 and 2 are the small and the large of the versions before.
                var steps=w.options[PlayerSettings.Steady];
                string[] words={w.L("オフ","Off"),w.L("中","Medium"),w.L("大","High"),w.L("小","Low")};
                for(int step=0;step<words.Length;++step) { steps.Value=step;if(steps.Value!=step || steps.Shown!=words[step]) throw new Exception("The Stabilizer: "+step+" is shown as "+steps.Shown); }
            }
            TestSize();
            TestTabs();
            TestFiner();
            TestSave();
            TestOthers();
            // The two heights: a usual screen, and FHD at 150 % (640 lines are left). Then everything between the head and the start scrolls as one.
            foreach(int lines in new[]{990,640}) foreach(bool models in new[]{false,true}) foreach(string l in new[]{"ja","en"}){
                choices.Language=l;
                everyMesh=models;
                room=delegate { return lines; };
                using(var w=new Launcher(true)) for(int way=0;way<8;++way) foreach(Control area in new Control[]{w.head,w.top,w.bar,w.pages[0],w.pages[1],w.pages[2],w.pages[3],w.bottom}) foreach(Control c in area.Controls){
                    if(area.Parent==w.list && !area.Visible) w.tabs.Value=Array.IndexOf(w.pages,area);
                    if(way==0 && (w.update.Parent!=w.head || w.report.Parent!=w.head || w.head.Bottom!=(w.low?w.middle.Top+w.top.Top-w.middle.AutoScrollPosition.Y:w.top.Top))) throw new Exception("The update and the bug report are not at the top");
                    w.update.Text=(way&1)!=0?w.L("更新する","Update now")+"  42c-beta":w.L("更新を確認","Check for updates");
                    if((way&3)==0) w.News("");
                    else if((way&3)==1) w.News(w.L("新しいバージョン：","Newer version: ")+"42c-beta  (180 MB)"+w.L("。「更新する」で導入する。",". \"Update now\" installs it."));
                    else w.News(w.Made(w.L("AC6VR_不具合の記録_20261223-140500.zip","AC6VR_bug_report_20261223-140500.zip"),17940000),Root,(way&3)==2?w.L("フォルダを開く","Open the folder"):w.L("記録のフォルダを開く","Open the log folder"),(way&3)==3);
                    w.locked=(way&1)!=0;
                    w.mode.Checked=(way&2)!=0;
                    w.settings[PlayerSettings.Display]=way>>2;
                    w.RefreshOptions();
                    foreach(int bad in new[]{0,1,2,3,4,5}){
                    w.stuck=bad==0?"":w.L("Game\\start_protected_game.exe の控えが無いか、壊れている。","The kept original of Game\\start_protected_game.exe is missing or damaged.");
                    w.next=bad==3?Next.Again:Next.Steam;w.lost=bad==2;w.fault=bad<4?Fault.None:bad==4?Fault.Place:Fault.Start;
                    if(bad>3) {
                        w.next=Next.Nothing;
                        w.stuck=bad==4?new Faults(Root,Root,Config,l=="ja").Place():Faults.Longest(l=="ja");
                        w.Tell(w.L("起動できない。","Not started. ")+Faults.Longest(l=="ja"));
                    } else w.Tell("");
                    w.ShowSwitch();
                    if(w.launch.Bottom+16!=w.bottom.Height || w.state.Bottom>w.launch.Top) throw new Exception("The state line runs into the start button");
                    if(c.Right>area.Width || !w.low && w.head.Height+w.top.Height+w.bottom.Height>(bad>3?820:700)) throw new Exception("Window part outside: "+c.Text);
                    if(w.low!=(lines<800) || w.low && (area.Parent==w.list && c.Bottom>w.list.Height || area.Parent==w && area.Dock==DockStyle.Fill || w.list.Parent!=w.middle || bad==0 && w.middle.Height<(w.news.Height>0?200:280))) throw new Exception("On a low screen, out of reach: "+c.Text);
                    var pick=c as Pick;
                    string cut=pick==null?null:pick.Overflow();
                    var button=c as Button;
                    if(button!=null && TextRenderer.MeasureText(button.Text,button.Font).Width>button.Width-12) cut=button.Text;
                    var label=c as Label;
                    if(label!=null && label.Text!="" && Tall(label,label.Width)>label.Height+2) cut=label.Text;
                    // The name of a setting has one line; a second would run into what stands below it.
                    if(label!=null && label.Font==w.bold && label.Left==Side && label.Width==Text1 && TextRenderer.MeasureText(label.Text,label.Font,Size.Empty,TextFormatFlags.NoPrefix).Width>Text1) cut=label.Text;
                    if(cut!=null) throw new Exception("Window text cut off ("+l+"): "+cut);
                    if(l=="en") foreach(char k in c.Text) if(k>=0x3000 && k<=0x9FFF) throw new Exception("Window text not in English: "+c.Text);
                    }
                }
            }
        } finally { everyRow=false;everyMesh=null;choices.Language=kept;room=usual; }
    }
    // The row of the other mods: what it says in every state, that it has room, and what the choice keeps.
    static void TestOthers()
    {
        bool modded=choices.Mod;
        string shared=OtherMods.Profiles, language=choices.Language, root=othersRoot, game=othersGame, dir=Path.Combine(Path.GetTempPath(),"ac6vr-row-"+Guid.NewGuid().ToString("N")), copy=Environment.GetEnvironmentVariable("AC6VR_TEST_SAVE");
        Action<bool,string> need=delegate(bool ok,string what) { if(!ok) throw new Exception("The row of the other mods: "+what); };
        try {
            Environment.SetEnvironmentVariable("AC6VR_TEST_SAVE",null);
            OtherMods.Profiles=Path.Combine(dir,"none");
            othersRoot=Path.Combine(dir,"AC6VRMOD");othersGame=Path.Combine(dir,"Game");
            foreach(string l in new[]{"ja","en"}) {
                choices.Language=l;
                if(Directory.Exists(dir)) Directory.Delete(dir,true);
                Directory.CreateDirectory(othersRoot);Directory.CreateDirectory(othersGame);
                using(var w=new Launcher(true)) {
                    Label below=null;
                    foreach(Control c in w.othersText.Parent.Controls) if(c.Text==w.L("設定を初期化","Reset settings")) below=(Label)c;
                    int apart=below.Top-w.othersText.Bottom;
                    Action<bool,bool,string> see=delegate(bool on,bool warn,string part) {
                        w.locked=false;w.mode.Checked=true;w.LookOthers();w.RefreshOptions();
                        string text=w.othersText.Text;
                        need(w.others.Enabled && w.others.Checked==on && w.othersPick.Enabled==on && (w.othersText.ForeColor==Look.Warn)==warn && text.Contains(part),l+", "+part+": "+text);
                        need(Tall(w.othersText,w.othersText.Width)<=w.othersText.Height && below.Top-w.othersText.Bottom==apart && w.othersText.Top>=w.othersPick.Bottom,"no room: "+text);
                        foreach(char k in l=="en"?text:"") need(k<0x3000 || k>0x9FFF,"not in English: "+text);
                    };
                    // On at first, with nothing kept. Off is kept.
                    string ini=Path.Combine(othersRoot,"AC6VR.mods.ini");
                    see(true,false,l=="ja"?"見つからない":"No other mods were found");need(!File.Exists(ini),"looking writes nothing");
                    w.KeepOthers(false,w.othersFrom);see(false,false,l=="ja"?"読み込まない":"are loaded");
                    // One thing that is there is used, and that is not a choice: it can go again.
                    string one=Path.Combine(dir,"one.me3"), missing=System.Linq.Enumerable.Aggregate(new[]{1,2,3,4,5},"",(s,n)=>s+"[[natives]]\npath = 'a DLL with quite a long name "+n+".dll'\n");
                    Directory.CreateDirectory(Path.Combine(dir,"files","parts"));
                    File.WriteAllText(one,"profileVersion = \"v1\"\n[[packages]]\npath = 'files'\n");
                    see(false,false,l=="ja"?"読み込まない":"are loaded");
                    File.Delete(ini);see(true,false,"one.me3");need(w.othersFrom=="","the only one there is, chosen by nobody: "+w.othersFrom);
                    w.KeepOthers(true,w.othersFrom);see(true,false,"one.me3");need(w.othersFrom=="","switched on, chosen by nobody");
                    // A choice stays while it is off.
                    w.KeepOthers(true,one);w.KeepOthers(false,w.othersFrom);see(false,false,"");need(w.othersFrom==one,"still chosen while it is off");
                    w.KeepOthers(true,w.othersFrom);
                    foreach(string name in Faults.Strangers) File.WriteAllText(Path.Combine(othersGame,name),"");
                    see(true,false,"Game\\dinput8.dll");need(!w.othersText.Text.Contains("dxgi"),"what draws is not named");
                    // Those files are part of playing with the MOD. The normal game does not have them, and the window says so.
                    foreach(bool mod in new[]{true,false}) {
                        choices.Mod=mod;
                        var left=NotNormal(othersGame,Path.Combine(dir,"none.xml"));
                        need(left.Contains("Game\\dinput8.dll")!=mod && left.Contains("Game\\dxgi.dll"),"not part of the normal game, "+mod+": "+string.Join(", ",left));
                    }
                    File.AppendAllText(one,missing);see(true,true,l=="ja"?"ほか 2":"2 more");
                    File.WriteAllText(one,"[[");see(true,true,"line 1");
                    File.Delete(one);see(true,true,l=="ja"?"見つからない":"not found");
                    // Two to choose from: the player says which.
                    w.KeepOthers(true,"");
                    foreach(string name in new[]{"a.me3","b.me3"}) File.WriteAllText(Path.Combine(dir,name),"profileVersion = \"v1\"\n[[packages]]\npath = 'files'\n");
                    see(true,true,l=="ja"?"2 個見つかった":"2 found");need(w.othersFrom=="" && !w.together.Some,"one of two was taken: "+w.othersFrom);
                    // Back to the defaults: on, with nothing chosen.
                    w.KeepOthers(false,Path.Combine(dir,"a.me3"));w.ResetOthers();see(true,true,l=="ja"?"2 個見つかった":"2 found");need(w.othersFrom=="","still chosen after the reset");
                    w.locked=true;w.RefreshOptions();need(!w.others.Enabled && !w.othersPick.Enabled,"while the game runs");
                    w.locked=false;w.mode.Checked=false;w.RefreshOptions();need(!w.others.Enabled && !w.othersPick.Enabled,"with the MOD off");
                    need(TextRenderer.MeasureText(w.othersPick.Text,w.othersPick.Font).Width<w.othersPick.Width-12,"button: "+w.othersPick.Text);
                }
            }
        } finally {
            choices.Mod=modded;OtherMods.Profiles=shared;choices.Language=language;othersRoot=root;othersGame=game;Environment.SetEnvironmentVariable("AC6VR_TEST_SAVE",copy);
            if(Directory.Exists(dir)) Directory.Delete(dir,true);
        }
    }
    // The resolution is on the first screen. On the monitor the game keeps its own size: that is shown, and what was chosen for VR stays.
    static void TestSave()
    {
        Func<string> at=savesAt;
        Func<uint> who=player;
        Func<bool> busy=playing;
        Func<Form,string,bool> asks=sure;
        bool copies=choices.CopySave;
        string path=NewSavePath, language=choices.Language, top=Path.Combine(Path.GetTempPath(),"ac6vr-saves-"+Guid.NewGuid().ToString("N")), one=Path.Combine(top,"76561197960265735");
        string normal=Path.Combine(one,ModSave.Normal), mod=Path.Combine(one,ModSave.Mod), asked="";
        bool yes=false;
        Action<bool,string> need=delegate(bool ok,string what) { if(!ok) throw new Exception("The row of the save: "+what); };
        try {
            savesAt=delegate { return top; };
            player=delegate { return 0; };
            playing=delegate { return false; };
            sure=delegate(Form on,string text) { asked=text;return yes; };
            NewSavePath=Path.Combine(top,"new.txt");
            foreach(string l in new[]{"ja","en"}) {
                choices.Language=l;
                if(Directory.Exists(top)) Directory.Delete(top,true);
                Directory.CreateDirectory(one);
                using(var w=new Launcher(true)) {
                    Label below=null;
                    foreach(Control c in w.saveText.Parent.Controls) if(c.Text==w.L("使用条件","Terms")) below=(Label)c;
                    int apart=below.Top-w.saveText.Bottom;
                    Action<bool,bool,string> see=delegate(bool copy,bool back,string what) {
                        w.locked=false;w.RefreshOptions();
                        need(w.saveCopy.Enabled==copy && w.saveBack.Enabled==back,l+", "+what+": "+w.saveText.Text);
                        need(Tall(w.saveText,w.saveText.Width)<=w.saveText.Height && below.Top-w.saveText.Bottom==apart && w.saveText.Top>=w.saveBack.Bottom,"no room, "+what);
                        foreach(var b in new[]{w.saveCopy,w.saveBack}) need(TextRenderer.MeasureText(b.Text,b.Font).Width<b.Width-12,"button: "+b.Text);
                    };
                    // No save at all: a start begins a new one, and nothing is put into the folder. The choice to copy cannot be made; where it was made before, the start says so.
                    choices.CopySave=false;see(false,false,"no save at all");need(w.saveFirst!=null && !w.saveFirst.Enabled && w.saveFirst.Value==0,"nothing to choose");
                    BeginSave();need(Directory.GetFileSystemEntries(one).Length==0 && SaveBegan(NewSavePath)!="","a PC without a save");
                    File.Delete(NewSavePath);choices.CopySave=true;string stopped="";try { BeginSave(); } catch(IOException e) { stopped=e.Message; }
                    need(stopped!="" && Directory.GetFileSystemEntries(one).Length==0 && !File.Exists(NewSavePath) && choices.CopySave,"nothing to copy, and it stops: "+stopped);
                    // The ordinary one alone: a new one is what happens without a choice.
                    choices.CopySave=false;File.WriteAllText(normal,"garage");File.SetLastWriteTime(normal,DateTime.Now.AddHours(-2));
                    see(true,false,"the ordinary one alone");need(w.saveFirst.Enabled && w.saveFirst.Value==0 && w.saveText.Text.Contains(w.L("新しく始まる","begins a new one")),"a new one at first: "+w.saveText.Text);
                    BeginSave();need(File.Exists(mod) && File.ReadAllText(mod)=="" && File.ReadAllText(normal)=="garage" && SaveBegan(NewSavePath)!="","begun as a new one");
                    see(true,false,"the game has not saved yet");need(w.saveFirst.Enabled && w.saveText.Text.Contains(w.L("新しく始まる","begins a new one")),"it can still be chosen: "+w.saveText.Text);
                    // The choice, and back again: nothing changes before the start. Then the copy, once.
                    choices.CopySave=true;see(true,false,"chosen");need(w.saveFirst.Value==1 && File.ReadAllText(mod)=="" && w.saveText.Text.Contains(w.L("普段のセーブを写す","copies the normal one")),"chosen, and nothing done yet: "+w.saveText.Text);
                    choices.CopySave=false;see(true,false,"taken back");need(w.saveFirst.Value==0,"taken back");BeginSave();need(File.ReadAllText(mod)=="","taken back: a new one");
                    choices.CopySave=true;using(File.Open(normal,FileMode.Open,FileAccess.Read,FileShare.None)) { stopped="";try { BeginSave(); } catch(IOException e) { stopped=e.Message; } }
                    need(stopped!="" && File.ReadAllText(mod)=="" && choices.CopySave && SaveBegan(NewSavePath)!="","in use: nothing changed, and nothing starts: "+stopped);
                    BeginSave();need(File.ReadAllText(mod)=="garage" && File.ReadAllText(normal)=="garage" && !choices.CopySave && !File.Exists(NewSavePath) && Directory.GetFiles(one).Length==2,"copied at the start");
                    see(true,false,"a copy");need(!w.saveFirst.Enabled,"the choice is over");
                    // Who has a save of the MOD: no start changes it, whatever the choice says.
                    File.WriteAllText(mod,"played");foreach(bool c in new[]{true,false}) { choices.CopySave=c;BeginSave();need(File.ReadAllText(mod)=="played" && Directory.GetFiles(one).Length==2 && !File.Exists(NewSavePath),"a save of the MOD stays"); }
                    everyRow=false;using(var second=new Launcher(true)) need(second.saveFirst==null,"no row for who has one");
                    File.Delete(mod);using(var second=new Launcher(true)) {
                        need(second.saveFirst!=null && second.saveFirst.Overflow()==null && second.saveFirst.Right==second.mode.Right && second.head.Height+second.top.Height+second.bottom.Height<=700,"the row at the top: "+(second.head.Height+second.top.Height+second.bottom.Height));
                    }
                    everyRow=true;
                    File.WriteAllText(NewSavePath,"2026-12-26 15:34\r\n");File.WriteAllText(mod,"new");see(true,false,"a new one, and the ordinary one");need(w.saveText.Text.Contains(w.L("最初から始まった物","began as a new game")),"says so: "+w.saveText.Text);
                    File.SetLastWriteTime(mod,DateTime.Now.AddMinutes(5));
                    yes=false;asked="";w.CopySave();need(asked.Contains(Day(File.GetLastWriteTime(normal))) && File.ReadAllText(mod)=="new","said no");
                    yes=true;w.locked=true;asked="";w.CopySave();w.UndoSave();need(asked=="" && File.ReadAllText(mod)=="new","not while the game runs");
                    w.RefreshOptions();need(!w.saveCopy.Enabled && !w.saveBack.Enabled,"no buttons while the game runs");
                    w.locked=false;playing=delegate { return true; };w.CopySave();playing=delegate { return false; };need(asked=="","the game has just started");
                    File.SetLastWriteTime(mod,DateTime.Now.AddMinutes(5));w.CopySave();need(asked.Contains(w.L("の方が新しい","is the newer one")),"the newer one: "+asked);
                    need(File.ReadAllText(mod)=="garage" && !File.Exists(NewSavePath) && w.said,"copied");see(true,true,"copied, and the one before kept");
                    w.UndoSave();need(File.ReadAllText(mod)=="new","back");see(true,true,"back again");
                    File.WriteAllText(NewSavePath,"2026-12-26 15:34\r\n");
                    using(File.Open(NewSavePath,FileMode.Open,FileAccess.Read,FileShare.Read)) w.CopySave();
                    need(File.ReadAllText(mod)=="garage" && w.state.Text.Contains(w.L("普段のセーブを写した","was copied")),"copied, though the note could not go: "+w.state.Text);
                    BeginSave();need(File.Exists(NewSavePath) && File.ReadAllText(mod)=="garage","a start on a save of the MOD leaves the note");
                    File.Delete(NewSavePath);see(true,true,"two kept");
                    using(File.Open(normal,FileMode.Open,FileAccess.Read,FileShare.None)) { w.CopySave();need(w.state.Text.Contains(w.L("変更はない","Nothing was changed")),"in use: "+w.state.Text); }
                    need(File.ReadAllText(normal)=="garage" && !File.Exists(normal+".bak"),"the ordinary save is as it was");
                }
            }
        } finally { savesAt=at;player=who;playing=busy;sure=asks;NewSavePath=path;choices.Language=language;choices.CopySave=copies;if(Directory.Exists(top)) Directory.Delete(top,true); }
    }
    static void TestSize()
    {
        using(var w=new Launcher(true)) {
            w.locked=false;w.mode.Checked=true;
            foreach(int chosen in new[]{0,1,2,3}) foreach(int display in new[]{0,1,0}) foreach(bool on in new[]{true,false}) {
                w.showing=true;w.size.Value=chosen;w.showing=false;
                w.mode.Checked=on;w.settings[PlayerSettings.Display]=display;w.RefreshOptions();
                string shown=display==1 || chosen==0?w.L("ゲームの設定のまま","Game setting"):GraphicsSession.Sizes[chosen-1].Replace('x','×');
                if(w.size.Value!=chosen || w.size.Shown!=shown || w.size.Enabled!=(on && display==0)) throw new Exception("The resolution "+chosen+" on display "+display+": "+w.size.Shown);
                if(w.sizeNote.Text.Contains("SteamVR")!=(display==0)) throw new Exception("What is said of the resolution on display "+display);
            }
        }
    }
    // The chosen tab is open to its page, and a line divides the page from the others.
    static void TestTabs()
    {
        using(var w=new Launcher(true)) using(var b=new Bitmap(w.ClientSize.Width,Pick.TabHeight)) for(int on=0;on<4;++on) {
            w.tabs.Value=on;
            w.tabs.Width=b.Width;
            w.tabs.DrawToBitmap(b,new Rectangle(0,0,b.Width,b.Height));
            int one=(b.Width-48-12)/4;
            for(int i=0;i<4;++i) {
                int x=24+i*(one+4)+8;
                if(b.GetPixel(x,b.Height-1).ToArgb()!=(i==on?Look.Back:Look.Accent).ToArgb() || b.GetPixel(x,3).ToArgb()!=(i==on?Look.Accent:Look.Bar).ToArgb()) throw new Exception("Tab "+i+" while "+on+" is chosen: "+b.GetPixel(x,b.Height-1)+" "+b.GetPixel(x,3));
            }
            if(w.pages[on].BackColor!=Look.Back || w.bar.BackColor!=Look.Back || w.tabs.Bottom>w.settingHint.Top) throw new Exception("The page is not of the tab's colour");
        }
    }
    static LastStart record;   // of the session that this process runs
    static LastStart Failed(string how,string reason)
    {
        var o=record??LastStart.Now(how,"failed");
        o.End="failed";
        o.Reason=reason;
        o.Write(LastPath);
        return o;
    }
    // The button, and "Play" in Steam: the same start.
    static Process StartPlayer(PlayerSettings chosen)
    {
        // On the monitor the window stays as the player has it: the picture is made for its size.
        return StartGame("replay"+(choices.High && chosen[PlayerSettings.Display]==0?"-hd":"")+"-hud",Mesh("cockpit"),chosen,StoredSize());
    }
    void BeginLaunch()
    {
        if(!mode.Checked) { StartPlain();return; }
        locked=modded=true;
        trouble=null;
        began=DateTime.UtcNow;
        seconds=0;
        RefreshOptions();
        Tell(L("ゲームのバージョンと設定を確認中…","Checking the game and the settings…"));
        state.Refresh();
        try {
            Check();
            string first=outside(ja,Headset);
            if(first!="") throw new Exception(first);
            if(Playing()) throw new Exception(L("AC6 は起動処理中か、動作中。","AC6 is starting or running already."));
            FromGame(true);
            BeginSave();
            session=StartPlayer(settings);
            Tell(L("AC6 の起動待ち…","Waiting for AC6 to start…"));
        } catch(Exception e) {
            Ended(Failed(Headset?"vr":"desktop",Faults.Words(e,ja)));      // also where the record cannot be written
        }
    }
    void Forget()
    {
        if(session!=null) {session.Dispose();session=null;}
        if(status!=null) {status.Dispose();status=null;}
        game=0;
    }
    // Once in a second. The game may have been started and closed without this window.
    void Follow()
    {
        if(session!=null && session.HasExited && session.ExitCode==UpdatingAfterExit) { Close();return; }
        bool running=session!=null && !session.HasExited || Playing();
        if(running!=locked){
            locked=running;
            if(running) { said=modded=false;trouble=null;began=DateTime.UtcNow;seconds=0;ShowNormal();ShowLast();RefreshOptions(); }
            else Ended();
        }
        if(running && (session!=null || worker())) modded=true;
        if(running) ReportGame();
        else Repaired();
        if(finer!=null && (soon>0 || pictures.Busy)) ShowFiner(mode.Checked && !locked && net<=Net.Asks);
    }
    void ReportGame()
    {
        ++seconds;
        if(game==0) {
            game=found();
            if(game==0 && seconds>120) Tell(L("AC6 の起動を確認できない。Steam が動作しているか確認すること。","AC6 did not start. Check that Steam is running."));
            if(game==0) return;
            status=new Status(game);
            trouble=new Trouble(LogPath){Flat=!Headset};
            ShowNormal();
        }
        last=LastStart.Load(LastPath);
        ShowLast();
        // 12-26: opened for the first time beside a game that was running already, "MOD off" was read as the choice.
        if(!modded) { Tell(choices.Mod?L("AC6 は、MOD なしで動作中。ゲームを終了し、起動し直すと、MOD が有効になる。","AC6 is running without the mod. Close it and start it again to play with the mod."):L("AC6 は動作中（MOD オフ）。","AC6 is running (MOD off)."));return; }
        bool ready=trouble.Here=status.Read();
        trouble.Step(ready?status.Stage:0,status.Pairs);
        bool plain=trouble.Plain=settings[PlayerSettings.View]!=0 || !Mesh("cockpit");       // the package comes without the cockpit's model
        string message=trouble.Words(ja,false);
        if(message!="" || !ready) { Tell(message!=""?message:L("MOD の準備中…","Waiting for the mod…")+trouble.Wait(ja));return; }
        bool flat=last!=null && last.Mode=="desktop";
        switch(status.Stage) {
        case 1: message=L("HMD の追跡の開始待ち…","Waiting for the headset's tracking…"); break;
        case 2: message=L("平らな画面で表示中。出撃すると自動で立体になる。","Flat for now. It turns to stereo by itself in a mission."); break;
        case 3: message=L("両眼の映像を準備中…","Getting both eyes ready…"); break;
        case 4: message=plain?L("立体で表示中。位置合わせ：F1。","Stereo. Recenter: F1."):
            L("立体で表示中。位置合わせ：F1、右スティックを右に3秒、または座席右のレバー。","Stereo. Recenter: F1, hold the right thumbstick right for 3s, or use the seat lever."); break;
        default: message=L("MOD の準備中…","Waiting for the mod…")+trouble.Wait(ja); break;
        }
        // On the desktop: the same steps without a headset, and none where the normal view was chosen.
        if(flat) message=status.Stage<2 || plain?L("デスクトップに表示中。","Shown on the desktop."):
            status.Stage==2?L("ゲームの画面を表示中。出撃するとコクピットになる。","The game's own picture for now. It becomes the cockpit in a mission."):
            status.Stage==3?L("コクピットを準備中…","Getting the cockpit ready…"):L("コクピットを表示中。","In the cockpit.");
        Tell(message);
        if(status.Stage>1 && Watch.Front()!=game) {
            state.Text+="\n"+L("ゲームの窓が手前に無いので、操縦できない。ゲームの窓を一度クリックする。","The controls do not work: another window is in front. Click the game's window once.");
            return;
        }
        string wanted=choices.High && !flat?StoredSize():"";
        int w=status.Width, h=status.Height;
        if(w>0 && h>0) state.Text+="\n"+L("ゲームの映像 ","Game picture ")+w+"×"+h+(wanted!="" && w+"x"+h!=wanted?L("（選択と異なる）"," (not the chosen size)"):"")+
            (flat?"":L("、HMD へ送った映像 ",", sent to the headset: ")+status.Pairs.ToString("N0",CultureInfo.InvariantCulture)+L(" 組"," pairs"));
    }
    // The game is gone, or never came.
    void Ended(LastStart known=null)
    {
        if(trouble!=null) trouble.End();               // the last lines of the log
        Forget();
        locked=false;
        var before=last;
        last=known ?? LastStart.Load(LastPath) ?? before;
        choices.Reload();                              // the session wrote down the language of the game
        said=false;
        RefreshOptions();
        ShowNormal();
        ShowLast();
        // Without the MOD there is nothing to tell, and the record is of an earlier start: but for a start that failed before its session.
        if(last==null || last.Mode=="plain" || !modded && File.GetLastWriteTimeUtc(LastPath)<began) return;
        // The bug report made in the pause menu: also when the game went down in the middle of it.
        string zip=Support.Packed(Root,last.Begin);
        Tell((last.Save?LastStart.Changed(ja)+"\n":"")+(last.End=="ok"?L("ゲームが終了した。画質の設定は元に戻した。","The game has ended. Its graphics options are back as they were."):
              last.Nothing?L("起動できない。","Not started. ")+last.Reason:
              (trouble!=null && trouble.Removed?Trouble.Gpu(ja)+"\n":"")+
              L("ゲームが異常終了した。上の「問題を報告」で zip を作成できる。","The game stopped early. \"Report a problem\" above makes a zip."))+
             (zip==null?"":"\n"+L("不具合の記録の zip：","Bug report: ")+zip));
        if(last.End=="ok" && Ja!=ja) { again=true;Close(); }   // the player chose the other language in the game
    }

    // ---- "Play" in Steam with the MOD on: AC6VR.exe --steam, started by the copy that stands in the place of the game's own
    // start program (SteamSwitch). No window unless something is wrong. SteamSwitch.Normal: the normal game, please.
    static T Front<T>(Func<Form,T> show) { using(var front=new Form{TopMost=true,ShowInTaskbar=false}) return show(front); }
    static Action<string> alarm=delegate(string text) { Front(f=>MessageBox.Show(f,text,"AC6VR",MessageBoxButtons.OK,MessageBoxIcon.Warning)); };
    static Func<string,bool> instead=delegate(string text) { return Front(f=>MessageBox.Show(f,text,"AC6VR",MessageBoxButtons.YesNo,MessageBoxIcon.Warning))==DialogResult.Yes; };
    static Action check=Check;
    static Func<bool,bool,string> outside=delegate(bool japanese,bool vr) { string there=Faults.Elsewhere(Game,japanese);return there!=""?there:Faults.Now(japanese,vr); };
    static Func<bool> playing=Running, worker=Worker;
    static Func<int> found=Watch.Game;
    static Action<Form,bool> data=delegate(Form owner,bool start) { GameDataWindow.Do(owner,new GameData.Job(Game,Run),start,Ja); };
    static int FromSteam()
    {
        // Not the normal game because another program has the file open just now: "Play" started the MOD the last time.
        if(!choices.Read && !choices.Reload()) { alarm(S("AC6VR.launcher.ini を、ほかのプログラムが使用中のため、設定を読めない。もう一度「プレイ」を押す。","The settings could not be read: another program has AC6VR.launcher.ini open. Press Play again."));return 1; }
        if(!choices.Mod) { LastStart.Now("plain","steam").Write(LastPath);return SteamSwitch.Normal; }
        if(playing()) { alarm(S("AC6 は起動処理中か、動作中。","AC6 is starting or running already."));return 1; }
        string why;
        var chosen=new PlayerSettings();
        try {
            if(!Disk.Patient(delegate { chosen=PlayerSettings.Load(SettingsPath); })) chosen=PlayerSettings.Load(SettingsPath);     // the second one says why
            check();
            string first=outside(Ja,chosen[PlayerSettings.Display]==0);
            if(first!="") throw new Exception(first);
            data(null,true);
            BeginSave();
            using(var worker=StartPlayer(chosen)){
                bool told=false;
                var trouble=new Trouble(LogPath){Flat=chosen[PlayerSettings.Display]!=0};
                while(!worker.WaitForExit(1000)){
                    var now=told?null:LastStart.Load(LastPath);
                    if(now==null || now.End!="running" || now.Stage==0 && found()==0) continue;       // not counted before the game itself is there
                    trouble.Here=now.Stage!=0 || Status.Here(found());
                    trouble.Step(now.Stage,now.Pairs);
                    string bad=trouble.Words(Ja,true);
                    if(bad=="") continue;
                    told=true;
                    alarm(bad+S("\n\nMOD を使わずに遊ぶ場合は、ゲームを終了し、AC6VR.exe で MOD オフを選ぶ。","\n\nTo play without the mod, close the game and choose MOD off in AC6VR.exe."));
                }
                trouble.End();
                if(trouble.Removed) alarm(Trouble.Gpu(Ja));
                var end=LastStart.Load(LastPath);
                if(end==null || end.End!="failed" || !end.Nothing) return 0;
                why=end.Reason;
            }
        } catch(Exception e) {
            why=Faults.Words(e,Ja);
            Failed(chosen[PlayerSettings.Display]==0?"vr":"desktop",why);
        }
        return instead(S("MOD オンで起動できない。通常の AC6 を起動しますか？","The game could not be started with the mod. Start the normal game?")+"\n\n"+why)?SteamSwitch.Normal:1;
    }

    // The first headset sessions (docs/hmd_check.md, tools/hmd_session.py): the session
    // is recorded, and no option of a test run may be left over in the environment.
    static bool TestOnly(string name)
    {
        return name.StartsWith("AC6VR_TEST_",StringComparison.OrdinalIgnoreCase) ||
               name.Equals("AC6VR_HIDE_FLAT_TEST",StringComparison.OrdinalIgnoreCase) ||
               name.Equals("AC6VR_BACKGROUND",StringComparison.OrdinalIgnoreCase);
    }
    static void PrepareHeadsetCheck()
    {
        foreach(object key in new System.Collections.ArrayList(Environment.GetEnvironmentVariables().Keys))
            if(TestOnly((string)key)) Environment.SetEnvironmentVariable((string)key,null);
        Environment.SetEnvironmentVariable("AC6VR_HMD_RECORD","1");
    }
    static void TestHeadsetCheck()
    {
        Environment.SetEnvironmentVariable("AC6VR_TEST_MARKER","1");
        Environment.SetEnvironmentVariable("AC6VR_HIDE_FLAT_TEST","1");
        Environment.SetEnvironmentVariable("AC6VR_NEAR_FADE","0");
        PrepareHeadsetCheck();
        if(Environment.GetEnvironmentVariable("AC6VR_TEST_MARKER")!=null ||
           Environment.GetEnvironmentVariable("AC6VR_HIDE_FLAT_TEST")!=null ||
           Environment.GetEnvironmentVariable("AC6VR_NEAR_FADE")!="0" ||
           Environment.GetEnvironmentVariable("AC6VR_HMD_RECORD")!="1") throw new Exception("Headset check environment");
    }
    [STAThread] static int Main(string[] args)
    {
        if(SteamSwitch.Stands) return SteamSwitch.Play(Environment.CommandLine,instead,alarm);
        if(args.Length==2 && args[0]=="--updated" && Package.Code(args[1])!=0 && args[1]==Package.Published(Root) && !Package.Built(Root)) {
            afterUpdate=true;
            if(!choices.Reload() || !choices.Mod) return 1;
            return FromSteam();
        }
        if(args.Length>0) {
            try {
                if(args[0]=="--sweep" && args.Length==2) return SteamSwitch.Swept(args[1]);
                if(args[0]=="--steam") return FromSteam();
                if(args.Length!=1) return 2;
                if(args[0]=="--settings-test") {
                    Package.Test();GraphicsSession.Test();PlayerSettings.Test();WindowChoices.Test();GameLanguage.Test();LastStart.Test();Session.Test();ModSave.Test();Own.Test();Watch.Test();SteamSwitch.Test();Faults.Test();OtherMods.Test();Trouble.Test();Support.Test();HdTextures.Test();GameData.Test();GameDataWindow.Test();TestHeadsetCheck();
                    TestPlain();TestWindow();GuideWindow.Test();
                    string valid="[ADDON]\r\nAddonPath=.\\addons\r\n";
                    if(!Package.AddonConfigured(valid) || Package.AddonConfigured(valid+valid) ||
                       Package.AddonConfigured(valid+"\0") || Package.AddonConfigured("[GENERAL]\nAddonPath=addons") ||
                       Package.AddonConfigured(new string('\0',2571))) return 1;
                    return 0;
                }
                if(args[0]=="--session-replay" || args[0]=="--session-replay-hd" ||
                   args[0]=="--session-replay-hud" || args[0]=="--session-replay-hd-hud")
                    return RunSession(args[0].Substring("--session-".Length));
                if(args[0]=="--session-probe") return RunSession("probe");
                if(args[0]=="--check") {Check();return 0;}
                if(args[0]=="--hd-make") return HdTextures.Make(Game,Run,Environment.GetEnvironmentVariable("AC6VR_HD_PARTS"));
                if(args[0]=="--hd-remove") return HdTextures.Remove(Run);
                if(args[0]=="--game-data") return GameData.Prepare(Game,Run,true)?0:1;
                if(args[0]=="--mock-motion") return RunSession("motion");
                if(args[0]=="--mock-hd") return RunSession("mock-hd");
                if(args[0]=="--garage-test") return RunSession("garage-test");
                if(args[0]=="--garage-cockpit"){
                    if(!File.Exists(Path.Combine(Run,"addons","cockpit.ac6mesh"))) return 4;
                    Environment.SetEnvironmentVariable("AC6VR_COCKPIT","1");
                    return RunSession("garage-test");
                }
                if(args[0]=="--session-vr-garage") return RunSession("vr-garage");
                if(args[0]=="--test-headset"){
                    if(!PrepareTestHeadset()) return 5;
                    Environment.SetEnvironmentVariable("AC6VR_COCKPIT",File.Exists(Path.Combine(Run,"addons","cockpit.ac6mesh"))?"1":"0");
                    return RunSession("vr-garage");
                }
                bool headset=args[0]=="--hmd-check";
                if(args[0]=="--vr-garage" || headset){
                    if(headset){
                        if(!Mesh("cockpit") || !Mesh("glove")) return 4;
                        PrepareHeadsetCheck();
                    }
                    Check();
                    string how="";
                    var given=new PlayerSettings();
                    if(headset) given[PlayerSettings.HeadBob]=3;            // to be tried there: 40 cm (BACKLOG 175). For a player it begins with 20
                    using(var worker=StartGame("vr-garage",headset,given,StoredSize())){
                        worker.WaitForExit();
                        var end=LastStart.Load(LastPath);
                        if(worker.ExitCode!=0) how=end!=null && end.Reason!=""?end.Reason:"exit "+worker.ExitCode;
                    }
                    File.WriteAllText(Path.Combine(Root,"garage-session.log"),how==""?S("ゲームが終了した。","The game has ended."):how,Encoding.UTF8);
                    return 0;
                }
                if(args[0]=="--passes") return RunSession("passes");
                if(args[0]=="--core-log") return RunSession("core-log");
                if(args[0]=="--core-garage") return RunSession("core-garage");
                if(args[0]=="--core-garage-front") return RunSession("core-garage-front");
                if(args[0]=="--memory-garage") return RunSession("memory-garage");
                if(args[0]=="--core-inspect") return RunSession("core-inspect");
                if(args[0]=="--ac-test" && args.Length==1) return RunSession("ac-test");
                if(args[0]=="--ac-test-operation") return RunSession("ac-test-operation");
                if(args[0]=="--ac-test-manual") return RunSession("ac-test-manual");
                if(args[0]=="--probe" || args[0]=="--mock") return RunSession(args[0].Substring(2));
                return 2;
            } catch(Exception e) {
                Disk.Patient(delegate { File.WriteAllText(Path.Combine(Root,"preflight.log"),e.Message,Encoding.UTF8); });
                if(args[0].StartsWith("--session-replay",StringComparison.Ordinal) || args[0]=="--session-vr-garage") Failed(How,Faults.Words(e,Ja));
                return 1;
            }
        }
        Application.EnableVisualStyles();
        try {
            for(bool open=true;open;)
                using(var app=new Launcher()){
                    Application.Run(app);
                    open=app.again;
                }
        } catch(Exception e) { alarm(Faults.Words(e,Ja));return 1; }
        return 0;
    }
}
