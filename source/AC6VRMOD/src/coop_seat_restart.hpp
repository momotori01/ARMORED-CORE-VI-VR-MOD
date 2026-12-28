#pragma once
#include "coop_mission_launch.hpp"
#include "actor_identity.hpp"
#include "ignition.hpp"
#include "coop_restart_hands.hpp"

namespace ac6 {
// One per locally confirmed cockpit binding. Simulation owner only. Never
// unpause the flight deck, promote AP loss to a shutdown or grant a kit.
class CoopSeatRestart {
    using Id=CoopMission::Id;
    using Load=CoopMissionLaunch::Load;
    using Revision=actor_identity::Revision;
public:
    struct Frame {
        Load load;
        Id tick{},shutdown{};
        actor_identity::Snapshot actors;
        // Require independent local input / camera and seat confirmation.
        bool focused{},mapped{},visible{},playing{};
        // Cockpit switches that are still latched from the last power-up
        // (Ignition::travel before Starter). With all of them on, the starter
        // alone restarts.
        std::array<bool,Ignition::switches> switches{};
        // This cockpit's REBOOT READY for f.shutdown (display copy of the
        // standby). The host decides again with its own READY.
        bool rebootReady{};
    };
    enum class State { Inactive, Tracking, Blocked, Queued, Waiting };
    struct Result {
        State state{};
        Id press{};
        std::array<float,Ignition::Count> travel{};
    };
    explicit CoopSeatRestart(actor_identity::Control loaded):owner(loaded),last(loaded.revision){}
    CoopSeatRestart(const CoopSeatRestart&)=delete;
    CoopSeatRestart& operator=(const CoopSeatRestart&)=delete;
private:
    template<class> friend class SteamGarage;
    friend class GarageSystems;
    const actor_identity::Control owner;
    Revision last;
    Ignition keys;
    Id shutdown{},tick{},pending{},sent{},pairSerial{},seatLease{};
    void clear(){
        keys.reset();
        pending=0;
    }
    Result sample(Revision now,const Frame& f,const CoopGuest& member,
                  const std::optional<RestartHands>& pair,Id serialNumber,CoopMissionLaunch& endpoint){
        if(now.generation!=owner.revision.generation || now.update<=last.update ||
           now.ticket<=last.ticket) return {};
        const auto dt=now.ticket-last.ticket;
        last=now;
        if(!pair || !serialNumber || pair->when!=now.ticket || pair->pilot!=f.load.origin.local ||
           pair->lobby!=f.load.attempt.lobby || pair->session!=f.load.attempt.session ||
           pair->sortie!=f.load.attempt.sortie || pair->shutdown!=f.shutdown ||
           (pair->actor && pair->actor!=owner.actor)){
            clear();
            return {};
        }
        if(pairSerial+1!=serialNumber || seatLease!=pair->lease) clear();
        pairSerial=serialNumber;
        seatLease=pair->lease;
        auto snapshot=f.actors;
        snapshot.pose=nullptr;
        const auto state=member.status();
        const auto roster=member.roster();
        unsigned slot=1;
        if(roster) while(slot<roster->count && roster->members[slot]!=member.localUser()) ++slot;
        if(!state || !roster || slot>=roster->count || f.load.origin.local!=member.localUser() ||
           !f.shutdown || state->tick!=f.tick || state->shutdown[slot]!=f.shutdown ||
           !(state->downMask&(1u<<slot)) || !f.focused || !f.mapped || !f.visible || !f.playing ||
           snapshot.local.actor!=owner.actor || snapshot.local.controller!=owner.controller ||
           !actor_identity::resolve(now,snapshot)){
            clear();
            return {};
        }
        if(shutdown!=f.shutdown || dt>200'000'000 || (pending && tick!=f.tick)) clear();
        if(shutdown!=f.shutdown || tick!=f.tick) sent=0;
        shutdown=f.shutdown;
        tick=f.tick;
        if(sent) return {State::Waiting,sent};
        if(dt>200'000'000) return {};
        if(!pending){
            // This is the same fingertip geometry and contact state machine
            // as the normal seat. No access to the running pause switch.
            GlovePose local[2]{};
            for(unsigned i=0;i<2;++i){
                local[i].basis=pair->hands[i].basis;
                local[i].index=pair->hands[i].index;
                local[i].visible=!pair->hands[i].unseen;
            }
            for(unsigned k=0;k<f.switches.size();++k) if(f.switches[k]) keys.travel[k]=1;
            // The switches may be raised during REBOOT STANDBY. The starter
            // only takes a stroke once READY.
            keys.startEnabled=f.rebootReady;
            keys.update(local,float(dt)*1.e-9f);
            if(!keys.powered){
                Result r{State::Tracking};
                std::copy(std::begin(keys.travel),std::end(keys.travel),r.travel.begin());
                return r;
            }
            keys.reset();
            pending=endpoint.nextRestartPress(f.load,shutdown);
        }
        if(!pending){
            clear();
            return {};
        }
        // Retry only while still at the same verified recovery tick. Never
        // re-label a completed stroke after a different sender has advanced.
        if(!endpoint.requestRestart(f.load,shutdown,pending)) return {State::Blocked,pending};
        sent=pending;
        pending=0;
        return {State::Queued,sent};
    }
};
} // namespace ac6
