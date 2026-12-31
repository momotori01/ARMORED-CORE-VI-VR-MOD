using System;
using System.Collections.Generic;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Net;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Web.Script.Serialization;
using System.Windows.Forms;
using Microsoft.Win32;

// The launcher's general functions, after the Enshrouded VR MOD's program: installed version, update, bug report and
// "is everything as it was without the MOD". Nothing is ever sent; the only network access is the update check, and
// the garage and the button share the same published repository, tag and asset validation.
static class Support
{
    public sealed class Release { public string Version, Url, Sha256, Page; public long Size; }
    public static bool Japanese;   // the language of the window, for what goes wrong
    static string S(string j,string e) { return Japanese?j:e; }
    // ---- update: tag "AC6VR-<major>.<minor>.<patch>" with the asset "AC6VR.exe" of tools/package.py
    public static Release Latest(string repository)
    {
        if(repository!="momotori01/ARMORED-CORE-VI-VR-MOD") throw new InvalidDataException("Unknown release repository.");
        ServicePointManager.SecurityProtocol|=(SecurityProtocolType)3072; // TLS 1.2
        using(var web=new WebClient()){
            web.Encoding=Encoding.UTF8;
            web.Headers["User-Agent"]="AC6VR-Launcher";
            web.Headers["Accept"]="application/vnd.github+json";
            return Read(web.DownloadString("https://api.github.com/repos/"+repository+"/releases/latest"),repository);
        }
    }
    internal static Release Read(string text,string repository)
    {
        var map=Package.Json(text);
        string tag=Package.Text(map,"tag_name");
        string version=tag.StartsWith("AC6VR-",StringComparison.Ordinal)?tag.Substring(6):"";
        if(Package.Code(version)==0 || Package.Text(map,"draft")=="True" || Package.Text(map,"prerelease")=="True") throw new InvalidDataException(S("配布ページのバージョンの名前が、想定した形と違う。","Unexpected release name."));
        foreach(object item in (System.Collections.IEnumerable)map["assets"]){
            var asset=item as Dictionary<string,object>;
            if(Package.Text(asset,"name")!=Package.Program) continue;
            var sum=Regex.Match(Package.Text(asset,"digest"),"^sha256:([0-9a-fA-F]{64})$");
            string url=Package.Text(asset,"browser_download_url");
            if(!sum.Success) throw new InvalidDataException(S("配布ページに、ファイルを確かめる値（SHA-256）が無い。","GitHub gives no SHA-256 for this download."));
            if(!url.Equals("https://github.com/"+repository+"/releases/download/"+tag+"/"+Package.Program,StringComparison.Ordinal))
                throw new InvalidDataException(S("ダウンロード先が、想定した場所と違う。","Unexpected download address."));
            long size;
            if(!long.TryParse(Package.Text(asset,"size"),out size) || size<=0 || size>2147483648L) throw new InvalidDataException("Invalid asset size.");
            return new Release{Version=version,Url=url,Sha256=sum.Groups[1].Value.ToLowerInvariant(),
                               Size=size,Page="https://github.com/"+repository+"/releases"};
        }
        throw new InvalidDataException(S("配布ページに AC6VR.exe が無い。","The release has no AC6VR.exe."));
    }
    // The new AC6VR.exe takes the place of the one in the game's folder, checked. It does the rest itself (Setup.cs).
    // BaseDirectory normally ends in a separator. The public installer belongs
    // beside Game, never over the settings process inside AC6VRMOD.
    internal static string Fresh(string root)
    {
        return Path.Combine(Directory.GetParent(Path.GetFullPath(root).TrimEnd('\\','/')).FullName,Package.Program+".new");
    }
    internal static Stream OpenRelease(Release release)
    {
        var request=(HttpWebRequest)WebRequest.Create(release.Url);
        request.UserAgent="AC6VR-Launcher";
        request.Timeout=20000;
        request.ReadWriteTimeout=30000;
        return request.GetResponse().GetResponseStream();
    }
    internal static void Transfer(Stream input,Release release,string fresh,Func<int,bool> progress)
    {
        byte[] buffer=new byte[131072];
        long done=0;
        using(var file=new FileStream(fresh,FileMode.Create,FileAccess.Write,FileShare.None)) {
            for(int n;(n=input.Read(buffer,0,buffer.Length))>0;) {
                done+=n;
                if(done>release.Size) throw new InvalidDataException("Unexpected download size.");
                if(!progress((int)(done*100/release.Size))) throw new OperationCanceledException();
                file.Write(buffer,0,n);
            }
            file.Flush(true);
        }
        if(done!=release.Size || Package.Digest(fresh)!=release.Sha256)
            throw new InvalidDataException(S("ダウンロードしたファイルが壊れている。","The download is damaged."));
    }
    public static string Fetch(Release release,string root)
    {
        if(Package.Built(root)) throw new InvalidOperationException(S("ここは開発用のフォルダなので、更新しない。","This is the development folder."));
        string fresh=Fresh(root);
        try {
            using(var input=OpenRelease(release)) Transfer(input,release,fresh,delegate(int pct){return true;});
            return Take(fresh,release.Sha256);
        } finally { File.Delete(fresh); }
    }
    internal static string Take(string fresh,string sha256)
    {
        string program=fresh.Substring(0,fresh.Length-4);
        try {
            if(Package.Digest(fresh)!=sha256) throw new InvalidDataException(S("ダウンロードしたファイルが壊れている。","The download is damaged."));
            Package.Rename(fresh,program);
        } finally { File.Delete(fresh); }
        return program;
    }

    // ---- bug report: one ZIP next to the program. Names of the user, the PC and Steam accounts are taken out.
    // `players`: names of other players this session has seen (names.txt of a recording).
    public static string Clean(string text,string root,IEnumerable<string> players=null)
    {
        string user=Environment.UserName, profile=Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
        foreach(var pair in new[]{new[]{root.TrimEnd('\\'),"<AC6VRMOD>"},new[]{Path.GetDirectoryName(root.TrimEnd('\\')),"<AC6>"},
                                  new[]{profile,"<user>"},new[]{Environment.MachineName,"<PC>"},new[]{user,"<user>"}})
            if(pair[0]!=null && pair[0].Length>2)
                foreach(string form in new[]{pair[0],pair[0].Replace('\\','/'),pair[0].Replace("\\","\\\\")})
                    text=Regex.Replace(text,Regex.Escape(form),pair[1].Replace("$","$$"),RegexOptions.IgnoreCase);
        text=Regex.Replace(text,"([A-Za-z]:[\\\\/]+Users[\\\\/]+)[^\\\\/\\r\\n\"<>|]+","$1<user>",RegexOptions.IgnoreCase);
        text=Regex.Replace(text,"[A-Za-z]:[\\\\/][^\\r\\n\"<>|:*?]*?(?=[\\\\/]+steamapps(?![\\w-]))","<Steam>",RegexOptions.IgnoreCase);     // a library in a folder with a name of its own
        int number=0;
        foreach(string name in (players??new string[0]).Select(n=>n.Trim()).Where(n=>n!="").Distinct(StringComparer.OrdinalIgnoreCase).OrderByDescending(n=>n.Length)){
            // A very short name only as a word of its own: it would take pieces out of everything else.
            string find=Regex.Escape(name), as_="<player-"+(++number)+">";
            text=Regex.Replace(text,name.Length<3?"(?<!\\w)"+find+"(?!\\w)":find,as_,RegexOptions.IgnoreCase);
        }
        text=Regex.Replace(text,"\\[?U:1:\\d+\\]?|STEAM_[0-5]:[01]:\\d+","<Steam ID>");
        text=Regex.Replace(text,"(userdata[\\\\/]+)\\d+","$1<Steam ID>",RegexOptions.IgnoreCase);
        return Regex.Replace(text,"7656119\\d{10}","<Steam ID>");
    }
    // The note of a crash (src/crash_note.hpp) is numbers and names of modules. A line that is nothing else stays as it is: a user called "ace" is in many an address.
    static readonly Regex address=new Regex(@"^(?:\*|At|Thread|Before|r[a-z0-9 ]{2}|flags|\d\d)?(?: +(?:->|began at|code at|no code:?|\?|\+?[0-9a-f]+,?|[\w.-]+\.(?:dll|exe|addon64|asi)\+0x[0-9a-f]+,?))+$");
    static string Addresses(string text,Func<string,string> clean)
    {
        return string.Join("\r\n",text.Replace("\r\n","\n").Split('\n').Select(line=>address.IsMatch(line)?line:clean(line)));
    }
    // A clean run also has a crash note. Only act on the explicit clean marker.
    internal static bool CleanEnd(string root)
    {
        try {
            string path=Path.Combine(root,Session.CrashNote);
            if(!File.Exists(path)) return false;
            string log=Tail(path,1<<20);
            return log.Contains("No crash was seen in this start.") && !log.Contains("Crash    ");
        } catch(IOException) { return false; } catch(UnauthorizedAccessException) { return false; }
    }
    // One line of it for report.txt: what, and where.
    static string Noted(Session start,string first)
    {
        string path=start.PathOf(Session.CrashNote);
        try {
            if(start.Silent || !File.Exists(path)) return "";
            var lines=Tail(path,1<<20).Replace("\r\n","\n").Split('\n');
            string what=lines.FirstOrDefault(l=>l.StartsWith("Crash    ")), at=lines.FirstOrDefault(l=>l.StartsWith("At       "));
            return what==null || at==null?"":first+what.Substring(9)+" at "+at.Substring(9)+"\r\n";
        } catch(IOException) { return ""; } catch(UnauthorizedAccessException) { return ""; }
    }
    static string Tail(string path,int limit)
    {
        using(var f=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete)){
            bool cut=f.Length>limit;
            if(cut) f.Position=f.Length-limit;
            var data=new byte[(int)Math.Min(f.Length,limit)];
            int got=0;
            for(int r;got<data.Length && (r=f.Read(data,got,data.Length-got))>0;) got+=r;
            bool wide=got>=2 && (data[0]==0xFF && data[1]==0xFE || data[1]==0 && data[0]!=0);
            return (cut?"[only the end of the file]\r\n":"")+(wide?Encoding.Unicode:Encoding.UTF8).GetString(data,0,got);
        }
    }
    // The log of the MOD, whole: 40 minutes are 3 to 9 MB, a twentieth of that in the zip. Of one that is longer than anything seen so far:
    // the beginning, the end, and between them every line of co-op, which has to be laid beside the log of the other PC.
    static bool OfCoop(string line) { return line.Contains("| Co-op") || line.Contains("| Garage COOP") || line.Contains("| Lobby voice") || line.Contains("| Ally lock"); }
    // Only those lines, of another start of the same evening.
    static string CoopOnly(string path,int limit)
    {
        var all=new StringBuilder();
        using(var f=new StreamReader(new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete),Encoding.UTF8))
            for(string line;all.Length<limit && (line=f.ReadLine())!=null;) if(OfCoop(line)) all.Append(line).Append('\n');
        return all.ToString();
    }
    static string Long(string path,int limit)
    {
        var first=new StringBuilder();
        var coop=new StringBuilder();
        var last=new Queue<string>();
        int size=0, left=0;
        using(var f=new StreamReader(new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete),Encoding.UTF8))
            for(string line;(line=f.ReadLine())!=null;) {
                if(last.Count==0 && left==0 && first.Length<limit/4) { first.Append(line).Append('\n');continue; }
                last.Enqueue(line);
                size+=line.Length+1;
                while(size>limit/2) {
                    string old=last.Dequeue();
                    size-=old.Length+1;
                    ++left;
                    if(coop.Length<limit/4 && OfCoop(old)) coop.Append(old).Append('\n');
                }
            }
        if(left>0) first.Append("[left out here: "+left+" lines, but for these of co-op]\n").Append(coop).Append("[from here on everything]\n");
        foreach(string line in last) first.Append(line).Append('\n');
        return first.ToString();
    }
    // The same six letters for all who were in one lobby, and four for this PC (src: "Co-op record:"). Zeros: in none.
    static string Marks(string log)
    {
        var all=new List<string[]>();
        foreach(Match m in Regex.Matches(log,"^(\\d\\d:\\d\\d:\\d\\d)[^\\n]*\\| Co-op record: mark=([0-9A-F]{6}) me=([0-9A-F]{4})\\b",RegexOptions.Multiline)) {
            string mark=m.Groups[2].Value, me=m.Groups[3].Value, time=m.Groups[1].Value;
            if(mark=="000000") continue;
            var one=all.LastOrDefault();
            if(one!=null && one[0]==mark && one[1]==me) one[3]=time; else all.Add(new[]{mark,me,time,time});
        }
        return all.Count==0?"Co-op    not in a lobby\r\n":string.Concat(all.Select(a=>"Co-op    mark="+a[0]+" me="+a[1]+"  "+a[2]+" to "+a[3]+"\r\n"));
    }
    [StructLayout(LayoutKind.Sequential)] struct Memory { public uint Size,Load; public ulong Total,Free,PageTotal,PageFree,VirtualTotal,VirtualFree,Extended; }
    [DllImport("kernel32.dll")] static extern bool GlobalMemoryStatusEx(ref Memory memory);
    static string Machine()
    {
        var o=new StringBuilder();
        try {
            using(var k=Registry.LocalMachine.OpenSubKey(@"SOFTWARE\Microsoft\Windows NT\CurrentVersion"))
                o.AppendLine("Windows  "+k.GetValue("ProductName")+"  "+k.GetValue("CurrentBuild")+"."+k.GetValue("UBR"));
            using(var k=Registry.LocalMachine.OpenSubKey(@"HARDWARE\DESCRIPTION\System\CentralProcessor\0"))
                o.AppendLine("CPU      "+k.GetValue("ProcessorNameString")+"  "+Environment.ProcessorCount+" threads");
            using(var c=Registry.LocalMachine.OpenSubKey(@"SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}"))
                foreach(string n in c.GetSubKeyNames()) if(Regex.IsMatch(n,"^\\d{4}$"))
                    using(var k=c.OpenSubKey(n)) if(k.GetValue("DriverDesc")!=null)
                        o.AppendLine("GPU      "+k.GetValue("DriverDesc")+"  driver "+k.GetValue("DriverVersion"));
            using(var k=Registry.LocalMachine.OpenSubKey(@"SOFTWARE\Khronos\OpenXR\1"))
                if(k!=null) o.AppendLine("OpenXR   "+Path.GetFileName((k.GetValue("ActiveRuntime")??"none").ToString()));
        } catch(Exception e) { o.AppendLine("(incomplete: "+e.GetType().Name+")"); }
        var m=new Memory{Size=64};
        if(GlobalMemoryStatusEx(ref m)) o.AppendLine("Memory   "+(m.Total>>20)+" MB, free "+(m.Free>>20)+" MB");
        return o.ToString();
    }
    // One entry of the ZIP: cleaned text, or a picture of the game as it is on the disk.
    public sealed class Part
    {
        public string Name,Picture;
        public Func<string> Load;                      // read and cleaned when it is written: all starts together are too much to hold at once
        public string Text { get { return Load==null?null:Load(); } }
    }
    // The recordings of the pause menu's VR bug report (docs/pause_button.md), the newest one last.
    static List<string> Recordings(string root)
    {
        string addons=Path.Combine(root,"offline\\addons");
        return !Directory.Exists(addons)?new List<string>():Directory.GetDirectories(addons,"report-*")
            .Where(d=>Regex.IsMatch(Path.GetFileName(d),"^report-\\d{8}-\\d{6}-\\d+$")).OrderBy(d=>Path.GetFileName(d),StringComparer.Ordinal).ToList();
    }
    static string Line(string folder,string name)
    {
        string path=Path.Combine(folder,name);
        try { return File.Exists(path)?Tail(path,4096).Trim('\uFEFF','\r','\n',' '):null; } catch(IOException) { return null; }
    }
    const int RecordingsKept=3;
    static bool HasZip(string folder) { string zip=Line(folder,"zip.txt");return !string.IsNullOrEmpty(zip) && zip!="!"; }
    // Makes the zip of each recording that is complete, or, once the game is gone, of what there is of it. The game's side
    // (src/report_filing.hpp) writes status.txt and names.txt and waits for zip.txt. Returns the zips made now.
    public static List<string> Pack(string root,string game,string config,bool ended)
    {
        var made=new List<string>();
        try {
            foreach(string folder in Recordings(root)){
                string status=Line(folder,"status.txt"), done=Line(folder,"zip.txt");
                if(status==null || done!=null && (done!="!" || !ended) || !ended && !status.StartsWith("complete")) continue;
                using(var one=new System.Threading.Mutex(false,@"Local\AC6VR.Report")){
                    try { if(!one.WaitOne(0)) return made; } catch(System.Threading.AbandonedMutexException) {}
                    try {
                        string zip="!";
                        try {
                            bool ja=status.EndsWith("ja");
                            zip=Path.GetFileName(Write(root,Collect(root,game,config,
                                status.StartsWith("complete")?"VR bug report of the pause menu":"VR bug report of the pause menu: the game ended before the recording did",folder),ja,Path.GetFileName(folder).Substring(7,15)));
                            made.Add(zip);
                        } catch(Exception e) { if(!(e is IOException || e is UnauthorizedAccessException || e is InvalidDataException)) throw; }
                        File.WriteAllText(Path.Combine(folder,"zip.txt"),zip+"\n",new UTF8Encoding(false));
                        // What is in a zip is not kept twice, but for the newest ones.
                        foreach(string old in Recordings(root).Where(HasZip).Reverse().Skip(RecordingsKept)) Directory.Delete(old,true);
                    } finally { one.ReleaseMutex(); }
                }
            }
        } catch(Exception) {}  // never in the way of the game or of what comes after it
        return made;
    }
    // Where the zips go: the game's own folder, the one above the MOD's, which Steam opens with "Browse local files".
    public static string ZipFolder(string root) { return Path.GetDirectoryName(Path.GetFullPath(root).TrimEnd('\\')); }
    // The zip of the newest recording that was packed after `since`, or null.
    public static string Packed(string root,DateTime since)
    {
        try {
            string folder=Recordings(root).LastOrDefault(), name=folder==null?null:Line(folder,"zip.txt");
            return string.IsNullOrEmpty(name) || name=="!" || File.GetLastWriteTime(Path.Combine(folder,"zip.txt"))<since || !File.Exists(Path.Combine(ZipFolder(root),name))?null:name;
        } catch(Exception) { return null; }
    }
    // `recording`: the folder of one; without it the newest there is.
    // The newest log of me3 for this MOD: why the game did not even begin is only there.
    public static string Loader()
    {
        string folder=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"garyttierney","me3","data","logs");
        try {
            return new[]{"offline","offline-hd","offline-mods"}.Select(n=>Path.Combine(folder,n)).Where(Directory.Exists).SelectMany(n=>Directory.GetFiles(n,"*.log"))
                .OrderByDescending(n=>File.GetLastWriteTimeUtc(n)).FirstOrDefault();
        } catch(IOException) { return null; } catch(UnauthorizedAccessException) { return null; }
    }
    // Worker failures include arbitrary driver output, paths, exception messages and stack traces.
    // Reconstruct only known diagnostics, even when collecting a previous release's logs.
    const string textureProgress="offline/hdtex/progress.txt", textureMake="offline/hdtex/make.log", textureUse="offline/addons/hd-textures.log";
    static readonly string[] textureFiles={textureProgress,textureMake,textureUse};
    // From the two executables pinned by HdTextures.Known. Do not learn new
    // labels from the machine collecting a report, even if the files have changed.
    static readonly string[] vulkanNames={
        "vkAllocateCommandBuffers","vkAllocateDescriptorSets","vkAllocateMemory","vkBeginCommandBuffer",
        "vkCreateBuffer","vkCreateCommandPool","vkCreateComputePipelines","vkCreateDescriptorPool",
        "vkCreateDescriptorSetLayout","vkCreateDescriptorUpdateTemplateKHR","vkCreateDevice","vkCreateFence",
        "vkCreateImage","vkCreateImageView","vkCreateInstance","vkCreatePipelineLayout","vkCreateSampler",
        "vkCreateSemaphore","vkCreateShaderModule","vkEndCommandBuffer","vkEnumerateDeviceExtensionProperties",
        "vkEnumerateInstanceExtensionProperties","vkEnumerateInstanceVersion","vkEnumeratePhysicalDevices",
        "vkFlushMappedMemoryRanges","vkGetPhysicalDeviceCooperativeMatrixFlexibleDimensionsPropertiesNV",
        "vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR","vkGetPhysicalDeviceCooperativeMatrixPropertiesNV",
        "vkGetPhysicalDeviceCooperativeVectorPropertiesNV","vkInvalidateMappedMemoryRanges","vkQueueSubmit",
        "vkResetCommandBuffer","vkResetFences","vkWaitForFences"};
    static readonly string[] texconvSteps={
        "BC non-multiple-of-4 fixup","DXT5 RXGB","DXT5nm","colorkey","compress","convert",
        "converttosingleplane","copy compressed to single level","copy to single level","decompress",
        "demultiply alpha","fliprotate","inverty","keepcoverage","mipmaps","normalmap","premultiply alpha",
        "reconstructz","resize","rotate color apply","swizzle","tonemap apply","tonemap maxlum"};
    static readonly Regex vulkanError=new Regex(@"\b(?:"+string.Join("|",vulkanNames)+@") failed\b(?: -?[0-9]{1,10}(?=$|[\s,;:)]))?");
    static readonly Regex texconvError=new Regex(@"\bFAILED \[(?<step>"+string.Join("|",texconvSteps.Select(Regex.Escape))+@")\] \((?<hex>[0-9a-fA-F]{8})(?=\)|: )");
    static readonly Regex fixedError=new Regex(@"\b(?:invalid gpu device|no vulkan device|DirectCompute is not available)\b");
    static readonly Regex textureFailure=new Regex(@"^(?:error (?<fault>[A-Za-z]+) [0-9]{1,19} |GameData\+Failure: (?<fault>[A-Za-z]+) )");
    static readonly Regex textureTool=new Regex(
        @"^(?<tool>texconv\.exe|waifu2x-ncnn-vulkan\.exe)(?: (?<code>vk|0x[0-9A-Fa-f]{8}|[0-9]{1,10}|\(Win32 [0-9]{1,5}\)))?(?=$|[ ,:])(?<retry>, once more| retry failed)?");
    // Only framework exceptions and the texture worker's own declared methods.
    // No dynamic type resolution, assembly loading or symbol lookup from log text.
    static class TextureNames
    {
        internal static readonly HashSet<string> Exceptions=new HashSet<string>(
            new[]{typeof(Exception).Assembly,typeof(System.ComponentModel.Win32Exception).Assembly,typeof(Bitmap).Assembly}
            .SelectMany(a=>a.GetExportedTypes()).Where(t=>typeof(Exception).IsAssignableFrom(t)).Select(t=>t.FullName),StringComparer.Ordinal);
        internal static readonly HashSet<string> Methods=new HashSet<string>(
            new[]{typeof(HdTextures),typeof(GameData),typeof(GameData.Source)}
            .SelectMany(t=>t.GetMethods(System.Reflection.BindingFlags.DeclaredOnly|System.Reflection.BindingFlags.Public|
                                      System.Reflection.BindingFlags.NonPublic|System.Reflection.BindingFlags.Static|System.Reflection.BindingFlags.Instance))
            .Where(f=>Regex.IsMatch(f.Name,@"^[A-Za-z_][A-Za-z0-9_]*$")).Select(f=>f.DeclaringType.FullName+"."+f.Name),StringComparer.Ordinal);
    }
    internal static string TextureDetails(Exception cause)
    {
        if(cause is AggregateException) cause=cause.GetBaseException();
        string name=cause.GetType().FullName;
        var text=new StringBuilder("\nexception ");
        if(TextureNames.Exceptions.Contains(name)) text.Append(name).Append(" ");
        text.Append("HResult=0x").Append(cause.HResult.ToString("X8",CultureInfo.InvariantCulture));
        var frames=new System.Diagnostics.StackTrace(cause,false).GetFrames();
        if(frames!=null) foreach(var frame in frames){
            var method=frame.GetMethod();
            if(method==null || method.DeclaringType==null) continue;
            string at=method.DeclaringType.FullName+"."+method.Name;
            if(TextureNames.Methods.Contains(at)) text.Append("\nat ").Append(at);
        }
        return text.ToString();
    }
    static void ExceptionLine(StringBuilder output,string line)
    {
        // Current records, plus the type and named frames available in older .NET traces.
        var ex=Regex.Match(line,@"^exception (?:(?<type>System\.[A-Za-z0-9_.]+) )?HResult=(?<code>0x[0-9a-fA-F]{8})(?=$|\s)");
        if(ex.Success){
            string type=ex.Groups["type"].Value;
            if(TextureNames.Exceptions.Contains(type)) output.Append(type).Append(" ");
            output.Append("HResult=").AppendLine(ex.Groups["code"].Value);
            return;
        }
        var old=Regex.Match(line,@"(?:^| ---> )(?<type>System\.[A-Za-z0-9_.]+)(?: \((?<code>0x[0-9a-fA-F]{8})\))?:");
        if(old.Success && TextureNames.Exceptions.Contains(old.Groups["type"].Value)){
            output.Append(old.Groups["type"].Value);
            if(old.Groups["code"].Success) output.Append(" HResult=").Append(old.Groups["code"].Value);
            output.AppendLine();
        }
        var frame=Regex.Match(line,@"^\s*(?:at|場所) (?<method>[A-Za-z0-9_.+]+)(?=$|\()");
        if(frame.Success && TextureNames.Methods.Contains(frame.Groups["method"].Value)) output.Append("at ").AppendLine(frame.Groups["method"].Value);
    }
    static void ToolFailure(StringBuilder output,string tail,bool legacy)
    {
        // Old progress.txt only has the name. The old make.log also gives the reason.
        var file=Regex.Match(tail,@"^(?<name>[A-Za-z0-9_./-]+)(?: \((?<reason>missing|mismatch)\)|: (?<bad>not the known file)(?: ---> .*)?)?$");
        string name=file.Groups["name"].Value;
        if(!file.Success || !HdTextures.KnownTool(name)) return;
        string reason=file.Groups["reason"].Value;
        if(file.Groups["bad"].Success) reason="mismatch";
        else if(reason=="" && legacy) reason="missing";
        output.Append("tool ").Append(name).AppendLine(reason==""?"":" "+reason);
    }
    static string TextureLog(string relative,string text)
    {
        var result=new StringBuilder();
        bool trace=false;
        foreach(string raw in text.TrimStart('\uFEFF').Split('\n')){
            string line=raw.TrimEnd('\r');
            DateTime when;
            if(line.Length>19 && line[19]==' ' && DateTime.TryParseExact(line.Substring(0,19),"s",CultureInfo.InvariantCulture,DateTimeStyles.None,out when)){
                line=line.Substring(20);
                trace=false;
            } else when=DateTime.MinValue;
            int start=result.Length;
            TextureLine(result,relative,line,ref trace);
            if(result.Length>start && when!=DateTime.MinValue) result.Insert(start,when.ToString("s",CultureInfo.InvariantCulture)+" ");
        }
        return result.Length>0?result.ToString():"[no recognized texture diagnostics]\r\n";
    }
    static void TextureLine(StringBuilder output,string relative,string line,ref bool trace)
    {
        if(relative==textureUse){
            if(Regex.IsMatch(line,@"^(off|none made|not used: (held back in this version|graphics memory ran short last time|[0-9]{1,7} MB of graphics memory for the game, [0-9]{1,7} wanted)|used: mod, [0-9]{1,5} parts, [0-9]{1,7} MB of graphics memory for the game)$"))
                output.AppendLine(line);
            else if(line.StartsWith("not used: ",StringComparison.Ordinal)) output.AppendLine("not used");
            return;
        }
        if(relative==textureProgress){
            if(Regex.IsMatch(line,@"^(ready [0-9]{1,5}|stopped [0-9]{1,5} [0-9]{1,5} (game|asked))$")) output.AppendLine(line);
            var count=Regex.Match(line,@"^[0-9]{1,5} [0-9]{1,5} ");
            if(count.Success) output.AppendLine("progress "+count.Value.TrimEnd());
        }
        var failure=textureFailure.Match(line);
        if(failure.Success){
            string fault=failure.Groups["fault"].Value;
            trace=fault=="Other" || fault=="Write" || fault=="Read";
            if(!Enum.IsDefined(typeof(GameData.Fault),fault)) return;
            output.Append("error ").AppendLine(fault);
            string tail=line.Substring(failure.Length);
            bool legacy=line.StartsWith("GameData+",StringComparison.Ordinal);
            if(fault=="Tools") ToolFailure(output,tail,legacy);
            if(trace && legacy) ExceptionLine(output,tail);
            if(fault!="ToolStart" && fault!="Card") return;
            line=tail;
        } else if(trace){
            ExceptionLine(output,line);
            return;
        }
        var tool=textureTool.Match(line);
        if(tool.Success) output.AppendLine(tool.Value);
        if(relative!=textureMake) return;
        var lost=Regex.Match(line,@"^[0-9]{1,5} pictures left as they were:");
        if(lost.Success) output.AppendLine(lost.Value.TrimEnd(':'));
        foreach(Match vk in vulkanError.Matches(line)) output.AppendLine(vk.Value);
        foreach(Match fixedText in fixedError.Matches(line)) output.AppendLine(fixedText.Value);
        foreach(Match failed in texconvError.Matches(line))
            output.Append("FAILED [").Append(failed.Groups["step"].Value).Append("] (").Append(failed.Groups["hex"].Value).AppendLine(")");
    }
    // Everything there is, what is needed most first: report.txt, the last start with the MOD, the lines of co-op of those before, all
    // of those, and the recordings from the newest on. `recording`: only that one, with the last start.
    public static List<Part> Collect(string root,string game,string config,string note,string recording=null)
    {
        var parts=new List<Part>();
        var starts=Session.All(root);
        var last=starts[0];
        var recordings=Recordings(root);
        recordings.Reverse();
        // The names of the players met, from every recording: they are taken out of everything.
        var players=new List<string>();
        foreach(string one in recordings) try {
            string names=Path.Combine(one,"names.txt");
            if(File.Exists(names)) players.AddRange(File.ReadAllLines(names,Encoding.UTF8));
        } catch(IOException) {} catch(UnauthorizedAccessException) {}
        Action<string,Func<string>> add=(name,read)=>parts.Add(new Part{Name=name,Load=()=>Clean(read(),root,players)});
        Action<Session,string> files=(start,folder)=>{
            foreach(string name in Session.Files){
                string path=start.PathOf(name);
                bool log=name==Session.Files[0], crash=name==Session.CrashNote;
                if(!File.Exists(path) || (log || crash) && start.Silent && recording==null) continue;      // of the start before, which has it, too
                if(crash) parts.Add(new Part{Name=folder+Session.Flat(name),Load=()=>Addresses(Tail(path,1<<20),t=>Clean(t,root,players))});
                else if(log) add(folder+Session.Flat(name),()=>Long(path,32<<20)); else add(folder+Session.Flat(name),()=>Tail(path,4<<20));
            }
            string loader=start.Loader;
            if(loader!=null && File.Exists(loader)) parts.Add(new Part{Name=folder+"me3.log",Load=()=>OtherMods.Hidden(Clean(Tail(loader,1<<20),root,players))});
        };
        Func<Session,string> coop=start=>{
            string path=start.PathOf(Session.Files[0]);
            try { return start.Silent || !File.Exists(path)?"":CoopOnly(path,8<<20); } catch(IOException) { return ""; } catch(UnauthorizedAccessException) { return ""; }
        };
        var head=new StringBuilder("AC6VRMOD bug report  "+DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss")+"\r\n\r\n");
        string version=Package.Label(root);
        head.AppendLine("Version  "+(version==""?"development folder":version));
        foreach(string name in new[]{"AC6VR.exe","offline/AC6VRBoot.dll","offline/addons/AC6VR.addon64"}){
            string path=Path.Combine(root,name.Replace('/','\\'));
            head.AppendLine("  "+(File.Exists(path)?Package.Digest(path):"missing")+"  "+name);
        }
        string exe=Path.Combine(game,"armoredcore6.exe");
        head.AppendLine("Game     "+(File.Exists(exe)?System.Diagnostics.FileVersionInfo.GetVersionInfo(exe).FileVersion:"missing"));
        head.Append(Machine());
        head.AppendLine("Clock    "+DateTime.UtcNow.ToString("yyyy-MM-dd HH:mm:ss.fff",CultureInfo.InvariantCulture)+" UTC, this PC is at UTC"+DateTime.Now.ToString("zzz",CultureInfo.InvariantCulture));
        head.AppendLine("State    "+note);
        head.AppendLine("Start    "+last.Words(false,false)+(last.Silent?" (the MOD wrote no log in it)":""));
        head.Append(OtherMods.Report(last.PathOf(OtherMods.Said)));
        var faults=last.Faults();
        if(faults==null) head.AppendLine("Crash    Windows does not tell");
        else if(faults.Count==0) head.AppendLine("Crash    none that Windows knows of");
        else foreach(var one in faults) head.AppendLine("Crash    "+one.At.ToString("yyyy-MM-dd HH:mm:ss",CultureInfo.InvariantCulture)+"  "+one.Text);
        head.Append(Noted(last,"Noted    "));
        head.Append(ModSave.Report(Path.GetDirectoryName(config),Launcher.SaveBegan(Path.Combine(root,"AC6VR.new-save.txt"))));
        head.Append(Marks(coop(last)));
        // The texture worker can fail before the first game session. Its logs stay beside
        // the generated files, independently of the game log rotation. Use only these texts.
        if(HdTextures.HoldDenied(Path.Combine(root,"offline"))) head.AppendLine("Textures Hold access denied (UnauthorizedAccessException)");
        foreach(string relative in textureFiles){
            string path=Path.Combine(root,relative);
            if(!File.Exists(path)) continue;
            int limit=relative==textureMake?64<<10:4096;
            add(Session.Flat(relative),()=>TextureLog(relative,Tail(path,limit)));
        }
        files(last,"");
        if(File.Exists(config)) add("GraphicsConfig.xml",()=>Tail(config,1<<20));
        // Whoever comes back into the lobby after a crash reports from the start after it: what the two PCs did together is in the one before.
        foreach(var one in starts.Skip(1)) if(one.From!=DateTime.MinValue) {
            var start=one;
            string stamp=start.To.ToString("yyyyMMdd-HHmmss",CultureInfo.InvariantCulture), lobbies=Marks(coop(start));
            head.AppendLine("Also     "+start.Words(false,false)+(recording==null?"  in start-"+stamp:""));
            foreach(var fault in start.Faults()??new List<Session.Fault>()) head.AppendLine("           crash "+fault.At.ToString("yyyy-MM-dd HH:mm:ss",CultureInfo.InvariantCulture)+"  "+fault.Text);
            head.Append(Noted(start,"           noted "));
            if(lobbies==Marks("")) continue;
            add("other-start-"+stamp+"_co-op.log",()=>coop(start));
            head.Append(lobbies.Replace("Co-op    ","           ")).AppendLine("           in other-start-"+stamp+"_co-op.log");
        }
        if(recording==null) foreach(var one in starts.Skip(1)) if(one.From!=DateTime.MinValue) files(one,"start-"+one.To.ToString("yyyyMMdd-HHmmss",CultureInfo.InvariantCulture)+"/");
        foreach(string folder in recording==null?recordings:new List<string>{recording}){
            string name=Path.GetFileName(folder);
            var pictures=new List<Part>();
            foreach(string one in Directory.GetFiles(folder).OrderBy(p=>p,StringComparer.Ordinal)) {
                string path=one;
                if(Regex.IsMatch(Path.GetFileName(path),"^(eye-\\d+-[LR]|hud-\\d+|menu-\\d+|before-\\d+-[LR]|before-(hud|menu)-\\d+)\\.jpg$")) pictures.Add(new Part{Name=name+"/"+Path.GetFileName(path),Picture=path});
                else if(path.EndsWith(".tsv",StringComparison.OrdinalIgnoreCase)) add(name+"/"+Path.GetFileName(path),()=>Tail(path,4<<20));
            }
            parts.AddRange(pictures);
            head.AppendLine("Recorded "+name+", "+pictures.Count+" pictures of the game");
        }
        string words=head.ToString();
        parts.Insert(0,new Part{Name="report.txt",Load=()=>Clean(words,root,players)});
        return parts;
    }
    // Of the zip, in bytes. It is handed on over Discord, which takes 20 MB from everybody (12-2026).
    public const int Limit=18000000;
    const int ForReport=96<<10;                        // report.txt goes in last: it says what did not fit
    static long Deflated(byte[] data)
    {
        using(var to=new MemoryStream()) { using(var z=new DeflateStream(to,CompressionLevel.Optimal,true)) z.Write(data,0,data.Length);return to.Length; }
    }
    static void Add(ZipArchive archive,string name,byte[] data) { using(var to=archive.CreateEntry(name).Open()) to.Write(data,0,data.Length); }
    static byte[] Bytes(string text) { var e=new UTF8Encoding(true);return e.GetPreamble().Concat(e.GetBytes(text)).ToArray(); }
    public static string Write(string root,IEnumerable<Part> parts,bool japanese,string time=null,int limit=Limit)
    {
        string folder=ZipFolder(root), name=(japanese?"AC6VR_不具合の記録_":"AC6VR_bug_report_")+(time??DateTime.Now.ToString("yyyyMMdd-HHmmss")), zip=Path.Combine(folder,name+".zip");
        for(int n=2;File.Exists(zip);++n) zip=Path.Combine(folder,name+"_"+n+".zip");
        // What a report left behind whose window was closed in the middle of it. One that is being made now cannot be deleted.
        foreach(string old in Directory.GetFiles(folder,"AC6VR_*.zip.tmp"))
            if(Regex.IsMatch(Path.GetFileName(old),"^AC6VR_(不具合の記録|bug_report)_\\d{8}-\\d{6}(_\\d+)?\\.zip\\.tmp$")) try { File.Delete(old); } catch(IOException) {} catch(UnauthorizedAccessException) {}
        string temp=zip+".tmp";
        var left=new List<string[]>();                 // what, why; the pictures of one recording are one line
        var sizes=new Dictionary<string,long[]>();
        Action<string,long,string> leave=(what,size,why)=>{
            long[] sum;
            if(!sizes.TryGetValue(what+why,out sum)) { sizes[what+why]=sum=new long[2];left.Add(new[]{what,why}); }
            ++sum[0];sum[1]+=size;
        };
        try {
            using(var file=new FileStream(temp,FileMode.CreateNew,FileAccess.ReadWrite,FileShare.None))
            using(var archive=new ZipArchive(file,ZipArchiveMode.Create)) {
                long list=0;                           // the list at the end of the zip has every name once more
                Part report=null;
                foreach(var part in parts) {
                    if(part.Name=="report.txt") { report=part;continue; }
                    string what=part.Picture==null?part.Name:"pictures of "+part.Name.Split('/')[0];
                    byte[] data;
                    try { data=part.Picture==null?Bytes(part.Text):File.ReadAllBytes(part.Picture); }
                    catch(IOException) { leave(what,0,"in use or gone");continue; } catch(UnauthorizedAccessException) { leave(what,0,"in use or gone");continue; }
                    long names=2*Encoding.UTF8.GetByteCount(part.Name)+160, room=limit-ForReport-list-file.Position-names;
                    if(data.Length>room && (room<=0 || Deflated(data)>room)) { leave(what,data.Length,"no room");continue; }
                    Add(archive,part.Name,data);
                    list+=names;
                }
                if(report!=null) Add(archive,"report.txt",Bytes(report.Text+(left.Count==0?"":"\r\nLeft out, of "+(limit/1000000)+" MB at most:\r\n"+
                    string.Concat(left.Select(l=>"  "+l[0]+"  "+sizes[l[0]+l[1]][0]+" file(s), "+sizes[l[0]+l[1]][1].ToString("N0",CultureInfo.InvariantCulture)+" bytes: "+l[1]+"\r\n")))));
            }
            File.Move(temp,zip);
        } finally { File.Delete(temp); }
        return zip;
    }

    // ---- what the MOD would leave behind for normal play. Empty = the same as without it.
    public static List<string> Leftovers(string game,string config)
    {
        var found=new List<string>();
        foreach(string name in Faults.Strangers.Concat(new[]{"AC6VRBoot.dll","AC6VR.addon64"}))
            if(File.Exists(Path.Combine(game,name))) found.Add("Game\\"+name);
        found.AddRange(SteamSwitch.Left(game));
        string folder=Path.GetDirectoryName(config);
        if(Directory.Exists(folder))
            foreach(string path in Directory.GetFiles(folder,Path.GetFileName(config)+".ac6vr-original*")) found.Add(Path.GetFileName(path));
        return found;
    }

    static void TestTextureLog(Action<bool,string> need)
    {
        const string secret=@"X:\PrivateName\mail@example.invalid 192.0.2.10 [U:1:5] \\server\PrivateName";
        const string stamp="2026-12-29T03:04:05 ", empty="[no recognized texture diagnostics]\r\n";
        Func<string,string> make=text=>TextureLog(textureMake,text), progress=text=>TextureLog(textureProgress,text);
        need(vulkanNames.Distinct().Count()==34 && texconvSteps.Distinct().Count()==23,"bundled diagnostic names");
        foreach(string name in vulkanNames){
            string problem=name+" failed -1000069000";
            need(make(stamp+secret+" "+problem+" 1 2 "+secret)==stamp+problem+"\r\n","Vulkan "+name);
        }
        need(make("vkCreateImage failed 76561190000000000 "+secret)=="vkCreateImage failed\r\n" &&
             make("vkPrivateName failed -3 "+secret)==empty && make("vkCreateImage failedExtra "+secret)==empty,"unknown Vulkan fields");
        foreach(string phrase in new[]{"invalid gpu device","no vulkan device","DirectCompute is not available"})
            need(make("WARNING: "+phrase+", "+secret)==phrase+"\r\n","fixed tool phrase");
        foreach(string step in texconvSteps){
            string failure="FAILED ["+step+"] (80070005";
            need(make(secret+" "+failure+") "+secret)==failure+")\r\n" &&
                 make(failure+": "+secret+")")==failure+")\r\n","texconv "+step);
        }
        need(make("FAILED [PrivateName] (80070005)\nFAILED [compress] (ABCDEF012)\nFAILED [resize] (ABCDEF0) "+secret)==empty,"unknown texconv fields");
        need(make(stamp+"3 pictures left as they were: "+secret)==stamp+"3 pictures left as they were\r\n" &&
             make("2026-02-30T03:04:05 no vulkan device "+secret)=="no vulkan device\r\n" &&
             make(stamp+secret)==empty && progress(stamp+"12 239 "+secret)==stamp+"progress 12 239\r\n","validated dates only");
        foreach(string name in new[]{"waifu2x/waifu2x-ncnn-vulkan.exe","waifu2x/vcomp140.dll","waifu2x/models-upconv_7_photo/noise0_scale2.0x_model.bin","waifu2x/models-upconv_7_photo/noise0_scale2.0x_model.param","texconv.exe"}){
            string output="error Tools\r\ntool "+name;
            need(progress("error Tools 0 "+name)==output+"\r\n" &&
                 make("GameData+Failure: Tools "+name)==output+" missing\r\n" &&
                 make("GameData+Failure: Tools "+name+": not the known file ---> "+secret)==output+" mismatch\r\n","older tool diagnostics");
            foreach(string reason in new[]{"missing","mismatch"})
                need(progress("error Tools 0 "+name+" ("+reason+")\n"+secret)==output+" "+reason+"\r\n","known tool reason");
            foreach(string wrong in new[]{secret+name,name+".bak",name+"/"+secret,name+" "+secret})
                need(progress("error Tools 0 "+wrong)=="error Tools\r\n","reject private tool paths");
        }
        foreach(string kind in new[]{"Other","Write","Read"}){
            string prefix="error "+kind+" 0 "+secret, error="error "+kind+"\r\n";
            need(progress(prefix+"\nexception System.IO.IOException HResult=0x80070020 "+secret+
                 "\nat HdTextures.Make("+secret+")\nat HdTextures.PrivateName()\nat System.IO.File.Open("+secret+")")==
                 error+"System.IO.IOException HResult=0x80070020\r\nat HdTextures.Make\r\n","exception diagnostics "+kind);
            need(make(stamp+"GameData+Failure: "+kind+" "+secret+" ---> System.UnauthorizedAccessException: "+secret+
                 "\r\n   at GameData.Read("+secret+") in "+secret)==stamp+error+"System.UnauthorizedAccessException\r\nat GameData.Read\r\n","legacy exception "+kind);
            need(make("GameData+Failure: "+kind+" "+secret+" ---> System.Runtime.InteropServices.COMException (0x80004005): "+secret)==
                 error+"System.Runtime.InteropServices.COMException HResult=0x80004005\r\n","old COM error "+kind);
            need(progress(prefix+"\nexception System.PrivateNameException HResult=0x800700201\nat HdTextures.MakePrivateName()")==error,"unknown exception "+kind);
        }
    }
    public static void Test()
    {
        Action<bool,string> need=delegate(bool ok,string what) { if(!ok) throw new Exception("Support: "+what); };
        TestTextureLog(need);
        const string good="{\"tag_name\":\"AC6VR-0.9.01\",\"assets\":[{\"name\":\"AC6VR.exe\",\"size\":5,\"digest\":\"sha256:";
        string hash=new string('a',64), end="\",\"browser_download_url\":\"https://github.com/a/b/releases/download/AC6VR-0.9.01/AC6VR.exe\"}]}";
        need(Read(good+hash+end,"a/b").Version=="0.9.01","release");
        need(Package.Later("0.9.02","0.9.01") && Package.Later("0.9.10","0.9.09") && Package.Later("0.10.01","0.9.99") &&
             !Package.Later("0.9.01","0.9.01") && !Package.Later("0.9.01","0.9.02") && !Package.Later("0.9.1","0.9.01"),"public release order");
        foreach(string bad in new[]{good+end,(good+hash+end).Replace("github.com/a","example.com/a"),(good+hash+end).Replace("AC6VR-0.9.01\",\"assets","42\",\"assets"),(good+hash+end).Replace("AC6VR.exe\",","AC6VR-0.9.01.zip\",")}){
            bool refused=false;
            try { Read(bad,"a/b"); } catch(InvalidDataException) { refused=true; }
            need(refused,"bad release accepted");
        }
        string clean=Clean("C:\\Users\\Someone Else\\x 76561190000000000 "+Environment.UserName+" "+Environment.MachineName,"Q:\\none\\AC6VRMOD");
        need(clean.IndexOf("Someone",StringComparison.Ordinal)<0 && clean.IndexOf("7656119",StringComparison.Ordinal)<0 &&
             (Environment.UserName.Length<3 || clean.IndexOf(Environment.UserName,StringComparison.OrdinalIgnoreCase)<0),"private names stay");
        need(Clean("a D:\\Hanako\\Steam Library\\steamapps\\x.vdf, E:/Taro/steamapps/y C:\\\\Jiro\\\\steamapps\\\\z F:\\other\\steamapps2.txt",@"Q:\none\AC6VRMOD")=="a <Steam>\\steamapps\\x.vdf, <Steam>/steamapps/y <Steam>\\\\steamapps\\\\z F:\\other\\steamapps2.txt","the folder of a library");
        need(Clean("library D:\\Hanako\\Steam Library\\steamapps\nE:/Taro/steamapps, \"F:\\Jiro\\steamapps\" G:\\Saburo\\steamapps-old",@"Q:\none\AC6VRMOD")=="library <Steam>\\steamapps\n<Steam>/steamapps, \"<Steam>\\steamapps\" G:\\Saburo\\steamapps-old","a path that ends with the library");
        need(Clean("[U:1:12345678] STEAM_0:1:44 S:\\Steam\\userdata\\987654\\1888160 bobby BOB x太郎 太郎 太郎さん mission",@"Q:\none\AC6VRMOD",new[]{"Bob","bobby","太郎","","Bob"})==
             "<Steam ID> <Steam ID> S:\\Steam\\userdata\\<Steam ID>\\1888160 <player-1> <player-2> x太郎 <player-3> 太郎さん mission","players' names");

        string dir=Path.Combine(Path.GetTempPath(),"ac6vr-support-"+Guid.NewGuid().ToString("N")), root=Path.Combine(dir,"AC6VRMOD");
        try {
            Directory.CreateDirectory(Path.Combine(root,"offline"));
            string program=Path.Combine(dir,"AC6VR.exe"), fresh=program+".new";
            foreach(bool right in new[]{false,true}) {
                bool refused=false;
                File.WriteAllText(program,"old");File.WriteAllText(fresh,"new");
                try { need(Take(fresh,right?Package.Digest(fresh):hash)==program,"where the new program is"); } catch(InvalidDataException) { refused=true; }
                need(refused!=right && File.ReadAllText(program)==(right?"new":"old") && !File.Exists(fresh),"the new program, right: "+right);
            }
            using(new FileStream(program,FileMode.Open,FileAccess.Read,FileShare.Read)) {
                bool held=false;
                File.WriteAllText(fresh,"newer");
                try { Take(fresh,Package.Digest(fresh)); } catch(IOException) { held=true; }
                need(held && !File.Exists(fresh),"the program in the game's folder is open");
            }
            Directory.CreateDirectory(Path.Combine(root,"src"));
            bool dev=false;
            try { Fetch(new Release(),root); } catch(InvalidOperationException) { dev=true; }
            need(dev,"development folder");
            Directory.Delete(Path.Combine(root,"src"));

            string game=Path.Combine(dir,"Game"), config=Path.Combine(dir,"GraphicsConfig.xml");
            Directory.CreateDirectory(game);
            File.WriteAllText(config,"<config/>");
            need(Leftovers(game,config).Count==0,"clean folder");
            File.WriteAllText(Path.Combine(game,"dxgi.dll"),"");
            File.WriteAllText(config+".ac6vr-original.hd","");
            need(Leftovers(game,config).Count==2,"leftovers");
            // Texture creation can fail on a fresh install before a game log or a recording exists.
            string tex=Path.Combine(root,"offline","hdtex");
            Directory.CreateDirectory(tex);
            string run=Path.Combine(root,"offline"), busyFile=Path.Combine(tex,"busy.lock");
            string early=Path.Combine(tex,"progress.txt");
            Directory.CreateDirectory(busyFile);
            need(HdTextures.Hold(run)==null && HdTextures.HoldDenied(run),"simulate refused lock");
            File.AppendAllText(Path.Combine(run,"hd-hold-denied.txt"),@"X:\PrivateName\mail@example.invalid");
            Directory.Delete(busyFile);
            File.WriteAllText(early,@"error ToolStart 0 texconv.exe (Win32 5) denied X:\private-test\user\texconv.exe");
            string firstReport=Write(root,Collect(root,game,config,"before game"),false);
            using(var archive=ZipFile.OpenRead(firstReport)){
                using(var reader=new StreamReader(archive.GetEntry(Session.Flat(textureProgress)).Open()))
                    need(reader.ReadToEnd()=="error ToolStart\r\ntexconv.exe (Win32 5)\r\n","progress only before the first game");
                need(archive.GetEntry(Session.Flat(textureMake))==null,"absent make log");
                using(var reader=new StreamReader(archive.GetEntry("report.txt").Open())){
                    string report=reader.ReadToEnd();
                    need(report.Split('\n').Count(l=>l.TrimEnd('\r')=="Textures Hold access denied (UnauthorizedAccessException)")==1 &&
                         !report.Contains("PrivateName") && !report.Contains("example.invalid"),"one anonymous Hold error");
                }
            }
            File.Delete(firstReport);
            using(var held=HdTextures.Hold(run)){
                need(held!=null && HdTextures.Hold(run)==null && !HdTextures.HoldDenied(run),"busy without access denial");
                need(!Collect(root,game,config,"busy")[0].Text.Contains("Hold access denied"),"no obsolete Hold message");
            }
            string makePath=Path.Combine(tex,"make.log");
            const string privateExample=@"X:\PrivateName\mail@example.invalid";
            foreach(bool absent in new[]{true,false}){
                HdTextures.Failed(run,new GameData.Failure(GameData.Fault.Tools,"texconv.exe",absent?null:new InvalidDataException(privateExample)));
                need(TextureLog(textureProgress,File.ReadAllText(early))=="error Tools\r\ntool texconv.exe "+(absent?"missing":"mismatch")+"\r\n","tool reason at source");
            }
            foreach(GameData.Fault kind in new[]{GameData.Fault.Read,GameData.Fault.Write,GameData.Fault.Other}){
                try { throw new IOException(privateExample,unchecked((int)0x80070020)); }
                catch(IOException e) { HdTextures.Failed(run,new GameData.Failure(kind,privateExample,e)); }
                string expected="error "+kind+"\r\nSystem.IO.IOException HResult=0x80070020\r\n";
                need(TextureLog(textureProgress,File.ReadAllText(early))==expected &&
                     TextureLog(textureMake,File.ReadAllText(makePath)).EndsWith(expected,StringComparison.Ordinal),"real exception "+kind);
            }
            Directory.CreateDirectory(Path.Combine(root,"offline\\addons"));
            File.WriteAllText(Path.Combine(root,"offline\\addons\\AC6VR.log"),"path "+root+"\\offline user "+Environment.UserName);
            foreach(string name in new[]{"report-20261222-101010-7","report-20261223-000000-12","report-notes"}){
                string folder=Path.Combine(root,"offline\\addons",name);
                Directory.CreateDirectory(folder);
                File.WriteAllText(Path.Combine(folder,"session.tsv"),name+" "+root+" "+Environment.UserName);
                File.WriteAllText(Path.Combine(folder,"other.txt"),"not a part of a recording");
                foreach(string shot in new[]{"eye-0001-L.jpg","eye-0001-R.jpg","hud-0001.jpg"}) File.WriteAllBytes(Path.Combine(folder,shot),new byte[]{1,0,2});
            }
            string saves=Path.Combine(dir,"76561197960265735");
            Directory.CreateDirectory(saves);
            File.WriteAllText(Path.Combine(saves,ModSave.Normal),"garage");
            File.WriteAllText(Path.Combine(root,"AC6VR.new-save.txt"),"2026-12-26 15:34\r\n");
            const string personal=@"private-only@example.invalid \\server\Share\PrivateName 192.0.2.10 [U:1:5] C:\unusual\PrivateName\Desktop";
            string progress="error Card 0 texconv.exe 0xC0000135 "+personal+"\r\n638000000000000000 0 0 0 0";
            string made="discarded"+new string('x',70000)+"\r\n"+root+" "+personal+
                "\r\n2026-01-01T12:34:56 waifu2x-ncnn-vulkan.exe vk, once more; it said: "+personal+" vkAllocateMemory failed -2"+
                "\r\n2026-01-01T12:34:58 texconv.exe 3 retry failed\r\n"+personal+
                "\r\n2026-01-01T12:34:58 GameData+Failure: ToolStart texconv.exe (Win32 5) "+personal+
                "\r\n"+personal+" FAILED [compress] (80070005: "+personal+")\r\nvkCreateDevice failed -1000069000 "+personal;
            const string cleanMade="2026-01-01T12:34:56 waifu2x-ncnn-vulkan.exe vk, once more\r\nvkAllocateMemory failed -2\r\n2026-01-01T12:34:58 texconv.exe 3 retry failed\r\n2026-01-01T12:34:58 error ToolStart\r\ntexconv.exe (Win32 5)\r\nFAILED [compress] (80070005)\r\nvkCreateDevice failed -1000069000\r\n";
            File.WriteAllText(Path.Combine(tex,"progress.txt"),progress);
            File.WriteAllText(Path.Combine(tex,"make.log"),made);
            File.WriteAllText(Path.Combine(root,"offline","addons","hd-textures.log"),"2026-01-01T12:34:56 not used: "+personal);
            File.WriteAllText(Path.Combine(tex,"other.txt"),"never include");
            var all=Collect(root,game,config,"test");
            var expectedTexture=new Dictionary<string,string>{
                {Session.Flat(textureMake),cleanMade},
                {Session.Flat(textureProgress),"error Card\r\ntexconv.exe 0xC0000135\r\n"},
                {Session.Flat(textureUse),"2026-01-01T12:34:56 not used\r\n"}};
            foreach(var pair in expectedTexture) need(all.Single(p=>p.Name==pair.Key).Text==pair.Value,"texture diagnostics "+pair.Key);
            need(TextureLog(textureProgress,"error Write 0 "+personal)=="error Write\r\n" &&
                 TextureLog(textureProgress,"12 239 "+personal)=="progress 12 239\r\n" &&
                 TextureLog(textureMake,"GameData+Failure: PrivateName "+personal).StartsWith("[no recognized") &&
                 TextureLog(textureMake,"texconv.exe 76561190000000000 "+personal).IndexOf("7656119")<0 &&
                 TextureLog(textureUse,"off\r\n")=="off\r\n","texture log allowlist");
            need(all[0].Text.Contains("Save     normal 6 bytes, made ") && all[0].Text.Contains("         MOD    none") && all[0].Text.Contains("began as a new one, 2026-12-26 15:34") && !all[0].Text.Contains("76561197960265735"),"the saves in the report: "+all[0].Text);
            File.WriteAllText(Path.Combine(root,"AC6VR.new-save.txt"),"2026-12-26 15:34 "+Environment.UserName);
            need(Launcher.SaveBegan(Path.Combine(root,"AC6VR.new-save.txt"))=="","only a date");
            need(all[0].Name=="report.txt" && all.Count(p=>p.Picture!=null)==6 && all.All(p=>(p.Picture==null)!=(p.Text==null)) && !all.Any(p=>p.Name.StartsWith("report-notes") || p.Name.EndsWith("other.txt")) &&
                 all.Where(p=>p.Name.IndexOf('/')>=0).Select(p=>p.Name.Split('/')[0]).Distinct().SequenceEqual(new[]{"report-20261223-000000-12","report-20261222-101010-7"}),"the recordings, the newest first");
            // The zip that makes itself: at once when the recording is complete, and from what there is when the game is gone.
            string newest=Path.Combine(root,"offline\\addons\\report-20261223-000000-12"), names=Path.Combine(newest,"names.txt");
            File.WriteAllText(Path.Combine(newest,"before-07-L.jpg"),"x");
            File.WriteAllText(Path.Combine(newest,"before-hud-01.jpg"),"x");
            File.WriteAllText(Path.Combine(newest,"notes-1.jpg"),"x");
            File.WriteAllText(names,"テスト僚機\nSomeone Else\n");
            File.WriteAllText(Path.Combine(root,"offline\\boot.log"),"wingman テスト僚機 and SOMEONE ELSE 76561190000000000 [U:1:5] "+Environment.MachineName);
            need(Pack(root,game,config,true).Count==0,"a recording of an older version");
            File.WriteAllText(Path.Combine(newest,"status.txt"),"recording ja\n");
            need(Pack(root,game,config,false).Count==0,"packed too early");
            var sinceThen=DateTime.Now.AddMinutes(-1);
            string cut=Pack(root,game,config,true).Single();
            need(cut=="AC6VR_不具合の記録_20261223-000000.zip" && Line(newest,"zip.txt")==cut && File.Exists(names) && Packed(root,sinceThen)==cut && Packed(root,DateTime.Now.AddMinutes(1))==null &&
                 Pack(root,game,config,true).Count==0,"the zip of a game that ended");
            using(var a=ZipFile.OpenRead(Path.Combine(dir,cut))){
                foreach(var pair in expectedTexture) using(var rd=new StreamReader(a.GetEntry(pair.Key).Open()))
                    need(rd.ReadToEnd()==pair.Value,"in-game report texture privacy "+pair.Key);
                need(a.Entries.Count(e=>e.FullName.EndsWith(".jpg"))==5 && !a.Entries.Any(e=>e.FullName.StartsWith("report-20261222")) && !a.Entries.Any(e=>e.FullName.EndsWith("names.txt") || e.FullName.EndsWith("status.txt")),"pictures of the zip");
                foreach(var e in a.Entries) using(var r=new StreamReader(e.Open())){
                    string text=r.ReadToEnd();
                    foreach(string hidden in new[]{"テスト僚機","Someone Else","7656119","U:1:5",root,Environment.MachineName,Environment.UserName})
                        need(hidden.Length<3 || text.IndexOf(hidden,StringComparison.OrdinalIgnoreCase)<0 && e.FullName.IndexOf(hidden,StringComparison.OrdinalIgnoreCase)<0,"a name in "+e.FullName);
                    if(e.FullName=="offline_boot.log") need(text.Contains("wingman <player-") && text.Contains("<PC>"),"names replaced");
                    if(e.FullName=="report.txt") need(text.Contains("the game ended before the recording did"),"how the recording ended");
                }
            }
            File.WriteAllText(Path.Combine(newest,"status.txt"),"complete en\n");
            File.Delete(Path.Combine(newest,"zip.txt"));
            need(Pack(root,game,config,false).Single()=="AC6VR_bug_report_20261223-000000.zip","the zip of a complete recording");
            File.WriteAllText(Path.Combine(newest,"zip.txt"),"!\n");
            need(Pack(root,game,config,false).Count==0 && Pack(root,game,config,true).Single()=="AC6VR_bug_report_20261223-000000_2.zip","a second try");
            File.Delete(config+".ac6vr-original.hd");File.Delete(Path.Combine(game,"dxgi.dll"));
            need(Leftovers(game,config).Count==0 && Directory.GetFiles(dir,"AC6VR_*.zip").Length==3 && Directory.GetFiles(root,"*.zip").Length==0,"the zips are in the game's folder and count as nothing left behind");
            foreach(string gone in new[]{"before-07-L.jpg","before-hud-01.jpg","notes-1.jpg","status.txt","zip.txt"}) File.Delete(Path.Combine(newest,gone));
            using(var a=ZipFile.OpenRead(Write(root,all,true))){
                need(a.Entries.Count==all.Count && a.Entries.Any(e=>e.FullName=="report.txt") && a.Entries.Any(e=>e.FullName=="offline_addons_AC6VR.log"),"report");
                need(a.Entries.Count(e=>e.FullName.EndsWith("hud-0001.jpg") && e.Length==3)==2,"picture");
                foreach(var e in a.Entries) using(var r=new StreamReader(e.Open())){
                    string text=r.ReadToEnd();
                    need(text.IndexOf(root,StringComparison.OrdinalIgnoreCase)<0 &&
                         (Environment.UserName.Length<3 || text.IndexOf(Environment.UserName,StringComparison.OrdinalIgnoreCase)<0),"report names the user");
                }
            }
            // The log of a long evening: the lobby at its beginning, the marks, and the start before.
            string own=Path.Combine(root,"offline\\addons\\AC6VR.log"), filler=new string('x',100);
            Action<int> evening=delegate(int lines) {
                using(var w=new StreamWriter(own)) {
                    w.Write("20:00:00:000 [1] | INFO  | Garage COOP lobby: FIRST\n20:00:01:000 [1] | INFO  | Co-op record: mark=000000 me=0000 host=0\n20:00:02:000 [1] | INFO  | Co-op record: mark=3FA21C me=9C01 host=1\n");
                    for(int n=0;n<lines;++n) w.Write("20:20:00:000 [1] | INFO  | "+(n==lines/2?"Co-op record: mark=3FA21C me=9C01 host=1 MIDDLE":n==lines/2+1?"Co-op record: mark=77E0AA me=9C02 host=0":n==lines/2+2?"Lobby voice: VOICE":filler)+"\n");
                    w.Write("20:40:00:000 [1] | INFO  | LAST\n");
                }
            };
            Func<string,string> part=name=>Collect(root,game,config,"x").Single(p=>p.Name==name).Text;
            evening(70000);
            string log=part("offline_addons_AC6VR.log");
            need(log.Length==new FileInfo(own).Length && log.Contains("FIRST") && log.Contains("LAST"),"the whole log");
            need(part("report.txt").Contains("Co-op    mark=3FA21C me=9C01  20:00:02 to 20:20:00\r\nCo-op    mark=77E0AA me=9C02  20:20:00 to 20:20:00\r\n") && !part("report.txt").Contains("000000 me"),"the marks of the lobbies");
            string cutLog=Long(own,1<<20);
            need(cutLog.Length<800000 && cutLog.Contains("FIRST") && cutLog.Contains("MIDDLE") && cutLog.Contains("VOICE") && cutLog.Contains("LAST") && cutLog.Contains("[left out here: "),"a log that is too long");
            string noted=Path.Combine(root,"offline\\addons\\AC6VR.crash.txt"), nobody=Environment.UserName.ToLowerInvariant();
            const string note="AC6VR 42v, add-on 6a2f01c3\r\nStart    2026-12-26 15:41:11\r\nCrash    2026-12-26 16:12:16  c0000005 (access violation), reading 0000000000000040\r\nAt       armoredcore6.exe+0x12c3ab0\r\nThread   30304, began at armoredcore6.exe+0x2ace0\r\n\r\nrbx 00000000c5c287d0 -> armoredcore6.exe+0x38a9858\r\nr8  0000000000000000\r\n* +0028 armoredcore6.exe+0x10f4d29\r\n01  armoredcore6.exe+0x10f4d29\r\n";
            File.WriteAllText(noted,note);
            need(part("offline_addons_AC6VR.crash.txt")==note && part("report.txt").Contains("Noted    2026-12-26 16:12:16  c0000005 (access violation), reading 0000000000000040 at armoredcore6.exe+0x12c3ab0\r\n"),"the note of a crash");
            need(Addresses("rbx 00000000c5c287d0 -> a.dll+0xace\r\nace 12",t=>t.Replace("ace","<user>"))=="rbx 00000000c5c287d0 -> a.dll+0xace\r\n<user> 12","a name that is an address, too");
            need(Addresses("* "+new string('a',3000)+"!",t=>"cleaned")=="cleaned","a line that is no line of it");
            Session.Keep(root);
            File.WriteAllText(noted,"AC6VR 42v, add-on 6a2f01c3\r\nStart    2026-12-26 21:00:00\r\nNo crash was seen in this start.\r\n");
            File.WriteAllText(own,"21:00:00:000 [1] | INFO  | THE NEXT START\n");
            File.SetLastWriteTime(own,DateTime.Now.AddHours(1));
            var starts=Session.All(root);
            string before="start-"+starts[1].To.ToString("yyyyMMdd-HHmmss",CultureInfo.InvariantCulture)+"/";
            need(starts.Count==2 && part("offline_addons_AC6VR.log").Contains("THE NEXT START") && part(before+"offline_addons_AC6VR.log")==log &&
                 part("report.txt").Contains("Co-op    not in a lobby") && part("report.txt").Contains("Also     ") && part("report.txt").Contains("in "+before.TrimEnd('/')),"the start before");
            need(part(before+"offline_addons_AC6VR.crash.txt")==note && !part("report.txt").Contains("Noted ") && part("report.txt").Contains("           noted 2026-12-26 16:12:16  c0000005"),"the note of the start before");
            var other=Collect(root,game,config,"x").Single(p=>p.Name.StartsWith("other-start-"));
            need(other.Text.Contains("FIRST") && other.Text.Contains("MIDDLE") && other.Text.Contains("VOICE") && !other.Text.Contains(filler) && !other.Text.Contains("LAST") &&
                 part("report.txt").Contains("mark=3FA21C me=9C01  20:00:02") && part("report.txt").Contains("in "+other.Name),"the lobby of the start before");
            // Nobody looks through it any more before it is sent: not one text of any start or recording may have a name in it.
            string secret=" "+Environment.UserName+" "+Environment.MachineName+" "+root+" "+Path.Combine(dir,"Game")+" C:\\Users\\Someone Else\\x D:\\Hanako\\steamapps\\y 76561190000000000 [U:1:5] STEAM_0:1:44 userdata\\987654\\1 テスト僚機 someone else\n";
            string kept=Path.Combine(root,"offline\\sessions",before.Substring(6,15));
            need(Directory.Exists(kept) && File.Exists(names),"where the start before is kept");
            foreach(string name in Session.Files) {
                string here=Path.Combine(root,name.Replace('/','\\')), there=Path.Combine(kept,Session.Flat(name));
                var at=File.Exists(here)?File.GetLastWriteTime(here):DateTime.Now;
                var then=File.Exists(there)?File.GetLastWriteTime(there):DateTime.Now;
                File.AppendAllText(here,"21:00:01:000 [1] | INFO  | Co-op"+secret);File.SetLastWriteTime(here,at);
                File.AppendAllText(there,"20:41:00:000 [1] | INFO  | Co-op"+secret);File.SetLastWriteTime(there,then);
            }
            File.AppendAllText(Path.Combine(kept,"me3.log"),secret);
            File.AppendAllText(config,secret);
            File.AppendAllText(Path.Combine(tex,"progress.txt"),"\r\n"+secret);
            File.AppendAllText(Path.Combine(tex,"make.log"),secret);
            File.AppendAllText(Path.Combine(root,"offline","addons","hd-textures.log"),secret);
            foreach(string one in Recordings(root)) File.AppendAllText(Path.Combine(one,"session.tsv"),secret);
            var whole=Collect(root,game,config,secret);
            string everything=Write(root,whole,true);
            using(var a=ZipFile.OpenRead(everything)) {
                need(a.Entries.Count==whole.Count && a.Entries.Count(e=>!e.FullName.EndsWith(".jpg"))>=2*Session.Files.Length+6,"texts of the whole report: "+a.Entries.Count);
                foreach(var e in a.Entries) using(var r=new StreamReader(e.Open())) {
                    string all_=e.FullName+"\n"+r.ReadToEnd();
                    foreach(string hidden in new[]{Environment.UserName,Environment.MachineName,root,dir,"Someone","Hanako","7656119","U:1:5","STEAM_0","987654","テスト僚機","someone else"})
                        need(hidden.Length<3 || all_.IndexOf(hidden,StringComparison.OrdinalIgnoreCase)<0 && all_.IndexOf(hidden.Replace('\\','/'),StringComparison.OrdinalIgnoreCase)<0,"private: "+Array.IndexOf(Session.Files,e.FullName)+" in "+e.FullName);
                    if(expectedTexture.ContainsKey(e.FullName))
                        need(all_==e.FullName+"\n"+expectedTexture[e.FullName],"launcher report texture privacy "+e.FullName);
                    else if(!e.FullName.EndsWith(".jpg") && !e.FullName.EndsWith("me3.log")) need(all_.Contains("<player-"),"was the name there at all, in "+e.FullName);
                }
            }
            need(File.ReadAllText(Path.Combine(tex,"make.log")).StartsWith(made) && File.ReadAllText(Path.Combine(tex,"progress.txt")).StartsWith(progress),"keep local logs");
            File.Delete(everything);
            // It is never larger than it may be. The logs go first, then the newest pictures, and report.txt tells what is missing.
            var dice=new Random(163);
            foreach(string one in Recordings(root)) for(int n=100;n<112;++n) { var noise=new byte[20000];dice.NextBytes(noise);File.WriteAllBytes(Path.Combine(one,"eye-0"+n+"-L.jpg"),noise); }
            foreach(int most in new[]{Limit,420000,200000}) {
                string small=Write(root,Collect(root,game,config,"x"),false,null,most);
                using(var a=ZipFile.OpenRead(small)) {
                    var names_=a.Entries.Select(e=>e.FullName).ToList();
                    int young=names_.Count(n=>n.StartsWith("report-20261223-000000-12/eye-01")), old=names_.Count(n=>n.StartsWith("report-20261222-101010-7/eye-01"));
                    string told;
                    using(var r=new StreamReader(a.GetEntry("report.txt").Open())) told=r.ReadToEnd();
                    need(new FileInfo(small).Length<=most && names_.Contains("offline_addons_AC6VR.log") && names_.Contains(before+"offline_addons_AC6VR.log") && names_.Contains(other.Name),"what always goes in, "+most+": "+new FileInfo(small).Length);
                    need(most==Limit?young==12 && old==12 && !told.Contains("Left out"):young>=old && old<12 && told.Contains("Left out") && told.Contains("pictures of report-20261222-101010-7  "),"what is left out, "+most+": "+young+" "+old);
                    if(most==420000) need(young==12,"the newest pictures first: "+young);
                }
                File.Delete(small);
            }
            foreach(string one in Recordings(root)) for(int n=100;n<112;++n) File.Delete(Path.Combine(one,"eye-0"+n+"-L.jpg"));
            // A file that another program holds, and what a closed window left behind.
            string held_=Path.Combine(newest,"eye-0001-L.jpg"), stale=Path.Combine(dir,"AC6VR_bug_report_20200101-000000.zip.tmp"), theirs=Path.Combine(dir,"AC6VR_mine.zip.tmp");
            File.WriteAllText(stale,"x");File.WriteAllText(theirs,"x");
            using(new FileStream(held_,FileMode.Open,FileAccess.Read,FileShare.None)) {
                string without=Write(root,Collect(root,game,config,"x"),false);
                using(var a=ZipFile.OpenRead(without)) using(var r=new StreamReader(a.GetEntry("report.txt").Open()))
                    need(a.GetEntry("report-20261223-000000-12/eye-0001-L.jpg")==null && r.ReadToEnd().Contains("in use or gone"),"a picture in use");
                File.Delete(without);
            }
            need(!File.Exists(stale) && File.Exists(theirs),"only what is its own is cleared away");
            File.Delete(theirs);
            // What is in a zip does not pile up; what is in none stays, and only that goes into a report from the window.
            string addons=Path.Combine(root,"offline\\addons");
            Func<int,string> day=n=>Path.Combine(addons,"report-2026121"+n+"-000000-1");
            for(int n=1;n<6;++n) { Directory.CreateDirectory(day(n));if(n!=2) File.WriteAllText(Path.Combine(day(n),"zip.txt"),"x.zip\n"); }
            File.WriteAllText(Path.Combine(newest,"status.txt"),"complete en\n");
            need(Pack(root,game,config,false).Count==1 && !Directory.Exists(day(1)) && Directory.Exists(day(2)) && !Directory.Exists(day(3)) && Directory.Exists(day(4)) && Directory.Exists(day(5)) && Directory.Exists(newest),"recordings that are kept");
            need(Collect(root,game,config,"x").Where(p=>p.Name.StartsWith("report-2")).Select(p=>p.Name.Split('/')[0]).Distinct().First()=="report-20261223-000000-12","a recording that has its zip is in the report, too");
        } finally { Directory.Delete(dir,true); }
    }
}

// The session process owns the network work, even when the settings window has closed.
// Status words 5..7: garage request, progress/status, public version. No executable
// path, URL, command line or hash ever comes from shared memory.
sealed class GarageUpdate : IDisposable
{
    const int Offer=1, Ready=2, Failed=3, Applied=4, Downloading=10;
    readonly string root, repo, here, fresh;
    readonly bool enabled;
    System.IO.MemoryMappedFiles.MemoryMappedViewAccessor view;
    internal Func<string,Support.Release> find=Support.Latest;
    internal Func<Support.Release,System.IO.Stream> open=Support.OpenRelease;
    Support.Release release;
    System.Threading.Thread job;
    volatile int value, version;
    volatile bool stop;
    bool visited, acknowledged;
    int retry;
    public GarageUpdate(string path,bool restarted)
    {
        root=path;
        repo=Package.Repository(root);
        here=Package.Published(root);
        enabled=!Package.Built(root) && repo!="" && Package.Code(here)>0;
        if(!enabled) return;
        fresh=Support.Fresh(root);
        if(restarted) { version=Package.Code(here);value=Applied;acknowledged=true; }
    }
    public void Poll(int pid)
    {
        if(!enabled || pid<=0) return;
        try {
            if(view==null) {
                if(retry-->0)return;
                retry=24;
                using(var map=System.IO.MemoryMappedFiles.MemoryMappedFile.OpenExisting(Status.Name(pid),System.IO.MemoryMappedFiles.MemoryMappedFileRights.ReadWrite))
                    view=map.CreateViewAccessor(0,32,System.IO.MemoryMappedFiles.MemoryMappedFileAccess.ReadWrite);
            }
            int ask=view.ReadInt32(20);
            if(ask!=0) {
                view.Write(20,0);
                Command(ask);
            }
            int state=value;
            view.Write(28,version);
            view.Write(24,state);
        } catch(IOException) {} catch(UnauthorizedAccessException) {} catch(ArgumentException) {}
    }
    void Run(System.Threading.ThreadStart work)
    {
        job=new System.Threading.Thread(work){IsBackground=true};
        job.Start();
    }
    public bool Pending { get { return value==Ready && !stop; } }
    internal int State { get { return value; } }
    internal void Command(int ask)
    {
        if(!enabled) return;
        if(ask==1 && !visited) {
            visited=true;
            // A successful restart shows one confirmation. Check next time the game starts.
            if(acknowledged) return;
            Run(delegate {
                try {
                    var next=find(repo);
                    if(Package.Later(next.Version,here)) {
                        release=next;
                        version=Package.Code(next.Version);
                        value=Offer;
                    }
                } catch(Exception) {} // Offline: keep the garage quiet.
            });
        } else if(ask==2 && (value==Offer || value==Failed) && release!=null) {
            if(job!=null && job.IsAlive) return;
            stop=false;
            value=Downloading;
            Run(delegate {
                try {
                    using(var input=open(release))
                        Support.Transfer(input,release,fresh,delegate(int pct){ value=Downloading+pct;return !stop; });
                    if(stop) { Discard();value=Offer; } else value=Ready;
                } catch(Exception) { Discard();value=stop?Offer:Failed; }
            });
        } else if(ask==3) {
            stop=true;
            if(value==Ready) { Discard();value=Offer; }
        }
    }
    void Discard() { try { File.Delete(fresh); } catch(IOException) {} catch(UnauthorizedAccessException) {} }
    // Only the session that saw the player's confirmation can install. No persistent
    // restart request survives an interrupted transfer or a crash.
    public string Finish(bool normal)
    {
        if(!normal || stop || value!=Ready || Package.Built(root) || Package.Published(root)!=here) return null;
        try {
            string program=Support.Take(fresh,release.Sha256);
            value=0;
            return program;
        } catch(InvalidDataException) { return null; } catch(IOException) { return null; } catch(UnauthorizedAccessException) { return null; }
    }
    public void Dispose()
    {
        stop=true;
        if(view!=null) view.Dispose();
        if(enabled && (value==Ready || value>=Downloading) && (job==null || job.Join(250))) Discard();
    }
}
