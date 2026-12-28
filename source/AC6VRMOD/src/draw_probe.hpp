#pragma once
#include "actor_timing.hpp"
#include <array>
#include <atomic>
#include <charconv>
#include <cstdio>
#include <string_view>

// Read-only OPERATION experiment. This file never supplies views, body poses,
// ownership, or actions. A recorded command list need not be submitted.
namespace ac6::drawprobe {
inline std::atomic<bool> enabled{};
inline bool requested(bool operation,bool moving,bool nativeOnly,bool mount)noexcept{
    return operation && moving && !nativeOnly && !mount;
}
struct Origin {
    unsigned generation{},submitted{},vertices{};
    uint64_t bytes{},ticket{};
    bool stock{};
};
struct Draft {
    uint64_t generation{},ticket{};
    int64_t b4{},b5{},begin{},ready{};
    Camera world{},slot8{};
    bool eligible{},sameReferences{},has8{};
};
struct Visit {
    int64_t stamp{},begin{},end{};
    bool acquired{},acquired8{};
    struct Copy { int64_t ready{};Camera world{},slot8{}; } copy{};
};

// One permanent slot per observation interval, never recycled. The first
// producer owns its storage forever. Later attempts only increment claims.
// A release publishes complete immutable data. The consumer neither spins
// nor reads storage while a producer is still copying it.
static_assert(std::atomic<unsigned>::is_always_lock_free &&
              std::atomic<bool>::is_always_lock_free &&
              std::atomic<uint64_t>::is_always_lock_free);
template<class T> class First {
    static constexpr unsigned closed=1u<<31;
    std::atomic<unsigned> claims{};
    std::atomic<bool> ready{};
    T value{};
public:
    bool claim()noexcept{return claims.fetch_add(1,std::memory_order_relaxed)==0;}
    void commit(const T& v)noexcept{
        value=v;
        ready.store(true,std::memory_order_release);
    }
    bool fetch(T& v)const noexcept{
        if(!ready.load(std::memory_order_acquire))return false;
        v=value;
        return true;
    }
    unsigned seal()noexcept{
        auto before=claims.fetch_or(closed,std::memory_order_relaxed);
        return before&closed?0:before;
    }
};
struct Report {
    uint64_t frame{};
    unsigned draws{},visits{};
    Draft draft{};
    Visit visit{};
    bool submitted{},equal{},equal8{};
    bool verified()const noexcept{
        return draws==1 && visits==1 && draft.eligible && visit.acquired &&
               submitted && equal && visit.copy.ready==draft.ready;
    }
    bool verified8()const noexcept{
        // A matching copy does not resolve an unknown B5 selector.
        return verified() && draft.sameReferences && visit.acquired8 && equal8;
    }
};
inline bool same(const Camera& a,const Camera& b)noexcept{
    auto eq=[](Vec x,Vec y){return x.x==y.x && x.y==y.y && x.z==y.z;};
    return eq(a.right,b.right)&&eq(a.up,b.up)&&eq(a.forward,b.forward)&&eq(a.position,b.position);
}
struct Slot {
    First<Draft> draw;
    First<Visit> camera;
    // p.hypothesis is the already sampled 4,8,11,13 batch. b5End is the
    // completion of that batch, never an inferred exact slot or animation time.
    template<class Proof> static const Camera* joint8(const Proof* r)noexcept{
        if(!r || r->tested!=26 || r->pose.matches!=15)return nullptr;
        const auto& s=r->pose.slots[1];
        return s.index==8 && s.state && std::string_view(s.state)=="rigid" &&
               s.pose.usable()?&s.pose:nullptr;
    }
    template<class Pass> bool publish(uint64_t frame,const Origin& key,const Pass& p)noexcept{
        if(!draw.claim())return false;
        Draft d{};
        d.begin=actortiming::now();
        d.b4=p.timing.b4End;d.b5=p.timing.b5End;
        d.generation=key.generation;d.ticket=key.ticket;
        const auto* r=p.hypothesis.get();
        d.eligible=frame && p.frame==frame && key.stock && key.generation && key.ticket &&
            key.ticket==p.ticket && key.vertices==30945 && key.bytes==1753344 &&
            key.submitted && key.submitted<frame && p.model==8070 && p.gbuffer &&
            0<d.b4 && d.b4<=p.timing.b5Begin && p.timing.b5Begin<=d.b5 && d.b5<=d.begin &&
            p.world && p.world->usable() && r && r->tested==26 && r->state &&
            (std::string_view(r->state)=="same-references" ||
             std::string_view(r->state)=="other-unresolved") && r->pose.matches==15 &&
            r->pose.ticket==p.ticket && r->pose.world && same(*p.world,*r->pose.world);
        if(d.eligible){
            d.world=*p.world;
            d.sameReferences=std::string_view(r->state)=="same-references";
            if(auto joint=joint8(r)){d.slot8=*joint;d.has8=true;}
        }
        d.ready=actortiming::now();
        d.eligible=d.eligible && d.begin<=d.ready;
        d.has8=d.has8 && d.eligible;
        draw.commit(d);
        return true;
    }
    void observe(int64_t stamp)noexcept{
        if(!camera.claim())return;
        Visit v{};
        v.begin=actortiming::now();v.stamp=stamp;
        Draft first{};
        v.acquired=draw.fetch(first) && first.eligible && first.ready<stamp && stamp<=v.begin;
        if(v.acquired)v.copy={first.ready,first.world,first.slot8};
        v.end=actortiming::now();
        v.acquired=v.acquired && v.begin<=v.end;
        v.acquired8=v.acquired && first.has8;
        camera.commit(v);
    }
    template<class Entry> Report finish(uint64_t frame,const Entry& e,bool stock)noexcept{
        Report r{};
        r.frame=frame;r.draws=draw.seal();r.visits=camera.seal();
        if(!r.visits || !camera.fetch(r.visit) || !draw.fetch(r.draft))return r;
        auto& d=r.draft;
        r.submitted=e.recordedDraft && e.gbuffer==1 && e.submission.serial &&
            e.generation==d.generation && e.ticket==d.ticket &&
            e.timing.b4End==d.b4 && e.timing.b5End==d.b5 && d.ready<=e.submission.qpc;
        r.equal=r.submitted && stock && d.eligible && !e.stale && !e.ambiguous &&
            e.world && e.main==4 && e.other==4 && e.valid==4 &&
            e.checked() && e.checked()->pose.matches==15 && same(d.world,*e.world);
        if(r.equal && d.has8 && r.visit.acquired8){
            auto proof=e.checked();
            auto joint=joint8(proof);
            r.equal8=joint && proof->state &&
                std::string_view(proof->state)==(d.sameReferences?"same-references":"other-unresolved") &&
                same(*joint,d.slot8) && same(*joint,r.visit.copy.slot8);
        }
        return r;
    }
};
template<size_t N> class Recorder {
    std::atomic<uint64_t> first{};
    std::array<Slot,N> slots{};
public:
    void begin(uint64_t frame)noexcept{
        if(frame && !first.load(std::memory_order_relaxed)){
            uint64_t expected=0;
            first.compare_exchange_strong(expected,frame,std::memory_order_relaxed);
        }
    }
    Slot* get(uint64_t frame)noexcept{
        auto base=first.load(std::memory_order_relaxed);
        return base && frame>=base && frame-base<N?&slots[size_t(frame-base)]:nullptr;
    }
};
// One process, one trial. 2048 slots outlast the 9 second trial up to 227 Hz.
// No allocator, additional map, resource lifetime extension, fence or file I/O
// is used by the camera, draw or command submission callbacks.
inline Recorder<2048> records;
static_assert(sizeof(records)<=(640u<<10));

inline void save(const std::wstring& folder,const Report& r)noexcept{
    static std::ofstream out;
    static bool failed{};
    static unsigned rows{},pending{};
    if(failed)return;
    try{
        if(!r.visits){
            if(pending){out.flush();pending=0;}
            return;
        }
        if(!rows++){
            out.open(std::filesystem::path(folder)/L"draw-offer.tsv",std::ios::binary);
            out<<"coreFrame\tdraws\tvisits\tgeneration\tticket\tb4End\tb5End\tbegin\tready"
                 "\teligible\tsameReferences\twrite\tvisitBegin\tvisitEnd\tacquired\tsubmitted\tequal"
                 "\tverified\tpx\tpy\tpz\trx\try\trz\tux\tuy\tuz\tfx\tfy\tfz"
                 "\thas8\tacquired8\tequal8\tverified8\ts8px\ts8py\ts8pz\ts8rx\ts8ry\ts8rz"
                 "\ts8ux\ts8uy\ts8uz\ts8fx\ts8fy\ts8fz\n";
        }
        const auto& d=r.draft;const auto& v=r.visit;
        // 22 integers and 24 float32 values, each including its separator.
        char data[1024];char* at=data;
        auto add=[&](auto x){
            if(at!=data)*at++='\t';
            at=std::to_chars(at,data+sizeof(data),x).ptr;
        };
        add(r.frame);add(r.draws);add(r.visits);add(d.generation);add(d.ticket);
        add(d.b4);add(d.b5);add(d.begin);add(d.ready);add(unsigned(d.eligible));
        add(unsigned(d.sameReferences));add(v.stamp);add(v.begin);add(v.end);
        add(unsigned(v.acquired));add(unsigned(r.submitted));add(unsigned(r.equal));
        add(unsigned(r.verified()));
        if(v.acquired)for(auto a:{v.copy.world.position,v.copy.world.right,v.copy.world.up,v.copy.world.forward}){
            add(a.x);add(a.y);add(a.z);
        }
        else for(unsigned i=0;i<12;++i)*at++='\t';
        add(unsigned(d.has8));add(unsigned(v.acquired8));add(unsigned(r.equal8));add(unsigned(r.verified8()));
        if(v.acquired8)for(auto a:{v.copy.slot8.position,v.copy.slot8.right,v.copy.slot8.up,v.copy.slot8.forward}){
            add(a.x);add(a.y);add(a.z);
        }
        else for(unsigned i=0;i<12;++i)*at++='\t';
        *at++='\n';
        out.write(data,at-data);
        if(++pending==8){out.flush();pending=0;}
        failed=!out;
    }catch(...){failed=true;}
}
} // namespace ac6::drawprobe
