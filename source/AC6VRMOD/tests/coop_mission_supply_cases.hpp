#pragma once
#include "coop_mission_cases.hpp"
#include "coop_mission_supply.hpp"

namespace mission_cases {
namespace wire=ac6::coopwire;
struct HostRead final : M::SupplySource {
    std::optional<M::Resupply> event;
    std::optional<M::Resupply> read() noexcept override {return event;}
};

inline bool confirmedSupply(unsigned count){
    using Guest=ac6::CoopGuest;
    using Act=ac6::CoopSession::Action;
    Lobby host(1,77);
    Guest guest(2,77,1);
    M mission;
    M::Attempt a;
    HostRead source;
    const Lobby::Member all[]{{1,true,true},{2,true,true},{3,true,true},{4,true,true}};
    if(!launch(host,count,10,a)) return false;
    auto direct=host;
    M duplicate;
    if(!direct.beginBoss(a.session,a.sortie,1,B::TwoPhase) || duplicate.begin(direct,a) ||
       !mission.begin(host,a) || duplicate.begin(host,a) ||
       host.beginBoss(a.session,a.sortie,1,B::TwoPhase) ||
       !guest.sync(77,2,1,true,{all,count}) || !guest.accept(1,77,a.session,a.sortie,*host.roster()) ||
       mission.resupply(host,a,source) || wire::resupply(host,mission)) return false;
    const ac6::CoopSession::Event events[]{{Act::RepairUsed,1,0,2},{Act::Down,2,0,0}};
    if(!mission.resolve(host,a,1,events).accepted || mission.resupply(host,a,source) ||
       mission.submit(host,a,{1,K::TwoPhase,1})!=D::Queued ||
       !mission.step(host,a,1,V::Playing)) return false;
    auto initial=wire::recovery(host);
    if(!initial) return false;
    auto before=*host.status(),after=before;
    after.tick=2;
    after.kits[0]=2;
    M::Resupply fact{a,*host.roster(),before,after};
    // The receipt is stale as soon as the lobby cancels a sortie, even if
    // the adapter had already captured it during a cutscene.
    auto cancelled=host;
    auto stopped=mission;
    source.event=fact;
    if(stopped.step(cancelled,a,2,V::Movie) || !cancelled.returnToGarage(a.session) ||
       stopped.resupply(cancelled,a,source) || stopped.status()!=M::State::Detached ||
       wire::resupply(cancelled,stopped)) return false;
    for(unsigned i=0;i<13;++i){
        auto bad=fact;
        switch(i){
        case 0: ++bad.attempt.session;break;
        case 1: ++bad.attempt.sortie;break;
        case 2: ++bad.attempt.number;break;
        case 3: ++bad.attempt.mission;break;
        case 4: ++bad.roster.members[0];break;
        case 5: ++bad.before.kits[0];break;
        case 6: ++bad.before.tick;break;
        case 7: bad.after.tick=1;break;
        case 8: ++bad.after.shutdown[1];break;
        case 9: bad.after.downMask=0;break;
        case 10: bad.after.kits[1]=65536;break;
        case 11: --bad.after.kits[1];break;
        case 12: bad.after.kits[0]=1;break;
        }
        source.event=bad;
        if(mission.resupply(host,a,source) || host.status()!=before ||
           wire::resupply(host,mission)) return false;
    }
    source.event=fact;
    if(!mission.resupply(host,a,source) || mission.resupply(host,a,source) ||
       host.status()!=after || mission.resolve(host,a,2,{}).accepted) return false;
    auto first=wire::resupply(host,mission);
    auto ordinary=wire::recovery(host);
    if(!first || !ordinary) return false;
    auto departed=guest;
    if(!departed.returnToGarage(a.session) ||
       wire::receiveResupply(departed,a,1,first->notice,1,first->status)) return false;
    auto receive=[&](Guest& g,const wire::SupplyPair& pair){
        return wire::receiveResupply(g,a,1,pair.notice,1,pair.status);
    };
    if(receive(guest,*first) || wire::receiveRecovery(guest,1,first->notice) ||
       wire::receiveRecovery(guest,1,first->status) || guest.status() ||
       !wire::receiveRecovery(guest,1,*initial) || wire::receiveRecovery(guest,1,*ordinary) ||
       guest.status()!=before) return false;
    if(count<4){
        for(bool authenticated:{false,true}){
            auto joined=guest;
            auto local=host;
            Lobby::Member members[4];
            std::copy_n(all,count,members);
            members[count]={99,authenticated,true};
            if(!joined.sync(77,2,1,true,{members,count+1}) ||
               !local.sync(77,1,1,true,{members,count+1}) || !wire::resupply(local,mission) ||
               joined.roster()!=local.roster() || joined.roster()->count!=count) return false;
            auto extra=*first;
            extra.notice[72+2*count]=extra.status[72+2*count]=1;
            if(receive(joined,extra) || !receive(joined,*first) || joined.status()!=after)
                return false;
        }
    }
    for(unsigned i=0;i<80;++i){
        auto bad=*first;
        bad.notice[i]^=1;
        if(receive(guest,bad)) return false;
        bad=*first;
        bad.status[i]^=1;
        if(receive(guest,bad) ||
           wire::receiveResupply(guest,a,1,wire::Input(first->notice).first(i),1,first->status) ||
           wire::receiveResupply(guest,a,1,first->notice,1,wire::Input(first->status).first(i)))
            return false;
    }
    std::array<std::uint8_t,81> over{};
    std::copy(first->notice.begin(),first->notice.end(),over.begin());
    if(wire::receiveResupply(guest,a,1,over,1,first->status)) return false;
    std::copy(first->status.begin(),first->status.end(),over.begin());
    if(wire::receiveResupply(guest,a,1,first->notice,1,over)) return false;
    auto retry=a;
    ++retry.number;
    if(wire::receiveResupply(guest,retry,1,first->notice,1,first->status) ||
       wire::receiveResupply(guest,a,2,first->notice,1,first->status) ||
       wire::receiveResupply(guest,a,1,first->notice,2,first->status) ||
       wire::receiveResupply(guest,a,2,first->notice,2,first->status) ||
       wire::receiveResupply(guest,a,1,first->status,1,first->notice) ||
       guest.status()!=before) return false;

    // A later pair cannot skip over the first pair or an intervening repair.
    const ac6::CoopSession::Event use[]{{Act::RepairUsed,1,0,2}};
    if(!mission.resolve(host,a,3,use).accepted || wire::resupply(host,mission) ||
       mission.resupply(host,a,source)) return false;
    auto repair=wire::recovery(host);
    if(!repair) return false;
    auto again=fact;
    again.before.tick=3;
    again.after.tick=4;
    source.event=again;
    if(!mission.resupply(host,a,source)) return false;
    auto second=wire::resupply(host,mission);
    if(!second || receive(guest,*second) ||
       wire::receiveResupply(guest,a,1,first->notice,1,second->status) ||
       guest.status()!=before || !receive(guest,*first) || guest.status()!=after ||
       receive(guest,*first) || receive(guest,*second) ||
       !wire::receiveRecovery(guest,1,*repair) || receive(guest,*first) ||
       !receive(guest,*second) || receive(guest,*second) || guest.status()!=host.status())
        return false;
    auto expired=host;
    if(!expired.returnToGarage(a.session) || wire::resupply(expired,mission)) return false;
    // The mission is the sole boss consumer. No legacy lobby phase is active.
    unsigned copies=count==4?3u:2u;
    for(unsigned i=0;i<copies;++i){
        if(host.defeat(a.session,a.sortie,1,1,i)!=ac6::CoopSession::Progress::Ignored ||
           mission.submit(host,a,{2+i,K::Defeat,1,1,i})!=D::Queued) return false;
    }
    auto phase=mission.step(host,a,2,V::Playing);
    if(!phase || phase->action!=A::StartSecond || mission.step(host,a,3,V::Playing)) return false;
    // A prior read cannot fund a new attempt even if the old baseline still matches.
    // The restart (REBOOT READY with the host nearby) consumes no kit; the
    // host spends one of its own in the same tick.
    const unsigned hostKits=host.status()->kits[0];
    const ac6::CoopSession::Event revive[]{{Act::RestartComplete,2,1,1},{Act::RepairUsed,1,0,hostKits}};
    if(hostKits!=2 || !mission.standby(host,a,2,1,1)) return false;
    auto result=mission.resolve(host,a,5,revive);
    if(result.count!=1 || result.revived[0].donor!=1 || result.revived[0].kitsLeft!=2 ||
       host.status()->kits[0]!=1 || host.status()->kits[1]!=2 ||
       !mission.begin(host,retry) || wire::resupply(host,mission)) return false;
    auto previous=*host.status();
    source.event=M::Resupply{a,*host.roster(),previous,previous};
    source.event->after.tick=6;
    source.event->after.kits[0]=2;
    if(mission.resupply(host,retry,source) || host.status()!=previous ||
       !host.returnToGarage(a.session) || !guest.returnToGarage(a.session)) return false;
    M::Attempt fresh;
    if(!launch(host,count,11,fresh) || !mission.begin(host,fresh) ||
       !guest.accept(1,77,fresh.session,fresh.sortie,*host.roster()) ||
       !mission.resolve(host,fresh,1,events).accepted) return false;
    auto reset=wire::recovery(host);
    source.event=fact;
    return reset && wire::receiveRecovery(guest,1,*reset) && guest.status()==before &&
           !mission.resupply(host,fresh,source) && host.status()==before &&
           !receive(guest,*first) && !wire::receiveResupply(guest,fresh,1,first->notice,1,first->status) &&
           guest.status()==before && !wire::resupply(host,mission);
}
} // namespace mission_cases
