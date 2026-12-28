#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace ac6 {
// REBOOT STANDBY of one shut-down AC. A friendly AC that is not down has to
// come within `radius` of the stopped machine and stay within `leave` of it for
// `dwell` in total. Farther away the meter drains at the same rate; it is not
// cleared at once. Between the two edges nothing changes, so that an AC which
// stands on one of them does not switch the display to and fro.
// READY latches until the shutdown number changes (restart or a new down).
//
// Pure logic. The caller supplies a local, verified distance in metres from
// its own simulation (the host for the authoritative copy, each cockpit for
// its own display). Never take a distance or a READY flag from a packet.
class RebootStandby {
public:
    using Id=std::uint64_t;
    using Time=std::int64_t; // ns
    // From the feet of one AC to those of the other, the height too. A friend has to come right up to the one who is down: that is
    // wanted. The bodies keep them 7.8 m apart on level ground (measured, whatever the legs are), so with 10 there may be 6 m
    // between their feet.
    static constexpr float radius=10.f;                // "a few metres" around a 9 m AC
    static constexpr float leave=12.f;                 // and out again only here
    static constexpr Time dwell=5'000'000'000;         // 0 -> 100 % (the user, 12-27; 10 s until 42w)
    static constexpr Time maxStep=200'000'000;         // a gap never counts as presence
    struct Ally { Id pilot{}; float distance{}; };
    struct View {
        bool active{};   // a shutdown is being tracked
        bool inRange{};  // a helper is near this step (radius, leave)
        bool ready{};    // REBOOT READY, latched
        float progress{};// 0..1
        Id rescuer{};    // the ally whose presence completed the meter
        unsigned percent() const {return unsigned(std::clamp(progress,0.f,1.f)*100.f);}
    };

    void reset(){*this=RebootStandby{};}
    // `shutdown` is the current, confirmed shutdown number of this pilot, or
    // 0 while it is running. `nearest` is the closest ally that is not down.
    View step(Time now,Id shutdown,const std::optional<Ally>& nearest){
        if(!shutdown || now<=0){reset();return {};}
        if(shutdown!=current){
            reset();
            current=shutdown;
            last=now;
        }
        Time dt=now>last?std::min(now-last,maxStep):0;
        last=std::max(last,now);
        const bool helped=nearest && nearest->pilot && std::isfinite(nearest->distance) &&
                        nearest->distance>=0 && nearest->distance<=(near_?leave:radius);
        near_=helped; // no ally, or one that is down: out at once
        if(!latched){
            filled=helped?std::min(dwell,filled+dt):std::max<Time>(0,filled-dt);
            if(helped) helper=nearest->pilot;
            if(filled>=dwell){latched=true;rescuer=helper;}
        }
        View v;
        v.active=true;
        v.inRange=helped;
        v.ready=latched;
        v.progress=latched?1.f:float(double(filled)/double(dwell));
        v.rescuer=latched?rescuer:0;
        return v;
    }
private:
    Id current{},helper{},rescuer{};
    Time last{},filled{};
    bool latched{},near_{};
};
} // namespace ac6
