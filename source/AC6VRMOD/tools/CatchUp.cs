using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading.Tasks;

// catch-up.txt, for co-op: per mission script, which of its events ask for something a player does in person and carry the way
// on (W), where in an event something shuts and which of those events it waits for (C: event, line, the events), and where the
// game itself moves the player (M: event, line). A line is the index of an instruction. Numbers only.
// The rules are those of build/tmp/ws-strafe/tools/catchup_make.py, and the result is the same file byte for byte.
//
// How: the mission is walked with everything coming true that can come true (Walk). That gives the lines that are ever reached.
// Then once more per W event, with what that event asks of the player never coming true: a shutting line that is not reached
// any more waits for that event.
static partial class GameData
{
    static byte[] CatchUp(Source game) { return CatchUpScript.Table(CatchUpScript.Read(game)); }

    internal sealed class CatchUpScript
    {
        // The story missions with a flow script, as 100*XX+YY of m01_XX_YY_00. Without 30, 770, 910, 1130, 1140, 1200, 1210, 1220:
        // the Python has them in its list and leaves them out.
        static readonly int[] Numbers={70,80,100,110,130,140,150,180,230,250,260,280,320,350,360,370,390,400,410,420,460,470,480,490,530,610,620,630,640,
            660,680,720,750,760,780,810,840,850,860,870,880,890,900,1000,1020,1040,1060,1070,1090,1100,1160,1170,1230};
        // Events whose outcome the script keeps in the save: every player's own, and so is all they hang on.
        static readonly Dictionary<int,long[]> Kept=new Dictionary<int,long[]>{{150,new long[]{2801}},{350,new long[]{2301}},{460,new long[]{2923,2927,2928}},{880,new long[]{2112}}};
        static readonly long[] Me={10000,20000};      // the player, in an argument

        sealed class Copy
        {
            public EventScript.Line[] Lines;
            public Dictionary<int,int> Labels=new Dictionary<int,int>();
            public Copy(EventScript.Line[] lines)
            {
                if(lines.Length>=0xFFFF) throw new InvalidDataException("an event of "+lines.Length+" lines");
                Lines=lines;
                for(int k=0;k<lines.Length;++k) if(lines[k].Bank==1014) Labels[lines[k].Id]=k;
            }
        }
        sealed class Job
        {
            public long Machine;
            public double?[] Args;
            public string Key;
            public readonly Dictionary<FlowScript.Order,Job> Calls=new Dictionary<FlowScript.Order,Job>();   // what its orders call: always the same
            public Job(long machine,double?[] args)
            {
                Machine=machine;Args=args;
                var s=new StringBuilder().Append(machine);
                foreach(double? v in args) s.Append(' ').Append(v==null?"-":(v.Value+0.0).ToString("R",CultureInfo.InvariantCulture));
                Key=s.ToString();
            }
        }

        readonly int Number;
        readonly long Base;                           // the mission's own flags are counted from here
        readonly FlowScript Flow;
        readonly Dictionary<long,Dictionary<long,FlowScript.State>> States=new Dictionary<long,Dictionary<long,FlowScript.State>>();
        readonly HashSet<FlowScript.Term> Returns=new HashSet<FlowScript.Term>();           // conditions on what a called machine returned
        readonly Dictionary<FlowScript.Term,string> Texts=new Dictionary<FlowScript.Term,string>();   // numbers that are not Whole
        readonly Dictionary<FlowScript.Term,double> Values=new Dictionary<FlowScript.Term,double>();
        // (event, slot) -> what runs for it; a slot is the first argument of the start, and event + slot is the number that
        // counts as done. Copies: also the shared events; Own: only the script's own, the last start of a pair.
        readonly Dictionary<long,List<Copy>> Copies=new Dictionary<long,List<Copy>>();
        readonly Dictionary<long,EventScript.Line[]> Own=new Dictionary<long,EventScript.Line[]>();
        readonly Dictionary<long,List<long>> Sets=new Dictionary<long,List<long>>();        // flag -> the pairs that set it, over every start
        readonly List<long> Auto=new List<long>();   // started by the script itself, not by the flow
        // the result
        List<long> ways;
        SortedDictionary<long,List<long>> closing;
        SortedSet<long> scenes;
        HashSet<long> known;

        static long Pair(long ev,long slot) { return checked((int)ev)*0x100000000L+(uint)checked((int)slot); }
        static long Sum(long pair) { return (pair>>32)+(int)pair; }
        long Local(long k) { return Base<=k && k<Base+10000?k-Base:k; }

        // ---- reading. Source is not for several threads: every file is read here, one after the other.
        public static CatchUpScript[] Read(Source game)
        {
            EventScript common=EventScript.Load(game,"common_func");
            var r=new CatchUpScript[Numbers.Length];
            for(int i=0;i<r.Length;++i){
                string name="m01_"+(Numbers[i]/100).ToString("00")+"_"+(Numbers[i]%100).ToString("00")+"_00";
                r[i]=new CatchUpScript(Numbers[i],EventScript.Load(game,name),common,FlowScript.Load(game,name));
            }
            return r;
        }
        CatchUpScript(int number,EventScript mine,EventScript common,FlowScript flow)
        {
            Number=number;Flow=flow;
            Base=(2100+number/100)*1000000L+number%100*10000;
            foreach(var m in flow.Machines){
                var by=new Dictionary<long,FlowScript.State>();
                foreach(FlowScript.State s in m.Value){
                    by[s.Id]=s;
                    foreach(FlowScript.Order[] list in new[]{s.Entry,s.Loop,s.Exit}) foreach(FlowScript.Order o in list) foreach(FlowScript.Term t in o.With) Check(t);
                    Check(s.Next);
                }
                States.Add(m.Key,by);
            }
            foreach(EventScript.Entry e in mine.Events) foreach(EventScript.Line x in e.Lines){
                if(x.Bank!=2000 || (x.Id!=0 && x.Id!=6 && x.Id!=7 && x.Id!=8) || x.Raw.Length<8) continue;
                long id=x.Word(1), pair=Pair(id,x.Word(0));
                bool shared=common.By.ContainsKey(id) && !mine.By.ContainsKey(id);
                EventScript.Entry what;
                if(!(shared?common:mine).By.TryGetValue(id,out what)) continue;
                var given=new byte[x.Raw.Length-8];
                Buffer.BlockCopy(x.Raw,8,given,0,given.Length);
                EventScript.Line[] lines=what.With(given);
                if(!Copies.ContainsKey(pair)) Copies.Add(pair,new List<Copy>());
                Copies[pair].Add(new Copy(lines));
                if(x.Id==0) Auto.Add(pair);
                if(shared) continue;
                Own[pair]=lines;
                Setters(lines,pair,Sets);
            }
        }
        void Check(FlowScript.Branch[] list)
        {
            foreach(FlowScript.Branch c in list){
                Check(c.If);
                if(c.If.Has(FlowScript.Kind.Returned)) Returns.Add(c.If);
                foreach(FlowScript.Order o in c.Do) foreach(FlowScript.Term t in o.With) Check(t);
                Check(c.More);
            }
        }
        // The rules were made by reading the scripts as text, and what follows from that text is kept here: a number is worth
        // what its text says (six digits of a fraction). Where the text was not understood (a "not", a text, the minus of
        // something that is not a number, a fraction above a million), no rule is known: none of the scripts has that so far.
        void Check(FlowScript.Term t)
        {
            switch(t.Is){
            case FlowScript.Kind.Whole: return;
            case FlowScript.Kind.Single: case FlowScript.Kind.Double: case FlowScript.Kind.Negative:
                string text=Text(t);
                if(text==null || !Regex.IsMatch(text,"^-?[0-9]+(\\.[0-9]+)?(e-?[0-9]+)?f?$")) throw new InvalidDataException("flow script "+Number+": a number the rules do not know");
                Texts[t]=text;
                Values[t]=double.Parse(text.TrimEnd('f'),CultureInfo.InvariantCulture);
                return;
            case FlowScript.Kind.Not: case FlowScript.Kind.Text: throw new InvalidDataException("flow script "+Number+": "+t.Is+", the rules do not know it");
            }
            if(t.Of!=null) foreach(FlowScript.Term x in t.Of) Check(x);
        }
        // A number as the Python prints it; null: not a number.
        static string Text(FlowScript.Term t)
        {
            switch(t.Is){
            case FlowScript.Kind.Whole: return ((long)t.Number).ToString(CultureInfo.InvariantCulture);
            case FlowScript.Kind.Single: return G(t.Number)+"f";
            case FlowScript.Kind.Double: return G(t.Number);
            case FlowScript.Kind.Negative:
                string of=Text(t.Of[0]);
                return of==null || of[0]=='-'?null:"-"+of;
            }
            return null;
        }
        // "%g" of C.
        static string G(double v)
        {
            if(double.IsNaN(v) || double.IsInfinity(v)) throw new InvalidDataException("flow script: not a number");
            if(v==0) return 1/v<0?"-0":"0";
            string e=v.ToString("E5",CultureInfo.InvariantCulture);
            int at=e.IndexOf('E'), x=int.Parse(e.Substring(at+1),CultureInfo.InvariantCulture);
            string digits=x<-4 || x>=6?e.Substring(0,at):v.ToString("F"+(5-x),CultureInfo.InvariantCulture);
            if(digits.IndexOf('.')>=0) digits=digits.TrimEnd('0').TrimEnd('.');
            return x<-4 || x>=6?digits+"e"+(x<0?"-":"+")+Math.Abs(x).ToString("00"):digits;
        }
        static bool Plain(FlowScript.Term t) { return t.Is==FlowScript.Kind.Whole || t.Is==FlowScript.Kind.Single || t.Is==FlowScript.Kind.Double || t.Is==FlowScript.Kind.Negative; }
        double Value(FlowScript.Term t) { return t.Is==FlowScript.Kind.Whole?t.Number:Values[t]; }
        string TextOf(FlowScript.Term t) { return t.Is==FlowScript.Kind.Whole?Text(t):Plain(t)?Texts[t]:null; }

        // "slot b of event a is done", written as function 312 of (a + b) with both as plain digits: a + b, wherever in a condition.
        void Asked(FlowScript.Term t,HashSet<long> to)
        {
            if(t.Is==FlowScript.Kind.Call && t.Index==312 && t.Of.Length>0 && t.Of[0].Is==FlowScript.Kind.Binary && t.Of[0].Name=="+"){
                string a=TextOf(t.Of[0].Of[0]), b=TextOf(t.Of[0].Of[1]);
                int n=0;
                while(b!=null && n<b.Length && b[n]>='0' && b[n]<='9') ++n;
                if(a!=null && a.All(c=>c>='0' && c<='9') && n>0) to.Add(long.Parse(a,CultureInfo.InvariantCulture)+long.Parse(b.Substring(0,n),CultureInfo.InvariantCulture));
            }
            if(t.Of!=null && !Plain(t)) foreach(FlowScript.Term x in t.Of) Asked(x,to);
        }
        void Asked(FlowScript.Branch[] list,HashSet<long> to)
        {
            foreach(FlowScript.Branch c in list){ Asked(c.If,to);Asked(c.More,to); }
        }

        // ---- the instructions of the event script
        static bool Is(EventScript.Line x,int bank,int id) { return x.Bank==bank && x.Id==id; }
        static bool IsMe(long v) { return v==Me[0] || v==Me[1]; }
        static bool Place(EventScript.Line x) { return Is(x,3,2) || Is(x,3,3) || Is(x,4,5); }      // in an area, near, in a state: of whom?
        // Only the player himself can make it true.
        static bool Mine(EventScript.Line x)
        {
            if(!(Place(x) || Is(x,3,24) || Is(x,4,1000) || Is(x,4,1001) || Is(x,4,1008) || Is(x,4,1004) || Is(x,5,0) || Is(x,3,23) || Is(x,4,1))) return false;
            return !Place(x) || x.Count>1 && IsMe(x.Word(1)) || x.Count>2 && IsMe(x.Word(2));
        }
        // And he has to do something for it: not that he is away from somewhere.
        static bool Positive(EventScript.Line x) { return Mine(x) && !(Place(x) && x.Raw[1]!=1); }
        static bool Shuts(EventScript.Line x) { return Is(x,2011,1) && (x.Word(1) & 1)!=0 || Is(x,2003,18) && (x.Word(1)==12 || x.Word(1)==13) && x.Word(0)>9999; }
        static bool Door(EventScript.Line x) { return Is(x,2011,1) || Is(x,2003,18) && x.Word(0)>9999; }
        static bool Moves(EventScript.Line x) { return Is(x,2002,4) || Is(x,2002,11) || Is(x,2004,41) && IsMe(x.Word(0)); }
        static bool Key(EventScript.Line x) { return Is(x,2003,1029) || Is(x,2002,4) || Is(x,2002,11) || Is(x,2002,3) || Is(x,2004,41) || Is(x,2004,1019) || Is(x,2003,11); }
        static bool Waits(EventScript.Line x) { return x.Bank<1000 && x.Bank!=1 && x.Raw[0]==0 || x.Bank==1 || x.Bank==1001; }
        // The last instruction of every run of such instructions with nothing waited for in between.
        static List<int> Runs(EventScript.Line[] lines,Func<EventScript.Line,bool> want)
        {
            var r=new List<int>();
            bool open=false;
            for(int k=0;k<lines.Length;++k){
                if(Waits(lines[k])) open=false;
                else if(want(lines[k])){
                    if(open) r[r.Count-1]=k;
                    else { r.Add(k);open=true; }
                }
            }
            return r;
        }
        void Setters(EventScript.Line[] lines,long pair,Dictionary<long,List<long>> to)
        {
            foreach(EventScript.Line x in lines){
                long flag;
                if((Is(x,2003,66) || Is(x,2003,1010)) && (x.Word(2) & 1)!=0) flag=Local(x.Word(1));
                else if((Is(x,2003,62) || Is(x,2003,1011)) && (x.Word(1) & 1)!=0) flag=Local(x.Word(0));
                else continue;
                if(!to.ContainsKey(flag)) to.Add(flag,new List<long>());
                to[flag].Add(pair);
            }
        }
        // The own events with these numbers, the ones that set these flags, and on through all the flags those ask for.
        HashSet<long> Hang(IEnumerable<long> roots,Dictionary<long,List<long>> sets)
        {
            var r=new HashSet<long>();
            var seen=new HashSet<long>();
            var todo=new Stack<long>(roots);
            while(todo.Count>0){
                long k=todo.Pop();
                if(!seen.Add(k)) continue;
                var which=Own.Keys.Where(c=>Sum(c)==k).ToList();
                List<long> more;
                if(sets.TryGetValue(k,out more)) which.AddRange(more);
                foreach(long c in which){
                    if(!r.Add(c)) continue;
                    foreach(EventScript.Line x in Own[c]){
                        if(Is(x,3,0) || Is(x,3,1000) || x.Bank==1003 && (x.Id==101 || x.Id==1002)) todo.Push(Local(x.Word(1)));
                        if(Is(x,3,1) || Is(x,3,1001) || Is(x,3,10)) for(long v=Local(x.Word(1)), end=Math.Min(Local(x.Word(2)),v+100);v<=end;++v) todo.Push(v);
                    }
                }
            }
            return r;
        }
        // The numbers the flow ends the mission as lost on (result 11): every player's own.
        HashSet<long> Lost()
        {
            var r=new HashSet<long>();
            foreach(FlowScript.State[] states in Flow.Machines.Values){
                var bad=new HashSet<long>();
                foreach(FlowScript.State t in states)
                    foreach(FlowScript.Order[] list in new[]{t.Entry,t.Loop,t.Exit})
                        if(list.Any(o=>o.Bank==1 && o.Id==119 && o.With.Length>0 && TextOf(o.With[0])=="11")) bad.Add(t.Id);
                for(int n=0;n<8;++n) bad.UnionWith(states.Where(t=>t.Next.Length>0 && t.Next.All(c=>c.To!=null && bad.Contains(c.To.Value))).Select(t=>t.Id).ToList());
                foreach(FlowScript.State t in states) foreach(FlowScript.Branch c in t.Next) if(c.To!=null && bad.Contains(c.To.Value) && !bad.Contains(t.Id)) Asked(c.If,r);
            }
            return r;
        }

        // ---- the walk: flow and events in turns, until nothing new comes of it. More only ever makes more true, so the order
        // of the steps does not change the end.
        sealed class Walk
        {
            readonly CatchUpScript s;
            readonly bool holds;
            readonly long held;                       // what this event asks of the player does not come true
            readonly HashSet<long> known;             // the flags that come to be when nothing is held; the others are not ours to judge
            public readonly HashSet<long> Done=new HashSet<long>();                          // events (event + slot) and flags
            public readonly Dictionary<long,HashSet<int>> Lines=new Dictionary<long,HashSet<int>>();   // event + slot -> the lines that ran
            readonly HashSet<long> asked=new HashSet<long>();                                // pairs the flow started
            readonly HashSet<double> results=new HashSet<double>();
            readonly Dictionary<string,HashSet<long>> states=new Dictionary<string,HashSet<long>>();
            readonly Dictionary<string,Job> jobs=new Dictionary<string,Job>();
            readonly HashSet<string> back=new HashSet<string>();                             // machines that returned
            readonly Stack<long> todo=new Stack<long>();
            readonly FlowScript.Term[] reg=new FlowScript.Term[8];
            // groups of conditions that came up in this walk, by their number: no new text per step
            readonly List<string> groupsOf=new List<string>{""};
            readonly Dictionary<string,int> groupOf=new Dictionary<string,int>{{"",0}};
            readonly HashSet<long> stepsSeen=new HashSet<long>();
            readonly Stack<long> steps=new Stack<long>();
            bool fresh;
            long now;
            const int True=1, False=2, Both=3;       // what a condition can be
            static readonly double?[] NoArgs=new double?[0];

            public Walk(CatchUpScript script,long? hold,HashSet<long> flags) { s=script;holds=hold!=null;held=hold??0;known=flags; }
            public Walk Go()
            {
                Add(new Job(0,NoArgs));
                fresh=true;
                for(int round=0;fresh;++round){
                    if(round==200) throw new InvalidDataException("script "+s.Number+" does not settle");
                    fresh=false;
                    foreach(Job j in jobs.Values.ToList()) Machine(j);
                    foreach(long k in asked.Union(s.Auto).ToList()){
                        now=Sum(k);
                        List<Copy> copies;
                        if(!s.Copies.TryGetValue(k,out copies)){ fresh|=Done.Add(now);continue; }    // not known here: let it pass
                        foreach(Copy c in copies) if(Run(c)) fresh|=Done.Add(now);
                    }
                }
                return this;
            }
            void Add(Job j) { if(!jobs.ContainsKey(j.Key)){ jobs.Add(j.Key,j);fresh=true; } }
            bool Flag(long k) { return Done.Contains(s.Local(k)); }
            void Set(long k) { fresh|=Done.Add(s.Local(k)); }

            // -- the flow
            double? Num(FlowScript.Term e,double?[] args)
            {
                switch(e.Is){
                case FlowScript.Kind.Whole: return e.Number;
                case FlowScript.Kind.Single: case FlowScript.Kind.Double: case FlowScript.Kind.Negative: return s.Values[e];
                case FlowScript.Kind.Given: return e.Index<args.Length?args[e.Index]:null;
                case FlowScript.Kind.Binary:
                    if(e.Name!="+") return null;
                    double? a=Num(e.Of[0],args), b=Num(e.Of[1],args);
                    return a+b;
                }
                return null;
            }
            static int Flip(int r) { return (r & True)<<1|(r & False)>>1; }
            // deep: a register that is put into itself would never end, and take the program with it.
            int Ask(FlowScript.Term e,double?[] args,FlowScript.Term[] reg,int deep=0)
            {
                if(++deep>200) throw new InvalidDataException("flow script "+s.Number+": a condition without an end");
                switch(e.Is){
                case FlowScript.Kind.Set: reg[e.Index]=e.Of[0];return Ask(e.Of[0],args,reg,deep);
                case FlowScript.Kind.Get: return reg[e.Index]!=null?Ask(reg[e.Index],args,reg,deep):Both;
                case FlowScript.Kind.Whole: case FlowScript.Kind.Single: case FlowScript.Kind.Double: case FlowScript.Kind.Negative: return s.Value(e)!=0?True:False;
                case FlowScript.Kind.Given: {
                    double? v=Num(e,args);
                    return v==null?Both:v!=0?True:False;
                }
                case FlowScript.Kind.Call: {
                    if(e.Index==27 || e.Index==319) return False;
                    if(e.Index!=312 && e.Index!=15) return Both;
                    double? v=Num(e.Of[0],args);
                    if(e.Index==312) return v==null?Both:Flag((long)v.Value)?Both:False;      // slot of an event is done
                    if(v==null) throw new InvalidDataException("flow script "+s.Number+": function 15 of something that is not a number");
                    return Flag((long)v.Value) || v!=5051 && v!=8010 && v!=5074?Both:False;
                }
                case FlowScript.Kind.Binary: {
                    if(e.Name=="and" || e.Name=="or"){
                        int a=Ask(e.Of[0],args,reg,deep), b=Ask(e.Of[1],args,reg,deep);
                        return e.Name=="and"?(a & b & True)|((a|b) & False):((a|b) & True)|(a & b & False);
                    }
                    if(e.Name=="==" || e.Name=="!="){
                        bool same=e.Name=="==";
                        for(int k=0;k<2;++k){
                            FlowScript.Term x=e.Of[k], z=x.Is==FlowScript.Kind.Set?x.Of[0]:x;
                            double? v=Num(e.Of[1-k],args);
                            int r;
                            if(z.Is==FlowScript.Kind.Call && z.Index==202 && v!=null) r=results.Contains(v.Value)?Both:False;   // the mission's result
                            else if((v==0 || v==1) && !Plain(x)){ r=Ask(x,args,reg,deep);if(v==0) r=Flip(r); }
                            else continue;
                            return same?r:Flip(r);
                        }
                        double? p=Num(e.Of[0],args), q=Num(e.Of[1],args);
                        if(p!=null && q!=null) return p==q==same?True:False;
                        if(e.Of[0].Is==FlowScript.Kind.Set || e.Of[0].Is==FlowScript.Kind.Get) Ask(e.Of[0],args,reg,deep);
                        return Both;
                    }
                    if(e.Name=="<" || e.Name==">" || e.Name=="<=" || e.Name==">="){ Ask(e.Of[0],args,reg,deep);Ask(e.Of[1],args,reg,deep); }
                    return Both;
                }
                }
                return Both;
            }
            // What an order sets going; a call of another machine is given back.
            Job Do(FlowScript.Order c,Job by)
            {
                double?[] args=by.Args;
                if(c.Bank==6){
                    Job call;
                    if(by.Calls.TryGetValue(c,out call)) return call;
                    var with=new double?[c.With.Length];
                    for(int i=0;i<with.Length;++i) with[i]=Num(c.With[i],args);
                    by.Calls.Add(c,call=new Job(c.Id,with));
                    return call;
                }
                if(c.Bank!=1 || (c.Id!=214 && c.Id!=215 && c.Id!=118 && c.Id!=216 && c.Id!=119)) return null;
                var v=new double?[Math.Min(2,c.With.Length)];
                for(int i=0;i<v.Length;++i) v[i]=Num(c.With[i],args);
                if((c.Id==214 || c.Id==215) && v.Length>1 && v[0]!=null && v[1]!=null){             // start an event: slot, event
                    if(v[0]>=0) fresh|=asked.Add(Pair((long)v[1].Value,(long)v[0].Value));
                    else {                                                                           // slot -1: every copy
                        bool any=false;
                        foreach(long q in s.Copies.Keys) if(q>>32==v[1]){ fresh|=asked.Add(q);any=true; }
                        if(!any) fresh|=asked.Add(Pair((long)v[1].Value,0));
                    }
                }
                if((c.Id==118 || c.Id==216) && v.Length>0 && v[0]!=null) Add(new Job((long)v[0].Value,NoArgs));
                if(c.Id==119 && v.Length>0 && v[0]!=null) fresh|=results.Add(v[0].Value);
                return null;
            }
            void Machine(Job j)
            {
                Dictionary<long,FlowScript.State> by;
                if(!s.States.TryGetValue(j.Machine,out by)) return;
                HashSet<long> seen;
                if(!states.TryGetValue(j.Key,out seen)) states.Add(j.Key,seen=new HashSet<long>());
                if(seen.Count==0){ seen.Add(by.ContainsKey(0)?0:s.Flow.Machines[j.Machine][0].Id);fresh=true; }
                foreach(long id in seen) todo.Push(id);
                while(todo.Count>0){
                    FlowScript.State x;
                    if(!by.TryGetValue(todo.Pop(),out x)) continue;
                    Job call=null;
                    foreach(FlowScript.Order c in x.Entry) call=Do(c,j)??call;
                    foreach(FlowScript.Order c in x.Loop) call=Do(c,j)??call;
                    foreach(FlowScript.Order c in x.Exit) Do(c,j);
                    if(call!=null) Add(call);
                    Array.Clear(reg,0,reg.Length);
                    foreach(FlowScript.Branch c in x.Next) Take(c,j,call,seen);
                }
            }
            void Take(FlowScript.Branch c,Job j,Job call,HashSet<long> seen)
            {
                if(!(s.Returns.Contains(c.If)?call==null || back.Contains(call.Key):(Ask(c.If,j.Args,reg) & True)!=0)) return;
                foreach(FlowScript.Order q in c.Do){
                    if(q.Bank==7) fresh|=back.Add(j.Key);
                    else Do(q,j);
                }
                if(c.To!=null && seen.Add(c.To.Value)){ todo.Push(c.To.Value);fresh=true; }
                foreach(FlowScript.Branch y in c.More) Take(y,j,call,seen);
            }

            // -- an event. Its conditions are gathered in groups (and: above 0, or: below 0); group 0 waits for the result.
            // A group in the text: one char, the number and whether it can hold.
            static bool Group(string groups,int n,bool or)
            {
                foreach(char c in groups) if((c>>1)-128==n) return (c & 1)!=0;
                return or;
            }
            int Put(string groups,int n,bool v)
            {
                char mine=(char)((n+128)<<1|(v?1:0));
                var r=new StringBuilder(groups.Length+1);
                bool put=false;
                foreach(char c in groups){
                    if(!put && c>>1>=mine>>1){ r.Append(mine);put=true;if(c>>1==mine>>1) continue; }
                    r.Append(c);
                }
                if(!put) r.Append(mine);
                string text=r.ToString();
                int id;
                if(!groupOf.TryGetValue(text,out id)){ groupOf.Add(text,id=groupsOf.Count);groupsOf.Add(text); }
                return id;
            }
            bool Can(EventScript.Line x)
            {
                if(holds && now==held && Positive(x)) return false;
                if((Is(x,3,0) || Is(x,3,1000)) && x.Raw[1]==1 && known!=null){ long k=s.Local(x.Word(1));return !known.Contains(k) || Done.Contains(k); }
                return true;
            }
            // True when the event can come to its end.
            bool Run(Copy copy)
            {
                EventScript.Line[] lines=copy.Lines;
                HashSet<int> ran;
                if(!Lines.TryGetValue(now,out ran)) Lines.Add(now,ran=new HashSet<int>());
                bool end=false;
                stepsSeen.Clear();
                steps.Push(0);
                while(steps.Count>0){
                    long step=steps.Pop(), group=step>>16<<16;
                    if(!stepsSeen.Add(step)) continue;
                    int at=(int)(step & 0xFFFF), next=at+1;
                    string groups=groupsOf[(int)(step>>16)];
                    if(at>=lines.Length){ end=true;continue; }
                    EventScript.Line x=lines[at];
                    int b=x.Bank;
                    if(b<1000 && b!=1){                                   // a condition
                        bool ok=Is(x,0,0)?x.Raw[1]!=1 || Group(groups,(sbyte)x.Raw[2],true):Can(x);
                        int n=(sbyte)x.Raw[0];
                        if(n!=0) steps.Push((long)Put(groups,n,n>0?Group(groups,n,true) && ok:Group(groups,n,false) || ok)<<16|(uint)next);
                        else if(ok) steps.Push(next);
                        continue;
                    }
                    if(Is(x,1000,4)){ end|=x.Raw[0]==0;continue; }
                    if(b==1000 && (x.Id==101 || x.Id==103 || x.Id==107) || b==1003 || b==1004){     // a jump
                        int to;
                        if(!copy.Labels.TryGetValue(x.Raw[0],out to)) to=lines.Length;
                        if(Is(x,1000,103)){ end=true;continue; }
                        if(Is(x,1000,101)){
                            bool ok=x.Raw[1]!=1 || Group(groups,(sbyte)x.Raw[2],true);
                            if(x.Raw[2]==0 || ok) steps.Push(group|(uint)to);
                            if(x.Raw[2]!=0) steps.Push(group|(uint)next);
                            continue;
                        }
                        if(!(b==1003 && (x.Id==101 || x.Id==1002) && x.Raw[1]==1 && !Flag(x.Word(1)))) steps.Push(group|(uint)to);
                        steps.Push(group|(uint)next);
                        continue;
                    }
                    if((Is(x,2003,66) || Is(x,2003,1010)) && (x.Word(2) & 1)!=0) Set(x.Word(1));
                    if((Is(x,2003,1011) || Is(x,2003,62)) && (x.Word(1) & 1)!=0) Set(x.Word(0));
                    if(Is(x,2003,1012) && (x.Word(2) & 1)!=0 || Is(x,2003,1015)) for(long k=x.Word(0), last=Math.Min(x.Word(1),k+200);k<=last;++k) Set(k);
                    ran.Add(at);
                    steps.Push(group|(uint)next);
                }
                return end;
            }
        }

        // ---- the rules
        // With nothing held: the ways, and the lines that shut or move.
        void First()
        {
            Walk full=new Walk(this,null,null).Go();
            known=full.Done;
            var need=new HashSet<long>();
            foreach(FlowScript.State[] states in Flow.Machines.Values) foreach(FlowScript.State t in states) Asked(t.Next,need);
            HashSet<long> hang=Hang(need,Sets), lost=Lost();
            var kept=new Dictionary<long,List<long>>();
            foreach(var c in Own) Setters(c.Value,c.Key,kept);
            long[] roots;
            HashSet<long> own=Hang(Kept.TryGetValue(Number,out roots)?roots:new long[0],kept);
            Func<long,HashSet<int>> ran=delegate(long number) { HashSet<int> r;return full.Lines.TryGetValue(number,out r)?r:new HashSet<int>(); };
            var set=new SortedSet<long>();
            closing=new SortedDictionary<long,List<long>>();
            scenes=new SortedSet<long>();
            foreach(var c in Own){
                long number=Sum(c.Key);
                if(number>=5000) continue;
                HashSet<int> reached=ran(number);
                foreach(int k in Runs(c.Value,Shuts)) if(reached.Contains(k)) closing[number<<32|(uint)k]=new List<long>();
                foreach(int k in Runs(c.Value,Moves)) if(reached.Contains(k)) scenes.Add(number<<32|(uint)k);
                // 680: its hits (3, 23) have their own part in the MOD
                if(reached.Count==0 || own.Contains(c.Key) || lost.Contains(number) || !c.Value.Any(x=>Positive(x) && !(Number==680 && Is(x,3,23)))) continue;
                if(hang.Contains(c.Key) || c.Value.Any(Key) || c.Value.Any(Door)) set.Add(number);
            }
            ways=set.ToList();
        }
        // With one way held: what does not shut any more waits for it.
        bool[] Second(long way)
        {
            Walk m=new Walk(this,way,known).Go();
            return closing.Keys.Select(delegate(long at) { HashSet<int> r;return !(m.Lines.TryGetValue(at>>32,out r) && r.Contains((int)at)); }).ToArray();
        }
        public static byte[] Table(CatchUpScript[] all)
        {
            var some=new ParallelOptions{MaxDegreeOfParallelism=Math.Max(1,Environment.ProcessorCount/2)};
            Parallel.ForEach(all,some,s=>s.First());
            var jobs=new List<KeyValuePair<CatchUpScript,int>>();
            foreach(CatchUpScript s in all) for(int i=0;i<s.ways.Count;++i) jobs.Add(new KeyValuePair<CatchUpScript,int>(s,i));
            var waits=new bool[jobs.Count][];
            Parallel.For(0,jobs.Count,some,i=>waits[i]=jobs[i].Key.Second(jobs[i].Key.ways[jobs[i].Value]));
            for(int i=0;i<jobs.Count;++i){
                int n=0;
                foreach(List<long> g in jobs[i].Key.closing.Values) if(waits[i][n++]) g.Add(jobs[i].Key.ways[jobs[i].Value]);
            }
            var o=new StringBuilder("AC6CATCHUP 2\n");
            foreach(CatchUpScript s in all){
                o.Append("S ").Append(s.Number).Append('\n');
                if(s.ways.Count>0) o.Append("W ").Append(string.Join(" ",s.ways)).Append('\n');
                foreach(var c in s.closing){
                    o.Append("C ").Append(c.Key>>32).Append(' ').Append((int)c.Key);
                    foreach(long way in c.Value) o.Append(' ').Append(way);
                    o.Append('\n');
                }
                foreach(long m in s.scenes) o.Append("M ").Append(m>>32).Append(' ').Append((int)m).Append('\n');
            }
            // The game side checks the file with this sum (FNV-1a) before it trusts it.
            uint sum=0x811C9DC5;
            foreach(char c in o.ToString()) sum=unchecked((sum^c)*0x01000193);
            return Encoding.ASCII.GetBytes(o.Append("END ").Append(sum.ToString("x8")).Append('\n').ToString());
        }
    }
}
