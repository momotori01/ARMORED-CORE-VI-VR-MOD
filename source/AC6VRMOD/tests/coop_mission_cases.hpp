#pragma once
#include "coop_mission.hpp"
#include <algorithm>

namespace mission_cases {
using M=ac6::CoopMission;
using Lobby=ac6::CoopLobby;
using Id=M::Id;
using K=M::Kind;
using A=M::Action;
using D=M::Delivery;
using V=M::View;
using B=M::Boss;
using E=M::Event;

// Synthetic host observations only. No game event numbers.
inline bool launch(Lobby& room,unsigned count,Id session,M::Attempt& run){
    Lobby::Member all[]{{1,true,false},{2,true,true},{3,true,true},{4,true,true}};
    if(!room.sync(77,1,1,true,{all,1})) return false;
    for(unsigned i=2;i<=count;++i) if(!room.invited(i,true,true)) return false;
    if(!room.sync(77,1,1,true,{all,count}) || !room.selectMission(9) ||
       !room.equipHost(101,2)) return false;
    auto& team=room.session();
    for(unsigned i=2;i<=count;++i)
        if(!room.equipGuest(i,{77,i,team.revision(),1},100+i,2)) return false;
    for(unsigned i=2;i<=count;++i)
        if(!room.ready(i,{77,i,team.revision(),1},true)) return false;
    run={77,session,team.revision(),team.mission(),1};
    return room.launch(run.sortie,session);
}

inline bool permutations(){
    Lobby deployed(1,77);
    M::Attempt a;
    if(!launch(deployed,4,10,a)) return false;
    constexpr E events[]{{1,K::TwoPhase,1},{2,K::Defeat,1,1,2},{3,K::Defeat,1,1,0},
        {4,K::Defeat,1,1,1},{5,K::Defeat,1,2,1},{6,K::Defeat,1,2,0},
        {7,K::Defeat,1,2,2},{8,K::Cleared}};
    constexpr A actions[]{A::StartBoss,A::StartSecond,A::EncounterComplete,A::MissionComplete};
    constexpr Id sequences[]{1,4,7,8};
    std::array<unsigned,8> order{0,1,2,3,4,5,6,7};
    unsigned cases=0;
    do{
        auto room=deployed;
        M mission;
        if(!mission.begin(room,a)) return false;
        unsigned seen=0;
        for(unsigned t=0;t<12;++t){
            if(t<order.size()){
                auto e=events[order[t]];
                if(mission.submit(room,a,e)!=D::Queued || mission.submit(room,a,e)!=D::Duplicate)
                    return false;
            }
            auto c=mission.step(room,a,t+1,V::Playing);
            if(!c) continue;
            if(seen>=4 || c->attempt!=a || c->action!=actions[seen] ||
               c->sequence!=sequences[seen] || c->copies!=(seen<2?3u:0u) ||
               c->ordinal!=(seen<3?1u:0u) || c->durability!=1.3f ||
               c->staggerResistance!=1.3f || (seen<3?c->boss!=B::TwoPhase:c->boss.has_value()))
                return false;
            ++seen;
        }
        if(seen!=4 || mission.current(room,a) || mission.begin(room,a)) return false;
        ++cases;
    }while(std::next_permutation(order.begin(),order.end()));
    return cases==40320;
}

inline bool scripted(unsigned count){
    Lobby room(1,77);
    M::Attempt a;
    if(!launch(room,count,10,a)) return false;
    M mission;
    if(!mission.begin(room,a)) return false;
    const unsigned copies=count==4?3u:2u;
    const float factor=count>=3?1.3f:1.f; // the user's number, not that of the table
    Id seq=0,tick=0;
    auto push=[&](K kind,Id n=0,unsigned stage=0,unsigned slot=0){
        return mission.submit(room,a,{++seq,kind,n,stage,slot})==D::Queued;
    };
    auto quiet=[&](){return !mission.step(room,a,++tick,V::Playing);};
    auto expect=[&](A action,unsigned total,std::optional<B> boss={}){
        auto c=mission.step(room,a,++tick,V::Playing);
        return c && c->action==action && c->sequence==seq && c->copies==total &&
               c->boss==boss && c->durability==factor && c->staggerResistance==factor;
    };
    if(!push(K::IceWorm,1) || !expect(A::StartBoss,1,B::IceWorm) ||
       !push(K::IceWorm,1) || !push(K::Defeat,1,1) || !push(K::Defeat,1,2) ||
       !push(K::WormFinal,2) || !push(K::Cleared) || !quiet() ||
       !push(K::Wave,1) || !expect(A::ScaleWave,copies) ||
       !push(K::Wave,1) || !push(K::Wave,2) || !expect(A::ScaleWave,copies) ||
       !push(K::Wave,1) || !push(K::WormFinal,1)) return false;
    if(mission.step(room,a,++tick,V::Movie) || mission.step(room,a,tick,V::Playing) ||
       mission.step(room,a,tick-1,V::Playing) || mission.step(room,a,++tick,V::Loading) ||
       !expect(A::EncounterComplete,0,B::IceWorm) || !push(K::WormFinal,1) ||
       !push(K::IceWorm,1) || !quiet()) return false;

    if(!push(K::TwoPhase,2) || !expect(A::StartBoss,copies,B::TwoPhase) ||
       !push(K::WormFinal,2) || !push(K::SinglePhase,3) ||
       !push(K::Defeat,1,1) || !push(K::Defeat,2,2) || !quiet()) return false;
    for(unsigned stage=1;stage<=2;++stage){
        if(!push(K::Defeat,2,stage,copies) || !push(K::Defeat,2,stage,~0u)) return false;
        for(unsigned slot=1;slot<copies;++slot)
            if(!push(K::Defeat,2,stage,slot) || !push(K::Defeat,2,stage,slot) ||
               !push(K::Cleared) || !quiet()) return false;
        if(!push(K::Defeat,2,stage,0) || mission.step(room,a,++tick,V::Movie) ||
           !expect(stage==1?A::StartSecond:A::EncounterComplete,stage==1?copies:0u,B::TwoPhase) ||
           !push(K::Defeat,2,stage,0) || !quiet()) return false;
    }
    if(!push(K::SinglePhase,3) || !expect(A::StartBoss,copies,B::SinglePhase)) return false;
    for(unsigned slot=0;slot<copies;++slot) if(!push(K::Defeat,3,1,slot)) return false;
    return expect(A::EncounterComplete,0,B::SinglePhase) && quiet() &&
           push(K::Cleared) && expect(A::MissionComplete,0) && !push(K::Cleared);
}

inline bool retries(){
    Lobby room(1,77);
    M mission;
    M::Attempt a;
    if(mission.begin(room,a) || !launch(room,3,10,a)) return false;
    for(unsigned i=0;i<5;++i){
        auto wrong=a;
        if(i==0) ++wrong.lobby;
        if(i==1) ++wrong.session;
        if(i==2) ++wrong.sortie;
        if(i==3) ++wrong.mission;
        if(i==4) wrong.number=0;
        if(mission.begin(room,wrong)) return false;
    }
    const E start{1,K::TwoPhase,1},kill{2,K::Defeat,1,1,0};
    if(!mission.begin(room,a) || mission.submit(room,a,kill)!=D::Queued ||
       mission.submit(room,a,{2,K::Cleared})!=D::Conflict ||
       mission.step(room,a,1,V::Playing) || mission.nextSequence()!=1 ||
       mission.submit(room,a,start)!=D::Queued || !mission.step(room,a,2,V::Playing) ||
       mission.begin(room,a) || mission.step(room,a,3,V::Playing) || mission.nextSequence()!=2 ||
       !mission.recheck(room,a,kill) ||
       mission.submit(room,a,start)!=D::Duplicate || mission.submit(room,a,{3,K::Defeat,1,1,1})!=D::Queued ||
       mission.step(room,a,4,V::Movie)) return false;
    const ac6::CoopSession::Event down[]{{ac6::CoopSession::Action::Down,2,0,0}};
    if(!mission.resolve(room,a,1,down).accepted) return false;
    auto retry=a;
    ++retry.number;
    if(!mission.begin(room,retry) || mission.begin(room,a) || mission.abort(a) ||
       mission.submit(room,a,start)!=D::Rejected || mission.step(room,a,999,V::Playing) ||
       mission.step(room,retry,1,V::Playing) || !room.session().pilot(2)->down ||
       mission.submit(room,retry,start)!=D::Queued || !mission.step(room,retry,2,V::Playing) ||
       mission.submit(room,retry,{2,K::Defeat,1,1,1})!=D::Queued || mission.step(room,retry,3,V::Playing) ||
       mission.submit(room,retry,{3,K::Defeat,1,1,0})!=D::Queued) return false;
    auto second=mission.step(room,retry,4,V::Playing);
    auto previous=room;
    if(!second || second->action!=A::StartSecond || !mission.abort(retry) ||
       mission.begin(room,retry) || mission.submit(room,retry,start)!=D::Rejected ||
       !room.returnToGarage(a.session)) return false;
    M::Attempt next;
    if(!launch(room,2,11,next) || mission.begin(room,a) || !mission.begin(room,next) ||
       mission.begin(previous,retry) ||
       mission.submit(room,retry,start)!=D::Rejected || mission.submit(room,next,start)!=D::Queued ||
       mission.step(room,next,1,V::Movie)) return false;
    const Lobby::Member solo[]{{1,true,false}};
    return room.sync(77,1,1,true,solo) && !mission.current(room,next) &&
           !mission.step(room,next,2,V::Playing) && mission.submit(room,next,kill)==D::Rejected;
}

inline bool terminal(){
    Lobby room(1,77);
    M::Attempt a;
    M mission;
    if(!launch(room,2,10,a) || !mission.begin(room,a)) return false;
    const E worm{1,K::IceWorm,1},final{2,K::WormFinal,1},success{3,K::Cleared};
    for(auto e:{worm,final,success})
        if(mission.submit(room,a,e)!=D::Queued) return false;
    if(!mission.step(room,a,1,V::Playing) || !mission.step(room,a,2,V::Playing) ||
       mission.step(room,a,3,V::Movie)) return false;
    auto retry=a;
    ++retry.number;
    if(!mission.begin(room,retry) || mission.submit(room,a,success)!=D::Rejected ||
       mission.step(room,a,99,V::Playing) || mission.step(room,retry,1,V::Playing) ||
       mission.nextSequence()!=1 || mission.submit(room,retry,worm)!=D::Queued ||
       !mission.step(room,retry,2,V::Playing) || mission.submit(room,a,final)!=D::Rejected ||
       mission.submit(room,retry,success)!=D::Queued || mission.step(room,retry,3,V::Playing) ||
       mission.submit(room,retry,final)!=D::Queued || !mission.step(room,retry,4,V::Playing))
        return false;
    // A disagreement at the terminal sequence must not let either fact win.
    if(mission.submit(room,retry,{3,K::Wave,1})!=D::Conflict ||
       mission.submit(room,retry,success)!=D::Conflict || mission.recheck(room,a,success) ||
       mission.step(room,retry,5,V::Playing) || mission.nextSequence()!=3 ||
       mission.submit(room,retry,{4,K::Wave,2})!=D::Queued ||
       mission.recheck(room,retry,{3,K::Cleared,1}) ||
       !mission.recheck(room,retry,success) || mission.recheck(room,retry,success)) return false;
    auto done=mission.step(room,retry,6,V::Playing);
    auto late=retry;
    ++late.number;
    if(!done || done->action!=A::MissionComplete || mission.nextSequence() ||
       mission.status()!=M::State::Complete || mission.begin(room,late) ||
       mission.step(room,retry,7,V::Playing) || mission.resolve(room,retry,7,{}).accepted)
        return false;
    const auto previous=room;
    M::Attempt fresh;
    if(!room.returnToGarage(a.session) || !launch(room,2,11,fresh) ||
       !mission.begin(room,fresh) || mission.sync(previous) ||
       mission.submit(room,retry,success)!=D::Rejected || mission.abort(retry) ||
       mission.step(room,retry,999,V::Playing) || mission.step(room,fresh,1,V::Playing) ||
       mission.submit(room,fresh,worm)!=D::Queued) return false;
    auto start=mission.step(room,fresh,2,V::Playing);
    return start && start->action==A::StartBoss && start->attempt==fresh;
}

inline bool disconnect(){
    for(unsigned cause=0;cause<3;++cause){
        Lobby room(1,77);
        M::Attempt a;
        M mission;
        if(!launch(room,2,10,a) || !mission.begin(room,a) ||
           mission.submit(room,a,{1,K::IceWorm,1})!=D::Queued ||
           !mission.step(room,a,1,V::Playing) ||
           mission.submit(room,a,{2,K::WormFinal,1})!=D::Queued ||
           mission.submit(room,a,{3,K::Cleared})!=D::Queued ||
           mission.step(room,a,2,V::Movie)) return false;
        auto before=room;
        const Lobby::Member solo[]{{1,true,false}};
        if(cause==0 && !room.sync(77,1,1,true,solo)) return false;
        if(cause==1 && !room.returnToGarage(a.session)) return false;
        if(cause==2) room.close();
        if(mission.step(room,a,3,V::Movie) || mission.status()!=M::State::Detached ||
           mission.nextSequence() || mission.step(before,a,4,V::Playing) ||
           mission.submit(before,a,{3,K::Cleared})!=D::Rejected) return false;
        ++a.number;
        if(mission.begin(before,a)) return false;
    }
    return true;
}

inline bool supply(){
    using S=M::Supply;
    using Action=ac6::CoopSession::Action;
    Lobby room(1,77);
    M mission;
    M::Attempt a;
    if(!launch(room,2,10,a) || !mission.begin(room,a)) return false;
    const ac6::CoopSession::Event damage[]{{Action::RepairUsed,1,0,2},{Action::Down,2,0,0}};
    const ac6::CoopSession::Event restart[]{{Action::RestartComplete,2,1,1}};
    if(mission.confirmResupply(room,a,{})!=S::Ignored ||
       !mission.resolve(room,a,1,damage).accepted) return false;
    const Lobby::Status initial{1,{0,1},{1,2},2};
    auto previous=room;
    if(room.status()!=initial || mission.confirmResupply(room,a,initial)!=S::Aligned ||
       mission.confirmResupply(room,a,initial)!=S::Ignored) return false;
    auto retry=a;
    ++retry.number;
    if(!mission.begin(room,retry) || mission.resolve(room,a,99,restart).accepted ||
       mission.resolve(room,retry,1,restart).accepted || room.status()!=initial ||
       !mission.resolve(room,retry,2,{}).accepted ||
       mission.submit(room,retry,{1,K::Cleared})!=D::Queued ||
       mission.step(room,retry,1,V::Movie)) return false;
    const Lobby::Status replenished{2,{0,1},{2,2},2};
    if(mission.confirmResupply(room,a,replenished)!=S::Ignored ||
       mission.confirmResupply(room,retry,initial)!=S::Ignored ||
       mission.confirmResupply(room,retry,replenished)!=S::Mismatch ||
       mission.status()!=M::State::NeedsSync || mission.nextSequence() ||
       mission.resolve(room,retry,3,restart).accepted || mission.step(room,retry,2,V::Playing) ||
       room.session().pilot(1)->kits!=1 || !room.session().pilot(2)->down) return false;
    auto next=retry;
    ++next.number;
    if(mission.begin(room,next) || mission.abort(retry) ||
       mission.confirmResupply(room,retry,*room.status())!=S::Ignored ||
       !mission.resolve(room,retry,3,{}).accepted) return false;
    // A fresh independent matching read unlocks only a new host retry.
    const Lobby::Status checked{3,{0,1},{1,2},2};
    if(mission.confirmResupply(room,retry,checked)!=S::Aligned ||
       mission.status()!=M::State::Aborted || mission.begin(room,retry) ||
       mission.begin(previous,next) || !mission.begin(room,next) ||
       mission.sync(previous) || mission.step(room,next,1,V::Playing) ||
       mission.standby(room,retry,2,1,1) || !mission.standby(room,next,2,1,1) ||
       mission.resolve(room,retry,4,restart).accepted ||
       mission.resolve(room,next,4,restart).count!=1 ||
       room.session().pilot(1)->kits!=1 || room.session().pilot(2)->down) return false;
    // Remaining mismatches can also be resolved by a real new sortie. The
    // restart consumed no kit, so a read of the host's old count is stale.
    if(!mission.resolve(room,next,5,{}).accepted ||
       mission.confirmResupply(room,next,{5,{0,1},{0,2},0})!=S::Mismatch ||
       !room.returnToGarage(a.session)) return false;
    M::Attempt fresh;
    return launch(room,2,11,fresh) && mission.begin(room,fresh) &&
           mission.confirmResupply(room,next,checked)==S::Ignored &&
           mission.resolve(room,fresh,1,{}).accepted &&
           mission.confirmResupply(room,fresh,{1,{},{2,2},0})==S::Aligned;
}

inline bool window(){
    Lobby room(1,77);
    M::Attempt a;
    M mission;
    if(!launch(room,2,10,a) || !mission.begin(room,a)) return false;
    for(E e: {E{},E{0,K::Wave,1},E{1,K::Unknown},E{1,K::Defeat,1,3},
              E{1,K::IceWorm,0},E{1,K::WormFinal,1,0,1},E{1,K::Cleared,1}})
        if(mission.submit(room,a,e)!=D::Rejected) return false;
    for(Id i=M::window;i>0;--i)
        if(mission.submit(room,a,{i,K::Wave,i})!=D::Queued) return false;
    E tail{M::window+1,K::Cleared};
    if(mission.submit(room,a,tail)!=D::Full || mission.step(room,a,1,V::Movie)) return false;
    for(Id i=1;i<=M::window;++i){
        auto c=mission.step(room,a,i+1,V::Playing);
        if(!c || c->sequence!=i || c->ordinal!=i || c->action!=A::ScaleWave ||
           (i==1 && mission.submit(room,a,tail)!=D::Queued)) return false;
    }
    auto finish=mission.step(room,a,M::window+2,V::Playing);
    return finish && finish->action==A::MissionComplete && !mission.current(room,a);
}
} // namespace mission_cases

inline bool coopMissionCases(void (*report)(const char*,bool)=nullptr){
    using namespace mission_cases;
    bool passed=true;
    auto check=[&](const char* name,bool ok){
        if(report) report(name,ok);
        passed&=ok;
    };
    check("scripted 2",scripted(2));
    check("scripted 3",scripted(3));
    check("scripted 4",scripted(4));
    check("checkpoint retry",retries());
    check("terminal and redeployment",terminal());
    check("movie disconnect",disconnect());
    check("host resupply",supply());
    check("delivery window",window());
    check("40320 permutations",permutations());
    return passed;
}
