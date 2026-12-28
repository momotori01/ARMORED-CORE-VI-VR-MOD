#pragma once
#include "coop_mission_checkpoint.hpp"

// Same authenticated per-pilot mock endpoints as the initial launch suite.
// All IDs and stage observations below are synthetic.
namespace {
void missionCheckpointCases(){
    using M=CoopMission;
    using S=CoopMissionStage;
    using Signal=S::Signal;
    using R=S::Result;
    using Link=CoopMissionLaunch;
    using Reload=CoopMissionCheckpoint;
    using Relay=CoopMissionRelay;
    using Prep=CoopPrep;
    using Act=M::Action;
    Client h(leader,701);
    h.host();
    Prep host(leader);
    M mission;
    Reload retry(h.gate,h.entry,mission);
    std::array<std::unique_ptr<GaragePilot>,3> p;
    std::array<std::unique_ptr<Link>,3> links;
    std::array<std::unique_ptr<Reload>,3> guests;
    std::array<Host*,3> dest{};
    unsigned n=3;
    for(unsigned i=0;i<n;++i) p[i]=std::make_unique<GaragePilot>(h,i+1,h.entry.generation,4);
    h.api.size=4;
    for(unsigned i=0;i<n;++i){
        auto& g=*p[i];
        g.join();
        CHECK(h.bridge.ready(g.hr));
        dest[i]=&g.host;
        links[i]=std::make_unique<Link>(g.gr,g.outbound,g.garage,g.prep,g.guest.gate);
        guests[i]=std::make_unique<Reload>(*links[i]);
    }
    auto room=[&]() -> CoopLobby& {
        CHECK(h.gate.refresh(h.entry) && h.gate.host(h.entry));
        return *h.gate.host(h.entry);
    };
    Id serial=0;
    std::int64_t now=0;
    auto view=[&](){
        auto& l=room();
        return Prep::View{h.entry,++serial,CoopMenu::project(l,leader,h.gate.memberCount(h.entry)),
                          l.session().pilot(leader)->kits};
    };
    auto poll=[&](unsigned i){
        auto& g=*p[i];
        now+=1000000;
        return g.session.receiveMission(*links[i],g.gr,g.inbound.pop(),g.lookup(),now);
    };
    auto views=[&](){
        CHECK(host.refresh(view()));
        for(unsigned i=0;i<n;++i) CHECK(dest[i]->publish() && poll(i)==Event::View);
    };
    auto choose=[&](const Prep::Catalog& catalog){
        auto token=host.show(catalog);
        CHECK(token && !host.key(token,Prep::Key::Released) && host.key(token,Prep::Key::Accept));
        CHECK(host.chooseHost(token,catalog,h.gate));
    };
    CHECK(host.open(Prep::Origin::Garage,true) && host.enter(leader,view()));
    views();
    S::Scope old{};
    for(unsigned round=0;round<4;++round){
        const Id session=820+round;
        Prep::Catalog missions{leader,session,A::Mission,{{22,"mission",0,true}}};
        Prep::Catalog equipment{leader,session,A::Garage,{{88,"host",3,true}}};
        CHECK(!host.enabled(A::Sortie));
        choose(missions);choose(equipment);views();
        for(unsigned i=0;i<n;++i){
            auto& g=*p[i];
            CHECK(!g.prep.ui().checked() && g.key(Key::Neutral).step==Garage::Step::Lobby);
            g.choose();
            CHECK(g.process(g.outbound.pop())==Event::Equipment && poll(i)==Event::View);
            views();
        }
        for(unsigned i=0;i<n;++i){
            auto& g=*p[i];
            CHECK(!host.enabled(A::Sortie) && g.garage.ready(g.gear));
            CHECK(g.process(g.outbound.pop())==Event::Ready && poll(i)==Event::View);
            views();
        }
        auto launch=host.sortie(h.gate,session,missions,equipment);
        CHECK(launch && launch->roster.count==n+1 && host.begin(h.entry,h.gate,*launch,mission));
        const auto a=launch->attempt;
        auto b=a;
        ++b.number;
        const Id gen=100+round*10;
        S::Scope target{gen,h.entry,leader,leader,0,b};
        std::array<S::Scope,3> scopes{};
        for(unsigned i=0;i<n;++i){
            auto& g=*p[i];
            CHECK(publishMissionLaunch(h.gate,h.entry,host,mission,*launch,g.host));
            CHECK(poll(i)==Event::Staged && poll(i)==Event::Launch);
            CHECK(links[i]->loaded({g.gr,a}));
            scopes[i]={gen,g.gr.entry,g.id,leader,g.gr.connection,b};
        }
        MockStage source;
        auto signal=[&](Reload& local,S::Scope who,Id core,Signal kind){
            source.proof=S::Transition{who,core,who.attempt.mission,kind};
            return local.update(MockStage::frame(who.generation,core),source);
        };
        auto begin=MockStage::frame(gen,1);
        if(round){
            CHECK(old.attempt.session!=a.session && old.attempt.sortie!=a.sortie);
            auto delayed=old;
            delayed.generation=gen;
            CHECK(!retry.reserve(begin,a,delayed) && !retry.cancel(old));
            CHECK(mission.submit(room(),old.attempt,{1,M::Kind::Cleared})==M::Delivery::Rejected);
        }
        auto routes=std::span(dest).first(n);
        Relay initial(h.gate,h.entry,mission,a);
        CHECK(mission.submit(room(),a,{1,M::Kind::TwoPhase,1})==M::Delivery::Queued);
        auto fight=initial.step(routes,1,M::View::Playing);
        CHECK(fight.command && fight.command->copies==(round?2u:3u));
        for(unsigned i=0;i<n;++i) CHECK(poll(i)==Event::MissionProgress);
        if(round==2){
            // Fill both replays during a movie and pin the 65th packet.
            for(Id seq=2;seq<=M::window+1;++seq){
                CHECK(mission.submit(room(),a,{seq,M::Kind::Wave,seq-1})==M::Delivery::Queued);
                auto wave=initial.step(routes,seq,M::View::Playing);
                CHECK(wave.command && wave.command->action==Act::ScaleWave);
                for(unsigned i=0;i<n;++i)
                    CHECK(poll(i)==(seq<=M::window?Event::MissionProgress:Event::MissionWait));
            }
        }
        auto wrong=target;
        ++wrong.attempt.mission;
        CHECK(!retry.reserve(begin,a,wrong));
        auto training=target;
        training.generation=gen-2;
        CHECK(retry.reserve(MockStage::frame(gen-2,1),a,training));
        CHECK(retry.update({gen-2,2,true},source)==R::Training && mission.current(room(),a));
        auto failed=target;
        --failed.generation;
        CHECK(retry.reserve(MockStage::frame(gen-1,1),a,failed));
        CHECK(signal(retry,failed,2,Signal::MissionLoading)==R::Waiting);
        CHECK(signal(retry,failed,3,Signal::MissionFailed)==R::Failed);
        CHECK(!retry.reserve(MockStage::frame(gen-1,4),a,failed));
        CHECK(mission.status()==M::State::Aborted && room().missionAttempt()==a.number);
        CHECK(retry.reserve(begin,a,target) && !retry.reserve(begin,a,target));
        CHECK(signal(retry,target,2,Signal::MissionPlayable)==R::Waiting);
        CHECK(signal(retry,wrong,3,Signal::MissionLoading)==R::Ignored);
        CHECK(signal(retry,target,4,Signal::MissionLoading)==R::Waiting);
        CHECK(signal(retry,target,4,Signal::MissionPlayable)==R::Ignored);
        CHECK(initial.step(routes,2,M::View::Playing).state==Relay::State::Expired);
        CHECK(signal(retry,target,5,Signal::MissionPlayable)==R::Started);
        CHECK(signal(retry,target,6,Signal::MissionPlayable)==R::Expired);
        CHECK(mission.current(room(),b) && mission.nextSequence()==1);
        if(round==2){
            // A confirmed checkpoint supersedes all old waves. The very
            // next packet may be a return rather than a new combat fact.
            for(unsigned i=0;i<n;++i){
                auto& link=*links[i];
                CHECK(link.waiting() && guests[i]->reserve(begin,a,scopes[i]));
                CHECK(signal(*guests[i],scopes[i],2,Signal::MissionLoading)==R::Waiting);
                CHECK(signal(*guests[i],scopes[i],3,Signal::MissionPlayable)==R::Started);
                CHECK(!link.waiting() && link.playing()==b && link.nextSequence()==1);
                CHECK(dest[i]->garage() && poll(i)==Event::Garage);
            }
            CHECK(room().returnToGarage(session));
            views();
            continue;
        }
        Relay active(h.gate,h.entry,mission,b);
        CHECK(mission.submit(room(),b,{1,M::Kind::IceWorm,1})==M::Delivery::Queued);
        auto worm=active.step(routes,1,M::View::Playing);
        CHECK(worm.command && worm.command->copies==1 && worm.command->action==Act::StartBoss);
        if(round==3){
            // The host has already moved to the next checkpoint when a
            // slower guest can verify its first local reload.
            // Leave the actual host frames in transit. Only the start is
            // pinned before reload. WormFinal arrives after the local proof.
            auto earlier=active.activeStage();
            CHECK(earlier && active.wormFinal(*earlier,2)==M::Delivery::Queued);
            auto end=active.step(routes,2,M::View::Playing);
            CHECK(end.command && end.command->action==Act::EncounterComplete);
            auto third=target;
            ++third.generation;
            ++third.attempt.number;
            CHECK(retry.reserve(MockStage::frame(gen+1,1),b,third));
            CHECK(signal(retry,third,2,Signal::MissionLoading)==R::Waiting);
            CHECK(signal(retry,third,3,Signal::MissionPlayable)==R::Started);
            for(unsigned i=0;i<n;++i){
                auto& link=*links[i];
                if(i){
                    auto& queue=p[i]->inbound.packets;
                    CHECK(queue.size()==2);
                    std::reverse(queue.begin(),queue.end());
                }
                auto c=scopes[i];
                c.attempt=third.attempt;
                CHECK(guests[i]->reserve(begin,a,c));
                CHECK(signal(*guests[i],c,2,Signal::MissionLoading)==R::Waiting);
                CHECK(poll(i)==Event::MissionWait && link.waiting());
                CHECK(signal(*guests[i],c,3,Signal::MissionPlayable)==R::Started);
                CHECK(!link.waiting() && link.playing()==third.attempt);
                CHECK(!link.step({p[i]->gr,b},1,M::View::Playing));
                CHECK(dest[i]->garage());
                auto& g=*p[i];
                auto late=g.inbound.pop();
                auto back=g.inbound.pop();
                auto receive=[&](const Bytes& bytes){
                    now+=1000000;
                    return g.session.receiveMission(link,g.gr,bytes,g.lookup(),now);
                };
                CHECK(late[48+6]==std::uint8_t(i?M::Kind::IceWorm:M::Kind::WormFinal));
                if(i){
                    CHECK(receive(back)==Event::MissionWait && link.waiting());
                    for(unsigned offset:{24u,32u,48u+5,48u+8,48u+16,48u+24,48u+40,48u+73}){
                        auto invalid=late;
                        invalid[offset]^=1;
                        CHECK(receive(invalid)==Event::Rejected && link.resume()==Event::MissionWait);
                    }
                }
                CHECK(receive(late)==Event::Rejected && receive(late)==Event::Rejected);
                CHECK(link.nextSequence()==1 && !link.step({g.gr,c.attempt},1,M::View::Playing));
                CHECK((i?link.resume():receive(back))==Event::Garage);
                CHECK(!link.waiting() && receive(late)==Event::Rejected);
            }
            CHECK(room().returnToGarage(session));
            views();
            continue;
        }
        for(unsigned i=0;i<n;++i){
            auto& link=*links[i];
            CHECK(poll(i)==Event::MissionWait && link.waiting() && !link.playing());
            auto stale=scopes[i];
            ++stale.connection;
            CHECK(!guests[i]->reserve(begin,a,stale));
            CHECK(guests[i]->reserve(begin,a,scopes[i]));
            CHECK(signal(*guests[i],scopes[i],2,Signal::MissionPlayable)==R::Waiting);
            CHECK(signal(*guests[i],scopes[i],3,Signal::MissionLoading)==R::Waiting);
            CHECK(!link.step({p[i]->gr,a},2,M::View::Playing) && link.resume()==Event::MissionWait);
        }
        if(!round){
            old=target;
            ++old.generation;
            ++old.attempt.number;
            CHECK(retry.reserve(MockStage::frame(gen+1,1),b,old));
            CHECK(signal(retry,old,2,Signal::MissionLoading)==R::Waiting);
            const auto reads=source.reads;
            h.api.size=3;
            CHECK(h.gate.left(h.entry,p[2]->id));
            CHECK(signal(retry,old,3,Signal::MissionPlayable)==R::Expired);
            CHECK(mission.status()==M::State::Detached && !room().roster());
            CHECK(active.step(routes,2,M::View::Playing).state==Relay::State::Expired);
            CHECK(links[2]->close(p[2]->gr));
            --n;
            for(unsigned i=0;i<n;++i){
                p[i]->guest.api.size=3;
                CHECK(signal(*guests[i],scopes[i],4,Signal::MissionPlayable)==R::Expired);
                CHECK(!links[i]->waiting() && !links[i]->playing());
            }
            CHECK(source.reads==reads);
            views();
            continue;
        }
        for(unsigned i=0;i<n;++i){
            auto& link=*links[i];
            CHECK(signal(*guests[i],scopes[i],4,Signal::MissionPlayable)==R::Started);
            CHECK(link.playing()==b && link.resume()==Event::MissionProgress);
            auto shown=link.step({p[i]->gr,b},1,M::View::Playing);
            CHECK(shown && shown->boss==M::Boss::IceWorm && shown->copies==1);
        }
        auto stage=active.activeStage();
        CHECK(stage && active.wormFinal(*stage,2)==M::Delivery::Queued);
        CHECK(mission.submit(room(),b,{3,M::Kind::Cleared})==M::Delivery::Queued);
        for(Id seq=2;seq<=3;++seq){
            auto result=active.step(routes,seq,M::View::Playing);
            CHECK(result.command && result.command->action==(seq==2?Act::EncounterComplete:Act::MissionComplete));
            for(unsigned i=0;i<n;++i){
                CHECK(poll(i)==Event::MissionProgress);
                auto shown=links[i]->step({p[i]->gr,b},seq,M::View::Playing);
                CHECK(shown && shown->action==result.command->action);
            }
        }
        CHECK(mission.status()==M::State::Complete);
        auto done=target;
        ++done.generation;
        ++done.attempt.number;
        CHECK(!retry.reserve(MockStage::frame(gen+1,1),b,done));
        for(unsigned i=0;i<n;++i) CHECK(dest[i]->garage() && poll(i)==Event::Garage);
        CHECK(room().returnToGarage(session));
        views();
    }
    for(unsigned i=0;i<n;++i) CHECK(links[i]->close(p[i]->gr));
    std::puts("PASS simulated checkpoint: 4->3, fresh Ready, failed local load, stale proof, Ice Worm clear, 65th packet, skipped retry, delayed WormFinal + return");
}
} // namespace
