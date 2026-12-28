#pragma once
#include "core_b5_proof.hpp"
#include <array>
#include <bit>
#include <cmath>
#include <memory>
#include <optional>

// Bounded scalar address arithmetic. Keep only the numeric dependencies of
// b5 register numbers. No DXIL, disassembly, resource pointers or raw data.
namespace ac6::corevs::b5 {
enum class Math : unsigned char {
    invalid,constant,input,instance,selector,word,base,
    plus,minus,times,left,right,aright,bits,either,different,
    widen,sign,narrow,uintFloat,intFloat,floatUint,floatInt,low,high
};
struct Term {Math kind{};unsigned a{},b{},imm{};};
struct Address {
    std::array<Term,128> terms{};
    std::array<unsigned,12> rows{};
    unsigned count{},loads{},laneMask{},casts{};
    // Evaluate with the single instance and a specific positively weighted
    // input ID. Every row must depend on exactly one BLENDINDICES lane.
    template<class Read>
    const char* evaluate(unsigned id,unsigned lanes,unsigned selector,const std::array<uint32_t,4>& fields,
                         Read& read,unsigned& slot,unsigned& byte) const{
        if(!loads || loads>rows.size() || count>=terms.size()) return "invalid-formula";
        std::array<uint32_t,128> value{},deps{};
        unsigned b4=absent;
        for(unsigned i=1;i<=count;++i){
            auto [kind,a,b,k]=terms[i];
            if(a>=i || b>=i) return "invalid-formula";
            uint32_t x=value[a],y=value[b];
            auto& z=value[i];deps[i]=deps[a]|deps[b];
            switch(kind){
            case Math::constant:z=k;break;
            case Math::input:z=id;deps[i]=1u<<k;break;
            case Math::instance:z=0;break; // firstInstance=0, instanceCount=1
            case Math::selector:z=selector;break;
            case Math::word:{
                if(deps[a] || x%4 || x>UINT32_MAX-k) return "t25-address";
                if(auto why=read(x+k,z)) return why;
                break;
            }
            case Math::base:
                if(deps[a] || x!=13*selector+4 || k>=4) return "b4-selector-mismatch";
                if(b4!=absent && b4!=k) return "mixed-bases";
                b4=k;z=fields[k];
                if(z==UINT32_MAX || z==0xff7fffff || z==0x3f800000) return "sentinel-b4";
                break;
            case Math::plus:z=x+y;break;
            case Math::minus:z=x-y;break;
            case Math::times:z=x*y;break;
            case Math::left:if(y>=32)return "shift";z=x<<y;break;
            case Math::right:if(y>=32)return "shift";z=x>>y;break;
            case Math::aright:if(y>=32)return "shift";z=uint32_t(int32_t(x)>>y);break;
            case Math::bits:z=x&y;break;
            case Math::either:z=x|y;break;
            case Math::different:z=x^y;break;
            case Math::low:z=x<y?x:y;break;
            case Math::high:z=x>y?x:y;break;
            case Math::widen:case Math::narrow:z=x&((1u<<k)-1u);break;
            case Math::sign:z=uint32_t(int32_t(x<<(32-k))>>(32-k));break;
            case Math::uintFloat:case Math::intFloat:
                if(x>16777216) return "imprecise-cast";
                z=std::bit_cast<uint32_t>(float(x));break;
            case Math::floatUint:case Math::floatInt:{
                float f=std::bit_cast<float>(x);
                if(!(f>=0 && f<=16777216 && std::trunc(f)==f)) return "imprecise-cast";
                z=uint32_t(f);break;
            }
            default:return "unknown-arithmetic";
            }
        }
        if(b4==absent) return "unproved-b4-field";
        byte=64+4*b4;
        std::array<unsigned,4> columns{};
        slot=absent;
        for(unsigned j=0;j<loads;++j){
            unsigned term=rows[j];
            if(!term || term>count || !std::has_single_bit(deps[term])) return "ambiguous-lane";
            unsigned lane=std::countr_zero(deps[term]);
            if(!(lanes&deps[term])) continue;
            auto row=value[term];
            if(slot!=absent && slot!=row/3) return "mixed-indices";
            slot=row/3;
            columns[lane]|=1u<<(row%3);
        }
        for(unsigned i=0;i<4;++i) if((lanes&(1u<<i)) && columns[i]!=7) return "incomplete-triplet";
        return slot==absent?"missing-lane":nullptr;
    }
};
// While DXC's temporary text is live, fold only supported scalar operands
// into a small address calculation. Drop all unrelated values on return.
struct Builder {
    std::vector<Term> terms{{}};
    std::array<unsigned,12> rows{};
    unsigned loads{};
    unsigned add(Math kind,unsigned a=0,unsigned b=0,unsigned k=0){
        if(kind==Math::invalid || terms.size()>=32768) return 0;
        terms.push_back({kind,a,b,k});
        return unsigned(terms.size()-1);
    }
    unsigned arg(Text t,const std::vector<Value>& values,unsigned id){
        t=token(t);
        if(t.starts_with("%")){
            auto n=number(t.substr(1));
            return n<id?values[n].term:0;
        }
        bool neg=t.starts_with("-");
        if(neg) t.remove_prefix(1);
        if(t.empty() || t.find_first_not_of("0123456789")!=Text::npos) return 0;
        unsigned v{};if(std::from_chars(t.data(),t.data()+t.size(),v).ec!=std::errc{}) return 0;
        return add(Math::constant,0,0,neg?0u-v:v);
    }
    unsigned parse(Text op,const std::vector<Value>& values,unsigned id,const Value& first){
        Text name=token(op);
        if(name=="extractvalue"){
            auto k=after(op,", ");
            if(k>=4 || !first.term) return 0;
            if(first.reg==25 && (first.components&(1u<<k)))
                return add(Math::word,first.term,0,k*4);
            if(first.reg==10 && first.intLoad && first.expr.literal() && !first.expr.offset && !k)
                return add(Math::selector);
            if(first.reg==4) return add(Math::base,first.term,0,k);
            return 0;
        }
        if(name=="bitcast" && (op.starts_with("bitcast i32 ") || op.starts_with("bitcast float ")) &&
           (op.find(" to i32")!=Text::npos || op.find(" to float")!=Text::npos)) return first.term;
        if(name=="zext" || name=="sext" || name=="trunc"){
            auto from=after(op," i"),to=after(op," to i");
            if(name=="trunc" && from==32 && (to==8 || to==16)) return add(Math::narrow,first.term,0,to);
            if(to==32 && (from==8 || from==16))
                return add(name=="sext"?Math::sign:Math::widen,first.term,0,from);
            return 0;
        }
        if((name=="uitofp" || name=="sitofp") && op.find(" i32 ")!=Text::npos && op.find(" to float")!=Text::npos)
            return add(name=="uitofp"?Math::uintFloat:Math::intFloat,first.term);
        if((name=="fptoui" || name=="fptosi") && op.find(" float ")!=Text::npos && op.find(" to i32")!=Text::npos)
            return add(name=="fptoui"?Math::floatUint:Math::floatInt,first.term);
        if(name=="call" && op.find("@dx.op.binary.i32(")!=Text::npos){
            auto code=after(op,"(i32 ");
            auto pos=op.find(", i32 "),end=op.rfind(", i32 ");
            if(pos==Text::npos || pos==end || (code!=39 && code!=40)) return 0;
            return add(code==40?Math::low:Math::high,arg(op.substr(pos+6),values,id),arg(op.substr(end+6),values,id));
        }
        auto kind=name=="add"?Math::plus:name=="sub"?Math::minus:name=="mul"?Math::times:
            name=="and"?Math::bits:name=="or"?Math::either:name=="xor"?Math::different:
            name=="shl"?Math::left:name=="lshr"?Math::right:name=="ashr"?Math::aright:Math::invalid;
        auto pos=op.find(" i32 "),end=op.find(", ");
        if(kind==Math::invalid || pos==Text::npos || end==Text::npos || end<pos) return 0;
        return add(kind,arg(op.substr(pos+5),values,id),arg(op.substr(end+2),values,id));
    }
    void record(unsigned n){
        if(loads<rows.size()) rows[loads]=n;
        ++loads;
    }
    std::shared_ptr<const Address> finish(unsigned expected) const{
        if(loads!=expected || !loads || loads>rows.size()) return {};
        auto out=std::make_shared<Address>();
        std::vector<unsigned> old(terms.size());
        bool bad=false;
        auto copy=[&](auto& self,unsigned i,unsigned depth)->unsigned{
            if(!i || depth>40 || i>=terms.size()){bad=true;return 0;}
            if(old[i]) return old[i];
            auto t=terms[i];
            if(t.kind==Math::input) out->laneMask|=1u<<t.imm;
            if(t.kind>=Math::widen) out->casts|=1u<<(unsigned(t.kind)-unsigned(Math::widen));
            if(t.kind>=Math::word) t.a=self(self,t.a,depth+1);
            if((t.kind>=Math::plus && t.kind<=Math::different) || t.kind==Math::low || t.kind==Math::high)
                t.b=self(self,t.b,depth+1);
            if(bad || out->count+1>=out->terms.size()){bad=true;return 0;}
            out->terms[++out->count]=t;
            return old[i]=out->count;
        };
        for(unsigned i=0;i<loads && !bad;++i) out->rows[i]=copy(copy,rows[i],0);
        out->loads=loads;
        return bad || !out->laneMask?nullptr:out;
    }
};
} // namespace ac6::corevs::b5
