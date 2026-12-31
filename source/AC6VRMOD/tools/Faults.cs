using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using Microsoft.Win32;
using Microsoft.Win32.SafeHandles;

// Why the game cannot be started with the MOD on this PC: the cause and what to do about it, in one or two sentences. Asked before
// anything is changed (docs/launcher.md). What comes and goes, as Steam itself, is asked at the start alone (Now).
sealed class Faults
{
    // 1.09, regulation 1.09.1
    public const string GameVersion="1.9.0.0", GameDigest="E003771E5548BCA91882C1D7DFE2DF3DE97CEE05C2C989D0C0E34B036EA610D6";
    const string Profile="profileVersion = \"v1\"\nsavefile = \"AC60000.ac6vr\"\nstart_online = false\n\n[[supports]]\ngame = \"armoredcore6\"\n\n[[natives]]\npath = 'AC6VRBoot.dll'\n\n[[natives]]\npath = 'ReShade64.dll'";
    // What another mod puts beside the game to be loaded by it.
    public static readonly string[] Strangers={"dxgi.dll","d3d12.dll","dinput8.dll","version.dll","winmm.dll","ReShade.ini","ReShade64.dll"};
    static readonly string[] Parts={"me3/bin/me3.exe","me3/bin/me3_mod_host.dll","me3/bin/me3-launcher.exe","AC6VRBoot.dll","addons/AC6VR.addon64","ReShade64.dll","ReShade.ini","offline.me3"};
    readonly string top, run, game, config;
    readonly bool ja;
    string digest=GameDigest, system=Environment.SystemDirectory;    // others in the test
    public Faults(string root,string gameFolder,string graphics,bool japanese) { top=root;run=Path.Combine(root,"offline");game=gameFolder;config=graphics;ja=japanese; }
    string L(string j,string e) { return ja?j:e; }

    public string First()
    {
        foreach(var look in new Func<string>[]{Place,Files,Writable,Setup,Others,Mods,Version,Runtime,Options}) { string bad=look();if(bad!="") return bad; }
        return "";
    }
    // Put somewhere else.
    public string Place()
    {
        const string exe="armoredcore6.exe";
        if(File.Exists(Path.Combine(game,exe))) return "";
        if(File.Exists(Path.Combine(game,"Data0.bdt")) || File.Exists(Path.Combine(game,SteamSwitch.Name)))
            return L("「Game」フォルダに armoredcore6.exe が無い。Steam がゲームを更新中なら、終わるのを待つ。そうでなければ、Steam の「ゲームファイルの整合性を確認」で元に戻す。",
                "armoredcore6.exe is missing in the folder \"Game\". If Steam is updating the game, wait until it is done. If not, let Steam put it back: \"Verify integrity of game files\".");
        string beside=Path.GetDirectoryName(Path.GetFullPath(game)), up=Path.GetDirectoryName(beside);
        // One step beside the right place: what to move, not where the game is.
        if(up!=null && File.Exists(Path.Combine(up,"Game",exe)))
            return L("フォルダが二重になっている。「"+Path.GetFileName(beside)+"」の中の AC6VRMOD フォルダを、1 つ上（「Game」フォルダの隣）へ移し、そこの AC6VR.exe を開く。",
                "One folder too many. Move the folder AC6VRMOD out of \""+Path.GetFileName(beside)+"\", beside the folder \"Game\", and open AC6VR.exe there.");
        if(File.Exists(Path.Combine(beside,exe)))
            return L("「Game」フォルダの中に置いてある。AC6VRMOD フォルダを 1 つ上（「Game」フォルダの隣）へ移し、そこの AC6VR.exe を開く。",
                "This is inside the folder \"Game\". Move the folder AC6VRMOD one step up, beside \"Game\", and open AC6VR.exe there.");
        return L("ここには AC6 が無い。AC6VRMOD フォルダは、ゲームの「Game」フォルダの隣に置く（Steam の「管理 → ローカルファイルを閲覧」で開く場所）。配布された AC6VR.exe をそこで開くと、自動で作られる。",
              "AC6 is not here. The folder AC6VRMOD belongs beside the game's folder \"Game\" (Steam: Manage > Browse local files). The AC6VR.exe that was given out makes it when it is opened there.");
    }
    string Files()
    {
        foreach(string name in Parts) {
            var file=new FileInfo(Path.Combine(run,name));
            if(!file.Exists || file.Length==0) return L("MOD のファイルが無い：offline\\","A file of the mod is missing: offline\\")+name.Replace('/','\\')+
                L("。ウイルス対策ソフトの隔離を確認する。",". Check whether your antivirus quarantined it. ")+Package.Again(ja);
        }
        // Parts of two versions do not fit each other. (ReShade writes into its own file; Setup looks at that one.)
        string wrong=Package.Wrong(Path.GetDirectoryName(Path.GetFullPath(run)),Array.ConvertAll(Array.FindAll(Parts,n=>n!="ReShade.ini" && n!="offline.me3"),n=>"offline/"+n));
        return wrong==""?"":L("MOD のファイルが、この版の物と違う：","A file of the mod is not the one of this version: ")+wrong.Replace('/','\\')+
            L("。更新が途中で止まったか、ウイルス対策ソフトが変えた。ゲームとこの窓を閉じる。",". An update stopped halfway, or your antivirus changed it. Close the game and this window. ")+Package.Again(ja);
    }
    // Settings, the log, the data from the game: nothing of it could be kept, and a report would be empty.
    string Writable()
    {
        string addons=Path.Combine(run,"addons");
        try { using(new FileStream(Path.Combine(addons,"write-test.tmp"),FileMode.Create,FileAccess.Write,FileShare.None,16,FileOptions.DeleteOnClose)) {} return ""; }
        catch(Exception e) {
            var why=GameData.Writing(e,Path.Combine(addons,"x"),1<<20);
            return GameData.Words(why,ja);
        }
    }
    string Setup()
    {
        string name=File.ReadAllText(Path.Combine(run,"offline.me3")).Replace("\r","").Trim()!=Profile?"offline.me3":
            !Package.AddonConfigured(File.ReadAllText(Path.Combine(run,"ReShade.ini")))?"ReShade.ini":"";
        return name==""?"":L("MOD の起動の設定が、配布時と違う：offline\\","The mod's start setup was changed: offline\\")+name+
            L("。このファイルを消す。",". Delete this file. ")+Package.Again(ja);
    }
    string Others()
    {
        // The loaders of other mods can stay, unless "Other mods" was switched off (OtherMods.cs). What draws cannot.
        bool on=OtherMods.On(top);
        var found=Array.FindAll(Strangers,n=>File.Exists(Path.Combine(game,n)) && !(on && OtherMods.Loader(game,n)));
        return found.Length==0?"":Strange(string.Join(", ",found),!on && Array.TrueForAll(found,n=>OtherMods.Loader(game,n)));
    }
    string Mods()
    {
        var mods=OtherMods.Of(top,game);
        return mods==null?"":mods.Trouble(ja);
    }
    string Strange(string found,bool together)
    {
        return L("「Game」フォルダに、ほかの MOD のファイルがある：","Another mod is in the folder \"Game\": ")+found+
            L("。別の場所へ移してから起動する。",". Move it somewhere else first.")+
            (together?L("一緒に使う時は、AC6VR.exe の「そのほか」で「ほかの MOD」をオンにする。"," To use it together with this mod, turn on \"Other mods\" under \"More\" in AC6VR.exe."):"");
    }
    string Version()
    {
        string exe=Path.Combine(game,"armoredcore6.exe");
        if(Launcher.Digest(exe)==digest) return "";
        string now=FileVersionInfo.GetVersionInfo(exe).FileVersion??"?";
        System.Version a, b=new System.Version(GameVersion);
        if(now==GameVersion) return L("Game\\armoredcore6.exe が、本来のファイルと違う。Steam の「ゲームファイルの整合性を確認」で元に戻す。",
                                      "Game\\armoredcore6.exe is not the original. Let Steam put it back: \"Verify integrity of game files\".");
        return System.Version.TryParse(now,out a) && a<b?L("ゲームのバージョンが古い"+Pair(now)+"。Steam でゲームを更新する。","The game is too old"+Pair(now)+". Update it in Steam."):Both(now);
    }
    string Pair(string now) { return L("（このゲーム："+now+"、対応："+GameVersion+"）"," (this game: "+now+", the mod: "+GameVersion+")"); }
    string Both(string now)
    {
        return L("この MOD は、ゲームの今のバージョンに対応していない"+Pair(now)+"。対応する MOD が出るまでは、MOD オフで遊べる。",
              "The mod does not support this version of the game"+Pair(now)+". Until there is a newer mod, play with the mod off.");
    }
    // The C++ runtime of Windows, if the MOD's own files name it in their import tables. They lock a mutex that was never set up by a
    // call, as everything built since 14.40 does, and a runtime before that reads address 0 there (tried with 14.22 to 14.36).
    string Runtime()
    {
        var need=new SortedSet<string>(StringComparer.OrdinalIgnoreCase);
        bool recent=false;
        foreach(string name in new[]{"AC6VRBoot.dll","addons/AC6VR.addon64"}) {
            string all=Encoding.GetEncoding(28591).GetString(File.ReadAllBytes(Path.Combine(run,name)));
            foreach(Match m in Regex.Matches(all,"(MSVCP|VCRUNTIME)140[A-Z0-9_]*\\.dll",RegexOptions.IgnoreCase)) need.Add(m.Value);
            recent|=all.Contains("_Mtx_lock") && !all.Contains("_Mtx_init_in_situ");
        }
        string bad="";
        foreach(string name in need) {
            string file=Path.Combine(game,name);                       // the game's own folder comes first
            if(!File.Exists(file)) file=Path.Combine(system,name);
            if(!File.Exists(file)) { bad=name;break; }
            var v=FileVersionInfo.GetVersionInfo(file);
            if(recent && name.Equals("MSVCP140.dll",StringComparison.OrdinalIgnoreCase) && (v.FileMajorPart<14 || v.FileMajorPart==14 && v.FileMinorPart<40)) { bad=name+" "+v.FileMajorPart+"."+v.FileMinorPart;break; }
        }
        return bad==""?"":Old(bad);
    }
    string Old(string bad)
    {
        return L("Microsoft の「Visual C++ 再頒布可能パッケージ（x64）」が、無いか古い（"+bad+"）。公式サイトから最新の物を入れる。",
                            "Microsoft's \"Visual C++ Redistributable (x64)\" is missing or too old ("+bad+"). Install the newest one from Microsoft's site.");
    }
    string Options()
    {
        string lacks=GraphicsSession.Lacks(config);
        if(lacks==null && File.Exists(config) && (File.GetAttributes(config)&FileAttributes.ReadOnly)!=0)
            return L("ゲームの画質の設定（"+Path.GetFileName(config)+"）が、読み取り専用になっている。ファイルのプロパティで「読み取り専用」を外す。",
                "The game's graphics options ("+Path.GetFileName(config)+") are read-only. Clear \"Read-only\" in the properties of the file.");
        return lacks==null?"":lacks==""?
            L("この PC では、AC6 をまだ起動していない。MOD オフで一度起動し、タイトル画面まで進めてから終了する。","AC6 has not run on this PC yet. Start it once with the mod off, go to the title screen, then close it."):
            L("ゲームの画質の設定を読めない（"+lacks+"）。MOD オフで一度起動して、終了する。","The game's graphics options cannot be read ("+lacks+"). Start it once with the mod off, then close it.");
    }
    // me3 starts the game that Steam knows. With a second copy of it on the PC, that can be another one than the one beside the MOD.
    public static string Elsewhere(string game,bool ja,string steam=null)
    {
        try {
            if(steam==null) steam=SteamText.Installed();
            string there=string.IsNullOrEmpty(steam)?"":SteamText.Game(steam);
            const string exe="armoredcore6.exe";
            if(there=="" || !File.Exists(Path.Combine(there,exe)) || Package.Same(Path.Combine(there,exe),Path.Combine(game,exe),true)) return "";     // cannot tell: no reason to refuse a start
            return ja?"Steam の AC6 は、別の場所にある："+there+"。MOD を使うと、そちらのゲームが始まる。AC6VRMOD フォルダを、その「Game」フォルダの隣へ移す。":
                "Steam has AC6 in another place: "+there+". With the mod, that game would start. Move the folder AC6VRMOD beside that folder \"Game\".";
        } catch(Exception) { return ""; }
    }
    // Whether data can be taken from this game: it is there, it is the one that the MOD knows, and the result can be kept.
    public bool Readable()
    {
        try { return Place()=="" && Writable()=="" && Version()==""; } catch(Exception) { return false; }
    }
    // Only at the moment of a start.
    public static Func<string> Vr=OpenXr.Active;          // others in the test
    // Nothing for a headset is on this PC: no OpenXR, no SteamVR, no Virtual Desktop. Where that cannot be told, there is.
    public static Func<bool> NoHeadset=delegate { return Vr()=="" && !Streams() && !SteamVr(); };       // another in the test
    static bool SteamVr()
    {
        try { using(var key=Registry.CurrentUser.OpenSubKey(@"Software\Valve\Steam\Apps\250820")) return key!=null && Convert.ToInt32(key.GetValue("Installed",0))!=0; }
        catch(Exception) { return true; }
    }
    // Virtual Desktop can bring its own OpenXR when a headset connects. The MOD waits for that.
    static bool Streams()
    {
        var all=Process.GetProcessesByName("VirtualDesktop.Streamer");
        foreach(var p in all) p.Dispose();
        return all.Length>0;
    }
    public static string Now(bool ja,bool vr)
    {
        if(vr && Vr()=="" && !Streams()) return OpenXr.Missing(ja);
        var steam=Process.GetProcessesByName("steam");
        foreach(var p in steam) p.Dispose();
        return steam.Length>0?"":ja?"Steam が動作していない。Steam を起動し、ログインしてから起動する。":"Steam is not running. Start it and log in first.";
    }
    // What Windows says, and what to look at when it was not allowed.
    public static string Words(Exception e,bool ja)
    {
        var windows=e as Win32Exception;
        int code=windows!=null?windows.NativeErrorCode:(e.HResult>>16&0xFFFF)==0x8007?e.HResult&0xFFFF:0;
        string hint=code==5?ja?"フォルダへの書き込みの許可と、ウイルス対策ソフトを確認する。":"Check that the folder can be written to, and your antivirus.":
            code==32 || code==33?ja?"Steam の更新や、ウイルス対策ソフトの検査が終わるのを待ち、もう一度起動する。":"Wait until Steam has finished its update, or your antivirus its scan, then start again.":
            code==225 || code==226?ja?"ウイルス対策ソフトが MOD の部品を止めた。隔離の記録を確認し、配布された AC6VR.exe をゲームのフォルダで開いて入れ直す。":"Your antivirus blocked a part of the mod. Check its quarantine, then copy the mod from its own download again.":"";
        return hint==""?e.Message:e.Message+" "+hint;
    }

    // For the test of the window: nothing it says is longer.
    public static string Longest(bool ja)
    {
        var f=new Faults(".",".",".",ja);
        string v=f.Both("1.10.0.0"), other=f.Strange(string.Join(", ",Strangers),true), old=f.Old("MSVCP140_ATOMIC_WAIT.dll"), first=f.Place();
        foreach(string s in new[]{other,old,first}) if(s.Length>v.Length) v=s;
        return v;
    }

    // Every cause, one after the other, in a folder that is made for it.
    public static void Test()
    {
        Action<bool,string> need=delegate(bool ok,string what) { if(!ok) throw new Exception("Faults: "+what); };
        string dir=Path.Combine(Path.GetTempPath(),"ac6vr-fault-"+Guid.NewGuid().ToString("N")), root=Path.Combine(dir,"AC6VRMOD"), game=Path.Combine(dir,"Game"), config=Path.Combine(dir,"GraphicsConfig.xml");
        var one=new[]{new Faults(root,game,config,true),new Faults(root,game,config,false)};
        // Both languages say it, with this name in it.
        Action<string,string> says=delegate(string name,string what) {
            string j=one[0].First(), e=one[1].First();
            need(j!="" && e!="" && j!=e && j.Contains(name) && e.Contains(name),what+": "+j+" / "+e);
            foreach(char c in e) need(c<0x3000,"Japanese in the English text: "+e);
        };
        Action<string> fine=delegate(string what) { need(one[0].First()=="" && one[1].First()=="",what+": "+one[1].First()); };
        try {
            Directory.CreateDirectory(Path.Combine(root,"offline","me3","bin"));
            Directory.CreateDirectory(Path.Combine(root,"offline","addons"));
            says("AC6VR.exe","no game beside it");
            // Beside the right place: in a folder of its own beside the game, and in the game's folder.
            foreach(string place in new[]{"AC6VRMOD-42","Game"}) {
                string inner=Path.Combine(dir,place,"AC6VRMOD"), real=Path.Combine(dir,"Game","armoredcore6.exe");
                Directory.CreateDirectory(inner);Directory.CreateDirectory(Path.GetDirectoryName(real));
                File.WriteAllText(real,"x");
                foreach(bool j in new[]{true,false}) {
                    string said=new Faults(inner,Path.Combine(dir,place,"Game"),config,j).Place();
                    need(said.Contains("AC6VR.exe") && said.Contains(place) && said!=new Faults(".",".",".",j).Place(),"beside the right place: "+said);
                }
                Directory.Delete(Path.Combine(dir,place),true);
                if(Directory.Exists(Path.Combine(dir,"Game"))) Directory.Delete(Path.Combine(dir,"Game"),true);
            }
            Directory.CreateDirectory(game);
            File.WriteAllText(Path.Combine(game,SteamSwitch.Name),"");
            says("armoredcore6.exe","Steam is updating the game");need(!one[1].First().Contains("Unpack"),"an update is no wrong place");
            File.Delete(Path.Combine(game,SteamSwitch.Name));
            // The game that Steam knows, and another one. Its folder can have two names.
            string steam=Path.Combine(dir,"Steam"), library=Path.Combine(dir,"Lib \u00e9"), apps=Path.Combine(library,"steamapps"), theirs=Path.Combine(apps,"common","AC 6","Game"), mine=Path.Combine(dir,"copy","Game");
            Directory.CreateDirectory(Path.Combine(steam,"config"));Directory.CreateDirectory(theirs);Directory.CreateDirectory(mine);
            File.WriteAllText(Path.Combine(mine,"armoredcore6.exe"),"x");
            need(Elsewhere(mine,true,steam)=="","Steam cannot be read");
            File.WriteAllText(Path.Combine(steam,"config","libraryfolders.vdf"),"\"libraryfolders\"\n{\n\t\"0\"\n\t{\n\t\t\"path\"\t\t\""+steam.Replace("\\","\\\\")+"\"\n\t}\n\t\"1\"\n\t{\n\t\t\"path\"\t\t\""+library.Replace("\\","\\\\")+"\"\n\t}\n}\n");
            need(Elsewhere(mine,true,steam)=="","Steam does not have the game");
            File.WriteAllText(Path.Combine(apps,"appmanifest_1888160.acf"),"\"AppState\"\n{\n\t\"appid\"\t\t\"1888160\"\n\t\"installdir\"\t\t\"AC 6\"\n}\n");
            need(Elsewhere(mine,true,steam)=="","Steam has the record alone");
            File.WriteAllText(Path.Combine(theirs,"armoredcore6.exe"),"x");
            need(Elsewhere(mine,true,steam).Contains(theirs) && Elsewhere(mine,false,steam).Contains(theirs),"Steam starts the other one: "+Elsewhere(mine,false,steam));
            need(Elsewhere(theirs,true,steam)=="" && Elsewhere(theirs.ToUpperInvariant()+"\\..\\GAME",true,steam)=="","beside the game of Steam");
            string exe=Path.Combine(game,"armoredcore6.exe"), run=Path.Combine(root,"offline"), ini=Path.Combine(run,"ReShade.ini"), profile=Path.Combine(run,"offline.me3");
            File.WriteAllText(exe,"game");
            foreach(var f in one) { f.digest=Launcher.Digest(exe);f.system=dir; }
            foreach(string name in Parts) { says(name.Substring(name.LastIndexOf('/')+1),"a missing file");File.WriteAllText(Path.Combine(run,name),"x"); }
            Directory.CreateDirectory(Path.Combine(run,"addons","write-test.tmp"));
            says("addons","a folder that cannot be written to");
            Directory.Delete(Path.Combine(run,"addons","write-test.tmp"));
            says("offline.me3","another profile");
            File.WriteAllText(profile,Profile+"\r\n");
            says("ReShade.ini","another ReShade.ini");
            File.WriteAllText(ini,"[ADDON]\r\nAddonPath=.\\addons\r\n");
            says("GraphicsConfig.xml".Substring(0,0),"no graphics options yet");
            need(one[1].First().Contains("title screen"),"the first start");
            File.WriteAllText(config,"<config></config>",Encoding.Unicode);
            says("Antialiasing","graphics options of another kind");
            File.WriteAllText(config,"<config><Antialiasing>HIGH</Antialiasing><MotionBlur>LOW</MotionBlur><ScreenMode>WINDOW</ScreenMode><Resolution-WindowScreenWidth>1920</Resolution-WindowScreenWidth><Resolution-WindowScreenHeight>1080</Resolution-WindowScreenHeight></config>",Encoding.Unicode);
            fine("nothing wrong");
            File.SetAttributes(config,FileAttributes.ReadOnly);
            says("GraphicsConfig.xml","graphics options that cannot be changed");
            File.SetAttributes(config,FileAttributes.Normal);
            File.WriteAllText(profile,Profile.Replace("start_online = false","start_online = true"));
            says("offline.me3","a profile that goes online");
            File.WriteAllText(profile,Profile);
            // On at first: the loaders of other mods can stay. Off, they are refused, and the reason tells of it. What draws never can, and what was chosen has to be there.
            string kept=Path.Combine(root,"AC6VR.mods.ini");
            foreach(string how in new[]{"","0","1"}) foreach(string name in Strangers) {
                bool loader=OtherMods.Loader(game,name), on=how!="0";
                if(how=="") need(!File.Exists(kept),"nothing kept at first"); else need(OtherMods.Keep(root,on,""),"kept");
                File.WriteAllText(Path.Combine(game,name),"");
                if(on && loader) fine("a loader beside this mod: "+name); else says(name,"another mod, "+how);
                need(one[1].First().Contains("Other mods")==(loader && !on) && one[0].First().Contains("ほかの MOD」を")==(loader && !on),"the way to use both: "+one[0].First());
                File.Delete(Path.Combine(game,name));
            }
            OtherMods.Keep(root,true,Path.Combine(dir,"my mods.me3"));
            says("my mods.me3","the other mods are gone");need(!one[1].First().Contains(dir),"by its name alone");
            OtherMods.Keep(root,false,Path.Combine(dir,"my mods.me3"));
            fine("switched off again");File.Delete(kept);
            // The runtime: this PC's own files stand for a new one and, by their name alone, for an old one.
            string boot=Path.Combine(run,"AC6VRBoot.dll"), runtime=Path.Combine(dir,"MSVCP140.dll");
            File.WriteAllText(boot,"..MSVCP140.dll\0_Mtx_lock\0");
            says("MSVCP140.dll","no runtime");
            File.WriteAllText(runtime,"");                             // no version: 0.0
            says("MSVCP140.dll 0.0","an old runtime");
            File.WriteAllText(boot,"..MSVCP140.dll\0_Mtx_lock\0_Mtx_init_in_situ\0");
            fine("an old runtime is enough for a MOD that sets its mutexes up");
            File.WriteAllText(boot,"no runtime needed");
            File.Delete(runtime);
            fine("the runtime is inside the MOD");
            File.WriteAllText(exe,"another game");
            says("1.9.0.0","another version");
            using(File.Open(config+".ac6vr-original",FileMode.Create)) {}
            File.Delete(config);
            foreach(var f in one) f.digest=Launcher.Digest(exe);
            fine("an interrupted session is put back at the start");
            File.WriteAllText(boot,"");
            says("AC6VRBoot.dll","an empty file");
            // One part of another version, as after an update that stopped halfway.
            string part=Path.Combine(run,"me3","bin","me3.exe"), list=Path.Combine(root,"contents.json");
            File.WriteAllText(Path.Combine(run,"AC6VRBoot.dll"),"boot");
            File.WriteAllText(part,"this version");
            File.WriteAllText(list,"{\"files\":[{\"path\":\"offline/me3/bin/me3.exe\",\"sha256\":\""+Launcher.Digest(part).ToLowerInvariant()+"\"},{\"path\":\"offline/ReShade.ini\",\"sha256\":\"0\"}]}");
            need(!one[1].First().Contains("me3.exe"),"the parts of this version: "+one[1].First());
            File.WriteAllText(part,"that version");
            says("offline\\me3\\bin\\me3.exe","a part of another version");
            File.Delete(list);
            need(Words(new Win32Exception(225),false).Contains("virus") && Words(new UnauthorizedAccessException("x"),true).StartsWith("x フォルダ",StringComparison.Ordinal) && Words(new IOException("full"),false)=="full" &&
                 Words(new Exception("plain"),true)=="plain","what Windows says");
            using(new FileStream(exe,FileMode.Open,FileAccess.Read,FileShare.None)) foreach(bool ja in new[]{true,false}) {
                string held="";
                try { Launcher.Digest(exe); } catch(IOException e) { held=Words(e,ja); }
                need(held.Contains(ja?"検査が終わるのを待ち":"antivirus its scan"),"a file in use: "+held);
            }
        } finally { if(Directory.Exists(dir)) Directory.Delete(dir,true); }
    }
}

// The program between the MOD and the headset, as Windows has it registered: SteamVR, Virtual Desktop and so on.
static class OpenXr
{
    static readonly string[,] Names={{"steamxr","SteamVR"},{"steamvr","SteamVR"},{"virtualdesktop","Virtual Desktop"},{"oculus","Meta Quest Link"},{"mixedreality","Windows Mixed Reality"},
        {"vive","VIVE"},{"pimax","Pimax"},{"varjo","Varjo"}};
    // "": none is set, or the one that is set has been removed.
    public static string Active()
    {
        string v=Environment.GetEnvironmentVariable("XR_RUNTIME_JSON");
        if(string.IsNullOrEmpty(v)) foreach(var hive in new[]{RegistryHive.LocalMachine,RegistryHive.CurrentUser}) {
            try { using(var root=RegistryKey.OpenBaseKey(hive,RegistryView.Registry64)) using(var key=root.OpenSubKey(@"SOFTWARE\Khronos\OpenXR\1")) v=key==null?null:key.GetValue("ActiveRuntime") as string; }
            catch(Exception) { return "?"; }             // cannot tell: not a reason to refuse a start
            if(!string.IsNullOrEmpty(v)) break;
        }
        return string.IsNullOrEmpty(v) || !File.Exists(v)?"":v;
    }
    public static string Name(string path)
    {
        string low=path.ToLowerInvariant();
        for(int i=0;i<Names.GetLength(0);++i) if(low.Contains(Names[i,0])) return Names[i,1];
        try { return Path.GetFileNameWithoutExtension(path); } catch(ArgumentException) { return path; }
    }
    public static string Missing(bool ja)
    {
        return ja?"VR のソフト（OpenXR のランタイム）が設定されていない。SteamVR など、HMD のソフトを入れ、その設定で OpenXR の既定にする。":
            "No VR software is set as this PC's OpenXR runtime. Install your headset's software, SteamVR for example, and make it the OpenXR default in its settings.";
    }
}

// The game runs with the MOD and something does not come up: what it is, and what to do. The MOD itself tells only how far it
// is (Status, Session.cs). The cause stands in its log, so this works with every version of it.
sealed class Trouble
{
    public const int Late=90, Slow=60, Alone=15;        // s: the MOD says nothing; one eye only; no headset, to a player who sees no window of ours
    public Func<string> Runtime=OpenXr.Active;           // others in the test
    public bool Flat;                                    // the cockpit on the desktop, no headset
    public bool Plain;                                   // the game's own camera: on the desktop its picture stays as the game made it
    public Func<bool> Server=delegate {
        var all=Process.GetProcessesByName("vrserver");
        foreach(var p in all) p.Dispose();
        return all.Length>0;
    };
    public const int Busy=300, Long=20;                  // s: the MOD is there and still gets ready; a word about the wait
    public bool Here;                                    // the MOD has spoken in this game (Status.Read). It does so in the first picture and stays at 0 until everything is made
    readonly string log;
    int stage=int.MinValue, since, code;
    long at;
    string call="";
    bool began, shown, otherGpu, foreign, noCabin, hdr;
    public bool Removed;                                 // the graphics driver stopped
    readonly DateTime born=DateTime.UtcNow;
    public Trouble(string file) { log=file; }
    // Once a second while the game runs. Stage 0: nothing from the MOD yet, and its log is still the one of the last time.
    public void Step(int now,int pairs)
    {
        since=now==stage?since+1:0;
        stage=now;
        shown|=pairs>0;
        began|=stage!=0;
        if(stage!=0) Read();
    }
    // The game is gone: the last lines. If the MOD never began, the log is still that of the time before.
    public void End()
    {
        try { if(began || File.GetLastWriteTimeUtc(log)>born) Read(); } catch(IOException) {} catch(UnauthorizedAccessException) {}
    }
    // What the log says since the last time.
    public void Read()
    {
        try {
            using(var f=new FileStream(log,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete)) {
                if(f.Length<at) at=0;
                f.Position=at;
                var part=new byte[(int)Math.Min(f.Length-at,1<<20)];
                int n=f.Read(part,0,part.Length), end=n==0?0:Array.LastIndexOf(part,(byte)'\n',n-1)+1;
                at+=end==0 && n==1<<20?n:end;            // whole lines only
                foreach(string line in Encoding.UTF8.GetString(part,0,end).Split('\n')) Take(line);
            }
        } catch(IOException) {} catch(UnauthorizedAccessException) {}
    }
    void Take(string line)
    {
        var m=Regex.Match(line,@"(?:OpenXR|Headset connection:) (xr\w+)\S* result=(-\d+)");
        if(m.Success) { call=m.Groups[1].Value;code=int.Parse(m.Groups[2].Value); }
        if(line.Contains("Headset connection: back")) call="";
        otherGpu|=line.Contains("using different GPUs");
        foreign|=line.Contains("native device match: queue=0");
        noCabin|=line.Contains("Cockpit resources unavailable");
        if(line.Contains("Picture: colour space")) hdr=line.Contains(", HDR");      // src/addon.cpp
        Removed|=line.Contains("DEVICE REMOVED");
    }
    public static string Gpu(bool ja) { return ja?"GPU のドライバーが停止した。ドライバーを更新し、オーバークロックを元に戻す。":"The graphics driver stopped. Update it, and undo any overclocking."; }
    // Behind "waiting for the mod": why nothing is to be seen.
    public string Wait(bool ja)
    {
        return stage!=0 || since<Long?"":ja?"\n最初の起動と更新の後は、1～2 分かかる事がある。その間、"+(Flat?"ゲームの窓は黒い。":"窓は黒く、HMD にも出ない。"):
            "\nThe first start, and the first after an update, can take a minute or two. Until then the game's window is black"+(Flat?".":", and nothing shows in the headset.");
    }
    // "": nothing is wrong. alone: for a message over the game, which has to be worth it.
    public string Words(bool ja,bool alone)
    {
        Func<string,string,string> L=(j,e)=>ja?j:e;
        string report=L("続く場合は「問題を報告」。"," If it stays so, use \"Report a problem\".");
        if(alone && (shown || stage==5 && since<Alone || stage==4)) return "";
        switch(stage) {
        case 0: return Here?since<Busy?"":L("MOD の準備が 5 分たっても終わらない。ゲームを終了し、もう一度起動する。","The mod has not finished getting ready in 5 minutes. Close the game, then start it again.")+report:
            since<Late?"":L("MOD が始まらない。ゲームを終了し、ウイルス対策ソフトの隔離を確認する。","The mod did not start. Close the game, and check whether your antivirus quarantined a file. ")+Package.Again(ja)+report;
        case -1: return foreign?L("ほかの MOD かツールが、ゲームの描画に割り込んでいる。それを切り、ゲームを起動し直す。","Another mod or tool interferes with the game's rendering. Turn it off, then start the game again."):
            L("カメラか描画の準備に失敗した。ゲームを起動し直す。","The camera or the rendering could not be set up. Start the game again.")+report;
        case 3: return since<Slow?"":(Flat?L("コクピットの映像を作れない。ゲームを起動し直す。","The picture of the cockpit could not be made. Start the game again."):L("両眼の映像を作れない。ゲームを起動し直す。","The picture for both eyes could not be made. Start the game again."))+report;
        case 4: return noCabin?L("コクピットを読み込めない。ほかの重いアプリを閉じて、ゲームを起動し直す。","The cockpit could not be loaded. Close other heavy programs, then start the game again. ")+Package.Again(ja):
            hdr && Flat?Plain?"":L("ゲームの HDR が入になっている。コクピットの色が正しく出ない。ゲームのグラフィック設定で HDR を切る。","HDR is on in the game, so the colours of the cockpit are wrong. Turn HDR off in the game's graphics settings."):
            hdr?L("ゲームの HDR が入になっている。HMD の色が正しく出ない。ゲームのグラフィック設定で HDR を切る。","HDR is on in the game, so the colours in the headset are wrong. Turn HDR off in the game's graphics settings."):"";
        case -2: case 5: break;
        default: return "";
        }
        string path=Runtime(), name=path=="" || path=="?"?"?":OpenXr.Name(path);
        bool steam=name=="SteamVR";
        if(stage==-2) return Flat?L("画面の準備に失敗した。ほかの重いアプリを閉じ、ゲームを起動し直す。","The cockpit's picture could not be set up. Close other heavy programs, then start the game again.")+report:otherGpu?L("AC6 と HMD が、別の GPU につながっている。Windows の「グラフィックの設定」で armoredcore6.exe を「高パフォーマンス」にし、HMD も同じ GPU につなぐ。その後、ゲームを起動し直す。",
                "AC6 and the headset are on different graphics cards. In the graphics settings of Windows, set armoredcore6.exe to High performance, and plug the headset into the same card. Then start the game again."):
            shown || steam?L("HMD につなげない。SteamVR などの HMD のソフトを再起動し、ゲームを起動し直す。","The headset cannot be connected. Start its software again, SteamVR for example, then the game.")+report:
            L("この OpenXR（"+name+"）では、HMD に映像を出せない。HMD のソフトの設定で SteamVR に切り替え、ゲームを起動し直す。","This OpenXR runtime ("+name+") cannot show the mod's picture. Switch to SteamVR in your headset's software, then start the game again.")+report;
        string back=shown?L("自動で戻る。","comes back by itself."):L("自動で VR になる。","starts by itself.");
        if(steam && !Server()) return L("SteamVR が動作していない。SteamVR を起動すると、"+back,"SteamVR is not running. Start it, and VR "+back);
        if(path=="") return OpenXr.Missing(ja);
        if(code!=-35 && code!=-34 && (call.StartsWith("xrCreate") || call.StartsWith("xrEnumerate")))
            return L("HMD への接続に失敗した（"+call+" "+code+"、OpenXR："+name+"）。ほかの重いアプリを閉じ、HMD のソフトを再起動する。","Connecting to the headset failed ("+call+" "+code+", OpenXR: "+name+"). Close other heavy programs, and start the headset's software again.")+report;
        return shown?L("HMD との接続が切れた。つながると、"+back+(steam?"":"戻らない時は、ゲーム画面で F8 を 2 回押す。"),"The connection to the headset was lost. Once it is there again, VR "+back+(steam?"":" If it does not, press F8 twice in the game.")):
            L("HMD が見つからない（OpenXR："+name+"）。HMD の電源と接続を確認する。つながると、"+back+"別の HMD 用の OpenXR なら、使う HMD のソフトの設定で切り替える。",
              "No headset was found (OpenXR: "+name+"). Check its power and connection. Once it is there, VR "+back+" If that OpenXR belongs to another headset, switch it in the software of yours.");
    }
    public static void Test()
    {
        Action<bool,string> need=delegate(bool ok,string what) { if(!ok) throw new Exception("Trouble: "+what); };
        string file=Path.GetTempFileName();
        string runtime=@"C:\SteamVR\steamxr_win64.json";
        bool server=true;
        try {
            Func<string,Trouble> with=delegate(string text) {
                File.WriteAllText(file,text);
                return new Trouble(file){Runtime=delegate { return runtime; },Server=delegate { return server; }};
            };
            Action<Trouble,int,int,int> run=delegate(Trouble t,int stage,int pairs,int seconds) { for(int i=0;i<=seconds;++i) t.Step(stage,pairs); };
            Action<Trouble,string,string,string> says=delegate(Trouble t,string j,string e,string what) { need(j==""?t.Words(true,false)==""&&t.Words(false,false)=="":t.Words(true,false).Contains(j) && t.Words(false,false).Contains(e),what+": "+t.Words(false,false)); };
            var a=with("1 | ERROR | OpenXR xrGetSystem result=-35\r\n");
            run(a,0,0,Late-1);says(a,"","","the MOD is about to start");
            run(a,0,0,0);says(a,"MOD が始まらない","did not start","the MOD never started");need(a.Words(false,true)!="","told over the game");
            var w=with("");run(w,0,0,Long-1);need(w.Wait(true)=="","a usual start");
            run(w,0,0,0);need(w.Wait(true).Contains("HMD にも") && w.Wait(false).Contains("headset"),"a long start");w.Flat=true;need(!w.Wait(true).Contains("HMD") && !w.Wait(false).Contains("headset"),"a long start on the desktop");
            w.Here=true;run(w,0,0,Late);says(w,"","","the MOD is there and still busy");run(w,0,0,Busy);says(w,"5 分たっても","5 minutes","the MOD never gets ready");
            run(w,1,0,0);says(w,"","","ready after all");need(w.Wait(true)=="","no word about a wait that is over");
            int self=Process.GetCurrentProcess().Id;
            using(System.IO.MemoryMappedFiles.MemoryMappedFile.CreateNew(Status.Name(self),32)) need(Status.Here(self),"the MOD has spoken");
            need(!Status.Here(self) && !Status.Here(0),"the MOD has not spoken");
            // As the MOD does it: -2 and, in the same picture, 5.
            run(a,5,0,1);says(a,"HMD が見つからない（OpenXR：SteamVR）","No headset was found (OpenXR: SteamVR)","no headset");need(a.Words(true,true)=="","a moment without a headset is no message");
            run(a,5,0,Alone);need(a.Words(true,true).Contains("自動で VR になる"),"no headset, started by Steam");
            server=false;says(a,"SteamVR が動作していない","SteamVR is not running","SteamVR was not started");server=true;
            runtime=@"C:\Virtual Desktop Streamer\OpenXR\virtualdesktop-openxr.json";says(a,"OpenXR：Virtual Desktop","OpenXR: Virtual Desktop","another runtime");
            run(a,1,0,300);says(a,"","","the headset came");
            run(a,4,9,3);says(a,"","","stereo");
            File.AppendAllText(file,"2 | ERROR | OpenXR xrWaitFrame result=-17\r\n");
            run(a,5,9,40);says(a,"接続が切れた","was lost","lost in play");need(a.Words(true,false).Contains("F8") && a.Words(true,true)=="","no message over the game in play");
            runtime="";says(a,"設定されていない","No VR software","no runtime");
            runtime=@"C:\SteamVR\steamxr_win64.json";need(!a.Words(true,false).Contains("F8"),"SteamVR comes back alone");
            File.AppendAllText(file,"3 | INFO  | Headset connection: xrCreateSession result=-2\r\n4 | INFO  | Headset connection: xrCreate");
            run(a,5,9,1);says(a,"xrCreateSession -2","xrCreateSession -2","a failing connection");
            File.AppendAllText(file,"Instance result=-51\r\n");
            run(a,5,9,1);says(a,"xrCreateInstance -51","xrCreateInstance -51","a line that came in two parts");
            File.WriteAllText(file,"1 | INFO  | x\r\n");
            run(a,5,9,1);need(a.at==15,"a new log is read from its start");
            var gone=with("1 | ERROR | DEVICE REMOVED\r\n");
            run(gone,0,0,5);gone.End();need(!gone.Removed,"the log of the time before");
            run(gone,2,0,1);gone.End();need(gone.Removed,"the driver stopped");
            gone=with("x\r\n");File.AppendAllText(file,"2 | ERROR | DEVICE REMOVED\r\n");File.SetLastWriteTimeUtc(file,DateTime.UtcNow.AddSeconds(1));
            gone.End();need(gone.Removed,"the driver stopped before the MOD said how far it is");
            foreach(string gpu in new[]{"1 | ERROR | AC6 and headset are using different GPUs\r\n",""}) {
                var b=with(gpu);
                run(b,-2,0,0);says(b,gpu!=""?"別の GPU":"再起動",gpu!=""?"different graphics cards":"cannot be connected","cannot be used");need(b.Words(true,true)!="","told over the game: "+gpu);
            }
            runtime=@"D:\x\other_runtime.json";
            var d=with("");d.Flat=true;run(d,-2,0,0);says(d,"画面の準備","The cockpit's picture","the desktop");need(!d.Words(false,false).Contains("eadset"),"no headset on the desktop");
            var c=with("");run(c,-2,0,0);says(c,"（other_runtime）","(other_runtime)","a runtime without the MOD's picture");
            c=with("1 | INFO  | native device match: queue=0 buffer=0\r\n");run(c,-1,0,0);says(c,"ほかの MOD かツール","Another mod or tool","another tool");
            c=with("1 | INFO  | native device match: queue=1 buffer=0\r\n");run(c,-1,0,0);says(c,"カメラか描画","camera or the rendering","the hooks");
            c=with("");run(c,3,0,Slow-1);says(c,"","","the second eye takes a moment");run(c,3,0,1);says(c,"両眼の映像を作れない","both eyes could not","one eye only");
            c=with("1 | WARN  | Cockpit resources unavailable, continuing with world only\r\n");run(c,4,5,0);says(c,"コクピットを読み込めない","cockpit could not","no cockpit");
            c=with("1 | INFO  | Picture: colour space 3, HDR\r\n");run(c,4,5,0);says(c,"HDR を切る","Turn HDR off","a picture in HDR");need(c.Words(false,true)=="","no message over the game for it");
            c.Flat=true;says(c,"コクピットの色","colours of the cockpit","HDR on the monitor");need(!c.Words(false,false).Contains("eadset") && c.Words(false,true)=="","HDR on the monitor: no headset there");
            c.Plain=true;says(c,"","","HDR on the monitor, the game's own camera");c.Flat=false;says(c,"HMD の色","in the headset","HDR in the headset, the game's own camera");c.Plain=false;c.Flat=true;
            c=with("1 | INFO  | Picture: colour space 3, HDR\r\n2 | INFO  | Picture: colour space 1\r\n");run(c,4,5,0);says(c,"","","HDR switched off again");
            need(!c.Removed,"driver");File.AppendAllText(file,"2 | ERROR | [replay] DEVICE REMOVED: 0x887A0006\r\n");run(c,4,5,0);need(c.Removed,"the driver stopped");
            File.Delete(file);c=new Trouble(file);run(c,-1,0,0);need(c.Words(true,false)!="","without a log");
        } finally { File.Delete(file); }
    }
}
