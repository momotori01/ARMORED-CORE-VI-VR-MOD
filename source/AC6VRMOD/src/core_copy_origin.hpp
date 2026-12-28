#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <vector>
#include <atomic>
#include "log.h"

// AC TEST only. Track submitted CPU -> GPU transfers as evidence, never as a
// replacement selector. No device calls, retained mappings or GPU readback.
namespace ac6::coreorigin {
constexpr uint64_t maxSmall=4096;
struct Endpoint {
    uint64_t generation{},capacity{};
    std::weak_ptr<int> life;
    bool upload{},writable{};
    unsigned usage{};
};
struct Target {
    Endpoint buffer;
    uint64_t offset{},size{};
    unsigned requested=UINT32_MAX;
    bool raw{};
};
inline bool fits(uint64_t capacity,uint64_t offset,uint64_t bytes){
    return bytes && offset<=capacity && bytes<=capacity-offset;
}
struct Event {
    Endpoint src,dst;
    uint64_t from{},to{},bytes{};
    unsigned before{};
};
inline std::atomic<unsigned> allocated{};
struct Tape {
    Tape()=default;
    Tape(const Tape&)=delete;
    Tape& operator=(const Tape&)=delete;
    std::vector<Event> events;
    bool lost{},submitted{};
    ~Tape(){allocated-=unsigned(events.capacity());}
    void reset(){events.clear();lost=submitted=false;}
    void push(Event e) noexcept {
        if(lost) return;
        if(events.size()==events.capacity()){
            const auto used=unsigned(events.capacity());
            const unsigned extra=used?used:4;
            if(used>=128){lost=true;return;}
            if(allocated.fetch_add(extra)+extra>8192){allocated-=extra;lost=true;return;}
            try{events.reserve(used+extra);}catch(...){allocated-=extra;lost=true;return;}
        }
        events.emplace_back(std::move(e));
    }
};
enum Conflict : unsigned {
    SubmittedAgain=1, UnknownQueue=2, Writable=4, UnknownSource=8,
    SourceRange=16, TargetRange=32, MultipleWrites=64
};
struct Result {
    const char* status="no-source";
    uint64_t bytes{},to{},from{};
    unsigned queue{};
    bool upload{},sameQueue{},covered{},prior{},srcAlive{};
    unsigned causes{};
    bool liveAtSubmit{};
};
struct Journal {
    struct Write {
        uint64_t generation{},from{},to{},bytes{};
        unsigned queue{};
        std::weak_ptr<int> source;
        bool upload{},alive{};
        unsigned causes{};
    };
    std::array<Write,4096> slots{};
    unsigned losses{};
    // A missing notification means ordering cannot be proved. Stay closed
    // for this diagnostic run, without affecting normal geometry capture.
    void lost(){++losses;}
    void apply(const Event& e,unsigned queue,bool repeated){
        auto submitted=e.dst.life.lock();
        if(!e.dst.generation || !submitted) return;
        auto& entry=slots[e.dst.generation%slots.size()];
        unsigned causes=0;
        if(repeated)causes|=SubmittedAgain;
        if(!queue)causes|=UnknownQueue;
        if(e.dst.writable)causes|=Writable;
        if(!e.src.generation)causes|=UnknownSource;
        if(!fits(e.src.capacity,e.from,e.bytes))causes|=SourceRange;
        if(!fits(e.dst.capacity,e.to,e.bytes))causes|=TargetRange;
        // Do not choose among multiple writes or aliasing resources.
        if(*submitted!=0)causes|=MultipleWrites;
        *submitted=1; // Protected by the queue submission mutex. Survives hash eviction.
        entry={e.dst.generation,e.from,e.to,e.bytes,queue,e.src.life,e.src.upload,
               !e.src.life.expired(),causes};
    }
    Result assess(const Target& target,unsigned queue) const {
        Result r;
        // One call per observed scalar submission in AC TEST. Bound this
        // separately from the existing origin line, with no per-draw I/O.
        static std::atomic<unsigned> records{};
        const auto ordinal=++records;
        auto stop=[&](const char* tag){r.status=tag;return r;};
        const auto& b=target.buffer;
        if(!b.generation) return stop("no-link");
        if(b.life.expired()) return stop("expired-target");
        if(losses) return stop("copy-history-incomplete");
        auto& e=slots[b.generation%slots.size()];
        if(e.generation!=b.generation) return stop("no-prior-copy");
        r.bytes=e.bytes;r.to=e.to;r.from=e.from;r.queue=e.queue;
        r.upload=e.upload;r.sameQueue=queue && queue==e.queue;
        r.srcAlive=e.alive && !e.source.expired();r.prior=true;
        r.causes=e.causes;
        if(b.writable)r.causes|=Writable;
        r.liveAtSubmit=e.alive;
        if(ordinal<=24 || (ordinal<=600 && ordinal%32==0))
            LOGI("core t25 cause ordinal=%u causes=0x%x srcAtSubmit=%u srcLive=%u upload=%u sameQueue=%u capacity=%llu bytes=%llu",
                 ordinal,r.causes,unsigned(r.liveAtSubmit),unsigned(r.srcAlive),unsigned(r.upload),
                 unsigned(r.sameQueue),b.capacity,e.bytes);
        if(r.causes) return stop("ambiguous-write");
        if(!e.upload) return stop("not-cpu-upload");
        if(e.bytes>maxSmall) return stop("large-copy");
        auto size=target.size;
        if(size==UINT64_MAX && target.offset<=b.capacity) size=b.capacity-target.offset;
        if(!target.raw || target.offset%4 || size%4 || !fits(b.capacity,target.offset,size))
            return stop("invalid-srv-range");
        if(target.requested%4 || !fits(size,target.requested,4)) return stop("no-word");
        auto absolute=target.offset+target.requested;
        if(absolute<e.to || !fits(e.bytes,absolute-e.to,4)) return stop("not-covered");
        r.from=e.from+(absolute-e.to);r.covered=true;
        if(r.from%4) return stop("unaligned-upload");
        if(!r.sameQueue) return stop("cross-queue");
        if(!r.srcAlive) return stop("expired-source");
        return stop("upload-candidate");
    }
};
} // namespace ac6::coreorigin
