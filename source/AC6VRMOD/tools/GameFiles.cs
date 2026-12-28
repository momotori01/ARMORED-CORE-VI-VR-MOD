using System;
using System.Collections.Generic;
using System.IO;
using System.Numerics;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;

// The files inside the archives of the player's own AC6 (Data0 to Data3). They are only read. The key is in the game program.
// Archive layout: github.com/soulsmods/SoulsFormats (BHD5, BND4, DCX).
static partial class GameData
{
    // What the items of the list are made from: one for all of them, every index is read once.
    internal sealed class Source
    {
        public readonly string Game;
        readonly byte[][] index=new byte[4][];
        public Source(string game) { Game=game; }
        // By its path in the game, as "/sfx/sfxbnd_m00.ffxbnd.dcx": unpacked, whichever archive holds it.
        public byte[] File(string path)
        {
            for(int i=0;i<index.Length;++i){
                if(index[i]==null) index[i]=Index(Game,i);
                byte[] raw;
                try { raw=Read(Game,i,index[i],path); } catch(FileNotFoundException e) { if(e.Message!=path) throw;continue; }
                return raw.Length>76 && raw[0]=='D' && raw[1]=='C' && raw[2]=='X'?Unpack(Game,raw):raw;
            }
            throw new InvalidDataException("not in this version of the game: "+path);
        }
        // The one file of a BND4 whose name ends so.
        public static byte[] Part(byte[] pack,string end)
        {
            foreach(var p in Parts(pack)) if(p.Key.EndsWith(end,StringComparison.Ordinal)) return p.Value();
            throw new InvalidDataException("not in this version of the game: "+end);
        }
        // Everything in a BND4: the name, and how to get its bytes.
        public static IEnumerable<KeyValuePair<string,Func<byte[]>>> Parts(byte[] pack)
        {
            if(Encoding.ASCII.GetString(pack,0,4)!="BND4") throw new InvalidDataException("BND4");
            int n=BitConverter.ToInt32(pack,12);
            long head=BitConverter.ToInt64(pack,0x20);
            if(n<0 || head<0x24 || head>0x1000 || 0x40+n*head>pack.Length) throw new InvalidDataException("BND4 entries");
            for(int i=0;i<n;++i){
                int q=(int)(0x40+i*head+8), text=BitConverter.ToInt32(pack,q+24), end=text;
                while(pack[end]!=0 || pack[end+1]!=0) end+=2;
                int at=BitConverter.ToInt32(pack,q+16), size=(int)BitConverter.ToInt64(pack,q);
                yield return new KeyValuePair<string,Func<byte[]>>(Encoding.Unicode.GetString(pack,text,end-text),delegate {
                    var part=new byte[size];
                    Buffer.BlockCopy(pack,at,part,0,size);
                    return part;
                });
            }
        }
    }

    // A table of the game's texts (FMG): number -> text. Runs of numbers, then where the text of each is.
    internal static Dictionary<int,string> Texts(byte[] b)
    {
        int runs=BitConverter.ToInt32(b,12), count=BitConverter.ToInt32(b,16);
        long list=BitConverter.ToInt64(b,24);
        if(b[2]!=2 || runs<0 || 40+16L*runs>b.Length || count<0 || list<40 || list+8L*count>b.Length) throw new InvalidDataException("FMG");
        var all=new Dictionary<int,string>();
        for(int r=0;r<runs;++r){
            int q=40+16*r, index=BitConverter.ToInt32(b,q), first=BitConverter.ToInt32(b,q+4), last=BitConverter.ToInt32(b,q+8);
            if(index<0 || last<first || (long)index+last-first>=count) throw new InvalidDataException("FMG numbers");
            for(int i=0;i<=last-first;++i){
                long text=BitConverter.ToInt64(b,(int)list+8*(index+i));
                if(text==0) continue;
                if(text<0 || text>b.Length-2) throw new InvalidDataException("FMG text");
                int end=(int)text;
                while(b[end]!=0 || b[end+1]!=0) end+=2;
                all[first+i]=Encoding.Unicode.GetString(b,(int)text,end-(int)text);
            }
        }
        return all;
    }
    // The titles of the missions, by the number of the mission. `language`: a folder of the game's texts, jpnjp or engus.
    internal static Dictionary<int,string> MissionNames(Source game,string language)
    {
        return Texts(Source.Part(game.File("/msg/"+language+"/menu.msgbnd.dcx"),"\\ミッション名.fmg"));
    }
    // A line of AC6VR.mission.txt that is a number and "cold" or "running", and nothing else: no note, no range.
    static readonly Regex Untitled=new Regex(@"(?m)^([ \t]*(\d{1,5})[ \t]+(?:cold|running))[ \t]*(?=\r?$)",RegexOptions.CultureInvariant);
    internal static string Titled(string text,Dictionary<int,string> ja,Dictionary<int,string> en)
    {
        return Untitled.Replace(text,m=>{
            int number=int.Parse(m.Groups[2].Value,System.Globalization.CultureInfo.InvariantCulture);
            var both=new List<string>();
            foreach(var names in new[]{ja,en}){
                string name;
                if(names==null || !names.TryGetValue(number,out name)) continue;
                name=Regex.Replace(name,@"[\s\p{C}]+"," ").Trim();
                if(name!="" && name.Length<=100 && !both.Contains(name)) both.Add(name);
            }
            return both.Count==0?m.Value:m.Groups[1].Value+"  # "+string.Join(" / ",both);
        });
    }

    // Steam may write to the file, or replace it, meanwhile.
    internal static byte[] Shared(string path)
    {
        using(var f=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete)) {
            var all=new byte[f.Length];
            for(int n=0;n<all.Length;) { int got=f.Read(all,n,all.Length-n);if(got<1) throw new EndOfStreamException(path);n+=got; }
            return all;
        }
    }
    [DllImport("kernel32.dll")] static extern bool FreeLibrary(IntPtr module);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)] static extern IntPtr LoadLibraryExW(string path,IntPtr file,uint flags);
    [DllImport("kernel32.dll",CharSet=CharSet.Ansi)] static extern IntPtr GetProcAddress(IntPtr module,string name);
    [UnmanagedFunctionPointer(CallingConvention.Winapi)]
    delegate long Oodle(byte[] src,long srcSize,byte[] dst,long dstSize,int fuzz,int crc,int verbose,IntPtr window,long windowSize,
                        IntPtr callback,IntPtr user,IntPtr scratch,long scratchSize,int phase);

    static byte[] Der(byte[] b,ref int i)
    {
        int n=b[i+1];
        i+=2;
        if((n & 0x80)!=0){
            int k=n & 0x7f;
            for(n=0;k>0;--k) n=n<<8|b[i++];
        }
        var r=new byte[n];
        Buffer.BlockCopy(b,i,r,0,n);
        i+=n;
        return r;
    }
    static BigInteger Number(byte[] big,int at,int n)
    {
        var little=new byte[n+1];
        for(int i=0;i<n;++i) little[n-1-i]=big[at+i];
        return new BigInteger(little);
    }
    static byte[] Plain(byte[] raw,int at,int size,BigInteger e,BigInteger n)
    {
        byte[] little=BigInteger.ModPow(Number(raw,at,size),e,n).ToByteArray();
        var r=new byte[size-1];
        for(int i=0;i<size-1 && i<little.Length;++i) r[size-2-i]=little[i];
        return r;
    }
    static ulong Name(string path)
    {
        ulong h=0;
        unchecked { foreach(char c in path) h=h*0x85+c; }
        return h;
    }
    // The header, the list that each name belongs to, and the keys of the files. False: one is not where it belongs.
    static bool Part(byte[] raw,int size,BigInteger e,BigInteger n,byte[] plain,string[] paths)
    {
        var done=new bool[plain.Length/(size-1)];
        Func<long,long,bool> need=(at,length)=>{
            if(at<0 || length<0 || length>plain.Length || at>plain.Length-length) return false;
            for(int k=(int)(at/(size-1));k*(long)(size-1)<at+length;++k) if(!done[k]){
                done[k]=true;
                Buffer.BlockCopy(Plain(raw,k*size,size,e,n),0,plain,k*(size-1),size-1);
            }
            return true;
        };
        if(!need(0,0x18)) return false;
        int lists=BitConverter.ToInt32(plain,0x10), start=BitConverter.ToInt32(plain,0x14);
        if(lists<1) return false;
        foreach(string path in paths){
            ulong want=Name(path);
            int mine=start+8*(int)(want%(ulong)lists);
            if(!need(mine,8)) return false;
            int count=BitConverter.ToInt32(plain,mine), at=BitConverter.ToInt32(plain,mine+4), j=0;
            if(count<1 || !need(at,40L*count)) return false;
            while(j<count && BitConverter.ToUInt64(plain,at+40*j)!=want) ++j;
            if(j==count) return false;
            long key=BitConverter.ToInt64(plain,at+40*j+32);
            if(key!=0 && (!need(key,20) || !need(key,20+16L*BitConverter.ToInt32(plain,(int)key+16)))) return false;
        }
        return true;
    }
    // The plain index of Data<number>. Its public key is plain text in the game program.
    internal static byte[] Index(string game,int number) { return Index(game,"Data"+number); }
    // With paths: only what Read() needs for these files is made plain, the rest stays zero. A whole index takes some 16 seconds of one processor.
    internal static byte[] Index(string game,string name,params string[] paths)
    {
        byte[] raw=Shared(Path.Combine(game,name+".bhd"));
        string exe=Encoding.GetEncoding(28591).GetString(Shared(Path.Combine(game,"armoredcore6.exe")));
        foreach(Match m in Regex.Matches(exe,"-----BEGIN RSA PUBLIC KEY-----([A-Za-z0-9+/=\\s]{64,4096})-----END RSA PUBLIC KEY-----")){
            int i=0;
            byte[] body=Der(Convert.FromBase64String(Regex.Replace(m.Groups[1].Value,"\\s","")),ref i);
            i=0;
            byte[] modulus=Der(body,ref i), exponent=Der(body,ref i);
            int skip=0;
            while(modulus[skip]==0) ++skip;
            int size=modulus.Length-skip;
            BigInteger n=Number(modulus,0,modulus.Length), e=Number(exponent,0,exponent.Length);
            if(raw.Length<size) continue;
            byte[] first=Plain(raw,0,size,e,n);
            if(first[0]!='B' || first[1]!='H' || first[2]!='D' || first[3]!='5') continue;
            int blocks=(raw.Length+size-1)/size;
            if(raw.Length%size!=0) throw new InvalidDataException("index size");
            var plain=new byte[blocks*(size-1)];
            if(paths.Length>0 && Part(raw,size,e,n,plain,paths)) return plain;
            System.Threading.Tasks.Parallel.For(0,blocks,k=>Buffer.BlockCopy(Plain(raw,k*size,size,e,n),0,plain,k*(size-1),size-1));
            return plain;
        }
        throw new InvalidDataException("no key fits "+name);
    }
    internal static byte[] Read(string game,int number,byte[] b,string path) { return Read(game,"Data"+number,b,path); }
    internal static byte[] Read(string game,string name,byte[] b,string path)
    {
        ulong want=Name(path);
        int buckets=BitConverter.ToInt32(b,0x10), start=BitConverter.ToInt32(b,0x14);
        for(int k=0;k<buckets;++k){
            int n=BitConverter.ToInt32(b,start+8*k), at=BitConverter.ToInt32(b,start+8*k+4);
            for(int j=0;j<n;++j){
                int q=at+40*j;
                if(BitConverter.ToUInt64(b,q)!=want) continue;
                int padded=BitConverter.ToInt32(b,q+8), size=BitConverter.ToInt32(b,q+12);
                long offset=BitConverter.ToInt64(b,q+16), aes=BitConverter.ToInt64(b,q+32);
                if(padded<=0 || padded>1<<28 || size>padded) throw new InvalidDataException(path);
                var data=new byte[padded];
                using(var f=new FileStream(Path.Combine(game,name+".bdt"),FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete)){
                    f.Position=offset;
                    for(int got=0;got<padded;){
                        int r=f.Read(data,got,padded-got);
                        if(r<=0) throw new EndOfStreamException(path);
                        got+=r;
                    }
                }
                if(aes!=0){
                    var key=new byte[16];
                    Buffer.BlockCopy(b,(int)aes,key,0,16);
                    using(var a=Aes.Create()){
                        a.Mode=CipherMode.ECB;a.Padding=PaddingMode.None;a.Key=key;
                        using(var d=a.CreateDecryptor()){
                            int ranges=BitConverter.ToInt32(b,(int)aes+16);
                            for(int r=0;r<ranges;++r){
                                long lo=BitConverter.ToInt64(b,(int)aes+20+16*r), hi=BitConverter.ToInt64(b,(int)aes+28+16*r);
                                if(lo==-1 || hi==-1 || lo==hi) continue;
                                byte[] clear=d.TransformFinalBlock(data,(int)lo,(int)(hi-lo));
                                Buffer.BlockCopy(clear,0,data,(int)lo,clear.Length);
                            }
                        }
                    }
                }
                if(size>0 && size<padded) Array.Resize(ref data,size);
                return data;
            }
        }
        throw new FileNotFoundException(path);
    }
    internal static int Big(byte[] b,int i) { return b[i]<<24|b[i+1]<<16|b[i+2]<<8|b[i+3]; }
    internal static byte[] Unpack(string game,byte[] data)
    {
        if(Encoding.ASCII.GetString(data,0,3)!="DCX" || Encoding.ASCII.GetString(data,40,4)!="KRAK") throw new InvalidDataException("DCX");
        int size=Big(data,28), packed=Big(data,32);
        if(size<=0 || size>1<<30 || packed<=0 || packed>data.Length-76) throw new InvalidDataException("DCX size");
        IntPtr module=LoadLibraryExW(Path.Combine(game,"oo2core_8_win64.dll"),IntPtr.Zero,8);
        if(module==IntPtr.Zero) throw new DllNotFoundException("oo2core_8_win64.dll");
        try {
            IntPtr entry=GetProcAddress(module,"OodleLZ_Decompress");
            if(entry==IntPtr.Zero) throw new DllNotFoundException("oo2core_8_win64.dll");
            var call=(Oodle)Marshal.GetDelegateForFunctionPointer(entry,typeof(Oodle));
            var src=new byte[packed];
            Buffer.BlockCopy(data,76,src,0,packed);
            var dst=new byte[size+256];
            if(call(src,packed,dst,size,1,1,0,IntPtr.Zero,0,IntPtr.Zero,IntPtr.Zero,IntPtr.Zero,0,3)!=size) throw new InvalidDataException("Oodle");      // 1, 1: safe against damaged data; look at its checksums
            return dst;
        } finally { FreeLibrary(module); }           // Steam can replace it again
    }
}
