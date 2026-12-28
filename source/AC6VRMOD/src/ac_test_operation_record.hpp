#pragma once
#include "ac_test_manual_display.hpp"
#include "manual_camera.hpp"
#include "manual_trace.hpp"
#include "ac_test_present_cost.hpp"

namespace ac6::actest {
// The OPERATION route already consumed the reviewed inspect ticket. Start a
// combat-only window at that Present, with no second request or input hooks.
struct OperationRecord {
    static constexpr uint64_t duration=30000;
    static constexpr unsigned limit=unsigned((duration-1)/ManualDisplay::followInterval);
    static_assert(limit<=ManualDisplay::followLimit);
    uint64_t start{};
    unsigned origin{};
    manualcamera::Recorder camera;
    menu::steam::Api api;
    menu::steam::Recorder steam;
    bool closed{};

    bool running(uint64_t now) const {
        return start && !closed && now>=start && now-start<duration;
    }
    void close(){
        if(!start || closed) return;
        closed=true;
        steam.stop(menu::Trace::reportSteam);
        if(!camera.flush()) LOGW("AC TEST OPERATION camera flush failed");
        LOGI("AC TEST OPERATION recording stopped, camera=%d steam=%u",int(!camera.failed),steam.rows);
    }

    bool begin(const std::wstring& dir,ManualDisplay& images,unsigned frame,uint64_t now){
        if(!frame || !now || start || !dedicated(dir) || regular(dir+L"inspect.stop")) return false;
        start=now;
        origin=frame;
        camera.endMs=duration;
        images.until=start+duration;
        images.next=start+ManualDisplay::followInterval;
        std::ofstream base((dir+L"menu-origin.tsv").c_str(),std::ios::binary);
        base<<"coreFrame\tclockMs\n"<<origin<<'\t'<<start<<'\n';
        base.close();
        std::ofstream window((dir+L"manual-window.tsv").c_str(),std::ios::binary);
        window<<"frame\tstartMs\tendMs\tstartClockMs\tendClockMs\tfirstImage\tlimit\n"
              <<"0\t0\t"<<duration<<'\t'<<start<<'\t'<<images.until<<"\t1\t"<<limit<<'\n';
        window.close();
        if(!base || !window) LOGW("AC TEST OPERATION timeline unavailable");
        LOGI("AC TEST OPERATION combat window frame=%u ms=%llu duration=%llu",frame,start,duration);
        return true;
    }

    template<class Focus,class Poll>
    bool tick(const std::wstring& dir,ManualDisplay& images,const ervr::Dx12Frame& f,
              const Observed& obs,unsigned frame,int64_t qpc,uint64_t now,bool separating,
              Focus focused,Poll poll){
        if(closed || regular(dir+L"inspect.stop") || !focused()) return false;
        if(!start && !begin(dir,images,frame,now)) return false;
        if(now<start || frame<origin) return false;
        bool accepted=true;
        const auto previous=images.index;
        cost::trace.mark(cost::PreviewBegin);
        images.tick(dir,true,f,frame,qpc,now,start,accepted,separating);
        cost::trace.mark(cost::Preview);
        if(auto* r=cost::trace.active){
            const auto& recent=images.history[images.index%images.history.size()];
            if(recent.time==now && recent.index==images.index)r->published=images.index;
            if(previous!=images.index && images.busy)r->queued=images.index;
        }
        // Publish a final outstanding asynchronous PPM, without extending sampling.
        if(!running(now)) return images.busy && !images.stopped && now-start<duration+6500;
        if(!camera.failed && !camera.record(dir,frame-origin,now-start,obs,qpc,frame))
            LOGW("AC TEST OPERATION camera log unavailable");
        cost::trace.mark(cost::Camera);
        const menu::steam::Frame sample{frame,origin,now-start,0,qpc,true};
        steam.tick(dir,sample,poll,[&]{return focused() && running(GetTickCount64());},
                   menu::Trace::reportSteam);
        cost::trace.mark(cost::Steam);
        return true;
    }
};
} // namespace ac6::actest
