#pragma once
#include "core_b5_dependency.hpp"
#include <bit>

// Domain of the sole b4 row selected through t25. CPU arithmetic only.
// A finite support proof covers every uint32_t word. Counterexamples may
// refute a bound, never prove one. No descriptor or shader data is read.
namespace ac6::corevs::diagnosis {
struct Domain {
    const char* state="unproved";
    unsigned allowed{},bits{},tested{};
    bool complete{};
    bool proves(unsigned selected,bool identical)const{
        return selected<2 && complete && (allowed==(1u<<selected) ||
            (allowed==3 && identical));
    }
};
inline Domain domain(const Address& a,unsigned selector) {
    Domain d;
    auto p=audit(a,selector);
    if(selector>1 || p.words!=1 || p.bases!=1 || p.directRows ||
       (std::string_view(p.state)!="b4-selector-unproved" &&
        std::string_view(p.state)!="constant-b4-selector")) return d;
    unsigned row=0,word=0;
    for(unsigned i=1;i<=a.count;++i){
        if(a.terms[i].kind==Math::base) row=a.terms[i].a;
        if(a.terms[i].kind==Math::word) word=i;
    }
    if(!row || !word || word>row) return d;
    constexpr uint32_t all=UINT32_MAX;
    std::array<uint32_t,128> need{};
    need[row]=all;
    // Required bits for exact unsigned 32-bit arithmetic. Truncation of
    // carries is valid only above the highest observed result bit.
    for(unsigned i=row;i;i--) if(need[i]){
        auto [op,x,y,k]=a.terms[i];
        if(x>=i || y>=i) return d;
        auto mask=need[i];
        const auto& right=a.terms[y];
        const auto& left=a.terms[x];
        switch(op){
        case Math::constant:case Math::instance:case Math::selector:case Math::word:break;
        case Math::bits:case Math::either:
            need[x]|=right.kind==Math::constant?mask&(op==Math::bits?right.imm:~right.imm):mask;
            need[y]|=left.kind==Math::constant?mask&(op==Math::bits?left.imm:~left.imm):mask;
            break;
        case Math::different:need[x]|=mask;need[y]|=mask;break;
        case Math::plus:case Math::minus:case Math::times:
            need[x]|=all>>std::countl_zero(mask);need[y]|=all>>std::countl_zero(mask);break;
        case Math::low:case Math::high:need[x]=need[y]=all;break;
        case Math::left:case Math::right:case Math::aright:
            if(right.kind!=Math::constant || right.imm>=32) return d;
            need[y]=all;
            if(op==Math::left) need[x]|=mask>>right.imm;
            else need[x]|=(mask<<right.imm)|(op==Math::aright?0x80000000u:0u);
            break;
        case Math::narrow:case Math::widen:case Math::sign:
            if(k!=8 && k!=16) return d;
            need[x]|=mask&((1u<<k)-1u);
            if(op==Math::sign) need[x]|=1u<<(k-1);
            break;
        default:return d;
        }
    }
    d.bits=std::popcount(need[word]);
    auto check=[&](unsigned value){
        std::array<uint32_t,128> v{};
        for(unsigned i=1;i<=row;++i) if(need[i] || a.terms[i].kind==Math::constant){
            auto [op,l,r,k]=a.terms[i];
            auto x=v[l],y=v[r];auto& z=v[i];
            switch(op){
            case Math::constant:z=k;break;
            case Math::instance:z=0;break;
            case Math::selector:z=selector;break;
            case Math::word:z=value;break;
            case Math::bits:z=x&y;break;
            case Math::either:z=x|y;break;
            case Math::different:z=x^y;break;
            case Math::plus:z=x+y;break;
            case Math::minus:z=x-y;break;
            case Math::times:z=x*y;break;
            case Math::low:z=std::min(x,y);break;
            case Math::high:z=std::max(x,y);break;
            case Math::left:z=x<<y;break;
            case Math::right:z=x>>y;break;
            case Math::aright:z=uint32_t(int32_t(x)>>y);break;
            case Math::narrow:case Math::widen:z=x&((1u<<k)-1u);break;
            case Math::sign:z=uint32_t(int32_t(x<<(32-k))>>(32-k));break;
            default:return false;
            }
        }
        ++d.tested;
        if(v[row]==4) d.allowed|=1;
        else if(v[row]==17) d.allowed|=2;
        else {d.state="other-row-possible";return false;}
        return true;
    };
    if(d.bits>10){
        d.state="support-too-wide";
        for(unsigned v:{0u,1u,2u,3u,UINT32_MAX}) if(!check(v)) return d;
        for(unsigned n=0;n<32;++n) if(!check(1u<<n)) return d;
        return d;
    }
    unsigned subset=0;
    do{
        if(!check(subset)) return d;
        subset=(subset-need[word])&need[word];
    }while(subset);
    d.complete=true;
    d.state=d.allowed==3?"declared-only":d.allowed==1?"only-0":"only-1";
    return d;
}
} // namespace ac6::corevs::diagnosis
