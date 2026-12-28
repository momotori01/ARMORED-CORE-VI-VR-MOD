using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Web.Script.Serialization;
using Microsoft.Win32;
using Microsoft.Win32.SafeHandles;

// Steam's text files: "name" "value" and "name" { ... }.
static class SteamText
{
    // The value at a path of names below the outermost one, or null.
    public static string Value(string text,params string[] want)
    {
        var path=new List<string>();
        string key=null;
        for(int i=0;i<text.Length;++i){
            char c=text[i];
            if(c=='{'){ if(key==null) return null;path.Add(key);key=null; }
            else if(c=='}'){ if(path.Count==0) return null;path.RemoveAt(path.Count-1);key=null; }
            else if(c=='"'){
                var word=new StringBuilder();
                for(++i;i<text.Length && text[i]!='"';++i){ if(text[i]=='\\' && i+1<text.Length) ++i;word.Append(text[i]); }
                if(key==null) { key=word.ToString();continue; }
                if(i<text.Length && path.Count==want.Length && Same(key,want[want.Length-1])){
                    int n=1;
                    while(n<want.Length && Same(path[n],want[n-1])) ++n;
                    if(n==want.Length) return word.ToString();
                }
                key=null;
            }
        }
        return null;
    }
    static bool Same(string a,string b) { return a.Equals(b,StringComparison.OrdinalIgnoreCase); }
    // The folder "Game" of the game that Steam has, or "".
    public static string Game(string steam)
    {
        string text=File.ReadAllText(Path.Combine(steam,"config","libraryfolders.vdf"));
        for(int i=0;i<64;++i) {
            string library=Value(text,i.ToString(),"path");
            if(library==null) break;
            string record=Path.Combine(library,"steamapps","appmanifest_1888160.acf");
            if(!File.Exists(record)) continue;
            string folder=Value(File.ReadAllText(record),"installdir");
            if(!string.IsNullOrEmpty(folder)) return Path.GetFullPath(Path.Combine(library,"steamapps","common",folder,"Game"));
        }
        return "";
    }
    public static string Installed()
    {
        using(var key=Registry.CurrentUser.OpenSubKey(@"Software\Valve\Steam")) return key==null?"":key.GetValue("SteamPath") as string??"";
    }
}

// What a version of the MOD consists of: contents.json, the list of its files with their SHA-256 (tools/package.py). Shared by the
// program in AC6VRMOD (Launcher.cs) and the one that is given out and unpacks it (Setup.cs).
static class Package
{
    public const string Folder="AC6VRMOD", Program="AC6VR.exe", Record="contents.json";
    public const string Missions="offline/addons/AC6VR.mission.txt", Reshade="offline/ReShade.ini";      // the player and ReShade write into these two
    // How a file of the MOD comes back.
    public static string Again(bool ja)
    {
        return ja?"配布された AC6VR.exe をゲームのフォルダ（「Game」の隣）で開くと、入れ直される。":"Open the AC6VR.exe that was given out, in the game's folder beside \"Game\": it puts the file back.";
    }
    // Whether ReShade finds the MOD with this ReShade.ini.
    public static bool AddonConfigured(string ini)
    {
        if(ini.IndexOf('\0')>=0) return false;
        bool section=false, found=false;
        foreach(string raw in ini.Split('\n')){
            string line=raw.Trim();
            if(line.StartsWith("[")) section=line=="[ADDON]";
            if(!section) continue;
            int sep=line.IndexOf('=');
            if(sep<0 || line.Substring(0,sep).Trim()!="AddonPath") continue;
            string path=line.Substring(sep+1).Trim().Replace('/','\\');
            if(found || !(path==@".\addons" || path=="addons")) return false;
            found=true;
        }
        return found;
    }
    public sealed class Item { public string Name, Sum; public long Size; }

    public static Dictionary<string,object> Json(string text)
    {
        return new JavaScriptSerializer{MaxJsonLength=1<<24}.Deserialize<Dictionary<string,object>>(text);
    }
    public static string Text(Dictionary<string,object> map,string key)
    {
        object v;
        return map!=null && map.TryGetValue(key,out v) && v!=null?v.ToString():"";
    }
    public static Dictionary<string,object> Contents(string root)
    {
        string path=Path.Combine(root,Record);
        try { return File.Exists(path)?Json(File.ReadAllText(path)):null; } catch(Exception) { return null; }
    }
    // The files of a list, without a name that must not be used. None from a list that is not there or not one.
    public static List<Item> Items(Dictionary<string,object> contents)
    {
        object files;
        var found=new List<Item>();
        if(contents==null || !contents.TryGetValue("files",out files) || !(files is System.Collections.IEnumerable)) return found;
        foreach(object item in (System.Collections.IEnumerable)files) {
            var one=item as Dictionary<string,object>;
            long size;
            if(!long.TryParse(Text(one,"bytes"),out size)) size=-1;
            if(Safe(Text(one,"path"))) found.Add(new Item{Name=Text(one,"path"),Sum=Text(one,"sha256").ToLowerInvariant(),Size=size});
        }
        return found;
    }
    public static string At(string root,string name) { return Path.Combine(root,name.Replace('/','\\')); }
    public static string Installed(string root) { return Text(Contents(root),"version"); }
    // The first of these files that is not the one of this package, or "": an update that stopped halfway, or a file that was changed
    // later. A folder in which the MOD is built has no package to compare with.
    public static string Wrong(string root,params string[] names)
    {
        if(Built(root)) return "";
        foreach(var one in Items(Contents(root)))
            if(Array.IndexOf(names,one.Name)>=0) try { if(one.Sum!=Digest(At(root,one.Name))) return one.Name; } catch(IOException) {} catch(UnauthorizedAccessException) {}
        return "";
    }
    public static bool Built(string root) { return Directory.Exists(Path.Combine(root,"src")) || File.Exists(Path.Combine(root,"CMakeLists.txt")); }
    public static string Repository(string root)
    {
        string name=Text(Contents(root),"repository");
        return Regex.IsMatch(name,"^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$")?name:"";
    }
    public static string Digest(byte[] data) { using(var h=new SHA256CryptoServiceProvider()) return Hex(h.ComputeHash(data)); }
    public static string Digest(string path)
    {
        using(var f=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete,1<<16,FileOptions.SequentialScan)) using(var h=new SHA256CryptoServiceProvider()) return Hex(h.ComputeHash(f));
    }
    static string Hex(byte[] sum) { return BitConverter.ToString(sum).Replace("-","").ToLowerInvariant(); }

    // The list of the missions without its notes: AC6VR.exe writes the titles behind the numbers, only the rest is the player's choice.
    // The same sum as in tools/package.py.
    public static string MissionSum(string text)
    {
        var lines=text.TrimStart('\ufeff').Split('\n').Select(l=>string.Join(" ",(l.IndexOf('#')<0?l:l.Substring(0,l.IndexOf('#'))).Split(new[]{' ','\t','\r'},StringSplitOptions.RemoveEmptyEntries))).Where(l=>l!="");
        return Digest(Encoding.UTF8.GetBytes(string.Join("\n",lines)));
    }

    // The public tag is independent of build names such as 42x. Zero is never a release.
    // The same packed integer is sent to the garage. 0.9.09 -> 0.9.10 -> ... -> 0.10.01.
    public static int Code(string release)
    {
        var m=Regex.Match(release??"", @"\A(0|[1-9][0-9]{0,3})\.(0|[1-9][0-9]?)\.([0-9]{2})\z");
        return m.Success?(int.Parse(m.Groups[1].Value)*100+int.Parse(m.Groups[2].Value))*100+int.Parse(m.Groups[3].Value):0;
    }
    public static string Published(string root) { return Text(Contents(root),"release"); }
    public static string Label(string root)
    {
        string release=Published(root);
        return Code(release)>0?release:Installed(root);
    }
    public static bool Later(string proposed,string current)
    {
        // Pre-public installers only have an internal build. The first public one can replace them.
        return Code(proposed)>0 && Code(proposed)>Code(current);
    }
    public static bool Ahead(string root,string build,string release)
    {
        int installed=Code(Published(root)), incoming=Code(release);
        return installed>0 && incoming>0?installed>incoming:Newer(Installed(root),build);
    }

    // ---- versions: "41", "41n", "41n2"
    static int[] Parts(string version)
    {
        var m=Regex.Match(version??"","^(\\d{1,4})([a-z]?)(\\d{0,3})$");
        if(!m.Success) return null;
        return new[]{int.Parse(m.Groups[1].Value),m.Groups[2].Length==0?0:m.Groups[2].Value[0]-'a'+1,
                     m.Groups[3].Length==0?0:int.Parse(m.Groups[3].Value)};
    }
    public static bool Newer(string candidate,string installed)
    {
        int[] a=Parts(candidate), b=Parts(installed);
        if(a==null) return false;
        if(b==null) return true;
        for(int i=0;i<3;++i) if(a[i]!=b[i]) return a[i]>b[i];
        return false;
    }

    // A name that stays inside the folder and is the same file for everyone: no way up, no other drive, nothing that Windows changes
    // (a dot or a space at the end) or keeps for itself (CON, NUL, COM1).
    static readonly Regex Kept=new Regex(@"^(CON|PRN|AUX|NUL|CONIN\$|CONOUT\$|COM[0-9]|LPT[0-9])(\.|$)",RegexOptions.IgnoreCase);
    public static bool Safe(string name)
    {
        return name.Length>0 && name.Length<160 && Array.TrueForAll(name.Split('/'),p=>p.Length>0 && !p.EndsWith(".",StringComparison.Ordinal) && !p.EndsWith(" ",StringComparison.Ordinal) &&
            p.IndexOfAny(Path.GetInvalidFileNameChars())<0 && !Kept.IsMatch(p));
    }

    // ---- files and programs
    [DllImport("kernel32.dll")] static extern bool GetFileInformationByHandle(SafeFileHandle file,[Out] uint[] about);
    public static bool Same(string a,string b,bool unsure)      // also through a junction or a drive made with subst
    {
        try {
            using(var x=new FileStream(a,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete)) using(var y=new FileStream(b,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete)) {
                uint[] p=new uint[13], q=new uint[13];   // 7: the volume, 11 and 12: the file on it
                if(GetFileInformationByHandle(x.SafeFileHandle,p) && GetFileInformationByHandle(y.SafeFileHandle,q)) return p[7]==q[7] && p[11]==q[11] && p[12]==q[12];
            }
        } catch(IOException) {} catch(UnauthorizedAccessException) {}
        return unsure;
    }
    [DllImport("kernel32.dll",SetLastError=true)] static extern IntPtr OpenProcess(int access,bool inherit,int pid);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr handle);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)] static extern bool QueryFullProcessImageName(IntPtr process,int how,StringBuilder name,ref int size);
    // The programs that run from this very file. One that cannot be asked counts, but not one that has ended meanwhile (87), or is
    // ending: it can be opened, but no longer says its name.
    public static List<int> Running(string file)
    {
        var found=new List<int>();
        foreach(var p in Process.GetProcessesByName(Path.GetFileNameWithoutExtension(file))) using(p) {
            IntPtr h=OpenProcess(0x1000,false,p.Id);  // PROCESS_QUERY_LIMITED_INFORMATION
            var name=new StringBuilder(1024);
            int size=name.Capacity;
            if(h==IntPtr.Zero) { if(Marshal.GetLastWin32Error()!=87) found.Add(p.Id); }
            else if(QueryFullProcessImageName(h,0,name,ref size) && (Path.GetFullPath(name.ToString()).Equals(Path.GetFullPath(file),StringComparison.OrdinalIgnoreCase) || Same(name.ToString(),file,false))) found.Add(p.Id);
            if(h!=IntPtr.Zero) CloseHandle(h);
        }
        return found;
    }
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)] static extern bool MoveFileEx(string from,string to,int how);
    // One rename, on the disk before it returns. A virus scanner may be looking at the file for a moment.
    public static void Rename(string from,string to)
    {
        for(int i=0;;++i) {
            if(MoveFileEx(from,to,1|8)) return;
            int error=Marshal.GetLastWin32Error();
            if(i>19 || error!=5 && error!=32) throw new IOException(new Win32Exception(error).Message+"  "+Path.GetFileName(to),unchecked((int)0x80070000|error));
            System.Threading.Thread.Sleep(150);
        }
    }

    public static void Test()
    {
        Action<bool,string> need=delegate(bool ok,string what) { if(!ok) throw new Exception("Package: "+what); };
        need(Newer("41n","41m") && Newer("41n2","41n") && Newer("42","41z") && !Newer("41n","41n") && !Newer("41","41a") && !Newer("x","41") && Newer("41",""),"versions");
        foreach(string good in new[]{"AC6VR.exe","offline/addons/AC6VR.addon64","licenses/ReShade-BSD3.md","offline/.x","a/console.txt","com10.txt"}) need(Safe(good),"a name: "+good);
        foreach(string bad in new[]{"","/a","a//b","../a","a/../b","a/..","./a","a\\b","C:a","c:/a","a\0b","a.","a ","a./b","b /c","CON","con.txt","a/NUL","a/nul.tar.gz","COM1","lpt9.x","a:b","a*","a?","a|b","a\nb",new string('a',200)}) need(!Safe(bad),"a name that must not be used: "+bad);
        need(MissionSum("\ufeff# head\r\n2010 cold\r\n\r\n 2020\trunning  # 題\r\n")==MissionSum("2010   cold # one\n2020 running") && MissionSum("2010 cold")!=MissionSum("2010 running") && MissionSum("# x\n")==Digest(new byte[0]),"the player's list of missions");
        string dir=Path.Combine(Path.GetTempPath(),"ac6vr-package-"+Guid.NewGuid().ToString("N"));
        try {
            Directory.CreateDirectory(Path.Combine(dir,"offline"));
            string program=Path.Combine(dir,Program), record=Path.Combine(dir,Record);
            File.WriteAllText(program,"one");
            need(Wrong(dir,Program)=="" && Installed(dir)=="" && Repository(dir)=="" && Items(Contents(dir)).Count==0,"no list");
            foreach(string broken in new[]{"","{","[]","{\"files\":5}","{\"files\":[5,null,{}]}","\0"}) { File.WriteAllText(record,broken);need(Items(Contents(dir)).Count==0 && Wrong(dir,Program)=="","a broken list "+broken); }
            File.WriteAllText(record,"{\"version\":\"42k\",\"repository\":\"a/b\",\"files\":[{\"path\":\"../x\",\"sha256\":\"1\"},{\"path\":\"AC6VR.exe\",\"bytes\":3,\"sha256\":\""+Digest(program).ToUpperInvariant()+"\"}]}");
            need(Items(Contents(dir)).Count==1 && Items(Contents(dir))[0].Size==3 && Wrong(dir,Program)=="" && Installed(dir)=="42k" && Repository(dir)=="a/b","the program of this package");
            File.AppendAllText(program,"er");
            need(Wrong(dir,Program)==Program && Wrong(dir,"y")=="","another program");
            File.WriteAllText(Path.Combine(dir,"CMakeLists.txt"),"");
            need(Wrong(dir,Program)=="" && Built(dir),"the folder in which the MOD is built");
            need(Same(program,program.ToUpperInvariant(),false) && !Same(program,record,true) && Same(program,program+"x",true) && Running(program).Count==0,"the same file");
            string me=System.Reflection.Assembly.GetExecutingAssembly().Location;
            need(Running(me).Contains(Process.GetCurrentProcess().Id),"this program runs");
        } finally { Directory.Delete(dir,true); }
    }
}
