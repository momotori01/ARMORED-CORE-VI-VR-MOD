#pragma once
#include "seat_hud_window.hpp"
#include "seat_hud_turn.hpp"
#include "seat_view_evidence.hpp"
#include "hud_delta_session.hpp"

namespace ac6::actest {
struct SeatHudCapture {
    SeatHudWindow window;
    DisplayProbe sample;
    bool closed{};
    turn::Window rotation;
    bool requested()const noexcept{return window.target || rotation.selected;}
    bool armed()const noexcept{return rotation.armed() || window.armed();}
    void setup(DisplayProbe& first,bool moving=false){
        namespace trace=passes::hudtrace;
        wchar_t option[8]{};
        const auto n=GetEnvironmentVariableW(L"AC6VR_TEST_SEAT_HUD_MS",option,8);
        wchar_t flag[8]{};
        const auto count=GetEnvironmentVariableW(L"AC6VR_TEST_SEAT_HUD_TURN",flag,8);
        if(count && !(count==1 && flag[0]==L'0')){
            first.purpose=DisplayProbe::Purpose::qualifySeat;
            rotation.selected=true;
            if(!turn::Window::option(flag,count,n,moving,
                    trace::deltaEnabled && trace::deltaMode==huddelta::Mode::group)){
                closed=true;
                trace::stop();
                LOGW("AC TEST seat HUD option ignored turn=invalid require moving group no timer");
                return;
            }
            turn::enabled.store(true,std::memory_order_relaxed);
            viewproof::enabled.store(true,std::memory_order_relaxed);
            LOGI("AC TEST seat HUD requested trigger=first-turn yawDeg=5");
            return;
        }
        if(!n)return;
        unsigned ms=SeatHudWindow::parse(option,n);
        if(!ms || !trace::deltaEnabled || trace::deltaMode==huddelta::Mode::pair){
            LOGW("AC TEST seat HUD option ignored, expected 4000..8899 and group, distance or gauge probe mode");
            return;
        }
        window=SeatHudWindow(ms);
        viewproof::enabled.store(true,std::memory_order_relaxed);
        first.purpose=DisplayProbe::Purpose::qualifySeat;
        LOGI("AC TEST seat HUD requested armMs=%u",ms);
    }
    // Called in the OPERATION Present path only, after the ordinary probe tick.
    void tick(const DisplayProbe& first,const std::wstring& dir,void* sc,const ervr::Dx12Frame& f,
              const Observed& obs,unsigned core,int64_t qpc,uint64_t now,uint64_t elapsed,
              uint64_t queue,uint64_t back,bool keep,bool seated,std::atomic<bool>& active,
              const turn::Motion& motion={}){
        namespace trace=passes::hudtrace;
        using Phase=DisplayProbe::Phase;
        using Action=SeatHudWindow::Action;
        if(closed)return;
        if(first.phase==Phase::seek && first.presents<=60){
            trace::present(dir,queue,back,f.width,f.height,core,qpc,first.presents,true,false,keep,true);
            return;
        }
        const bool pending=armed();
        if(pending)turn::depthFrame.store(0,std::memory_order_relaxed);
        const bool qualified=keep && first.phase==Phase::done && first.header.present==61 &&
            first.header.coreFrame && first.hudHits==1 && first.dir==dir &&
            trace::watching.load() && queue && queue==trace::queueId.load() && back &&
            f.width==1920 && f.height==1080 && !regular(dir+L"inspect.stop");
        auto action=rotation.selected?
            rotation.step(core,qpc,elapsed,qualified,seated,obs.calibrationSource,obs.base,
                          {motion.next,motion.timed && obs.timingId!=0},turn::latest):
            window.step(core,qpc,elapsed,qualified,seated);
        if(action==Action::wait)return;
        if(rotation.selected && action!=Action::drain){
            const auto& p=turn::latest;
            LOGI("AC TEST seat HUD turn reason=%s core=%u qpc=%lld elapsed=%llu source=%llu pairFrame=%llu sample=%u player=%llu trainer=%llu",
                 rotation.reason,core,(long long)qpc,elapsed,obs.calibrationSource,p.frame,p.sample,
                 p.player.serial,p.trainer.serial);
        }
        if(action==Action::arm){
            // The first 60 probe slots were real learning Presents. The
            // intervening wall-clock gap and actual core are logged separately.
            sample.dir=dir;sample.enabled=true;sample.started=now;
            sample.purpose=DisplayProbe::Purpose::seatSample;
            sample.presents=sample.tries=first.header.present-1;
            sample.cameraHits=first.cameraHits-1;
            sample.phase=Phase::seek;
            trace::present(dir,queue,back,f.width,f.height,core,qpc,sample.presents,true,false,true);
            trace::contribution::tick(sample,f,core,true);
            if(!trace::deltaReady.load()){
                trace::stop();closed=true;
                LOGW("AC TEST seat HUD prepare failed core=%u",core);
                return;
            }
            if(core && core!=UINT32_MAX)
                turn::depthFrame.store(core+1,std::memory_order_relaxed);
            ervr::HudSetEnabledOverride(1);
            const bool previous=active.exchange(true);
            ervr::HudOnPresent(sc);
            active.store(previous);
            LOGI("AC TEST seat HUD armed core=%u elapsed=%llu qualified=%u",core,elapsed,first.header.coreFrame);
            return;
        }
        // Even an invalid target frame must mirror its redirected HUD before
        // shutting the capture down. Never use the next good frame as a retry.
        if(action==Action::reject && !pending){
            trace::stop();closed=true;
            LOGW("AC TEST seat HUD not armed core=%u elapsed=%llu",core,elapsed);
            return;
        }
        bool valid=keep && action!=Action::reject;
        sample.tick(dir,true,valid,sc,f,obs,core,qpc,active);
        if(pending){
            valid=valid && sample.phase==Phase::copy && sample.header.coreFrame==core;
            LOGI("AC TEST seat HUD sample core=%u elapsed=%llu source=%llu qpc=%lld accepted=%u",
                 core,elapsed,obs.calibrationSource,(long long)qpc,unsigned(valid));
        }
        trace::present(dir,queue,back,f.width,f.height,core,qpc,sample.presents,false,
                       sample.header.coreFrame==core,valid);
        trace::contribution::tick(sample,f,core,valid);
        if(!valid || (sample.phase==Phase::done && trace::contribution::finished))closed=true;
    }
};
} // namespace ac6::actest
