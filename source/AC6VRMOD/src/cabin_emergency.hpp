#pragma once
#include "radio_down.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <utility>

namespace ac6 {
// The cabin has no power, and its circuits come back: the lamps of the eight start-up switches (0..4 on the left panel, 5..7 on the
// right deck). The switches themselves stay up (BACKLOG 146). A lamp blinks red from the moment its circuit has current again, and is
// green once the AC is done with it: the red ones come in one order, the green ones in another. Both are drawn anew every time, from
// the moment of the stop: the same for both eyes and for as long as it lasts. Seconds since the stop.
// Whatever blinks does it in one beat, twice a second, as from one flasher: nine lamps with a beat each would be more than three
// flashes in a second.
struct LampsBack {
    static constexpr int lamps=8,left=5;
    static constexpr float first=3.f,last=9.7f;  // nothing before, and all of it done: shortly before the emergency supply
    static constexpr float beat=.5f,lit=.26f,comes=.12f;
    static constexpr float shortest=1.5f,longest=3.5f;      // of the red
    // COM and MUTE, one circuit in the midst of the eight, hold in the picture in which the voice is back. The beat is theirs.
    static constexpr float radioOn=float(double(RadioDown::on)*1e-9),from=radioOn-comes-9*beat;
    static_assert(from>=first && from<first+beat);
    static constexpr int radioBlinks=2;
    struct Lamp {float current{},done{};};
    Lamp lamp[lamps]{};
    int turn[lamps]{},ends[lamps]{};    // which is the n-th to blink, and which the n-th to be green
    // The red of a lamp, 0..1: before its current nothing, then the blinking, after it what a switch shows that is not up.
    float red(int k,float t) const {return t<lamp[k].current?0.f:t>=lamp[k].done?1.f:.06f+.94f*flash(t);}
    // As the shader has it: 1 green, 0..0.5 how bright the red is. `up`: its switch is.
    float shows(int k,float t,bool up) const {return up && t>=lamp[k].done?1.f:.5f*red(k,t);}
    // 0..1, dimmer while it blinks.
    static float radio(float t){
        if(t>=radioOn) return 1;
        const float to=radioOn-comes;
        if(t>=to) return ramp((t-to)/comes);
        const float in=t-(to-radioBlinks*beat);
        return in<=0?0.f:(in<beat?.42f:.66f)*flash(t);
    }
    LampsBack():LampsBack(0) {}
    explicit LampsBack(std::uint64_t seed){
        std::uint64_t state=seed;
        const auto dice=[&]{                                // splitmix64
            std::uint64_t z=(state+=0x9E3779B97F4A7C15ull);
            z=(z^(z>>30))*0xBF58476D1CE4E5B9ull;z=(z^(z>>27))*0x94D049BB133111EBull;
            return z^(z>>31);
        };
        const auto between=[&](float a,float b){return a+(b-a)*float(dice()>>40)*(1/16777216.f);};
        const auto shuffled=[&](auto& list,int n,const auto& good){  // as it is, if no draw is good
            const auto spare_=list;
            for(int tries=0;tries<200;++tries){
                for(int i=n-1;i>0;--i) std::swap(list[i],list[dice()%std::uint64_t(i+1)]);
                if(good(list)) return;
            }
            list=spare_;
        };
        // Never two neighbours of the left panel one after the other, never the right deck from one end to the other, never more than
        // two of one side in a row.
        std::array<int,left> l{2,0,3,1,4};
        std::array<int,lamps-left> r{5,7,6};
        std::array<bool,lamps> onLeft{true,false,true,true,false,true,false,true};
        shuffled(l,left,[](const auto& a){for(int i=1;i<left;++i) if(std::abs(a[i]-a[i-1])==1) return false;return true;});
        shuffled(r,lamps-left,[](const auto& a){return (a[1]>a[0])!=(a[2]>a[1]);});
        shuffled(onLeft,lamps,[](const auto& a){for(int i=2;i<lamps;++i) if(a[i]==a[i-1] && a[i]==a[i-2]) return false;return true;});
        for(int i=0,a=0,b=0;i<lamps;++i) turn[i]=onLeft[i]?l[a++]:r[b++];
        // The beats from one to the next: twice two come together, twice one beat is left out.
        std::array<int,lamps-1> gaps{1,0,1,2,0,1,2};
        for(int tries=0;tries<2000;++tries){
            shuffled(gaps,lamps-1,[](const auto& a){for(int i=1;i<lamps-1;++i) if(a[i]!=1 && a[i]==a[i-1]) return false;return true;});
            for(int i=0,n=0;i<lamps;++i){
                n+=i?gaps[i-1]:0;
                lamp[turn[i]]={from+beat*float(n),from+beat*float(n)+between(shortest,longest)};
                ends[i]=i;
            }
            std::sort(ends,ends+lamps,[&](int a,int b){return lamp[a].done<lamp[b].done;});
            if(good()) return;
        }
        // Not one draw in e^40 (tests/cabin_down.cpp has the share of good ones): in the order of the red, and in time.
        for(int i=0;i<lamps;++i){lamp[turn[i]].done=std::min(lamp[turn[i]].current+2.f+.1f*float(i),last);ends[i]=turn[i];}
    }
private:
    static float ramp(float x){x=std::clamp(x,0.f,1.f);return x*x*(3-2*x);}
    static float flash(float t){
        const float n=(t-from)/beat,in=(n-std::floor(n))*beat;
        return ramp(in/.03f)*(1-ramp((in-lit+.05f)/.05f));
    }
    bool good() const {
        const float end=lamp[ends[lamps-1]].done;
        if(end>last || end<last-.5f) return false;
        int moved=0;
        for(int i=0;i<lamps;++i){
            moved+=ends[i]!=turn[i];
            const float gap=i?lamp[ends[i]].done-lamp[ends[i-1]].done:1.f;
            if(gap<.12f || gap>1.6f) return false;
            if(i>1 && ends[i]<left && ends[i-2]<left && ends[i]-ends[i-1]==ends[i-1]-ends[i-2] && std::abs(ends[i]-ends[i-1])==1) return false;
        }
        return moved>=5;
    }
};

// REBOOT on the left panel (BACKLOG 145): in the middle of a sortie the pilot takes the power off, and the AC gets ready for its start
// by itself. Nothing of this is a shutdown: the squad, the voice and the damage know nothing of it, and the game goes on. What the
// hands hold goes nowhere meanwhile (menu_input.hpp). It ends with the starter alone, however long that takes; Cockpit ends it as well
// where no starter can be had. Its clock stands while a film or a menu of the game is up.
struct PowerCut {
    static constexpr float fills=10.f,full=LampsBack::first+fills;   // seconds; with an ally beside a downed AC it takes half as long (coop_reboot.hpp)
    bool on{};
    float seconds{};
    LampsBack back;
    void begin(std::int64_t now){*this={};on=true;back=LampsBack(std::uint64_t(now));}
    void end(){on=armed=false;seconds=0;}
    void step(float dt){if(on && dt>0) seconds+=std::min(dt,.1f);}
    bool lit() const {return on && seconds>=LampsBack::first;}        // the instrument display
    bool ready() const {return on && seconds>=full;}
    float progress() const {return std::clamp((seconds-LampsBack::first)/fills,0.f,1.f);}
    // The lamps of the cabin run down in the first moment.
    float light() const {const float x=std::clamp(1-seconds/.16f,0.f,1.f);return .999f*x*x;}
    // For a pilot without a hand in the cabin, a button or a key: only a press that begins once it is full.
    bool key(bool down,bool may){
        const bool now=may && ready(),pressed=now && armed && down;
        armed=now && !down;
        return pressed;
    }
private:
    bool armed{};
};

// Display timeline of a shut-down AC. Present thread, one step per stereo
// pair with the XR display time. `down` is the confirmed shutdown only
// (CabinDamage lamps 2 or the diagnostic preview), never an AP estimate.
//
//   down edge          -> Blackout: the picture tears and goes out, then only sparks
//   +delay (10 s)      -> Camera: the emergency supply, a coarse and pale picture
//   recovery           -> Reboot: black for rebootBlack, then a normal start
//   the squad is lost  -> Blackout again: the emergency supply goes as well, and nothing comes back before the next world
// Alone, with nobody to come and help, it stays Blackout: no camera, no current for the lamps. After lampAlone only the lamp of
// the emergency supply comes on, for the menu of the game that ends the mission.
struct EmergencyCamera {
    using Time=std::int64_t; // ns
    static constexpr Time second=1'000'000'000;
    static constexpr Time delay=RadioDown::camera; // blackout before the camera
    static constexpr Time rebootBlack=second*6/5; // black between recovery and start
    static constexpr Time lampAlone=3*second;     // blackout before the lamp of a pilot alone
    static constexpr Time menuAfter=2*second;     // from here on a menu hears the hands: not what they pressed when the AC was hit
    enum class Phase { Normal, Blackout, Camera, Reboot };
    Phase phase=Phase::Normal;
    Time since{};      // start of the current phase
    Time last{};
    Time stopped{};    // when the AC went down
    Time gone{};       // how long the voice had been down by then: the headset was off, or a film ran. 0: the two began together
    bool restartEdge{}; // one step only: begin the ordinary power-up now
    bool alone{};       // nobody who could help, as of the last step
    bool unlit{};       // the power was off already when the AC went down: there is no picture that could tear

    // During actual shutdown the panels collapse, then go dark. Do not
    // resubmit game lists for this transition. The live emergency camera
    // and the restart must have both views again, including in co-op.
    bool shareBackdrop(bool wreckDrawn) const noexcept {
        return wreckDrawn && phase==Phase::Blackout;
    }
    void reset(){*this=EmergencyCamera{};}
    bool settled() const {return (phase==Phase::Blackout || phase==Phase::Camera) && last-stopped>=menuAfter;}
    void step(Time now,bool down,bool nobody=false,bool lost=false){
        restartEdge=false;
        if(now<=0 || (last && now<last)){reset();return;}
        last=now;
        alone=nobody;
        switch(phase){
        case Phase::Normal:
            if(down) enter(Phase::Blackout,now);
            break;
        case Phase::Blackout:
            if(!down) enter(Phase::Reboot,now);
            else if(now-since>=delay && !alone) enter(Phase::Camera,now);
            break;
        case Phase::Camera:
            if(!down) enter(Phase::Reboot,now);
            else if(lost){                                      // the same shutdown: its clocks go on
                const auto was=*this;
                enter(Phase::Blackout,now);
                stopped=was.stopped;gone=was.gone;back=was.back;
                unlit=true;
            }
            break;
        case Phase::Reboot:
            if(down) enter(Phase::Blackout,now);
            else if(now-since>=rebootBlack){
                enter(Phase::Normal,now);
                restartEdge=true;
            }
            break;
        }
    }
    LampsBack back;
    // The lamp of a switch, 1 green and 0..0.5 how bright its red is, and whether it has current. Nobody near: none has.
    float lampOf(int k,Time now,bool up) const {return phase!=Phase::Blackout?up?1.f:.5f:alone?0.f:back.shows(k,seconds(now),up);}
    bool current(int k,Time now) const {return phase!=Phase::Blackout || !alone && seconds(now)>=back.lamp[k].current;}
    // The lamps of COM and MUTE, 0..1: lit as long as the voice is heard, out while it is cut, back with it. With nobody near, too.
    float radio(Time now) const {
        if(phase!=Phase::Blackout && phase!=Phase::Camera) return 1;
        const Time t=now-stopped+gone;
        if(t<RadioDown::off) return 1;
        // Not in one beat with the eight switches, there would be more than three blinks in a second: then it goes on without any.
        return RadioDown::cut(t)?gone>second/10?0:LampsBack::radio(float(double(t)*1e-9)):1;
    }
    // The emergency supply (seconds as in the picture, cabin_wreck.hpp): it
    // swells once, weakly, and fails; then it holds. 0..1.
    float supply(Time now) const {
        float t=seconds(now);
        if(phase==Phase::Reboot) return supplyRan>1.2f?std::exp(-std::max(0.f,t-.12f)/.16f):0;
        if(phase==Phase::Blackout && alone) t-=float(double(lampAlone)*1e-9);
        else if(phase!=Phase::Camera) return 0;
        if(t<=0) return 0;
        const auto hump=[](float x){return std::exp(-x*x);};
        return std::max(.62f*hump((t-.24f)/.115f),rise(.88f,1.16f,t)*(1+.16f*hump((t-1.26f)/.05f)));
    }
    // How much light the panels give off, 0..1: as they go out one after
    // another, and as they come back: the front one, then the rest.
    float intensity(Time now) const {
        const float t=seconds(now);
        if(phase==Phase::Reboot) return cameraRan>3?spare*std::max(0.f,1-t/.25f):0;
        if(phase==Phase::Blackout) return unlit?0:(1-.45f*rise(0,.25f,t))*(1-rise(.25f,.95f,t));
        return phase==Phase::Camera?spare*(.5f*rise(1.25f,1.75f,t)+.5f*rise(2.1f,3.2f,t)):0;
    }
    // Whether anything of the outside is on the panels.
    bool pictured(Time now) const {
        const float t=seconds(now);
        return phase==Phase::Blackout?!unlit && t<1.05f:phase==Phase::Camera?t>1.1f:phase==Phase::Reboot && cameraRan>1.1f && t<.36f;
    }
    // Seconds since the stop. The clock of what goes on through the phases.
    float running(Time now) const {
        return stopped && now>stopped?float(double((now-stopped)%(600*second))*1e-9):0.f;
    }
    // The cabin stays dark (shutdown lighting) for all phases but Normal.
    bool dark() const {return phase!=Phase::Normal;}
    // It stops at ten minutes: everything that comes up has long been up.
    float seconds(Time now) const {
        if(now<=since) return 0;
        return float(double(std::min(now-since,600*second))*1e-9);
    }
    static constexpr float lamp=.30f;   // the emergency lamp on that supply, against the ordinary one
    static constexpr float spare=.30f; // the emergency picture against the ordinary one
    float cameraRan{}; // seconds the emergency camera had run before Reboot
    float supplyRan{}; // and the lamp
private:
    static float rise(float a,float b,float t){const float x=std::clamp((t-a)/(b-a),0.f,1.f);return x*x*(3-2*x);}
    void enter(Phase p,Time now){
        cameraRan=phase==Phase::Camera && p==Phase::Reboot?seconds(now):0;
        supplyRan=phase==Phase::Blackout && alone && p==Phase::Reboot?seconds(now)-float(double(lampAlone)*1e-9):cameraRan;
        phase=p;since=now;unlit=false;
        if(p==Phase::Blackout){stopped=now;gone=0;back=LampsBack(std::uint64_t(now));}
    }
};

// Only where the wreck's own picture (cabin_wreck.hpp) is not to be had: the eye's image, pale and dim. It does not flicker.
// feed: x how much of it, 0..1. Linear RGB.
inline constexpr char emergencyShader[]=R"hlsl(
float4 emergencyFeed(float2 uv,float4 feed,Texture2D world,SamplerState samp,bool encoded){
    float3 c=world.SampleLevel(samp,uv,0).rgb;
    if(encoded) c=pow(saturate(c),2.2);
    c=lerp(dot(c,float3(.2126,.7152,.0722)),c,.55)*float3(1.08,.98,.85);
    return float4(c*saturate(feed.x)*.9,1);
}
)hlsl";
} // namespace ac6
