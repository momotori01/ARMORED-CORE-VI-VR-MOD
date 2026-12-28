using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

// Pictures from the game's archives: BC7 (Direct3D 11.3 functional specification), and the sheets of the cockpit's sparks.
// The same file as tools/cockpit_spark_sheets.py: "AC6SPK02", side, sheets, mips, then R8 pixels.
static partial class GameData
{
    const int Side=1024, Mips=6;
    static byte[] Sparks(Source game)
    {
        var o=new MemoryStream();
        var w=new BinaryWriter(o);
        w.Write(Encoding.ASCII.GetBytes("AC6SPK02"));
        w.Write((uint)Side);w.Write(2u);w.Write((uint)Mips);
        byte[] common=game.File("/sfx/sfxbnd_commoneffects.ffxbnd.dcx");
        // The 8 steps of the flash of sparks on metal, below them a puff of smoke.
        const int half=Side/2, cell=Side/4;
        float[] steps=Picture(common,"s31400_a",Side,half), smoke=Picture(common,"s20001_a",half,half), flash=new float[Side*Side];
        for(int y=0;y<half;++y) for(int x=0;x<Side;++x){
            // The picture is made for the eye: the light in it is its square. And a soft end before the edge of its cell.
            double dy=y%cell/(cell/2.0)-1, dx=x%cell/(cell/2.0)-1, end=Math.Min(1,Math.Max(0,(1-Math.Sqrt(dx*dx+dy*dy))/.45));
            float v=steps[y*Side+x];
            flash[y*Side+x]=(float)(end*end)*Math.Max(0,v*v-.004f);
        }
        for(int y=0;y<half;++y) Array.Copy(smoke,y*half,flash,(y+half)*Side,half);
        Pixels(w,flash,1.1f);
        // The arcs of electrical damage.
        Pixels(w,Best(Picture(common,"s16001_a",Side,Side)),1.35f);
        return o.ToArray();
    }
    static float[] Picture(byte[] pack,string name,int wide,int high)
    {
        if(Encoding.ASCII.GetString(pack,0,4)!="BND4") throw new InvalidDataException("BND4");
        int n=BitConverter.ToInt32(pack,12);
        long head=BitConverter.ToInt64(pack,0x20);
        if(n<0 || head<0x24 || head>0x1000 || 0x40+n*head>pack.Length) throw new InvalidDataException("BND4 entries");
        for(int i=0;i<n;++i){
            int q=(int)(0x40+i*head+8);
            int text=BitConverter.ToInt32(pack,q+24), end=text;
            while(pack[end]!=0 || pack[end+1]!=0) end+=2;
            if(!Encoding.Unicode.GetString(pack,text,end-text).EndsWith("\\"+name+".tpf",StringComparison.Ordinal)) continue;
            int at=BitConverter.ToInt32(pack,q+16), size=(int)BitConverter.ToInt64(pack,q);
            int dds=at;
            while(dds<at+size && !(pack[dds]=='D' && pack[dds+1]=='D' && pack[dds+2]=='S' && pack[dds+3]==' ')) ++dds;
            int h=BitConverter.ToInt32(pack,dds+12), v=BitConverter.ToInt32(pack,dds+16), kind=BitConverter.ToInt32(pack,dds+128);
            if(h<4 || v<4 || h>4096 || v>4096 || (h & h-1)!=0 || (v & v-1)!=0 || (long)h*wide!=(long)v*high || Encoding.ASCII.GetString(pack,dds+84,4)!="DX10" ||
               kind!=98 && kind!=99 || dds+148+v*h>at+size) throw new InvalidDataException(name);
            float[] a=Cover(pack,dds+148,v,h);
            if(v!=wide && v!=h) throw new InvalidDataException(name);
            return v==wide?a:Resize(a,v,wide);
        }
        throw new FileNotFoundException(name);
    }
    // Brightness for the best covered 2 percent.
    static float[] Best(float[] a)
    {
        var lit=new List<float>();
        foreach(float v in a) if(v>.1f) lit.Add(v);
        lit.Sort();
        double place=.98*(lit.Count-1);
        int low=(int)place;
        float top=(float)(lit[low]+(lit[Math.Min(low+1,lit.Count-1)]-lit[low])*(place-low));
        for(int i=0;i<a.Length;++i) a[i]=Math.Min(1,Math.Max(0,a[i]/top));
        return a;
    }
    // All mips. Thin lines would fade away in a plain average.
    static void Pixels(BinaryWriter w,float[] a,float keep)
    {
        for(int m=0,s=Side;m<Mips;++m,s/=2){
            var row=new byte[s*s];
            for(int i=0;i<row.Length;++i) row[i]=(byte)(a[i]*255+.5f);
            w.Write(row);
            var half=new float[s/2*(s/2)];
            for(int y=0;y<s/2;++y) for(int x=0;x<s/2;++x)
                half[y*(s/2)+x]=Math.Min(1,(a[2*y*s+2*x]+a[2*y*s+2*x+1]+a[(2*y+1)*s+2*x]+a[(2*y+1)*s+2*x+1])*.25f*keep);
            a=half;
        }
    }
    static float Cubic(float x)
    {
        x=Math.Abs(x);
        return x<1?(1.5f*x-2.5f)*x*x+1:x<2?((-.5f*x+2.5f)*x-4)*x+2:0;
    }
    static float[] Resize(float[] a,int from,int to)
    {
        if(from==to) return a;
        if(from>to) throw new InvalidDataException("picture size");
        for(int pass=0;pass<2;++pass){       // rows, then columns: each pass resizes x and turns the picture
            int lines=a.Length/from;
            var b=new float[to*lines];
            for(int x=0;x<to;++x){
                float centre=(x+.5f)*from/to;
                int first=Math.Max(0,(int)(centre-2+.5f)), last=Math.Min(from,(int)(centre+2+.5f));
                float sum=0;
                var k=new float[last-first];
                for(int i=first;i<last;++i) sum+=k[i-first]=Cubic(i+.5f-centre);
                for(int y=0;y<lines;++y){
                    float v=0;
                    for(int i=first;i<last;++i) v+=a[y*from+i]*k[i-first]/sum;
                    b[x*lines+y]=Math.Min(1,Math.Max(0,v));
                }
            }
            a=b;
        }
        return a;
    }

    // ---- BC7
    static readonly int[,] Mode={ // subsets, partition, rotation, index select, colour, alpha, own p, shared p, index, second index
        {3,4,0,0,4,0,1,0,3,0},{2,6,0,0,6,0,0,1,3,0},{3,6,0,0,5,0,0,0,2,0},{2,6,0,0,7,0,1,0,2,0},
        {1,0,2,1,5,6,0,0,2,3},{1,0,2,0,7,8,0,0,2,2},{1,0,0,0,7,7,1,0,4,0},{2,6,0,0,5,5,1,0,2,0}};
    static readonly int[][] Weight={null,null,new[]{0,21,43,64},new[]{0,9,18,27,37,46,55,64},new[]{0,4,9,13,17,21,26,30,34,38,43,47,51,55,60,64}};
    static readonly ushort[] Two={
        0xcccc,0x8888,0xeeee,0xecc8,0xc880,0xfeec,0xfec8,0xec80,0xc800,0xffec,0xfe80,0xe800,0xffe8,0xff00,0xfff0,0xf000,
        0xf710,0x008e,0x7100,0x08ce,0x008c,0x7310,0x3100,0x8cce,0x088c,0x3110,0x6666,0x366c,0x17e8,0x0ff0,0x718e,0x399c,
        0xaaaa,0xf0f0,0x5a5a,0x33cc,0x3c3c,0x55aa,0x9696,0xa55a,0x73ce,0x13c8,0x324c,0x3bdc,0x6996,0xc33c,0x9966,0x0660,
        0x0272,0x04e4,0x4e40,0x2720,0xc936,0x936c,0x39c6,0x639c,0x9336,0x9cc6,0x817e,0xe718,0xccf0,0x0fcc,0x7744,0xee22};
    static readonly uint[] Three={
        0xaa685050,0x6a5a5040,0x5a5a4200,0x5450a0a8,0xa5a50000,0xa0a05050,0x5555a0a0,0x5a5a5050,0xaa550000,0xaa555500,0xaaaa5500,0x90909090,0x94949494,0xa4a4a4a4,0xa9a59450,0x2a0a4250,
        0xa5945040,0x0a425054,0xa5a5a500,0x55a0a0a0,0xa8a85454,0x6a6a4040,0xa4a45000,0x1a1a0500,0x0050a4a4,0xaaa59090,0x14696914,0x69691400,0xa08585a0,0xaa821414,0x50a4a450,0x6a5a0200,
        0xa9a58000,0x5090a0a8,0xa8a09050,0x24242424,0x00aa5500,0x24924924,0x24499224,0x50a50a50,0x500aa550,0xaaaa4444,0x66660000,0xa5a0a5a0,0x50a050a0,0x69286928,0x44aaaa44,0x66666600,
        0xaa444444,0x54a854a8,0x95809580,0x96969600,0xa85454a8,0x80959580,0xaa141414,0x96960000,0xaaaa1414,0xa05050a0,0xa0a5a5a0,0x96000000,0x40804080,0xa9a8a9a8,0xaaaaaa44,0x2a4a5254};
    static readonly byte[] Anchor2={
        15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,2,8,2,2,8,8,15,2,8,2,2,8,8,2,2,15,15,6,8,2,8,15,15,2,8,2,2,2,15,15,6,6,2,6,8,15,15,2,2,15,15,15,15,15,2,2,15};
    static readonly byte[] Anchor3A={
        3,3,15,15,8,3,15,15,8,8,6,6,6,5,3,3,3,3,8,15,3,3,6,10,5,8,8,6,8,5,15,15,8,15,3,5,6,10,8,15,15,3,15,5,15,15,15,15,3,15,5,5,5,8,5,10,5,10,8,13,15,12,3,3};
    static readonly byte[] Anchor3B={
        15,8,8,3,15,15,3,8,15,15,15,15,15,15,15,8,15,8,15,3,15,8,15,8,3,15,6,10,15,15,10,8,15,3,15,10,10,8,9,10,6,15,8,15,3,6,6,8,15,3,15,15,15,15,15,15,15,15,15,15,3,15,15,8};
    static int Bits(byte[] b,int at,ref int bit,int n)
    {
        int v=0;
        for(int i=0;i<n;++i,++bit) v|=(b[at+(bit>>3)]>>(bit & 7) & 1)<<i;
        return v;
    }
    // The brightest colour times alpha of the first mip, 0..1.
    static float[] Cover(byte[] b,int at,int wide,int high)
    {
        var a=new float[wide*high];
        System.Threading.Tasks.Parallel.For(0,high/4,by=>{
            var rgba=new int[64];
            for(int bx=0;bx<wide/4;++bx){
                Block(b,at+16*(by*(wide/4)+bx),rgba);
                for(int i=0;i<16;++i) a[(4*by+i/4)*wide+4*bx+i%4]=Math.Max(rgba[4*i],Math.Max(rgba[4*i+1],rgba[4*i+2]))*rgba[4*i+3]/65025f;
            }
        });
        return a;
    }
    internal static void Block(byte[] b,int at,int[] rgba)
    {
        int m=0;
        while(m<8 && (b[at]>>m & 1)==0) ++m;
        if(m==8){ Array.Clear(rgba,0,64);return; }
        int bit=m+1, sets=Mode[m,0], shape=Bits(b,at,ref bit,Mode[m,1]), turn=Bits(b,at,ref bit,Mode[m,2]), swap=Bits(b,at,ref bit,Mode[m,3]);
        int cb=Mode[m,4], ab=Mode[m,5];
        var end=new int[6,4];
        for(int c=0;c<3;++c) for(int e=0;e<2*sets;++e) end[e,c]=Bits(b,at,ref bit,cb);
        for(int e=0;e<2*sets;++e) end[e,3]=ab>0?Bits(b,at,ref bit,ab):255;
        if(Mode[m,6]+Mode[m,7]>0){
            for(int e=0;e<2*sets;++e){
                int p=Mode[m,6]>0 || e%2==0?Bits(b,at,ref bit,1):0;
                if(Mode[m,6]==0 && e%2==1) p=end[e-1,0] & 1;
                for(int c=0;c<(ab>0?4:3);++c) end[e,c]=end[e,c]<<1|p;
            }
            ++cb;
            if(ab>0) ++ab;
        }
        for(int e=0;e<2*sets;++e) for(int c=0;c<(ab>0?4:3);++c){
            int n=c<3?cb:ab, v=end[e,c]<<(8-n);
            end[e,c]=v|v>>n;
        }
        int ib=Mode[m,8], ib2=Mode[m,9];
        var set=new int[16];
        var one=new int[16];
        var two=new int[16];
        for(int i=0;i<16;++i) set[i]=sets==1?0:sets==2?Two[shape]>>i & 1:(int)(Three[shape]>>(2*i) & 3);
        for(int i=0;i<16;++i){
            bool anchor=i==0 || sets==2 && i==Anchor2[shape] || sets==3 && (i==Anchor3A[shape] || i==Anchor3B[shape]);
            one[i]=Bits(b,at,ref bit,anchor?ib-1:ib);
        }
        if(ib2>0) for(int i=0;i<16;++i) two[i]=Bits(b,at,ref bit,i==0?ib2-1:ib2);
        for(int i=0;i<16;++i){
            int wc=Weight[ib][one[i]], wa=wc;
            if(ib2>0){
                wa=Weight[ib2][two[i]];
                if(swap==1){ int t=wc;wc=wa;wa=t; }
            }
            for(int c=0;c<4;++c){
                int w=c<3?wc:wa;
                rgba[4*i+c]=((64-w)*end[2*set[i],c]+w*end[2*set[i]+1,c]+32)>>6;
            }
            if(turn>0){ int t=rgba[4*i+3];rgba[4*i+3]=rgba[4*i+turn-1];rgba[4*i+turn-1]=t; }
        }
    }
}
