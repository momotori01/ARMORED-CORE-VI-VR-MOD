using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.IO.Compression;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading.Tasks;

// AC6VRHD3: render-only copies made from the local game. No replacement
// of any game file, even in the loader profile. Never include them in a package.
//   offline/hdtex/mod/parts/*.ac6hd   per-part BC levels for matching texture uploads
//   offline/hdtex/on.txt            present: use them. AC6VR_HD_TEXTURES=1 or 0 decides for one run,
//                                   test-<name> takes offline/hdtex/test-<name> instead of mod (a measurement)
//   offline/hdtex/made.txt          the revision they were made with, and which version of the game's files they come from
//   offline/hdtex/sources.txt       "<name> <hash>": the game's own file each copy was made from. After an update of the game
//                                   only the parts that it changed are made again
//   offline/hdtex/short.txt         the add-on found the graphics memory too small with them (src/vram_watch.hpp): not
//                                   used again until the player switches them on again
// Off, or anything missing: the session starts with offline.me3 itself, exactly as without this file.
static class HdTextures
{
    // A new version of the MOD goes on with the pictures that are there: Revision grows only when the making changes, and Oldest
    // only when older pictures turn out to be bad. It takes half an hour to make them.
    public const int Revision=3;
    const int Oldest=3;
    const string Suffix=".ac6hd";
    internal static bool HeldBack=false;
    internal static string ActivePack { get; private set; }
    // Graphics memory the session must be able to have, or the pictures stay as they are: a card that runs out draws in
    // jerks, which is worse than a soft picture. The game's own peak at 1440p for both eyes is 4.2 GB, SteamVR and the
    // rest of the PC hold about 3. All ACs use the same files: four players and the four kinds of enemy ACs that the
    // fullest map holds, so up to 8 ACs' worth of what was made. One AC: head 10 MB, arms, legs, core and each of the four
    // weapons 40, booster 2.
    const long Game1440=4608L<<20, Others=3072L<<20, Spare=512L<<20, OneAc=300L<<20, Bare=Game1440+Others+Spare;
    static long Needed(string run) { return Bare+Math.Min(8*OneAc,Size(run)*3/2); }
    static string Folder(string run) { return Path.Combine(run,"hdtex"); }
    static string Mod(string run) { return Path.Combine(Folder(run),"mod"); }
    static string Mark(string run) { return Path.Combine(Folder(run),"on.txt"); }
    static string Made(string run) { return Path.Combine(Folder(run),"made.txt"); }
    static string Sources(string run) { return Path.Combine(Folder(run),"sources.txt"); }
    static string Ran(string run) { return Path.Combine(Folder(run),"short.txt"); }
    static string Plain(string run) { return Path.Combine(Folder(run),"plain.txt"); }   // parts with nothing to enlarge
    public static bool On(string run) { return File.Exists(Mark(run)); }
    public static void Use(string run,bool on)
    {
        if(on){ Directory.CreateDirectory(Folder(run));File.WriteAllText(Mark(run),"1",Encoding.ASCII);File.Delete(Ran(run)); }
        else File.Delete(Mark(run));
    }
    public static int Count(string run)
    {
        string parts=Path.Combine(Mod(run),"parts");
        if(!Directory.Exists(parts) || !File.Exists(Made(run))) return 0;
        return Fits(run)?Directory.GetFiles(parts,"*"+Suffix).Length:0;
    }
    static long Size(string run)
    {
        long all=0;
        var parts=new DirectoryInfo(Path.Combine(Mod(run),"parts"));
        if(parts.Exists) foreach(var file in parts.GetFiles("*"+Suffix)) all+=file.Length;
        return all;
    }
    // The revision the pictures come from; 0: none there, or one that is no longer good.
    static int From(string run)
    {
        string[] made=File.Exists(Made(run))?File.ReadAllLines(Made(run)):new string[0];
        int n;
        return made.Length>0 && made[0].StartsWith("revision ",StringComparison.Ordinal) && Int32.TryParse(made[0].Substring(9),out n) && n>=Oldest?n:0;
    }
    static string Hash(byte[] b) { using(var sha=System.Security.Cryptography.SHA256.Create()) return BitConverter.ToString(sha.ComputeHash(b),0,16).Replace("-",""); }
    // Which of these copies have to go after an update: those without a note, and those whose own file in the game is another one now.
    static List<string> Changed(string[] names,string[] notes,Func<string,string> now)
    {
        var from=new Dictionary<string,string>();
        foreach(string line in notes){ string[] word=line.Split(' ');if(word.Length==2) from[word[0]]=word[1]; }  // the last one counts
        var gone=new List<string>();
        foreach(string name in names) if(!from.ContainsKey(name) || now(name)!=from[name]) gone.Add(name);
        return gone;
    }
    // Made by a good revision, from the files the game has now; without a known game folder only the revision counts.
    static bool Fits(string run)
    {
        string[] made=File.Exists(Made(run))?File.ReadAllLines(Made(run)):new string[0];
        if(From(run)==0) return false;
        string now=Version(run);
        return now=="" || made.Length<2 || made[1]=="game "+now;
    }
    // GameData.Stamp, asked again only when one of the four index files has another time. "": no game folder there.
    static string versionOf, versionIs="";
    static string Version(string run)
    {
        string game=Path.GetFullPath(Path.Combine(run,"..","..","Game")), now=game;
        for(int i=0;i<4;++i) now+=" "+File.GetLastWriteTimeUtc(Path.Combine(game,"Data"+i+".bhd")).Ticks;
        if(versionOf!=now){
            try { versionIs=Directory.Exists(game)?GameData.Stamp(game):""; } catch(GameData.Failure) { versionIs=""; }
            versionOf=now;
        }
        return versionIs;
    }
    // The profile for this session. Never stops a launch.
    public static string Profile(string run)
    {
        ActivePack="";
        string plain=Path.Combine(run,"offline.me3"), larger=Path.Combine(run,"offline-hd.me3"), why;
        try {
            string asked=Environment.GetEnvironmentVariable("AC6VR_HD_TEXTURES");
            bool test=asked!=null && System.Text.RegularExpressions.Regex.IsMatch(asked,"^test-[a-z0-9]{1,20}$");
            bool wanted=asked!="0" && On(run), on=test || asked=="1" || wanted && !HeldBack;
            string pack=test?asked:"mod";
            string packed=Path.Combine(Folder(run),pack,"parts");
            int count=!on?0:pack=="mod"?Count(run):Directory.Exists(packed)?Directory.GetFiles(packed,"*"+Suffix).Length:0;
            long room=on && count>0?Room():0;
            if(!on) why=wanted?"not used: held back in this version":"off";
            else if(count==0) why="none made";
            else if(File.Exists(Ran(run)) && asked!="1" && pack=="mod") why="not used: graphics memory ran short last time";
            else if(room>0 && room<Needed(run) && asked!="1" && pack=="mod") why="not used: "+(room>>20)+" MB of graphics memory for the game, "+(Needed(run)>>20)+" wanted";
            else {
                // A marker for vram_watch. Do not let the game loader see the
                // cache as a package. It always opens the original BND and TPF.
                File.WriteAllText(larger,File.ReadAllText(plain).Replace("\r","").Trim()+"\n\n# AC6VRHD3 path = 'hdtex/"+pack+"'\n",new UTF8Encoding(false));
                ActivePack=pack;
                Note(run,"used: "+pack+", "+count+" parts, "+(room>>20)+" MB of graphics memory for the game");
                return larger;
            }
        } catch(Exception e) { why="not used: "+e.Message; }
        try { File.Delete(larger); } catch {}
        Note(run,why);
        return plain;
    }
    static void Note(string run,string text)
    {
        try { File.WriteAllText(Path.Combine(run,"addons","hd-textures.log"),DateTime.Now.ToString("s")+" "+text+"\r\n",Encoding.UTF8); } catch {}
    }

    // What Windows would let a new program have on the largest graphics card. 0: unknown.
    [DllImport("dxgi.dll")] static extern int CreateDXGIFactory1(ref Guid id,out IntPtr factory);
    [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate int EnumAdapters1(IntPtr self,uint index,out IntPtr adapter);
    [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate int GetDesc1(IntPtr self,[Out] byte[] about);
    [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate int QueryVideoMemoryInfo(IntPtr self,uint node,int group,[Out] ulong[] info);
    static T Method<T>(IntPtr self,int slot) where T:class
    {
        IntPtr table=Marshal.ReadIntPtr(self);
        return (T)(object)Marshal.GetDelegateForFunctionPointer(Marshal.ReadIntPtr(table,slot*IntPtr.Size),typeof(T));
    }
    // The card texconv has to use, as DXGI counts them: on a laptop the first one is often the small one inside the processor.
    // waifu2x picks a real graphics card by itself.
    static int strongest;
    public static long Room()
    {
        long best=0, most=0;
        Guid factory1=new Guid("770aae78-f26f-4dba-a829-253c83d1b387"), adapter3=new Guid("645967A4-1392-4310-A798-8053CE3E93FD");
        IntPtr factory;
        try { if(CreateDXGIFactory1(ref factory1,out factory)<0) return 0; } catch(DllNotFoundException) { return 0; }
        try {
            for(uint i=0;i<16;++i){
                IntPtr adapter, third;
                if(Method<EnumAdapters1>(factory,12)(factory,i,out adapter)<0) break;
                var about=new byte[312]; // DXGI_ADAPTER_DESC1: its own memory at 272, flags at 304
                Method<GetDesc1>(adapter,10)(adapter,about);
                long own=BitConverter.ToInt64(about,272);
                bool software=(BitConverter.ToUInt32(about,304) & 2)!=0; // counts the PC's main memory as its own
                if(!software && own>most){ most=own;strongest=(int)i; }
                if(!software && Marshal.QueryInterface(adapter,ref adapter3,out third)>=0){
                    var info=new ulong[4]; // budget, usage, available for reservation, reservation
                    if(Method<QueryVideoMemoryInfo>(third,14)(third,0,0,info)>=0) best=Math.Max(best,Math.Min(own,(long)info[0]));
                    Marshal.Release(third);
                }
                Marshal.Release(adapter);
            }
        } finally { Marshal.Release(factory); }
        return best;
    }

    // ---- making them
    // AC6VR.exe --hd-make   makes what is missing, with the least important process priority, and says how far it is in
    //                       hdtex/progress.txt: "<done> <all> <name>", at the end "ready <all>", "stopped <done> <all> asked|game"
    //                       or "error <GameData.Fault> <bytes needed> <file>". Timing on line two while running,
    //                       typed diagnostics after an error. Exit 5 if Hold cannot even save its denial marker.
    // AC6VR.exe --hd-remove deletes everything made. A file hdtex/stop.txt ends a run within a second; the next one goes on from there.
    //
    // The parts the own AC wore last come first (Worn), so a run of a minute or two already helps. AC6VR_HD_PARTS=worn
    // makes only those; names separated by commas make only the named ones.
    //
    // What becomes larger: the colour (_a) and the surface (_n: slope, roughness, metal) of up to 2048 pixels a side.
    //   colour          its brightness from waifu2x, its hue from the old picture (the parts are drawn in grey and
    //                   painted by the game; the model lays coloured seams along the edges), then moved back so that
    //                   every 2x2 block has exactly the old pixel's colour; its faintest grain is taken back (Calm) and
    //                   grey blocks are packed as grey (KeepGrey)
    //   everything else numbers for the shader, nothing may be invented there: Lanczos, held inside the range of the old
    //                   neighbours, every 2x2 block keeps the old value
    //   _3m             the paint areas: the same few colours, their borders drawn finer (Finer)
    //   lamps and everything small stay as they are
    // The old pictures stay below the new one as its smaller steps, byte for byte: from further away nothing changes.
    const int Side=2048, Batch=6;
    const string Tools="bin";
    // The two programs and the model are run only when they are exactly these files (the ones the EDF6 VR mod uses).
    static readonly string[,] Known={
        {"waifu2x/waifu2x-ncnn-vulkan.exe","7ef2efc4c54e1a963046b3a9b0aee6bca5b1487a7c907373035a10f4187a733d"},
        {"waifu2x/vcomp140.dll","55aba23cdcd6484fbb06f4155b8ca75adfce7a881f10afd0c49457165e677164"},
        {"waifu2x/models-upconv_7_photo/noise0_scale2.0x_model.bin","fbfc8d57e4333748c9c6db2ec4d5454c98cd1c6aa53289f2989c3bdb4e84b673"},
        {"waifu2x/models-upconv_7_photo/noise0_scale2.0x_model.param","66da0db6342450b9c9c5dd1a05d20245bec4dca7878b8b57ca7bcfc5be1807c9"},
        {"texconv.exe","dcfdec10244e02cf5037fba089c55fb7e1326b1c8181742d77d15fa5cb5eef06"}};
    internal static bool KnownTool(string name)
    {
        for(int i=0;i<Known.GetLength(0);++i) if(name==Known[i,0]) return true;
        return false;
    }
    static void Check(string bin)
    {
        using(var sha=System.Security.Cryptography.SHA256.Create()) for(int i=0;i<Known.GetLength(0);++i){
            string file=Path.Combine(bin,Known[i,0].Replace('/','\\'));
            if(!File.Exists(file)) throw new GameData.Failure(GameData.Fault.Tools,Known[i,0]);
            if(BitConverter.ToString(sha.ComputeHash(File.ReadAllBytes(file))).Replace("-","").ToLowerInvariant()!=Known[i,1]) throw new GameData.Failure(GameData.Fault.Tools,Known[i,0],new InvalidDataException("not the known file"));
        }
    }
    static string[] Wanted(byte[] index)
    {
        var there=new HashSet<ulong>();
        int buckets=BitConverter.ToInt32(index,0x10), start=BitConverter.ToInt32(index,0x14);
        for(int k=0;k<buckets;++k){
            int n=BitConverter.ToInt32(index,start+8*k), at=BitConverter.ToInt32(index,start+8*k+4);
            for(int j=0;j<n;++j) there.Add(BitConverter.ToUInt64(index,at+40*j));
        }
        var names=new List<string>();
        // All parts of an AC, in the order they are made: head, arms, legs, weapons, core, booster (the worn ones go before, First).
        foreach(string kind in new[]{"hd_m_{0:0000}.partsbnd.dcx","am_m_{0:0000}.partsbnd.dcx","lg_m_{0:0000}.partsbnd.dcx","wp_{0:0000}.tpf.dcx","bd_m_{0:0000}.partsbnd.dcx","bs_a_{0:0000}.partsbnd.dcx"})
            for(int i=0;i<10000;++i){
                string name=String.Format(kind,i);
                ulong h=0;
                unchecked { foreach(char c in "/parts/"+name) h=h*0x85+c; }
                if(there.Contains(h)) names.Add(name);
            }
        return names.ToArray();
    }
    // The files of the parts the own AC wore last, from the add-on's log line "Own parts: HD_M_1080 ... WP_L_1820 ...".
    static string[] Worn(string log)
    {
        var files=new List<string>();
        int at=log.LastIndexOf("Own parts: ",StringComparison.Ordinal);
        if(at<0) return files.ToArray();
        foreach(string name in log.Substring(at+11).Split('\r','\n')[0].Split(' ')){
            if(name.Length!=9 || name.IndexOfAny(Path.GetInvalidFileNameChars())>=0) continue;
            string low=name.ToLowerInvariant();
            if(low=="wp_a_9900") continue;  // an empty place for a weapon
            string file=low.StartsWith("wp_",StringComparison.Ordinal)?"wp_"+low.Substring(5)+".tpf.dcx":low+".partsbnd.dcx";
            if(!files.Contains(file)) files.Add(file);
        }
        return files.ToArray();
    }
    static string[] First(string[] all,string[] worn)
    {
        var names=new List<string>();
        foreach(string name in worn) if(Array.IndexOf(all,name)>=0) names.Add(name);
        foreach(string name in all) if(!names.Contains(name)) names.Add(name);
        return names.ToArray();
    }
    static string Log(string run)
    {
        try { using(var f=new StreamReader(new FileStream(Path.Combine(run,"addons","AC6VR.log"),FileMode.Open,FileAccess.Read,FileShare.ReadWrite))) return f.ReadToEnd(); }
        catch(IOException) { return ""; }
    }
    sealed class Picture
    {
        public string Name;
        public byte[] Old;                  // the DDS file
        public int Width, Height, Mips, Kind;
        public bool Colour;
        public byte[] Pixels, Top;          // the old first step as RGBA; the new one as BC7
    }
    sealed class Pack
    {
        public int At, Size, Slot;          // where the TPF lies in the file, and the BND4 entry that says so (-1: the file is the TPF)
        public List<Picture> Pictures=new List<Picture>();
    }
    static byte[] Slice(byte[] b,int at,int n) { var r=new byte[n];Buffer.BlockCopy(b,at,r,0,n);return r; }
    static string Text(byte[] b,int at)
    {
        int end=at;
        while(b[end]!=0 || b[end+1]!=0) end+=2;
        return Encoding.Unicode.GetString(b,at,end-at);
    }
    static List<Pack> Packs(byte[] b,int length)
    {
        var all=new List<Pack>();
        string magic=Encoding.ASCII.GetString(b,0,4);
        if(magic=="TPF\0") all.Add(new Pack{At=0,Size=length,Slot=-1});
        else if(magic=="BND4"){
            int n=BitConverter.ToInt32(b,12);
            long head=BitConverter.ToInt64(b,0x20);
            for(int i=0;i<n;++i){
                int q=(int)(0x40+i*head), at=BitConverter.ToInt32(b,q+24), size=(int)BitConverter.ToInt64(b,q+8);
                if(size>16 && Encoding.ASCII.GetString(b,at,4)=="TPF\0") all.Add(new Pack{At=at,Size=size,Slot=i});
            }
        } else throw new InvalidDataException("not a part");
        foreach(var pack in all){
            int count=BitConverter.ToInt32(b,pack.At+8);
            if(b[pack.At+14]!=1) throw new InvalidDataException("TPF names");
            for(int i=0;i<count;++i){
                int q=pack.At+16+20*i;
                var p=new Picture{Name=Text(b,pack.At+BitConverter.ToInt32(b,q+12)),Old=Slice(b,pack.At+BitConverter.ToInt32(b,q),BitConverter.ToInt32(b,q+4))};
                p.Height=BitConverter.ToInt32(p.Old,12);p.Width=BitConverter.ToInt32(p.Old,16);p.Mips=BitConverter.ToInt32(p.Old,28);
                bool modern=Encoding.ASCII.GetString(p.Old,84,4)=="DX10";
                p.Kind=modern && BitConverter.ToInt32(p.Old,140)==1?BitConverter.ToInt32(p.Old,128):0;
                p.Colour=p.Name.EndsWith("_a",StringComparison.OrdinalIgnoreCase);
                pack.Pictures.Add(p);
            }
        }
        return all;
    }
    static bool Doubles(Picture p)
    {
        bool sides=p.Width>=256 && p.Height>=256 && p.Width<=Side && p.Height<=Side && (p.Width & p.Width-1)==0 && (p.Height & p.Height-1)==0;
        return sides && (p.Colour?p.Kind==99:p.Kind==98 && (p.Name.EndsWith("_n",StringComparison.OrdinalIgnoreCase) || Paint(p)));
    }
    static byte[] Plain(string game,byte[] raw,out int length)
    {
        length=GameData.Big(raw,28);
        if(Encoding.ASCII.GetString(raw,40,4)!="DFLT") return GameData.Unpack(game,raw);
        var plain=new byte[length];
        using(var z=new DeflateStream(new MemoryStream(raw,78,GameData.Big(raw,32)-2),CompressionMode.Decompress))
            for(int got=0;got<length;){
                int n=z.Read(plain,got,length-got);
                if(n<=0) throw new EndOfStreamException("DFLT");
                got+=n;
            }
        return plain;
    }
    // One step of a BC7 picture as RGBA.
    static byte[] Decode(byte[] b,int at,int w,int h)
    {
        var o=new byte[4*w*h];
        Parallel.For(0,h/4,by=>{
            var rgba=new int[64];
            for(int bx=0;bx<w/4;++bx){
                GameData.Block(b,at+16*(by*(w/4)+bx),rgba);
                for(int i=0;i<64;++i) o[4*((4*by+i/16)*w+4*bx+i/4%4)+i%4]=(byte)rgba[i];
            }
        });
        return o;
    }
    static float[] Double(float[] a,int w,int h)
    {
        var k=new float[2][];
        for(int phase=0;phase<2;++phase){
            k[phase]=new float[7];
            double sum=0;
            var raw=new double[7];
            for(int i=0;i<7;++i){
                double t=Math.PI*Math.Abs(i-3-(phase==0?-.25:.25));
                raw[i]=t<3*Math.PI?Math.Sin(t)/t*Math.Sin(t/3)/(t/3):0;
                sum+=raw[i];
            }
            for(int i=0;i<7;++i) k[phase][i]=(float)(raw[i]/sum);
        }
        var x=new float[2*w*h];                     // the pictures repeat, so an edge goes on at the other side
        Parallel.For(0,h,y=>{
            for(int i=0;i<2*w;++i){
                float v=0;
                float[] q=k[i & 1];
                for(int o=0;o<7;++o) v+=q[o]*a[y*w+(i/2+o-3 & w-1)];
                x[y*2*w+i]=v;
            }
        });
        var r=new float[4*w*h];
        Parallel.For(0,2*h,y=>{
            float[] q=k[y & 1];
            for(int o=0;o<7;++o){
                int from=(y/2+o-3 & h-1)*2*w;
                float f=q[o];
                for(int i=0;i<2*w;++i) r[y*2*w+i]+=f*x[from+i];
            }
        });
        return r;
    }
    static float[] Channel(byte[] rgba,int c)
    {
        var a=new float[rgba.Length/4];
        for(int i=0;i<a.Length;++i) a[i]=rgba[4*i+c];
        return a;
    }
    static float[] Light(byte[] rgba)
    {
        var a=new float[rgba.Length/4];
        for(int i=0;i<a.Length;++i) a[i]=(rgba[4*i]+rgba[4*i+1]+rgba[4*i+2])/3f;
        return a;
    }
    // How far each 2x2 block of the large picture is from the old pixel.
    static float[] Rest(float[] big,float[] old,int w,int h)
    {
        var d=new float[w*h];
        Parallel.For(0,h,y=>{
            for(int x=0;x<w;++x){
                int i=2*y*2*w+2*x;
                d[y*w+x]=old[y*w+x]-(big[i]+big[i+1]+big[i+2*w]+big[i+2*w+1])*.25f;
            }
        });
        return d;
    }
    static float[] Numbers(float[] old,int w,int h)
    {
        float[] big=Double(old,w,h);
        for(int round=0;round<3;++round){
            float[] rest=Rest(big,old,w,h);
            Parallel.For(0,h,y=>{
                for(int x=0;x<w;++x){
                    float lo=255, hi=0;
                    for(int j=-1;j<2;++j) for(int i=-1;i<2;++i){
                        float v=old[(y+j & h-1)*w+(x+i & w-1)];
                        if(v<lo) lo=v;
                        if(v>hi) hi=v;
                    }
                    for(int j=0;j<2;++j) for(int i=0;i<2;++i){
                        int at=(2*y+j)*2*w+2*x+i;
                        big[at]=Math.Min(hi,Math.Max(lo,big[at]+rest[y*w+x]));
                    }
                }
            });
        }
        return big;
    }
    // Twice the size as the card itself stretches a picture (bilinear).
    static float[] Stretch(float[] a,int w,int h)
    {
        var r=new float[4*w*h];
        Parallel.For(0,2*h,y=>{
            int near=(y>>1)*w, far=((y>>1)+((y & 1)==0?-1:1) & h-1)*w;
            for(int x=0;x<2*w;++x){
                int i=x>>1, j=i+((x & 1)==0?-1:1) & w-1;
                r[y*2*w+x]=.5625f*a[near+i]+.1875f*(a[near+j]+a[far+i])+.0625f*a[far+j];
            }
        });
        return r;
    }
    // The old pictures have a faint grain, one or two of 255 from pixel to pixel. Stretched by the card it all but goes;
    // drawn at twice the size it shows on a plain plate as a fine slanting lattice. So where nothing within two pixels
    // differs from the stretched picture by more than 2, that one is taken; from 5 on the new one is; between, some of each.
    const float Grain=2, Drawn=5;
    static void Calm(float[][] big,byte[] old,int w,int h)
    {
        int W=2*w, H=2*h;
        var flat=new float[3][];
        for(int c=0;c<3;++c) flat[c]=Stretch(Channel(old,c),w,h);
        var off=new float[W*H];
        Parallel.For(0,H,y=>{ for(int i=y*W;i<(y+1)*W;++i) off[i]=Math.Abs(big[0][i]+big[1][i]+big[2][i]-flat[0][i]-flat[1][i]-flat[2][i])/3; });
        var most=new float[W*H];                    // the largest within two pixels, along the rows first
        Parallel.For(0,H,y=>{ for(int x=0;x<W;++x){ float m=0;for(int o=-2;o<3;++o) m=Math.Max(m,off[y*W+(x+o & W-1)]);most[y*W+x]=m; } });
        Parallel.For(0,H,y=>{
            for(int x=0;x<W;++x){
                float m=0;
                for(int o=-2;o<3;++o) m=Math.Max(m,most[(y+o & H-1)*W+x]);
                if(m>=Drawn) continue;
                float k=Math.Max(0,(m-Grain)/(Drawn-Grain));
                k=k*k*(3-2*k);
                for(int c=0;c<3;++c) big[c][y*W+x]=flat[c][y*W+x]+k*(big[c][y*W+x]-flat[c][y*W+x]);
            }
        });
    }
    static void Enlarge(Picture p,string drawn,string to)
    {
        int w=p.Width, h=p.Height;
        var o=new byte[16*w*h];
        if(Paint(p)){
            var px=new int[w*h];
            for(int i=0;i<px.Length;++i) px[i]=p.Pixels[4*i]<<16 | p.Pixels[4*i+1]<<8 | p.Pixels[4*i+2];
            int[] finer=Finer(px,w,h);
            if(finer==null) return;         // no file: the picture stays as it is
            for(int i=0;i<finer.Length;++i){ int at=i/(2*w)/2*w+i%(2*w)/2, c=finer[i];o[4*i]=(byte)(c>>16);o[4*i+1]=(byte)(c>>8);o[4*i+2]=(byte)c;o[4*i+3]=p.Pixels[4*at+3]; }
            Dds(to,o,2*w,2*h);
            return;
        }
        byte[] rgb=p.Colour?ReadPng(drawn,2*w,2*h):null;
        float[] light=rgb!=null?Light(rgb):null, was=rgb!=null?Light(p.Pixels):null;
        var all=new float[4][];
        for(int c=0;c<4;++c){
            float[] old=Channel(p.Pixels,c), big;
            if(rgb!=null && c<3){
                var hue=new float[w*h];
                for(int i=0;i<hue.Length;++i) hue[i]=old[i]-was[i];
                big=Double(hue,w,h);
                for(int i=0;i<big.Length;++i) big[i]+=light[i];
                float[] rest=Double(Rest(big,old,w,h),w,h);
                for(int i=0;i<big.Length;++i) big[i]+=rest[i];
            } else big=Numbers(old,w,h);
            all[c]=big;
        }
        if(rgb!=null) Calm(all,p.Pixels,w,h);
        for(int c=0;c<4;++c){
            int channel=c;
            float[] big=all[c];
            Parallel.For(0,2*h,y=>{ for(int i=y*2*w;i<(y+1)*2*w;++i) o[4*i+channel]=(byte)Math.Min(255,Math.Max(0,big[i]+.5f)); });
        }
        Dds(to,o,2*w,2*h);
    }
    static void Dds(string to,byte[] rgba,int w,int h)
    {
        var head=new byte[148];
        Encoding.ASCII.GetBytes("DDS ").CopyTo(head,0);
        foreach(var v in new[]{new[]{4,124},new[]{8,0x100f},new[]{12,h},new[]{16,w},new[]{20,4*w},new[]{28,1},new[]{76,32},new[]{80,4},
                               new[]{108,0x1000},new[]{128,28},new[]{132,3},new[]{140,1}}) BitConverter.GetBytes(v[1]).CopyTo(head,v[0]);
        Encoding.ASCII.GetBytes("DX10").CopyTo(head,84);
        using(var f=File.Create(to)){ f.Write(head,0,148);f.Write(rgba,0,rgba.Length); }
    }
    static void WritePng(string path,byte[] rgba,int w,int h)
    {
        using(var map=new Bitmap(w,h,PixelFormat.Format24bppRgb)){
            var d=map.LockBits(new Rectangle(0,0,w,h),ImageLockMode.WriteOnly,PixelFormat.Format24bppRgb);
            var row=new byte[3*w];
            for(int y=0;y<h;++y){
                for(int x=0;x<w;++x) for(int c=0;c<3;++c) row[3*x+c]=rgba[4*(y*w+x)+2-c];
                Marshal.Copy(row,0,IntPtr.Add(d.Scan0,y*d.Stride),row.Length);
            }
            map.UnlockBits(d);
            map.Save(path,ImageFormat.Png);
        }
    }
    static byte[] ReadPng(string path,int w,int h)
    {
        using(var map=new Bitmap(path)){
            if(map.Width!=w || map.Height!=h) throw new InvalidDataException("enlarged to a wrong size");
            var o=new byte[4*w*h];
            var d=map.LockBits(new Rectangle(0,0,w,h),ImageLockMode.ReadOnly,PixelFormat.Format24bppRgb);
            var row=new byte[3*w];
            for(int y=0;y<h;++y){
                Marshal.Copy(IntPtr.Add(d.Scan0,y*d.Stride),row,0,row.Length);
                for(int x=0;x<w;++x) for(int c=0;c<3;++c) o[4*(y*w+x)+2-c]=row[3*x+c];
            }
            map.UnlockBits(d);
            return o;
        }
    }
    // ---- grey blocks of the colour picture
    // texconv lets red, green and blue part a little where that saves something in the wear (alpha). On a grey plate it shows
    // as pale green and pink squares, up to 17 of 255. Here the three are one number, so grey stays grey: BC7 mode 6 (grey and
    // wear on one line, 16 steps) or 5 (each on its own, 4 steps), whichever is nearer. Coloured blocks keep texconv's.
    static readonly int[] Steps16={0,4,9,13,17,21,26,30,34,38,43,47,51,55,60,64}, Steps4={0,21,43,64};
    struct Bits
    {
        ulong low, high;
        int at;
        public void Put(int v,int n)
        {
            if(at<64){ low|=(ulong)v<<at;if(at+n>64) high|=(ulong)v>>(64-at); } else high|=(ulong)v<<(at-64);
            at+=n;
        }
        public void Write(byte[] o,int to) { for(int i=0;i<8;++i){ o[to+i]=(byte)(low>>8*i);o[to+8+i]=(byte)(high>>8*i); } }
    }
    static int Mix(int a,int b,int w) { return ((64-w)*a+w*b+32)>>6; }
    // The ends that fit x best when point i lies at step at[i].
    static void Refit(int[] x,int[] at,int[] steps,ref double lo,ref double hi)
    {
        double aa=0, ab=0, bb=0, ax=0, bx=0;
        for(int i=0;i<16;++i){ double w=steps[at[i]]/64.0, v=1-w;aa+=v*v;ab+=v*w;bb+=w*w;ax+=v*x[i];bx+=w*x[i]; }
        double d=aa*bb-ab*ab;
        if(d<1e-6) return;
        lo=Math.Min(255,Math.Max(0,(ax*bb-bx*ab)/d));
        hi=Math.Min(255,Math.Max(0,(bx*aa-ax*ab)/d));
    }
    // One number per point with two ends and four steps: 7 bits (grey) or 8 (wear). Gives the error.
    static int Line(int[] x,int bits,int[] at,int[] ends)
    {
        double lo=255, hi=0;
        foreach(int v in x){ lo=Math.Min(lo,v);hi=Math.Max(hi,v); }
        int best=Int32.MaxValue;
        var now=new int[16];
        for(int round=0;round<3 && best>0;++round){
            int a=bits==8?(int)(lo+.5):(int)(lo*127/255+.5), b=bits==8?(int)(hi+.5):(int)(hi*127/255+.5);
            int p=bits==8?a:a<<1 | a>>6, q=bits==8?b:b<<1 | b>>6, error=0;
            for(int i=0;i<16;++i){
                int least=Int32.MaxValue;
                for(int k=0;k<4;++k){ int d=Mix(p,q,Steps4[k])-x[i];if(d*d<least){ least=d*d;now[i]=k; } }
                error+=least;
            }
            if(error<best){ best=error;now.CopyTo(at,0);ends[0]=a;ends[1]=b; }
            Refit(x,now,Steps4,ref lo,ref hi);
        }
        return best;
    }
    const int GreyWeight=3;             // an error in the grey is one in red, green and blue
    // Both numbers on one line with 16 steps; ends: grey, wear (7 bits each) and the last bit they share, for each end.
    static int Together(int[] grey,int[] wear,int[] at,int[] ends)
    {
        double gm=0, wm=0, gg=0, gw=0, ww=0, root=Math.Sqrt(GreyWeight);
        for(int i=0;i<16;++i){ gm+=grey[i]*root/16;wm+=wear[i]/16.0; }
        for(int i=0;i<16;++i){ double g=grey[i]*root-gm, w=wear[i]-wm;gg+=g*g;gw+=g*w;ww+=w*w; }
        double turn=.5*Math.Atan2(2*gw,gg-ww), x=Math.Cos(turn), y=Math.Sin(turn), lo=0, hi=0;
        for(int i=0;i<16;++i){ double t=(grey[i]*root-gm)*x+(wear[i]-wm)*y;lo=Math.Min(lo,t);hi=Math.Max(hi,t); }
        var end=new[]{(gm+lo*x)/root,wm+lo*y,(gm+hi*x)/root,wm+hi*y};
        int best=Int32.MaxValue;
        var now=new int[16];
        var q=new int[6];
        for(int round=0;round<3 && best>0;++round){
            for(int e=0;e<2;++e){
                double least=1e30, g=Math.Min(255,Math.Max(0,end[2*e])), w=Math.Min(255,Math.Max(0,end[2*e+1]));
                for(int p=0;p<2;++p){
                    int a=Math.Min(127,Math.Max(0,(int)Math.Round((g-p)/2))), b=Math.Min(127,Math.Max(0,(int)Math.Round((w-p)/2)));
                    double da=2*a+p-g, db=2*b+p-w, d=GreyWeight*da*da+db*db;
                    if(d<least){ least=d;q[3*e]=a;q[3*e+1]=b;q[3*e+2]=p; }
                }
            }
            int g0=2*q[0]+q[2], w0=2*q[1]+q[2], g1=2*q[3]+q[5], w1=2*q[4]+q[5], error=0;
            for(int i=0;i<16;++i){
                int least=Int32.MaxValue;
                for(int k=0;k<16;++k){
                    int a=Mix(g0,g1,Steps16[k])-grey[i], b=Mix(w0,w1,Steps16[k])-wear[i], d=GreyWeight*a*a+b*b;
                    if(d<least){ least=d;now[i]=k; }
                }
                error+=least;
            }
            if(error<best){ best=error;now.CopyTo(at,0);q.CopyTo(ends,0); }
            Refit(grey,now,Steps16,ref end[0],ref end[2]);
            Refit(wear,now,Steps16,ref end[1],ref end[3]);
        }
        return best;
    }
    static void GreyBlock(int[] grey,int[] wear,byte[] o,int to)
    {
        int[] one=new int[16], ends=new int[6], g=new int[16], w=new int[16], ge=new int[2], we=new int[2];
        int together=Together(grey,wear,one,ends), apart=together==0?1:GreyWeight*Line(grey,7,g,ge)+Line(wear,8,w,we);
        var b=new Bits();
        if(together<=apart){
            bool turn=one[0]>7;         // the first index has no top bit
            int p=turn?3:0, q=3-p;
            b.Put(64,7);
            for(int c=0;c<3;++c){ b.Put(ends[p],7);b.Put(ends[q],7); }
            b.Put(ends[p+1],7);b.Put(ends[q+1],7);b.Put(ends[p+2],1);b.Put(ends[q+2],1);
            for(int i=0;i<16;++i) b.Put(turn?15-one[i]:one[i],i==0?3:4);
        } else {
            bool gt=g[0]>1, wt=w[0]>1;
            b.Put(32,6);b.Put(0,2);
            for(int c=0;c<3;++c){ b.Put(ge[gt?1:0],7);b.Put(ge[gt?0:1],7); }
            b.Put(we[wt?1:0],8);b.Put(we[wt?0:1],8);
            for(int i=0;i<16;++i) b.Put(gt?3-g[i]:g[i],i==0?1:2);
            for(int i=0;i<16;++i) b.Put(wt?3-w[i]:w[i],i==0?1:2);
        }
        b.Write(o,to);
    }
    // rgba: the large picture as it should be; top: texconv's blocks of it. Gives how many were replaced.
    internal static int KeepGrey(byte[] rgba,int from,int w,int h,byte[] top)
    {
        int done=0;
        Parallel.For(0,h/4,by=>{
            int[] grey=new int[16], wear=new int[16];
            int here=0;
            for(int bx=0;bx<w/4;++bx){
                bool plain=true;
                for(int i=0;i<16 && plain;++i){
                    int at=from+4*((4*by+i/4)*w+4*bx+i%4), r=rgba[at], g=rgba[at+1], b=rgba[at+2];
                    plain=Math.Max(r,Math.Max(g,b))-Math.Min(r,Math.Min(g,b))<=4;
                    grey[i]=(r+g+b+1)/3;
                    wear[i]=rgba[at+3];
                }
                if(!plain) continue;
                GreyBlock(grey,wear,top,16*(by*(w/4)+bx));
                ++here;
            }
            System.Threading.Interlocked.Add(ref done,here);
        });
        return done;
    }
    // A card in trouble gives black or half empty pictures without an error (seen in EDF6 VR). Every eighth row of
    // blocks is read back and must average to the old pixels.
    static bool Sound(Picture p,byte[] top)
    {
        int w=p.Width/2, rows=p.Height/2, bad=0, all=0;    // blocks of the new step
        long off=0;
        var rgba=new int[64];
        for(int by=0;by<rows;by+=8) for(int bx=0;bx<w;++bx){
            GameData.Block(top,16*(by*w+bx),rgba);
            int worst=0;
            for(int q=0;q<4;++q) for(int c=0;c<4;++c){
                int i=4*(q/2*8+q%2*2)+c;
                int mean=(rgba[i]+rgba[i+4]+rgba[i+16]+rgba[i+20]+2)/4, old=p.Pixels[4*((2*by+q/2)*p.Width+2*bx+q%2)+c];
                worst=Math.Max(worst,Math.Abs(mean-old));
                off+=Math.Abs(mean-old);
            }
            if(worst>40) ++bad;
            ++all;
        }
        return off<=3L*16*all && bad<=all/50;
    }
    // The same for paint areas, whose borders move: against what was asked for.
    static bool Kept(byte[] asked,int from,int w,int h,byte[] top)
    {
        int bad=0, all=0;
        var rgba=new int[64];
        for(int by=0;by<h/4;by+=8) for(int bx=0;bx<w/4;++bx){
            GameData.Block(top,16*(by*(w/4)+bx),rgba);
            int worst=0;
            for(int i=0;i<64;++i) worst=Math.Max(worst,Math.Abs(rgba[i]-asked[from+4*((4*by+i/16)*w+4*bx+i/4%4)+i%4]));
            if(worst>16) ++bad;
            ++all;
        }
        return bad<=all/50;
    }
    // ---- the paint areas (_3m): a few colours that only say which paint goes where
    // Doubled, only their borders are drawn finer. In the game's own picture a border is one old pixel wide: hard, or with an
    // in-between colour that says how far each area reaches into that pixel. A new pixel takes the area that weighs most
    // around it (Gaussian, 1.2 old pixels) out of those the old pixels at that corner have, and its border is half an old
    // pixel wide. Where an old pixel would turn into another area altogether it stays, so thin lines are not lost.
    const float Spread=1.2f;
    static bool Paint(Picture p) { return p.Name.EndsWith("_3m",StringComparison.OrdinalIgnoreCase); }
    static bool Areas(Picture p)            // the usual ones, as BC1; ten of the game's are BC7 and go the way of the other pictures (Doubles)
    {
        return Paint(p) && Encoding.ASCII.GetString(p.Old,84,4)=="DXT1" &&
               p.Width>=256 && p.Height>=256 && p.Width<=Side && p.Height<=Side && (p.Width & p.Width-1)==0 && (p.Height & p.Height-1)==0;
    }
    static int Wide5(int v) { return v<<3 | v>>2; }
    static int Wide6(int v) { return v<<2 | v>>4; }
    // The four colours of a BC1 block, 0xRRGGBB. Always the opaque kind: the game's pictures and the ones made here have no other.
    static void Ends(int a,int b,int[] four)
    {
        int r0=Wide5(a>>11), g0=Wide6(a>>5 & 63), b0=Wide5(a & 31), r1=Wide5(b>>11), g1=Wide6(b>>5 & 63), b1=Wide5(b & 31);
        four[0]=r0<<16 | g0<<8 | b0;
        four[1]=r1<<16 | g1<<8 | b1;
        four[2]=(2*r0+r1)/3<<16 | (2*g0+g1)/3<<8 | (2*b0+b1)/3;
        four[3]=(r0+2*r1)/3<<16 | (g0+2*g1)/3<<8 | (b0+2*b1)/3;
    }
    static int[] DecodeAreas(byte[] b,int at,int w,int h)
    {
        var o=new int[w*h];
        Parallel.For(0,h/4,by=>{
            var four=new int[4];
            for(int bx=0;bx<w/4;++bx){
                int q=at+8*(by*(w/4)+bx), e0=BitConverter.ToUInt16(b,q), e1=BitConverter.ToUInt16(b,q+2);
                Ends(e0,e1,four);
                if(e0<=e1){ // three colours and black
                    int half=0;
                    for(int s=0;s<24;s+=8) half|=((four[0]>>s & 255)+(four[1]>>s & 255))/2<<s;
                    four[2]=half;four[3]=0;
                }
                uint bits=BitConverter.ToUInt32(b,q+4);
                for(int i=0;i<16;++i) o[(4*by+i/4)*w+4*bx+i%4]=four[bits>>2*i & 3];
            }
        });
        return o;
    }
    static int Apart(int a,int b)
    {
        return Math.Max(Math.Abs((a>>16)-(b>>16)),Math.Max(Math.Abs((a>>8 & 255)-(b>>8 & 255)),Math.Abs((a & 255)-(b & 255))));
    }
    // Every pixel's area. Colours within 8 of a frequent one are the same area (the format cannot hold them exactly).
    static byte[] Label(int[] px,List<int> main)
    {
        var count=new Dictionary<int,int>();
        foreach(int c in px){ int n;count.TryGetValue(c,out n);count[c]=n+1; }
        var colours=new List<int>(count.Keys);
        colours.Sort((x,y)=>count[x]!=count[y]?count[y].CompareTo(count[x]):x.CompareTo(y));
        var area=new Dictionary<int,byte>();
        foreach(int c in colours){
            int best=0, far=999;
            for(int i=0;i<main.Count;++i) if(Apart(c,main[i])<far){ far=Apart(c,main[i]);best=i; }
            if(main.Count==0 || far>8 && count[c]>=256){ if(main.Count==64) return null;best=main.Count;main.Add(c); }
            area[c]=(byte)best;
        }
        var o=new byte[px.Length];
        Parallel.For(0,px.Length/4096,k=>{ for(int i=4096*k;i<4096*(k+1);++i) o[i]=area[px[i]]; });
        return o;
    }
    static bool Border(byte[] a,int w,int h,int x,int y)
    {
        byte own=a[y*w+x];
        for(int j=-1;j<2;++j) for(int i=-1;i<2;++i) if(a[(y+j & h-1)*w+(x+i & w-1)]!=own) return true;
        return false;
    }
    static float Channel(int c,int s) { return c>>s & 255; }
    // Twice the size, 0xRRGGBB. Null: not a picture of areas after all.
    static int[] Finer(int[] px,int w,int h)
    {
        var main=new List<int>();
        byte[] first=Label(px,main);
        if(first==null) return null;
        int kinds=main.Count;
        var all=new int[kinds];
        var inner=new int[kinds];
        for(int y=0;y<h;++y) for(int x=0;x<w;++x){ int a=first[y*w+x];++all[a];if(!Border(first,w,h,x,y)) ++inner[a]; }
        var real=new bool[kinds];           // the others are in-between colours: they never fill a 3x3 square, or hardly ever
        bool any=false;
        for(int i=0;i<kinds;++i) any|=real[i]=inner[i]*50L>=all[i];
        if(!any) return null;
        var second=(byte[])first.Clone();
        var part=new float[w*h];            // how much of the pixel is the second area
        var label=(byte[])first.Clone();
        Parallel.For(0,h,y=>{
            var near=new List<int>();
            for(int x=0;x<w;++x){
                int at=y*w+x;
                if(real[label[at]]) continue;
                near.Clear();
                for(int j=-2;j<3;++j) for(int i=-2;i<3;++i){ int a=label[(y+j & h-1)*w+(x+i & w-1)];if(real[a] && !near.Contains(a)) near.Add(a); }
                int c=px[at], one=-1, two=-1;
                float least=float.MaxValue, share=0;
                for(int a=0;a<near.Count;++a) for(int b=a+1;b<near.Count;++b){
                    float dot=0, length=0, e=0;
                    for(int s=16;s>=0;s-=8){ float A=Channel(main[near[a]],s), d=Channel(main[near[b]],s)-A;dot+=(Channel(c,s)-A)*d;length+=d*d; }
                    float t=Math.Min(1,Math.Max(0,dot/length));
                    for(int s=16;s>=0;s-=8){ float A=Channel(main[near[a]],s), d=Channel(main[near[b]],s)-A;e=Math.Max(e,Math.Abs(Channel(c,s)-A-t*d)); }
                    if(e<least-1e-3f){ least=e;one=near[a];two=near[b];share=t; }
                }
                if(one<0 || least>16){
                    int far=999;
                    if(near.Count==0) for(int a=0;a<kinds;++a) if(real[a]) near.Add(a);
                    foreach(int a in near) if(Apart(main[a],c)<far){ far=Apart(main[a],c);one=a; }
                    two=one;share=0;
                }
                first[at]=(byte)one;second[at]=(byte)two;part[at]=share;
            }
        });
        var weights=new float[4][];         // for the four corners of an old pixel, the 7x7 old pixels around it
        for(int s=0;s<4;++s){
            weights[s]=new float[49];
            for(int j=-3;j<4;++j) for(int i=-3;i<4;++i){
                double dy=j-(s<2?-.25:.25), dx=i-(s%2==0?-.25:.25);
                weights[s][7*(j+3)+i+3]=(float)Math.Exp(-(dy*dy+dx*dx)/(2*Spread*Spread));
            }
        }
        var o=new int[4*w*h];
        Parallel.For(0,h,y=>{
            var weigh=new float[kinds];
            var made=new float[12];
            var near=new int[8];
            for(int x=0;x<w;++x){
                int at=y*w+x, c=px[at];
                for(int s=0;s<4;++s) o[(2*y+s/2)*2*w+2*x+s%2]=c;
                float t=part[at];
                if(t<=0 && !Border(first,w,h,x,y)) continue;
                int f=first[at], g=second[at];
                float moved=0;
                for(int s=0;s<4;++s){
                    int sy=s<2?-1:1, sx=s%2==0?-1:1;
                    Array.Clear(weigh,0,kinds);
                    for(int j=-3;j<4;++j) for(int i=-3;i<4;++i){
                        int q=(y+j & h-1)*w+(x+i & w-1);
                        float v=weights[s][7*(j+3)+i+3];
                        weigh[first[q]]+=(1-part[q])*v;
                        weigh[second[q]]+=part[q]*v;
                    }
                    for(int k=0;k<4;++k){ int q=(y+k/2*sy & h-1)*w+(x+k%2*sx & w-1);near[2*k]=first[q];near[2*k+1]=second[q]; }
                    int k1=near[0], k2=-1;
                    foreach(int k in near) if(weigh[k]>weigh[k1]) k1=k;
                    foreach(int k in near) if(k!=k1 && weigh[k]>0 && (k2<0 || weigh[k]>weigh[k2])) k2=k;
                    float own=1;
                    if(k2>=0) own=(float)Math.Round(3*Math.Min(1,Math.Max(0,.5f+2*Spread*2.5066f*(weigh[k1]/(weigh[k1]+weigh[k2])-.5f))))/3;
                    else k2=k1;
                    for(int n=0;n<3;++n){ float B=Channel(main[k2],16-8*n);made[3*s+n]=B+(Channel(main[k1],16-8*n)-B)*own; }
                    moved+=Math.Abs((k1==f?own:0)+(k2==f?1-own:0)-(1-t))/4;
                }
                var old=new float[3];
                float shift=0, most=0;
                for(int n=0;n<3;++n){
                    old[n]=Channel(main[f],16-8*n)+(Channel(main[g],16-8*n)-Channel(main[f],16-8*n))*t;
                    shift=Math.Max(shift,Math.Abs((made[n]+made[3+n]+made[6+n]+made[9+n])/4-old[n]));
                    for(int s=0;s<4;++s) most=Math.Max(most,Math.Abs(made[3*s+n]-old[n]));
                }
                if(moved>.5f && shift>.5f*most+1e-3f) continue;
                for(int s=0;s<4;++s){
                    if(Math.Max(Math.Abs(made[3*s]-old[0]),Math.Max(Math.Abs(made[3*s+1]-old[1]),Math.Abs(made[3*s+2]-old[2])))<1) continue;
                    o[(2*y+s/2)*2*w+2*x+s%2]=(int)(made[3*s]+.5f)<<16 | (int)(made[3*s+1]+.5f)<<8 | (int)(made[3*s+2]+.5f);
                }
            }
        });
        Leave(px,o,w,h);
        return o;
    }
    // Stripes and letters hardly wider than a pixel run together into blobs. Where the new pixels of 6x6 old ones miss them by
    // more than this on average, the old ones stay, whole blocks (4x4 new pixels) at a time.
    const float Missed=12;
    static int Leave(int[] px,int[] o,int w,int h)
    {
        int bw=w/2, bh=h/2, left=0;
        var miss=new float[bw*bh];
        Parallel.For(0,h,y=>{
            for(int x=0;x<w;++x){
                int at=2*y*2*w+2*x, c=px[y*w+x], a=o[at], b=o[at+1], d=o[at+2*w], e=o[at+2*w+1];
                if(a==c && b==c && d==c && e==c) continue;
                float most=0;
                for(int s=16;s>=0;s-=8) most=Math.Max(most,Math.Abs((Channel(a,s)+Channel(b,s)+Channel(d,s)+Channel(e,s))/4-Channel(c,s)));
                lock(miss) miss[y/2*bw+x/2]+=most/4;
            }
        });
        Parallel.For(0,bh,by=>{
            int n=0;
            for(int bx=0;bx<bw;++bx){
                float all=0;
                for(int j=-1;j<2;++j) for(int i=-1;i<2;++i) all+=miss[(by+j & bh-1)*bw+(bx+i & bw-1)];
                if(all<=9*Missed) continue;
                ++n;
                for(int i=0;i<16;++i) o[(4*by+i/4)*2*w+4*bx+i%4]=px[(2*by+i/8)*w+2*bx+i%4/2];
            }
            System.Threading.Interlocked.Add(ref left,n);
        });
        return left;
    }
    // For every value the two ends whose colour at one third from the first is nearest.
    static int[] Third(int bits)
    {
        var o=new int[256];
        for(int v=0;v<256;++v){
            int least=int.MaxValue;
            for(int a=0;a<1<<bits;++a) for(int b=0;b<1<<bits;++b){
                int cost=64*Math.Abs((2*(bits==5?Wide5(a):Wide6(a))+(bits==5?Wide5(b):Wide6(b)))/3-v)+Math.Abs(a-b);
                if(cost<least){ least=cost;o[v]=a<<8 | b; }
            }
        }
        return o;
    }
    static int Near565(int c) { return ((c>>16)*31+127)/255<<11 | ((c>>8 & 255)*63+127)/255<<5 | ((c & 255)*31+127)/255; }
    // BC1 for pictures of few colours. One colour in a block: at one third between two ends, which is closer than an end can
    // be. More: the two of them that serve the block best. lost: pixels further than 8 from what they should be.
    static byte[] EncodeAreas(int[] px,int w,int h,out int lost)
    {
        int[] five=Third(5), six=Third(6);
        var o=new byte[w*h/2];
        int wrong=0;
        Parallel.For(0,h/4,by=>{
            int[] q=new int[16], four=new int[4], index=new int[16], best=new int[16];
            var colours=new List<int>();
            int bad=0;
            for(int bx=0;bx<w/4;++bx){
                colours.Clear();
                for(int i=0;i<16;++i){ q[i]=px[(4*by+i/4)*w+4*bx+i%4];if(!colours.Contains(q[i])) colours.Add(q[i]); }
                int e0=0, e1=0;
                uint bits=0;
                if(colours.Count==1){
                    int r=five[q[0]>>16], g=six[q[0]>>8 & 255], b=five[q[0] & 255];
                    e0=r>>8<<11 | g>>8<<5 | b>>8;e1=(r & 255)<<11 | (g & 255)<<5 | b & 255;
                    bits=e0==e1?0u:e0<e1?0xffffffffu:0xaaaaaaaau;
                    if(e0<e1){ int s=e0;e0=e1;e1=s; }
                } else {
                    colours.Sort();
                    int least=int.MaxValue, few=0;
                    for(int x=0;x<colours.Count;++x) for(int y=x+1;y<colours.Count;++y){
                        int a=Near565(colours[x]), b=Near565(colours[y]), sum=0, off=0;
                        if(a<b){ int s=a;a=b;b=s; }
                        Ends(a,b,four);
                        for(int i=0;i<16;++i){
                            int near=int.MaxValue;
                            for(int k=0;k<(a==b?1:4);++k){
                                int d=Apart(q[i],four[k]);
                                if(k>1 && d>8) d+=512;   // an in-between colour in the wrong place would be another area
                                if(d<near){ near=d;index[i]=k; }
                            }
                            sum+=near;
                            if(near>8) ++off;
                        }
                        if(off*100000+sum<least){ least=off*100000+sum;few=off;e0=a;e1=b;index.CopyTo(best,0); }
                    }
                    for(int i=0;i<16;++i) bits|=(uint)best[i]<<2*i;
                    bad+=few;
                }
                int at=8*(by*(w/4)+bx);
                o[at]=(byte)e0;o[at+1]=(byte)(e0>>8);o[at+2]=(byte)e1;o[at+3]=(byte)(e1>>8);
                for(int k=0;k<4;++k) o[at+4+k]=(byte)(bits>>8*k);
            }
            System.Threading.Interlocked.Add(ref wrong,bad);
        });
        lost=wrong;
        return o;
    }
    static byte[] LargerAreas(Picture p)
    {
        int[] big=Finer(DecodeAreas(p.Old,128,p.Width,p.Height),p.Width,p.Height);
        if(big==null) return null;
        int lost;
        byte[] top=EncodeAreas(big,2*p.Width,2*p.Height,out lost);
        return lost>big.Length/500?null:top;
    }
    // AC6VRHD3 is a render-only cache. Width and height describe the game's
    // texture. The new level is followed by the complete original mip chain.
    // Sample 64 short spans over the original BC blocks to identify an upload,
    // then compare the entire top level before any view can be replaced.
    static ulong StampBlocks(byte[] b,int at,int length)
    {
        ulong hash=14695981039346656037UL;
        unchecked {
            for(int i=0;i<64;i++){
                int start=at+((length/16-1)*i/63)*16;
                for(int k=0;k<16;k++) hash=(hash^b[start+k])*1099511628211UL;
            }
        }
        return hash;
    }
    static byte[] RenderCache(List<Pack> packs)
    {
        var selected=new List<Picture>();
        foreach(var pack in packs) foreach(var p in pack.Pictures)
            if(p.Top!=null && (Doubles(p)||Areas(p))) selected.Add(p);
        if(selected.Count==0) return null;
        using(var stream=new MemoryStream())
        using(var writer=new BinaryWriter(stream)){
            writer.Write(Encoding.ASCII.GetBytes("AC6VRHD3"));
            writer.Write(selected.Count);
            foreach(var p in selected){
                bool mask=Areas(p);
                int head=mask?128:148,bytes=mask?8:16;
                int top=(p.Width/4)*(p.Height/4)*bytes;
                int size=0;
                for(int m=0;m<p.Mips;m++) size+=Math.Max(1,(p.Width>>m)/4)*Math.Max(1,(p.Height>>m)/4)*bytes;
                if(p.Old.Length!=head+size || p.Top.Length!=4*top || p.Mips<1 || p.Mips>12)
                    throw new InvalidDataException("texture chain: "+p.Name);
                writer.Write(mask?71:p.Kind);
                writer.Write(p.Width);writer.Write(p.Height);writer.Write(p.Mips);
                writer.Write(StampBlocks(p.Old,head,top));
                writer.Write(p.Top.Length+size);
                writer.Write(p.Top);
                writer.Write(p.Old,head,size);
            }
            return stream.ToArray();
        }
    }

    static byte[][] Closed(string game,List<Part> batch)
    {
        return batch.ConvertAll(part=>RenderCache(part.Packs)).ToArray();
    }

    sealed class Stopped : Exception { public readonly bool ByGame;public Stopped(bool game) { ByGame=game; } }
    static string stop;
    // The card's memory belongs to the game: when it starts, the making stops and goes on from there the next time.
    internal static readonly List<string> Games=new List<string>{"armoredcore6"};   // more names: only for trying this without the game
    static int asked;
    static bool Playing()
    {
        bool any=false;
        foreach(string name in Games) foreach(var game in Process.GetProcessesByName(name)){ any=true;game.Dispose(); }
        return any;
    }
    static void Ask()
    {
        if(File.Exists(stop)) throw new Stopped(false);
        int now=Environment.TickCount;
        if(unchecked(now-asked)<1000) return;
        asked=now;
        if(Playing()) throw new Stopped(true);
    }
    // This log is optional. A reader, a locked directory or a full disk must not turn
    // a GPU retry into a write failure or discard an already completed batch.
    static void AppendMake(string folder,string text)
    {
        try { File.AppendAllText(Path.Combine(folder,"make.log"),DateTime.Now.ToString("s")+" "+text+"\r\n"); }
        catch(IOException) {} catch(UnauthorizedAccessException) {}
    }
    static void PicturesLeft(string folder,int lost,string first,string last)
    {
        AppendMake(folder,lost+" pictures left as they were: "+first+" to "+last);
    }
    // A program that ends badly gets a second chance: waifu2x has crashed once in many runs (0xC0000005) and went through the next time.
    // gentler: other arguments for the second time, for a card with little free memory. Once the card has said that it was that,
    // they are used from then on.
    static bool gentle;
    static void Run(string exe,string arguments,string log,string gentler=null)
    {
        try { Once(exe,gentle && gentler!=null?gentler:arguments,log); }
        catch(GameData.Failure e){
            if(e.Why!=GameData.Fault.Card) throw;
            string all=File.ReadAllText(log).Trim(), end=all.Substring(Math.Max(0,all.Length-300)).Replace("\r"," ").Replace("\n"," ");
            AppendMake(Path.GetDirectoryName(Path.GetDirectoryName(log)),e.At+", once more; it said: "+end);
            for(int i=0;i<4;++i){ System.Threading.Thread.Sleep(250);Ask(); }
            gentle|=gentler!=null && Lost(all);
            Once(exe,gentler??arguments,log,true);
        }
    }
    // waifu2x says on its way that the card refused something, writes a broken picture and ends as if all were well.
    static bool Lost(string said) { return System.Text.RegularExpressions.Regex.IsMatch(said,"vk(AllocateMemory|CreateBuffer|CreateImage|QueueSubmit|WaitForFences|MapMemory|BindBufferMemory) failed"); }
    [DllImport("kernel32.dll")] static extern uint SetErrorMode(uint mode);
    static Process StartTool(ProcessStartInfo info)
    {
        try { return Process.Start(info); }
        catch(System.ComponentModel.Win32Exception e) {
            throw new GameData.Failure(GameData.Fault.ToolStart,Path.GetFileName(info.FileName)+" (Win32 "+e.NativeErrorCode+") "+e.Message,e);
        }
    }
    static void Once(string exe,string arguments,string log,bool retry=false)
    {
        var info=new ProcessStartInfo(exe,arguments){UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true};
        // texconv needs vcomp140.dll. A PC without it has the one beside waifu2x.
        info.EnvironmentVariables["PATH"]=Path.Combine(Path.GetDirectoryName(exe),"waifu2x")+";"+info.EnvironmentVariables["PATH"];
        using(var p=StartTool(info)){
            var lines=new StringBuilder();
            DataReceivedEventHandler take=(s,e)=>{ if(e.Data!=null) lock(lines) lines.AppendLine(e.Data); };
            p.OutputDataReceived+=take;p.ErrorDataReceived+=take;
            p.BeginOutputReadLine();p.BeginErrorReadLine();
            try { while(!p.WaitForExit(250)) Ask(); }
            catch(Stopped) { try { p.Kill();p.WaitForExit(5000); } catch(InvalidOperationException) {} throw; }
            p.WaitForExit();
            string said;
            lock(lines) said=lines.ToString();
            File.WriteAllText(log,said,Encoding.UTF8);
            bool lost=p.ExitCode==0 && Lost(said);
            if(p.ExitCode==0 && !lost) return;
            string drive=Path.GetPathRoot(Path.GetFullPath(log)), what=Path.GetFileName(exe)+" "+(lost?"vk":p.ExitCode<0?"0x"+p.ExitCode.ToString("X8"):p.ExitCode.ToString());
            if(new DriveInfo(drive).AvailableFreeSpace<64L<<20) throw new GameData.Failure(GameData.Fault.Room,drive,new IOException(what),Work);
            // The work directory is removed on exit. Preserve the final diagnostic as well as the first.
            if(retry){
                string text=said.Trim();
                AppendMake(Path.GetDirectoryName(Path.GetDirectoryName(log)),what+" retry failed\r\n"+text.Substring(Math.Max(0,text.Length-4096)));
            }
            throw new GameData.Failure(GameData.Fault.Card,what);
        }
    }
    static void Fresh(string folder)
    {
        if(Directory.Exists(folder)) Directory.Delete(folder,true);
        Directory.CreateDirectory(folder);
    }
    static string clock="";
    static void Say(string run,string text)
    {
        try { File.WriteAllText(Path.Combine(Folder(run),"progress.txt"),text+"\n"+clock,new UTF8Encoding(false)); } catch(IOException) {} catch(UnauthorizedAccessException) {}
    }
    // Keep the launcher's first line compatible. Put diagnostics in both files:
    // progress survives a locked make.log, make.log survives the next attempt.
    internal static void Failed(string run,GameData.Failure f)
    {
        string at=f.At.Replace("\r"," ").Replace("\n"," "), detail="";
        if(f.Why==GameData.Fault.Tools && KnownTool(f.At)){
            if(f.InnerException==null) at+=" (missing)";
            else if(f.InnerException is InvalidDataException) at+=" (mismatch)";
        }
        if(f.Why==GameData.Fault.Other || f.Why==GameData.Fault.Write || f.Why==GameData.Fault.Read)
            detail=Support.TextureDetails(f.InnerException??f);
        string prefix="error "+f.Why+" "+f.Need+" ";
        Say(run,prefix+at+detail);
        AppendMake(Folder(run),detail!=""?prefix+detail:f.Why==GameData.Fault.Tools?prefix+at:f.ToString());
    }
    sealed class Part { public string Name, Source;public byte[] Plain;public int Length;public List<Pack> Packs; }
    // ---- for the launcher's window. Look costs a few milliseconds and may be asked every second.
    public enum End { None, Ready, Asked, Game, Failed, Broken }        // Broken: the maker was ended from outside or the PC went off
    public sealed class State
    {
        public bool Tools;                  // the programs that enlarge are there; without them there is nothing to offer
        public bool On;                     // used from the next start on
        public int Made;                    // finished parts that are of use now
        public long Size;                   // of everything made, bytes, old ones included: what Remove would free
        public bool Old;                    // there are some, but from before an update of the game: not used until Begin has looked at them. That takes
                                            // seconds; only the parts the update changed are made again
        public int Missing=-1;              // parts of the AC worn last that are not made yet; -1: no AC known yet
        public long NeedWorn, NeedAll, Free;// room on the disk for the AC worn last, for everything, and what is free now
        public bool Busy;                   // being made now
        public int Done, All;               // while busy, or where it ended
        public int Left=-1;                 // seconds still to go, from the pace so far; -1: not known yet
        public End Ended;                   // how the last making ended; None while busy or before the first
        public GameData.Failure Failed;     // with End.Failed: why, for GameData.Words
        public bool Small;                  // this card has less graphics memory than larger pictures need: they would not be used
        public bool Few;                    // this card has room for the pictures of one AC but not for all parts: with all of them made, none would be used
        public bool Short;                  // the memory ran short while playing: not used until switched on again
        public bool Held;                   // this version of the MOD does not offer them (HeldBack): On is false, whatever was chosen before
    }
    const int Every=239;                    // parts with something to enlarge, for the first estimate
    const long Each=52L<<20, Work=1L<<30;   // render cache per part and staging space
    static int Weight(string name) { return name[0]=='h' || name[1]=='s'?1:3; }  // head and booster: small pictures
    static string wornFor;static DateTime wornAt;static string[] wornKept;
    static string[] WornKept(string run)    // the log can be several MB long: read again only when it has changed
    {
        string log=Path.Combine(run,"addons","AC6VR.log");
        DateTime at=File.GetLastWriteTimeUtc(log);
        if(wornKept==null || wornFor!=log || wornAt!=at){ wornKept=Worn(Log(run));wornFor=log;wornAt=at; }
        return wornKept;
    }
    static long roomIs=-1;static int roomAt;
    static long RoomKept() { if(roomIs<0 || unchecked(Environment.TickCount-roomAt)>30000){ roomIs=Room();roomAt=Environment.TickCount; } return roomIs; }
    public static State Look(string run)
    {
        string folder=Folder(run);
        var s=new State{Held=HeldBack,On=On(run) && !HeldBack,Made=Count(run),Size=Size(run),Short=File.Exists(Ran(run)),Tools=true};
        s.Old=s.Size>0 && s.Made==0;
        for(int i=0;i<Known.GetLength(0);++i) s.Tools&=File.Exists(Path.Combine(folder,Tools,Known[i,0].Replace('/','\\')));
        string[] worn=WornKept(run);
        string[] nothing={};
        try { if(File.Exists(Plain(run))) nothing=File.ReadAllLines(Plain(run)); } catch(IOException) {}
        if(worn.Length>0){ s.Missing=0;foreach(string name in worn) if(s.Made==0 || !File.Exists(Path.Combine(Mod(run),"parts",name+Suffix)) && Array.IndexOf(nothing,name)<0) ++s.Missing; }
        s.NeedWorn=Math.Max(0,s.Missing)*Each+Work;s.NeedAll=Math.Max(0,Every-s.Made)*Each+Work;
        try { s.Free=new DriveInfo(Path.GetPathRoot(Path.GetFullPath(run))).AvailableFreeSpace; } catch(IOException) {} catch(ArgumentException) {}
        long room=RoomKept();
        s.Small=room>0 && room<Needed(run);
        s.Few=room>=Bare+OneAc && room<Bare+8*OneAc;
        LockState state=LockOf(run);
        if(state==LockState.Denied){
            s.Ended=End.Failed;s.Failed=new GameData.Failure(GameData.Fault.Write,"hdtex");
            return s;
        }
        s.Busy=state==LockState.Busy;
        string[] lines={};
        try { lines=File.ReadAllLines(Path.Combine(folder,"progress.txt")); } catch(IOException) {}
        if(lines.Length==0) return s;
        string[] said=lines[0].Split(new[]{' '},3);
        int at=0;
        if(said[0]=="ready"){ s.Ended=End.Ready;if(said.Length>1) Int32.TryParse(said[1],out s.All);s.Done=s.All;at=-1; }
        else if(said[0]=="error"){
            GameData.Fault why;
            long need;
            said=lines[0].Split(new[]{' '},4);
            if(said.Length<4 || !Enum.TryParse(said[1],out why) || !Int64.TryParse(said[2],out need)){ why=GameData.Fault.Other;need=0; }
            s.Ended=End.Failed;s.Failed=new GameData.Failure(why,said[said.Length-1],null,need);at=-1;
        }
        else if(said[0]=="stopped"){ s.Ended=lines[0].EndsWith(" game",StringComparison.Ordinal)?End.Game:End.Asked;said=lines[0].Split(' ');at=1; }
        else s.Ended=End.Broken;
        if(at>=0 && said.Length>at+1){ Int32.TryParse(said[at],out s.Done);Int32.TryParse(said[at+1],out s.All); }
        if(s.Busy){
            s.Ended=End.None;s.Failed=null;
            long[] t=new long[5];
            string[] clock=lines.Length>1?lines[1].Split(' '):new string[0];
            bool known=clock.Length==5;
            for(int i=0;known && i<5;++i) known=Int64.TryParse(clock[i],out t[i]);  // begun, weight then, last step, weight then, weight in all
            if(known && t[3]>t[1] && t[2]>t[0]){
                double pace=(t[3]-t[1])/(double)(t[2]-t[0]), gone=DateTime.UtcNow.Ticks-t[2];
                s.Left=(int)Math.Max(1,Math.Min(86400,((t[4]-t[3])/pace-gone)/TimeSpan.TicksPerSecond));
            }
        }
        return s;
    }
    // While enlarging and writing: only what Windows says about files is a matter of the folder.
    static GameData.Failure Blame(Exception e,string parts,long wanted)
    {
        if(e is System.ComponentModel.Win32Exception) return new GameData.Failure(GameData.Fault.Tools,e.Message,e);   // a program did not start
        if(e is GameData.Failure || e is IOException || e is UnauthorizedAccessException) return GameData.Writing(e,Path.Combine(parts,"x"),wanted);
        return new GameData.Failure(GameData.Fault.Other,e.Message,e);
    }
    // One making at a time: the lock is held as long as the program that makes them lives, however it ends.
    // The maker is a separate process. hdtex itself may be unwritable. Never
    // overwrite the other maker's progress or include any marker contents in a report.
    // If even offline is read-only, pass this one condition back to the live
    // launcher via the child exit code. The file normally survives a restart.
    const int DeniedExit=5;
    static volatile string deniedHere;
    static string Denial(string run) { return Path.Combine(run,"hd-hold-denied.txt"); }
    internal static bool HoldDenied(string run) { return LockOf(run)==LockState.Denied; }
    static void Denial(string run,bool denied)
    {
        if(deniedHere==run) deniedHere=null;
        try {
            if(denied) File.WriteAllText(Denial(run),"Hold access denied\r\n");
            else if(File.Exists(Denial(run))) File.Delete(Denial(run));
        } catch(IOException) { if(denied) deniedHere=run; }
        catch(UnauthorizedAccessException) { if(denied) deniedHere=run; }
    }
    internal static FileStream Hold(string run)
    {
        try {
            Directory.CreateDirectory(Folder(run));
            var busy=new FileStream(Path.Combine(Folder(run),"busy.lock"),FileMode.Create,FileAccess.Write,FileShare.None,1,FileOptions.DeleteOnClose);
            Denial(run,false);
            return busy;
        }
        catch(IOException) { return null; }
        catch(UnauthorizedAccessException) { Denial(run,true);return null; }
    }
    enum LockState { Free, Busy, Denied }
    static LockState LockOf(string run,bool history=true)
    {
        string file=Path.Combine(Folder(run),"busy.lock");
        if(File.Exists(file)){
            try { using(new FileStream(file,FileMode.Open,FileAccess.ReadWrite,FileShare.None)) {} }
            catch(FileNotFoundException) {}
            catch(UnauthorizedAccessException) { return LockState.Denied; }
            catch(IOException) { return LockState.Busy; }
        }
        // A real owner takes precedence over a marker that could not be cleared.
        return history && (deniedHere==run || File.Exists(Denial(run)))?LockState.Denied:LockState.Free;
    }
    // Starts the making beside the window. all: every part; otherwise only those of the AC worn last.
    public static void Begin(string exe,string run,bool all)
    {
        if(HeldBack) return;
        var info=new ProcessStartInfo(exe,"--hd-make"){UseShellExecute=false,CreateNoWindow=true};
        info.EnvironmentVariables["AC6VR_HD_PARTS"]=all?"":"worn";
        var worker=Process.Start(info);
        if(deniedHere==run) deniedHere=null;
        worker.Exited+=delegate {
            try { if(worker.ExitCode==DeniedExit) deniedHere=run; }
            finally { worker.Dispose(); }
        };
        worker.EnableRaisingEvents=true;
    }
    public static void Halt(string run)
    {
        if(LockOf(run)==LockState.Busy) File.WriteAllText(Path.Combine(Folder(run),"stop.txt"),"");
    }
    // only (AC6VR_HD_PARTS): "worn", or names separated by commas, such as hd_m_1080.partsbnd.dcx; nothing: every part.
    public static int Make(string game,string run,string only)
    {
        string folder=Folder(run), bin=Path.Combine(folder,Tools), work=Path.Combine(folder,"work"), parts=Path.Combine(Mod(run),"parts");
        string waifu=Path.Combine(bin,"waifu2x","waifu2x-ncnn-vulkan.exe"), texconv=Path.Combine(bin,"texconv.exe");
        int done=0;
        long wanted=0;                      // bytes on the disk
        Func<Exception,GameData.Failure> blame=null, reading=e=>GameData.Reading(e,game), writing=e=>Blame(e,parts,wanted);
        clock="";gentle=false;
        SetErrorMode(0x8003);               // for the two programs as well: a crash or a missing DLL must not wait for a click in a window of Windows
        FileStream busy=Hold(run);
        if(busy==null) return deniedHere==run?DeniedExit:1;
        stop=Path.Combine(folder,"stop.txt");
        string[] names={};
        try {
            blame=writing;
            File.Delete(stop);
            Check(bin);
            if(Playing()) throw new Stopped(true);
            Process.GetCurrentProcess().PriorityClass=ProcessPriorityClass.Idle; // the tools inherit it
            Say(run,"0 0 starting");
            blame=reading;
            byte[] index=GameData.Index(game,0);
            string version=GameData.Stamp(game);
            blame=writing;
            string[] every=Wanted(index);
            if(only=="worn"){
                names=Worn(Log(run));
                if(names.Length==0) throw new GameData.Failure(GameData.Fault.NoAc,"");
            } else names=String.IsNullOrEmpty(only)?First(every,Worn(Log(run))):only.Split(',');
            Directory.CreateDirectory(parts);
            int from=From(run);
            if(Count(run)==0){              // the game was updated, or they are from a revision that is no longer good
                if(from==0) File.Delete(Sources(run));
                string[] there=Array.ConvertAll(Directory.GetFiles(parts,"*"+Suffix),f=>Path.GetFileNameWithoutExtension(f));
                blame=reading;
                List<string> gone=Changed(there,File.Exists(Sources(run))?File.ReadAllLines(Sources(run)):new string[0],name=>{ Ask();return Array.IndexOf(every,name)<0?"":Hash(GameData.Read(game,0,index,"/parts/"+name)); });
                blame=writing;
                foreach(string name in gone) File.Delete(Path.Combine(parts,name+Suffix));
                if(gone.Count==there.Length) from=0;
                File.Delete(Plain(run));
            }
            File.WriteAllText(Made(run),"revision "+(from==0?Revision:from)+"\ngame "+version+"\n");
            var nothing=new HashSet<string>(File.Exists(Plain(run))?File.ReadAllLines(Plain(run)):new string[0]);
            if(only=="worn") foreach(string name in names) if(Array.IndexOf(every,name)<0 && nothing.Add(name)) File.AppendAllText(Plain(run),name+"\n"); // the game has no such file
            var todo=new Queue<string>();
            long whole=0, ready=0;
            foreach(string name in names){
                whole+=Weight(name);
                if(File.Exists(Path.Combine(parts,name+Suffix)) || nothing.Contains(name)){ ++done;ready+=Weight(name); } else todo.Enqueue(name);
            }
            wanted=todo.Count*Each+Work;
            Room();                         // which card
            string card=strongest>0?" -gpu "+strongest:"";
            string model="\" -s 2 -n 0 -m \""+Path.Combine(bin,"waifu2x","models-upconv_7_photo")+"\" -f png";
            long free=new DriveInfo(Path.GetPathRoot(Path.GetFullPath(folder))).AvailableFreeSpace;
            if(todo.Count>0 && free<wanted) throw new GameData.Failure(GameData.Fault.Room,parts,null,wanted);
            long begun=DateTime.UtcNow.Ticks, before=ready;
            while(todo.Count>0){
                var batch=new List<Part>();
                while(batch.Count<Batch && todo.Count>0){
                    string name=todo.Dequeue();
                    Say(run,done+" "+names.Length+" "+name);
                    Ask();
                    var part=new Part{Name=name};
                    blame=reading;
                    byte[] raw=GameData.Read(game,0,index,"/parts/"+name);
                    part.Source=Hash(raw);
                    part.Plain=Plain(game,raw,out part.Length);
                    part.Packs=Packs(part.Plain,part.Length);
                    batch.Add(part);
                }
                blame=writing;
                var pictures=new List<Picture>();
                foreach(var part in batch) foreach(var pack in part.Packs) foreach(var p in pack.Pictures)
                    if(Doubles(p)){ p.Pixels=Decode(p.Old,148,p.Width,p.Height);pictures.Add(p); }
                for(int attempt=0;attempt<2;++attempt){  // a second time for what the card got wrong
                    var open=pictures.FindAll(p=>p.Top==null);
                    if(open.Count==0) break;
                    foreach(string step in new[]{"png","x2","top","bc"}) Fresh(Path.Combine(work,step));
                    bool colours=false;
                    for(int i=0;i<open.Count;++i) if(open[i].Colour){ colours=true;WritePng(Path.Combine(work,"png",i+".png"),open[i].Pixels,open[i].Width,open[i].Height); }
                    if(colours) Run(waifu,"-i \""+Path.Combine(work,"png")+"\" -o \""+Path.Combine(work,"x2")+model,Path.Combine(work,"waifu2x.log"),"-i \""+Path.Combine(work,"png")+"\" -o \""+Path.Combine(work,"x2")+model+" -t 128 -j 1:1:1");
                    for(int i=0;i<open.Count;++i){ Ask();Enlarge(open[i],Path.Combine(work,"x2",i+".png"),Path.Combine(work,"top",i+".dds")); }
                    Run(texconv,"-nologo"+card+" --ignore-srgb -f BC7_UNORM -m 1 -dx10 -y -o \""+Path.Combine(work,"bc")+"\" \""+Path.Combine(work,"top","*.dds")+"\"",Path.Combine(work,"texconv.log"));
                    for(int i=0;i<open.Count;++i){
                        string file=Path.Combine(work,"bc",i+".dds");
                        int size=4*open[i].Width*open[i].Height;
                        byte[] made=File.Exists(file)?File.ReadAllBytes(file):new byte[0];
                        if(made.Length!=148+size) continue;
                        byte[] top=Slice(made,148,size);
                        byte[] asked=open[i].Colour || Paint(open[i])?File.ReadAllBytes(Path.Combine(work,"top",i+".dds")):null;
                        // before KeepGrey, which would hide what the card got wrong
                        if(!(Paint(open[i])?Kept(asked,148,2*open[i].Width,2*open[i].Height,top):Sound(open[i],top))) continue;
                        if(open[i].Colour) KeepGrey(asked,148,2*open[i].Width,2*open[i].Height,top);
                        open[i].Top=top;
                    }
                }
                foreach(var part in batch) foreach(var pack in part.Packs) foreach(var p in pack.Pictures)
                    if(Areas(p)){ Ask();p.Top=LargerAreas(p);pictures.Add(p); }
                byte[][] files=Closed(game,batch);
                for(int k=0;k<batch.Count;++k){
                    Part part=batch[k];
                    ready+=Weight(part.Name);
                    if(!part.Packs.Exists(pack=>pack.Pictures.Exists(p=>p.Top!=null))){  // nothing in it became larger
                        bool some=part.Packs.Exists(pack=>pack.Pictures.Exists(p=>Doubles(p) || Areas(p)));
                        if(!some) File.AppendAllText(Plain(run),part.Name+"\n");
                        ++done;
                        continue;
                    }
                    string to=Path.Combine(parts,part.Name+Suffix), temp=Path.Combine(work,part.Name+Suffix);
                    // on the disk before it gets its name: after a power cut there must be no part full of zeros
                    using(var f=File.Create(temp)){ f.Write(files[k],0,files[k].Length);f.Flush(true); }
                    if(File.Exists(to)) File.Delete(to);
                    File.AppendAllText(Sources(run),part.Name+" "+part.Source+"\n");
                    File.Move(temp,to);
                    ++done;
                }
                clock=begun+" "+before+" "+DateTime.UtcNow.Ticks+" "+ready+" "+whole+"\n";
                int lost=pictures.FindAll(p=>p.Top==null).Count;
                if(lost>0) PicturesLeft(folder,lost,batch[0].Name,batch[batch.Count-1].Name);
            }
            Say(run,"ready "+names.Length);
            return 0;
        } catch(Stopped e) { Say(run,"stopped "+done+" "+names.Length+(e.ByGame?" game":" asked"));return 6; }
        catch(Exception e){
            Failed(run,blame(e));
            return 1;
        } finally {
            try { if(Directory.Exists(work)) Directory.Delete(work,true); } catch(IOException) {} catch(UnauthorizedAccessException) {}
            try { File.Delete(stop); } catch(IOException) {} catch(UnauthorizedAccessException) {}
            busy.Dispose();
        }
    }
    // Everything made here goes; the two tools stay.
    public static int Remove(string run)
    {
        if(Playing() || LockOf(run,false)!=LockState.Free) return 1;
        Denial(run,false);
        Use(run,false);
        foreach(string file in new[]{Made(run),Sources(run),Plain(run),Ran(run),Path.Combine(Folder(run),"progress.txt"),Path.Combine(Folder(run),"make.log"),Path.Combine(run,"offline-hd.me3")})
            if(File.Exists(file)) File.Delete(file);
        foreach(string folder in new[]{Mod(run),Path.Combine(Folder(run),"work")}) if(Directory.Exists(folder)) Directory.Delete(folder,true);
        return 0;
    }

    // A slanted border must come out finer, a line one pixel wide must stay, and nothing may appear that was not there.
    static void TestGrey()
    {
        var any=new Random(7);
        var rgba=new byte[64*16];           // 16 x 16 points: 16 blocks
        var top=new byte[256];
        var back=new int[64];
        for(int round=0;round<200;++round){
            int kind=round%4, low=any.Next(256), high=any.Next(256), a0=any.Next(256), a1=any.Next(256), tint=round%5==4?40:0;
            for(int i=0;i<256;++i){
                int x=i%16%4, y=i/16%4, t=x+4*y;
                int g=kind==0?low:kind==1?low+(high-low)*t/15:kind==2?((x & 1)==0?low:high):any.Next(256);
                int w=kind==0?a0:kind==1?a0+(a1-a0)*t/15:kind==2?((y & 1)==0?a0:a1):any.Next(256);
                rgba[4*i]=(byte)Math.Min(255,g+(i==0?tint:0));rgba[4*i+1]=rgba[4*i+2]=(byte)g;rgba[4*i+3]=(byte)w;
            }
            bool marked=rgba[0]-rgba[1]>4;
            Array.Clear(top,0,256);
            if(KeepGrey(rgba,0,16,16,top)!=(marked?15:16)) throw new Exception("HD textures: grey blocks");
            if(marked && Array.Exists(Slice(top,0,16),v=>v!=0)) throw new Exception("HD textures: a coloured block was touched");
            for(int block=marked?1:0;block<16;++block){
                GameData.Block(top,16*block,back);
                double off=0;
                for(int i=0;i<16;++i){
                    int at=4*((block/4*4+i/4)*16+block%4*4+i%4);
                    if(back[4*i]!=back[4*i+1] || back[4*i]!=back[4*i+2]) throw new Exception("HD textures: grey became coloured");
                    int dg=Math.Abs(back[4*i]-rgba[at+1]), dw=Math.Abs(back[4*i+3]-rgba[at+3]);
                    if(kind==0 && (dg>1 || dw>1) || kind==1 && (dg>10 || dw>10) || kind==2 && (dg>2 || dw>2)) throw new Exception("HD textures: grey block of kind "+kind+" off by "+dg+" "+dw);
                    off+=dg;
                }
                if(off/16>40) throw new Exception("HD textures: grey noise off by "+off/16);
            }
        }
    }
    // Grain goes, a line stays, and a plain slope is not touched.
    static void TestCalm()
    {
        const int n=32;
        var old=new byte[4*n*n];
        for(int y=0;y<n;++y) for(int x=0;x<n;++x) for(int c=0;c<4;++c) old[4*(y*n+x)+c]=(byte)(x==20?40:120+((x+y & 1)==0?1:0));
        var big=new float[4][];
        for(int c=0;c<4;++c){
            float[] a=Channel(old,c);
            big[c]=Double(a,n,n);
            float[] rest=Double(Rest(big[c],a,n,n),n,n);
            for(int i=0;i<rest.Length;++i) big[c][i]+=rest[i];
        }
        float[] before=(float[])big[0].Clone(), wear=(float[])big[3].Clone();
        Calm(big,old,n,n);
        float grain=0, was=0, line=0;
        for(int y=0;y<2*n;++y) for(int x=0;x<2*n;++x){
            int i=y*2*n+x;
            if(big[3][i]!=wear[i]) throw new Exception("HD textures: the wear was calmed");
            if(big[0][i]!=big[1][i] || big[0][i]!=big[2][i]) throw new Exception("HD textures: calmed into a colour");
            if(x>=12 && x<24){ grain=Math.Max(grain,Math.Abs(big[0][i]-120.5f));was=Math.Max(was,Math.Abs(before[i]-120.5f)); }
            if(x==40 || x==41) line=Math.Max(line,Math.Abs(big[0][i]-before[i]));
        }
        if(was<.3f || grain>.2f || line>0) throw new Exception("HD textures: calm "+was+" "+grain+" "+line);
    }
    // A program that fails once goes through the second time, one that fails twice is told.
    static void TestAgain()
    {
        string root=Path.Combine(Path.GetTempPath(),"ac6vr-again-"+Guid.NewGuid().ToString("N")), work=Path.Combine(root,"work"), mark=Path.Combine(work,"mark"), log=Path.Combine(work,"x.log"), was=stop;
        string cmd=Path.Combine(Environment.SystemDirectory,"cmd.exe");
        string[] games=Games.ToArray();
        try {
            Games.Clear();                  // a running game must not end this test
            Directory.CreateDirectory(work);
            stop=Path.Combine(root,"stop.txt");
            Run(cmd,"/c if exist \""+mark+"\" (exit 0) else (echo said>\""+mark+"\" & echo a word & exit 5)",log);
            string told=File.ReadAllText(Path.Combine(root,"make.log"));
            if(!File.Exists(mark) || !told.Contains("cmd.exe 5, once more; it said: a word")) throw new Exception("HD textures: no second chance: "+told);
            bool failed=false;
            try { Run(cmd,"/c exit 7",log,"/c echo last diagnostic & exit 7"); } catch(GameData.Failure e) { failed=e.Why==GameData.Fault.Card && e.At=="cmd.exe 7"; }
            if(!failed || !File.ReadAllText(Path.Combine(root,"make.log")).Contains("retry failed\r\nlast diagnostic"))
                throw new Exception("HD textures: final error was lost");
            failed=false;
            using(new FileStream(Path.Combine(root,"make.log"),FileMode.Open,FileAccess.ReadWrite,FileShare.None)){
                Run(cmd,"/c exit 5",log,"/c echo second chance");
                if(File.ReadAllText(log).Trim()!="second chance") throw new Exception("HD textures: locked log prevented retry");
                try { Run(cmd,"/c exit 7",log,"/c echo second attempt & exit 9"); }
                catch(GameData.Failure e) { failed=e.Why==GameData.Fault.Card && e.At=="cmd.exe 9"; }
                if(!failed || File.ReadAllText(log).Trim()!="second attempt") throw new Exception("HD textures: locked log hid card error");
                PicturesLeft(root,3,"private-1","private-2");
            }
            Directory.CreateDirectory(Path.Combine(work,"make.log")); // write access denied
            PicturesLeft(work,3,"private-1","private-2");
            failed=false;
            try { Run(Path.Combine(work,"absent.exe"),"",log); }
            catch(GameData.Failure e) { failed=e.Why==GameData.Fault.ToolStart && e.At.StartsWith("absent.exe (Win32 "); }
            if(!failed) throw new Exception("HD textures: no program name or start error");
            try { failed=false;Run(cmd,"/c exit -1073741515",log); } catch(GameData.Failure e) { failed=e.At=="cmd.exe 0xC0000135"; }
            if(!failed) throw new Exception("HD textures: the number of a missing DLL");
            // the card ran short: told in words only. Smaller pieces the second time, and from then on
            string full="/c echo vkAllocateMemory failed -2", small="/c echo small>>\""+mark+"\"";
            File.Delete(mark);gentle=false;
            Run(cmd,full,log,small);
            if(!gentle || File.ReadAllText(mark).Trim()!="small") throw new Exception("HD textures: a card that ran short");
            Run(cmd,full,log,small);
            if(File.ReadAllLines(mark).Length!=2) throw new Exception("HD textures: smaller pieces from then on");
            gentle=false;File.Delete(mark);
            Run(cmd,"/c exit 5",log,small);
            if(gentle || !File.Exists(mark)) throw new Exception("HD textures: one crash is no small card");
            Run(cmd,"/c echo 50.00%% & echo [0 Card] fp16=1",log,"/c exit 9");
        } finally { gentle=false;stop=was;Games.AddRange(games);Directory.Delete(root,true); }
    }
    static void TestAreas()
    {
        const int n=256, red=0xAFFFFF, green=0x2EFF00, line=0xFF00FF;
        var px=new int[n*n];
        for(int y=0;y<n;++y) for(int x=0;x<n;++x) px[y*n+x]=x==200 && y>20 && y<220?line:3*x+y<400?red:green;
        int[] big=Finer(px,n,n);
        int steps=0, stairs=0, blend=0;
        for(int y=1;y<2*n;++y) for(int x=0;x<2*n;++x){
            int c=big[y*2*n+x], old=px[y/2*n+x/2];
            if(x/2==200 && y/2>22 && y/2<218 && c!=line) throw new Exception("HD textures: a thin line of paint is lost");
            if(c!=red && c!=green && c!=line) ++blend;
            if(x>=40 && x<260 && y>=60 && y<400){
                if(Apart(c,red)<Apart(c,green)!=Apart(big[(y-1)*2*n+x],red)<Apart(big[(y-1)*2*n+x],green)) ++steps;
                if(old==red!=(px[(y-1)/2*n+x/2]==red)) ++stairs;
                double side=(3*(x+.5)+y+.5)/2-1.5-.5-400;             // how far from the true border, in thirds of an old pixel
                if(Math.Abs(side)>4 && c!=(side<0?red:green)) throw new Exception("HD textures: paint far from its border");
            }
        }
        int lost;
        byte[] top=EncodeAreas(big,2*n,2*n,out lost);
        int[] back=DecodeAreas(top,0,2*n,2*n);
        int off=0;
        for(int i=0;i<back.Length;++i) if(Apart(back[i],big[i])>8) ++off;
        if(steps<=0 || steps>stairs || blend>big.Length/50 || off!=lost || lost>big.Length/500) throw new Exception("HD textures: areas "+steps+" "+stairs+" "+blend+" "+off+" "+lost);
        var noise=new int[n*n];
        for(int i=0;i<noise.Length;++i) noise[i]=(i*7919 & 0xffff)*251 & 0xffffff;
        Finer(noise,n,n);                                               // any picture at all: must not fail
    }
    static void TestLook(string run)
    {
        string log=Path.Combine(run,"addons","AC6VR.log"), progress=Path.Combine(Folder(run),"progress.txt");
        var s=Look(run);
        if(!s.Tools || s.On || s.Made!=1 || s.Size!=1 || s.Old || s.Missing!=-1 || s.Busy || s.Ended!=End.None || s.Failed!=null || s.Free<=0 || s.NeedAll<=s.NeedWorn) throw new Exception("HD textures: look");
        File.WriteAllText(log,"Own parts: HD_M_1080 BD_M_8070 AM_M_7010 LG_M_3310 WP_A_9900 WP_L_1820 WP_R_4320 BS_A_9999\r\n");
        File.WriteAllText(progress,"stopped 3 9 game\n");
        s=Look(run);
        if(s.Missing!=6 || s.Done!=3 || s.All!=9 || s.Busy || s.Ended!=End.Game) throw new Exception("HD textures: missing parts "+s.Missing+" "+s.Done+" "+s.All);
        File.WriteAllText(Plain(run),"bs_a_9999.partsbnd.dcx\nwp_4320.tpf.dcx\n");
        if(Look(run).Missing!=4) throw new Exception("HD textures: parts with nothing to enlarge");
        File.Delete(Plain(run));
        Halt(run);
        if(File.Exists(Path.Combine(Folder(run),"stop.txt"))) throw new Exception("HD textures: a stop with nothing to stop");
        File.WriteAllText(progress,"stopped 3 9 asked\n");
        if(Look(run).Ended!=End.Asked) throw new Exception("HD textures: stopped by hand");
        long now=DateTime.UtcNow.Ticks, second=TimeSpan.TicksPerSecond;
        File.WriteAllText(progress,"4 9 hd_m_1080.partsbnd.dcx\n"+(now-100*second)+" 2 "+now+" 12 32\n");  // 10 in 100 s, 20 to go
        if(Look(run).Ended!=End.Broken || Look(run).Left!=-1) throw new Exception("HD textures: a maker that vanished");
        using(var busy=Hold(run)){
            s=Look(run);
            if(busy==null || Hold(run)!=null || !s.Busy || s.Done!=4 || s.All!=9 || s.Ended!=End.None || s.Left<190 || s.Left>200 || Remove(run)!=1 || Count(run)!=1) throw new Exception("HD textures: two at a time");
            if(HoldDenied(run) || !Look(run).Busy) throw new Exception("HD textures: contention mistaken for access denial");
            Halt(run);
            if(!File.Exists(Path.Combine(Folder(run),"stop.txt"))) throw new Exception("HD textures: no stop");
        }
        string lockFile=Path.Combine(Folder(run),"busy.lock");
        File.WriteAllText(lockFile,"private-test-name");
        File.SetAttributes(lockFile,FileAttributes.ReadOnly);
        try {
            s=Look(run);
            if(s.Busy || s.Ended!=End.Failed || s.Failed.Why!=GameData.Fault.Write || !HoldDenied(run) || Remove(run)!=1)
                throw new Exception("HD textures: a read-only lock is not another worker");
        } finally { File.SetAttributes(lockFile,FileAttributes.Normal);File.Delete(lockFile); }
        Directory.CreateDirectory(lockFile);
        Directory.CreateDirectory(Denial(run));
        if(Hold(run)!=null || !HoldDenied(run) || deniedHere!=run) throw new Exception("HD textures: marker also denied");
        Directory.Delete(Denial(run));
        if(Hold(run)!=null || !HoldDenied(run)) throw new Exception("HD textures: access denied went missing");
        s=Look(run);
        if(s.Busy || s.Ended!=End.Failed || s.Failed.Why!=GameData.Fault.Write || s.Failed.At!="hdtex")
            throw new Exception("HD textures: access denied shown as another worker");
        Directory.Delete(lockFile);
        using(var busy=Hold(run)) if(busy==null || HoldDenied(run) || !Look(run).Busy) throw new Exception("HD textures: stale access denial");
        File.WriteAllText(progress,"error Room 1258291200 S:\\a b\\parts\n");
        s=Look(run);
        if(s.Busy || s.Ended!=End.Failed || s.Failed.Why!=GameData.Fault.Room || s.Failed.At!="S:\\a b\\parts" || !GameData.Words(s.Failed,false).Contains("1,201 MB")) throw new Exception("HD textures: the reason of a failure");
        File.WriteAllText(progress,"error NoAc 0 \n");
        if(Look(run).Failed.Why!=GameData.Fault.NoAc || Look(run).Failed.At!="") throw new Exception("HD textures: a failure without a file");
        File.WriteAllText(progress,"error something new\n");
        s=Look(run);
        if(s.Failed.Why!=GameData.Fault.Other || s.Failed.At!="new") throw new Exception("HD textures: an unknown failure");
        File.WriteAllText(progress,"ready 9\n");
        if(Look(run).Ended!=End.Ready) throw new Exception("HD textures: ready");
        // an update of the game: the index of its archive is another one, the pictures no longer count
        string game=Path.GetFullPath(Path.Combine(run,"..","..","Game"));
        if(!Directory.Exists(game)) try {
            Directory.CreateDirectory(game);
            for(int i=0;i<4;++i) File.WriteAllText(Path.Combine(game,"Data"+i+".bhd"),"one");
            if(Count(run)!=1) throw new Exception("HD textures: pictures without a note of the game must count");
            File.WriteAllText(Made(run),"revision "+Revision+"\ngame "+GameData.Stamp(game)+"\n");
            if(Count(run)!=1 || Look(run).Old) throw new Exception("HD textures: the same game");
            File.WriteAllText(Path.Combine(game,"Data2.bhd"),"two");
            File.SetLastWriteTimeUtc(Path.Combine(game,"Data2.bhd"),DateTime.UtcNow.AddMinutes(1));
            if(Count(run)!=0 || !Look(run).Old) throw new Exception("HD textures: pictures of an older game");
            File.WriteAllText(Made(run),"revision "+Revision+"\n");
        } finally { Directory.Delete(game,true); }
        // short of memory while playing: plain pictures until the player switches them on again
        Use(run,true);
        if(Look(run).Short || Profile(run)==Path.Combine(run,"offline.me3") && RoomKept()>=Needed(run)) throw new Exception("HD textures: on");
        File.WriteAllText(Ran(run),"x");
        if(!Look(run).Short || Profile(run)!=Path.Combine(run,"offline.me3")) throw new Exception("HD textures: used after running short");
        Use(run,true);
        if(Look(run).Short) throw new Exception("HD textures: switched on again");
        Use(run,false);
        File.Delete(Path.Combine(Folder(run),Tools,"texconv.exe"));
        if(Look(run).Tools) throw new Exception("HD textures: tools");
    }
    public static void Test()
    {
        string root=Path.Combine(Path.GetTempPath(),"ac6vr-hd-"+Guid.NewGuid().ToString("N")), run=Path.Combine(root,"mod","offline");
        string asked=Environment.GetEnvironmentVariable("AC6VR_HD_TEXTURES");
        bool held=HeldBack;
        try {
            HeldBack=false;
            Directory.CreateDirectory(Path.Combine(run,"addons"));
            string plain=Path.Combine(run,"offline.me3"), larger=Path.Combine(run,"offline-hd.me3");
            File.WriteAllText(plain,"profileVersion = \"v1\"\r\n\r\n[[natives]]\r\npath = 'a.dll'\r\n");
            Environment.SetEnvironmentVariable("AC6VR_HD_TEXTURES",null);
            if(Profile(run)!=plain || On(run)) throw new Exception("HD textures: on by itself");
            Use(run,true);
            if(Profile(run)!=plain) throw new Exception("HD textures: used without any");
            Directory.CreateDirectory(Path.Combine(Mod(run),"parts"));
            File.WriteAllText(Path.Combine(Mod(run),"parts","hd_m_1080.partsbnd.dcx"+Suffix),"x");
            if(Profile(run)!=plain) throw new Exception("HD textures: used without their list");
            File.WriteAllText(Made(run),"revision "+(Oldest-1)+"\n");
            if(Count(run)!=0) throw new Exception("HD textures: an old revision counts");
            foreach(int good in new[]{Oldest,Revision,Revision+1}){       // a newer or an older version of the MOD
                File.WriteAllText(Made(run),"revision "+good+"\n");
                if(Count(run)!=1 || From(run)!=good) throw new Exception("HD textures: a good revision "+good);
            }
            var gone=Changed(new[]{"a","b","c","d"},new[]{"a 1","b 2","c 7","c 3","x"},n=>n=="a"?"1":n=="b"?"5":n=="c"?"3":"");
            if(String.Join(",",gone)!="b,d") throw new Exception("HD textures: after an update: "+String.Join(",",gone));
            File.WriteAllText(Made(run),"revision "+Revision+"\n");
            Environment.SetEnvironmentVariable("AC6VR_HD_TEXTURES","1");
            if(Profile(run)!=larger || ActivePack!="mod" || File.ReadAllText(larger).Contains("[[package]]") || !File.ReadAllText(larger).StartsWith("profileVersion = \"v1\"\n\n[[natives]]\npath = 'a.dll'\n\n# AC6VRHD3 ",StringComparison.Ordinal)) throw new Exception("HD textures: profile");
            Environment.SetEnvironmentVariable("AC6VR_HD_TEXTURES","test-steps");
            if(Profile(run)!=plain) throw new Exception("HD textures: a test without its pictures");
            Directory.CreateDirectory(Path.Combine(Folder(run),"test-steps","parts"));
            File.WriteAllText(Path.Combine(Folder(run),"test-steps","parts","hd_m_1080.partsbnd.dcx"+Suffix),"x");
            if(Profile(run)!=larger || !File.ReadAllText(larger).Contains("path = 'hdtex/test-steps'")) throw new Exception("HD textures: a test's own pictures");
            Environment.SetEnvironmentVariable("AC6VR_HD_TEXTURES","0");
            if(Profile(run)!=plain || File.Exists(larger)) throw new Exception("HD textures: a run without them");
            Environment.SetEnvironmentVariable("AC6VR_HD_TEXTURES",null);
            Use(run,false);
            if(On(run) || Profile(run)!=plain) throw new Exception("HD textures: off");
            Environment.SetEnvironmentVariable("AC6VR_HD_TEXTURES","test-steps");
            if(Profile(run)!=larger) throw new Exception("HD textures: a test's own pictures need the switch");
            Environment.SetEnvironmentVariable("AC6VR_HD_TEXTURES",null);
            if(Profile(run)!=plain) throw new Exception("HD textures: still on after a test");
            Use(run,true);HeldBack=true;             // held back: chosen and made, and still not used
            if(Profile(run)!=plain || File.Exists(larger) || !File.ReadAllText(Path.Combine(run,"addons","hd-textures.log")).Contains("held back") ||
               !On(run) || Look(run).On || !Look(run).Held || Look(run).Made!=1) throw new Exception("HD textures: used although held back");
            Begin(Path.Combine(run,"none.exe"),run,true);
            Environment.SetEnvironmentVariable("AC6VR_HD_TEXTURES","test-steps");
            if(Profile(run)!=larger) throw new Exception("HD textures: held back in a test too");
            Environment.SetEnvironmentVariable("AC6VR_HD_TEXTURES",null);
            Use(run,false);HeldBack=false;
            if(Profile(run)!=plain || Look(run).Held) throw new Exception("HD textures: held back for good");
            string bin=Path.Combine(Folder(run),Tools);
            for(int i=0;i<Known.GetLength(0);++i){ string file=Path.Combine(bin,Known[i,0]);Directory.CreateDirectory(Path.GetDirectoryName(file));File.WriteAllText(file,"x"); }
            bool refused=false;
            try { Check(bin); } catch(GameData.Failure) { refused=true; }
            if(!refused) throw new Exception("HD textures: an unknown program accepted");
            string[] worn=Worn("a\r\nOwn parts: HD_M_1010\r\n[I] Own parts: HD_M_1080 BD_M_8070 WP_L_1820 WP_A_9900 WP_R_1820 ..\\..\\ab\r\nend");
            if(String.Join(",",worn)!="hd_m_1080.partsbnd.dcx,bd_m_8070.partsbnd.dcx,wp_1820.tpf.dcx" || Worn("nothing").Length!=0 ||
               String.Join(",",First(new[]{"a","wp_1820.tpf.dcx","hd_m_1080.partsbnd.dcx","z"},worn))!="hd_m_1080.partsbnd.dcx,wp_1820.tpf.dcx,a,z") throw new Exception("HD textures: worn parts first");
            TestGrey();TestCalm();TestAgain();TestAreas();
            TestLook(run);
        } finally {
            HeldBack=held;
            Environment.SetEnvironmentVariable("AC6VR_HD_TEXTURES",asked);
            Directory.Delete(root,true);
        }
    }
}
