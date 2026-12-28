#pragma once
#include "pad.hpp"

namespace ac6::inspect {
// One reviewed sortie per process. No key fallback or automatic retries.
// Called under the existing pad lock, only for game-local user zero.
struct TestButton {
    enum Phase { Idle,Pending,Down,Released,Rejected } phase=Idle;
    const char* outcome="idle";
    static constexpr ULONGLONG limit=100;
    ULONGLONG requested{};
    bool arm(ULONGLONG now){
        if(phase!=Idle) return false;
        requested=now;phase=Pending;outcome="pending";
        return true;
    }
    void cancel(const char* reason="cancelled"){
        if(phase==Pending || phase==Down){phase=Rejected;outcome=reason;}
    }
    void expire(ULONGLONG now){
        if(now-requested>=limit)
            cancel(phase==Pending?"no-eligible-read":"no-release-read");
    }
    bool read(XINPUT_STATE& s,ULONGLONG now,bool focused){
        if(phase!=Pending && phase!=Down) return false;
        auto& p=s.Gamepad;
        if(now-requested>=limit) cancel(phase==Pending?"first-read-late":"release-late");
        else if(!focused) cancel("focus-lost");
        else if(p.wButtons) cancel("physical-button");
        else if(p.bLeftTrigger>XINPUT_GAMEPAD_TRIGGER_THRESHOLD ||
                p.bRightTrigger>XINPUT_GAMEPAD_TRIGGER_THRESHOLD) cancel("physical-trigger");
        else if(std::abs(int(p.sThumbLX))>7800 || std::abs(int(p.sThumbLY))>7800 ||
                std::abs(int(p.sThumbRX))>7800 || std::abs(int(p.sThumbRY))>7800) cancel("physical-stick");
        if(phase==Rejected) return false;
        p={};
        if(phase==Pending){
            phase=Down;outcome="down";
            p.wButtons=XINPUT_GAMEPAD_RIGHT_SHOULDER;
            ++s.dwPacketNumber;
        }else{
            phase=Released;outcome="released";
            s.dwPacketNumber+=2;
        }
        return true;
    }
};
} // namespace ac6::inspect
