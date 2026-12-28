#pragma once
#include "core_b5_usage.hpp"
#include <algorithm>
#include <string_view>
// CPU diagnostic only. No device, resource or shader capture.
namespace ac6::corevs::diagnosis {
using namespace ac6::corevs::b5;
struct Bits{
    uint32_t ones{},zeros{}; // disjoint masks, unconstrained elsewhere
    static Bits exact(uint32_t v){return {v,~v};}
    bool known() const{return (ones|zeros)==UINT32_MAX;}
    bool is(uint32_t n)const{return known() && ones==n;}
};
struct Report {
    const char* state="unsupported";
    unsigned words{},bases{},directRows{},unknownBases{},constantBases{};
    unsigned wordOffset=absent;
    std::shared_ptr<const Address> simplified;
};
// Specialized to instance=0 and the verified b10 selector. A word is
// unconstrained over all 32 bits, including missing or null t25 data.
// Keep the raw DWORD unresolved: zero is never used as a guessed value.
inline Report audit(const Address& a,unsigned selector){
    Report r;
    if(selector>1 || !a.loads || a.loads>a.rows.size() || !a.count || a.count>=a.terms.size())return r;
    std::array<Bits,128> val{};
    std::array<bool,128> raw{};
    Builder b;
    b.terms.assign(a.terms.begin(),a.terms.begin()+a.count+1);
    for(unsigned i=1;i<=a.count;++i){
        auto [op,u,v,k]=a.terms[i];
        if(u>=i || v>=i)return r;
        auto x=val[u],y=val[v];
        auto& z=val[i];
        bool both=x.known() && y.known();
        raw[i]=raw[u]||raw[v];
        auto set=[&](uint32_t n){z=Bits::exact(n);};
        switch(op){
        case Math::constant:set(k);break;
        case Math::instance:set(0);break;
        case Math::selector:set(selector);break;
        case Math::input:if(k>=4)return r;break;
        case Math::word:{
            if(!u || !x.known() || x.ones>UINT32_MAX-k || (x.ones+k)%4 || raw[u])return r;
            if(r.words && r.wordOffset!=x.ones+k)return r;
            r.wordOffset=x.ones+k;
            ++r.words;raw[i]=true;
            break;
        }
        case Math::base:{
            // A read from a different b4 row is not equivalent even if
            // both rows happened to contain the same value on one frame.
            if(k!=0 || !u)return r;
            ++r.bases;
            if(!x.is(13*selector+4)){++r.unknownBases;}
            else{
                ++r.constantBases;
                b.terms[i].a=b.add(Math::constant,0,0,x.ones);
            }
            raw[i]=false; // references past a b4 read counted separately
            break;
        }
        case Math::bits:z={x.ones&y.ones,x.zeros|y.zeros};break;
        case Math::either:z={x.ones|y.ones,x.zeros&y.zeros};break;
        case Math::different:
            if(u==v)set(0);
            else z={(x.ones&y.zeros)|(x.zeros&y.ones),(x.ones&y.ones)|(x.zeros&y.zeros)};
            break;
        case Math::plus:if(both)set(x.ones+y.ones);else if(x.is(0))z=y;else if(y.is(0))z=x;break;
        case Math::minus:if(u==v)set(0);else if(both)set(x.ones-y.ones);else if(y.is(0))z=x;break;
        case Math::times:
            if(x.is(0)||y.is(0))set(0);
            else if(both)set(x.ones*y.ones);
            else if(y.is(1))z=x;else if(x.is(1))z=y;
            break;
        case Math::left:case Math::right:case Math::aright:
            if(!y.known()||y.ones>=32)return r;
            if(op==Math::left)z={x.ones<<y.ones,~((~x.zeros)<<y.ones)};
            if(op==Math::right)z={x.ones>>y.ones,~((~x.zeros)>>y.ones)};
            if(op==Math::aright)z={uint32_t(int32_t(x.ones)>>y.ones),uint32_t(int32_t(x.zeros)>>y.ones)};
            break;
        case Math::low:case Math::high:
            if(both)set(op==Math::low?std::min(x.ones,y.ones):std::max(x.ones,y.ones));
            else if(op==Math::low && (x.is(0)||y.is(0)))set(0);
            break;
        case Math::narrow:case Math::widen:
            if(k!=8 && k!=16)return r;
            z={x.ones&((1u<<k)-1),x.zeros|~((1u<<k)-1)};break;
        case Math::sign:case Math::uintFloat:case Math::intFloat:case Math::floatUint:case Math::floatInt:
            // Never delete an unproved t25-dependent conversion. Bone
            // conversions remain in the original checked evaluator.
            if(raw[u] || (op==Math::sign && k!=8 && k!=16))return r;
            break;
        default:return r;
        }
        if(z.ones&z.zeros)return r;
    }
    for(unsigned i=0;i<a.loads;++i){
        auto j=a.rows[i];if(!j||j>a.count)return r;
        if(raw[j])++r.directRows;
        b.record(j);
    }
    if(!r.words||!r.bases)return r;
    if(r.directRows){r.state="t25-in-b5-arithmetic";return r;}
    if(r.unknownBases){r.state="b4-selector-unproved";return r;}
    auto rebuilt=b.finish(a.loads);
    if(!rebuilt || rebuilt->laneMask!=a.laneMask)return r;
    for(unsigned i=1;i<=rebuilt->count;++i)if(rebuilt->terms[i].kind==Math::word)return r;
    // Only the host-side diagnostic formula can be simplified. All
    // original checks for the selected field, slot, row and casts remain.
    r.state="constant-b4-selector";
    r.simplified=rebuilt;
    return r;
}
}

