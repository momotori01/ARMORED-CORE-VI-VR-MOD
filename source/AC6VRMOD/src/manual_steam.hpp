#pragma once
#include "manual_menu.hpp"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <share.h>
#include <string>

// Present only. Read the game's already active configuration, never dispatch
// callbacks, advance Steam's frame, select an action set, or open a device.
namespace ac6::menu::steam {
using Handle=uint64_t;
// SteamInput006 flat Windows x64 ABI. One-byte flags so unexpected values
// can be rejected without first converting an invalid bool representation.
// public/steam/isteaminput.h (pack 1), steam_api_flat.h, and
// https://partner.steamgames.com/doc/api/ISteamInput
#pragma pack(push,1)
struct Digital { uint8_t state,active; };
struct Analog { int32_t mode; float x,y; uint8_t active; };
#pragma pack(pop)
static_assert(sizeof(Digital)==2 && offsetof(Digital,active)==1 && alignof(Analog)==1 &&
              sizeof(Analog)==13 && offsetof(Analog,x)==4 && offsetof(Analog,y)==8 && offsetof(Analog,active)==12);
inline constexpr const char* actions[]={
    "pad_r_thumb","pad_l_thumb","pad_r_shoulder","pad_l_shoulder",
    "pad_r_down","pad_r_right","pad_r_left","pad_r_up",
    "pad_l_up","pad_l_down","pad_l_left","pad_l_right","pad_c_right","pad_c_left"
};
enum Status : unsigned {
    Ok,Partial,NoModule,Unsupported,NoPipe,WrongApp,NoInput,NoSet,NoDevice,
    OtherSet,Ambiguous,NoAction,Inactive,Invalid,OtherMode,StatusCount
};
inline constexpr const char* reasons[]={
    "ok","partial","no_module","unsupported_api","no_pipe","wrong_app","no_input",
    "no_fnr_controls","no_device","other_set","multiple_active","missing_action",
    "inactive","invalid_data","other_mode"
};
static_assert(std::size(reasons)==StatusCount);
struct Sample {
    Analog sticks[2]{};
    Digital buttons[std::size(actions)]{};
};
struct Api {
    HMODULE module{};
    int32_t (*pipe)(){};
    void* (*utils)(){};
    uint32_t (*app)(void*){};
    void* (*input)(){};
    int (*connected)(void*,Handle*){};
    Handle (*set)(void*,const char*){};
    Handle (*current)(void*,Handle){};
    Handle (*digital)(void*,const char*){};
    Handle (*analog)(void*,const char*){};
    Digital (*button)(void*,Handle,Handle){};
    Analog (*stick)(void*,Handle,Handle){};
    // Cache action names only for the current interface and action set.
    // Controller handles are local to a single read.
    struct Actions {
        void* owner{};
        Handle target{},axes[2]{},keys[std::size(actions)]{};
    } ids{};

    template<class Resolve>
    Status bind(HMODULE loaded,Resolve resolve){
        if(!loaded){module=nullptr;ids={};return NoModule;}
#if !defined(_M_X64) || !defined(_MSC_VER)
        return Unsupported;
#else
        if(module==loaded) return Ok;
        module=nullptr;
        ids={};
        auto find=[&](const char* name,auto& fn){
            auto proc=resolve(loaded,name);
            static_assert(sizeof(proc)==sizeof(fn));
            std::memcpy(&fn,&proc,sizeof(fn));
            return proc!=nullptr;
        };
        if(!find("SteamAPI_GetHSteamPipe",pipe) ||
           !find("SteamAPI_SteamUtils_v010",utils) ||
           !find("SteamAPI_ISteamUtils_GetAppID",app) ||
           !find("SteamAPI_SteamInput_v006",input) ||
           !find("SteamAPI_ISteamInput_GetConnectedControllers",connected) ||
           !find("SteamAPI_ISteamInput_GetActionSetHandle",set) ||
           !find("SteamAPI_ISteamInput_GetCurrentActionSet",current) ||
           !find("SteamAPI_ISteamInput_GetDigitalActionHandle",digital) ||
           !find("SteamAPI_ISteamInput_GetAnalogActionHandle",analog) ||
           !find("SteamAPI_ISteamInput_GetDigitalActionData",button) ||
           !find("SteamAPI_ISteamInput_GetAnalogActionData",stick)) return Unsupported;
        module=loaded;
        return Ok;
#endif
    }
    Status poll(Sample& out){
        auto status=bind(GetModuleHandleW(L"steam_api64.dll"),GetProcAddress);
        return status==Ok?read(out):status;
    }
    Status read(Sample& out) {
        out={};
        if(!module) return NoModule;
        if(pipe()<=0){ids={};return NoPipe;}
        auto u=utils();
        if(!u || app(u)!=1888160){ids={};return WrongApp;}
        auto in=input();
        if(!in){ids={};return NoInput;}
        const auto target=set(in,"fnr_controls");
        if(!target){ids={};return NoSet;}
        if(in!=ids.owner || target!=ids.target) ids=Actions{in,target};
        Handle devices[16]{},device=0;
        int n=connected(in,devices);
        if(n<0 || n>16) return Invalid;
        if(!n) return NoDevice;
        for(int i=0;i<n;++i){
            if(!devices[i] || current(in,devices[i])!=target) continue;
            if(device) return Ambiguous;
            device=devices[i];
        }
        if(!device) return OtherSet;
        Sample value{};
        unsigned valid=0;
        bool missing=false,otherMode=false;
        for(unsigned i=0;i<2;++i){
            auto& h=ids.axes[i];
            if(!h) h=analog(in,i?"right_analog_controls":"left_analog_controls");
            if(!h){missing=true;continue;}
            auto a=stick(in,device,h);
            if(a.active>1) return Invalid;
            if(!a.active) continue;
            // Even a small mouse delta can look like a normalized axis.
            constexpr int joystickMove=6;
            if(a.mode!=joystickMove){otherMode=true;continue;}
            if(!std::isfinite(a.x) || !std::isfinite(a.y) ||
               std::abs(a.x)>1.001f || std::abs(a.y)>1.001f) return Invalid;
            value.sticks[i]=a;
            ++valid;
        }
        for(unsigned i=0;i<std::size(actions);++i){
            auto& h=ids.keys[i];
            if(!h) h=digital(in,actions[i]);
            if(!h){missing=true;continue;}
            auto b=button(in,device,h);
            if(b.active>1 || b.state>1) return Invalid;
            if(!b.active) continue;
            value.buttons[i]=b;
            ++valid;
        }
        if(!valid) return otherMode?OtherMode:(missing?NoAction:Inactive);
        if(current(in,device)!=target) return OtherSet;
        out=value;
        if(otherMode) return OtherMode;
        if(missing) return NoAction;
        return valid==2+std::size(actions)?Ok:Partial;
    }
};

struct Frame {
    unsigned core,origin;
    uint64_t ms,phaseStart;
    int64_t qpc;
    bool combat;
    bool eligible(uint64_t elapsed) const {
        return core>=origin && qpc>0 && ms>=phaseStart && elapsed>=ms &&
            elapsed-phaseStart<(combat?CombatLog::duration:Changes::duration);
    }
};
struct Recorder {
    FILE* file{};
    unsigned counts[StatusCount]{},rows{};
    uint64_t lastFlush{};
    bool combat{},closed{},created{},failed{};
    static constexpr char header[]="frame\tms\tqpc\tcoreFrame\tphase\tphase_ms\tstatus\tLX\tLY\tRX\tRY"
        "\tR3\tL3\tRB\tLB\tA\tB\tX\tY\tup\tdown\tleft\tright\tstart\tback\n";
    bool write(const Frame& f,Status status,const Sample& s){
        char line[512];
        char* p=line;
        auto field=[&](auto value,bool valid=true){
            if(valid) p=std::to_chars(p,line+sizeof(line),value).ptr;
            *p++='\t';
        };
        auto word=[&](const char* value){
            while(*value) *p++=*value++;
            *p++='\t';
        };
        field(f.core-f.origin);field(f.ms);field(f.qpc);field(f.core);
        word(combat?"combat":"menu");field(f.ms-f.phaseStart);word(reasons[status]);
        for(auto a:s.sticks){field(a.x,a.active!=0);field(a.y,a.active!=0);}
        for(auto b:s.buttons) field(unsigned(b.state),b.active!=0);
        p[-1]='\n';
        const size_t bytes=size_t(p-line);
        if(std::fwrite(line,1,bytes,file)!=bytes) return false;
        if(!rows || (rows+1)%8==0 || f.ms-lastFlush>=500){
            lastFlush=f.ms;
            return std::fflush(file)==0;
        }
        return true;
    }
    template<class Report>
    void stop(Report report){
        if(closed) return;
        closed=true;
        if(file && std::fclose(file)!=0) failed=true;
        file=nullptr;
        report(*this);
    }
    template<class Poll,class Allowed,class Report>
    void tick(const std::wstring& folder,const Frame& f,Poll poll,Allowed allowed,Report report){
        if(failed || folder.empty() || (combat && !f.combat)) return;
        if(!combat && f.combat){
            stop(report);
            if(failed) return;
            combat=true;closed=false;rows=0;
            for(auto& n:counts) n=0;
        }
        if(closed) return;
        if(!f.eligible(f.ms) || rows>=(combat?CombatLog::limit:131072u)){
            stop(report);return;
        }
        if(!allowed()) return;
        if(!file){
            try {file=_wfsopen((folder+L"manual-steam.tsv").c_str(),created?L"ab":L"wbx",_SH_DENYWR);}
            catch(...){file=nullptr;}
            if(!file || (!created && std::fputs(header,file)<0)){
                failed=true;stop(report);return;
            }
            created=true;
        }
        if(!allowed()) return;
        Sample s{};
        const auto status=poll(s);
        if(!allowed()) return; // Never commit a sample crossing a focus/deadline boundary.
        ++counts[status];
        if(!write(f,status,s)){failed=true;stop(report);return;}
        ++rows;
        if(rows==1 || (status>Partial && counts[status]==1)) report(*this);
    }
};
} // namespace ac6::menu::steam
