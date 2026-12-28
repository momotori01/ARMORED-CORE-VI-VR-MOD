#pragma once
// Include after coop_steam_garage_cases.hpp in the local mock-SDK runner.
#include "coop_mission_launch.hpp"
#include "coop_mission_stage_cases.hpp"
#include "coop_mission_restart.hpp"
#include "coop_mission_relay.hpp"
#include "coop_mission_checkpoint_cases.hpp"

namespace {
void missionLaunchCases(unsigned players,bool loseHost,bool leaveDuringRetry=false){
    using M=CoopMission;
    using Link=CoopMissionLaunch;
    using Prep=CoopPrep;
    using V=M::View;
    using K=M::Kind;
    using Act=M::Action;
    const unsigned peers=players-1;
    Client h(leader,100+players);
    h.host();
    std::array<std::unique_ptr<GaragePilot>,3> p;
    std::array<std::unique_ptr<Link>,3> receiver;
    for(unsigned i=0;i<peers;++i)
        p[i]=std::make_unique<GaragePilot>(h,i+1,h.entry.generation,players);
    h.api.size=players;
    for(unsigned i=0;i<peers;++i){
        auto& g=*p[i];
        g.join();
        CHECK(h.bridge.ready(g.hr));
        receiver[i]=std::make_unique<Link>(g.gr,g.outbound,g.garage,g.prep,g.guest.gate);
    }
    Prep host(leader);
    M mission;
    Id serial=0;
    auto lobby=[&]() -> CoopLobby& {
        CHECK(h.gate.refresh(h.entry));
        auto* l=h.gate.host(h.entry);
        CHECK(l);
        return *l;
    };
    auto project=[&](){
        auto& l=lobby();
        return Prep::View{h.entry,++serial,CoopMenu::project(l,leader,h.gate.memberCount(h.entry)),
                          l.session().pilot(leader)->kits};
    };
    CHECK(host.open(Prep::Origin::Garage,true) && host.enter(leader,project()));
    std::int64_t accepted=1;
    auto poll=[&](unsigned i){
        auto& g=*p[i];
        auto packet=g.inbound.pop();
        accepted+=1'000'000;
        if(i) CHECK(g.session.receiveMission(*receiver[0],g.gr,packet,g.lookup(),accepted)==Event::Rejected);
        return g.session.receiveMission(*receiver[i],g.gr,packet,g.lookup(),accepted);
    };
    auto views=[&](){
        CHECK(host.refresh(project()));
        for(unsigned i=0;i<peers;++i){
            CHECK(p[i]->host.publish() && poll(i)==Event::View);
            CHECK(p[i]->garage.step()==Garage::Step::Lobby && !receiver[i]->pending());
        }
    };
    auto choose=[&](const Prep::Catalog& c){
        Id token=host.show(c);
        CHECK(token);
        CHECK(!host.key(token,Prep::Key::Released) && host.key(token,Prep::Key::Accept));
        CHECK(host.chooseHost(token,c,h.gate));
    };
    views();
    std::array<Link::Load,3> previous{};
    Bytes oldNotice;
    std::array<Bytes,3> oldReturn,oldStatus;
    std::array<Id,3> leases{};
    auto deliver=[&](unsigned i,const Bytes& b){
        auto& g=*p[i];
        accepted+=1'000'000;
        return g.session.receiveMission(*receiver[i],g.gr,b,g.lookup(),accepted);
    };
    Prep::Launch former{};
    for(unsigned round=0;round<8;++round){
        const Id session=400+round;
        Prep::Catalog own{leader,session,A::Garage,{{88,"test",3,true}}};
        Prep::Catalog missions{leader,session,A::Mission,{{21+round%2,"mission",0,true}}};
        choose(missions);
        choose(own);
        views();
        for(unsigned i=0;i<peers;++i){
            auto& g=*p[i];
            CHECK(g.key(Key::Neutral).step==Garage::Step::Lobby);
            g.choose();
            CHECK(g.process(g.outbound.pop())==Event::Equipment && poll(i)==Event::View);
            CHECK(!g.prep.waiting());
            views();
        }
        for(unsigned i=0;i<peers;++i){
            auto& g=*p[i];
            CHECK(!host.enabled(A::Sortie) && g.garage.ready(g.gear));
            CHECK(g.process(g.outbound.pop())==Event::Ready && poll(i)==Event::View);
            CHECK(g.prep.ui().checked() && !g.prep.waiting());
            views();
        }
        auto launch=host.sortie(h.gate,session,missions,own);
        CHECK(launch && host.status()==Prep::Status::Loading);
        CHECK(!publishMissionLaunch(h.gate,h.entry,host,mission,*launch,p[0]->host));
        CHECK(p[0]->inbound.packets.empty());
        if(round){
            CHECK(!host.begin(h.entry,h.gate,former,mission));
            CHECK(!host.failed(h.entry,h.gate,former));
        }
        former=*launch;
        using Stage=CoopMissionStage;
        using Result=Stage::Result;
        using Signal=Stage::Signal;
        const Stage::Scope local{session,h.entry,leader,leader,0,launch->attempt};
        MockStage source;
        auto reservation=MockStage::frame(session,1);
        auto observer=Stage::host(reservation,h.entry,leader,*launch);
        auto update=[&](Id core){return observer.hostFrame(MockStage::frame(session,core),source,h.gate,host,mission);};
        verifyTrainingVeto(host,h.entry,h.gate,mission,*launch,local);
        if(!round){
            auto wrong=h.entry;
            ++wrong.generation;
            auto old=Stage::host(reservation,wrong,leader,*launch);
            CHECK(old.hostFrame(MockStage::frame(session,2),source,h.gate,host,mission)==Result::Expired);
            CHECK(!source.reads);
        }
        CHECK(update(2)==Result::Waiting);
        source.proof=Stage::Transition{local,3,launch->attempt.mission,Signal::MissionPlayable};
        CHECK(update(3)==Result::Waiting);
        source.proof->signal=Signal::MissionLoading;
        CHECK(update(4)==Result::Ignored); // stale local frame
        source.proof->core=5;
        source.proof->observedMission++;
        CHECK(update(5)==Result::Ignored);
        source.proof=Stage::Transition{local,6,launch->attempt.mission,Signal::MissionLoading};
        CHECK(update(6)==Result::Waiting && host.status()==Prep::Status::Loading);
        source.proof->signal=Signal::MissionPlayable;
        CHECK(update(6)==Result::Ignored);
        source.proof->core=7;
        ++source.proof->captured.entry.generation;
        CHECK(update(7)==Result::Ignored);
        source.proof->captured=local;
        source.proof->core=8;
        if(round==1){
            source.proof->signal=Signal::MissionFailed;
            CHECK(update(8)==Result::Failed && update(9)==Result::Expired);
            CHECK(!host.begin(h.entry,h.gate,*launch,mission));
            CHECK(!publishMissionLaunch(h.gate,h.entry,host,mission,*launch,p[0]->host));
            views();
            continue;
        }
        CHECK(update(8)==Result::Started && update(9)==Result::Expired);
        CHECK(!host.begin(h.entry,h.gate,*launch,mission));
        auto a=launch->attempt;
        if(!round){
            // Another independently admitted host with the same numeric room,
            // generation, local pilot and guest is still not this authority.
            Client shadow(leader,h.entry.generation);
            shadow.host();
            CHECK(shadow.bridge.invite(shadow.entry,leader+1,1)==Send::Recorded);
            shadow.api.size=2;
            CHECK(shadow.gate.refresh(shadow.entry));
            auto route=p[0]->hr;
            LinkQueue wire(route);
            Host unrelated(route,wire,shadow.gate);
            CHECK(!publishMissionLaunch(h.gate,h.entry,host,mission,*launch,unrelated));
            CHECK(wire.packets.empty() && unrelated.publish());
        }
        CHECK(a.mission==missions.rows.front().id && mission.current(lobby(),a));
        std::array<Link::Load,3> loads{};
        for(unsigned i=0;i<peers;++i){
            CHECK(publishMissionLaunch(h.gate,h.entry,host,mission,*launch,p[i]->host));
            CHECK(poll(i)==Event::Staged && !receiver[i]->pending());
            CHECK(poll(i)==Event::Launch && p[i]->garage.step()==Garage::Step::Deployed);
            CHECK(!p[i]->radio.frame(accepted));
            auto pending=receiver[i]->pending();
            CHECK(pending && pending->attempt==a && pending->origin==p[i]->gr);
            loads[i]=*pending;
            auto wrong=*pending;
            ++wrong.origin.connection;
            CHECK(!receiver[i]->loaded(wrong) && !receiver[i]->close(wrong.origin));
            wrong=*pending;
            ++wrong.attempt.number;
            CHECK(!receiver[i]->loaded(wrong));
            if(round) CHECK(!receiver[i]->loaded(previous[i]));
        }
        // A real host status may arrive before local load success. Accept it
        // for the roster, never use it as local load proof or a voice lease.
        CHECK(mission.resolve(lobby(),a,1,{}).accepted);
        for(unsigned i=0;i<peers;++i){
            auto& g=*p[i];
            CHECK(g.host.recovery());
            auto b=g.inbound.pop();
            CHECK(g.session.receive(g.gr,b,g.lookup(),accepted)==Event::Rejected);
            if(!oldStatus[i].empty()){
                auto stale=oldStatus[i];
                std::copy_n(b.begin()+40,8,stale.begin()+40);
                CHECK(deliver(i,stale)==Event::Rejected);
            }
            oldStatus[i]=b;
            CHECK(deliver(i,b)==Event::Recovery);
            CHECK(g.guest.gate.guest(g.gr.entry)->status()==lobby().status());
            CHECK(!g.radio.frame(accepted) && receiver[i]->pending()==loads[i]);
        }
        using Relay=CoopMissionRelay;
        using RS=Relay::State;
        std::array<Host*,3> destinations{};
        for(unsigned i=0;i<peers;++i) destinations[i]=&p[i]->host;
        auto targets=std::span(destinations).first(peers);
        std::optional<Relay> relay(std::in_place,h.gate,h.entry,mission,a);
        auto advance=[&](M::Event e,Act action){
            CHECK(mission.submit(lobby(),a,e)==M::Delivery::Queued);
            auto r=relay->step(targets,e.sequence,V::Playing);
            CHECK(r.state==RS::Delivered && r.command && r.command->action==action);
        };
        advance({1,K::IceWorm,1},Act::StartBoss);
        auto oldWorm=relay->activeStage();
        CHECK(oldWorm && oldWorm->count==1 && oldWorm->boss==M::Boss::IceWorm);
        if(loseHost){
            for(unsigned i=0;i<peers;++i){
                auto& g=*p[i];
                auto& link=*receiver[i];
                CHECK(poll(i)==Event::MissionWait && link.waiting());
                g.guest.api.host=g.id; // SDK invalidates this admission first
                CHECK(!g.session.refresh() && !g.session.refreshMission(link,g.gr));
                CHECK(!link.waiting() && !link.pending() && !link.nextSequence());
                CHECK(!link.loaded(loads[i]) && !link.close(g.gr));
                CHECK(link.resume()==Event::Rejected && !g.radio.frame(accepted));
            }
            return;
        }
        if(round==5){
            // Host returns while a guest is still blocked on its first
            // progress packet. Wrong body/route/serial must leave it pinned.
            for(unsigned i=0;i<peers;++i){
                auto& g=*p[i];
                auto& link=*receiver[i];
                auto late=Stage::guest(reservation,loads[i]);
                auto blocked=g.inbound.pop();
                CHECK(deliver(i,blocked)==Event::MissionWait && link.waiting());
                CHECK(g.host.garage());
                auto back=g.inbound.pop();
                auto stale=oldReturn[i];
                CHECK(!stale.empty());
                std::copy_n(back.begin()+40,8,stale.begin()+40);
                CHECK(deliver(i,stale)==Event::Rejected);
                stale=back;
                std::copy_n(blocked.begin()+40,8,stale.begin()+40);
                CHECK(deliver(i,stale)==Event::Rejected);
                auto r=g.gr;
                ++r.connection;
                CHECK(g.session.receiveMission(link,r,back,g.lookup(),accepted)==Event::Rejected);
                CHECK(link.waiting() && link.pending()==loads[i] && !g.radio.frame(accepted));
                CHECK(deliver(i,back)==Event::Garage);
                CHECK(!link.waiting() && !link.pending() && !link.nextSequence());
                CHECK(deliver(i,blocked)==Event::Rejected && link.resume()==Event::Rejected);
                CHECK(!link.loaded(loads[i]) && !link.failed(loads[i]));
                MockStage fresh;
                CHECK(late.guestFrame(MockStage::frame(session,2),fresh,link)==Result::Expired);
                CHECK(!fresh.reads && !g.radio.frame(accepted));
            }
            CHECK(lobby().returnToGarage(session));
            views();
            previous=loads;
            continue;
        }
        if(round==7){
            for(unsigned i=0;i<peers;++i){
                CHECK(poll(i)==Event::MissionWait && receiver[i]->waiting());
                CHECK(!receiver[i]->failed(previous[i]) && receiver[i]->pending()==loads[i]);
            }
            for(unsigned i=0;i<peers;++i) p[i]->inbound.full=true;
            CHECK(relay->wormFinal(*oldWorm,2)==M::Delivery::Queued);
            CHECK(relay->step(targets,2,V::Playing).state==RS::Blocked && relay->waiting());
            for(unsigned i=0;i<peers;++i) p[i]->inbound.full=false;
            // Current initial load failed on one guest. Other guests see the
            // independently verified loss while waiting for their own load.
            auto& last=*receiver[peers-1];
            auto r=loads[peers-1].origin;
            auto failed=Stage::guest(reservation,loads[peers-1]);
            MockStage error;
            error.proof=Stage::Transition{{session,r.entry,r.local,r.peer,r.connection,a},2,a.mission,
                                          Signal::MissionFailed};
            CHECK(failed.guestFrame(MockStage::frame(session,2),error,last)==Result::Failed);
            CHECK(failed.guestFrame(MockStage::frame(session,3),error,last)==Result::Expired);
            CHECK(!receiver[peers-1]->waiting());
            auto& lost=*p[peers-1];
            CHECK(!lost.session.refreshMission(last,lost.gr) && !lost.radio.frame(accepted));
            h.api.size=players-1;
            CHECK(h.gate.left(h.entry,leader+peers) && !mission.sync(lobby()));
            CHECK(mission.status()==M::State::Detached && !lobby().roster());
            CHECK(relay->step(targets,4,V::Playing).state==RS::Expired && !relay->waiting());
            CHECK(!relay->activeStage() && relay->wormFinal(*oldWorm,3)==M::Delivery::Rejected);
            for(unsigned i=0;i+1<peers;++i){
                p[i]->guest.api.size=players-1;
                CHECK(receiver[i]->resume()==Event::Rejected && !receiver[i]->waiting());
                CHECK(!receiver[i]->loaded(loads[i]) && !receiver[i]->pending());
                CHECK(p[i]->host.publish() && poll(i)==Event::View);
                CHECK(p[i]->garage.step()==Garage::Step::Lobby && !p[i]->prep.ui().checked());
            }
            break;
        }
        for(unsigned i=0;i<peers;++i){
            auto& g=*p[i];
            auto& link=*receiver[i];
            auto b=g.inbound.pop();
            if(i==0 && !oldNotice.empty()){
                Bytes stale=oldNotice;
                std::copy_n(b.begin()+40,8,stale.begin()+40);
                CHECK(deliver(i,stale)==Event::Rejected);
            }
            CHECK(deliver(i,b)==Event::MissionWait && link.waiting());
            CHECK(link.resume()==Event::MissionWait);
            auto guestStage=Stage::guest(reservation,loads[i]);
            auto binding=Stage::Scope{session,g.gr.entry,g.gr.local,g.gr.peer,g.gr.connection,a};
            MockStage observed;
            observed.proof=Stage::Transition{binding,2,a.mission,Signal::MissionLoading};
            CHECK(guestStage.guestFrame(MockStage::frame(session,2),observed,link)==Result::Waiting);
            observed.proof=Stage::Transition{binding,3,a.mission,Signal::MissionPlayable};
            ++observed.proof->captured.connection;
            CHECK(guestStage.guestFrame(MockStage::frame(session,3),observed,link)==Result::Ignored);
            CHECK(!link.nextSequence() && link.waiting());
            observed.proof=Stage::Transition{binding,4,a.mission,Signal::MissionPlayable};
            ++observed.proof->observedMission;
            CHECK(guestStage.guestFrame(MockStage::frame(session,4),observed,link)==Result::Ignored);
            CHECK(!link.playing() && link.pending()==loads[i] && !g.radio.frame(accepted));
            observed.proof=Stage::Transition{binding,5,a.mission,Signal::MissionPlayable};
            CHECK(guestStage.guestFrame(MockStage::frame(session,5),observed,link)==Result::Started);
            CHECK(link.playing()==a && g.session.refreshMission(link,g.gr));
            CHECK(!g.radio.frame(accepted));
            CHECK(!link.loaded(loads[i]));
            CHECK(link.resume()==Event::MissionProgress && !link.waiting());
            CHECK(link.resume()==Event::Rejected);
            CHECK(deliver(i,b)==Event::Rejected);
            if(i==0 && !oldNotice.empty()) CHECK(deliver(i,oldNotice)==Event::Rejected);
            CHECK(!link.step(loads[i],1,V::Movie));
            auto c=link.step(loads[i],2,V::Playing);
            CHECK(c && c->action==Act::StartBoss && c->copies==1 && c->attempt==a);
            if(!i) oldNotice=b;
        }
        const CoopSession::Event down[]{{CoopSession::Action::Down,leader+1,0}};
        CHECK(mission.resolve(lobby(),a,2,down).accepted);
        auto status=[&](){
            for(unsigned i=0;i<peers;++i){
                CHECK(p[i]->host.recovery() && poll(i)==Event::Recovery);
                CHECK(p[i]->guest.gate.guest(p[i]->guest.entry)->status()==lobby().status());
                auto& g=*p[i];
                auto squad=g.radio.frame(accepted);
                CHECK(squad && squad->room.self==g.id && squad->room.voiceLease);
                CHECK(squad->room.session==a.session && squad->room.sortie==a.sortie);
                CHECK(!squad->health && squad->room.voiceLease>leases[i]);
                leases[i]=squad->room.voiceLease;
                auto wrong=g.gr;
                ++wrong.connection;
                CHECK(!g.session.refreshMission(*receiver[i],wrong) && g.radio.valid(leases[i]));
                CHECK(squad->down==bool(lobby().status()->downMask & (1u<<(i+1))));
                using Health=VoiceLocalHealth;
                const Id actor=500+i;
                Health::Stamp at{Id(accepted),accepted/100,accepted};
                Health::Reading value{{squad->room.voiceLease,g.id,actor},at,750,1000,Health::Posture::Stable};
                CHECK(g.session.localHealth(g.guest.entry,accepted,actor,at,value));
                auto updated=g.radio.frame(accepted);
                CHECK(updated && bool(updated->health)==!squad->down);
            }
        };
        status();
        auto& downed=*p[0];
        auto& controls=*receiver[0];
        CHECK(!controls.requestRestart(loads[0],2,1));
        if(peers>1) CHECK(!receiver[1]->requestRestart(loads[1],1,1));
        CHECK(controls.requestRestart(loads[0],1,1));
        auto oldPress=downed.outbound.pop();
        CHECK(oldPress.size()==128 && control::detail::get(oldPress,40)>2);
        CHECK(downed.host.receiveRestart(downed.hr,oldPress,mission,{a,2,3,leader+1,1,1})==Event::RestartQueued);
        // A cutscene can leave an entire encounter pending on every guest.
        // Confirm the last hit on the host, then restart before local playback.
        Id seq=2;
        CHECK(relay->wormFinal(*oldWorm,seq)==M::Delivery::Queued);
        auto finished=relay->step(targets,seq,V::Playing);
        CHECK(finished.state==RS::Delivered && finished.command &&
              finished.command->action==Act::EncounterComplete);
        auto drain=[&](){
            for(unsigned i=0;i<peers;++i) CHECK(poll(i)==Event::MissionProgress);
        };
        drain();
        if(leaveDuringRetry || round==2 || round==3 || round==6){
            advance({++seq,K::TwoPhase,2},Act::StartBoss);
            drain();
            auto stage=relay->activeStage();
            std::array<Id,3> team{30,31,32};
            const auto count=players==4?3u:2u;
            CHECK(stage && stage->count==count && relay->bind(*stage,std::span(team).first(count)));
            for(unsigned i=0;i<count;++i){
                CHECK(relay->defeat(*stage,++seq,team[i])==M::Delivery::Queued);
                auto phase=relay->step(targets,seq,V::Playing);
                CHECK(phase.state==RS::Delivered && bool(phase.command)==(i+1==count));
                if(phase.command) CHECK(phase.command->action==Act::StartSecond && phase.command->copies==count);
                drain();
            }
            for(unsigned i=0;i<peers;++i){
                auto& link=*receiver[i];
                auto endWorm=link.step(loads[i],3,V::Playing);
                CHECK(endWorm && endWorm->action==Act::EncounterComplete);
                auto startBoss=link.step(loads[i],4,V::Playing);
                CHECK(startBoss && startBoss->action==Act::StartBoss);
            }
        }
        for(unsigned i=0;i<peers;++i) CHECK(!receiver[i]->step(loads[i],5,V::Movie));
        // A blocked fan-out still expires with its original attempt.
        downed.inbound.full=true;
        CHECK(mission.submit(lobby(),a,{++seq,K::Wave,1})==M::Delivery::Queued);
        CHECK(relay->step(targets,seq,V::Playing).state==RS::Blocked && relay->waiting());
        downed.inbound.full=false;
        for(unsigned i=1;i<peers;++i) CHECK(poll(i)==Event::MissionProgress);
        ++a.number;
        CHECK(mission.begin(lobby(),a));
        CHECK(relay->step(targets,seq+1,V::Playing).state==RS::Expired && !relay->waiting());
        CHECK(downed.inbound.packets.empty());
        relay.emplace(h.gate,h.entry,mission,a);
        CHECK(!publishMissionLaunch(h.gate,h.entry,host,mission,*launch,p[0]->host));
        advance({1,K::IceWorm,1},Act::StartBoss);
        for(unsigned i=0;i<peers;++i){
            auto& link=*receiver[i];
            auto& g=*p[i];
            auto b=g.inbound.pop();
            CHECK(deliver(i,b)==Event::MissionWait);
            CHECK(!link.playing() && !g.radio.valid(leases[i]) && !g.radio.frame(accepted));
            CHECK(!link.requestRestart(loads[i],1,2));
            const auto oldNext=link.nextSequence();
            CHECK(link.resume()==Event::MissionWait);
            CHECK(!link.step(loads[i],6,V::Playing));
            CHECK(link.nextSequence()==oldNext && link.waiting());
            if(leaveDuringRetry) continue;
            if(round==6){
                CHECK(g.host.garage() && poll(i)==Event::Garage);
                CHECK(!link.waiting() && !link.nextSequence() && !g.radio.frame(accepted));
                CHECK(!link.loaded({g.gr,a}) && !link.step(loads[i],9,V::Playing));
                continue;
            }
            auto stale=loads[i];
            loads[i].attempt=a;
            CHECK(link.loaded(loads[i]) && !link.abort(stale) && !link.step(stale,50,V::Playing));
            CHECK(deliver(i,b)==Event::MissionProgress);
            auto c=link.step(loads[i],1,V::Playing);
            CHECK(c && c->attempt==a && c->copies==1 && c->action==Act::StartBoss &&
                  c->boss==M::Boss::IceWorm);
            CHECK(deliver(i,b)==Event::Rejected && !link.step(loads[i],1,V::Playing));
        }
        if(leaveDuringRetry){
            // The last pilot leaves with the old second phase queued and
            // the first message of the new checkpoint still held locally.
            h.api.size=players-1;
            CHECK(h.gate.left(h.entry,leader+peers) && !mission.sync(lobby()));
            CHECK(mission.status()==M::State::Detached && !lobby().roster());
            CHECK(relay->step(targets,2,V::Playing).state==RS::Expired);
            for(unsigned i=0;i<peers;++i){
                auto& link=*receiver[i];
                if(i+1==peers) CHECK(link.close(p[i]->gr));
                else p[i]->guest.api.size=players-1;
                CHECK(!link.step(loads[i],7,V::Playing) && !link.waiting());
                CHECK(!link.nextSequence() && link.resume()==Event::Rejected);
                CHECK(!link.loaded({p[i]->gr,a}) && !link.step({p[i]->gr,a},8,V::Playing));
            }
            return;
        }
        if(round==6){
            CHECK(lobby().returnToGarage(session));
            views();
            previous=loads;
            continue;
        }
        // A checkpoint retires the packet, not the physical press number.
        CHECK(!controls.requestRestart(loads[0],1,1) && downed.outbound.packets.empty());
        const M::Restart proof{a,2,3,leader+1,1,2};
        downed.outbound.full=true;
        CHECK(!controls.requestRestart(loads[0],1,2));
        downed.outbound.full=false;
        CHECK(controls.requestRestart(loads[0],1,2) && !controls.requestRestart(loads[0],1,2));
        auto press=downed.outbound.pop();
        auto wrongRoute=downed.hr;
        ++wrongRoute.connection;
        CHECK(downed.host.receiveRestart(wrongRoute,press,mission,proof)==Event::Rejected);
        auto missing=proof;
        missing.press=0;
        CHECK(downed.host.receiveRestart(downed.hr,press,mission,missing)==Event::Rejected);
        // Keep both counters equal so the old attempt alone disqualifies it.
        std::copy_n(press.begin()+40,8,oldPress.begin()+40);
        std::copy_n(press.begin()+80,8,oldPress.begin()+80);
        CHECK(downed.host.receiveRestart(downed.hr,oldPress,mission,proof)==Event::Rejected);
        CHECK(downed.host.receiveRestart(downed.hr,press,mission,proof)==Event::RestartQueued);
        CHECK(downed.host.receiveRestart(downed.hr,press,mission,proof)==Event::Rejected);
        CHECK(lobby().status()->kits[0]==3 && lobby().status()->downMask==2);
        CHECK(mission.standby(lobby(),a,leader+1,1,leader)); // host REBOOT READY
        CHECK(mission.resolve(lobby(),a,3,{}).count==1);
        // A restart consumes no kit.
        CHECK(lobby().status()->kits[0]==3 && lobby().status()->downMask==0);
        CHECK(host.refresh(project(),nullptr,&h.gate));
        status();
        CHECK(!controls.requestRestart(loads[0],1,2));
        // Same session, new checkpoint. The temporary worm target and
        // premature clear must be transmitted even though neither emits.
        Id sequence=1,tick=1;
        const unsigned copies=players==4?3:2;
        auto fact=[&](K type,Id ordinal,unsigned phase=0,unsigned slot=0){
            M::Event event{++sequence,type,ordinal,phase,slot};
            CHECK(mission.submit(lobby(),a,event)==M::Delivery::Queued);
            CHECK(mission.submit(lobby(),a,event)==M::Delivery::Duplicate);
        };
        auto match=[&](unsigned count,std::optional<Act> expected,unsigned total,bool pressure){
            CHECK(relay->step(targets,++tick,V::Movie).state==RS::Idle);
            auto& slow=p[0]->inbound;
            if(pressure) slow.limit=1;
            auto result=relay->step(targets,++tick,V::Playing);
            CHECK(result.state==(pressure?RS::Blocked:RS::Delivered));
            CHECK(bool(result.command)==bool(expected));
            if(expected){
                const auto& command=*result.command;
                const float factor=players>=3?1.3f:1.f;
                CHECK(command.action==*expected && command.copies==total && command.attempt==a);
                CHECK(command.durability==factor && command.staggerResistance==factor);
            }
            if(pressure){
                CHECK(slow.packets.size()==1 && relay->waiting());
                auto invalid=destinations;
                invalid[peers-1]=peers>1?invalid[0]:nullptr;
                CHECK(relay->step(std::span(invalid).first(peers),++tick,V::Playing).state==RS::WrongRoutes);
                auto again=relay->step(targets,++tick,V::Playing);
                CHECK(again.state==RS::Blocked && !again.command && relay->waiting());
                slow.limit=SIZE_MAX;
                std::reverse(targets.begin(),targets.end());
                auto sent=relay->step(targets,++tick,V::Playing);
                std::reverse(targets.begin(),targets.end());
                CHECK(sent.state==RS::Delivered && !sent.command && !relay->waiting());
            }
            for(unsigned i=0;i<peers;++i){
                CHECK(p[i]->inbound.packets.size()==count);
                auto& g=*p[i];
                auto& link=*receiver[i];
                auto& q=g.inbound.packets;
                if(round!=4) std::reverse(q.begin(),q.end());
                if(expected==Act::MissionComplete && !round){
                    CHECK(g.host.garage());
                    oldReturn[i]=q.back();
                    q.pop_back();
                    CHECK(deliver(i,oldReturn[i])==Event::MissionWait && link.waiting());
                    CHECK(link.resume()==Event::MissionWait);
                }
                for(unsigned x=0;x<count;++x){
                    auto bytes=g.inbound.pop();
                    CHECK(deliver(i,bytes)==Event::MissionProgress);
                    CHECK(deliver(i,bytes)==Event::Rejected);
                    if(expected==Act::MissionComplete && round && round!=4 && x==(round==3?0u:count-1)){
                        CHECK(g.host.garage());
                        auto back=q.back();
                        q.pop_back();
                        auto invalid=back;
                        invalid[64]^=1; // return for another session
                        CHECK(deliver(i,invalid)==Event::Rejected && !link.waiting());
                        CHECK(deliver(i,back)==Event::MissionWait && link.waiting());
                        CHECK(link.resume()==Event::MissionWait && link.waiting());
                        oldReturn[i]=back;
                    }
                }
                if(expected==Act::MissionComplete && round!=4){
                    CHECK(!link.step(loads[i],tick,V::Movie));
                    CHECK(link.resume()==Event::MissionWait && g.garage.step()==Garage::Step::Deployed);
                    ++tick;
                }
                auto c=link.step(loads[i],tick,V::Playing);
                CHECK(bool(c)==bool(expected));
                if(c) CHECK(c->action==*expected && c->copies==total && c->attempt==a &&
                            c->sequence==result.command->sequence && c->boss==result.command->boss &&
                            c->durability==result.command->durability &&
                            c->staggerResistance==result.command->staggerResistance);
            }
        };
        fact(K::Defeat,1,1,0);
        fact(K::Cleared,0);
        match(2,{},0,true);
        auto worm=relay->activeStage();
        CHECK(worm && worm->count==1 && worm->attempt==a);
        CHECK(relay->wormFinal(*oldWorm,sequence+1)==M::Delivery::Rejected);
        CHECK(relay->defeat(*worm,sequence+1,33)==M::Delivery::Rejected);
        CHECK(relay->wormFinal(*worm,++sequence)==M::Delivery::Queued);
        match(1,Act::EncounterComplete,0,false);
        CHECK(!relay->activeStage());
        fact(K::TwoPhase,2);
        match(1,Act::StartBoss,copies,false);
        auto first=relay->activeStage();
        CHECK(first && first->boss==M::Boss::TwoPhase && first->count==copies && first->phase==1);
        std::array<Id,3> actors{91,45,19};
        auto slots=std::span(actors).first(copies);
        CHECK(!relay->bind(*first,slots.first(1)));
        CHECK(relay->defeat(*first,sequence+1,actors[0])==M::Delivery::Rejected);
        actors[1]=91;
        CHECK(!relay->bind(*first,slots));
        actors[1]=45;
        CHECK(relay->bind(*first,slots) && relay->bind(*first,slots));
        std::swap(actors[0],actors[1]);
        CHECK(!relay->bind(*first,slots));
        std::swap(actors[0],actors[1]);
        CHECK(relay->wormFinal(*first,sequence+1)==M::Delivery::Rejected);
        CHECK(relay->defeat(*first,sequence+1,999)==M::Delivery::Rejected);
        for(unsigned slot=1;slot<copies;++slot)
            CHECK(relay->defeat(*first,++sequence,actors[slot])==M::Delivery::Queued);
        CHECK(relay->defeat(*first,++sequence,actors[1])==M::Delivery::Queued);
        fact(K::Defeat,2,2,0); // cannot carry forward into phase two
        match(copies+1,{},0,true);
        fact(K::Cleared,0);
        CHECK(relay->defeat(*first,++sequence,actors[0])==M::Delivery::Queued);
        match(2,Act::StartSecond,copies,true);
        auto second=relay->activeStage();
        CHECK(second && second->count==copies && second->phase==2);
        CHECK(!relay->bind(*first,slots));
        CHECK(relay->defeat(*first,sequence+1,actors[0])==M::Delivery::Rejected);
        CHECK(relay->defeat(*second,sequence+1,actors[0])==M::Delivery::Rejected);
        // Reuse of a local instance by the new phase does not revive its old callback.
        CHECK(relay->bind(*second,slots));
        CHECK(relay->defeat(*first,sequence+1,actors[0])==M::Delivery::Rejected);
        for(unsigned slot=1;slot<copies;++slot)
            CHECK(relay->defeat(*second,++sequence,actors[slot])==M::Delivery::Queued);
        match(copies-1,{},0,false);
        CHECK(relay->defeat(*second,++sequence,actors[0])==M::Delivery::Queued);
        match(1,Act::EncounterComplete,0,false);
        fact(K::WormFinal,1);
        fact(K::Cleared,0);
        match(2,Act::MissionComplete,0,true);
        CHECK(relay->step(targets,++tick,V::Playing).state==RS::Expired);
        for(unsigned i=0;i<peers;++i){
            CHECK(!receiver[i]->nextSequence());
            auto& g=*p[i];
            CHECK(g.session.refreshMission(*receiver[i],g.gr));
            CHECK(!g.radio.valid(leases[i]) && !g.radio.frame(accepted));
            if(round!=4){
                CHECK(receiver[i]->resume()==Event::Garage && !receiver[i]->waiting());
                CHECK(deliver(i,oldReturn[i])==Event::Rejected);
                CHECK(receiver[i]->resume()==Event::Rejected);
            }else{
                CHECK(g.host.garage());
                oldReturn[i]=g.inbound.pop();
                CHECK(deliver(i,oldReturn[i])==Event::Garage);
            }
            CHECK(!p[i]->radio.frame(accepted));
            CHECK(!receiver[i]->loaded(loads[i]) && !receiver[i]->nextSequence());
        }
        CHECK(lobby().returnToGarage(session));
        views();
        previous=loads;
        for(unsigned i=0;i<peers;++i)
            CHECK(p[i]->session.refresh() && !p[i]->prep.ui().checked() && !p[i]->prep.ui().state().loadout);
    }
    for(unsigned i=0;i<peers;++i){
        if(i+1<peers) CHECK(receiver[i]->close(p[i]->gr));
        CHECK(!receiver[i]->close(p[i]->gr));
        CHECK(!p[i]->session.refresh() && !p[i]->guest.source.occupied());
    }
    std::printf("PASS %u pilots, 8 reservations, 4 retries + wired revives, 2 blocked returns, both load failures, VC leases, worm final, actor slots + phases, partial sends\n",players);
}
void missionLaunchCases(unsigned players){
    if(players==4) missionCheckpointCases();
    missionLaunchCases(players,true);
    missionLaunchCases(players,false,true);
    missionLaunchCases(players,false);
    std::printf("PASS %u pilots, checkpoint suppresses stale worm final and second phase, departure during reload\n",players);
    std::printf("PASS %u pilots, reverse progress, duplicate, blocked Garage, host loss\n",players);
}
} // namespace
