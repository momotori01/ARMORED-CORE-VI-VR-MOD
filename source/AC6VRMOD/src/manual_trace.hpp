#pragma once
#include "manual_menu.hpp"
#include "manual_steam.hpp"
#include "pad.hpp"
#include "log.h"
#include <atomic>
#include <mutex>
#include <cstdio>
#include <share.h>
#include <string>

namespace ac6::menu {
// Game-side callbacks only enqueue changes. Present writes the small batch.
struct Trace {
    std::atomic<bool> manual{};
    std::mutex lock;
    HWND window{};
    FILE* file{};
    Changes changes{};
    unsigned origin{},frame{},count{},dropped{},padOk{},padMissing{},padErrors{},directOk{};
    unsigned otherSlot{},nullState{},otherCaller{},directErrors{};
    steam::Api steamApi{};
    steam::Recorder steamLog{};
    ULONGLONG start{};
    bool attempted{},reported{},combat{},menuExpired{};
    CombatLog fight{};
    std::array<Event,256> pending{};
    bool focused()const{
        DWORD pid=0;
        return window && GetForegroundWindow()==window && !IsIconic(window) &&
               GetWindowThreadProcessId(window,&pid) && pid==GetCurrentProcessId();
    }
    bool begin(const std::wstring& folder,HWND w,unsigned index,unsigned current,ULONGLONG now){
        std::lock_guard hold(lock);
        if(!manual || attempted || !w || folder.empty()) return false;
        attempted=true;
        window=w;origin=index;frame=current>=index?current-index:0;start=now;
        if(GetTickCount64()-start>=Changes::duration){
            menuExpired=true;
            return true;
        }
        file=_wfsopen((folder+L"menu-input.tsv").c_str(),L"wbx",_SH_DENYWR);
        if(!file) return false;
        std::fputs("frame\tms\tsource\taction\tedge\n",file);
        std::fflush(file);
        if(focused()) changes.resume();else changes.pause();
        return true;
    }
    bool ready(){
        const auto elapsed=GetTickCount64()-start;
        if(!file || (combat?fight.ended(elapsed):elapsed>=Changes::duration)) return false;
        if(!focused()){changes.pause();return false;}
        return changes.active;
    }
    static void reportSteam(const steam::Recorder& log){
        if(!log.created && !log.failed) return;
        const auto phase=log.combat?"combat":"menu";
        LOGI("Manual Steam Input phase=%s rows=%u ok=%u partial=%u stop=%d io=%d",
             phase,log.rows,log.counts[steam::Ok],log.counts[steam::Partial],log.closed,!log.failed);
        for(unsigned i=steam::Partial+1;i<steam::StatusCount;++i)
            if(log.counts[i]) LOGI("Manual Steam Input phase=%s reason=%s count=%u",phase,steam::reasons[i],log.counts[i]);
    }
    // Present owns the Steam recorder. Do not hold the callback mutex across
    // a Steam query: the client may itself read XInput on this thread.
    void presentSteam(const std::wstring& folder,unsigned index,ULONGLONG now,int64_t qpc,bool foreground){
        if(!manual || !attempted || now<start) return;
        const steam::Frame f{index,origin,now-start,combat?fight.start:0,qpc,combat};
        steamLog.tick(folder,f,[&](steam::Sample& s){return steamApi.poll(s);},
            [&]{return foreground && focused() && f.eligible(GetTickCount64()-start);},reportSteam);
    }
    void rejectedPad(bool other,bool missing){
        std::lock_guard hold(lock);
        if(!ready()) return;
        if(other) ++otherSlot;else if(missing) ++nullState;else ++otherCaller;
    }
    void add(Source source,unsigned mask){
        changes.sample(source,mask,frame,GetTickCount64()-start,[this](Event e){
            if(count<pending.size()) pending[count++]=e;else ++dropped;
        });
    }
    void direct(unsigned actions){
        std::lock_guard hold(lock);
        if(combat || !ready()) return;
        if(actions==directFailed){++directErrors;return;}
        ++directOk;
        add(Direct,actions);
    }
    void pad(DWORD result,const XINPUT_STATE* sample){
        std::lock_guard hold(lock);
        if(!ready()) return;
        if(result!=ERROR_SUCCESS || !sample){
            if(result==ERROR_DEVICE_NOT_CONNECTED) ++padMissing;else ++padErrors;
            changes.last[Pad]=0;changes.wait[Pad]=0xffffu;
            return;
        }
        ++padOk;
        auto& p=sample->Gamepad;
        if(combat){
            fight.record({frame,GetTickCount64()-start,p.sThumbLX,p.sThumbLY,p.sThumbRX,p.sThumbRY,
                          bool(p.wButtons&XINPUT_GAMEPAD_RIGHT_THUMB),bool(p.wButtons&XINPUT_GAMEPAD_LEFT_THUMB)});
            return;
        }
        unsigned bits=0;
        constexpr WORD codes[]={XINPUT_GAMEPAD_A,XINPUT_GAMEPAD_B,XINPUT_GAMEPAD_DPAD_UP,
            XINPUT_GAMEPAD_DPAD_DOWN,XINPUT_GAMEPAD_DPAD_LEFT,XINPUT_GAMEPAD_DPAD_RIGHT,
            XINPUT_GAMEPAD_RIGHT_SHOULDER,XINPUT_GAMEPAD_LEFT_SHOULDER};
        for(unsigned i=0;i<8;++i) if(p.wButtons&codes[i]) bits|=1u<<i;
        add(Pad,bits|changes.stick(p.sThumbLX,p.sThumbLY,false)|changes.stick(p.sThumbRX,p.sThumbRY,true));
    }
    bool drainMenu(bool keep){
        for(unsigned i=0;i<count;++i){
            auto e=pending[i];
            std::fprintf(file,"%u\t%llu\t%s\t%s\t%s\n",e.frame,e.ms,
                         e.source==Pad?"pad":"direct",names[e.action],e.down?"down":"up");
        }
        bool ok=!std::ferror(file) && (!count || std::fflush(file)==0) && !dropped;
        count=0;
        if(!keep || !ok || (!reported && GetTickCount64()-start>=3000)){
            LOGI("Manual menu reads pad=%u disconnected=%u errors=%u direct=%u dropped=%u",
                 padOk,padMissing,padErrors,directOk,dropped);
            LOGI("Manual menu XInput excluded slot=%u missingState=%u caller=%u DirectInput failed=%u",
                 otherSlot,nullState,otherCaller,directErrors);
            reported=true;
        }
        if(!keep || !ok){std::fclose(file);file=nullptr;changes.pause();}
        return ok;
    }
    void beginCombat(const std::wstring& folder,unsigned index,ULONGLONG now){
        std::lock_guard hold(lock);
        if(!manual || combat) return;
        combat=true;
        fight.start=now-start;
        // A valid late ticket starts its own 180 s window without reopening the menu.
        if(!menuExpired && (!file || !drainMenu(false))) return;
        file=_wfsopen((folder+L"combat-pad.tsv").c_str(),L"wbx",_SH_DENYWR);
        if(!file){
            LOGW("Manual combat pad log unavailable");return;
        }
        std::fputs("frame\tms\tcombat_ms\tLX\tLY\tRX\tRY\tR3\tL3\n",file);
        std::fflush(file);
        frame=index>=origin?index-origin:0;
        otherSlot=nullState=otherCaller=0;
        padOk=padMissing=padErrors=0;reported=false;
        if(focused()) changes.resume();
        LOGI("Manual combat pad start frame=%u ms=%llu",frame,fight.start);
    }
    bool update(unsigned index,bool keep){
        if(!keep) steamLog.stop(reportSteam);
        std::lock_guard hold(lock);
        if(!file) return true;
        frame=index>=origin?index-origin:0;
        if(!focused()) changes.pause();else changes.resume();
        if(!combat){
            menuExpired=GetTickCount64()-start>=Changes::duration;
            return drainMenu(keep && !menuExpired);
        }
        for(unsigned i=0;i<fight.used;++i){
            const auto& e=fight.samples[i];
            std::fprintf(file,"%u\t%llu\t%llu\t%d\t%d\t%d\t%d\t%d\t%d\n",
                         e.frame,e.ms,e.ms-fight.start,e.lx,e.ly,e.rx,e.ry,e.r3,e.l3);
        }
        bool ok=!std::ferror(file) && (!fight.used || std::fflush(file)==0);
        fight.used=0;
        auto now=GetTickCount64()-start;
        bool stop=!keep || !ok || fight.ended(now);
        if(stop || (!reported && now-fight.start>=3000)){
            LOGI("Manual combat pad reads=%u disconnected=%u errors=%u rows=%u dropped=%u stop=%d io=%d",
                 padOk,padMissing,padErrors,fight.rows,fight.dropped,stop,ok);
            LOGI("Manual combat XInput excluded slot=%u missingState=%u caller=%u",otherSlot,nullState,otherCaller);
            reported=true;
        }
        if(stop){std::fclose(file);file=nullptr;changes.pause();}
        return true; // Recording limits never close the game.
    }
};
inline Trace trace;
inline void directInput(unsigned actions){trace.direct(actions);}
}
