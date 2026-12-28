#pragma once
#include <memory>
#include <new>
#include "hud_delta_bridge.hpp"
#include "hud_draw_probe.hpp"
#include "ac_test_display.hpp"
#include "ac_test_present_cost.hpp"

namespace ac6::passes::hudtrace {
void whiteBridge(api::command_list* cl,uint64_t black,uint64_t white,uint64_t original,unsigned n,
                 int kind,unsigned count,unsigned instances,unsigned first,int base,unsigned start,bool beforeWhite){
    onWhite(cl,black,white,original,n,kind,count,instances,first,base,start,beforeWhite);
}
namespace contribution {
// Group diagnostic only. No extra draw, descriptor binding, copy or queue work.
// The final readback is retained only AFTER its ordinary fence completed.
namespace lockLayer {
inline huddelta::reticle::Draft draft;
inline Microsoft::WRL::ComPtr<ID3D12Resource> finalBuffer;
inline huddelta::reticle::Final stamp;
inline std::atomic<huddelta::reticle::Sink> sink{};
inline void retain(const actest::DisplayProbe& d) noexcept {
    if(deltaMode!=huddelta::Mode::group || finalBuffer || !deltaSaved ||
       d.phase!=actest::DisplayProbe::Phase::copy || !d.row || d.dir!=matchedDir ||
       !d.gpu.fence || d.gpu.fence->GetCompletedValue()!=1 || !d.gpu.buffer ||
       d.header.coreFrame!=matchedCore || d.header.present!=61 ||
       d.header.width!=1920 || d.header.height!=1080 ||
       d.header.format!=DXGI_FORMAT_R8G8B8A8_UNORM || d.gpu.pitch!=7680 ||
       d.gpu.plane!=8294400 || !delta.matchesSource(d.gpu.src[0].Get()))return;
    auto desc=d.gpu.buffer->GetDesc();
    if(desc.Dimension!=D3D12_RESOURCE_DIMENSION_BUFFER || desc.Width!=2*d.gpu.plane)return;
    stamp={matchedCore,d.header.width,d.header.height,d.gpu.pitch,d.header.qpc,size_t(d.gpu.plane),{}};
    finalBuffer=d.gpu.buffer;
}
inline void discard() noexcept {
    draft.cancel();stamp={};finalBuffer.Reset();
}
inline void observe(const huddelta::reticle::View& v) noexcept {
    LOGI("AC TEST reticle layer core=%u qpc=%lld width=%u height=%u first=%u second=%u additive=%u removed=0",
        v.frame,static_cast<long long>(v.qpc),v.width,v.height,v.first,v.second,v.additive);
    if(auto callback=sink.load())callback(v);
}
inline void publish(const huddelta::Report& report) noexcept {
    using huddelta::reticle::Status;
    auto status=Status::unavailable;
    if(finalBuffer && stamp.frame==report.frame && report.mode==huddelta::Mode::group){
        void* p=nullptr;
        D3D12_RANGE read{0,2*stamp.plane},none{};
        if(SUCCEEDED(finalBuffer->Map(0,&read,&p)) && p){
            auto final=stamp;
            final.bytes={static_cast<const unsigned char*>(p),2*stamp.plane};
            status=draft.finish(final,report.first.changed,report.second.changed,observe);
            finalBuffer->Unmap(0,&none);
        }
    }
    const auto e=draft.evidence();
    LOGI("AC TEST layer evidence core=%u final=%u sink=%u compared=%u blackMismatch=%u whiteMismatch=%u whiteVsOver=%u",
        report.frame,unsigned(finalBuffer.Get()!=nullptr),unsigned(sink.load()!=nullptr),e.compared,
        e.blackMismatch,e.whiteMismatch,e.whiteVsOver);
    if(status!=Status::ready)
        LOGW("AC TEST reticle layer rejected core=%u reason=%s",report.frame,huddelta::reticle::name(status));
}
} // namespace lockLayer
inline bool started{},presented{},finished{};
inline huddelta::GlyphChanges glyphs,precedingChanges,whiteA,whiteB;
inline int64_t glyphQpc{};
inline std::unique_ptr<huddelta::GaugeStages> stageSink;
inline std::unique_ptr<huddelta::CompassTrace> compass;
inline bool archiveCompass(const std::wstring& dir,const huddelta::Report& r) noexcept {
    if(!distanceTailEnabled || !whiteProbe || !compass || !compass->complete(r) ||
       !r.frame || r.frame!=matchedCore || !r.list || r.epoch!=61 || glyphQpc<=0 ||
       r.width!=1920 || r.height!=1080 || dir.empty() || dir!=matchedDir)return false;
    try{
        const auto stop=dir+L"inspect.stop",path=dir+L"distance-112.ac6probe",part=path+L".partial";
        if(actest::regular(stop))return false;
        const auto file=CreateFileW(part.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file==INVALID_HANDLE_VALUE)return false;
        static_assert(sizeof(huddelta::CompassTrace::Cell)==20);
        const uint32_t header[]{r.frame,r.epoch,r.list,r.width,r.height,112u,compass->size,
            uint32_t(glyphQpc),uint32_t(glyphQpc>>32),
            uint32_t(r.black112.mask),uint32_t(r.black112.mask>>32),
            uint32_t(r.white112.mask),uint32_t(r.white112.mask>>32)};
        DWORD bytes{},size=DWORD(compass->size*sizeof(compass->cells[0]));
        const bool ok=WriteFile(file,"AC6DIR01",8,&bytes,nullptr) && bytes==8 &&
            WriteFile(file,header,sizeof(header),&bytes,nullptr) && bytes==sizeof(header) &&
            WriteFile(file,compass->cells.data(),size,&bytes,nullptr) && bytes==size;
        if(CloseHandle(file) && ok && !actest::regular(stop) && MoveFileW(part.c_str(),path.c_str()))return true;
        DeleteFileW(part.c_str());
    }catch(...){}
    return false;
}
inline bool archiveStages(const std::wstring& dir,const huddelta::Report& r) noexcept {
    if(!gaugeStagesEnabled || !stageSink || !stageSink->complete() ||
       !whiteProbe || r.mode!=huddelta::Mode::gaugeBands || !r.frame || !r.list ||
       r.epoch!=61 || glyphQpc<=0 || r.width!=1920 || r.height!=1080 || dir.empty() || dir!=matchedDir)return false;
    try{
        if(actest::regular(dir+L"inspect.stop"))return false;
        const auto path=dir+(stageSink->joint?L"gauge-joint.ac6probe":L"gauge-stages.ac6probe");
        const auto file=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file==INVALID_HANDLE_VALUE)return false;
        static_assert(sizeof(huddelta::GaugeStages::Event)==24);
        const uint32_t header[]={r.frame,r.epoch,r.list,r.width,r.height,stageSink->size,
                                 uint32_t(glyphQpc),uint32_t(glyphQpc>>32)};
        DWORD bytes{},size=DWORD(stageSink->size*sizeof(stageSink->events[0]));
        bool ok=WriteFile(file,stageSink->joint?"AC6GAJ01":"AC6GAS01",8,&bytes,nullptr) && bytes==8 &&
                WriteFile(file,header,sizeof(header),&bytes,nullptr) && bytes==sizeof(header) &&
                WriteFile(file,stageSink->events.data(),size,&bytes,nullptr) && bytes==size;
        return CloseHandle(file) && ok && !actest::regular(dir+L"inspect.stop");
    }catch(...){return false;}
}
inline bool gaugeTraceRequested{};
inline huddelta::GaugePixels gaugeTrace;
inline bool archiveGaugeTrace(const std::wstring& dir,const huddelta::Report& r) noexcept {
    const auto& trace=gaugeTrace;
    if(!gaugeTraceRequested || !whiteProbe || r.mode!=huddelta::Mode::gaugeText ||
       !r.frame || !r.list || r.epoch!=61 || glyphQpc<=0 || r.width!=1920 || r.height!=1080 ||
       dir.empty() || dir!=matchedDir || trace.overflow || !trace.size ||
       trace.counts[0]!=r.first.changed || trace.counts[1]!=r.whiteFirst.changed ||
       trace.counts[2]!=r.second.changed || trace.counts[3]!=r.whiteSecond.changed)return false;
    try{
        if(actest::regular(dir+L"inspect.stop"))return false;
        const auto path=dir+L"gauge-text.ac6probe";
        const auto file=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file==INVALID_HANDLE_VALUE)return false;
        static_assert(sizeof(huddelta::GaugePixels::Pixel)==28);
        const uint32_t header[]={r.frame,r.epoch,r.list,r.width,r.height,trace.size,
                                 uint32_t(glyphQpc),uint32_t(glyphQpc>>32)};
        DWORD bytes{},size=DWORD(trace.size*sizeof(trace.cells[0]));
        bool ok=WriteFile(file,"AC6GAU01",8,&bytes,nullptr) && bytes==8 &&
                WriteFile(file,header,sizeof(header),&bytes,nullptr) && bytes==sizeof(header) &&
                WriteFile(file,trace.cells.data(),size,&bytes,nullptr) && bytes==size;
        return CloseHandle(file) && ok && !actest::regular(dir+L"inspect.stop");
    }catch(...){return false;}
}
inline bool archiveGlyphs(const std::wstring& dir,const huddelta::Report& r,bool preceding=false,bool white=false) noexcept {
    const auto& changes=white?(preceding?whiteA:whiteB):(preceding?precedingChanges:glyphs);
    const auto& measurement=white?(preceding?r.whiteFirst:r.whiteSecond):(preceding?r.first:r.second);
    if(r.mode!=huddelta::Mode::distanceProbe || !changes.complete(measurement.changed) ||
       !r.frame || glyphQpc<=0 || r.width!=1920 || r.height!=1080 || dir.empty() || dir!=matchedDir)return false;
    try{
        const auto path=dir+(white?(preceding?L"distance-110-white.ac6probe":L"distance-111-white.ac6probe"):
                             (preceding?L"distance-110.ac6probe":L"distance.ac6probe"));
        const auto f=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(f==INVALID_HANDLE_VALUE)return false;
        static_assert(sizeof(huddelta::GlyphChanges::Pixel)==12);
        const uint32_t header[]={r.frame,r.epoch,r.list,r.width,r.height,preceding?110u:111u,changes.size,
                                 uint32_t(glyphQpc),uint32_t(glyphQpc>>32),
                                 uint32_t(measurement.mask),uint32_t(measurement.mask>>32)};
        DWORD bytes{},size=DWORD(changes.size*sizeof(changes.cells[0]));
        bool ok=WriteFile(f,white?"AC6WHT01":"AC6DST01",8,&bytes,nullptr) && bytes==8 &&
                WriteFile(f,header,sizeof(header),&bytes,nullptr) && bytes==sizeof(header) &&
                WriteFile(f,changes.cells.data(),size,&bytes,nullptr) && bytes==size;
        return CloseHandle(f) && ok;
    }catch(...){return false;}
}
inline ID3D12CommandQueue* ownerQueue{};
inline void setup(){
    // Only invoked for the dedicated AC TEST OPERATION route.
    wchar_t flag[4]{};
    deltaEnabled=GetEnvironmentVariableW(L"AC6VR_HUD_DELTA",flag,4)==1 &&
                 (flag[0]==L'1' || flag[0]==L'2' || flag[0]==L'3' || flag[0]==L'4' || flag[0]==L'5');
    deltaMode=deltaEnabled && flag[0]==L'5'?huddelta::Mode::gaugeBands:
              deltaEnabled && flag[0]==L'4'?huddelta::Mode::gaugeText:
              deltaEnabled && flag[0]==L'3'?huddelta::Mode::distanceProbe:
              deltaEnabled && flag[0]==L'2'?huddelta::Mode::group:huddelta::Mode::pair;
    whiteProbe=deltaMode==huddelta::Mode::distanceProbe &&
        GetEnvironmentVariableW(L"AC6VR_HUD_DISTANCE_WHITE",flag,4)==1 && flag[0]==L'1';
    distanceTailEnabled=whiteProbe &&
        GetEnvironmentVariableW(L"AC6VR_HUD_DISTANCE_112",flag,4)==1 && flag[0]==L'1';
    if(distanceTailEnabled)LOGI("AC TEST distance #112 dual boundary requested");
    if(distanceTailEnabled && GetEnvironmentVariableW(L"AC6VR_HUD_COMPASS_PIXELS",flag,4)==1 && flag[0]==L'1'){
        compass.reset(new(std::nothrow) huddelta::CompassTrace{});
        LOGI("AC TEST compass pixels enabled=%u",unsigned(bool(compass)));
    }
    if(deltaMode==huddelta::Mode::gaugeBands){
        whiteProbe=true;
        if(GetEnvironmentVariableW(L"AC6VR_HUD_GAUGE_STAGES",flag,4)==1 && flag[0]==L'1'){
            stageSink.reset(new(std::nothrow) huddelta::GaugeStages{});
            gaugeStagesEnabled=bool(stageSink);
            gaugeJointEnabled=stageSink && GetEnvironmentVariableW(L"AC6VR_HUD_GAUGE_JOINT",flag,4)==1 && flag[0]==L'1';
            if(stageSink)stageSink->joint=gaugeJointEnabled;
            LOGI("AC TEST gauge %s enabled=%u",gaugeJointEnabled?"joint":"stages",unsigned(gaugeStagesEnabled));
        }
        LOGI("AC TEST gauge bands requested, values unknown");
    }else if(deltaMode==huddelta::Mode::gaugeText){
        whiteProbe=true;
        gaugeTraceRequested=GetEnvironmentVariableW(L"AC6VR_HUD_GAUGE_PIXELS",flag,4)==1 && flag[0]==L'1';
        LOGI("AC TEST gauge text candidates requested, values unknown");
    }else if(whiteProbe)LOGI("AC TEST optional white distance measurement requested");
    deltaDeviceCheck=[](ID3D12GraphicsCommandList* list,ID3D12Resource* black){
        Microsoft::WRL::ComPtr<ID3D12Device> commandOwner,resourceOwner;
        auto ownerDevice=delta.device();
        return ownerDevice && SUCCEEDED(list->GetDevice(IID_PPV_ARGS(&commandOwner))) &&
            SUCCEEDED(black->GetDevice(IID_PPV_ARGS(&resourceOwner))) &&
            SUCCEEDED(actest::Readback::sameDevice(ownerDevice.Get(),commandOwner.Get())) &&
            SUCCEEDED(actest::Readback::sameDevice(ownerDevice.Get(),resourceOwner.Get()));
    };
}
inline void tick(const actest::DisplayProbe& d,const ervr::Dx12Frame& f,unsigned core,bool running){
    if(!deltaEnabled || finished)return;
    if(!started && running && d.phase==actest::DisplayProbe::Phase::seek && d.presents==60 &&
       f.width==1920 && f.height==1080 && epoch.load()==61){
        started=true;ownerQueue=f.queue;
        if(!delta.prepare(f.queue,nullptr,61,f.device,deltaMode,whiteProbe,stageSink.get(),18ull*8388608,distanceTailEnabled)){
            deltaReady=false;
            delta.cancel();
            LOGW("AC TEST HUD delta preparation unavailable before redirect");
        }
        else deltaReady=true;
    }
    if(!started)return;
    if(!running || ownerQueue!=f.queue || delta.device().Get()!=f.device || (!watching.load() && !deltaValidated)){
        deltaReady=false;delta.cancel();
    }
    if(running && presented && watching.load())
        lockLayer::retain(d);
    if(d.presents==61 && !presented){
        deltaReady=false;presented=true;
        const bool matched=running && deltaSaved && matchedCore==core &&
            d.phase==actest::DisplayProbe::Phase::copy && delta.matches(d.gpu.src[0].Get(),d.gpu.src[1].Get());
        if(matched && (deltaMode==huddelta::Mode::distanceProbe || deltaMode==huddelta::Mode::gaugeText || deltaMode==huddelta::Mode::gaugeBands) &&
           d.header.coreFrame==core && d.header.present==61)
            glyphQpc=d.header.qpc;
        delta.present(f.queue,61,core,matched);
    }
}
// Continue processing retirement even after the main capture has stopped.
// No CPU read, comparison or result before both ordinary publications.
inline void service(const std::wstring& dir,bool interrupted){
    if(!started || finished)return;
    interrupted=interrupted || actest::regular(dir+L"inspect.stop") ||
        (presented && !watching.load() && !deltaValidated);
    if(interrupted){deltaReady=false;delta.cancel();lockLayer::discard();}
    const bool accept=!interrupted && deltaValidated && deltaSaved && dir==matchedDir &&
        actest::regular(dir+L"display.ac6hud");
    if(deltaValidated && !accept && !interrupted){delta.cancel();lockLayer::discard();}
    huddelta::Report report;
    auto* layer=accept && deltaMode==huddelta::Mode::group && lockLayer::finalBuffer?
        &lockLayer::draft:nullptr;
    if(layer && layer->status()==huddelta::reticle::Status::idle)
        layer->begin(lockLayer::stamp.frame,lockLayer::stamp.qpc,lockLayer::stamp.width,lockLayer::stamp.height);
    const bool measureText=accept && deltaMode==huddelta::Mode::distanceProbe;
    auto state=delta.poll(report,accept,layer,measureText?&glyphs:nullptr,measureText?&precedingChanges:nullptr,
                          measureText && whiteProbe?&whiteA:nullptr,measureText && whiteProbe?&whiteB:nullptr,
                          accept && gaugeTraceRequested && deltaMode==huddelta::Mode::gaugeText?&gaugeTrace:nullptr,
                          measureText && distanceTailEnabled?compass.get():nullptr);
    actest::cost::trace.mark(actest::cost::DeltaPoll);
    if(state==huddelta::Phase::done){
        if(accept && !actest::regular(dir+L"inspect.stop") && report.frame==matchedCore){
            const auto& a=report.first;const auto& b=report.second;
            if(report.mode==huddelta::Mode::gaugeBands){
                // Aggregate changes only. Each band includes several commands.
                if(glyphQpc>0 && report.epoch==61 && report.width==1920 && report.height==1080 &&
                   !report.bands[0].overflow && !report.bands[1].overflow){
                    auto record=[&](unsigned first,unsigned last,const huddelta::GaugeRuns& runs,
                                    const huddelta::Change& black,const huddelta::Change& white){
                        LOGI("AC TEST gauge band core=%u qpc=%lld present=61 list=%u ranks=%u-%u "
                             "black=%u white=%u blackMask=%016llx whiteMask=%016llx spans=%u value=unknown removed=0",
                             report.frame,(long long)glyphQpc,report.list,first,last,
                             black.changed,white.changed,black.mask,white.mask,runs.size);
                        for(unsigned i=0;i<runs.size;++i){
                            const auto& s=runs.spans[i];
                            LOGI("AC TEST gauge span core=%u qpc=%lld list=%u first=%u index=%u box=%u,%u,%u,%u",
                                 report.frame,(long long)glyphQpc,report.list,first,i,s.left,s.top,s.right,s.bottom);
                        }
                    };
                    record(23,27,report.bands[0],a,report.whiteFirst);
                    record(28,30,report.bands[1],b,report.whiteSecond);
                    if(gaugeStagesEnabled && stageSink){
                        const bool saved=archiveStages(dir,report);
                        const auto& counts=stageSink->counts;
                        LOGI("AC TEST gauge %s core=%u qpc=%lld list=%u events=%u counts=%u,%u,%u,%u,%u,%u,%u,%u saved=%u removed=0",
                             stageSink->joint?"joint":"stages",report.frame,(long long)glyphQpc,report.list,stageSink->size,
                             counts[0],counts[1],counts[2],counts[3],counts[4],counts[5],counts[6],counts[7],unsigned(saved));
                    }
                }else LOGW("AC TEST gauge band measurement rejected");
            }else if(report.mode==huddelta::Mode::gaugeText){
                // Optional sparse offline receipt. Never a source of suppression, cockpit or damage events.
                if(glyphQpc>0 && report.epoch==61 && report.width==1920 && report.height==1080){
                    const unsigned runs[]{report.gauge[0].runs(),report.gauge[1].runs()};
                    auto record=[&](unsigned rank,unsigned white,const huddelta::Change& c){
                        LOGI("AC TEST gauge candidate core=%u qpc=%lld present=%u list=%u rank=%u white=%u "
                             "mask=%016llx changed=%u rgb=%u alpha=%u box=%u,%u,%u,%u runs=%u value=unknown removed=0",
                             report.frame,(long long)glyphQpc,report.epoch,report.list,rank,white,
                             c.mask,c.changed,c.rgb,c.alpha,c.left,c.top,c.right,c.bottom,runs[rank-31]);
                    };
                    record(31,0,a);record(32,0,b);
                    record(31,1,report.whiteFirst);record(32,1,report.whiteSecond);
                    if(gaugeTraceRequested){
                        const bool saved=archiveGaugeTrace(dir,report);
                        LOGI("AC TEST gauge pixels core=%u qpc=%lld list=%u cells=%u saved=%u removed=0",
                             report.frame,(long long)glyphQpc,report.list,gaugeTrace.size,unsigned(saved));
                    }
                }
            }else if(report.mode==huddelta::Mode::distanceProbe){
                if(distanceTailEnabled && glyphQpc>0 && report.epoch==61 &&
                   report.width==1920 && report.height==1080){
                    const auto& black=report.black112;const auto& white=report.white112;
                    LOGI("AC TEST distance contribution core=%u qpc=%lld present=61 list=%u rank=112 "
                         "black=%u rgb=%u alpha=%u mask=%016llx box=%u,%u,%u,%u "
                         "white=%u whiteRGB=%u whiteAlpha=%u whiteMask=%016llx whiteBox=%u,%u,%u,%u "
                         "union=%u overlap110=%u overlap111=%u removed=0",
                         report.frame,(long long)glyphQpc,report.list,
                         black.changed,black.rgb,black.alpha,black.mask,black.left,black.top,black.right,black.bottom,
                         white.changed,white.rgb,white.alpha,white.mask,white.left,white.top,white.right,white.bottom,
                         report.union112,report.overlap110,report.overlap111);
                    LOGI("AC TEST distance bands core=%u qpc=%lld rank=112 count=%u overflow=%u",
                         report.frame,(long long)glyphQpc,report.bands112,unsigned(report.overflow112));
                    if(!report.overflow112)for(unsigned i=0;i<report.bands112;++i){
                        const auto& area=report.rows112[i];
                        LOGI("AC TEST distance band core=%u qpc=%lld rank=112 index=%u box=%u,%u,%u,%u cells=%u",
                             report.frame,(long long)glyphQpc,i,area.left,area.top,area.right,area.bottom,area.count);
                    }
                }
                const bool written=archiveGlyphs(dir,report);
                const bool previous=written && !actest::regular(dir+L"inspect.stop") && archiveGlyphs(dir,report,true);
                if(whiteProbe){
                    const bool both=previous && !actest::regular(dir+L"inspect.stop") &&
                        archiveGlyphs(dir,report,true,true) && !actest::regular(dir+L"inspect.stop") &&
                        archiveGlyphs(dir,report,false,true);
                    if(compass){
                        const bool saved=both && archiveCompass(dir,report);
                        LOGI("AC TEST compass pixels core=%u qpc=%lld list=%u cells=%u saved=%u removed=0",
                             report.frame,(long long)glyphQpc,report.list,compass->size,unsigned(saved));
                    }
                    const auto& wa=report.whiteFirst;const auto& wb=report.whiteSecond;
                    LOGI("AC TEST white distance core=%u qpc=%lld list=%u mask110=%016llx changed110=%u "
                        "mask111=%016llx changed111=%u saved=%u removed=0",
                        report.frame,(long long)glyphQpc,report.list,wa.mask,wa.changed,wb.mask,wb.changed,unsigned(both));
                }
                LOGI("AC TEST distance preceding core=%u qpc=%lld list=%u rank=110 saved=%u removed=0",
                    report.frame,(long long)glyphQpc,report.list,unsigned(previous));
                LOGI("AC TEST HUD distance core=%u present=%u list=%u width=%u height=%u "
                     "mask110=%016llx changed110=%u rgb110=%u alpha110=%u box110=%u,%u,%u,%u "
                     "mask111=%016llx changed111=%u rgb111=%u alpha111=%u box111=%u,%u,%u,%u saved=%u removed=0",
                    report.frame,report.epoch,report.list,report.width,report.height,
                    a.mask,a.changed,a.rgb,a.alpha,a.left,a.top,a.right,a.bottom,
                    b.mask,b.changed,b.rgb,b.alpha,b.left,b.top,b.right,b.bottom,unsigned(written));
            }else if(report.mode==huddelta::Mode::group){
                LOGI("AC TEST HUD group core=%u present=%u list=%u width=%u height=%u "
                     "mask9495=%016llx changed9495=%u rgb9495=%u alpha9495=%u box9495=%u,%u,%u,%u "
                     "mask96=%016llx changed96=%u rgb96=%u alpha96=%u box96=%u,%u,%u,%u",
                    report.frame,report.epoch,report.list,report.width,report.height,
                    a.mask,a.changed,a.rgb,a.alpha,a.left,a.top,a.right,a.bottom,
                    b.mask,b.changed,b.rgb,b.alpha,b.left,b.top,b.right,b.bottom);
                finished=true; // Any synchronous consumer sees a sealed session.
                lockLayer::publish(report);
            }else{
                // Keep the single-draw log compatible. Publish the pair in one line.
                LOGI("AC TEST HUD delta core=%u present=%u list=%u ordinal=94 changed=%u rgb=%u alpha=%u x0=%u y0=%u x1=%u y1=%u width=%u height=%u",
                    report.frame,report.epoch,report.list,a.changed,a.rgb,a.alpha,
                    a.left,a.top,a.right,a.bottom,report.width,report.height);
                LOGI("AC TEST HUD pair core=%u present=%u list=%u width=%u height=%u "
                     "mask94=%016llx changed94=%u rgb94=%u alpha94=%u box94=%u,%u,%u,%u "
                     "mask95=%016llx changed95=%u rgb95=%u alpha95=%u box95=%u,%u,%u,%u",
                    report.frame,report.epoch,report.list,report.width,report.height,
                    a.mask,a.changed,a.rgb,a.alpha,a.left,a.top,a.right,a.bottom,
                    b.mask,b.changed,b.rgb,b.alpha,b.left,b.top,b.right,b.bottom);
            }
        }
        finished=true;
    }else if(state==huddelta::Phase::rejected || state==huddelta::Phase::quarantine){
        LOGW("AC TEST HUD delta rejected, retained=%d",int(!delta.released()));finished=true;
    }
    if(finished){deltaReady=false;ownerQueue=nullptr;lockLayer::discard();}
}
} // namespace contribution
} // namespace ac6::passes::hudtrace


