#pragma once
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include "seat_view_evidence.hpp"
#include "actor_scene_pair.hpp"
#include "seat_hud_turn.hpp"

// AC TEST CPU observations. A descriptor table can bind b4 and b5 together.
// Neither this event nor our later reads date a simulation/bone update.
// Submission is the execute_command_list callback, not GPU execution.
namespace ac6::actortiming {
inline std::atomic<uint64_t> armedFrame{};
inline int64_t now() noexcept {
    LARGE_INTEGER q{};
    return QueryPerformanceCounter(&q)?q.QuadPart:0;
}
inline int64_t frequency() noexcept {
    static const int64_t hz=[]{
        LARGE_INTEGER q{};
        return QueryPerformanceFrequency(&q)?q.QuadPart:0;
    }();
    return hz;
}
struct Bind {
    uint64_t frame{};
    int64_t qpc{};
};
inline Bind binding() noexcept {
    auto frame=armedFrame.load(std::memory_order_relaxed);
    return {frame,frame?now():0};
}
// Resolve through the actual VS layout, not a guessed root number. Reject
// duplicates even if they refer to the same descriptor table.
template<class Snapshot,class Binds>
inline int64_t bound(const Snapshot& s,const Binds& binds,uint64_t frame,int reg) noexcept {
    if(!frame || s.incomplete) return 0;
    int64_t result{};
    for(unsigned i=0;i<s.slots.size();++i){
        const auto& slot=s.slots[i];
        if(!(s.active&(1ull<<i)) || slot.reg!=reg || slot.space) continue;
        if(result || slot.root>=binds.size()) return 0;
        // Layout enumeration may include unbound tables after reset.
        if(slot.table && !(s.bound&(1ull<<slot.root))) return 0;
        const auto& b=binds[slot.root];
        if(b.frame!=frame || b.qpc<=0) return 0;
        result=b.qpc;
    }
    return result;
}
struct Reads {
    int64_t b4Bind{},b4Begin{},b4End{},b5Bind{},b5Begin{},b5End{};
    viewproof::Draw scene{};
};
struct Submission {
    int64_t qpc{};
    uint64_t serial{};
};
struct Row {
    unsigned sample{};
    uint64_t frame{};
    unsigned model{};
    const char* lod{};
    uint64_t generation{},ticket{};
    bool paired{};
    Reads reads;
    Submission submit;
    bool candidate{};
    bool valid() const noexcept {
        const auto& r=reads;
        return sample && frame && model && lod && generation && ticket && candidate &&
               frequency()>0 && submit.serial && r.b4Bind>0 && r.b5Bind>0 &&
               r.b4Bind<=r.b4Begin && r.b5Bind<=r.b4Begin && r.b4Begin<=r.b4End &&
               r.b4End<=r.b5Begin && r.b5Begin<=r.b5End && r.b5End<=submit.qpc;
    }
};
// One row per accepted G-buffer draw, regardless of the number of b5 slots.
// A valid timing does not certify ownership, visibility or bone identity.
inline bool save(const std::wstring& folder,const Row* rows,size_t count) noexcept {
    static std::ofstream writer;
    static size_t bytes{};
    static bool failed{};
    if(failed || !count) return true;
    try{
        std::string out;
        if(!bytes){
            writer.open(std::filesystem::path(folder)/L"core-actor-timing.tsv",std::ios::binary);
            out="sample\tcoreFrame\tmodel\tlod\tgeneration\tticket\tpaired\tqpcFrequency"
                "\tb4BindQpc\tb4BeginQpc\tb4EndQpc\tb5BindQpc\tb5BeginQpc\tb5EndQpc"
                "\tsubmitQpc\tsubmission\tb5Candidate\tvalid\n";
        }
        auto field=[&](auto v){out+='\t';out+=std::to_string(v);};
        for(size_t i=0;i<count;++i){
            const auto& e=rows[i];
            const auto& r=e.reads;
            out+=std::to_string(e.sample);field(e.frame);field(e.model);out+='\t';out+=e.lod;
            field(e.generation);field(e.ticket);field(e.paired);field(frequency());
            field(r.b4Bind);field(r.b4Begin);field(r.b4End);
            field(r.b5Bind);field(r.b5Begin);field(r.b5End);
            field(e.submit.qpc);field(e.submit.serial);field(e.candidate);field(e.valid());out+='\n';
        }
        if(bytes+out.size()<=(16u<<20) && writer.write(out.data(),out.size()).flush()){
            bytes+=out.size();
            if(viewproof::enabled.load(std::memory_order_relaxed))viewproof::accept(rows,count);
            if(actest::turn::enabled.load(std::memory_order_relaxed))
                actest::turn::latest=actest::turn::proof(rows,count);
            actorscene::save(folder,rows,count);
            return true;
        }
    }catch(...){}
    failed=true;
    return false;
}
} // namespace ac6::actortiming
