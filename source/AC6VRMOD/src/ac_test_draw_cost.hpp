#pragma once
#include <array>
#include <chrono>
#include <cstdio>
#include <string>
#include <windows.h>

namespace ac6::actest::drawcost {
using Clock=std::chrono::steady_clock;
using Stamp=Clock::time_point;
using Ns=unsigned long long;
inline Ns elapsed(Stamp start,Stamp end) noexcept {
    return static_cast<Ns>(std::chrono::duration_cast<std::chrono::nanoseconds>(end-start).count());
}
struct Row {
    unsigned frame{},sample{},calls{},failures{},deferred{};
    Ns requested{},open{},write{},close{},total{};
};
// The Present writer is serialized. Keep nested save() timestamps local
// to that thread without adding a lock to rendering or any input path.
inline thread_local Row* active{};
struct Recorder {
    std::array<Row,64> rows{};
    unsigned used{},dropped{};
    bool closed{};
    Row* begin(unsigned frame,unsigned sample) noexcept {
        if(closed || !frame || !sample)return nullptr;
        if(used==rows.size()){++dropped;return nullptr;}
        auto* r=&rows[used++];
        r->frame=frame;r->sample=sample;
        return r;
    }
    bool finish(const std::wstring& folder) noexcept {
        if(!used || closed)return true;
        if(active || folder.empty())return false;
        closed=true;
        try {
            const auto tmp=folder+L"draw-cost.partial",path=folder+L"draw-cost.tsv";
            FILE* f=nullptr;
            if(_wfopen_s(&f,tmp.c_str(),L"wbx") || !f)return false;
            bool ok=std::fputs("coreFrame\tsample\tcalls\tfailures\tdeferred\trequestedBytes\topenNs\twriteNs\tcloseNs\tstartToReturnNs\tdropped\n",f)>=0;
            for(unsigned i=0;i<used && ok;++i){
                const auto& r=rows[i];
                ok=std::fprintf(f,"%u\t%u\t%u\t%u\t%u\t%llu\t%llu\t%llu\t%llu\t%llu\t%u\n",
                    r.frame,r.sample,r.calls,r.failures,r.deferred,r.requested,
                    r.open,r.write,r.close,r.total,dropped)>0;
            }
            return std::fclose(f)==0 && ok && MoveFileW(tmp.c_str(),path.c_str());
        }catch(...){return false;}
    }
};
inline Recorder trace;
struct Scope {
    Row* row;
    Stamp start;
    explicit Scope(Row* r,Stamp begin) noexcept:row(r),start(begin){if(row)active=row;}
    Scope(const Scope&)=delete;
    Scope& operator=(const Scope&)=delete;
    ~Scope(){if(row){row->total=elapsed(start,Clock::now());active=nullptr;}}
};
// No timestamps outside the instrumented survey. The sums measure wall
// time inside the CRT calls, including scheduler delays and buffer flushes.
template<class Open,class Write,class Close>
inline bool save(size_t bytes,Open open,Write write,Close close){
    auto* r=active;
    Stamp t{};
    if(r){++r->calls;r->requested+=bytes;t=Clock::now();}
    auto file=open();
    if(r){auto now=Clock::now();r->open+=elapsed(t,now);t=now;}
    if(!file){if(r)++r->failures;return false;}
    const bool written=write(file);
    if(r){auto now=Clock::now();r->write+=elapsed(t,now);t=now;}
    const bool ok=close(file) && written;
    if(r){r->close+=elapsed(t,Clock::now());r->failures+=!ok;}
    return ok;
}
}
