#pragma once
#include "coop_invite.hpp"
#include "coop_messages.hpp"
#include "coop_mission.hpp"

namespace ac6::coopwire {
// Freeze the consumed host facts before the next step. A no-op can represent
// a partial defeat, a premature clear, or a temporary target of the worm.
inline std::optional<Packet> missionProgress(const CoopLobby& room,const CoopMission& host,
                                             const CoopMission::ProgressBatch& batch,
                                             std::size_t index){
    if(index>=batch.events().size() || !batch.publishable(room,host)) return {};
    const auto& e=batch.events()[index];
    const auto a=batch.attempt();
    auto p=detail::make(Kind::MissionProgress,a.lobby,a.session,a.sortie,e.sequence);
    p[5]=std::uint8_t(batch.players());
    p[6]=std::uint8_t(e.kind);
    detail::put(p,40,a.mission);
    detail::put(p,48,a.number);
    detail::put(p,56,e.ordinal);
    detail::put(p,64,e.slot);
    p[72]=std::uint8_t(e.stage);
    return p;
}
} // namespace ac6::coopwire

namespace ac6 {
// One per local invitation entry, owned by the guest simulation thread.
// Replay has no host lobby, inventory, restart inbox interface or authority
// to spawn enemies. Returned commands describe the guest's presentation.
class CoopMission::GuestProgress {
    CoopInvite& invite;
    const CoopInvite::Entry entry;
    CoopMission replay;

    bool current(const Attempt& expected){
        if(replay.state!=State::Active || replay.run!=expected) return false;
        const auto* guest=invite.guest(entry);
        if(!guest || guest->roster()!=replay.bound){
            replay.discard(State::Detached);
            return false;
        }
        return true;
    }
public:
    GuestProgress(CoopInvite& adapter,CoopInvite::Entry e):invite(adapter),entry(e){}
    GuestProgress(const GuestProgress&)=delete;
    GuestProgress& operator=(const GuestProgress&)=delete;
    Attempt attempt() const {return replay.run;}
    State status() const {return replay.state;}
    Id nextSequence() const {return replay.next;}
    // A return can reach the queue while the local player is still
    // watching a movie. Drain the accepted clear through normal replay.
    bool pendingClear() const {
        if(replay.state==State::Active)
            for(const auto& e:replay.queue) if(e.kind==Kind::Cleared) return true;
        return false;
    }

    // The launched mission and checkpoint come from the local, confirmed
    // loading transition. Never begin or advance an attempt from a packet.
    bool begin(const Attempt& a){
        if(!a.number || !a.mission || a.lobby!=entry.room || !invite.refresh(entry)) return false;
        auto* guest=invite.guest(entry);
        if(!guest) return false;
        auto roster=guest->roster();
        if(!roster || roster->sessionId!=a.session || roster->sortie!=a.sortie) return false;
        const auto& old=replay.run;
        if(a.session==old.session){
            if((replay.state!=State::Active && replay.state!=State::Aborted) ||
               a.number<=old.number || a.mission!=old.mission || *roster!=replay.bound) return false;
        }else if(a.session<=old.session || a.sortie<=old.sortie) return false;
        replay.discard(State::Active);
        replay.run=a;
        replay.bound=*roster;
        replay.next=1;
        return true;
    }
    bool abort(const Attempt& a){return replay.abort(a);}
    // Called only after route, packet format and deployed UI validation.
    // An unconfirmed load, an expired roster or a different sortie is not
    // proof that the packet belongs to a superseded local attempt.
    bool supersededFact(coopwire::Input p) const {
        using coopwire::detail::get;
        const auto& a=replay.run;
        if(p.size()!=coopwire::Packet{}.size()) return false;
        const auto number=get(p,48);
        if(!((replay.state==State::Active && number<a.number) ||
             (replay.state==State::Aborted && number<=a.number))) return false;
        const auto* guest=invite.guest(entry);
        return guest && guest->roster()==replay.bound && validPacket(p) &&
               p[5]==replay.bound.count && get(p,8)==a.lobby && get(p,16)==a.session &&
               get(p,24)==a.sortie && get(p,40)==a.mission;
    }
    // Check syntax even before deciding to retain a packet behind a load.
    static bool validPacket(coopwire::Input p){
        using coopwire::detail::get;
        return coopwire::detail::check(p,coopwire::Kind::MissionProgress,73) &&
               p[5]>=2 && p[5]<=4 && get(p,16) && get(p,32) && get(p,40) && get(p,48) &&
               get(p,64)<=UINT32_MAX &&
               valid({get(p,32),Kind(p[6]),get(p,56),p[72],unsigned(get(p,64))});
    }
    // Entry and sender are supplied by the authenticated local route.
    Delivery receive(CoopInvite::Entry observed,Id sender,const Attempt& expected,coopwire::Input p){
        using coopwire::detail::get;
        if(observed!=entry || !current(expected) || sender!=replay.bound.members[0] ||
           !validPacket(p) ||
           p[5]!=replay.bound.count || get(p,8)!=expected.lobby || get(p,16)!=expected.session ||
           get(p,24)!=expected.sortie || get(p,40)!=expected.mission || get(p,48)!=expected.number) return Delivery::Rejected;
        const Event e{get(p,32),Kind(p[6]),get(p,56),p[72],unsigned(get(p,64))};
        auto result=replay.offer(e);
        // A guest cannot recheck a disputed host fact independently.
        if(result==Delivery::Conflict) replay.discard(State::Aborted);
        return result;
    }
    std::optional<Command> step(const Attempt& expected,Id tick,View view){
        if(replay.state!=State::Active || replay.run!=expected) return {};
        // Reread membership even if a movie or a missing packet blocks play.
        if(!invite.refresh(entry)){
            replay.discard(State::Detached);
            return {};
        }
        if(!current(expected)) return {};
        return replay.advance(tick,view,nullptr);
    }
};
} // namespace ac6
