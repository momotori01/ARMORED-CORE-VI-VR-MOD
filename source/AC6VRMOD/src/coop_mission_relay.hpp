#pragma once
#include "coop_control.hpp"
#include "coop_mission_difficulty.hpp"

namespace ac6 {
// Simulation owner only. Create once per confirmed attempt, after all
// launch notices are enqueued. No game IDs, actor creation or input capture.
class CoopMissionRelay final {
    using M=CoopMission;
    using Id=M::Id;
    using Host=control::Host;
    using Peers=std::span<Host* const>;
public:
    // Capture this identity when the stage starts. Actor tokens are
    // independently verified local instances, never model or network IDs.
    struct Stage {
        CoopInvite::Entry entry;
        M::Attempt attempt;
        Id encounter,sequence;
        M::Boss boss;
        unsigned phase,count;
        bool operator==(const Stage&) const=default;
    };
    enum class State { Idle, Delivered, Blocked, WrongRoutes, Expired };
    struct Result {
        State state;
        // Issued once on the consuming step, including a blocked send.
        // Never repeat this command on a transport retry.
        std::optional<M::Command> command;
    };
    CoopMissionRelay(CoopInvite& owner,CoopInvite::Entry e,M& controller,M::Attempt attempt)
        :gate(owner),entry(e),mission(controller),key(attempt){}
    CoopMissionRelay(const CoopMissionRelay&)=delete;
    CoopMissionRelay& operator=(const CoopMissionRelay&)=delete;

    bool waiting() const {return !retired && !batch.events().empty();}
    void retire(){retired=true;batch={};stage.reset();actors={};difficulty={};}
    // Consume only the host command just issued, before the next step.
    // The transport may still be blocked; a retry never opens another claim.
    std::optional<CoopMissionDifficulty::Plan> claimDifficulty(
            CoopInvite::Entry admission,const CoopMissionDifficulty::Group& group){
        if(admission!=entry || group.attempt!=key || !current()) return {};
        return difficulty.claim(group);
    }
    std::optional<Stage> activeStage(){
        if(!stage || !current()) return {};
        return stage;
    }
    // Require a complete, unique slot assignment. Freeze the original
    // spawn order for this phase; never assign slots in death order.
    bool bind(const Stage& captured,std::span<const Id> slots){
        if(activeStage()!=captured || captured.boss==M::Boss::IceWorm ||
           slots.size()!=captured.count || slots.size()>actors.size()) return false;
        std::array<Id,3> fixed{};
        for(unsigned i=0;i<slots.size();++i){
            if(!slots[i]) return false;
            for(unsigned j=0;j<i;++j) if(slots[i]==slots[j]) return false;
            fixed[i]=slots[i];
        }
        if(actors[0] && actors!=fixed) return false;
        actors=fixed;
        return true;
    }
    M::Delivery defeat(const Stage& captured,Id sequence,Id actor){
        auto* room=check(captured);
        if(!room || !actor || captured.boss==M::Boss::IceWorm) return M::Delivery::Rejected;
        for(unsigned i=0;i<captured.count;++i)
            if(actors[i]==actor) return mission.submit(*room,key,
                {sequence,M::Kind::Defeat,captured.encounter,captured.phase,i});
        return M::Delivery::Rejected;
    }
    // Only the separately verified final scripted event may use this
    // entry point. Ordinary deaths and temporary parts cannot reach it.
    M::Delivery wormFinal(const Stage& captured,Id sequence){
        auto* room=check(captured);
        if(!room || captured.boss!=M::Boss::IceWorm) return M::Delivery::Rejected;
        return mission.submit(*room,key,{sequence,M::Kind::WormFinal,captured.encounter});
    }

    // Call again on queue pressure, even when no new game facts arrive.
    // A retry does not step the simulation, even if the last send succeeds.
    Result step(Peers peers,Id tick,M::View view){
        difficulty.pending.reset();
        if(retired) return {State::Expired,{}};
        auto* room=current();
        if(!room) return expire();
        const auto roster=*room->roster();
        std::array<Host*,3> targets{};
        std::array<control::Route,3> supplied{};
        if(peers.size()+1!=roster.count) return {State::WrongRoutes,{}};
        for(auto* peer:peers){
            if(!peer) return {State::WrongRoutes,{}};
            auto route=peer->missionRoute(gate,entry);
            if(!route) return {State::WrongRoutes,{}};
            const auto& r=*route;
            unsigned i=1;
            while(i<roster.count && roster.members[i]!=r.peer) ++i;
            if(i==roster.count || targets[i-1] || (pinned && routes[i-1]!=r))
                return {State::WrongRoutes,{}};
            targets[i-1]=peer;
            supplied[i-1]=r;
        }
        if(!pinned){
            routes=supplied;
            pinned=true;
        }
        std::optional<M::Command> command;
        if(!waiting()){
            // Taking another host step before every peer has the previous
            // facts would invalidate ProgressBatch, including partial kills.
            command=mission.step(*room,key,tick,view,&batch);
            if(batch.events().empty()) return {State::Idle,{}};
            expected=mission.nextSequence();
            if(command) difficulty.observe(*command);
            if(command && command->action!=M::Action::ScaleWave){
                stage.reset();
                actors={};
                if(command->action==M::Action::StartBoss || command->action==M::Action::StartSecond){
                    stage=Stage{entry,key,command->ordinal,command->sequence,*command->boss,
                                command->action==M::Action::StartBoss?1u:2u,command->copies};
                }
            }
            cursor={};
        }
        bool blocked=false;
        for(unsigned i=0;i<peers.size();++i){
            while(cursor[i]<batch.events().size()){
                if(!targets[i]->progress(mission,batch,cursor[i])){
                    if(!current()) return expire();
                    blocked=true;
                    break; // other authenticated peers can still drain
                }
                ++cursor[i];
            }
        }
        if(blocked) return {State::Blocked,command};
        const bool terminal=mission.status()==M::State::Complete;
        batch={};
        if(terminal) retire();
        return {State::Delivered,command};
    }
private:
    CoopInvite& gate;
    const CoopInvite::Entry entry;
    M& mission;
    const M::Attempt key;
    M::ProgressBatch batch;
    CoopMissionDifficulty difficulty;
    std::array<control::Route,3> routes{};
    std::array<unsigned,3> cursor{};
    bool pinned{},retired{};
    Id expected{1};
    std::optional<Stage> stage;
    std::array<Id,3> actors{};
    CoopLobby* check(const Stage& captured){
        return stage==captured?current():nullptr;
    }

    Result expire(){retire();return {State::Expired,{}};}
    CoopLobby* current(){
        if(retired || entry.room!=key.lobby || !gate.refresh(entry)) return nullptr;
        auto* room=gate.host(entry);
        if(!room) return nullptr;
        if(waiting()) return batch.publishable(*room,mission)?room:nullptr;
        return mission.nextSequence()==expected && mission.current(*room,key)?room:nullptr;
    }
};
} // namespace ac6
