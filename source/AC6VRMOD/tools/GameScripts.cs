using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

// The scripts of a mission in the player's own AC6, as they are in the files: what happens when (events), and how the mission
// goes from one step to the next (flow). They are only read. Layouts: github.com/soulsmods/SoulsFormats (EMEVD, ESD); the byte
// code of the flow's conditions: github.com/thefifthmatt/ESDLang.
static partial class GameData
{
    // /event/<name>.emevd.dcx: the events of one map or mission, or the ones all of them share (common_func).
    internal sealed class EventScript
    {
        internal sealed class Line
        {
            public int Bank, Id;
            public byte[] Raw;      // its arguments
            public int[] Fills;     // threes of (to, from, size): the bytes of Raw that whoever starts the event gives
            public int Count { get { return Raw.Length/4; } }
            public int Word(int k) { return BitConverter.ToInt32(Raw,4*k); }
        }
        internal sealed class Entry
        {
            public long Id;
            public uint Rest;
            public Line[] Lines;
            // The lines as they run when the event is started with these bytes. What the bytes do not reach stays as it is.
            public Line[] With(byte[] given)
            {
                var r=new Line[Lines.Length];
                for(int i=0;i<r.Length;++i){
                    Line x=Lines[i];
                    byte[] raw=null;
                    for(int f=0;f<x.Fills.Length;f+=3){
                        int to=x.Fills[f], from=x.Fills[f+1], size=x.Fills[f+2];
                        if(to<0 || from<0 || size<0 || to+size>x.Raw.Length) throw new InvalidDataException("EMEVD parameter of event "+Id);
                        if(from+size>given.Length) continue;
                        if(raw==null) raw=(byte[])x.Raw.Clone();
                        Buffer.BlockCopy(given,from,raw,to,size);
                    }
                    r[i]=raw==null?x:new Line{Bank=x.Bank,Id=x.Id,Raw=raw,Fills=x.Fills};
                }
                return r;
            }
        }

        public readonly List<Entry> Events=new List<Entry>();
        public readonly Dictionary<long,Entry> By=new Dictionary<long,Entry>();
        static readonly int[] None=new int[0];

        public static EventScript Load(Source game,string name) { return new EventScript(game.File("/event/"+name+".emevd.dcx")); }
        public EventScript(byte[] b)
        {
            if(b.Length<144 || b[0]!='E' || b[1]!='V' || b[2]!='D' || b[3]!=0) throw new InvalidDataException("EMEVD");
            Func<int,long> head=k=>BitConverter.ToInt64(b,16+8*k);
            long count=head(0), events=head(1), lines=head(3), fills=head(9), bytes=head(13);
            for(long k=0;k<count;++k){
                int e=checked((int)(events+48*k));
                long n=BitConverter.ToInt64(b,e+8), at=BitConverter.ToInt64(b,e+16), fn=BitConverter.ToInt64(b,e+24), fat=BitConverter.ToInt64(b,e+32);
                if(n<0 || n>b.Length/32) throw new InvalidDataException("EMEVD lines");
                var entry=new Entry{Id=BitConverter.ToInt64(b,e),Rest=BitConverter.ToUInt32(b,e+40),Lines=new Line[n]};
                var per=new List<int>[n];
                for(long j=0;j<fn;++j){
                    int q=checked((int)(fills+fat+32*j));
                    long line=BitConverter.ToInt64(b,q);
                    if(line<0 || line>=n) continue;         // for no line: nothing to fill
                    if(per[line]==null) per[line]=new List<int>();
                    per[line].Add(checked((int)BitConverter.ToInt64(b,q+8)));
                    per[line].Add(checked((int)BitConverter.ToInt64(b,q+16)));
                    per[line].Add(BitConverter.ToInt32(b,q+24));
                }
                for(long j=0;j<n;++j){
                    int q=checked((int)(lines+at+32*j));
                    long size=BitConverter.ToInt64(b,q+8), from=bytes+BitConverter.ToInt32(b,q+16);
                    if(size<0 || size>0 && (from<0 || size>b.Length || from+size>b.Length)) throw new InvalidDataException("EMEVD arguments of event "+entry.Id);
                    var raw=new byte[size];
                    if(size>0){
                        Buffer.BlockCopy(b,(int)from,raw,0,(int)size);
                    }
                    entry.Lines[j]=new Line{Bank=BitConverter.ToInt32(b,q),Id=BitConverter.ToInt32(b,q+4),Raw=raw,Fills=per[j]==null?None:per[j].ToArray()};
                }
                if(By.ContainsKey(entry.Id)) throw new InvalidDataException("EMEVD: event "+entry.Id+" twice");
                Events.Add(entry);
                By.Add(entry.Id,entry);
            }
        }
    }

    // /script/talk/<name>.talkesdbnd.dcx: state machines. A state gives orders when it is entered, while it lasts and when it is
    // left, and has branches: the first whose condition holds leads to the next state.
    internal sealed class FlowScript
    {
        internal enum Kind { Whole, Single, Double, Text, Call, Negative, Not, Binary, Set, Get, Given, Returned, Running }
        // A condition or an argument, as a tree.
        internal sealed class Term
        {
            public Kind Is;
            public double Number;    // Whole, Single, Double
            public string Name;      // Binary: + - * / <= >= < > == != and or; Text: the text
            public int Index;        // Call: the function; Set, Get: the register; Given: which argument of the machine
            public Term[] Of;        // Call: its arguments; Binary: left and right; Negative, Not, Set: the one
            public bool Has(Kind k)
            {
                if(Is==k) return true;
                if(Of!=null) foreach(Term t in Of) if(t.Has(k)) return true;
                return false;
            }
        }
        internal sealed class Order { public int Bank, Id; public Term[] With; }
        internal sealed class Branch
        {
            public long? To;         // the next state; none: only what is in More decides
            public Order[] Do;
            public Branch[] More;
            public Term If;
        }
        internal sealed class State { public long Id; public Branch[] Next; public Order[] Entry, Loop, Exit; }

        public readonly Dictionary<long,State[]> Machines=new Dictionary<long,State[]>();
        readonly byte[] b;
        const int Start=0x6C;        // every offset counts from here
        static readonly Term[] NoTerms=new Term[0];
        static readonly string[] Binary={"+",null,"-","*","/","<=",">=","<",">","==","!=",null,"and","or"};   // from 0x8C

        // The one script in the pack.
        public static FlowScript Load(Source game,string name)
        {
            FlowScript found=null;
            foreach(var p in Source.Parts(game.File("/script/talk/"+name+".talkesdbnd.dcx"))){
                byte[] part=p.Value();
                if(part.Length<4 || part[0]!='f' || (part[1]!='s' && part[1]!='S') || part[2]!='S' || part[3]!='L') continue;
                if(found!=null) throw new InvalidDataException("two flow scripts in "+name);
                found=new FlowScript(part);
            }
            if(found==null) throw new InvalidDataException("no flow script in "+name);
            return found;
        }
        public FlowScript(byte[] file)
        {
            b=file;
            if(b.Length<Start+0x48 || b[0]!='f' || (b[1]!='s' && b[1]!='S') || b[2]!='S' || b[3]!='L') throw new InvalidDataException("ESD");
            long at=Start+Long(Start+0x18), count=Long(Start+0x20);
            for(long k=0;k<count;++k){
                long id=Long(at+32*k), states=Long(at+32*k+8), n=Long(at+32*k+16);
                var all=new State[Fits(n,0x48)];
                for(long j=0;j<n;++j) all[j]=StateAt(Start+states+0x48*j);
                if(Machines.ContainsKey(id)) throw new InvalidDataException("ESD: machine "+id+" twice");
                Machines.Add(id,all);
            }
        }
        // How many there are, never more than the file has room for.
        long Fits(long n,int size) { if(n>b.Length/size) throw new InvalidDataException("ESD count");return Math.Max(0,n); }
        long Long(long at) { return BitConverter.ToInt64(b,checked((int)at)); }
        State StateAt(long o)
        {
            return new State{Id=Long(o),Next=Branches(Long(o+8),Long(o+16),0),Entry=Orders(Long(o+24),Long(o+32)),Exit=Orders(Long(o+40),Long(o+48)),Loop=Orders(Long(o+56),Long(o+64))};
        }
        // The scripts of 1.09 go 2 deep. Without a limit a damaged one could lead back to itself, and end the program.
        Branch[] Branches(long list,long n,int deep)
        {
            if(deep>32) throw new InvalidDataException("ESD branches");
            var r=new Branch[Fits(n,8)];
            for(long k=0;k<n;++k){
                long o=Start+Long(Start+list+8*k), to=Long(o);
                r[k]=new Branch{To=to<0?(long?)null:Long(Start+to),Do=Orders(Long(o+8),Long(o+16)),More=Branches(Long(o+24),Long(o+32),deep+1),If=Read(Start+Long(o+40),Long(o+48))};
            }
            return r;
        }
        Order[] Orders(long list,long n)
        {
            var r=new Order[Fits(n,24)];
            for(long k=0;k<n;++k){
                long o=Start+list+24*k, args=Long(o+8), count=Long(o+16);
                var with=new Term[Fits(count,16)];
                for(long j=0;j<count;++j) with[j]=Read(Start+Long(Start+args+16*j),Long(Start+args+16*j+8));
                r[k]=new Order{Bank=BitConverter.ToInt32(b,checked((int)o)),Id=BitConverter.ToInt32(b,checked((int)o+4)),With=with};
            }
            return r;
        }
        // The byte code works on a stack: values are put on it, an operation takes its values from it and puts its result back.
        Term Read(long from,long size)
        {
            if(size>4096) throw new InvalidDataException("ESD: an expression that is too long");        // 466 in 1.09
            var st=new List<Term>();
            Func<Term> pop=delegate {
                if(st.Count==0) throw new InvalidDataException("ESD: an expression takes more than it has");
                Term t=st[st.Count-1];
                st.RemoveAt(st.Count-1);
                return t;
            };
            Func<string,int> whole=delegate(string what) {
                Term t=pop();
                if(t.Is!=Kind.Whole || t.Number<0) throw new InvalidDataException("ESD: "+what+" that is not a plain number");
                return (int)t.Number;
            };
            int i=checked((int)from), end=checked((int)(from+size));
            if(i<0 || end>b.Length) throw new InvalidDataException("ESD: expression outside of the file");
            while(i<end){
                int c=b[i++];
                if(c<0x80) st.Add(new Term{Is=Kind.Whole,Number=c-64});
                else if(c==0x80){ st.Add(new Term{Is=Kind.Single,Number=BitConverter.ToSingle(b,i)});i+=4; }
                else if(c==0x81){ st.Add(new Term{Is=Kind.Double,Number=BitConverter.ToDouble(b,i)});i+=8; }
                else if(c==0x82){ st.Add(new Term{Is=Kind.Whole,Number=BitConverter.ToInt32(b,i)});i+=4; }
                else if(c>=0x84 && c<=0x8A){
                    var args=new Term[c-0x84];
                    for(int k=args.Length-1;k>=0;--k) args[k]=pop();
                    st.Add(new Term{Is=Kind.Call,Index=whole("a function"),Of=args});
                }
                else if(c==0x8D) st.Add(new Term{Is=Kind.Negative,Of=new[]{pop()}});
                else if(c==0x9A) st.Add(new Term{Is=Kind.Not,Of=new[]{pop()}});
                else if(c>=0x8C && c<=0x99 && Binary[c-0x8C]!=null){
                    Term right=pop(), left=pop();
                    st.Add(new Term{Is=Kind.Binary,Name=Binary[c-0x8C],Of=new[]{left,right}});
                }
                else if(c==0xA1) break;
                else if(c==0xA5){
                    int j=i;
                    while(b[j]!=0 || b[j+1]!=0) j+=2;
                    st.Add(new Term{Is=Kind.Text,Name=Encoding.Unicode.GetString(b,i,j-i)});
                    i=j+2;
                }
                else if(c==0xA6 || c==0xB7){}          // tell the game whether to go on evaluating: the value stays the same
                else if(c>=0xA7 && c<=0xAE) st.Add(new Term{Is=Kind.Set,Index=c-0xA7,Of=new[]{pop()}});
                else if(c>=0xAF && c<=0xB6) st.Add(new Term{Is=Kind.Get,Index=c-0xAF,Of=NoTerms});
                else if(c==0xB8) st.Add(new Term{Is=Kind.Given,Index=whole("an argument")});
                else if(c==0xB9) st.Add(new Term{Is=Kind.Returned});
                else if(c==0xBA) st.Add(new Term{Is=Kind.Running});
                else throw new InvalidDataException("ESD: unknown code 0x"+c.ToString("x2"));
            }
            if(st.Count!=1) throw new InvalidDataException("ESD: an expression leaves "+st.Count+" values");
            return st[0];
        }
    }
}
