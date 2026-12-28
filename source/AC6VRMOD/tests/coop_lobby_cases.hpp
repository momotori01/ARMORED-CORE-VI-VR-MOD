#pragma once
#include "coop_lobby.hpp"
#include "coop_message_cases.hpp"

inline bool coopGuestCases(const ac6::CoopLobby::Roster& hostList){
    using Guest=ac6::CoopGuest;
    using Member=Guest::Member;
    constexpr Member me{2,true,false},owner{1,true,true},third{3,true,false},fourth{4,true,false};
    constexpr Member all[]{third,me,owner,fourth},reordered[]{owner,fourth,third,me};
    constexpr Member fewer[]{owner,me,third},unauth[]{owner,me,third,{4,false,false}};
    constexpr Member extra[]{owner,me,third,fourth,{5,true,true}},dup[]{owner,me,me,third};
    constexpr Member noHost[]{me,third,fourth},noSelf[]{owner,third,fourth};
    auto id=hostList.sessionId,plan=hostList.sortie;
    Guest client(2,77,1);
    if(client.accept(1,77,id,plan,hostList) || client.roster() ||
       client.sync(77,2,1,true,unauth) || client.accept(1,77,id,plan,hostList) ||
       !client.sync(77,2,1,true,all)) return false;
    if(client.accept(3,77,id,plan,hostList) || client.accept(1,88,id,plan,hostList) ||
       client.accept(1,77,id+1,plan,hostList) || client.accept(1,77,id,plan+1,hostList)) return false;
    for(unsigned i=0;i<8;++i){
        auto bad=hostList;
        if(i==0) bad.sessionId=0;
        if(i==1) bad.sortie=0;
        if(i==2) bad.count=3;
        if(i==3) bad.count=~0u;
        if(i==4) bad.members[3]=bad.members[2];
        if(i==5) bad.members[2]=42;
        if(i==6) bad.members[1]=0;
        if(i==7) std::swap(bad.members[0],bad.members[1]);
        if(client.accept(1,77,bad.sessionId,bad.sortie,bad) || client.roster()) return false;
    }
    if(!client.accept(1,77,id,plan,hostList) || client.roster()!=hostList ||
       client.accept(1,77,id,plan,hostList) || client.sync(99,2,1,true,all) ||
       !client.sync(77,2,1,true,reordered) || client.roster()!=hostList) return false;
    // Every guest keeps exactly the host's slot order even when the Steam
    // roster is enumerated differently and guests aren't mutual friends.
    for(Guest::Id g:{3u,4u}){
        Guest other(g,77,1);
        if(!other.sync(77,g,1,true,all) || !other.accept(1,77,id,plan,hostList) ||
           other.roster()!=client.roster()) return false;
    }
    auto lost=client;
    if(lost.sync(77,2,1,true,unauth) || lost.roster() || !lost.sync(77,2,1,true,all) ||
       lost.accept(1,77,id,plan,hostList)) return false;
    for(unsigned i=0;i<8;++i){
        auto stale=client;
        if((i==0 && stale.sync(77,2,3,true,all)) ||
           (i==1 && stale.sync(77,3,1,true,all)) ||
           (i==2 && stale.sync(77,2,1,false,all)) ||
           (i==3 && stale.sync(77,2,1,true,extra)) ||
           (i==4 && stale.sync(77,2,1,true,dup)) ||
           (i==5 && stale.sync(77,2,1,true,noHost)) ||
           (i==6 && stale.sync(77,2,1,true,noSelf)) ||
           (i==7 && stale.sync(77,2,1,true,{})) ||
           stale.roster() || stale.sync(77,2,1,true,all)) return false;
    }
    if(client.returnToGarage(id+1) || !client.returnToGarage(id) || client.roster() ||
       client.accept(1,77,id,plan,hostList)) return false;
    auto next=hostList;
    next.sessionId++;
    if(client.accept(1,77,id+1,plan,next)) return false;
    next.sessionId=id;
    next.sortie++;
    if(client.accept(1,77,id,plan+1,next)) return false;
    next.sessionId++;
    if(!client.accept(1,77,id+1,plan+1,next) ||
       !client.sync(77,2,1,true,fewer) || client.roster()) return false;
    Guest::Roster trio{id+2,plan+2,{1,2,3,4},3};
    if(client.accept(1,77,id+2,plan+2,trio)) return false; // nonzero unused slot
    trio.members[3]=0;
    if(!client.accept(1,77,id+2,plan+2,trio) || client.roster()!=trio) return false;
    // A fourth arrival is outside this sortie, whether verified or pending.
    // Reordering is harmless. Losing a deployed pilot to a replacement isn't.
    constexpr Member replaced[]{owner,me,fourth};
    for(bool verified:{false,true}){
        auto during=client;
        const Member changed[]{me,{4,verified,false},third,owner};
        if(!during.sync(77,2,1,true,changed) || during.roster()!=trio) return false;
        Guest::Status state{1,{0,0,1,0},{2,2,2,0},4};
        auto extraSlot=state;
        extraSlot.shutdown[3]=1;
        if(during.apply(1,77,id+2,plan+2,extraSlot)) return false;
        extraSlot.downMask|=8;
        if(during.apply(1,77,id+2,plan+2,extraSlot) ||
           !during.apply(1,77,id+2,plan+2,state) || during.status()!=state) return false;
        auto returned=during;
        auto nextTrio=trio;
        ++nextTrio.sessionId;
        ++nextTrio.sortie;
        if(!returned.returnToGarage(id+2) || returned.accept(1,77,id+3,plan+3,nextTrio) ||
           !returned.sync(77,2,1,true,fewer) || !returned.accept(1,77,id+3,plan+3,nextTrio))
            return false;
        if(!during.sync(77,2,1,true,fewer) || during.roster()!=trio || during.status()!=state ||
           !during.sync(77,2,1,true,replaced) || during.roster() || during.status()) return false;
    }
    client.close();
    return !client.sync(77,2,1,true,all);
}

inline bool coopLobbyCases(){
    if(!coopMessageCases()) return false;
    using Lobby=ac6::CoopLobby;
    using Member=Lobby::Member;
    using Request=Lobby::Request;
    constexpr Member host{1,true,false},guest{2,true,true},third{3,true,true},fourth{4,true,true};
    constexpr Member solo[]{host},pair[]{host,guest},four[]{guest,fourth,host,third};
    constexpr Member pending[]{host,{2,false,true}},unfriended[]{host,{2,true,false}};
    Lobby room(1,77);
    auto& team=room.session();
    if(room.invited(2,true,true) || room.roster() || room.selectMission(9) ||
       !room.sync(77,1,1,true,solo) || room.invited(2,true,false) ||
       room.invited(0,true,true) || room.invited(1,true,true) || room.invited(2,false,true) ||
       !room.invited(2,true,true) || room.invited(2,true,true) || !room.cancelInvite(2) ||
       room.cancelInvite(2) || !room.sync(77,1,1,true,pair) || team.pilot(2)) return false;
    // A cancelled invitation, a departure during authentication or a revoked
    // friendship all require a new invitation. A member list alone is insufficient.
    if(!room.invited(2,true,true) || !room.sync(77,1,1,true,pending) || team.pilot(2) ||
       !room.sync(77,1,1,true,solo) || !room.sync(77,1,1,true,pair) || team.pilot(2) ||
       !room.invited(2,true,true) || !room.sync(77,1,1,true,unfriended) ||
       !room.sync(77,1,1,true,pair) || team.pilot(2) ||
       !room.invited(2,true,true) || !room.sync(77,1,1,true,pending) ||
       !room.sync(77,1,1,true,pair) || !team.pilot(2) || team.size()!=2) return false;
    if(!room.selectMission(9) || !room.equipHost(101,2)) return false;
    auto plan=team.revision();
    if(room.equipGuest(3,{77,2,plan,1},102,3) || room.equipGuest(1,{77,1,plan,1},102,3) ||
       room.equipGuest(2,{76,2,plan,1},102,3) || room.equipGuest(2,{77,2,plan,0},102,3) ||
       !room.equipGuest(2,{77,2,plan,1},102,3) || room.ready(2,{77,2,plan,2},true)) return false;
    plan=team.revision();
    Request vote{77,2,plan,1};
    if(!room.ready(2,vote,true) || !room.ready(2,{77,2,plan,3},false) ||
       room.ready(2,vote,true) || room.ready(2,{77,2,plan,2},true) ||
       room.launch(plan,1) || !room.ready(2,{77,2,plan,4},true)) return false;
    // A member without a host invitation cannot ride along with ready guests.
    if(!room.sync(77,1,1,true,four) || room.launch(plan,10) || team.size()!=2 ||
       !room.invited(3,true,true) || !room.invited(4,true,true) || room.invited(5,true,true) ||
       !room.sync(77,1,1,true,four) || team.size()!=4 || team.pilot(2)->ready) return false;
    for(unsigned i=3;i<=4;++i)
        if(!room.equipGuest(i,{77,i,team.revision(),1},100+i,2)) return false;
    plan=team.revision();
    for(unsigned i=2;i<=4;++i) if(!room.ready(i,{77,i,plan,1},true)) return false;
    if(room.launch(plan,0) || !room.launch(plan,10) || !team.deployed()) return false;
    auto list=room.roster();
    if(!list || list->sessionId!=10 || list->sortie!=plan || list->count!=4 ||
       room.sync(88,1,1,true,solo) || room.roster()!=list || room.returnToGarage(9) ||
       room.participant(1,1,10,plan) || room.participant(3,2,10,plan) ||
       room.participant(2,2,9,plan) || room.participant(2,2,10,plan-1) ||
       !room.participant(2,2,10,plan) || room.ready(2,{77,2,plan,2},false)) return false;
    for(unsigned i=0;i<4;++i) if(list->members[i]!=team.participant(i)) return false;
    if(!coopGuestCases(*list)) return false;
    auto interrupted=room;
    if(!interrupted.sync(77,1,1,true,pending) || interrupted.roster() ||
       interrupted.session().deployed() || interrupted.session().size()!=1) return false;
    auto revoked=room;
    if(!revoked.sync(77,1,1,true,unfriended) || revoked.roster() ||
       revoked.session().pilot(2) || !revoked.sync(77,1,1,true,pair) ||
       revoked.session().pilot(2)) return false;
    if(!room.sync(77,1,1,true,pair) || room.roster() || team.deployed() || team.size()!=2 ||
       team.pilot(3) || team.pilot(4) || !room.sync(77,1,1,true,four) || team.size()!=2 ||
       !room.sync(77,1,1,true,pair) || !room.selectMission(10) || !room.equipHost(101,1) ||
       !room.equipGuest(2,{77,2,team.revision(),1},102,1)) return false;
    plan=team.revision();
    if(!room.ready(2,{77,2,plan,1},true) || room.launch(plan,10) || room.launch(plan,9) ||
       !room.launch(plan,11)) return false;
    auto pairList=room.roster();
    if(!pairList || pairList->count!=2 || !room.sync(77,1,1,true,four) ||
       room.roster()!=pairList || room.participant(3,3,11,plan) ||
       room.invited(4,true,true) || !room.returnToGarage(11) || room.roster()) return false;
    constexpr Member duplicate[]{host,guest,guest};
    for(unsigned i=0;i<5;++i){
        auto broken=room;
        if((i==0 && broken.sync(77,1,2,true,pair)) ||
           (i==1 && broken.sync(77,2,1,true,pair)) ||
           (i==2 && broken.sync(77,1,1,false,pair)) ||
           (i==3 && broken.sync(77,1,1,true,duplicate)) ||
           (i==4 && broken.sync(77,1,1,true,{})) ||
           broken.session().size() || broken.sync(77,1,1,true,pair)) return false;
    }
    room.close();
    return !room.roster() && !room.session().size() && !room.invited(3,true,true);
}
