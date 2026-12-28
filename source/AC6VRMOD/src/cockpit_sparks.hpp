#pragma once
#include "cockpit_spark_mounts.hpp"
#include "voice_damage.hpp"
#include <optional>

namespace ac6 {
// One instance per local cockpit. Advance once per presentation, not per eye.
// Return the same VoiceDamage decision to the radio even with no FX provider.
class CockpitSparks {
public:
    using Time=std::int64_t;
    using Id=std::uint64_t;
    using Health=VoiceDamage::Sample;
    enum class Mode { Off, LowAP, Surge, Shutdown };
    struct Frame {
        Time nowNs{};
        Id sortie{},localActor{};
        std::optional<Health> health;
        bool active{}; // Trusted gameplay, not paused, starting or in cinema.
        bool down{};   // Confirmed local shutdown, never inferred from AP.
    };
    struct State {
        VoiceDamage::Effect radio{};
        VoiceDamage::Hit hit{}; // Set while radio.heavy.
        bool red{};
        Mode mode{Mode::Off};
        bool emitted{};
    };
    struct Cue {
        Time nowNs;
        Id sortie,localActor;
        Mode mode;
        CockpitSparkMounts::Mount mount;
        bool first{};   // the one that opens this mode
        bool again{};   // a smaller one right after the last, on the same spot
        Time sinceNs{}; // how long this mode has been on
        // Where it really was, for the sound: the lines of the monitor lie elsewhere on every core.
        bool placed{};
        CockpitSparkMounts::Point from{};
    };
    // Game-owned effect boundary. Only a provider with a positively identified
    // live AC6 cable-discharge event and a valid seat-space attachment may
    // report ready. A PS name, shader creation, or a replay is insufficient.
    // The provider owns attachment transforms and native instance lifetime.
    // It must support immediate cancellation and never emit once per eye.
    struct Native {
        virtual bool cableReady(Id sortie,Id localActor,Mode mode) const noexcept=0;
        virtual bool trigger(const Cue&) noexcept=0;
        virtual void stop() noexcept=0;
        virtual ~Native()=default;
    };
    // Provisional visual cadence only. The noisy interval belongs to VC.
    struct Config {
        VoiceDamage::Config voice{};
        // The pause after a volley, picked anew every time: nothing in a broken
        // machine keeps time. A volley is one crack, or two or three.
        struct Pause { Time shortest,longest; float more; }; // more: how often another crack follows
        static constexpr Time ms=1'000'000;
        Pause low{2000*ms,4000*ms,.35f},surge{340*ms,600*ms,0},
              falls{130*ms,270*ms,0},     // it goes down: everything at once
              dark{1100*ms,1700*ms,.45f},   // the cabin is dark
              waking{2300*ms,3600*ms,.20f}, // the lamps of the switches come back (EmergencyCamera::wakes): two or three volleys, elsewhere
              wreck{3200*ms,7000*ms,.35f};
        Time fallsNs=1150*ms,wakingNs=2500*ms,darkNs=11000*ms;
        // It has gone quiet when the emergency supply comes on (EmergencyCamera::delay): that light is to be seen alone.
        Time hushNs=9100*ms,hushEndNs=12500*ms;
        const Pause& pause(Mode m,Time since) const noexcept {
            return m==Mode::Surge?surge:m!=Mode::Shutdown?low:since<fallsNs?falls:since<wakingNs?dark:since<darkNs?waking:wreck;
        }
    };

    CockpitSparks()=default;
    explicit CockpitSparks(Config cfg):config(cfg),damage(cfg.voice){}
    CockpitSparks(const CockpitSparks&)=delete;
    CockpitSparks& operator=(const CockpitSparks&)=delete;
    ~CockpitSparks(){detach();}

    // Provider must outlive this binding. Detach before game resources retire.
    template<class Vertex>
    bool attach(Native& provider,std::span<const Vertex> originalCab03) noexcept {
        detach();
        if(!CockpitSparkMounts::matches(originalCab03)) return false;
        native=&provider;
        return true;
    }
    void detach() noexcept { stop(); native=nullptr; }
    void reset() noexcept {
        clear();
        frameNs=0;
        barrier=0;
    }
    State step(const Frame& f) noexcept {
        // A repeated presentation cannot trigger twice. A late frame cannot
        // make a previous event current again.
        if(f.nowNs<frameNs || f.nowNs<=0) return {};
        if(f.nowNs==frameNs){
            if(f.active && f.localActor==actor && f.sortie==sortie) return cached;
            return {};
        }
        if(actor && (f.sortie!=sortie || f.localActor!=actor)) barrier=frameNs;
        frameNs=f.nowNs;
        if(!f.active || !f.sortie || !f.localActor){
            clear();
            barrier=f.nowNs;
            return {};
        }
        if(f.sortie!=sortie || f.localActor!=actor){
            clear();
            sortie=f.sortie;
            actor=f.localActor;
            dice=(0x6ac60001u^unsigned(f.nowNs>>16))*0x9e3779b9u|1u; // no two sorties alike
        }
        State s{};
        if(f.down){
            damage.reset();
            last={};
            barrier=f.nowNs;
            s.mode=Mode::Shutdown;
        }else{
            if(!f.health || !accept(*f.health)){
                clear();
                barrier=f.nowNs;
                return {};
            }
            s.radio=damage.at(f.nowNs);
            if(s.radio.heavy) s.hit=damage.latest();
            s.red=5LL*last.ap<=last.maxAp;
            if(s.radio.heavy || s.radio.staggered) s.mode=Mode::Surge;
            else if(s.red) s.mode=Mode::LowAP;
        }
        cached=s; // Duplicate eye receives state, never another trigger.
        if(s.mode!=playing) stop();
        if(s.mode==Mode::Off || !native) return s;
        if(!native->cableReady(sortie,actor,s.mode)){
            stop();
            return s;
        }
        const bool first=playing!=s.mode;
        if(first) modeNs=f.nowNs;
        else if(f.nowNs<dueNs) return s;
        const Time since=f.nowNs-modeNs;
        const bool again=!first && volley>0;
        if(!again) place(s.mode==Mode::Shutdown && since>=config.wakingNs && since<config.darkNs);
        const auto& sites=CockpitSparkMounts::sites;
        // No catch-up bursts after dropped presentations. A rejected cue
        // cannot be replaced with a fabricated particle or another effect.
        if(!native->trigger({f.nowNs,sortie,actor,s.mode,sites[next],first,again,since})){
            stop();
            return s;
        }
        playing=s.mode;
        const auto& pause=config.pause(s.mode,since);
        if(volley>1 || chance()>=pause.more){
            volley=0;
            dueNs=f.nowNs+pause.shortest+Time(double(pause.longest-pause.shortest)*chance());
        }else{
            ++volley;
            dueNs=f.nowNs+Time((70+110*chance())*1e6);
        }
        if(s.mode==Mode::Shutdown && dueNs-modeNs>=config.hushNs && dueNs-modeNs<config.hushEndNs){
            volley=0;
            dueNs=modeNs+config.hushEndNs+Time(1.5e9*chance());
        }
        s.emitted=true;
        return s;
    }
private:
    Config config{};
    VoiceDamage damage{};
    Native* native{};
    Mode playing{Mode::Off};
    Health last{};
    State cached{};
    Id sortie{},actor{};
    Time frameNs{},dueNs{},barrier{},modeNs{};
    std::size_t next{};
    bool placed{};
    int others=1; // places since the last one ahead
    int volley{};
    std::uint32_t dice{0x6ac60001};

    float chance() noexcept {
        dice^=dice<<13;dice^=dice>>17;dice^=dice<<5;
        return float(dice>>8)/16777216.f;
    }
    // All round the pilot: never the same part of the cabin twice running, ahead at most every third time, and rather on the
    // other side than on the same. `clear`: not beside the start-up switches.
    void place(bool clear) noexcept {
        using M=CockpitSparkMounts;
        const auto& was=M::sites[next];
        const bool ahead=others>=2 && chance()<.5f;
        std::array<float,M::sites.size()> weight{};
        float all=0;
        for(std::size_t i=0;i<weight.size();++i){
            const auto& m=M::sites[i];
            if(clear && (m.site==M::Site::SideGap || m.site==M::Site::MonitorFoot || m.site==M::Site::Footwell)) continue;
            if(M::ahead(m.site)!=ahead || (placed && M::zone(m.site)==M::zone(was.site))) continue;
            weight[i]=M::often(m.site)*(placed && m.pos.x*was.pos.x>0?.35f:1.f);
            all+=weight[i];
        }
        float at=chance()*all;
        for(std::size_t i=0;i<weight.size();++i) if(weight[i]>0){
            next=i;
            if((at-=weight[i])<0) break;
        }
        placed=true;
        others=ahead?0:others+1;
    }

    void stop() noexcept {
        if(native && playing!=Mode::Off) native->stop();
        playing=Mode::Off;
        dueNs=0;
        volley=0;
    }
    void clear() noexcept {
        stop();
        damage.reset();
        last={};
        cached={};
        sortie=actor=0;
        next=0;
        placed=false;
        others=1;
    }
    bool accept(const Health& h) noexcept {
        if(h.actorId!=actor || h.ap<=0 || h.ap>h.maxAp || h.timeNs<=barrier ||
           h.timeNs>frameNs || frameNs-h.timeNs>=config.voice.freshnessNs ||
           h.timeNs<last.timeNs) return false;
        if(h.timeNs==last.timeNs)
            return h.ap==last.ap && h.maxAp==last.maxAp && h.acsStaggered==last.acsStaggered;
        if(last.timeNs && (last.maxAp!=h.maxAp || h.timeNs-last.timeNs>=config.voice.freshnessNs))
            stop();
        if(!damage.submit(h)) return false;
        last=h;
        return true;
    }
};
} // namespace ac6
