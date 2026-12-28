#pragma once
#include "coop_garage_observation.hpp"
#include "hud.h"
#include "garage_inspect_win.hpp"
#include "ac_test_display.hpp"
#include "hud_draw_probe.hpp"
namespace ervr { bool TryRetireTestMirror(); }

// Observation only. No launcher, key, request, route transition, or UI.
namespace ac6::garagehud {
namespace trace=passes::hudtrace;
enum class Mode { Off, Dual, Commands };
inline Mode choose(bool requested,bool garage,bool inspect,bool test,bool operation,bool manual){
    if(requested && garage && !manual) {
        if(!inspect && !test && !operation) return Mode::Dual;
        if(inspect && test && operation) return Mode::Commands;
    }
    return Mode::Off;
}
inline Mode configured(bool garage,bool inspect,bool test,bool operation,bool manual){
    wchar_t value[8]{};
    return choose(GetEnvironmentVariableW(L"AC6VR_GARAGE_HUD",value,8)==1 && value[0]==L'1',
                  garage,inspect,test,operation,manual);
}
// Standalone --core-garage only. The ordinary game-only dump has already
// been queued. Use a fresh, independent DisplayProbe and just one readback.
// No override is enabled at all on the inspection or combat path here.
struct Dual {
    actest::DisplayProbe probe;
    uint64_t start{},firstFrame{};
    void stop(void* sc) noexcept {
        if(!pending()) return;
        ervr::HudSetEnabledOverride(0);
        ervr::HudOnPresent(sc);
        probe.end("garage capture stopped");
    }
    void setup() {
        probe.purpose=actest::DisplayProbe::Purpose::garageOnly;
        probe.setup(true);
    }
    bool pending() const {
        return probe.phase==actest::DisplayProbe::Phase::seek ||
               probe.phase==actest::DisplayProbe::Phase::copy;
    }
    bool tick(const std::wstring& folder,bool stockQueued,bool keep,void* sc,
              const ervr::Dx12Frame& f,const Observed& obs,unsigned core,int64_t qpc,
              uint64_t now,std::atomic<bool>& active) noexcept {
        if(!probe.enabled || (!stockQueued && !pending())) return false;
        try {
            if(stockQueued && !start) {
                if(!keep || !now || !core || qpc<=0 || f.width!=1920 || f.height!=1080 ||
                   !actest::dedicated(folder,true) || inspect::Session::exists(folder+L"inspect.stop") ||
                   inspect::Session::exists(folder+probe.finalName()) ||
                   inspect::Session::exists(folder+probe.partialName())) return false;
                LARGE_INTEGER hz{};
                if(!QueryPerformanceFrequency(&hz) || hz.QuadPart<=0) return false;
                const auto origin=folder+L"garage-hud-origin.tsv";
                FILE* meta=_wfopen(origin.c_str(),L"wbx");
                if(!meta) return false;
                const bool saved=std::fprintf(meta,"pid\tstockFrame\tqpc\tfrequency\n%lu\t%u\t%lld\t%lld\n",
                    GetCurrentProcessId(),core,(long long)qpc,(long long)hz.QuadPart)>0;
                if(fclose(meta)!=0 || !saved) return false;
                start=now;firstFrame=core;
                LOGI("GARAGE HUD armed after stock capture core=%u",core);
            }
            keep=keep && start && now>=start && now-start<8500 && core>=firstFrame &&
                 f.width==1920 && f.height==1080 &&
                 GetFileAttributesW((folder+L"inspect.stop").c_str())==INVALID_FILE_ATTRIBUTES;
            probe.tick(folder,stockQueued,keep,sc,f,obs,core,qpc,active);
            if(!pending()) ervr::TryRetireTestMirror();
            return pending();
        } catch(...) {
            stop(sc);
            return false;
        }
    }
};

// --ac-test-operation: record metadata for the exact Present that queued
// inspect-002.ppm. Sole consumer of an otherwise idle, bounded census before
// combat. Never arm or drain the combat HUD or call stop(). With the
// additional opt-in, compare upload inputs at two existing passive captures.
struct Commands {
    using Frame=CoopGarageObservation::Frame;
    using Phase=inspect::Session::Phase;
    CoopGarageObservation policy;
    bool running{},finished{};
    unsigned own{};
    uint64_t frequency{};
    static constexpr unsigned base=0x80000000u;
    static bool requested(){
        wchar_t s[4]{};
        return GetEnvironmentVariableW(L"AC6VR_GARAGE_MOTION",s,4)==1 && s[0]==L'1';
    }
    bool motion{};
    unsigned image=2,windows{};
    garagedraw::SparkIntervals intervals{};
    Frame prior{};
    void retire() noexcept {
        if(own) {
            if(motion) garagedraw::take(own);
            auto expected=own;
            if(trace::epoch.compare_exchange_strong(expected,0u) || !expected) {
                // No stale rows, skipped counters or queue identity may spill
                // into the later combat probe after an interrupted sample.
                std::lock_guard lock(trace::guard);
                if(!trace::epoch.load()) {
                    trace::frame.clear();
                    trace::lists=trace::dropped=trace::overwritten=0;
                    trace::queueId=0;
                    trace::width=trace::height=0;
                }
            }
        }
        own=0;
        running=false;
        finished=true;
    }
    void tick(const std::wstring& folder,const inspect::Session& session,Phase before,
              bool keep,bool focused,const ervr::Dx12Frame& f,void* sc,
              unsigned core,unsigned present,int64_t stamp,uint64_t now) noexcept {
        if(finished) return;
        const bool first=before==Phase::Await && session.phase==Phase::Settle &&
                         session.number+1==image && session.review.stage==0;
        if(image!=2 && !running && (!keep || !focused || session.stale ||
           session.acTestStarted || session.review.stage || session.number>=image ||
           trace::epoch.load() || !trace::watching)) {retire();return;}
        // One passive recheck before the existing Up (e.g. delayed initial
        // rail). Never request that recheck. Match acceptance offline.
        if(!running && image==4 && session.number==2 && before==Phase::Await &&
           session.phase==Phase::Settle && session.command.key==inspect::Key::None){
            image=5;return;
        }
        if(!running && !first) return;
        try {
            if(!running) {
                LARGE_INTEGER hz{};
                if(!QueryPerformanceFrequency(&hz) || hz.QuadPart<=0) {retire();return;}
                frequency=uint64_t(hz.QuadPart);
            }
            const bool stop=!keep || session.stale || session.acTestStarted ||
                !session.review.operation || !trace::watching || stamp<=0 ||
                inspect::Session::exists(folder+L"inspect.stop");
            Frame frame{{GetCurrentProcessId(),reinterpret_cast<uint64_t>(f.queue),
                         reinterpret_cast<uint64_t>(sc),frequency,f.width,f.height,unsigned(f.format)},
                        core,present,uint64_t(stamp),reinterpret_cast<uint64_t>(f.backBuffer),
                        session.review.stage==0,focused,stop,trace::epoch.load()!=own};
            if(!running) {
                if(image==2) motion=requested();
                intervals.used=0;
                if(image!=2 && (session.command.key!=inspect::Key::Up ||
                   frame.context!=prior.context || frame.core<=prior.core ||
                   frame.present<=prior.present || frame.qpc<=prior.qpc ||
                   frame.qpc-prior.qpc>frequency*24)) {retire();return;}
                // Policy indices are local to each two-exposure window.
                running=policy.arm(true,first,1,frame);
                if(!running) retire();
                return;
            }
            const bool queued=before==Phase::Settle && session.phase==Phase::Saving &&
                              session.number==image && session.frame==core;
            const bool matched=policy.observe(frame,queued?2u:0u);
            if(stop || !focused || frame.conflict || !frame.operationRoot ||
               (!queued && (session.phase!=Phase::Settle || session.number+1!=image ||
                            (now>session.until && now-session.until>500)))) {
                retire();return;
            }
            // Restrict observation to the last polling interval. Discard any
            // preceding Present instead of merging command lists across frames.
            if(!queued && session.until>now && session.until-now>180) return;
            if(!own && queued) {retire();return;}
            auto expected=own;
            if(!trace::epoch.compare_exchange_strong(expected,0u)) {retire();return;}
            auto window=motion && own?garagedraw::take(own):nullptr;
            std::vector<trace::Record> rows;
            {
                std::lock_guard lock(trace::guard);
                if(trace::garageDischarge && window && window->image==image &&
                   !trace::dropped && !trace::overwritten)
                    intervals.append(core,present,stamp,window->sparks,window->other);
                if(queued && matched && !trace::dropped && !trace::overwritten)
                    rows.swap(trace::frame);
                trace::frame.clear();
                trace::lists=trace::dropped=trace::overwritten=0;
                if(!queued) {
                    trace::frame.reserve(trace::MaxRows);
                    trace::queueId=frame.context.queue;
                    trace::width=f.width;trace::height=f.height;
                    own=base+(present&0x7fffffffu);
                    if(motion && ++windows<=12){
                        // Failure to allocate the optional store must not suppress
                        // the original image-2 metadata or prolong its sample.
                        try {garagedraw::active.store(std::make_shared<garagedraw::Window>(own,image));}
                        catch(...) {motion=false;}
                    }
                    trace::epoch=own;
                    return;
                }
            }
            retire();
            if(rows.empty())return;
            if(image==2){
                if(!trace::save(folder,present,core,stamp,frame.back,false,rows,0,false,frequency))return;
                LOGI("Garage command candidate image=2 frame=%u present=%u qpc=%lld frequency=%llu rows=%zu",
                     core,present,(long long)stamp,(unsigned long long)frequency,rows.size());
            }
            if(!motion || !window || window->image!=image ||
               !trace::save(folder,present,core,stamp,frame.back,false,rows,0,false,frequency,window.get()))return;
            LOGI("Garage motion image=%u frame=%u present=%u qpc=%lld frequency=%llu rows=%zu",
                 image,core,present,(long long)stamp,(unsigned long long)frequency,rows.size());
            const auto& fx=window->sparks;
            const auto& firstSpark=fx.first;
            LOGI("Garage spark census image=%u frame=%u present=%u qpc=%lld graphics=%u filtered=%u missing=%u unnamed=%u vfx=%u spark=%u excluded=%u indirect=%u first=%u:%u pso=%u rt=%ux%u:%u kept=%u indirectFirst=%u",
                 image,core,present,(long long)stamp,fx.graphics,fx.filtered,fx.missing,fx.unnamed,
                 fx.vfx,fx.spark,fx.excluded,fx.indirect,firstSpark.list,firstSpark.ordinal,
                 firstSpark.pso,firstSpark.width,firstSpark.height,firstSpark.format,
                 firstSpark.kept,firstSpark.indirect);
            if(trace::garageDischarge){
                const auto &a=fx.retained,&b=fx.rejected;
                const auto& t=fx.firstBlend;
                const auto& c=fx.cs;
                LOGI("Garage discharge probe image=%u frame=%u present=%u qpc=%lld vsVfx=%u vsExcluded=%u retained=%u:%u:%u:%u:%u:%u:%u rejected=%u:%u:%u:%u:%u:%u:%u firstBlend=%u:%u pso=%u rt=%ux%u:%u kept=%u indirect=%u dispatch=%u csIndirect=%u csMissing=%u csUnnamed=%u csVfx=%u emit=%u correct=%u sparkIndirect=%u emitPso=%u correctPso=%u unknownIndirect=%u",
                     image,core,present,(long long)stamp,fx.vsVfx,fx.vsVfxExcluded,
                     a.noCode,a.dpt,a.xy,a.masked,a.opaque,a.blended,a.unknown,
                     b.noCode,b.dpt,b.xy,b.masked,b.opaque,b.blended,b.unknown,
                     t.list,t.ordinal,t.pso,t.width,t.height,t.format,t.kept,t.indirect,
                     c.calls,c.indirect,c.missing,c.unnamed,c.vfx,c.emit,c.correct,c.sparkIndirect,
                     c.emitPso,c.correctPso,c.unknownIndirect);
                for(unsigned i=0;i<intervals.used;++i){
                    const auto& r=intervals.samples[i];
                    const auto &d=r.display,&o=r.other;
                    LOGI("Garage discharge interval image=%u frame=%u present=%u qpc=%lld display=%u:%u:%u:%u:%u:%u:%u:%u:%u:%u other=%u:%u:%u:%u:%u:%u:%u:%u:%u:%u kinds=%u:%u displayHints=%u:%u:%u:%u:%u:%u:%u:%u otherHints=%u:%u:%u:%u:%u:%u:%u:%u",
                         image,r.frame,r.present,(long long)r.qpc,
                         d.graphics,d.vfx,d.spark,d.filteredSpark,d.blend,d.dispatch,d.csVfx,d.emit,d.correct,d.unknown,
                         o.graphics,o.vfx,o.spark,o.filteredSpark,o.blend,o.dispatch,o.csVfx,o.emit,o.correct,o.unknown,
                         d.vfxKinds,o.vfxKinds,
                         d.hints[0],d.hints[1],d.hints[2],d.hints[3],d.hints[4],d.hints[5],d.hints[6],d.hints[7],
                         o.hints[0],o.hints[1],o.hints[2],o.hints[3],o.hints[4],o.hints[5],o.hints[6],o.hints[7]);
                    // Always publish both queue classes, including zero counts.
                    // A missing record must remain distinguishable from a zero.
                    const auto families=[&](unsigned queue,const auto& counts){
                        const auto& ps=counts.general.ps;
                        const auto& cs=counts.general.cs;
                        LOGI("Garage discharge bindings image=%u frame=%u present=%u qpc=%lld queue=%u ps=%u:%u:%u:%u:%u:%u:%u:%u:%u:%u:%u cs=%u:%u:%u:%u:%u:%u:%u",
                             image,r.frame,r.present,(long long)r.qpc,queue,
                             ps[0],ps[1],ps[2],ps[3],ps[4],ps[5],ps[6],ps[7],ps[8],ps[9],ps[10],
                             cs[0],cs[1],cs[2],cs[3],cs[4],cs[5],cs[6]);
                    };
                    families(0,d);
                    families(1,o);
                }
            }
            if(image==2){
                prior=frame;
                policy={};
                windows=0;image=4;finished=false;
            }
        } catch(...) {retire();LOGW("Garage command observation stopped");}
    }
};
} // namespace ac6::garagehud
