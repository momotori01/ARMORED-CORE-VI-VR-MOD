#pragma once
#include "cockpit_sparks.hpp"
#include <algorithm>

namespace ac6 {
// How badly the monitor picture is disturbed, from the same decision as the
// sparks and the radio noise (CockpitSparks::State). What counts as a heavy hit
// is VoiceDamage::Config::lossPercent alone; how long it lasts is burstNs there.
// Advance once per presentation; the drawing side uses level as it is.
class CabinGlitch {
public:
    using Time=CockpitSparks::Time;
    using Mode=CockpitSparks::Mode;
    struct Value {
        float level{};   // 0 undisturbed .. 1
        Time since{};    // start of this disturbance, never later than now
        unsigned seed{}; // one more for every new disturbance, never set back
    };
    struct Config {
        Time burstNs=VoiceDamage::Config{}.burstNs;
        float stagger=.30f; // at least this while the AC is staggered
        float tail=.25f;    // at least this at the last small hit of a burst
        float jump=.10f;    // a hit is a new disturbance if it exceeds the level by this
        Time weakNs=200'000'000;
        Time firstNs=1'500'000'000,firstSpreadNs=2'500'000'000; // after AP turned low
        Time gapNs=4'000'000'000,gapSpreadNs=5'000'000'000;     // between weak ones
        float weak=.15f,weakSpread=.10f;
    };
    CabinGlitch()=default;
    explicit CabinGlitch(Config c):config(c){}
    // Ends the disturbance. The seed goes on, so a later one is always new.
    void clear() noexcept {peak=0;began=since=nextWeak=0;handled=0;staggered=low=false;}
    Value step(const CockpitSparks::State& s,Time now) noexcept {
        if(s.mode==Mode::Surge) return surge(s,now);
        if(s.mode==Mode::LowAP) return weak(now);
        // Undisturbed, paused, unknown, or shut down (blackout and the
        // emergency camera take over).
        clear();
        return {0,0,seed};
    }
private:
    Config config{};
    float peak{};
    Time began{},since{},nextWeak{},handled{};
    unsigned seed{};
    bool staggered{},low{};

    // 1 at the start, falling smoothly to 0 after span.
    static float fade(Time age,Time span) noexcept {
        const float x=1-float(double(std::clamp<Time>(age,0,span))/double(span));
        return x*x;
    }
    float share(unsigned salt) const noexcept { // 0..1 from the seed, repeatable
        unsigned h=(seed*2+salt)*2654435761u;
        h^=h>>15;h*=2246822519u;h^=h>>13;
        return float(h>>8)/float(1u<<24);
    }
    void start(float strength,Time at,Time now) noexcept {peak=strength;began=at;since=now;++seed;}
    Value surge(const CockpitSparks::State& s,Time now) noexcept {
        if(low){peak=0;low=false;}
        float level=peak*fade(now-began,config.burstNs);
        if(s.radio.staggered && !staggered){
            start(1,now,now);
            level=1;
        }
        staggered=s.radio.staggered;
        if(s.radio.heavy && s.hit.timeNs!=handled){
            handled=s.hit.timeNs;
            const float strength=std::min(s.hit.size,1.f);
            if(strength>level+config.jump){
                start(strength,s.hit.timeNs,now);
                level=strength*fade(now-began,config.burstNs);
            }
        }
        // Gunfire that keeps the burst alive keeps a low noise, not the full one.
        if(s.radio.heavy) level=std::max(level,config.tail*fade(now-s.hit.timeNs,config.burstNs));
        if(staggered) level=std::max(level,config.stagger);
        return {std::clamp(level,0.f,1.f),since,seed};
    }
    Value weak(Time now) noexcept {
        if(!low){
            clear();
            low=true;
            nextWeak=now+config.firstNs+Time(share(0)*double(config.firstSpreadNs));
        }
        if(now>=nextWeak){
            start(0,now,now);
            peak=config.weak+config.weakSpread*share(1);
            nextWeak=now+config.gapNs+Time(share(0)*double(config.gapSpreadNs));
        }
        const float x=float(double(now-began)/double(config.weakNs));
        if(peak<=0 || x>=1) return {0,0,seed};
        return {peak*(1-x*x),since,seed};
    }
};
} // namespace ac6
