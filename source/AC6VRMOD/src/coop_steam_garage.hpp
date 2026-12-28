#pragma once
#include "coop_garage_invite.hpp"
#include "coop_steam_invitation.hpp"
#include "coop_voice_feed.hpp"
#include "coop_garage_systems.hpp"

namespace ac6 {
// Same local owner as the invitation bridge and the input model. Present a
// verified card, process local input before SDK completions, then bind only
// the independently authenticated transport. Never replay a LobbyEnter_t.
template<class Bridge>
class SteamGarage final {
    using Garage=CoopGarageInvite;
    using Card=typename Bridge::Offer;
    using Phase=typename Bridge::Phase;
    Garage& ui;
    Bridge& sdk;
    std::optional<Card> card;
    Garage::Offer shown{};
    bool started{};
    bool currentCard(Phase phase) const {
        return card && phase!=Phase::Idle &&
               (started ? phase!=Phase::Offered : sdk.displaying(*card));
    }
    VoiceFeed voice;
    GarageSystems systems;
    bool missionStream{};
    std::optional<CoopMission::Attempt> audible;
    void silence(){
        audible.reset();
        voice.stop();
    }
public:
    SteamGarage(Garage& garage,Bridge& bridge,VoiceExchange& channel=voiceExchange())
        :ui(garage),sdk(bridge),voice(channel){}
    SteamGarage(const SteamGarage&)=delete;
    SteamGarage& operator=(const SteamGarage&)=delete;
    ~SteamGarage(){close();}

    bool present(Card c,CoopInvite::Entry e){
        if(card || e.room!=c.room || !sdk.displaying(c)) return false;
        Garage::Offer offer{e,c.serial,c.host,c.recipient};
        if(!ui.offer(offer)) return false;
        ui.steam=true;
        card=c;
        shown=offer;
        started=false;
        return true;
    }
    Garage::Display input(const Garage::Row::Sample& frame,Garage::Row::Key key,
                          std::optional<CoopMenu::Action> target={}){
        // The owner may have withdrawn or replaced this card between ticks.
        // Never apply the old selection to the next recipient.
        if(card && !currentCard(sdk.phase())) close();
        auto result=ui.input(frame,key,target);
        if(!card) return result;
        if(ui.current!=shown || !ui.steam){
            close();
        }else if(!started && ui.intent()==shown){
            // Only the garage's fresh, exclusive Accept edge creates intent.
            // The SDK bridge exclusively owns select/duringEnter/entered.
            if(ui.permit && sdk.accept(*card,shown.entry)) started=true;
            else close();
        }
        result.step=ui.step();
        if(!card) result.canAccept=false;
        return result;
    }
    // Single pre-dispatch call for the admitted guest's exclusive garage.
    // Use input() instead before admission. Never process the same edge twice.
    GarageSystems::Result garageInput(const Garage::Row::Sample& frame,Garage::Row::Key key,
            Garage::Action target,const CoopPrep::Catalog& own,
            const std::optional<equipment::Assembly>& installed={}){
        if(!started || ui.step()!=Garage::Step::Lobby ||
           ui.inputMode!=Garage::InputMode::Exclusive) return {};
        auto d=input(frame,key,target);
        auto result=systems.input(d,ui,ui.prep,key,target,own,installed);
        ui.issued.reset(); // including failed local reads and missing selections
        if(ui.current!=shown) close();
        return result;
    }
    // Run even when no control packet arrives, including after callbacks.
    bool refresh(){
        if(!card) return false;
        auto phase=sdk.refresh();
        if(ui.current!=shown || !ui.steam || !currentCard(phase)){
            close();
            return false;
        }
        if(ui.step()==Garage::Step::Deployed){
            auto* guest=ui.gate.guest(shown.entry);
            if(!guest || !guest->roster()){systems.reset();silence();}
        }
        return true;
    }
    bool connect(control::Route r,control::Transport& wire){
        if(!started || !refresh() || ui.intent()!=shown ||
           r.entry!=shown.entry || r.peer!=shown.host || r.local!=shown.viewer ||
           !sdk.ready(r)) return false;
        return ui.attach(r,wire);
    }
    // Only the local owner can supply an acceptance time, in XR-clock ns.
    // A duplicate, redraw, menu view or health update never renews a tick.
    template<class Lookup>
    control::Event receive(control::Route r,control::Input packet,Lookup kits,std::int64_t accepted){
        if(missionStream) return control::Event::Rejected;
        return dispatch(r,[&]{return ui.receive(r,packet,kits);},[&](control::Event event){
            if(event==control::Event::Launch){
                silence();
                voice.start(ui.gate,shown.entry,shown.viewer);
            }else if(event==control::Event::Recovery){
                if(!voice.observe(ui.gate,shown.entry,accepted)) silence();
            }
        });
    }
    // The mission owns the ordered packet stream and forwards menu frames
    // itself. Consume its result once, never pass the same bytes to ui again.
    template<class Mission,class Lookup>
    control::Event receiveMission(Mission& mission,control::Route r,control::Input packet,
                                  Lookup kits,std::int64_t accepted){
        if(!mission.boundTo(ui,r) || r.connection!=ui.lastConnection) return control::Event::Rejected;
        return dispatch(r,[&]{return mission.receive(r,packet,kits);},[&](control::Event event){
            if(event==control::Event::Rejected) return;
            missionStream=true;
            auto active=mission.playing();
            systems.transition(event,ui.prep,active);
            if(active && event==control::Event::Recovery){
                if(auto* g=ui.gate.guest(shown.entry)) systems.recovery(ui.prep,*g,accepted);
                else systems.reset();
            }
            if(active!=audible) silence();
            // Never re-date a Recovery that arrived during local loading.
            // The first fresh status of this attempt establishes the lease.
            if(!active || event!=control::Event::Recovery) return;
            if(!audible && !voice.start(ui.gate,shown.entry,shown.viewer)) return;
            if(voice.observe(ui.gate,shown.entry,accepted)) audible=active;
            else silence();
        });
    }
    // Simulation tick, including load failure, abort and terminal step
    // with no network traffic. A stale route cannot silence a new session.
    template<class Mission>
    bool refreshMission(Mission& mission,control::Route r){
        if(!mission.boundTo(ui,r) || r.entry!=shown.entry ||
           r.connection!=ui.lastConnection) return false;
        // Another SDK callback may already have closed this same card.
        // Still retire its replay and its deferred packet exactly once.
        if(!card){mission.close(r);return false;}
        if(!missionStream) return false;
        if(!refresh()){mission.close(r);return false;}
        mission.refreshBinding();
        auto playing=mission.playing();
        systems.transition(control::Event::Rejected,ui.prep,playing);
        if(audible && playing!=audible) silence();
        return true;
    }
    // An independently observed, successful local load is required. Bind
    // before the next Recovery. Never promote an earlier loading status.
    bool bindSystems(CoopMissionLaunch& mission,const GarageSystems::Loaded& local,
                     actor_identity::Revision current,armtrace::Exchange& channel=armtrace::armExchange()){
        if(!refreshMission(mission,local.load.origin) || mission.playing()!=local.load.attempt) return false;
        auto* g=ui.gate.guest(shown.entry);
        return g && systems.bind(local,ui.prep,*g,current,channel);
    }
    // Consume the submitted pair on its simulation owner. Never take
    // caller-provided hand poses or retime a stale display sample.
    CoopSeatRestart::Result restartSeat(CoopMissionLaunch& mission,actor_identity::Revision now,
            const CoopSeatRestart::Frame& frame){
        const auto& load=frame.load;
        if(!refreshMission(mission,load.origin) || mission.playing()!=load.attempt ||
           !systems.bound || systems.bound->load!=load) return {};
        auto* g=ui.gate.guest(shown.entry);
        CoopSeatRestart::Result result;
        if(!g || !systems.visit(load,*g,now.ticket,[&](const auto&,auto&,auto& signals,const auto& member){
            CoopInvite::Id serialNumber{};
            auto pair=signals.takeRestart(now.ticket,serialNumber);
            if(pair && (pair->lease!=voice.lease || !voice.channel.valid(pair->lease))) pair.reset();
            result=systems.bound->restart.sample(now,frame,member,pair,serialNumber,mission);
        })) return {};
        return result;
    }
    template<class Use>
    bool withSystems(CoopMissionLaunch& mission,const CoopMissionLaunch::Load& load,
                     std::int64_t now,Use use){
        if(!refreshMission(mission,load.origin) || mission.playing()!=load.attempt) return false;
        auto* g=ui.gate.guest(shown.entry);
        return g && systems.visit(load,*g,now,use);
    }
private:
    template<class Receive,class Observe>
    control::Event dispatch(control::Route r,Receive receiveOnce,Observe observe){
        using Event=control::Event;
        if(!started || r.entry!=shown.entry || !refresh()) return Event::Rejected;
        auto event=receiveOnce();
        if(ui.current!=shown){close();return Event::Rejected;}
        observe(event);
        if(event==Event::Garage || ui.step()!=Garage::Step::Deployed) silence();
        return event;
    }
public:
    bool localHealth(CoopInvite::Entry e,std::int64_t now,CoopInvite::Id actor,
                     VoiceLocalHealth::Stamp current,
                     const std::optional<VoiceLocalHealth::Reading>& reading){
        return started && e==shown.entry && ui.step()==Garage::Step::Deployed && refresh() &&
               (!systems.bound || actor==systems.bound->actor) &&
               voice.localHealth(ui.gate,e,now,actor,current,reading);
    }
    bool health(CoopInvite::Entry e,std::int64_t now,CoopInvite::Id actor,
                std::optional<VoiceDamage::Sample> sample){
        return started && e==shown.entry && ui.step()==Garage::Step::Deployed && refresh() &&
               (!systems.bound || actor==systems.bound->actor) &&
               voice.health(ui.gate,e,now,actor,sample);
    }
    void close(){
        systems.reset();
        silence();
        missionStream=false;
        if(!card) return;
        ui.expire(shown.entry);
        sdk.cancel(*card);
        card.reset();
        started=false;
    }
};
} // namespace ac6
