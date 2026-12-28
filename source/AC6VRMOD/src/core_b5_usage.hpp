#pragma once
#include <array>
#include "core_b5_proof.hpp"
#include "core_b5_eval.hpp"
#include <cstdint>
#include <mutex>
#include <string_view>
#include <vector>

// Bounded DXC diagnostics. Follow register-index dependencies, not the
// shader's result values. Nothing in this file grants a buffer read.
namespace ac6::corevs::b5 {
struct Signature {
    unsigned bones=absent,instance=absent,range=absent,world=absent,selector=absent,raw=absent;
    bool operator==(const Signature&) const = default;
};
struct Usage {
    const char* state="not-inspected";
    unsigned loads{},fixed{},dynamic{},bone{},instance{},b4{},b10{},t25{},times3{},uncertain{},maxFixed{};
    unsigned direct{},rows{},lanes{};
    Trace trace;
    Proof proof;
    std::shared_ptr<const Address> address;
};
// The PSO lifetime is shorter than the diagnostic run. Keep only the
// native DXIL identity and aggregate counts, never pointers or shader code.
using Identity=std::array<unsigned char,16>;
struct Key {
    Identity id;
    Signature signature;
    bool operator==(const Key&) const = default;
};
struct Result {
    Usage usage;
    unsigned serial{};
    bool reused{};
};
struct Counts {unsigned eligible{},unique{},reused{},limited{};};
class Cache {
    struct Entry { Key key; Usage usage; };
    std::array<Entry,16> entries{};
    std::mutex guard;
    Counts totals{};
public:
    Counts counts(){
        std::lock_guard lock(guard);
        return totals;
    }
    template<class Analyze> Result query(Key key,bool target,Analyze analyze){
        if(key.id==Identity{}) return {Usage{"missing-identity"}};
        // Only during eligible PSO creation. Concurrent copies must observe
        // the completed analysis even when the 16 unique slots are full.
        std::lock_guard lock(guard);
        ++totals.eligible;
        for(unsigned i=0;i<totals.unique;++i) if(entries[i].key==key){
            ++totals.reused;
            return {entries[i].usage,i+1,true};
        }
        // Reserve the last four for the exact VS observed on BD8070.
        if(totals.unique>=(target?entries.size():entries.size()-4)){
            ++totals.limited;
            return {Usage{"probe-limit"}};
        }
        auto& entry=entries[totals.unique++];
        entry={key,Usage{"analysis-failed"}};
        try{entry.usage=analyze();}catch(...){}
        return {entry.usage,totals.unique,false};
    }
};
inline Usage inspect(Text code,const Signature& sig){
    Usage u{"unsupported"};
    if(code.empty() || code.size()>1024*1024 || sig.range==absent) return u;
    std::vector<Value> values;
    unsigned functions=0;
    Flow flow;
    Builder builder;
    while(!code.empty()){
        auto eol=code.find('\n');
        auto line=code.substr(0,eol);
        code=eol==Text::npos?Text{}:code.substr(eol+1);
        if(line.starts_with("define ") && ++functions!=1) return Usage{"multi-function"};
        if(!functions) continue;
        if(!line.starts_with("  %")){flow.step(line,values);continue;}
        line=line.substr(0,line.find(';'));
        auto split=line.find(" = ");
        if(split==Text::npos) continue;
        auto id=number(line.substr(3,split-3));
        if(id==absent || id>8192 || id<values.size()) return Usage{"unsupported-ssa"};
        auto op=line.substr(split+3);
        values.resize(id+1);
        auto& v=values[id];
        unsigned mask=0,refs=0;
        Value first{};
        bool scaled=false;
        for(size_t i=op.find('%');i!=Text::npos;i=op.find('%',i+1)){
            auto n=number(op.substr(i+1));
            if(n==absent) continue; // named DXIL types
            auto input=n<id?values[n]:Value{};
            if(!refs++) first=input;
            mask|=input.mask;scaled|=input.scaled;v.trace.merge(input.trace);
        }
        auto has=[&](Text token){return op.find(token)!=Text::npos;};
        if(has("@dx.op.createHandle(")){
            auto kind=after(op,"i32 57, i8 ");
            auto range=after(op,", i32 ");
            auto reg=after(op.substr(op.rfind(", i32 ")==Text::npos?0:op.rfind(", i32 ")),", i32 ");
            if(kind==2 && reg==5 && range!=sig.range) return Usage{"range-mismatch"};
            if(kind==2 && reg==4 && range!=sig.world) continue;
            if(kind==2 && reg==10 && sig.selector!=absent && range!=sig.selector) continue;
            if(kind==0 && reg==25 && sig.raw!=absent && range!=sig.raw) continue;
            if(kind==2 && (reg==4 || reg==5 || reg==10)) v.handle=reg;
            if(kind==0 && reg==25) v.handle=25;
        }else if(has("@dx.op.createHandleFromBinding(")){
            unsigned reg=after(op,"ResBind { i32 ");
            unsigned end=after(op,", i32 ");
            if(reg!=after(op,"}, i32 ")) continue;
            if(reg==end && has(", i32 0, i8 2 }") && (reg==4 || reg==5 || reg==10)) v.handle=reg;
            if(reg==end && has(", i32 0, i8 0 }") && reg==25) v.handle=25;
        }else if(has("@dx.op.annotateHandle(")){
            v=first;
        }else if(has("@dx.op.loadInput.")){
            auto n=after(op,"i32 4, i32 ");
            if(n<32) v.trace.inputs|=1u<<n;
            if(n!=absent && n==sig.bones){
                v.mask=Bone;
                auto lane=after(op,", i32 0, i8 ");
                if(lane<4 && has("@dx.op.loadInput.i32(")){
                    v.expr={lane,1,0};v.term=builder.add(Math::input,0,0,lane);
                }
            }
            if(n!=absent && n==sig.instance && has("@dx.op.loadInput.i32(")){
                v.mask=Instance;
                v.expr=literal(0);
                v.term=builder.add(Math::instance);
            }
        }else if(has("@dx.op.cbufferLoadLegacy.")){
            if(first.handle==4 || first.handle==10){
                auto at=op.rfind(", i32 ");
                if(at==Text::npos) continue;
                auto address=operand(op.substr(at+6),values,id);
                v.mask=first.handle==4?World:Selector;
                v.reg=first.handle;
                v.intLoad=has("@dx.op.cbufferLoadLegacy.i32(i32 59,") &&
                    (v.reg==4?sig.world:sig.selector)!=absent;
                if(v.intLoad || (v.reg==4 && sig.world!=absent && has("@dx.op.cbufferLoadLegacy.f32(i32 59,")))
                    v.term=builder.arg(op.substr(at+6),values,id);
                if(address.expr.literal()) v.expr=address.expr;
                v.mod13=address.expr.literal()?address.expr.offset%13:address.mod13;
                if(v.reg==4 && op.substr(at+6).starts_with("%")) v.trace.address|=address.mask;
            }
            if(first.handle!=5) continue;
            ++u.loads;
            auto at=op.rfind(", i32 ");
            if(at==Text::npos){++u.uncertain;continue;}
            auto operand=op.substr(at+6);
            if(operand.starts_with("%")){
                ++u.dynamic;
                unsigned n=number(operand.substr(1));
                auto index=n<id?values[n]:Value{};
                if(index.mask&Unknown) ++u.uncertain;
                if(index.mask&Bone) ++u.bone;
                if(index.mask&Instance) ++u.instance;
                if(index.mask&World) ++u.b4;
                if(index.mask&Selector) ++u.b10;
                if(index.mask&IndexBuffer) ++u.t25;
                if(index.scaled) ++u.times3;
                u.trace.merge(index.trace);
                auto x=index.expr;
                if(has("@dx.op.cbufferLoadLegacy.f32(i32 59,") && flow.next==absent && flow.block!=absent){
                    prove(u.proof,x);
                    builder.record(index.term);
                }
                if(index.mask==Bone && x.lane<4 && x.scale==3 && x.offset<3 &&
                   has("@dx.op.cbufferLoadLegacy.f32(i32 59,")){
                    ++u.direct;
                    u.rows|=1u<<(x.lane*3+x.offset);
                }
            }else if(auto reg=number(operand);reg!=absent){
                ++u.fixed;
                if(reg>u.maxFixed) u.maxFixed=reg;
            }else ++u.uncertain;
        }else if(has("@dx.op.bufferLoad.") || has("@dx.op.rawBufferLoad.")){
            if(first.handle==25){
                v.mask=IndexBuffer;v.trace.tags|=Indirection;
                auto at=op.find(", i32 ");
                if(has("@dx.op.bufferLoad.i32(i32 68,") && has(", i32 undef)")) v.components=15;
                if(has("@dx.op.rawBufferLoad.i32(i32 139,") && has(", i32 4)"))
                    v.components=after(op,", i32 undef, i8 ");
                if(sig.raw!=absent && at!=Text::npos && v.components && v.components<=15){
                    v.reg=25;v.term=builder.arg(op.substr(at+6),values,id);
                }
            }
        }else if(refs){
            v.mask=mask;
            v.term=builder.parse(op,values,id,first);
            if(op.starts_with("extractvalue ")) extract(op,first,v);
            else {
                calculate(op,values,id,v);
                if(op.starts_with("phi ")) v.expr=flow.phi(op,values,id);
            }
            v.scaled=scaled || (op.starts_with("mul ") &&
                     (after(op,", ")==3 || after(op,"i32 ")==3));
        }
    }
    u.state=!u.loads?"no-b5-legacy-load":u.uncertain?"partial":"observed";
    if(u.loads && u.dynamic==u.loads && u.bone==u.loads && u.b4==u.loads &&
       u.trace.fieldBits==1 && u.trace.address==IndexBuffer)
        u.address=builder.finish(u.loads);
    for(unsigned i=0;i<4;++i) if(((u.rows>>(3*i))&7)==7) u.lanes|=1u<<i;
    return u;
}
} // namespace ac6::corevs::b5
