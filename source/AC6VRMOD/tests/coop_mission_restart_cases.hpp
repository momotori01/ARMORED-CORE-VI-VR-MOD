#pragma once
#include "coop_mission_supply_cases.hpp"
#include "coop_mission_restart.hpp"

namespace mission_cases {
using Squad=ac6::CoopSession;
using Op=Squad::Action;
inline bool checkpointRestart(unsigned count){
    Lobby room(1,77);
    M mission;
    M::Attempt a;
    if(!launch(room,count,10,a) || !mission.begin(room,a)) return false;
    const Squad::Event down[]{{Op::Down,2,0}};
    if(!mission.resolve(room,a,1,down).accepted) return false;
    auto first=room.status();
    if(!first || !first->downMask || first->kits[0]!=2) return false;
    const M::Restart proof{a,1,2,2,1,1};
    const auto p=wire::missionRestart(a,2,1,1);
    const auto legacy=wire::restart(77,*room.roster(),2,1,1);
    wire::RestartInbox oldInbox;
    auto accept=[&](Id sender,const M::Restart& observed,wire::Input msg){
        return wire::receiveMissionRestart(room,mission,sender,observed,msg);
    };
    if(oldInbox.receive(room,2,1,p) || oldInbox.receive(room,2,1,legacy) ||
       accept(2,proof,legacy) || accept(1,proof,p) || accept(3,proof,p) ||
       accept(0,proof,p) || accept(99,proof,p)) return false;
    for(unsigned i=0;i<p.size();++i){
        auto bad=p;
        bad[i]^=1;
        if(accept(2,proof,bad) || accept(2,proof,{p.data(),i})) return false;
    }
    std::array<std::uint8_t,81> longer{};
    std::copy(p.begin(),p.end(),longer.begin());
    if(accept(2,proof,longer)) return false;
    for(unsigned i=0;i<10;++i){
        auto bad=proof;
        switch(i){
        case 0: ++bad.attempt.lobby;break;
        case 1: ++bad.attempt.session;break;
        case 2: ++bad.attempt.sortie;break;
        case 3: ++bad.attempt.mission;break;
        case 4: ++bad.attempt.number;break;
        case 5: ++bad.pilot;break;
        case 6: ++bad.shutdown;break;
        case 7: ++bad.press;break;
        case 8: bad.beforeTick=0;break;
        case 9: bad.tick=1;break;
        }
        if(accept(2,bad,p)) return false;
        if(i==7) bad.press=0;
        if(accept(bad.pilot,bad,wire::missionRestart(
                bad.attempt,bad.pilot,bad.shutdown,bad.press))) return false;
    }
    if(!accept(2,proof,p) || accept(2,proof,p) || room.status()!=first) return false;
    auto stale=mission;
    auto original=room;
    auto retry=a;
    ++retry.number;
    if(!mission.begin(room,retry) || room.missionAttempt()!=retry.number ||
       stale.current(room,a) || stale.resolve(room,a,2,{}).accepted ||
       stale.submit(room,a,{1,K::Cleared})!=D::Rejected ||
       mission.sync(original) || !mission.current(room,retry) ||
       room.resolve(a.session,a.sortie,2,{}).accepted ||
       mission.resolve(room,a,2,{}).accepted || accept(2,proof,p)) return false;
    auto verified=proof;
    verified.attempt=retry;
    if(accept(2,verified,p)) return false; // same pilot, shutdown and press, wrong checkpoint
    const auto next=wire::missionRestart(retry,2,1,1);
    if(accept(2,proof,next) || mission.resolve(room,retry,2,{}).count ||
       room.status()->tick!=2 || room.status()->kits[0]!=2 || room.status()->downMask!=2 ||
       accept(2,verified,next)) return false;
    verified.beforeTick=2;
    verified.tick=3;
    if(!accept(2,verified,next) || mission.resolve(room,retry,2,{}).accepted) return false;
    // The host's own REBOOT READY, for the current checkpoint only.
    if(mission.standby(room,a,2,1,1) || !mission.standby(room,retry,2,1,1)) return false;
    auto result=mission.resolve(room,retry,3,{});
    if(!result.accepted || result.count!=1 || result.revived[0]!=Squad::Revival{2,1,1,2} ||
       accept(2,verified,next) || mission.resolve(room,retry,3,{}).accepted ||
       room.status()->kits[0]!=2 || room.status()->downMask) return false;
    if(!room.returnToGarage(retry.session) || room.missionAttempt() ||
       accept(2,verified,next)) return false;
    M::Attempt fresh;
    return launch(room,2,11,fresh) && !room.missionAttempt() &&
           room.resolve(fresh.session,fresh.sortie,1,down).accepted &&
           oldInbox.receive(room,2,1,wire::restart(77,*room.roster(),2,1,1)) &&
           mission.begin(room,fresh) && oldInbox.events(room).empty() &&
           !accept(2,proof,p) && room.status()->kits[0]==2;
}

inline bool restartBatch(){
    // Only a pilot whose host REBOOT READY was reached restarts. A personal
    // repair in the same tick is independent: a restart consumes no kit.
    Lobby room(1,77);
    M mission;
    M::Attempt a;
    const Squad::Event down[]{{Op::Down,2,0},{Op::Down,3,0}};
    if(!launch(room,4,10,a) || !mission.begin(room,a) ||
       !mission.resolve(room,a,1,down).accepted || mission.standby(room,a,3,1,2) ||
       !mission.standby(room,a,2,1,1)) return false;
    const auto p2=wire::missionRestart(a,2,1,1);
    const auto p3=wire::missionRestart(a,3,1,1);
    unsigned order[]{0,1,2,3};
    do {
        auto local=room;
        auto running=mission;
        std::array<Squad::Event,2> events{};
        unsigned n=0;
        for(auto action:order){
            if(action<2){
                Id id=action+2;
                auto& packet=id==2?p2:p3;
                if(!wire::receiveMissionRestart(local,running,id,{a,1,2,id,1,1},packet)) return false;
            }else events[n++]=action==2?Squad::Event{Op::Down,4,0}:Squad::Event{Op::RepairUsed,1,0,2};
        }
        auto result=running.resolve(local,a,2,events);
        if(!result.accepted || result.count!=1 || result.revived[0]!=Squad::Revival{2,1,1,2} ||
           local.status()->kits[0]!=1 || local.status()->downMask!=12 ||
           local.session().pilot(3)->lastAttempt!=1) return false;
        auto before=*local.status(),after=before;
        after.tick=3;
        after.kits[0]=2;
        HostRead source;
        source.event=M::Resupply{a,*local.roster(),before,after};
        if(!running.resupply(local,a,source) ||
           wire::receiveMissionRestart(local,running,3,{a,3,4,3,1,1},p3) ||
           !wire::receiveMissionRestart(local,running,3,{a,3,4,3,1,2},wire::missionRestart(a,3,1,2)))
            return false;
        // The previously revived pilot can be the rescuer on a later tick.
        if(!running.standby(local,a,3,1,2)) return false;
        auto fresh=running.resolve(local,a,4,{});
        if(fresh.count!=1 || fresh.revived[0]!=Squad::Revival{3,1,2,2} ||
           local.status()->kits[0]!=2 || local.status()->kits[1]!=2) return false;
    }while(std::next_permutation(order,order+4));
    return true;
}

inline bool restartCapacity(){
    Lobby room(1,77);
    M mission;
    M::Attempt a;
    const Squad::Event down[]{{Op::Down,2,0},{Op::Down,3,0},{Op::Down,4,0}};
    if(!launch(room,4,10,a) || !mission.begin(room,a) ||
       !mission.resolve(room,a,1,down).accepted) return false;
    unsigned order[]{2,3,4};
    do {
        auto local=room;
        auto running=mission;
        auto submit=[&](Id pilot,Id press,Id tick=2){
            return wire::receiveMissionRestart(local,running,pilot,{a,1,tick,pilot,1,press},
                                               wire::missionRestart(a,pilot,1,press));
        };
        for(auto pilot:order) if(!submit(pilot,1)) return false;
        if(submit(4,2,3) || !submit(4,2) || submit(4,1) || submit(4,2) ||
           local.status()->kits[0]!=2 || local.status()->downMask!=14) return false;
        // READY for 2 and 3 (host nearby); 4 has none, and a downed ally
        // cannot be its rescuer.
        if(!running.standby(local,a,2,1,1) || !running.standby(local,a,3,1,1) ||
           running.standby(local,a,4,1,3)) return false;
        auto batch=running.resolve(local,a,2,{});
        if(!batch.accepted || batch.count!=2 || batch.revived[0]!=Squad::Revival{2,1,1,2} ||
           batch.revived[1]!=Squad::Revival{3,1,1,2} || local.status()->kits[0]!=2 ||
           local.status()->downMask!=8 ||
           local.session().pilot(4)->lastAttempt!=2 || submit(4,3,3)) return false;
    }while(std::next_permutation(order,order+3));
    return true;
}

inline bool restartLostContext(){
    Lobby room(1,77);
    M mission;
    M::Attempt a;
    const Squad::Event down[]{{Op::Down,2,0}};
    if(!launch(room,2,10,a) || !mission.begin(room,a) ||
       !mission.resolve(room,a,1,down).accepted) return false;
    auto p=wire::missionRestart(a,2,1,1);
    const M::Restart verified{a,1,2,2,1,1};
    // READY is in place: only the lost context blocks each restart below.
    if(!wire::receiveMissionRestart(room,mission,2,verified,p) ||
       !mission.standby(room,a,2,1,1)) return false;
    for(int mode=0;mode<6;++mode){
        auto local=room;
        auto active=mission;
        auto retry=a;
        ++retry.number;
        if(mode==0){
            if(!active.abort(a) || !active.begin(local,retry)) return false;
        }else if(mode==1){
            auto before=*local.status(),after=before;
            after.tick=2;
            after.kits[0]=3;
            HostRead source;
            source.event=M::Resupply{a,*local.roster(),before,after};
            if(!active.resupply(local,a,source) || active.resolve(local,a,3,{}).count ||
               local.status()->downMask!=2 || local.status()->kits[0]!=3) return false;
            continue;
        }else if(mode==2){
            if(active.step(local,a,1,V::Movie)) return false;
            Lobby::Member members[]{{1,true,false},{2,false,true}};
            local.sync(77,1,1,true,members);
            if(active.resolve(local,a,2,{}).accepted || active.status()!=M::State::Detached) return false;
            continue;
        }else if(mode==3){
            if(active.submit(local,a,{1,K::Cleared})!=D::Queued ||
               !active.step(local,a,1,V::Playing) || active.resolve(local,a,2,{}).accepted ||
               local.resolve(a.session,a.sortie,2,{}).accepted || local.status()->kits[0]!=2) return false;
            continue;
        }else if(mode==4){
            if(active.resolve(local,a,3,{}).count || local.status()->tick!=3 ||
               local.status()->downMask!=2 || local.status()->kits[0]!=2) return false;
            continue;
        }else{
            auto wrong=*local.status();
            ++wrong.kits[0];
            if(active.confirmResupply(local,a,wrong)!=M::Supply::Mismatch ||
               active.resolve(local,a,2,{}).count || local.status()->tick!=2 ||
               local.status()->kits[0]!=2 || active.status()!=M::State::NeedsSync) return false;
            continue;
        }
        if(active.resolve(local,retry,2,{}).count || local.status()->downMask!=2 ||
           local.status()->kits[0]!=2) return false;
    }
    return true;
}
} // namespace mission_cases
