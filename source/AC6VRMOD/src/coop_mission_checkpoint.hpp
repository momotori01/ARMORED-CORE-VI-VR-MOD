#pragma once
#include "coop_mission_stage.hpp"

namespace ac6 {
// One per local admission, on the simulation owner. A checkpoint reservation
// and its proof are local observations. A remote progress packet is neither.
class CoopMissionCheckpoint final {
    using M=CoopMission;
    using S=CoopMissionStage;
    using Id=M::Id;
    using Result=S::Result;
    using Signal=S::Signal;
public:
    CoopMissionCheckpoint(CoopInvite& owner,CoopInvite::Entry admission,M& controller)
        :gate(&owner),entry(admission),host(&controller){}
    explicit CoopMissionCheckpoint(CoopMissionLaunch& endpoint):guest(&endpoint){}
    CoopMissionCheckpoint(const CoopMissionCheckpoint&)=delete;
    CoopMissionCheckpoint& operator=(const CoopMissionCheckpoint&)=delete;

    // The source supplies a new operation generation even on a failed retry.
    // Bind the old attempt too, so that a late request cannot supersede a
    // newer retry or a smaller redeployment in the same room.
    bool reserve(S::Frame frame,const M::Attempt& from,const S::Scope& target){
        auto next=from;
        next.number=target.attempt.number;
        if(active || frame.training || !frame.core || frame.generation<=generation ||
           frame.generation!=target.generation || !from.number || next.number<=from.number ||
           next!=target.attempt || !attached(from,target)) return false;
        previous=from;
        scope=target;
        generation=frame.generation;
        last=frame.core;
        loading=false;
        active=true;
        return true;
    }

    Result update(S::Frame frame,S::Source& source){
        if(!active) return Result::Expired;
        if(!attached(previous,scope)) return finish(Result::Expired);
        if(frame.generation!=generation || frame.core<=last) return Result::Ignored;
        if(frame.training) return finish(Result::Training);
        last=frame.core;
        const auto t=source.read();
        if(!t) return Result::Waiting;
        if(t->captured!=scope || t->core!=frame.core) return Result::Ignored;
        if(t->signal==Signal::Training) return finish(Result::Training);
        if(t->observedMission!=scope.attempt.mission) return Result::Ignored;
        if(!attached(previous,scope)) return finish(Result::Expired);
        if(t->signal==Signal::MissionLoading || t->signal==Signal::MissionFailed){
            // Stop old replay and recovery as soon as the local reload is
            // confirmed. A failed load cannot silently resume the old battle.
            if(host) host->abort(previous);
            else {
                guest->abort({guest->route,previous});
                if(!discardSuperseded()) return finish(Result::Expired);
            }
            if(t->signal==Signal::MissionFailed) return finish(Result::Failed);
            loading=true;
            return Result::Waiting;
        }
        if(!loading || t->signal!=Signal::MissionPlayable) return Result::Waiting;
        const auto& a=scope.attempt;
        if(host){
            auto* room=gate->host(entry);
            return finish(room && host->begin(*room,a)?Result::Started:Result::Expired);
        }
        if(!discardSuperseded() || !guest->loaded({guest->route,a})) return finish(Result::Expired);
        return finish(Result::Started);
    }
    bool cancel(const S::Scope& captured){
        if(!active || captured!=scope) return false;
        active=false;
        return true;
    }
private:
    CoopInvite* gate{};
    CoopInvite::Entry entry{};
    M* host{};
    CoopMissionLaunch* guest{};
    Id generation{},last{};
    M::Attempt previous{};
    S::Scope scope{};
    bool active{},loading{};

    Result finish(Result result){active=false;return result;}
    // A full replay window can pin an authenticated old fact. Account
    // for its serial without applying it: merely dropping the bytes leaves
    // a false missing predecessor when Garage follows the reload directly.
    bool discardSuperseded(){
        auto& held=guest->held;
        if(!held || held->attempt>=scope.attempt.number) return true;
        if(held->returning || held->attempt<previous.number) return false;
        // Do not report MissionProgress: that would advance the route
        // past a still missing predecessor when a final arrived first.
        bool recorded=false;
        guest->read<true>(guest->route,held->packet,[&](auto type,auto body){
            if(type==control::detail::Kind::MissionProgress &&
               M::GuestProgress::validPacket(body) && control::detail::get(body,48)==held->attempt)
                recorded=guest->discardProgress(held->serial);
            return control::Event::Rejected;
        });
        if(!recorded) return false;
        held.reset();
        return true;
    }
    bool attached(const M::Attempt& from,const S::Scope& target){
        if(host){
            if(entry!=target.entry || target.connection || target.host!=target.local ||
               entry.room!=from.lobby || !gate->refresh(entry)) return false;
            auto* room=gate->host(entry);
            if(!room || !host->sync(*room)) return false;
            const auto roster=room->roster();
            return roster && roster->sessionId==from.session && roster->sortie==from.sortie &&
                   roster->members[0]==target.host && room->missionAttempt()==from.number &&
                   room->session().mission()==from.mission &&
                   (host->status()==M::State::Active || host->status()==M::State::Aborted);
        }
        const auto& r=guest->route;
        if(target.entry!=r.entry || target.local!=r.local || target.host!=r.peer ||
           target.connection!=r.connection || !guest->isCurrent() || guest->pendingLoad ||
           !guest->sameSortie(from) || guest->replay.attempt()!=from) return false;
        if(guest->held && (guest->held->returning || guest->held->attempt>target.attempt.number))
            return false;
        const auto state=guest->replay.status();
        return state==M::State::Active || state==M::State::Aborted;
    }
};
} // namespace ac6
