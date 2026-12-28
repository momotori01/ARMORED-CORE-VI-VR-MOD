#pragma once
#include "coop.hpp"
#include "coop_pinned.hpp"
#include <algorithm>

inline bool coopRecoveryCases(){
    using Team=ac6::CoopSession;
    using A=Team::Action;
    using E=Team::Event;
    Team base(1);
    if(!base.selectMission(1,99)) return false;
    for(unsigned i=1;i<=4;++i){
        if(i>1 && !base.admit(1,i,true,true)) return false;
        if(!base.equip(i,100+i,i==1?2:1)) return false;
    }
    const auto id=base.revision();
    for(unsigned i=2;i<=4;++i) if(!base.setReady(i,id,true)) return false;
    if(!base.launch(1,id) || !base.knockOut(id,2,0) || !base.knockOut(id,3,0)) return false;
    const auto fresh=base;
    // REBOOT READY comes from the host's own standby only, with an ally that
    // is not down nearby. It latches; the first rescuer keeps the credit.
    if(base.standby(id-1,2,1,1) || base.standby(id,2,0,1) || base.standby(id,2,1,2) ||
       base.standby(id,2,1,3) || base.standby(id,2,1,9) || base.standby(id,1,0,4) ||
       !base.standby(id,2,1,1) || !base.standby(id,2,1,4) || base.pilot(2)->rescuer!=1 ||
       base.pilot(2)->standby!=1 || base.pilot(3)->standby) return false;
    // Pilot 3 has no READY yet. Pilot 4 goes down in the same tick and the
    // host uses a kit: pilot 2 restarts anyway, and no kit is consumed by it.
    const E actions[]={{A::RestartComplete,3,1,1},{A::RestartComplete,2,1,1},
                       {A::RestartComplete,2,1,1},{A::RepairUsed,1,0,2},
                       {A::RepairUsed,1,0,2},{A::Down,4,0}};
    unsigned order[]={0,1,2,3,4,5};
    do {
        auto t=base;
        E batch[6]{};
        for(unsigned i=0;i<6;++i) batch[i]=actions[order[i]];
        if(t.resolve(id-1,100,batch).accepted || t.resolve(id,0,batch).accepted) return false;
        auto one=t.resolve(id,10,batch);
        if(!one.accepted || one.count!=1 || one.revived[0]!=Team::Revival{2,1,1,1} ||
           t.pilot(1)->kits!=1 || t.pilot(2)->down || !t.pilot(3)->down || !t.pilot(4)->down ||
           t.pilot(2)->kits!=1 || t.pilot(4)->kits!=1 || t.pilot(3)->lastAttempt!=1) return false;
        if(t.resolve(id,10,batch).accepted || t.resolve(id,9,batch).accepted ||
           t.resolve(id,11,batch).count || !t.pilot(3)->down) return false;
        // READY arrives for 3: the failed press 1 stays failed, press 2 works.
        E again[]={{A::RestartComplete,3,1,1}};
        if(!t.standby(id,3,1,2) || t.resolve(id,12,again).count) return false;
        E retry[]={{A::RestartComplete,3,1,2},{A::Down,2,0},{A::RestartComplete,5,1,1}};
        auto two=t.resolve(id,13,retry);
        if(two.count!=1 || two.revived[0]!=Team::Revival{3,1,2,1} || t.pilot(3)->down ||
           t.pilot(2)->down || t.pilot(2)->kits!=1 || t.pilot(3)->kits!=1) return false;
    }while(std::next_permutation(order,order+6));

    // READY latches: the rescuer going down in the same batch does not undo it.
    {
        auto t=base;
        E batch[]={{A::Down,1,0},{A::RestartComplete,2,1,1}};
        auto r=t.resolve(id,1,batch);
        if(r.count!=1 || r.revived[0]!=Team::Revival{2,1,1,1} || !t.pilot(1)->down ||
           t.pilot(2)->down) return false;
    }
    // A new shutdown clears READY: the next restart needs a new standby.
    {
        auto t=base;
        E go[]={{A::RestartComplete,2,1,1}};
        if(t.resolve(id,1,go).count!=1 || !t.knockOut(id,2,1) || t.pilot(2)->standby ||
           t.pilot(2)->rescuer) return false;
        E later[]={{A::RestartComplete,2,2,1}};
        if(t.resolve(id,2,later).count || !t.standby(id,2,2,4)) return false;
        E press[]={{A::RestartComplete,2,2,2}};
        auto r=t.resolve(id,3,press);
        if(r.count!=1 || r.revived[0]!=Team::Revival{2,2,4,1}) return false;
    }

    // A wiped squad has no rescuer: no READY, no restart, no kit change.
    auto wipe=fresh;
    E allDown[]={{A::Down,1,0},{A::Down,4,0},{A::RestartComplete,4,1,1},
                 {A::RestartComplete,3,1,1},{A::RestartComplete,2,1,1}};
    auto blocked=wipe.resolve(id,1,allDown);
    if(!blocked.accepted || blocked.count || wipe.pilot(4)->lastAttempt) return false;
    for(unsigned i=1;i<=4;++i){
        if(!wipe.pilot(i)->down || wipe.pilot(i)->kits!=fresh.pilot(i)->kits) return false;
        for(unsigned j=1;j<=4;++j) if(wipe.standby(id,i,1,j)) return false;
    }
    // Two restarts in one batch, each with its own rescuer.
    auto pair=base;
    E both[]={{A::RestartComplete,3,1,1},{A::RestartComplete,2,1,1}};
    if(!pair.standby(id,3,1,4)) return false;
    auto twice=pair.resolve(id,8,both);
    if(twice.count!=2 || twice.revived[0]!=Team::Revival{2,1,1,1} ||
       twice.revived[1]!=Team::Revival{3,1,4,1}) return false;
    for(unsigned i=1;i<=4;++i) if(pair.pilot(i)->kits!=fresh.pilot(i)->kits) return false;
    if(!pair.returnToGarage(1,id) || pair.resolve(id,9,both).accepted ||
       !pair.selectMission(1,99)) return false;
    for(unsigned i=1;i<=4;++i) if(!pair.equip(i,100+i,1)) return false;
    for(unsigned i=2;i<=4;++i) if(!pair.setReady(i,pair.revision(),true)) return false;
    auto next=pair.revision();
    if(!pair.launch(1,next) || !pair.knockOut(next,2,0) || pair.resolve(id,9,both).accepted ||
       pair.standby(id,2,1,1) || !pair.standby(next,2,1,1)) return false;
    return pair.resolve(next,1,both).count==1 && !pair.pilot(2)->down;
}

inline bool coopCases(){
    if(!coopRecoveryCases()) return false;
    using Team=ac6::CoopSession;
    using Boss=Team::Boss;
    using Step=Team::Progress;
    Team empty(0);
    if(empty.admit(0,2,true,true) || empty.selectMission(0,1)) return false;
    for(unsigned n=2;n<=4;++n){
        Team t(1);
        if(!t.equip(1,101,1) || !t.selectMission(1,5) || t.canLaunch() ||
           t.admit(1,0,true,true) || t.admit(1,1,true,true) || t.admit(2,3,true,true) ||
           t.admit(1,2,true,false) || t.admit(1,2,false,true)) return false;
        for(unsigned guest=2;guest<=n;++guest){
            if(!t.admit(1,guest,true,true) || t.setReady(guest,t.revision(),true) ||
               !t.equip(guest,100+guest,1) || t.admit(1,guest,true,true)) return false;
        }
        if((n==4 && t.admit(1,5,true,true)) || t.size()!=n || t.leave(1) ||
           t.selectMission(2,6) || t.mission()!=5 || t.setReady(1,t.revision(),true)) return false;
        auto before=t.revision();
        if(!t.setReady(2,before,true) || !t.selectMission(1,6) || t.pilot(2)->ready ||
           t.setReady(2,before,true) || !t.setReady(2,t.revision(),true) ||
           !t.equip(2,202,2) || t.pilot(2)->ready || t.pilot(1)->loadout!=101 ||
           t.pilot(2)->loadout!=202 || !t.leave(n) || !t.admit(1,n,true,true) ||
           !t.equip(n,100+n,2)) return false;
        auto id=t.revision();
        for(unsigned g=2;g<=n;++g)
            if(t.canLaunch() || !t.setReady(g,id,true)) return false;
        if(!t.canLaunch() || !t.setReady(n,id,false) || t.launch(1,id) ||
           !t.setReady(n,id,true) || t.launch(2,id) || t.launch(1,before) ||
           !t.launch(1,id) || !t.deployed() || t.launch(1,id) || t.admit(1,6,true,true) ||
           t.equip(1,501,3) || t.selectMission(1,7) || t.leave(2) || t.setReady(2,id,false)) return false;

        // A restart needs REBOOT READY and never consumes a kit. Reject stale
        // duplicates and a rescuer that is not the one of this READY.
        if(t.knockOut(before,2,0) || !t.knockOut(id,2,0) || t.knockOut(id,2,0) ||
           t.restart(id,2,1,1) || t.standby(id,2,1,2) || t.standby(id,2,1,9) ||
           !t.standby(id,2,1,1) ||
           t.restart(id,2,1,2) || t.restart(id,2,1,9) || t.restart(id,2,0,1) ||
           !t.restart(id,2,1,1) || t.pilot(2)->down || t.pilot(2)->kits!=2 ||
           t.pilot(1)->kits!=1 || t.restart(id,2,1,1) || t.knockOut(id,2,0) ||
           !t.knockOut(id,2,1) || t.restart(id,2,2,1) || !t.pilot(2)->down) return false;
        if(n>2){
            if(t.restart(id,2,1,3) || !t.standby(id,2,2,3) || !t.restart(id,2,2,3) ||
               t.pilot(2)->down) return false;
        }else if(!t.knockOut(id,1,0) || t.standby(id,2,2,1) || t.restart(id,2,2,1) ||
                 t.restart(id,1,1,2) || t.pilot(2)->kits!=2) return false;

        auto ordinary=t.scale(Boss::TwoPhase);
        unsigned copies=n==4?3u:2u;
        float factor=n==3?1.3f:1.f;
        if(ordinary.enemies!=copies || ordinary.bosses!=copies ||
           ordinary.durability!=factor || ordinary.staggerResistance!=factor ||
           t.scale(Boss::IceWorm).bosses!=1 || t.scale(Boss::IceWorm).enemies!=copies) return false;

        if(!t.beginBoss(id,1,Boss::TwoPhase) || t.beginBoss(id,2,Boss::SinglePhase) ||
           t.defeat(id,1,1,99)!=Step::Ignored || t.defeat(id,1,2,0)!=Step::Ignored) return false;
        for(unsigned stage=1;stage<=2;++stage){
            for(unsigned i=copies;i>0;--i){
                Step expected=i>1?Step::Waiting:stage==1?Step::StartSecond:Step::Complete;
                if(t.defeat(id,1,stage,i-1)!=expected ||
                   t.defeat(id,1,stage,i-1)!=Step::Ignored) return false;
            }
        }
        if(t.beginBoss(id,1,Boss::TwoPhase) || !t.beginBoss(id,2,Boss::IceWorm) ||
           t.defeat(id,1,1,0)!=Step::Ignored || t.defeat(id,2,1,1)!=Step::Ignored ||
           t.defeat(id,2,1,0)!=Step::Complete || t.defeat(id,2,1,0)!=Step::Ignored ||
           !t.beginBoss(id,3,Boss::SinglePhase)) return false;
        for(unsigned slot=0;slot<copies;++slot)
            if(t.defeat(id,3,1,slot)!=(slot+1==copies?Step::Complete:Step::Waiting)) return false;

        if(t.returnToGarage(2,id) || !t.returnToGarage(1,id) || t.deployed() ||
           t.canLaunch() || t.mission() || t.pilot(2)->down || t.pilot(2)->loadout ||
           !t.selectMission(1,6)) return false;
        for(unsigned i=1;i<=n;++i) if(!t.equip(i,100+i,1)) return false;
        for(unsigned i=2;i<=n;++i) if(!t.setReady(i,t.revision(),true)) return false;
        if(!t.launch(1,t.revision()) || t.knockOut(id,1,0) || t.returnToGarage(1,id) ||
           t.beginBoss(id,1,Boss::IceWorm) || !t.beginBoss(t.revision(),1,Boss::IceWorm)) return false;
    }
    return true;
}
