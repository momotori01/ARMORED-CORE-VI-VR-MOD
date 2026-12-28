#pragma once
#include "coop_garage_invite.hpp"

namespace ac6 {
// Send the launch reservation only after a successful local load. Before
// this point CoopPrep::sortie already made a roster, but begin has not
// confirmed the mission. Bind this helper to the host entry's own endpoint.
inline bool publishMissionLaunch(CoopInvite& gate,CoopInvite::Entry entry,CoopPrep& prep,
                                 CoopMission& mission,const CoopPrep::Launch& loaded,
                                 control::Host& peer){
    const auto& a=loaded.attempt;
    const auto& s=prep.ui().state();
    if(!peer.boundTo(gate,entry,s.viewer) || entry.room!=a.lobby ||
       prep.status()!=CoopPrep::Status::Deployed || !prep.ui().host() ||
       s.room!=a.lobby || s.session!=a.session || s.plan!=a.sortie || s.mission!=a.mission ||
       a.number!=1 || !gate.refresh(entry)) return false;
    auto* authority=gate.host(entry);
    return authority && authority->roster()==loaded.roster && mission.current(*authority,a) && peer.publish();
}

// One authenticated, ordered receive path per invited guest. The garage
// owns the UI and membership, the mission owner receives only events for
// which it has seen a committed Launch. Never dispatch the same bytes twice.
class CoopMissionLaunch final : private control::detail::Pipe {
public:
    using M=CoopMission;
    using Event=control::Event;
    using Route=control::Route;
    using Input=control::Input;
    using Id=M::Id;
    struct Load {
        Route origin;
        M::Attempt attempt;
        bool operator==(const Load&) const=default;
    };

    CoopMissionLaunch(Route r,control::Transport& outbound,CoopGarageInvite& ui,
                      const CoopPrep& preparation,CoopInvite& membership)
        :Pipe(r,outbound),garage(ui),prep(preparation),gate(membership),replay(gate,r.entry){}
    CoopMissionLaunch(const CoopMissionLaunch&)=delete;
    CoopMissionLaunch& operator=(const CoopMissionLaunch&)=delete;
    bool boundTo(const CoopGarageInvite& ui,Route observed) const {
        return &garage==&ui && observed==route;
    }

    // Valid only between authenticated Launch and the first local completion.
    std::optional<Load> pending(){
        if(!pendingLoad || !isCurrent()) return {};
        return Load{route,*pendingLoad};
    }
    // A staged launch is not a locally playable mission. A held advance
    // to a newer checkpoint also ends the old voice lease, unlike a full
    // queue within the same attempt. Never infer load completion from bytes.
    std::optional<M::Attempt> playing(){
        if(pendingLoad || replay.status()!=M::State::Active || !isCurrent()) return {};
        auto a=replay.attempt();
        if(!sameSortie(a) || (held && held->attempt!=a.number)) return {};
        return a;
    }
    // Pass the attempt and shutdown captured at the completed local
    // ignition. A later retry must never relabel that press.
    Id nextRestartPress(const Load& captured,Id shutdown){
        if(!shutdown || captured.origin!=route || playing()!=captured.attempt || !garage.peer)
            return 0;
        const auto prior=garage.peer->previousPress(captured.attempt,shutdown);
        return prior==UINT64_MAX?0:prior+1;
    }
    bool requestRestart(const Load& captured,Id shutdown,Id press){
        return captured.origin==route && playing()==captured.attempt && garage.peer &&
               garage.peer->sendRestart(route,captured.attempt,shutdown,press);
    }
    // Revalidate the replay even when no audio lease has been issued.
    void refreshBinding(){if(armed) isCurrent();}
    Id nextSequence() const {return replay.nextSequence();}
    bool loaded(const Load& load){
        if(load.origin!=route || (held && held->returning)) return false;
        const auto& a=load.attempt;
        if(!isCurrent() || !a.number || !sameSortie(a)) return false;
        if(pendingLoad && *pendingLoad!=a) return false;
        if(!replay.begin(a)) return false;
        pendingLoad.reset();
        return true;
    }
    // A failed load is scoped to the reservation. Never use an unscoped
    // close from an asynchronous completion of an earlier round.
    bool failed(const Load& load){
        if(!pendingLoad || load.origin!=route || *pendingLoad!=load.attempt) return false;
        return close(route);
    }
    bool abort(const Load& load){
        return load.origin==route && armed && !pendingLoad && replay.abort(load.attempt);
    }
    std::optional<M::Command> step(const Load& load,Id tick,M::View view){
        if(load.origin!=route) return {};
        const auto& a=load.attempt;
        if(!isCurrent() || pendingLoad || replay.attempt()!=a) return {};
        // A validated later checkpoint supersedes queued commands even
        // while the local reload is pending. Same-attempt backpressure
        // and a held Garage must still allow the original queue to drain.
        if(held && held->attempt!=a.number) return {};
        return replay.step(a,tick,view);
    }
    // The local route owner confirms a control disconnect.
    // A late close from an earlier admission cannot expire the current one.
    bool close(Route observed){
        if(observed!=route || !open()) return false;
        disarm();
        retire();
        garage.expire(route.entry);
        return true;
    }

    // For transports which already removed the packet from their queue.
    // Keep later frames queued. A transport may offer a terminal Garage
    // without popping it. Discard the superseded prefix only on acceptance.
    // Ordered queues may also redeliver the exact held progress frame.
    bool waiting() const {return held.has_value();}
    Event resume(){
        if(!held) return Event::Rejected;
        auto packet=held->packet;
        if(held->returning){
            // Garage does not use the equipment lookup. Repeat the exact
            // authenticated bytes and run the normal garage validation.
            held.reset();
            return receive(route,packet,[](Id,Id)->std::optional<unsigned>{return {};});
        }
        auto result=read<true>(route,packet,[&](Type kind,Input body){
            return kind==Type::MissionProgress?progress(body,held->serial):Event::Rejected;
        });
        if(result!=Event::MissionWait) held.reset();
        return result;
    }
    // Use from the very first View. The outer Pipe keeps a single receive
    // serial across menu decisions, mission facts and return to garage.
    template<class Lookup>
    Event receive(Route observed,Input packet,Lookup lookup){
        if(held){
            if(observed!=route || packet.size()!=held->packet.size()) return Event::Rejected;
            if(std::equal(packet.begin(),packet.end(),held->packet.begin())) return resume();
            // A missing earlier fact may fill a current-attempt hole.
            // Only a newer verified return can supersede a blocked load.
            auto serial=control::detail::get(packet,40);
            auto kind=Type(packet[5]);
            const bool earlier=(kind==Type::MissionProgress || (held->returning && kind==Type::Recovery)) &&
                serial<held->serial && (pendingLoad || replay.attempt().number==held->attempt);
            const bool finish=!held->returning && packet[5]==std::uint8_t(Type::Garage) &&
                              serial>held->serial;
            if(!earlier && !finish) return Event::Rejected;
        }
        return read<true>(observed,packet,[&](Type kind,Input body){
            if(kind==Type::MissionProgress){
                auto result=progress(body,control::detail::get(packet,40));
                if(result==Event::MissionWait && !held){
                    // Only a validated 48 + 80 byte frame can wait.
                    if(packet.size()!=128) return Event::Rejected;
                    auto& pending=held.emplace();
                    pending.serial=control::detail::get(packet,40);
                    pending.attempt=control::detail::get(body,48);
                    std::copy(packet.begin(),packet.end(),pending.packet.begin());
                }
                return result;
            }
            if(kind==Type::Garage && !pendingLoad && replay.status()==M::State::Active &&
               (!held || held->attempt==replay.attempt().number) &&
               (held || replay.pendingClear() || gapBefore(control::detail::get(packet,40)))){
                if(!isCurrent()) return Event::Rejected;
                auto* guest=gate.guest(route.entry);
                if(!guest) return Event::Rejected;
                auto candidate=*guest;
                if(!coopwire::receiveGarage(candidate,route.peer,body)) return Event::Rejected;
                // Never replace the 65th fact when a full local window
                // (rather than an unconfirmed load) caused backpressure.
                if(held) return Event::MissionWait;
                auto& pending=held.emplace();
                pending.serial=control::detail::get(packet,40);
                pending.attempt=replay.attempt().number;
                pending.returning=true;
                std::copy(packet.begin(),packet.end(),pending.packet.begin());
                return Event::MissionWait;
            }
            const auto event=garage.receive(observed,packet,lookup);
            if(event==Event::Launch){
                const auto& s=prep.ui().state();
                armed=true;
                if(!isCurrent()) return Event::Rejected;
                pendingLoad=M::Attempt{s.room,s.session,s.plan,s.mission,1};
            }else if(event==Event::Garage || (armed && garage.step()!=CoopGarageInvite::Step::Deployed)){
                disarm();
            }
            return event;
        });
    }
private:
    friend class CoopMissionCheckpoint;
    CoopGarageInvite& garage;
    const CoopPrep& prep;
    CoopInvite& gate;
    M::GuestProgress replay;
    std::optional<M::Attempt> pendingLoad;
    struct Deferred {
        std::array<std::uint8_t,128> packet{};
        Id serial{},attempt{};
        bool returning{};
    };
    std::optional<Deferred> held;
    bool armed{};
    void disarm(){
        replay.abort(replay.attempt());
        pendingLoad.reset();
        held.reset();
        armed=false;
    }
    bool sameSortie(const M::Attempt& a) const {
        const auto& s=prep.ui().state();
        return s.room==a.lobby && s.session==a.session && s.plan==a.sortie && s.mission==a.mission;
    }
    bool isCurrent(){
        if(!open() || !armed) return false;
        const auto& s=prep.ui().state();
        if(garage.step()==CoopGarageInvite::Step::Deployed && s.deployed &&
           s.viewer==route.local && s.room==route.entry.room && s.seats[0].pilot==route.peer &&
           gate.refresh(route.entry)){
            auto* guest=gate.guest(route.entry);
            if(guest && guest->localUser()==route.local){
                const auto roster=guest->roster();
                if(roster && roster->sessionId==s.session && roster->sortie==s.plan &&
                   roster->count==s.count){
                    unsigned i=0;
                    while(i<s.count && roster->members[i]==s.seats[i].pilot) ++i;
                    if(i==s.count) return true;
                }
            }
        }
        disarm();
        return false;
    }
    Event progress(Input body,Id serial){
        using control::detail::get;
        const auto& s=prep.ui().state();
        if(!isCurrent() || !M::GuestProgress::validPacket(body) || body[5]!=s.count ||
           get(body,8)!=s.room || get(body,16)!=s.session || get(body,24)!=s.plan ||
           get(body,40)!=s.mission) return Event::Rejected;
        if(!pendingLoad && replay.supersededFact(body)){
            discardProgress(serial);
            return Event::Rejected;
        }
        if(held && get(body,48)!=held->attempt) return Event::Rejected;
        const auto a=replay.attempt();
        if(pendingLoad || (get(body,48)>a.number && replay.status()!=M::State::Complete))
            return Event::MissionWait;
        const auto result=replay.receive(route.entry,route.peer,a,body);
        if(result==M::Delivery::Full) return Event::MissionWait;
        return result==M::Delivery::Queued?Event::MissionProgress:Event::Rejected;
    }
};
} // namespace ac6
