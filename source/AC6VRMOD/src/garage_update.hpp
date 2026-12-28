#pragma once
#include "menu_input.hpp"
#include "pad_names.hpp"
#include <string>

namespace ac6::garageupdate {
// The game only selects the action. The session launcher owns network and disk I/O.
enum State : int { Quiet=0, Offer=1, Ready=2, Error=3, Applied=4, Download=10 };
struct Notice {
    int state{}, code{};
    bool confirm{}, yes{}, blocked{}, fallback{};
    padnames::Opens device{};
    bool operator==(const Notice&) const = default;
};
struct Frame { Notice notice; int request{}; bool take{}; };
struct Prompt {
    uint64_t last{}, done{};
    unsigned previous{};
    bool confirm{}, yes{}, release{}, focus{};
    Frame step(uint64_t now,bool garage,bool selected,bool fallback,bool lobby,bool front,unsigned keys,int state,int code) noexcept {
        using namespace menuinput;
        Frame f;
        if(!garage || code<=0 || code>99999999 || state<=0 || state>110 || (state>Applied && state<Download)) {
            focus=confirm=release=false; previous=keys; return f;
        }
        if(state==Applied) {
            if(!done) done=now+6500;
            if(now>=done) return f;
        }
        const bool active=front && !lobby && (selected || fallback) && state!=Applied;
        if(!active || now-last>350) { confirm=release=focus=false; }
        const unsigned press=active && focus ? keys & ~previous : 0;
        focus=active;previous=keys;last=now;
        const bool offer=state==Offer || state==Error;
        if(release) { release=keys!=0;f.take=true; }
        else if(confirm) {
            f.take=true;
            if(press&Back || press&128u) {confirm=false;release=true;}
            else if(press&64u || press&Accept) {
                if(yes || (press&64u)) f.request=offer?2:3;
                confirm=false;release=true;
            } else if(press&(Left|Right|Up|Down)) yes=!yes;
        } else if(press&(fallback?256u:unsigned(Accept))) {
            confirm=true;yes=false;f.take=true;
        }
        f.notice={state>=Download?Download+(state-Download)/5*5:state,code,confirm,yes,lobby,fallback};
        return f;
    }
};
inline std::wstring line(Notice n,bool ja) {
    const int v=n.code;
    std::wstring s=L"MOD "+std::to_wstring(v/10000)+L"."+std::to_wstring(v/100%100)+L"."+(v%100<10?L"0":L"")+std::to_wstring(v%100)+L"   ";
    if(n.state==Applied) return s+(ja?L"更新しました":L"Update complete");
    if(n.blocked) return s+(ja?L"更新するにはロビーを抜けてください":L"Leave the lobby to manage updates");
    const wchar_t *key=!n.fallback?L"MOD UPDATE":n.device==padnames::Opens::leftB?(ja?L"左の A / F9":L"Left A / F9"):
                       n.device==padnames::Opens::padUp?(ja?L"右パッド左 / F9":L"Right pad left / F9"):L"X / F9";
    if(n.state==Ready) return s+(ja?L"通常終了後に更新して再起動   取消：":L"Updates and restarts on normal exit. Cancel: ")+key;
    if(n.state>=Download) return s+std::to_wstring(n.state-Download)+(ja?L"%   取消：":L"%   Cancel: ")+key;
    if(n.state==Error) return s+(ja?L"ダウンロード失敗   再試行：":L"Download failed. Retry: ")+key;
    return s+(ja?L"新しいバージョンがあります   ":L"Update available   ")+key;
}
}
