#pragma once
#include <windows.h>
#include <array>
#include <cstdint>
#include <cstdio>
#include <string>

namespace ac6::actest::cost {
// Single Present thread, moving AC TEST only. Raw QPC boundaries, not GPU
// durations. Unvisited stages stay zero. No file operations while sampling.
enum Point { Entry, DeltaPoll, DeltaService, Clock, PreviewBegin, Preview,
             Camera, Steam, Seat, Devices, Pulse, DisplayBegin, Display, Hud, Count };
struct Row {
    unsigned frame{},elapsed{},published{},queued{};
    std::array<int64_t,Count> ticks{};
};
struct Recorder {
    std::array<Row,1536> rows{};
    unsigned used{};
    Row* active{};
    bool closed{};
    void begin(int64_t qpc,uint64_t elapsed) noexcept {
        active=nullptr;
        if(closed || qpc<=0 || elapsed>10000 || used>=rows.size())return;
        active=&rows[used++];
        active->ticks[Entry]=qpc;
    }
    void mark(Point p) noexcept {
        if(!active)return;
        LARGE_INTEGER now{};
        if(QueryPerformanceCounter(&now))active->ticks[p]=now.QuadPart;
    }
    void bind(unsigned frame,uint64_t elapsed) noexcept {
        if(active){
            active->frame=frame;active->elapsed=unsigned(elapsed);
            mark(Clock);
        }
    }
    bool finish(const std::wstring& dir) noexcept {
        if(closed || !used || dir.empty())return true;
        closed=true;active=nullptr;
        LARGE_INTEGER hz{};
        if(!QueryPerformanceFrequency(&hz) || hz.QuadPart<=0)return false;
        try{
            auto path=dir+L"present-cost.tsv";
            auto tmp=dir+L"present-cost.partial";
            FILE* f=nullptr;
            if(_wfopen_s(&f,tmp.c_str(),L"wbx") || !f)return false;
            bool ok=std::fputs("coreFrame\tms\tpublished\tqueued\thz\tentryQpc\tdeltaPollQpc\tdeltaServiceQpc"
                "\tclockQpc\tpreviewBeginQpc\tpreviewQpc\tcameraQpc\tsteamQpc\tseatQpc\tdevicesQpc"
                "\tpulseQpc\tdisplayBeginQpc\tdisplayQpc\thudQpc\n",f)>=0;
            static_assert(Count==14);
            for(unsigned i=0;ok && i<used;++i){
                const auto& r=rows[i];
                if(!r.frame)continue;
                ok=std::fprintf(f,"%u\t%u\t%u\t%u\t%lld",r.frame,r.elapsed,r.published,r.queued,hz.QuadPart)>0;
                for(auto q:r.ticks)ok=ok && std::fprintf(f,"\t%lld",static_cast<long long>(q))>0;
                ok=ok && std::fputc('\n',f)>=0;
            }
            ok=std::fclose(f)==0 && ok;
            return ok && MoveFileW(tmp.c_str(),path.c_str());
        }catch(...){return false;}
    }
};
inline Recorder trace;
} // namespace ac6::actest::cost
