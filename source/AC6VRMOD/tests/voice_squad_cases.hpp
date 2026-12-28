#pragma once
#include "voice_squad.hpp"
#include "coop_messages.hpp"

inline bool voiceSquadCases(){
    using Frame=ac6::VoiceSquad;
    using Host=ac6::CoopLobby;
    using Guest=ac6::CoopGuest;
    using Team=ac6::CoopSession;
    using Sample=ac6::VoiceDamage::Sample;
    namespace wire=ac6::coopwire;
    constexpr Host::Id server=101,me=303,actor=901,lobby=11,session=27;
    constexpr Frame::Time now=2'000'000'000;
    constexpr Host::Member self{server,true,false},friendA{202,true,true},friendB{me,true,true};
    constexpr Host::Member all[]{friendB,self,friendA};
    Host host(server,lobby);
    Guest guest(me,lobby,server);
    if(!host.sync(lobby,server,server,true,{&self,1}) ||
       !host.invited(friendA.id,true,true) || !host.invited(me,true,true) ||
       !host.sync(lobby,server,server,true,all) || !guest.sync(lobby,me,server,true,all)) return false;
    auto setup=[&](Host::Id token){
        if(!host.selectMission(9) || !host.equipHost(1,3)) return false;
        for(auto id:{friendA.id,me})
            if(!host.equipGuest(id,{lobby,id,host.session().revision(),1},id,2)) return false;
        auto plan=host.session().revision();
        for(auto id:{friendA.id,me}) if(!host.ready(id,{lobby,id,plan,1},true)) return false;
        if(!host.launch(plan,token)) return false;
        auto launch=wire::launch(host);
        return launch && wire::receiveLaunch(guest,server,token,plan,*launch);
    };
    if(Frame::from(guest,me,now,now) || !setup(session) ||
       Frame::from(host,server,now,now) || Frame::from(guest,me,now,now)) return false;
    auto plan=host.session().revision();
    auto publish=[&](Host::Id tick,std::span<const Team::Event> events){
        if(!host.resolve(session,plan,tick,events).accepted) return false;
        auto update=wire::recovery(host);
        return update && wire::receiveRecovery(guest,server,*update);
    };
    Team::Event other[]={{Team::Action::Down,friendA.id,0}};
    if(!publish(1,other)) return false;
    const Sample clean{now-5,actor,8000,9000,true};
    auto remote=Frame::from(guest,me,now,now-1,actor,clean);
    auto local=Frame::from(host,server,now,now);
    if(!remote || !local || remote->down || local->down || !remote->health ||
       !remote->health->acsStaggered || local->health || remote->frameNs!=now ||
       remote->room.self!=me || remote->room.peers[0]!=server ||
       remote->room.peers[1]!=friendA.id || remote->room.count!=2 ||
       remote->room.session!=session || remote->room.sortie!=plan ||
       local->room.self!=server || local->room.peers[1]!=me) return false;
    // Being on the roster does not grant the right to speak as another pilot.
    if(Frame::from(host,me,now,now) || Frame::from(guest,friendA.id,now,now) ||
       Frame::from(guest,server,now,now) || Frame::from(guest,0,now,now) ||
       Frame::from(host,server,now,0) || Frame::from(host,server,now,now+1) ||
       Frame::from(guest,me,now,now-Frame::expiryNs) ||
       !Frame::from(guest,me,now,now-Frame::expiryNs+1)) return false;
    for(Sample bad:{Sample{now,me,8000,9000,true},Sample{now,actor,0,9000,true},
                    Sample{now,actor,9100,9000,true},Sample{now,actor,-1,9000,false},
                    Sample{now,actor,1,0,false},Sample{now+1,actor,1,1,true},
                    Sample{now-150'000'000,actor,1,1,true},Sample{0,actor,1,1,true}}){
        auto status=Frame::from(guest,me,now,now,actor,bad);
        if(!status || status->down || status->health) return false;
    }
    Team::Event mine[]={{Team::Action::Down,me,0}};
    if(!publish(2,mine)) return false;
    remote=Frame::from(guest,me,now,now,actor,clean);
    local=Frame::from(host,server,now,now);
    if(!remote || !remote->down || remote->health || !local || local->down) return false;
    auto lost=guest;
    constexpr Host::Member revoked[]{self,friendA,{me,false,true}};
    if(lost.sync(lobby,me,server,true,revoked) || Frame::from(lost,me,now,now)) return false;
    Team::Event restart[]={{Team::Action::RestartComplete,me,1,1}};
    if(!host.standby(session,plan,me,1,server) || !publish(3,restart)) return false;
    remote=Frame::from(guest,me,now,now);
    if(!remote || remote->down) return false;
    Team::Event hostDown[]={{Team::Action::Down,server,0}};
    if(!publish(4,hostDown)) return false;
    local=Frame::from(host,server,now,now);
    if(!local || !local->down) return false;
    auto previous=wire::recovery(host);
    auto finish=wire::garage(host);
    if(!previous || !finish || !host.returnToGarage(session) ||
       !wire::receiveGarage(guest,server,*finish) || Frame::from(host,server,now,now) ||
       Frame::from(guest,me,now,now) || !setup(session+1) ||
       wire::receiveRecovery(guest,server,*previous) || Frame::from(guest,me,now,now)) return false;
    if(!host.resolve(session+1,host.session().revision(),1,{}).accepted) return false;
    auto fresh=wire::recovery(host);
    if(!fresh || !wire::receiveRecovery(guest,server,*fresh)) return false;
    remote=Frame::from(guest,me,now,now);
    return remote && remote->room.session==session+1 && !remote->down;
}
