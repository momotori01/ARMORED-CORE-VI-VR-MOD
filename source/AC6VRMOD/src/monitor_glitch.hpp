#pragma once
#include "monitor_seams.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ac6 {
// What the monitor pass (monitor.hpp) needs of a heavy hit. One value for both
// eyes. The strength over time comes from CabinDamage; this only makes it safe.
struct MonitorGlitch {
    float level{};    // 0 = undisturbed .. 1
    float seconds{};  // since the hit
    unsigned seed{};  // changes with every hit
    static constexpr float longest=600; // keeps the shader's clock exact
    // Clocks in ns of the display time.
    static MonitorGlitch at(float level,std::int64_t now,std::int64_t since,unsigned seed,float gain=1) noexcept {
        if(!std::isfinite(level) || !std::isfinite(gain) || level<=0 || gain<=0 ||
           now<=0 || since<=0 || since>now) return {};
        const float age=float(double(now-since)*1e-9);
        if(age>=longest) return {};
        return {std::min(level*gain,1.f),age,seed%1024u};
    }
};
// AC6VR_MONITOR_GLITCH: 0 off, 1 weak, 2 normal.
// AC6VR_PANEL_LINES: how the monitor is divided. c by the core (MonitorSeams),
// the default, also for anything else. 0 the same on every core; 1, 2, 3 also
// the same on every core, with thin, normal and thick lines.
// AC6VR_PANEL_WIDTH: percent of the width of every line, 50..200.
struct MonitorSettings {
    float gain{1};
    unsigned seams{};     // 0 the width of the row, 1..3 one for all
    bool byCore{true};
    unsigned width{100};  // percent
    static MonitorSettings parse(const wchar_t* glitch,const wchar_t* lines,const wchar_t* wide=nullptr) noexcept {
        const auto one=[](const wchar_t* s){return s && s[0] && !s[1]?s[0]:L' ';};
        MonitorSettings s;
        if(const auto g=one(glitch);g==L'0' || g==L'1') s.gain=(g-L'0')*.45f;
        const auto l=one(lines);
        if(l>=L'0' && l<=L'3'){s.seams=unsigned(l-L'0');s.byCore=false;}
        unsigned percent=0;
        for(const wchar_t* c=wide;c && *c;++c){
            if(*c<L'0' || *c>L'9' || percent>200){percent=0;break;}
            percent=percent*10+unsigned(*c-L'0');
        }
        if(percent>=50 && percent<=200) s.width=percent;
        return s;
    }
    // From the environment; `variable` is GetEnvironmentVariableW. The headset
    // and the garage pictures without one (MockHeadset) both read it here.
    template<class F> static MonitorSettings from(F&& variable){
        wchar_t disturb[3]{},lines[3]{},width[8]{};
        if(variable(L"AC6VR_MONITOR_GLITCH",disturb,3)>=3) disturb[0]=0;
        if(variable(L"AC6VR_PANEL_LINES",lines,3)>=3) lines[0]=0;
        if(variable(L"AC6VR_PANEL_WIDTH",width,8)>=8) width[0]=0;
        return parse(disturb,lines,width);
    }
    // For the shader (seamsOf): the row of MonitorSeams, and how it is drawn.
    // Below 2^24, so exact as a float.
    unsigned style(unsigned core) const noexcept {
        return (byCore?MonitorSeams::index(core):0)+32*seams+(width==100?0:256*width);
    }
};
} // namespace ac6
