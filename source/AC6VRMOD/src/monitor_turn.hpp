#pragma once
// For measurements only: the monitor of an earlier version and the one of this version, in turn in one run.
//
// AC6VR_MONITOR_TURN
//   a:<file>   three seconds each, the earlier one first; "variant" in the tables of frame_cost.hpp is 1 with this version's
//   1:<file>   the earlier one all the time, to compare pictures
// The file holds the shader text of that version (its monitorShader): build/tmp/ws-corehide/tools/monitor_text.py writes it.
// It takes the place of this version's text in the whole cabin shader, so nothing of the new form is drawn or paid for.
// Without the variable nothing is read, compiled or drawn.
#include <windows.h>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>

namespace ac6 {
struct MonitorTurn {
    static constexpr std::uint64_t period=3000;
    std::string text;
    bool turns{},ready{},earlier{};
    // "a:<file>" or "1:<file>". The file is not opened here.
    [[nodiscard]] static std::wstring wish(const wchar_t* v,bool& turns){
        turns=v && v[0]==L'a';
        return v && (turns || v[0]==L'1') && v[1]==L':'?std::wstring(v+2):std::wstring();
    }
    bool open(){
        wchar_t v[MAX_PATH+8]{};
        const auto n=GetEnvironmentVariableW(L"AC6VR_MONITOR_TURN",v,unsigned(std::size(v)));
        if(!n || n>=std::size(v)) return false;
        std::ifstream in(wish(v,turns),std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(in),{});
        return text.find("float4 monitorPicture(")!=std::string::npos;
    }
    // The text of this version replaced by the earlier one. Empty: it is not there.
    [[nodiscard]] std::string in(std::string whole,const std::string& own) const {
        const auto at=own.empty()?std::string::npos:whole.find(own);
        return at==std::string::npos?std::string():whole.replace(at,own.size(),text);
    }
    // Before the first eye of a frame, so both eyes show the same. held: never now, the monitor is coming up. True: it changed.
    bool step(std::uint64_t milliseconds,bool held){
        const bool now=ready && !held && (!turns || milliseconds/period%2==0);
        if(now==earlier) return false;
        earlier=now;
        return true;
    }
};
} // namespace ac6
