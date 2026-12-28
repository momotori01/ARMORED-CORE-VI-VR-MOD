#pragma once
#include "coop_messages.hpp"
#include <algorithm>

inline bool coopMessageCases(){
    namespace wire=ac6::coopwire;
    using Host=ac6::CoopLobby;
    using Guest=ac6::CoopGuest;
    using Id=Host::Id;
    using Team=ac6::CoopSession;
    using Step=Team::Progress;
    using Action=Team::Action;
    constexpr Id room=0x2000000000055ULL,owner=0x1000000000001ULL;
    constexpr Host::Member all[]={{owner,true,false},{owner+1,true,true},
                                 {owner+2,true,true},{owner+3,true,true}};
    unsigned order[]={0,1,2};
    std::optional<Host::Roster> reference;
    do {
        Host host(owner,room);
        Guest guests[]={{owner+1,room,owner},{owner+2,room,owner},{owner+3,room,owner}};
        if(!host.sync(room,owner,owner,true,{all,1}) || wire::launch(host) ||
           wire::recovery(host) || wire::garage(host)) return false;
        for(unsigned i=0;i<3;++i){
            if(!host.invited(owner+1+i,true,true) ||
               !guests[i].sync(room,owner+1+i,owner,true,all)) return false;
        }
        if(!host.sync(room,owner,owner,true,all)) return false;
        auto prepare=[&](){
            if(!host.selectMission(3) || host.equipHost(101,65536) || !host.equipHost(101,2))
                return false;
            for(unsigned i:order){
                Id user=owner+1+i;
                if(!host.equipGuest(user,{room,user,host.session().revision(),1},102+i,1)) return false;
            }
            return true;
        };
        auto votes=[&](Id plan){
            for(unsigned i:order){
                Id user=owner+1+i;
                auto msg=wire::ready({room,user,plan,1},true);
                if(wire::receiveReady(host,owner,msg) || !wire::receiveReady(host,user,msg) ||
                   wire::receiveReady(host,user,msg)) return false;
            }
            return true;
        };
        if(!prepare()) return false;
        auto plan=host.session().revision();
        constexpr Id session=0x3000000000123ULL;
        auto ready=wire::ready({room,owner+1,plan,1},true);
        // Exercise the exact-length rule before any replay guard could reject
        // these valid packets for unrelated reasons.
        auto rejectsSizes=[](const wire::Packet& p,auto consume){
            for(unsigned n=0;n<p.size();++n) if(consume(wire::Input(p).first(n))) return false;
            std::array<std::uint8_t,81> over{};
            std::copy(p.begin(),p.end(),over.begin());
            return !consume(over);
        };
        if(!rejectsSizes(ready,[&](wire::Input p){return wire::receiveReady(host,owner+1,p);}))
            return false;
        for(unsigned j:{0u,3u,4u,5u,6u,7u,8u,16u,24u,40u,79u}){
            auto bad=ready;bad[j]^=0x80;
            if(wire::receiveReady(host,owner+1,bad)) return false;
        }
        if(!votes(plan) || !host.launch(plan,session)) return false;
        auto list=host.roster();
        auto launch=wire::launch(host);
        if(!list || !launch || (reference && reference!=list)) return false;
        reference=list;
        auto& guest=guests[0];
        if(!rejectsSizes(*launch,[&](wire::Input p){
            return wire::receiveLaunch(guest,owner,session,plan,p);
        })) return false;
        auto bad=*launch;
        bad[5]=255;
        if(wire::receiveLaunch(guest,owner,session,plan,bad) ||
           wire::receiveLaunch(guest,owner+1,session,plan,*launch)) return false;
        for(unsigned i:order){
            if(!wire::receiveLaunch(guests[i],owner,session,plan,*launch) ||
               guests[i].roster()!=list || wire::receiveLaunch(guests[i],owner,session,plan,*launch))
                return false;
        }
        // Boss events and damage are local to the host, never guest assertions.
        if(host.beginBoss(session-1,plan,1,Team::Boss::TwoPhase) ||
           !host.beginBoss(session,plan,1,Team::Boss::TwoPhase) ||
           host.defeat(session,plan+1,1,1,0)!=Step::Ignored ||
           host.defeat(session,plan,1,1,3)!=Step::Ignored) return false;
        for(unsigned i=0;i<3;++i){
            if(host.defeat(session,plan,1,1,order[i])!=(i==2?Step::StartSecond:Step::Waiting) ||
               host.defeat(session,plan,1,1,order[i])!=Step::Ignored) return false;
        }
        Team::Event damage[]={{Action::Down,owner+1,0}};
        if(host.resolve(session,plan-1,1,damage).accepted || wire::recovery(host) ||
           !host.resolve(session,plan,1,damage).accepted) return false;
        auto down=wire::recovery(host);
        if(!down || !wire::receiveRecovery(guest,owner,*down) ||
           guest.status()!=host.status() || guest.status()->downMask!=2) return false;
        wire::RestartInbox inbox;
        auto press=wire::restart(room,*list,owner+1,1,1);
        if(!rejectsSizes(press,[&](wire::Input p){return inbox.receive(host,owner+1,1,p);}))
            return false;
        if(inbox.receive(host,owner+2,1,press) || inbox.receive(host,owner+1,2,press) ||
           !inbox.receive(host,owner+1,1,press) || inbox.receive(host,owner+1,1,press) ||
           inbox.events(host).size()!=1) return false;
        // The press only succeeds with the host's own REBOOT READY. No kit is
        // consumed: the guest keeps its 1, the host keeps its 2.
        if(host.standby(session,plan,owner+1,1,owner+1) ||
           !host.standby(session,plan,owner+1,1,owner)) return false;
        auto result=host.resolve(session,plan,2,inbox.events(host));
        inbox.clear();
        if(result.count!=1 || result.revived[0]!=Team::Revival{owner+1,1,owner,1} ||
           inbox.receive(host,owner+1,1,press) || host.resolve(session,plan,2,damage).accepted)
            return false;
        auto restored=wire::recovery(host);
        auto end=wire::garage(host);
        if(!restored || !end) return false;
        if(!rejectsSizes(*restored,[&](wire::Input p){return wire::receiveRecovery(guest,owner,p);}) ||
           !rejectsSizes(*end,[&](wire::Input p){return wire::receiveGarage(guest,owner,p);})) return false;
        // Two guests receive the latest absolute snapshot before the damage.
        // All paths converge even with delayed duplicate packets.
        for(unsigned i:order){
            auto& g=guests[i];
            bad=*restored; bad[6]=0x10;
            if(wire::receiveRecovery(g,owner,bad) || wire::receiveRecovery(g,owner+1,*restored) ||
               !wire::receiveRecovery(g,owner,*restored) || wire::receiveRecovery(g,owner,*down) ||
               wire::receiveRecovery(g,owner,*restored) || g.status()!=host.status() ||
               !g.status() || g.status()->downMask || g.status()->kits[0]!=2) return false;
        }
        bad=*restored;bad[32]=3;bad[72]=3; // a newer tick cannot add a kit
        if(wire::receiveRecovery(guest,owner,bad)) return false;
        bad=*down;bad[32]=3;
        if(wire::receiveRecovery(guest,owner,bad) || guest.status()!=host.status()) return false;
        if(!host.returnToGarage(session) || host.status() || !prepare()) return false;
        auto next=host.session().revision();
        if(wire::receiveReady(host,owner+1,ready) || !votes(next) ||
           !host.launch(next,session+1) || host.status()) return false;
        auto again=wire::launch(host);
        if(!again) return false;
        for(unsigned i:order){
            auto& g=guests[i];
            if(wire::receiveGarage(g,owner+2,*end) || !wire::receiveGarage(g,owner,*end) ||
               wire::receiveGarage(g,owner,*end) || g.status() ||
               wire::receiveLaunch(g,owner,session,plan,*launch) ||
               !wire::receiveLaunch(g,owner,session+1,next,*again) ||
               wire::receiveRecovery(g,owner,*restored) || wire::receiveGarage(g,owner,*end) ||
               g.roster()!=host.roster() || g.status()) return false;
        }
        if(!host.resolve(session+1,next,1,damage).accepted || inbox.receive(host,owner+1,1,press) ||
           host.resolve(session,plan,99,damage).accepted || !host.session().pilot(owner+1)->down ||
           host.session().pilot(owner)->kits!=2) return false;
    }while(std::next_permutation(order,order+3));
    return true;
}
