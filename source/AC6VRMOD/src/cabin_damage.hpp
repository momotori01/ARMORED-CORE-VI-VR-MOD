#pragma once
#include "cockpit_sparks.hpp"
#include "cabin_glitch.hpp"

namespace ac6 {
// Present-thread bridge. The producer must identify the active local AC and
// the predicted display time. A model, peer id or HUD colour is not a feed.
class CabinDamage {
public:
    using Frame=CockpitSparks::Frame;
    using Time=CockpitSparks::Time;
    using Id=CockpitSparks::Id;
    struct Output {
        CockpitSparks::State event{};
        unsigned lamps{}; // 0 normal, 1 existing AP warning, 2 blackout
        bool down{};      // never inferred from AP
        bool inhibit{};   // confirmed pause or shutdown, independent of lamp visibility
        CabinGlitch::Value glitch{}; // picture noise of the monitor, same causes as event
    };
    template<class Vertex>
    bool attach(CockpitSparks::Native& provider,std::span<const Vertex> original) noexcept {
        return sparks.attach(provider,original);
    }
    void detach() noexcept {sparks.detach();}
    void reset() noexcept {
        sparks.reset();
        queued={};
        last=0;
        cached={};
        noise.clear();
        domain=0;
    }
    // Staging never triggers an effect. A cooperative frame has priority;
    // solo observations must not be used to repair missing squad telemetry.
    bool stage(const Frame& frame,Id session=0) noexcept {
        if(frame.nowNs<=last || frame.nowNs<=0 || (!session && !frame.localActor)) return false;
        if(queued && queued->frame.nowNs==frame.nowNs && (queued->session || !session)) return false;
        queued=Input{frame,session};
        return true;
    }
    Output present(Time now,bool active,Id session=0) noexcept {
        if(now<=0 || now<last) return {};
        if(now==last){
            auto duplicate=cached;
            duplicate.event.emitted=false;
            return duplicate;
        }
        last=now;
        auto input=queued;
        queued.reset();
        cached={};
        Frame f{};
        f.nowNs=now;
        const bool current=input && input->session==session &&
                           input->frame.nowNs==now && input->frame.sortie;
        cached.inhibit=current && (!input->frame.active || input->frame.down);
        if(active && current && input->frame.active){
            f=input->frame;
            // A confirmed squad shutdown can still darken the monitor without
            // an actor id. CockpitSparks refuses any unbound native effect.
            cached.down=f.down;
        }
        if(session!=domain){
            sparks.reset();
            noise.clear();
            domain=session;
        }
        cached.event=sparks.step(f);
        cached.lamps=cached.down?2u:cached.event.red?1u:0u;
        cached.glitch=noise.step(cached.event,now);
        return cached;
    }
private:
    struct Input { Frame frame; Id session; };
    std::optional<Input> queued;
    CockpitSparks sparks;
    CabinGlitch noise;
    Id domain{};
    Time last{};
    Output cached{};
};
} // namespace ac6
