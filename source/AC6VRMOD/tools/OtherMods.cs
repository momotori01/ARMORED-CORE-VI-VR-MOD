using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;

// The player's other mods, started together with this one (docs/other_mods.md). On at first. Somebody who has none gets the profile as it is.
// One thing is used: a profile of me3, the settings of ModEngine 2, or a folder with the changed files. While the player has chosen none, it is
// the one that is found, and of several none. What it names is only read. The session gets a profile of its own (offline-mods.me3): ours, and
// after it their folders and DLLs. Their save and online settings are not taken.
sealed class OtherMods
{
    public const string Said="offline/addons/other-mods.log";
    const string Choice="AC6VR.mods.ini", Written="offline-mods.me3", Engine="config_armoredcore6.toml";
    // What a folder with changed files has at its top: the folders of the game's archives.
    static readonly string[] Inside={"regulation.bin","action","asset","chr","cutscene","event","expression","facegen","font","map","material","menu","movie","msg","other","param","parts","rumble","script","sd","sfx","shader","sound"};
    // In the folder "Game", these load other DLLs. The rest of Faults.Strangers draws, as this mod does, and two of that do not go together.
    static readonly string[] Loaders={"dinput8.dll","version.dll","winmm.dll"};
    static readonly string[] Drawing={"AC6VRBoot.dll","ReShade64.dll","ReShade32.dll","dxgi.dll","d3d12.dll"};
    public enum Why { None, Gone, Broken, OtherGame, Nothing, Draws, Twice }

    sealed class Item { public string Id, Name, Path;public Dictionary<string,object> More=new Dictionary<string,object>(); }
    readonly List<Item> folders=new List<Item>(), dlls=new List<Item>();
    readonly List<KeyValuePair<string,Why>> left=new List<KeyValuePair<string,Why>>();         // named there, and not used
    string kind="";                                    // me3, ModEngine 2, folder; "" while nothing is chosen
    string[] beside={};                                // the loaders in the folder "Game"
    public string From="";
    public Why Problem;                                // none of it can be used
    string detail="";
    bool chosen, named;                                // by the player, not found here; it says itself that it is for AC6
    int several;                                       // found, and none of them chosen
    public bool Some { get { return folders.Count+dlls.Count>0; } }
    // Something is in it: a new profile comes with an empty folder.
    bool Filled { get { return dlls.Count>0 || folders.Exists(f=>Directory.EnumerateDirectories(f.Path).Any() || File.Exists(Path.Combine(f.Path,"regulation.bin"))); } }

    // ---- what was chosen: AC6VR.mods.ini
    // null: off. "": on, and nothing chosen. A test run names its own below build/, or "1" for what is found, and never takes the player's by itself.
    static string Wanted(string root)
    {
        string asked=Environment.GetEnvironmentVariable("AC6VR_OTHER_MODS");
        if(!string.IsNullOrEmpty(asked)) {
            if(asked=="0" || asked=="1") return asked=="0"?null:"";
            string file=Path.GetFullPath(Path.Combine(root,asked)), below=Path.GetFullPath(Path.Combine(root,"build"))+"\\";
            return file.StartsWith(below,StringComparison.OrdinalIgnoreCase)?file:null;
        }
        if(Environment.GetEnvironmentVariable("AC6VR_TEST_SAVE")=="1") return null;
        string from;
        return Kept(root,out from)?from:null;
    }
    public static bool On(string root) { return Wanted(root)!=null; }
    // On, unless it was switched off. What was chosen is still there then, for when it is switched on again.
    public static bool Kept(string root,out string from)
    {
        string path=Path.Combine(root,Choice);
        string[] lines={};
        Disk.Patient(delegate { if(File.Exists(path) && new FileInfo(path).Length<8192) lines=File.ReadAllLines(path); });
        bool on=true;
        from="";
        foreach(string line in lines) {
            if(line.StartsWith("MODS=",StringComparison.Ordinal)) on=line!="MODS=0";
            if(line.StartsWith("FROM=",StringComparison.Ordinal)) from=line.Substring(5).Trim();
        }
        return on;
    }
    public static bool Keep(string root,bool on,string from)
    {
        return Disk.Patient(delegate { File.WriteAllText(Path.Combine(root,Choice),"MODS="+(on?1:0)+"\r\nFROM="+from+"\r\n",new UTF8Encoding(false)); });
    }

    // ---- what is in the folder "Game"
    // Another mod's file there that can stay while this is on.
    public static bool Loader(string game,string name) { return Array.IndexOf(Loaders,name)>=0 && !Draws(Path.Combine(game,name)); }
    static Func<string,string> product=path=>FileVersionInfo.GetVersionInfo(path).ProductName;       // another in the test
    static bool Draws(string path)       // also ReShade by another name
    {
        if(Array.Exists(Drawing,n=>n.Equals(Path.GetFileName(path),StringComparison.OrdinalIgnoreCase))) return true;
        try { return (product(path)??"").IndexOf("ReShade",StringComparison.OrdinalIgnoreCase)>=0; }
        catch(IOException) { return false; }
    }

    // ---- reading it
    // null while it is off.
    public static OtherMods Of(string root,string game)
    {
        string from=Wanted(root);
        if(from==null) return null;
        var m=from==""?There(root,game):Read(from);
        m.chosen=from!="";
        m.beside=Array.FindAll(Loaders,n=>File.Exists(Path.Combine(game,n)) && Loader(game,n));
        return m;
    }
    // Nothing chosen: the one that is there. Nobody asked for it, so whatever is wrong with it is no reason to stop: it is left alone.
    static OtherMods There(string root,string game)
    {
        try {
            var there=Find(root,game);
            var m=there.Count==1?Read(there[0][0]):new OtherMods{several=there.Count};
            if(m.Problem==Why.None) return m;
        } catch(Exception) {}
        return new OtherMods();
    }
    public static OtherMods Read(string from)
    {
        var m=new OtherMods{From=from};
        try {
            from=m.From=Real(from);
            if(Directory.Exists(from)) {
                m.kind="folder";
                if(!Loose(from)) m.Problem=Why.Nothing;
                else m.folders.Add(new Item{Id="mod",Name=Path.GetFileName(from.TrimEnd('\\','/')),Path=from});
                return m;
            }
            if(!File.Exists(from)) { m.Problem=Why.Gone;return m; }
            if(new FileInfo(from).Length>1<<20) { m.Problem=Why.Broken;return m; }
            var all=Toml.Read(File.ReadAllText(from,new UTF8Encoding(false,true)));
            string folder=Path.GetDirectoryName(Path.GetFullPath(from));
            if(all.ContainsKey("profileVersion")) m.Me3(all,folder); else m.Engine2(all,folder,Path.GetFileName(from));
            if(m.Problem==Why.None && !m.Some) m.Problem=Why.Nothing;
        }
        catch(InvalidDataException e) { m.Problem=Why.Broken;m.detail=e.Message; }
        catch(DecoderFallbackException) { m.Problem=Why.Broken;m.detail="UTF-8"; }
        catch(IOException) { m.Problem=Why.Broken; }
        catch(UnauthorizedAccessException) { m.Problem=Why.Broken; }
        catch(ArgumentException) { m.Problem=Why.Gone; }
        catch(NotSupportedException) { m.Problem=Why.Gone; }
        return m;
    }
    static bool Loose(string folder) { return Array.Exists(Inside,n=>Directory.Exists(Path.Combine(folder,n)) || n.EndsWith(".bin",StringComparison.Ordinal) && File.Exists(Path.Combine(folder,n))); }
    // A chosen folder can be the one around it all: with the settings in it, or with the changed files one step down in "mod", as ModEngine 2 has them.
    static string Real(string from)
    {
        if(!Directory.Exists(from) || Loose(from)) return from;
        string engine=Path.Combine(from,Engine), mod=Path.Combine(from,"mod");
        if(File.Exists(engine)) return engine;
        var profiles=Directory.GetFiles(from,"*.me3").Where(p=>Read(p).Problem==Why.None).ToArray();
        return profiles.Length==1?profiles[0]:Directory.Exists(mod) && Loose(mod)?mod:from;
    }
    static T Get<T>(Dictionary<string,object> table,string key) where T:class { object v;return table.TryGetValue(key,out v)?v as T:null; }
    static bool Off(Dictionary<string,object> table) { object v;return table.TryGetValue("enabled",out v) && v is bool && !(bool)v; }
    static IEnumerable<Dictionary<string,object>> Tables(Dictionary<string,object> table,params string[] names)
    {
        return names.SelectMany(n=>Get<List<object>>(table,n)??new List<object>()).OfType<Dictionary<string,object>>();
    }
    void Me3(Dictionary<string,object> all,string folder)
    {
        kind="me3";
        var games=Tables(all,"supports").Select(t=>Regex.Replace(Get<string>(t,"game")??"","[^A-Za-z0-9]","").ToLowerInvariant()).ToArray();
        named=Array.Exists(games,g=>g=="armoredcore6" || g=="ac6");
        if(games.Length>0 && !named) { Problem=Why.OtherGame;return; }
        foreach(var t in Tables(all,"package","packages")) if(!Off(t)) {
            string path=Get<string>(t,"path")??Get<string>(t,"source")??"", id=Get<string>(t,"id");
            Folder(id??path,id,path,folder,t);
        }
        foreach(var t in Tables(all,"native","natives")) if(!Off(t)) Dll(Get<string>(t,"path")??"",folder,t);
    }
    void Engine2(Dictionary<string,object> all,string folder,string name)
    {
        kind="ModEngine 2";
        if(name.StartsWith("config_",StringComparison.OrdinalIgnoreCase) && !name.Equals(Engine,StringComparison.OrdinalIgnoreCase)) { Problem=Why.OtherGame;return; }
        var none=new Dictionary<string,object>();
        var loader=Get<Dictionary<string,object>>(Get<Dictionary<string,object>>(all,"extension")??none,"mod_loader")??all;
        // There the first one wins where two change the same file, in me3 the last.
        if(!Off(loader)) foreach(var t in Tables(loader,"mods").Reverse()) if(!Off(t)) Folder("mod"+(folders.Count+left.Count+1),Get<string>(t,"name"),Get<string>(t,"path")??"",folder,none);
        foreach(string path in (Get<List<object>>(Get<Dictionary<string,object>>(all,"modengine")??all,"external_dlls")??new List<object>()).OfType<string>()) Dll(path,folder,none);
    }
    static string Full(string path,string folder)
    {
        try { return path.Trim()==""?"":Path.GetFullPath(Path.Combine(folder,path)); }
        catch(ArgumentException) { return ""; } catch(NotSupportedException) { return ""; } catch(PathTooLongException) { return ""; }
    }
    static string Leaf(string path) { return path.TrimEnd('\\','/').Split('\\','/').Last(); }
    void Folder(string id,string name,string path,string folder,Dictionary<string,object> t)
    {
        string full=Full(path,folder);
        name=Leaf(string.IsNullOrEmpty(name)?path:name);       // never a path: it goes into the bug report
        if(full=="" || !Directory.Exists(full)) { left.Add(new KeyValuePair<string,Why>(name,Why.Gone));return; }
        Add(folders,new Item{Id=id,Name=name,Path=full},t,StringComparison.Ordinal);
    }
    void Dll(string path,string folder,Dictionary<string,object> t)
    {
        string full=Full(path,folder), name=Leaf(path);
        if(full=="" || !File.Exists(full)) { left.Add(new KeyValuePair<string,Why>(name,Why.Gone));return; }
        if(Draws(full)) { left.Add(new KeyValuePair<string,Why>(name,Why.Draws));return; }
        Add(dlls,new Item{Id=name,Name=name,Path=full},t,StringComparison.OrdinalIgnoreCase);
    }
    // me3 knows folders by their id and DLLs by the name of the file, and of two with the same it takes the later one in the place of the first.
    void Add(List<Item> to,Item one,Dictionary<string,object> t,StringComparison same)
    {
        foreach(string key in new[]{"load_early","initializer","finalizer"}) if(t.ContainsKey(key)) one.More[key]=t[key];
        // An order can name something that is not there or switched off: me3 would not start at all.
        foreach(string key in new[]{"load_before","load_after"}) {
            var order=Tables(t,key).Where(d=>Get<string>(d,"id")!=null).Select(d=>(object)new Dictionary<string,object>{{"id",d["id"]},{"optional",true}}).ToList();
            if(order.Count>0) one.More[key]=order;
        }
        int at=to.FindIndex(o=>o.Id.Equals(one.Id,same));
        if(at<0) { to.Add(one);return; }
        if(!to[at].Path.Equals(one.Path,StringComparison.OrdinalIgnoreCase)) left.Add(new KeyValuePair<string,Why>(to[at].Name,Why.Twice));
        to[at]=one;
    }

    // ---- the session
    string Text()
    {
        var text=new StringBuilder();
        foreach(var list in new[]{folders,dlls}) foreach(var one in list) {
            text.Append(list==folders?"\n\n[[packages]]\nid = "+Toml.Text(one.Id)+"\n":"\n\n[[natives]]\n").Append("path = ").Append(Toml.Text(one.Path));
            if(list==dlls) text.Append("\noptional = true");          // one that does not load is no reason to stop
            foreach(var more in one.More) text.Append('\n').Append(more.Key).Append(" = ").Append(Toml.Text(more.Value));
        }
        return text.Append('\n').ToString();
    }
    // The profile for this session: `chosen` as it is while this is off. It throws where Faults said so before.
    public static string Profile(string root,string game,string chosen)
    {
        string written=Path.Combine(root,"offline",Written);
        var m=Of(root,game);
        if(m!=null && m.Problem!=Why.None) throw new InvalidDataException(m.Trouble(false));
        if(m==null || !m.Some) { Disk.Patient(delegate { File.Delete(written); });return chosen; }
        File.WriteAllText(written,File.ReadAllText(chosen).Replace("\r","").Trim()+m.Text(),new UTF8Encoding(false));
        return written;
    }
    // For the bug report, after the logs of the start before were put aside: how many and their names, never where they are.
    public static void Note(string root,string game)
    {
        string path=Path.Combine(root,Said.Replace('/','\\'));
        var m=Of(root,game);
        bool any=m!=null && (m.chosen || m.Some || m.several>0 || m.beside.Length>0);
        Disk.Patient(delegate { if(any) File.WriteAllText(path,m.Report(),Encoding.UTF8);else File.Delete(path); });
    }
    string Report()
    {
        var all=folders.Concat(dlls).Select(o=>o.Name).Concat(beside.Select(n=>"Game\\"+n)).ToArray();
        return all.Length+(kind==""?"":" ("+kind+(chosen?"":", found")+")")+(several>0?" ("+several+" found, none chosen)":"")+(all.Length==0?"":": "+string.Join(", ",all))+(left.Count==0?"":"; not used: "+string.Join(", ",left.Select(l=>l.Key+" ("+l.Value+")")))+"\r\n";
    }
    public static string Report(string path)
    {
        try { return File.Exists(path) && new FileInfo(path).Length<1<<16?"Mods     "+File.ReadAllText(path).Split('\n')[0].Trim()+"\r\n":""; }
        catch(IOException) { return ""; } catch(UnauthorizedAccessException) { return ""; }
    }
    // The log of me3 says where everything is. In a session with other mods, those folders are nobody else's business.
    public static string Hidden(string log)
    {
        const string part=@"[^\\/""\r\n<>|:*?]+[\\/]+";
        return log.Contains(Written.Substring(0,Written.Length-4))?Regex.Replace(log,@"(?:[A-Za-z]:[\\/]+|(?<![\\/\w>.:])[\\/]{2,}(?!\.))(?:"+part+")+",@"<folder>\"):log;
    }

    // ---- what the window says
    // Where mods usually are: the profiles of me3, the game's folders and one step below them. The file or folder, and what it is.
    public static string Profiles=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"garyttierney","me3","config","profiles");      // another in the test
    public static List<string[]> Find(string root,string game)
    {
        string profiles=Profiles;
        string beside=Path.GetDirectoryName(Path.GetFullPath(game)), own=Path.GetFullPath(root).TrimEnd('\\');
        var places=new List<string>();
        foreach(string top in new[]{profiles,game,beside}) try {
            if(!Directory.Exists(top)) continue;
            places.Add(top);
            places.AddRange(Directory.GetDirectories(top).Where(d=>!Path.GetFullPath(d).Equals(own,StringComparison.OrdinalIgnoreCase)));
        } catch(IOException) {} catch(UnauthorizedAccessException) {}
        var found=new List<string[]>();
        foreach(string place in places.Distinct(StringComparer.OrdinalIgnoreCase)) try {
            var here=Directory.GetFiles(place,"*.me3").Concat(Directory.GetFiles(place,Engine)).ToList();
            if(here.Count==0 && Path.GetFileName(place).Equals("mod",StringComparison.OrdinalIgnoreCase)) here.Add(place);
            foreach(string one in here) if(found.Count<12) {
                var m=Read(one);
                // All of a player's games have their profiles in one place: there it has to say that it is for this one.
                if(m.Problem==Why.None && m.Filled && (m.named || !place.StartsWith(profiles,StringComparison.OrdinalIgnoreCase))) found.Add(new[]{one,m.kind});
            }
        } catch(IOException) {} catch(UnauthorizedAccessException) {}
        // The files of ModEngine 2 belong to its settings: one entry for the two.
        found.RemoveAll(f=>f[1]=="folder" && found.Exists(o=>o[1]=="ModEngine 2" && Path.GetDirectoryName(o[0]).Equals(Path.GetDirectoryName(f[0]),StringComparison.OrdinalIgnoreCase)));
        return found;
    }
    // The file with the folder that it is in: many have the same name.
    public static string Short(string path)
    {
        var parts=path.TrimEnd('\\','/').Split('\\','/');
        return string.Join("\\",parts.Skip(parts.Length-2));
    }
    static string Say(Why why,bool ja)
    {
        return why==Why.Gone?ja?"見つからない":"not found":why==Why.Broken?ja?"設定を読めない":"cannot be read":why==Why.OtherGame?ja?"AC6 用ではない":"not for AC6":
            why==Why.Draws?ja?"描画の MOD":"draws, too":why==Why.Twice?ja?"同じ名前":"same name":ja?"使える MOD が無い":"no mod in it that can be used";
    }
    // Why the game does not start with them, and what to do.
    public string Trouble(bool ja)
    {
        if(Problem==Why.None) return "";
        string what=Leaf(From)+(ja?"（":" (")+Say(Problem,ja)+(detail==""?"":(ja?"：":": ")+detail)+(ja?"）":")");
        return ja?"「ほかの MOD」を使用できない："+what+"。AC6VR.exe の「そのほか」で選び直すか、オフにする。":
            "\"Other mods\" cannot be used: "+what+". Choose again under \"More\" in AC6VR.exe, or turn it off.";
    }
    public string Words(bool ja,out bool warn)
    {
        warn=Problem!=Why.None || left.Count>0;
        string games=beside.Length==0?"":string.Join(ja?"、":", ",beside.Select(n=>"Game\\"+n));
        if(Problem!=Why.None) return Short(From)+(ja?"：":": ")+Say(Problem,ja)+(detail==""?"":" ("+detail+")")+(ja?"。":".");
        if(several>0) {
            warn=true;
            return (ja?several+" 個見つかった。使う物を「MOD を選ぶ」で選ぶ。":several+" found. Press \"Choose mods\" to say which one to use.")+(games==""?"":"\n"+(ja?"使用：":"In use: ")+games);
        }
        if(From=="") return games==""?ja?"ほかの MOD は見つからない。":"No other mods were found.":(ja?"使用：":"In use: ")+games;
        string text=Short(From)+(kind=="folder"?"":(ja?"（":" (")+kind+(ja?"）":")"))+"\n"+
            (ja?"差し替えのフォルダ "+folders.Count+"、DLL "+dlls.Count:"Folders with changed files: "+folders.Count+", DLLs: "+dlls.Count)+(games==""?"":(ja?"、":", ")+games);
        // The first few by name: the window has room for a line or two.
        if(left.Count>0) text+="\n"+(ja?"使わない物：":"Not used: ")+string.Join(ja?"、":", ",left.Take(3).Select(l=>l.Key+(ja?"（":" (")+Say(l.Value,ja)+(ja?"）":")")))+
            (left.Count>3?ja?"、ほか "+(left.Count-3):", and "+(left.Count-3)+" more":"");
        return text;
    }

    // ---- the own test, in folders that are made for it
    public static void Test()
    {
        Toml.Test();
        Action<bool,string> need=delegate(bool ok,string what) { if(!ok) throw new Exception("Other mods: "+what); };
        string dir=Path.Combine(Path.GetTempPath(),"ac6vr-mods-"+Guid.NewGuid().ToString("N")), root=Path.Combine(dir,"AC6VRMOD"), game=Path.Combine(dir,"Game"), run=Path.Combine(root,"offline");
        string own=Path.Combine(run,"offline.me3"), written=Path.Combine(run,Written), mods=Path.Combine(dir,"ほかの MOD's  #1"), log=Path.Combine(root,Said.Replace('/','\\'));
        var real=product;
        string shared=Profiles;
        string was=Environment.GetEnvironmentVariable("AC6VR_OTHER_MODS"), copy=Environment.GetEnvironmentVariable("AC6VR_TEST_SAVE");
        const string ours="profileVersion = \"v1\"\nsavefile = \"AC60000.ac6vr\"\nstart_online = false\n\n[[natives]]\npath = 'AC6VRBoot.dll'\n\n[[natives]]\npath = 'ReShade64.dll'";
        Func<string,string> at=n=>mods+"\\"+n;
        Action<string,string> write=delegate(string n,string text) { Directory.CreateDirectory(Path.GetDirectoryName(at(n)));File.WriteAllText(at(n),text,new UTF8Encoding(false)); };
        // The profile that me3 gets: read again as me3 does. Ours is the beginning of it, letter by letter.
        Func<Dictionary<string,object>> given=delegate {
            string session=Profile(root,game,own), text=File.ReadAllText(session);
            need(session==written && text.StartsWith(ours+"\n\n[["),"the profile of the session");
            var all=Toml.Read(text);
            need(Get<string>(all,"savefile")=="AC60000.ac6vr" && all["start_online"].Equals(false) && all.Count==5-(all.ContainsKey("packages")?0:1),"the save and online stay ours");
            return all;
        };
        Func<Dictionary<string,object>,string,string> list=(all,name)=>string.Join("|",Tables(all,name).Select(t=>Get<string>(t,"path").Replace(mods+"\\","")));
        Action<string> choose=delegate(string from) { need(Keep(root,true,from),"kept"); };
        try {
            Environment.SetEnvironmentVariable("AC6VR_OTHER_MODS",null);
            Environment.SetEnvironmentVariable("AC6VR_TEST_SAVE",null);
            Profiles=Path.Combine(dir,"no profiles");
            Directory.CreateDirectory(Path.Combine(run,"addons"));Directory.CreateDirectory(game);Directory.CreateDirectory(mods);
            File.WriteAllText(own,ours+"\r\n");
            write("One\\regulation.bin","r");write("Two\\parts\\a.partsbnd.dcx","p");write("a.dll","a");write("sub\\A.dll","a");write("b.dll","b");write("ReShade64.dll","x");write("dxgi.dll","x");
            // Without a file it is on. Where there is nothing, the profile is the very same one, and nothing is left beside it or written down.
            string from;
            byte[] before=File.ReadAllBytes(own);
            Action<string> same=delegate(string what) {
                need(On(root) && Of(root,game).Problem==Why.None && !Of(root,game).Some && Profile(root,game,own)==own && File.ReadAllBytes(own).SequenceEqual(before) && Directory.GetFiles(run).Length==1 && !File.Exists(Path.Combine(root,Choice)),what);
            };
            need(Kept(root,out from) && from=="" && Find(root,game).Count==0,"on at first");
            same("nothing there");Note(root,game);need(!File.Exists(log),"nothing there: nothing written down");
            // One that is damaged, for another game, empty or without its files is left alone, and so is the start.
            string alone=Path.Combine(dir,"Mods"), first=Path.Combine(alone,"first.me3");
            Directory.CreateDirectory(Path.Combine(alone,"files"));
            const string simple="profileVersion = \"v1\"\n[[packages]]\npath = 'files'\n";
            foreach(string text in new[]{"profileVersion = \"v1\"\n[[packages]\n","profileVersion = \"v1\"\n","profileVersion = \"v1\"\n[[supports]]\ngame = \"eldenring\"\n[[packages]]\npath = 'files'\n","profileVersion = \"v1\"\n[[packages]]\npath = 'gone'\n",simple}) {
                File.WriteAllText(first,text);same("one that cannot be used: "+text);Note(root,game);need(!File.Exists(log),"nothing written down of it");
            }
            // One that can be used is used, also from Steam: nobody had to open the window for it.
            Directory.CreateDirectory(Path.Combine(alone,"files","parts"));
            var auto=given();need(Get<string>(Tables(auto,"packages").Single(),"path")==Path.Combine(alone,"files") && !File.Exists(Path.Combine(root,Choice)) && File.ReadAllBytes(own).SequenceEqual(before),"the only one there is");
            Note(root,game);need(File.ReadAllText(log).StartsWith("1 (me3, found): files"),"the note of the only one: "+File.ReadAllText(log));
            bool some;need(Of(root,game).Words(true,out some).Contains("first.me3") && !some,"it says what is used");
            // Beside a damaged one it is still the only one. With a second good one, neither.
            File.WriteAllText(Path.Combine(alone,"damaged.me3"),"[[");need(Of(root,game).Some,"one beside a damaged one");
            File.WriteAllText(Path.Combine(alone,"damaged.me3"),simple);
            need(!Of(root,game).Some && Of(root,game).several==2 && Profile(root,game,own)==own && !File.Exists(written),"two: neither");
            Note(root,game);need(File.ReadAllText(log).StartsWith("0 (2 found, none chosen)"),"the note of two: "+File.ReadAllText(log));
            // The loaders in the folder "Game" need no choice.
            File.Delete(Path.Combine(alone,"damaged.me3"));File.Delete(first);
            File.WriteAllText(Path.Combine(game,"dinput8.dll"),"");same("a loader alone");need(Of(root,game).beside.Single()=="dinput8.dll","a loader at first");
            Note(root,game);need(File.ReadAllText(log).StartsWith("1: Game\\dinput8.dll"),"the note of a loader");
            File.Delete(Path.Combine(game,"dinput8.dll"));File.Delete(log);
            // Switched off before: it stays off, whatever is there.
            File.WriteAllText(first,simple);need(Of(root,game).Some,"there again");
            need(Keep(root,false,"") && !On(root) && Of(root,game)==null && Profile(root,game,own)==own && !File.Exists(written),"switched off before");
            // What the player has chosen and is gone does stop the start, also with another one there.
            choose(Path.Combine(alone,"other.me3"));need(Of(root,game).Problem==Why.Gone,"chosen, and gone");
            // Among the profiles of all games, only one that names this game.
            string profiles=Profiles=Path.Combine(dir,"profiles");Directory.CreateDirectory(profiles);File.WriteAllText(Path.Combine(profiles,"p.me3"),simple.Replace("files","../Mods/files"));File.Delete(first);
            need(Find(root,game).Count==0,"a profile for nobody knows which game");
            File.WriteAllText(Path.Combine(profiles,"p.me3"),simple.Replace("files","../Mods/files")+"[[supports]]\ngame = \"ac6\"\n");need(Find(root,game).Count==1,"a profile for this game");
            Directory.Delete(profiles,true);Directory.Delete(alone,true);File.Delete(Path.Combine(root,Choice));
            // me3: its own order, ids and extras stay. What is off, missing or draws as well does not come.
            write("me3 profile.me3","profileVersion = \"v1\"\nsavefile = \"mine.sl2\"\nstart_online = true\ndisable_arxan = true\n[[supports]]\ngame = \"armoredcore6\"\n[[package]]\nid = \"One\"\npath = 'One'\n"+
                "[[packages]]\npath = \"Two\"\nload_after = [{ id = \"gone\", optional = false }]\n[[package]]\nid = \"off\"\npath = 'One'\nenabled = false\n[[package]]\nid = \"lost\"\nsource = 'Lost'\n"+
                "[[natives]]\npath = 'a.dll'\ninitializer = { function = \"go\" }\nload_early = true\n[[natives]]\npath = \"b.dll\"\noptional = false\n[natives.initializer.delay]\nms = 1_000 # a second\n"+
                "[[natives]]\npath = 'ReShade64.dll'\n[[native]]\npath = 'dxgi.dll'\n[[natives]]\npath = 'no.dll'\n[[natives]]\npath = 'b.dll'\nenabled = false\n");
            choose(at("me3 profile.me3"));
            var now=given();
            need(list(now,"packages")=="One|Two" && list(now,"natives")=="AC6VRBoot.dll|ReShade64.dll|a.dll|b.dll","me3: "+list(now,"packages")+" "+list(now,"natives"));
            var native=Tables(now,"natives").ToArray();
            need(native[2]["load_early"].Equals(true) && Get<string>(Get<Dictionary<string,object>>(native[2],"initializer"),"function")=="go" && native[3]["optional"].Equals(true) &&
                 Get<Toml.Word>(Get<Dictionary<string,object>>(Get<Dictionary<string,object>>(native[3],"initializer"),"delay"),"ms").Text=="1_000","me3: how a DLL is begun");
            var package=Tables(now,"packages").ToArray();
            need(Get<string>(package[0],"id")=="One" && Get<string>(package[1],"id")=="Two" && Tables(package[1],"load_after").Single()["optional"].Equals(true),"me3: the order can name what is not there");
            var seen=Of(root,game);
            need(string.Join("|",seen.left.Select(l=>l.Key+" "+l.Value))=="lost Gone|dxgi.dll Draws|ReShade64.dll Draws|no.dll Gone","me3: not used: "+string.Join("|",seen.left.Select(l=>l.Key+" "+l.Value)));
            Note(root,game);
            string said=File.ReadAllText(log);
            need(said.StartsWith("4 (me3): One, Two, a.dll, b.dll; not used: lost") && !said.Contains(dir) && Report(log).StartsWith("Mods     4 (me3)") && Report(log+"x")=="","the note: "+said);
            // The same DLL twice is once. Another one with its name takes its place, as in me3.
            write("twice.me3","profileVersion = \"v1\"\n[[natives]]\npath = 'a.dll'\n[[natives]]\npath = 'b.dll'\n[[natives]]\npath = '.\\a.dll'\n");
            choose(at("twice.me3"));now=given();need(list(now,"natives").EndsWith("|a.dll|b.dll") && Of(root,game).left.Count==0,"the same DLL twice: "+list(now,"natives"));
            File.AppendAllText(at("twice.me3"),"[[natives]]\npath = 'sub\\A.dll'\n");
            now=given();need(list(now,"natives").EndsWith("|sub\\A.dll|b.dll") && Of(root,game).left.Single().Value==Why.Twice,"two DLLs of one name: "+list(now,"natives"));
            // ModEngine 2: the first one wins there, so it comes last.
            write(Engine,"# as it comes\n[modengine]\ndebug = false\nexternal_dlls = [\n    \"a.dll\", 'sub\\..\\b.dll', # two\n]\n\n[extension.mod_loader]\nenabled = true\nloose_params = false\nmods = [\n    { enabled = true, name = \"default\", path = \"One\" },\n"+
                "    { enabled = true, name = \"default\", path = "+Toml.Text(at("Two"))+" },\n    { enabled = false, name = \"x\", path = \"One\" },\n    { name = \"lost\", path = \"mod\" },\n]\n[extension.scylla_hide]\nenabled = false\n");
            choose(at(Engine));now=given();
            need(list(now,"packages")=="Two|One" && list(now,"natives").EndsWith("|a.dll|b.dll") && Tables(now,"packages").Select(t=>Get<string>(t,"id")).Distinct().Count()==2,"ModEngine 2: "+list(now,"packages")+" "+list(now,"natives"));
            write("config_eldenring.toml",File.ReadAllText(at(Engine)));need(Read(at("config_eldenring.toml")).Problem==Why.OtherGame,"settings for another game");
            write("short\\"+Engine,"mods = [ { path = \"..\\\\One\" } ]");need(Read(at("short\\"+Engine)).folders.Count==1,"without its tables");
            // A folder with the files, also from the folder around it.
            choose(at("One"));now=given();need(list(now,"packages")=="One" && list(now,"natives")=="AC6VRBoot.dll|ReShade64.dll","a folder");
            write("around\\mod\\msg\\jpnjp\\x.msgbnd.dcx","m");need(Read(at("around")).folders.Single().Path==at("around\\mod"),"the folder around it");
            write("only\\p.me3","profileVersion = \"v1\"\n[[natives]]\npath = '../a.dll'\n");need(Read(at("only")).From==at("only\\p.me3") && Read(at("only")).dlls.Count==1,"the folder with a profile in it");
            need(Read(at("only\\..\\sub")).Problem==Why.Nothing,"no folder of a mod");
            // What cannot be used stops the start, and both languages say why.
            write("bad.me3","profileVersion = \"v1\"\n[[natives]\npath = 'a.dll'\n");write("empty.me3","profileVersion = \"v1\"\n");write("ring.me3","profileVersion = \"v1\"\n[[supports]]\ngame = \"eldenring\"\n[[natives]]\npath = 'a.dll'\n");
            File.WriteAllBytes(at("sjis.me3"),new byte[]{0x23,0x83,0x5C,0x0A});
            foreach(var one in new[]{new{N="bad.me3",W=Why.Broken},new{N="sjis.me3",W=Why.Broken},new{N="empty.me3",W=Why.Nothing},new{N="ring.me3",W=Why.OtherGame},new{N="lost.me3",W=Why.Gone},new{N="No Folder",W=Why.Gone},new{N="a|b?.me3",W=Why.Gone}}) {
                choose(at(one.N));
                var bad=Of(root,game);
                need(bad.Problem==one.W,one.N+": "+bad.Problem);
                string j=bad.Trouble(true), e=bad.Trouble(false).Replace(Path.GetFileName(mods),"");
                need(j.Contains(one.N) && e.Contains(one.N) && e.All(c=>c<0x3000),"what it says: "+j+" / "+e);
                bool stopped=false;
                try { Profile(root,game,own); } catch(InvalidDataException) { stopped=true; }
                need(stopped,"a start with what cannot be used: "+one.N);
            }
            need(Read(at("bad.me3")).detail=="line 2","where it is broken: "+Read(at("bad.me3")).detail);
            // The loaders in the folder "Game", with nothing chosen.
            choose("");need(Of(root,game).Problem==Why.None && Profile(root,game,own)==own && !File.Exists(written),"nothing chosen: our own profile");
            foreach(string name in Faults.Strangers) File.WriteAllText(Path.Combine(game,name),"");
            need(string.Join("|",Faults.Strangers.Where(n=>Loader(game,n)))=="dinput8.dll|version.dll|winmm.dll" && Of(root,game).beside.Length==3,"what can stay in the folder Game");
            Note(root,game);need(File.ReadAllText(log).StartsWith("3 (3 found, none chosen): Game\\dinput8.dll"),"the note of them: "+File.ReadAllText(log));
            // ReShade can be put in under their names, too.
            product=path=>path.EndsWith("dinput8.dll",StringComparison.Ordinal) || path.EndsWith("b.dll",StringComparison.Ordinal)?"ReShade":null;
            need(!Loader(game,"dinput8.dll") && Loader(game,"winmm.dll") && Of(root,game).beside.Length==2,"ReShade as dinput8.dll");
            choose(at("twice.me3"));need(list(given(),"natives").EndsWith("|sub\\A.dll") && Of(root,game).left.Exists(l=>l.Key=="b.dll" && l.Value==Why.Draws),"ReShade as another DLL");
            product=real;
            // Off: as if there were none, and the choice is still there.
            need(Keep(root,false,at("One")) && !Kept(root,out from) && from==at("One") && Of(root,game)==null,"off again");
            File.WriteAllText(written,"old");Note(root,game);need(Profile(root,game,own)==own && !File.Exists(written) && !File.Exists(log),"off again leaves nothing");
            File.WriteAllText(Path.Combine(root,Choice),"MODS\nFROM\nMODS=yes\n");need(Kept(root,out from) && from=="","only MODS=0 is off");
            // A test run never takes what the player chose, and names its own only below build/.
            choose(at("One"));Environment.SetEnvironmentVariable("AC6VR_TEST_SAVE","1");need(Of(root,game)==null,"a test run");
            Environment.SetEnvironmentVariable("AC6VR_OTHER_MODS",at("One"));need(Of(root,game)==null,"a test run with a folder elsewhere");
            Directory.CreateDirectory(Path.Combine(root,"build","t","parts"));Environment.SetEnvironmentVariable("AC6VR_OTHER_MODS","build\\t");need(Of(root,game).folders.Count==1,"a test run with its own");
            Environment.SetEnvironmentVariable("AC6VR_TEST_SAVE",null);Environment.SetEnvironmentVariable("AC6VR_OTHER_MODS","0");need(Of(root,game)==null,"switched off for a run");
            Environment.SetEnvironmentVariable("AC6VR_TEST_SAVE","1");Environment.SetEnvironmentVariable("AC6VR_OTHER_MODS","1");need(Wanted(root)=="","a test run with what is found");
            Environment.SetEnvironmentVariable("AC6VR_TEST_SAVE",null);Environment.SetEnvironmentVariable("AC6VR_OTHER_MODS",null);
            // What is offered: what is there and can be used, once, and never this mod's own profiles.
            Directory.CreateDirectory(Path.Combine(game,"mod","parts"));Directory.Move(mods,Path.Combine(dir,"Engine"));mods=Path.Combine(dir,"Engine");
            File.WriteAllText(Path.Combine(dir,"near.me3"),"profileVersion = \"v1\"\n[[packages]]\npath = 'Engine/One'\n");File.WriteAllText(written,File.ReadAllText(Path.Combine(dir,"near.me3")).Replace("Engine/","../../Engine/"));
            string offered=string.Join("|",Find(root,game).Select(f=>f[0].Replace(dir+"\\","")+" "+f[1]).OrderBy(f=>f,StringComparer.Ordinal));
            need(offered=="Engine\\config_armoredcore6.toml ModEngine 2|Engine\\me3 profile.me3 me3|Engine\\twice.me3 me3|Game\\mod folder|near.me3 me3","offered: "+offered);
            // The log of me3 with its paths, as it writes them. One of a session without other mods stays as it was.
            const string line="natives: [ModFile(\"D:\\\\Taro's mods\\\\cool\\\\x.dll\")] at \"\\\\\\\\server\\\\Taro\\\\y.dll\" pipe \"\\\\\\\\.\\\\pipe\\\\XV\" <AC6>\\\\Game/z.exe D:/Taro/a b/c.txt and text";
            string hidden=Hidden("logs\\offline-mods\\1.log "+line);
            need(!hidden.Contains("Taro") && !hidden.Contains("server") && hidden.Contains("<folder>\\x.dll\")") && hidden.Contains("<folder>\\y.dll\"") && hidden.Contains("\\\\.\\\\pipe\\\\XV\" <AC6>\\\\Game/z.exe <folder>\\c.txt and text") && Hidden(line)==line,"the log of me3: "+hidden);
        } finally {
            product=real;Profiles=shared;
            Environment.SetEnvironmentVariable("AC6VR_OTHER_MODS",was);Environment.SetEnvironmentVariable("AC6VR_TEST_SAVE",copy);
            if(Directory.Exists(dir)) Directory.Delete(dir,true);
        }
    }
}

// The part of TOML that the settings of mods are written in: tables, lists of tables, inline ones and all four kinds of text. Numbers and dates
// stay as they are written (Word). What it does not understand it refuses, with the line.
sealed class Toml
{
    public sealed class Word { public string Text; }
    readonly string s;
    int at, deep;
    Toml(string text) { s=text.TrimStart('\uFEFF').Replace("\r\n","\n"); }
    public static Dictionary<string,object> Read(string text) { return new Toml(text).All(); }
    Exception Bad() { return new InvalidDataException("line "+(1+s.Substring(0,Math.Min(at,s.Length)).Count(c=>c=='\n')).ToString(CultureInfo.InvariantCulture)); }
    char Now { get { return at<s.Length?s[at]:'\0'; } }
    bool Next(string what) { if(string.CompareOrdinal(s,at,what,0,what.Length)!=0) return false;at+=what.Length;return true; }
    void Must(string what) { if(!Next(what)) throw Bad(); }
    void Blank(bool lines)
    {
        for(;;++at) {
            if(Now=='#') while(at<s.Length && s[at]!='\n') ++at;
            if(at>=s.Length || Now!=' ' && Now!='\t' && !(lines && Now=='\n')) return;
        }
    }
    void EndOfLine() { Blank(false);if(at<s.Length) Must("\n"); }
    static bool Bare(char c) { return c>='a' && c<='z' || c>='A' && c<='Z' || c>='0' && c<='9' || c=='_' || c=='-'; }
    List<string> Keys()
    {
        var keys=new List<string>();
        do {
            Blank(false);
            int from=at;
            if(Now=='"' || Now=='\'') keys.Add(Quoted());
            else { while(Bare(Now)) ++at;if(at==from) throw Bad();keys.Add(s.Substring(from,at-from)); }
            Blank(false);
        } while(Next("."));
        return keys;
    }
    // One step down: the table there, the last of a list of them, or a new one.
    Dictionary<string,object> Into(Dictionary<string,object> table,string key)
    {
        object v;
        if(!table.TryGetValue(key,out v)) table[key]=v=new Dictionary<string,object>();
        var many=v as List<object>;
        var one=(many!=null && many.Count>0?many[many.Count-1]:v) as Dictionary<string,object>;
        if(one==null) throw Bad();
        return one;
    }
    void Pair(Dictionary<string,object> table)
    {
        var keys=Keys();
        Must("=");
        Blank(false);
        object v=Value();
        for(int i=0;i<keys.Count-1;++i) table=Into(table,keys[i]);
        if(table.ContainsKey(keys[keys.Count-1])) throw Bad();
        table[keys[keys.Count-1]]=v;
    }
    Dictionary<string,object> All()
    {
        var root=new Dictionary<string,object>();
        var now=root;
        for(Blank(true);at<s.Length;Blank(true)) {
            if(Next("[")) {
                bool many=Next("[");
                var keys=Keys();
                Must(many?"]]":"]");
                now=root;
                for(int i=0;i<keys.Count-(many?1:0);++i) now=Into(now,keys[i]);
                if(many) {
                    object v;
                    string last=keys[keys.Count-1];
                    if(!now.TryGetValue(last,out v)) now[last]=v=new List<object>();
                    if(!(v is List<object>)) throw Bad();
                    ((List<object>)v).Add(now=new Dictionary<string,object>());
                }
            } else Pair(now);
            EndOfLine();
        }
        return root;
    }
    object Value()
    {
        if(Now=='"' || Now=='\'') return Quoted();
        if(++deep>32) throw Bad();
        try {
            if(Next("[")) {
                var list=new List<object>();
                for(Blank(true);!Next("]");Blank(true)) {
                    list.Add(Value());
                    Blank(true);
                    if(!Next(",") && Now!=']') throw Bad();
                }
                return list;
            }
            if(Next("{")) {
                var table=new Dictionary<string,object>();
                for(Blank(true);!Next("}");Blank(true)) {
                    Pair(table);
                    Blank(true);
                    if(!Next(",") && Now!='}') throw Bad();
                }
                return table;
            }
        } finally { --deep; }
        int from=at;
        while(Bare(Now) || Now=='.' || Now=='+' || Now==':') ++at;
        string word=s.Substring(from,at-from);
        if(word=="true" || word=="false") return word=="true";
        if(!Regex.IsMatch(word,"^[+-]?([0-9]|inf$|nan$)")) throw Bad();
        return new Word{Text=word};
    }
    string Quoted()
    {
        char mark=Now;
        bool plain=mark=='\'', many=Next(new string(mark,3));
        if(many) Next("\n"); else ++at;
        var text=new StringBuilder();
        for(;;) {
            if(at>=s.Length || !many && Now=='\n') throw Bad();
            if(many?Next(new string(mark,3)):Next(mark.ToString())) {
                while(many && Now==mark && text.Length>=0) { text.Append(mark);++at; }          // up to two of them can stand before the end
                return text.ToString();
            }
            char c=s[at++];
            if(plain || c!='\\') { text.Append(c);continue; }
            char e=Now;
            ++at;
            int simple="btnfr\"\\".IndexOf(e);
            if(simple>=0) text.Append("\b\t\n\f\r\"\\"[simple]);
            else if(e=='u' || e=='U') {
                int n=e=='u'?4:8, code;
                if(at+n>s.Length || !int.TryParse(s.Substring(at,n),NumberStyles.AllowHexSpecifier,CultureInfo.InvariantCulture,out code) || code<0 || code>0x10FFFF || code>=0xD800 && code<0xE000) throw Bad();
                text.Append(char.ConvertFromUtf32(code));
                at+=n;
            } else if(many && (e=='\n' || e==' ' || e=='\t')) while(Now=='\n' || Now==' ' || Now=='\t') ++at;
            else { --at;throw Bad(); }
        }
    }
    public static string Text(object v)
    {
        var word=v as Word;
        if(word!=null) return word.Text;
        if(v is bool) return (bool)v?"true":"false";
        var list=v as List<object>;
        if(list!=null) return "["+string.Join(", ",list.Select(Text))+"]";
        var table=v as Dictionary<string,object>;
        if(table!=null) return "{ "+string.Join(", ",table.Select(p=>(p.Key!="" && p.Key.All(Bare)?p.Key:Text(p.Key))+" = "+Text(p.Value)))+" }";
        var text=new StringBuilder("\"");
        foreach(char c in (string)v) if(c=='"' || c=='\\') text.Append('\\').Append(c);else if(c<' ' || c==127) text.Append("\\u").Append(((int)c).ToString("X4"));else text.Append(c);
        return text.Append('"').ToString();
    }
    internal static void Test()
    {
        Action<bool,string> need=delegate(bool ok,string what) { if(!ok) throw new Exception("TOML: "+what); };
        string all="\uFEFF# first\r\na.b = 'C:\\x'\r\n\"c d\" = \"\\u3042\\\\\\\"\" # tail\r\nn = [1, -2.5e3, 1979-05-27T07:32:00Z, [true,],\n # in between\n]\nt = { x = 1, y.z = 'q', w = [ { v = \"\" } ] }\n[one]\nk = '''\nl1\nl2'''\n[[one.two]]\nn = 1\n[one.two.three]\nm = \"\"\"a\\\n   b\"\"\"\n[[one.two]]\nn = 2";
        const string same="{ a = { b = \"C:\\\\x\" }, \"c d\" = \"あ\\\\\\\"\", n = [1, -2.5e3, 1979-05-27T07:32:00Z, [true]], t = { x = 1, y = { z = \"q\" }, w = [{ v = \"\" }] }, one = { k = \"l1\\u000Al2\", two = [{ n = 1, three = { m = \"ab\" } }, { n = 2 }] } }";
        string text=Text(Read(all));
        need(text==same && Text(Read("v = "+same)["v"])==same,text);
        need(Read("").Count==0 && Read(" \n#").Count==0,"nothing");
        foreach(string bad in new[]{"a","a =","= 1","a = 1 b = 2","a = \"C:\\mods\"","a = 'x","a = \"x\ny\"","[a","[[a]","a = [1 2]","a = {b = 1","a = 1\na = 2","a = 1\n[a]\nb = 1","a = what","a = \"\\uD800\"","a = "+new string('[',40),"a = [","[a]\n[[a]]"}) {
            bool refused=false;
            try { Read(bad); } catch(InvalidDataException) { refused=true; }
            need(refused,"taken: "+bad);
        }
    }
}
