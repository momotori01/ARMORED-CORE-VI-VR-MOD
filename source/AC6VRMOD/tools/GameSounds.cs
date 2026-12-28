using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

// The clicks of the switches in the cockpit as plain samples, out of the player's own AC6. The game's sound engine is a tenth of a
// second behind (docs/switch_sound.md): under a finger that is late, so the MOD plays these few itself. If they cannot be made the
// engine plays them as before. File layout read by src/click_sound.hpp.
// The recordings are Vorbis (xiph.org/vorbis/doc/Vorbis_I_spec.html) as Wwise packs it: without its first two headers, and with
// numbers for the code books, which are in the game program.
static partial class GameData
{
    // The sound archive has names of its own: a bank by its file, a recording by the number that own_sounds.hpp has for it.
    static readonly KeyValuePair<string,uint>[] clicks={new KeyValuePair<string,uint>("/fe_menu.bnk",232190872),
        new KeyValuePair<string,uint>("/weapon_enemy.bnk",126028563),new KeyValuePair<string,uint>("/bomb.bnk",90269231)};
    static byte[] Clicks(Source game)
    {
        byte[] index=Index(game.Game,"sd\\sd",Array.ConvertAll(clicks,c=>c.Key)), books=Shared(Path.Combine(game.Game,"armoredcore6.exe"));
        var all=new MemoryStream();
        var to=new BinaryWriter(all);
        to.Write(Encoding.ASCII.GetBytes("AC6CLICK"));
        to.Write(1);
        to.Write(clicks.Length);
        foreach(var c in clicks){
            var v=new Vorbis(Recording(Read(game.Game,"sd\\sd",index,c.Key),c.Value),books);
            short[] mono=v.Mono();
            to.Write(c.Value);
            to.Write(v.Rate);
            to.Write(mono.Length);
            foreach(short s in mono) to.Write(s);
        }
        return all.ToArray();
    }
    // One recording of a bank (BKHD, DIDX, DATA).
    internal static byte[] Recording(byte[] bank,uint number)
    {
        int list=0, listed=0, data=0;
        for(int at=0;at+8<=bank.Length;){
            string name=Encoding.ASCII.GetString(bank,at,4);
            int size=BitConverter.ToInt32(bank,at+4);
            if(size<0 || size>bank.Length-at-8) throw new InvalidDataException("bank");
            if(name=="DIDX") { list=at+8;listed=size/12; }
            if(name=="DATA") data=at+8;
            at+=8+size;
        }
        for(int i=0;i<listed && data!=0;++i){
            if(BitConverter.ToUInt32(bank,list+12*i)!=number) continue;
            int at=BitConverter.ToInt32(bank,list+12*i+4), size=BitConverter.ToInt32(bank,list+12*i+8);
            if(at<0 || size<=0 || size>bank.Length-data-at) throw new InvalidDataException("bank");
            var r=new byte[size];
            Buffer.BlockCopy(bank,data+at,r,0,size);
            return r;
        }
        throw new InvalidDataException("not in this version of the game: "+number);
    }

    // Short recordings only: nothing here is made to be fast. Sums and products alone, so that every PC comes to the same samples.
    internal sealed class Vorbis
    {
        public readonly int Rate, Channels;
        readonly int total, shorter, longer;
        readonly List<byte[]> packets=new List<byte[]>();
        readonly byte[] exe;
        Book[] books;
        Floor[] floors;
        Residue[] residues;
        Mapping[] mappings;
        int[][] modes;                                  // long, mapping
        int modeBits;

        sealed class Bits
        {
            readonly byte[] b;
            readonly int end;                           // in bits
            int at;
            public bool Over;                           // past the end: zeros from there on
            public Bits(byte[] bytes,int from,int size) { b=bytes;at=8*from;end=8*(from+size);if(from<0 || size<0 || from+size>b.Length) throw new InvalidDataException("vorbis"); }
            public uint Get(int n)
            {
                uint v=0;
                if(at+n>end) { Over=true;at=end;return 0; }
                for(int i=0;i<n;++i,++at) v|=(uint)(b[at>>3]>>(at&7)&1)<<i;
                return v;
            }
            public int Int(int n) { return (int)Get(n); }
            public bool Flag() { return Get(1)!=0; }
        }
        static int Log(int v) { int n=0;for(;v>0;v>>=1) ++n;return n; }

        sealed class Book
        {
            public int Dim, Count;
            int[] left, right;                          // the tree: a node, or ~entry
            int nodes=1;
            float[] vectors;
            public Book(Bits i)
            {
                Dim=i.Int(4);Count=i.Int(14);
                if(Dim<1 || Count<1) throw new InvalidDataException("vorbis book");
                var length=new int[Count];
                if(i.Flag()){
                    int now=i.Int(5)+1;
                    for(int c=0;c<Count;++now){
                        int n=i.Int(Log(Count-c));
                        if(now>32 || n>Count-c || i.Over) throw new InvalidDataException("vorbis book");
                        for(;n>0;--n) length[c++]=now;
                    }
                }else{
                    int bits=i.Int(3);
                    bool sparse=i.Flag();
                    if(bits==0 || bits>5) throw new InvalidDataException("vorbis book");
                    for(int c=0;c<Count;++c) if(!sparse || i.Flag()) length[c]=i.Int(bits)+1;
                }
                Tree(length);
                if(i.Flag()){
                    float low=Number(i.Get(32)), step=Number(i.Get(32));
                    int bits=i.Int(4)+1, values=1;
                    bool sum=i.Flag();
                    for(;Power(values+1)<=Count;) ++values;
                    var v=new int[values];
                    for(int c=0;c<values;++c) v[c]=i.Int(bits);
                    vectors=new float[Count*Dim];
                    for(int c=0;c<Count;++c){
                        float last=0;
                        for(int d=0,rest=c;d<Dim;++d,rest/=values){
                            float x=v[rest%values]*step+low+last;
                            if(sum) last=x;
                            vectors[c*Dim+d]=x;
                        }
                    }
                }
                if(i.Over) throw new InvalidDataException("vorbis book");
            }
            long Power(int v) { long p=1;for(int d=0;d<Dim && p<=Count;++d) p*=v;return p; }
            static float Number(uint v)
            {
                double x=v & 0x1fffff;
                for(int e=(int)(v>>21&0x3ff)-788;e!=0;e+=e<0?1:-1) x*=e<0?.5:2;
                return (float)((v>>31)!=0?-x:x);
            }
            // Every entry gets the lowest code of its length that is still free.
            void Tree(int[] length)
            {
                int used=0;
                foreach(int n in length) if(n>0) ++used;
                left=new int[2*Count+64];right=new int[2*Count+64];
                for(int e=0;e<length.Length;++e) if(length[e]>0){
                    if(used==1) { left[0]=right[0]=~e;break; }
                    if(!Put(0,length[e],e)) throw new InvalidDataException("vorbis book");
                }
            }
            bool Put(int node,int depth,int entry)
            {
                for(int side=0;side<2;++side){
                    var next=side==0?left:right;
                    if(depth==1) { if(next[node]!=0) continue;next[node]=~entry;return true; }
                    if(next[node]<0) continue;
                    if(next[node]==0) {
                        if(nodes+1>=left.Length) { Array.Resize(ref left,2*left.Length);Array.Resize(ref right,2*right.Length);next=side==0?left:right; }
                        next[node]=nodes++;
                    }
                    if(Put(next[node],depth-1,entry)) return true;
                }
                return false;
            }
            public int Entry(Bits i)
            {
                int n=0;
                for(int depth=0;depth<33;++depth){
                    n=i.Flag()?right[n]:left[n];
                    if(i.Over) return 0;
                    if(n<0) return ~n;
                    if(n==0) break;
                }
                throw new InvalidDataException("vorbis code");
            }
            public void Add(Bits i,float[] to,int at,int step)
            {
                int e=Entry(i);
                if(i.Over) return;
                if(vectors==null) throw new InvalidDataException("vorbis book");
                for(int d=0;d<Dim;++d,at+=step) if(at<to.Length) to[at]+=vectors[e*Dim+d];
            }
        }

        // The shape of the spectrum: a line through some points.
        sealed class Floor
        {
            readonly int[] parts, dims, subs, master;
            readonly int[][] sub;
            readonly int mult;
            readonly List<int> x=new List<int>();
            readonly int[] sorted;
            public Floor(Bits i)
            {
                parts=new int[i.Int(5)];
                int most=-1;
                for(int p=0;p<parts.Length;++p) most=Math.Max(most,parts[p]=i.Int(4));
                dims=new int[most+1];subs=new int[most+1];master=new int[most+1];sub=new int[most+1][];
                for(int c=0;c<=most;++c){
                    dims[c]=i.Int(3)+1;subs[c]=i.Int(2);
                    if(subs[c]>0) master[c]=i.Int(8);
                    sub[c]=new int[1<<subs[c]];
                    for(int s=0;s<sub[c].Length;++s) sub[c][s]=i.Int(8)-1;
                }
                mult=i.Int(2)+1;
                int range=i.Int(4);
                x.Add(0);x.Add(1<<range);
                foreach(int p in parts) for(int d=0;d<dims[p];++d) x.Add(i.Int(range));
                sorted=new int[x.Count];
                for(int k=0;k<sorted.Length;++k) sorted[k]=k;
                Array.Sort(sorted,(a,b)=>x[a]-x[b]);
            }
            public int[] Points(Bits i,Book[] books)
            {
                if(!i.Flag()) return null;
                var y=new int[x.Count];
                int bits=Log(new[]{256,128,86,64}[mult-1]-1), at=2;
                y[0]=i.Int(bits);y[1]=i.Int(bits);
                foreach(int p in parts){
                    int v=subs[p]>0?books[master[p]].Entry(i):0;
                    for(int d=0;d<dims[p];++d,v>>=subs[p]) { int b=sub[p][v&(1<<subs[p])-1];y[at++]=b<0?0:books[b].Entry(i); }
                }
                return i.Over?null:y;
            }
            static int Between(int x0,int y0,int x1,int y1,int at) { int d=(y1<y0?y0-y1:y1-y0)*(at-x0)/(x1-x0);return y1<y0?y0-d:y0+d; }
            public void Curve(int[] y,float[] spectrum,double[] loud)
            {
                int range=new[]{256,128,86,64}[mult-1];
                var on=new bool[y.Length];
                var final=new int[y.Length];
                on[0]=on[1]=true;final[0]=y[0];final[1]=y[1];
                for(int k=2;k<y.Length;++k){
                    int low=0, high=1;
                    for(int j=0;j<k;++j) { if(x[j]<x[k] && x[j]>x[low]) low=j;if(x[j]>x[k] && x[j]<x[high]) high=j; }
                    int guess=Between(x[low],final[low],x[high],final[high],x[k]), up=range-guess, down=guess, v=y[k];
                    final[k]=guess;
                    if(v==0) continue;
                    on[low]=on[high]=on[k]=true;
                    if(v>=2*Math.Min(up,down)) final[k]=up>down?v:guess-v+up-1;
                    else final[k]=(v&1)!=0?guess-(v+1)/2:guess+v/2;
                }
                int lx=0, ly=final[sorted[0]]*mult;
                foreach(int k in sorted){
                    if(!on[k] || x[k]==0) continue;
                    Line(lx,ly,x[k],final[k]*mult,spectrum,loud);
                    lx=x[k];ly=final[k]*mult;
                }
                Line(lx,ly,spectrum.Length,ly,spectrum,loud);
            }
            static void Line(int x0,int y0,int x1,int y1,float[] s,double[] loud)
            {
                if(x1<=x0) return;
                int dy=y1-y0, whole=dy/(x1-x0), step=dy<0?whole-1:whole+1, rest=Math.Abs(dy)-Math.Abs(whole*(x1-x0)), error=0, y=y0;
                for(int at=x0;at<x1;++at){
                    if(at>x0) { error+=rest;if(error>=x1-x0) { error-=x1-x0;y+=step; }else y+=whole; }
                    if(at<s.Length) s[at]=(float)(s[at]*loud[Math.Max(0,Math.Min(255,y))]);
                }
            }
        }

        sealed class Residue
        {
            readonly int type, begin, end, size, kinds, code;
            readonly int[,] book;
            public Residue(Bits i)
            {
                type=i.Int(2);begin=i.Int(24);end=i.Int(24);size=i.Int(24)+1;kinds=i.Int(6)+1;code=i.Int(8);
                if(type>2) throw new InvalidDataException("vorbis residue");
                var has=new int[kinds];
                for(int k=0;k<kinds;++k) { int low=i.Int(3);has[k]=(i.Flag()?i.Int(5):0)*8+low; }
                book=new int[kinds,8];
                for(int k=0;k<kinds;++k) for(int p=0;p<8;++p) book[k,p]=(has[k]>>p&1)!=0?i.Int(8):-1;
            }
            public void Read(Bits i,Book[] books,float[][] to,bool[] none,int n)
            {
                if(type!=2) { Vectors(i,books,to,none,n);return; }
                if(Array.TrueForAll(none,x=>x)) return;
                var one=new float[n*to.Length];
                Vectors(i,books,new[]{one},new bool[1],one.Length);
                for(int k=0;k<one.Length;++k) to[k%to.Length][k/to.Length]=one[k];
            }
            void Vectors(Bits i,Book[] books,float[][] to,bool[] none,int n)
            {
                var c=books[code];
                int first=Math.Min(begin,n), parts=(Math.Min(end,n)-first)/size;
                var kind=new int[to.Length,parts+c.Dim];
                for(int pass=0;pass<8;++pass)
                    for(int p=0;p<parts;){
                        if(pass==0) for(int j=0;j<to.Length;++j) if(!none[j]){
                            int v=c.Entry(i);
                            for(int d=c.Dim-1;d>=0;--d,v/=kinds) kind[j,p+d]=v%kinds;
                        }
                        for(int d=0;d<c.Dim && p<parts;++d,++p) for(int j=0;j<to.Length;++j){
                            int b=none[j]?-1:book[kind[j,p],pass];
                            if(b<0) continue;
                            int at=first+p*size, dim=books[b].Dim;
                            if(type==0) for(int k=0;k<size/dim;++k) books[b].Add(i,to[j],at+k,size/dim);
                            else for(int k=0;k<size;k+=dim) books[b].Add(i,to[j],at+k,1);
                            if(i.Over) return;
                        }
                        if(i.Over) return;
                    }
            }
        }

        sealed class Mapping
        {
            public readonly int[] Loud, Turn, Of, Floor, Residue;
            public Mapping(Bits i,int channels)
            {
                int subs=i.Flag()?i.Int(4)+1:1, steps=i.Flag()?i.Int(8)+1:0;
                Loud=new int[steps];Turn=new int[steps];Of=new int[channels];Floor=new int[subs];Residue=new int[subs];
                for(int k=0;k<steps;++k) { Loud[k]=i.Int(Log(channels-1));Turn[k]=i.Int(Log(channels-1)); }
                if(i.Int(2)!=0) throw new InvalidDataException("vorbis mapping");
                if(subs>1) for(int c=0;c<channels;++c) Of[c]=i.Int(4);
                for(int k=0;k<subs;++k) { i.Int(8);Floor[k]=i.Int(8);Residue[k]=i.Int(8); }
            }
        }

        // Where the program of game 1.09 has the code books: a list of addresses, one more than there are books.
        const long bookList=0x144d95a00;
        const int bookCount=598;
        Book Packed(int n)
        {
            if(n<0 || n>=bookCount) throw new InvalidDataException("vorbis books");
            int list=Place(bookList+8*n), at=Place(BitConverter.ToInt64(exe,list)), next=Place(BitConverter.ToInt64(exe,list+8));
            if(next<=at || next-at>1<<16) throw new InvalidDataException("vorbis books");
            return new Book(new Bits(exe,at,next-at));
        }
        // From an address of the running program to a place in its file.
        int Place(long address)
        {
            int pe=BitConverter.ToInt32(exe,0x3c), optional=pe+24, sections=optional+BitConverter.ToUInt16(exe,pe+20);
            long at=address-BitConverter.ToInt64(exe,optional+24);
            for(int k=0;k<BitConverter.ToUInt16(exe,pe+6);++k){
                int q=sections+40*k;
                uint size=BitConverter.ToUInt32(exe,q+16), from=BitConverter.ToUInt32(exe,q+12), file=BitConverter.ToUInt32(exe,q+20);
                if(at>=from && at+16<=(long)from+size && file+at-from+16<=exe.Length) return (int)(file+at-from);
            }
            throw new InvalidDataException("vorbis books");
        }

        public Vorbis(byte[] riff,byte[] program)
        {
            exe=program;
            int format=0, data=0, size=0;
            if(riff.Length<12 || Encoding.ASCII.GetString(riff,0,4)!="RIFF") throw new InvalidDataException("recording");
            for(int at=12;at+8<=riff.Length;){
                string name=Encoding.ASCII.GetString(riff,at,4);
                int n=BitConverter.ToInt32(riff,at+4);
                if(n<0 || n>riff.Length-at-8) throw new InvalidDataException("recording");
                if(name=="fmt ") format=n==0x42?at+8:0;
                if(name=="data") { data=at+8;size=n; }
                at+=8+n+(n&1);
            }
            if(format==0 || data==0 || BitConverter.ToUInt16(riff,format)!=0xffff) throw new InvalidDataException("recording");
            Channels=BitConverter.ToUInt16(riff,format+2);Rate=BitConverter.ToInt32(riff,format+4);
            int more=format+0x18, first=BitConverter.ToInt32(riff,more+0x14), setup=BitConverter.ToInt32(riff,more+0x10);
            total=BitConverter.ToInt32(riff,more);shorter=1<<riff[more+0x28];longer=1<<riff[more+0x29];
            if(Channels<1 || Channels>2 || Rate!=48000 || total<1 || total>10*Rate || shorter<64 || longer<shorter || longer>8192) throw new InvalidDataException("recording");
            if(setup<0 || first<setup || first>=size) throw new InvalidDataException("recording");
            Setup(new Bits(riff,data+setup+2,BitConverter.ToUInt16(riff,data+setup)));
            for(int at=data+first;at+2<=data+size;){
                var p=new byte[BitConverter.ToUInt16(riff,at)];
                if(p.Length>data+size-at-2) throw new InvalidDataException("recording");
                Buffer.BlockCopy(riff,at+2,p,0,p.Length);
                packets.Add(p);
                at+=2+p.Length;
            }
        }
        void Setup(Bits i)
        {
            books=new Book[i.Int(8)+1];
            for(int k=0;k<books.Length;++k) books[k]=Packed(i.Int(10));
            floors=new Floor[i.Int(6)+1];
            for(int k=0;k<floors.Length;++k) floors[k]=new Floor(i);
            residues=new Residue[i.Int(6)+1];
            for(int k=0;k<residues.Length;++k) residues[k]=new Residue(i);
            mappings=new Mapping[i.Int(6)+1];
            for(int k=0;k<mappings.Length;++k) mappings[k]=new Mapping(i,Channels);
            modes=new int[i.Int(6)+1][];
            for(int k=0;k<modes.Length;++k) modes[k]=new[]{i.Int(1),i.Int(8)};
            modeBits=Log(modes.Length-1);
            if(i.Over) throw new InvalidDataException("vorbis setup");
        }

        // cos(2 pi k/n) for all k, by its series.
        static double[] Circle(int n)
        {
            var c=new double[n];
            for(int k=0;k<n;++k){
                double x=2*3.14159265358979323846*Math.Min(k,n-k)/n, y=x>1.5707963267948966?3.14159265358979323846-x:x, s=1, t=1;
                for(int j=1;j<12;++j) { t*=-y*y/((2*j-1)*(2*j));s+=t; }
                c[k]=x>1.5707963267948966?-s:s;
            }
            return c;
        }
        static double Sine(double x) { double s=x,t=x;for(int j=1;j<12;++j) { t*=-x*x/((2*j)*(2*j+1));s+=t; }return s; }      // 0 to pi/2
        static double Slope(int at,int of) { double s=Sine((at+.5)/of*1.5707963267948966);return Sine(1.5707963267948966*s*s); }

        // Both channels in one, 16 bit.
        public short[] Mono()
        {
            var loud=new double[256];
            loud[255]=1;
            for(int k=254;k>=0;--k) loud[k]=loud[k+1]*0.9389798010476961;                // -140/256 dB
            var circle=new Dictionary<int,double[]>{{shorter,Circle(4*shorter)}};
            if(longer!=shorter) circle[longer]=Circle(4*longer);
            var sum=new double[total+2*longer];
            int middle=0, before=0;                                                     // where the last block has its middle
            for(int p=0;p<packets.Count;++p){
                if(packets[p].Length==0) continue;
                var i=new Bits(packets[p],0,packets[p].Length);
                int mode=i.Int(modeBits);
                if(mode>=modes.Length) throw new InvalidDataException("vorbis mode");
                int n=modes[mode][0]!=0?longer:shorter;
                float[] x=Spectrum(i,mappings[modes[mode][1]],n/2,loud);
                int next=n;
                for(int q=p+1;q<packets.Count;++q) if(packets[q].Length>0) { next=modes[new Bits(packets[q],0,packets[q].Length).Int(modeBits)][0]!=0?longer:shorter;break; }
                int rise=Math.Min(n,before==0?n:before)/2, fall=Math.Min(n,next)/2;
                if(before!=0) middle+=before/4+n/4;
                var c=circle[n];
                for(int k=0;k<n;++k){
                    int at=middle-n/2+k, up=k-(n/4-rise/2), down=k-(3*n/4-fall/2);
                    if(at<0 || at>=sum.Length || up<0 || down>=fall) continue;
                    double w=(up<rise?Slope(up,rise):1)*(down>=0?Slope(fall-1-down,fall):1), v=0;
                    if(before==0 && k<n/2) continue;                                    // nothing comes before the first one
                    for(int j=0;j<n/2;++j) v+=x[j]*c[(int)((2L*k+1+n/2)*(2*j+1)%(4*n))];
                    sum[at]+=w*v;
                }
                before=n;
            }
            var r=new short[total];
            if(middle<total) throw new InvalidDataException("recording too short");
            for(int k=0;k<total;++k) { double v=sum[k]*32768/Channels;r[k]=(short)Math.Max(-32768,Math.Min(32767,v<0?v-.5:v+.5)); }
            return r;
        }
        // The sum of the channels.
        float[] Spectrum(Bits i,Mapping m,int n,double[] loud)
        {
            var points=new int[Channels][];
            var x=new float[Channels][];
            var none=new bool[Channels];
            for(int c=0;c<Channels;++c) { x[c]=new float[n];points[c]=floors[m.Floor[m.Of[c]]].Points(i,books);none[c]=points[c]==null; }
            for(int k=0;k<m.Loud.Length;++k) if(!none[m.Loud[k]] || !none[m.Turn[k]]) none[m.Loud[k]]=none[m.Turn[k]]=false;
            for(int s=0;s<m.Residue.Length;++s){
                var mine=new List<int>();
                for(int c=0;c<Channels;++c) if(m.Of[c]==s) mine.Add(c);
                if(mine.Count>0) residues[m.Residue[s]].Read(i,books,mine.ConvertAll(c=>x[c]).ToArray(),mine.ConvertAll(c=>none[c]).ToArray(),n);
            }
            for(int k=m.Loud.Length-1;k>=0;--k){
                float[] a=x[m.Loud[k]], b=x[m.Turn[k]];
                for(int j=0;j<n;++j){
                    float l=a[j], t=b[j];
                    if(l>0) { if(t>0) b[j]=l-t;else { b[j]=l;a[j]=l+t; } }
                    else { if(t>0) b[j]=l+t;else { b[j]=l;a[j]=l-t; } }
                }
            }
            var sum=new float[n];
            for(int c=0;c<Channels;++c){
                if(points[c]==null) continue;
                floors[m.Floor[m.Of[c]]].Curve(points[c],x[c],loud);
                for(int j=0;j<n;++j) sum[j]+=x[c][j];
            }
            return sum;
        }
    }
}
