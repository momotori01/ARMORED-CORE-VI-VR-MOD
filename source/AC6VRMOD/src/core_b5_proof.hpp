#pragma once
#include <charconv>
#include <cstdint>
#include <string_view>
#include <vector>
#include <utility>

// Operate on transient numeric SSA values only. Keep the final base/stride
// and aggregate origins, never DXIL text, instruction sequences or addresses.
namespace ac6::corevs::b5 {
using Text=std::string_view;
constexpr unsigned absent=UINT32_MAX;
inline unsigned number(Text text){
    if(text.empty()) return absent;
    unsigned n{};
    auto result=std::from_chars(text.data(),text.data()+text.size(),n);
    return result.ec==std::errc{}?n:absent;
}
inline unsigned after(Text line,Text prefix){
    auto pos=line.find(prefix);
    return pos==Text::npos?absent:number(line.substr(pos+prefix.size()));
}
enum Origin : unsigned { Bone=1,Instance=2,World=4,Selector=8,IndexBuffer=16,Unknown=32 };
enum Tag : unsigned { Select=1,Phi=2,Compare=4,Cast=8,Binary=16,Mad=32,Bit=64,Other=128,
                      Limit=256,Indirection=512,Float=1024 };
struct Trace {
    unsigned tags{},fieldBits{},address{},inputs{},intrinsic{},otherOp{},rowMask{},columns{},clamp=absent;
    void merge(const Trace& b){
        tags|=b.tags;fieldBits|=b.fieldBits;address|=b.address;inputs|=b.inputs;
        rowMask|=b.rowMask;columns|=b.columns;
        if(b.clamp<clamp) clamp=b.clamp;
        if(!intrinsic) intrinsic=b.intrinsic;
        if(!otherOp) otherOp=b.otherOp;
    }
};
// fieldBits 0..3 map to 64,68,72,76. 4 identifies another row and 5
// an unresolved row. An address trace is a hint only, not a read permit.
struct Base {
    unsigned field=absent,shift{},mask=UINT32_MAX;
    bool operator==(const Base&) const=default;
};
struct Proof {
    Base base;
    unsigned rows{},count{},lanes{};
    bool conflict{};
};
struct Expr {
    // lane=4: no vertex input. Checked only under firstInstance=0,
    // SV_InstanceID=0 and VC_InstanceIdxOffset=0.
    unsigned lane=absent,scale{},offset{};
    Base base{};
    unsigned factor{};
    bool operator==(const Expr&) const=default;
    bool literal() const{return lane==4 && !factor;}
    bool raw() const{return lane<4 && scale==1 && !offset && !factor;}
    bool pureBase() const{return lane==4 && factor==1 && !offset;}
};
struct Value {
    unsigned mask=Unknown,handle=absent;
    bool scaled{};
    Expr expr;
    Trace trace;
    unsigned reg=absent,mod13=absent;
    bool intLoad{};
    unsigned term{},components{};
};
inline Expr literal(unsigned n){return n==absent?Expr{}:Expr{4,0,n};}
inline Expr combine(Text op,Expr x,Expr y){
    if(x.lane>4 || y.lane>4) return {};
    if(op=="add" || op=="mul" || op=="and" || op=="or" || op=="umin" || op=="umax")
        if(x.literal()) std::swap(x,y);
    if(op=="add"){
        if(x.lane<4 && y.lane<4 && x.lane!=y.lane) return {};
        if(x.factor && y.factor && x.base!=y.base) return {};
        if(y.offset>65535 || x.offset>65535-y.offset) return {};
        if(x.lane==4) x.lane=y.lane;
        if(y.factor) x.base=y.base;
        x.scale+=y.scale;x.factor+=y.factor;x.offset+=y.offset;
    }else if(!y.literal()) return {};
    else if(op=="mul" || op=="shl"){
        if(y.offset>16) return {};
        auto n=op=="mul"?y.offset:1u<<y.offset;
        if(!n) return literal(0);
        if(n>16 || x.offset>65535/n) return {};
        x.scale*=n;x.factor*=n;x.offset*=n;
    }else if(op=="and"){
        if(x.literal()) return literal(x.offset&y.offset);
        if(x.raw() && (y.offset&63)==63) return x; // measured positive IDs <64
        if(!x.pureBase()) return {};
        x.base.mask&=y.offset;
    }else if(op=="lshr"){
        if(y.offset>=32) return {};
        if(x.literal()) return literal(x.offset>>y.offset);
        if(!x.pureBase() || x.base.shift+y.offset>=32) return {};
        x.base.shift+=y.offset;x.base.mask>>=y.offset;
    }else if((op=="or" || op=="sub" || op=="umax") && !y.offset) return x;
    else if(op=="umin" && x.raw() && y.offset>=63) return x;
    else return {};
    return x.scale<=3 && x.factor<=3?x:Expr{};
}
inline Text token(Text text){
    return text.substr(0,text.find_first_of(" ,)\r\t"));
}
inline Value operand(Text text,const std::vector<Value>& values,unsigned id){
    text=token(text);
    bool ref=text.starts_with("%");
    if(ref) text.remove_prefix(1);
    if(text.empty() || text.find_first_not_of("0123456789")!=Text::npos) return {};
    unsigned n=number(text);
    if(ref) return n<id?values[n]:Value{};
    Value v;
    v.expr=literal(n);
    if(n!=absent) v.mod13=n%13;
    return v;
}
inline void calculate(Text op,const std::vector<Value>& values,unsigned id,Value& v){
    Text name=token(op);
    auto arg=[&](Text part){return operand(part,values,id);};
    auto has=[&](Text k){return op.find(k)!=Text::npos;};
    if(name=="call" && has("@dx.op.")){
        auto at=op.find("(i32 ");
        if(at==Text::npos){v.trace.tags|=Other;v.mask|=Unknown;return;}
        unsigned code=number(op.substr(at+5));
        v.trace.intrinsic=code;
        if(has("@dx.op.binary.i32(")){
            v.trace.tags|=Binary;
            name=code==40?"umin":code==39?"umax":"unsupported";
        }else if(has("@dx.op.tertiary.i32(") && (code==48 || code==49)){
            v.trace.tags|=Mad;
            name="mad";
        }else{v.trace.otherOp=code;v.trace.tags|=Other;v.mask|=Unknown;return;}
        at=op.find(", i32 ");
        if(at==Text::npos) return;
        auto args=op.substr(at+6);
        auto comma=args.find(", i32 ");
        if(comma==Text::npos) return;
        auto x=arg(args),y=arg(args.substr(comma+6));
        if(name=="mad"){
            auto next=args.find(", i32 ",comma+6);
            if(next!=Text::npos) v.expr=combine("add",combine("mul",x.expr,y.expr),arg(args.substr(next+6)).expr);
        }else{
            v.expr=combine(name,x.expr,y.expr);
            if(name=="umin"){
                v.trace.tags|=Limit;
                if(x.expr.literal()) v.trace.clamp=x.expr.offset;
                if(y.expr.literal()) v.trace.clamp=y.expr.offset;
            }
            if(name=="unsupported") v.trace.otherOp=code;
        }
        return;
    }
    if(name=="select" || name=="phi" || name=="icmp" || name=="fcmp"){
        v.trace.tags|=name=="select"?Select:name=="phi"?Phi:Compare;
        if(name=="icmp"){
            auto at=op.find(" i32 "),comma=op.find(", ");
            if(at!=Text::npos && comma!=Text::npos && at<comma){
                auto a=arg(op.substr(at+5)).expr,b=arg(op.substr(comma+2)).expr;
                if(a.literal() && b.literal()){
                    auto pred=op.substr(5,at-5);
                    if(pred=="eq") v.expr=literal(a.offset==b.offset);
                    if(pred=="ne") v.expr=literal(a.offset!=b.offset);
                    if(pred=="slt") v.expr=literal(int32_t(a.offset)<int32_t(b.offset));
                    if(pred=="sge") v.expr=literal(int32_t(a.offset)>=int32_t(b.offset));
                    if(pred=="ult") v.expr=literal(a.offset<b.offset);
                    if(pred=="uge") v.expr=literal(a.offset>=b.offset);
                }
            }
        }
        if(op.starts_with("select i1 ")){
            auto test=arg(op.substr(10)).expr;
            auto a=op.find(", i32 "),b=op.rfind(", i32 ");
            if(test.literal() && test.offset<2 && a!=Text::npos && a<b)
                v.expr=arg(op.substr((test.offset?a:b)+6)).expr;
        }
        v.mask|=Unknown;
        return;
    }
    if(name=="trunc" || name=="zext" || name=="sext" || name=="bitcast" ||
       name=="uitofp" || name=="sitofp" || name=="fptoui" || name=="fptosi"){
        v.trace.tags|=Cast;
        v.mask|=Unknown;
        return;
    }
    if(name=="and" || name=="or" || name=="lshr" || name=="shl" || name=="xor") v.trace.tags|=Bit;
    else if(name!="add" && name!="sub" && name!="mul"){
        v.trace.tags|=name.starts_with("f")?Float:Other;
        v.mask|=Unknown;
        return;
    }
    auto at=op.find("i32 ");
    if(at==Text::npos) return;
    auto pair=op.substr(at+4);
    auto comma=pair.find(", ");
    if(comma==Text::npos) return;
    auto x=arg(pair),y=arg(pair.substr(comma+2));
    v.expr=combine(name,x.expr,y.expr);
    if(name=="mul" && (x.mod13==0 || y.mod13==0)) v.mod13=0;
    if(name=="add" && x.mod13<13 && y.mod13<13) v.mod13=(x.mod13+y.mod13)%13;
    if(v.expr.literal()) v.mod13=v.expr.offset%13;
}
inline void extract(Text op,const Value& first,Value& v){
    unsigned k=after(op,", ");
    if(k>=4) return;
    if(first.reg==10 && first.intLoad && first.expr.literal() && !first.expr.offset && !k)
        v.expr=literal(0);
    if(first.reg==4){
        if(first.mod13<13) v.trace.rowMask|=1u<<first.mod13;
        v.trace.columns|=1u<<k;
        if(first.mod13==4) v.trace.fieldBits|=1u<<k;
        else v.trace.fieldBits|=first.mod13<13?16:32;
        if(first.intLoad && first.expr.literal() && first.expr.offset==4){
            v.expr={4,0,0,{k},1};
        }
    }
}
// A confirmed branch can disambiguate a phi selector. Never resolve an
// opaque condition by choosing whichever incoming expression looks useful.
struct Flow {
    unsigned block{},next=absent,previous=absent;
    void step(Text line,const std::vector<Value>& values){
        if(line.starts_with("; <label>:")){
            auto label=number(line.substr(10));
            if(next!=absent && next==label){previous=block;block=label;next=absent;}
            return;
        }
        if(block==absent || next!=absent) return;
        if(line.starts_with("  br label %")) next=after(line,"label %");
        else if(line.starts_with("  br i1 %")){
            unsigned test=after(line,"br i1 %");
            auto a=line.find("label %"),b=line.rfind("label %");
            if(test<values.size() && values[test].expr.literal() && values[test].expr.offset<=1 &&
               a!=Text::npos && a<b)
                next=number(line.substr((values[test].expr.offset?a:b)+7));
            if(next==absent) block=absent;
        }else if(line.starts_with("  switch ") || line.starts_with("  indirectbr ")) block=absent;
        if(next!=absent && next<=block){block=absent;next=absent;}
    }
    Expr phi(Text op,const std::vector<Value>& values,unsigned id) const {
        if(block==absent || previous==absent || next!=absent || !op.starts_with("phi i32 ")) return {};
        for(auto pos=op.find("[ ");pos!=Text::npos;pos=op.find("[ ",pos+2)){
            auto end=op.find(" ]",pos);
            if(end==Text::npos) return {};
            auto part=op.substr(pos+2,end-pos-2);
            if(after(part,", %")==previous) return operand(part,values,id).expr;
        }
        return {};
    }
};
inline void prove(Proof& p,const Expr& x){
    if(x.lane>=4 || x.scale!=3 || x.offset>2 || (x.factor && x.factor!=3)) return;
    if(p.count && p.base!=x.base) p.conflict=true;
    p.base=x.base;p.rows|=1u<<(x.lane*3+x.offset);++p.count;
    if(((p.rows>>(3*x.lane))&7)==7) p.lanes|=1u<<x.lane;
}
} // namespace ac6::corevs::b5
