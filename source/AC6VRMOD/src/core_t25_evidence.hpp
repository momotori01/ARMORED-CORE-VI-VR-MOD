#pragma once
#include "core_copy_origin.hpp"
#include <array>
#include <atomic>
#include <span>
#include <optional>
#include <cstring>

// AC TEST metadata only. No source bytes, handles or pointers in the journal.
// Filter by observed allocation size only for cost. Identity always uses the
// unique resource generation from the actual t25 descriptor.
namespace ac6::t25audit {
using namespace ac6::coreorigin;
constexpr uint64_t watchedBytes=5632;
constexpr unsigned uav=8,so=256,vs=64,dest=1024;
inline std::array<std::atomic<uint64_t>,64> filter{};
inline unsigned key(uint64_t h){return unsigned((h>>4)^(h>>17)^(h>>31))&4095;}
inline void note(uint64_t h){
    const auto k=key(h);
    filter[k>>6].fetch_or(1ull<<(k&63),std::memory_order_release);
}
inline bool maybe(uint64_t h){
    const auto k=key(h);
    return h && (filter[k>>6].load(std::memory_order_acquire)&(1ull<<(k&63)));
}
enum class Kind:unsigned {Copy,Barrier,Stream,Counter,Clear};
struct Use {
    uint64_t generation{};
    unsigned before{},oldState{},newState{};
    Kind kind{};
};
struct List {
    std::array<Use,16> events{};
    unsigned count{};
    bool lost{},submitted{};
    void reset(){count=0;lost=submitted=false;}
    void push(Use e){
        if(!e.generation || count==events.size()){lost=true;return;}
        events[count++]=e;
    }
};
struct Record {
    uint64_t generation{};
    unsigned copies{},copyQueue{},lastQueue{},transitions{},uavUse{},streamUse{},
             streamBinds{},counterBinds{},clears{},lastState{},toVS{},mismatch{};
    bool replay{},cross{},stateSeen{};
};
struct Ledger {
    std::array<Record,256> records{};
    unsigned drops{};
    // Existing queue submission lock, CPU submission order only.
    void apply(const Use& e,unsigned queue,bool repeated){
        if(!queue || !e.generation){++drops;return;}
        auto& r=records[e.generation%records.size()];
        if(r.generation!=e.generation){
            if(r.generation)++drops;
            r={};r.generation=e.generation;
        }
        if(r.lastQueue && queue!=r.lastQueue)r.cross=true;
        r.lastQueue=queue;
        r.replay|=repeated;
        switch(e.kind){
        case Kind::Copy:++r.copies;r.copyQueue=queue;break;
        case Kind::Stream:++r.streamBinds;break;
        case Kind::Counter:++r.counterBinds;break;
        case Kind::Clear:++r.clears;break;
        case Kind::Barrier:
            ++r.transitions;
            // A transition is evidence of state use, never a proof of writes.
            if((e.oldState|e.newState)&uav)++r.uavUse;
            if((e.oldState|e.newState)&so)++r.streamUse;
            if(e.newState&vs)++r.toVS;
            if(r.stateSeen && e.oldState!=r.lastState)++r.mismatch;
            r.lastState=e.newState;r.stateSeen=true;
            break;
        }
    }
    Record get(const Endpoint& b)const{
        if(!b.generation || b.life.expired() || b.capacity!=watchedBytes)return {};
        auto& r=records[b.generation%records.size()];
        return r.generation==b.generation?r:Record{};
    }
    // Sampling is decided once alongside the origin record. A missing
    // first descriptor cannot shift the subsequent sparse records.
    void report(const Target& t,unsigned queue,unsigned frame,unsigned probe,unsigned ordinal)const{
        if(t.buffer.capacity!=watchedBytes || t.buffer.life.expired())return;
        auto r=get(t.buffer);
        auto flags=t.buffer.usage;
        LOGI("core t25 usage frame=%u probe=%u capUAV=%u capSO=%u observed=%u copies=%u copyQsame=%u transitions=%u uavStates=%u soStates=%u soBinds=%u soCounters=%u clears=%u toVS=%u last=0x%x gaps=%u replay=%u cross=%u drops=%u syncProven=0 valueProven=0 ordinal=%u gen=%llu",
             frame,probe,unsigned((flags&uav)!=0),unsigned((flags&so)!=0),unsigned(r.generation!=0),
             r.copies,unsigned(queue && queue==r.copyQueue),r.transitions,r.uavUse,r.streamUse,
             r.streamBinds,r.counterBinds,r.clears,r.toVS,r.lastState,r.mismatch,unsigned(r.replay),
             unsigned(r.cross || (r.lastQueue && r.lastQueue!=queue)),drops,ordinal,t.buffer.generation);
    }
};

// CPU-only feasibility check for a previously established source window.
// No caller on the game path. A submitted CPU source value and the word
// seen at a draw are separate facts. No code here issues a Map or a copy.
struct Certificate {
    uint64_t source{},destination{};
    unsigned submittedQueue{},drawQueue{};
    bool cpuStable{},completeHistory{},singleSubmission{},rawViewConfirmed{},
         fullBarrierHistory{},nonPixelAtDraw{},noInterveningWrites{},noAlias{};
};
struct Decision {
    const char* status;
    std::optional<uint32_t> value;
};
template<class Window>
inline Decision inspect(const Target& t,const Event& e,const Record& r,const Certificate& c,Window read){
    auto refuse=[](const char* reason){return Decision{reason,{}};};
    if(!c.source || !c.destination || c.source!=e.src.generation || c.destination!=e.dst.generation ||
       c.destination!=t.buffer.generation || c.destination!=r.generation || c.source==c.destination ||
       t.buffer.life.expired() || e.dst.life.expired() || e.src.life.expired() ||
       e.dst.life.owner_before(t.buffer.life) || t.buffer.life.owner_before(e.dst.life) ||
       e.dst.capacity!=t.buffer.capacity)return refuse("generation");
    if(!e.src.upload || e.dst.upload || !c.cpuStable)return refuse("no-stable-cpu-window");
    if(!t.raw || !c.rawViewConfirmed || t.offset%4 || t.size%4 ||
       !fits(t.buffer.capacity,t.offset,t.size) || t.requested%4 ||
       !fits(t.size,t.requested,4))return refuse("srv-range");
    if(!c.singleSubmission || !c.completeHistory || !c.noAlias || r.replay || r.copies!=1)
        return refuse("history");
    if(!c.submittedQueue || r.copyQueue!=c.submittedQueue || r.lastQueue!=c.drawQueue ||
       r.cross || c.drawQueue!=c.submittedQueue)return refuse("cross-queue-not-proven");
    if(!c.fullBarrierHistory || !r.stateSeen || !c.nonPixelAtDraw || !(r.lastState&vs) ||
       r.mismatch || (r.lastState&(uav|so|dest)))return refuse("state");
    if(!c.noInterveningWrites || r.streamBinds || r.counterBinds || r.clears || r.uavUse ||
       r.streamUse || e.dst.writable || t.buffer.writable ||
       ((e.dst.usage|t.buffer.usage)&(so|uav)))return refuse("write-risk");
    if(e.bytes>maxSmall || !fits(e.src.capacity,e.from,e.bytes) || !fits(e.dst.capacity,e.to,e.bytes))
        return refuse("copy-range");
    const auto address=t.offset+t.requested;
    if(address<e.to || !fits(e.bytes,address-e.to,4))return refuse("word-not-covered");
    const auto start=e.from+(address-e.to);
    if(start%4)return refuse("alignment");
    auto span=read(c.source,start,4u);
    if(span.size()!=4 || !span.data() || e.src.life.expired() || e.dst.life.expired())
        return refuse("source-invalidated");
    uint32_t value;
    std::memcpy(&value,span.data(),4);
    return {"cpu-window-only",value};
}
} // namespace ac6::t25audit
