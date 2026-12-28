#pragma once
#include <limits>

// Synthetic native stats and local spawn identities, never data from the game.
namespace {
void missionDifficultyCases(unsigned players){
    using M=CoopMission;
    using Relay=CoopMissionRelay;
    using D=CoopMissionDifficulty;
    using R=D::Role;
    using O=D::Origin;
    using K=M::Kind;
    using Act=M::Action;
    using View=M::View;
    Client h(leader,300+players);
    h.host();
    std::array<std::unique_ptr<LinkQueue>,3> wires;
    std::array<std::unique_ptr<Host>,3> hosts;
    std::array<Host*,3> endpoints{};
    for(unsigned i=0;i<players-1;++i)
        CHECK(h.bridge.invite(h.entry,pilot+i,i+1)==Send::Recorded);
    h.api.size=players;
    for(unsigned i=0;i<players-1;++i){
        Route route{h.entry,leader,pilot+i,100+i};
        CHECK(h.bridge.ready(route));
        wires[i]=std::make_unique<LinkQueue>(route);
        hosts[i]=std::make_unique<Host>(route,*wires[i],h.gate);
        endpoints[i]=hosts[i].get();
    }
    auto* room=h.gate.host(h.entry);
    CHECK(room);
    M mission;
    M::Attempt a{};
    std::optional<Relay> relay;
    unsigned count=players;
    auto peers=[&]{return std::span(endpoints).first(count-1);};
    auto launch=[&](Id session){
        CHECK(room->session().size()==count && room->selectMission(8) && room->equipHost(77,3));
        const auto& squad=room->session();
        for(unsigned i=0;i<count-1;++i)
            CHECK(room->equipGuest(pilot+i,{testLobbyId,pilot+i,squad.revision(),1},88+i,3));
        for(unsigned i=0;i<count-1;++i)
            CHECK(room->ready(pilot+i,{testLobbyId,pilot+i,squad.revision(),1},true));
        a={testLobbyId,session,squad.revision(),squad.mission(),1};
        CHECK(room->launch(a.sortie,session) && mission.begin(*room,a));
        relay.emplace(h.gate,h.entry,mission,a);
    };
    Id tick=0;
    auto issue=[&](M::Event e,Act action,bool blocked=false){
        CHECK(mission.submit(*room,a,e)==M::Delivery::Queued);
        CHECK(mission.submit(*room,a,e)==M::Delivery::Duplicate);
        wires[0]->full=blocked;
        auto result=relay->step(peers(),++tick,View::Playing);
        wires[0]->full=false;
        CHECK(result.state==(blocked?Relay::State::Blocked:Relay::State::Delivered));
        CHECK(result.command && result.command->action==action);
        return D::Group{a,e.sequence,e.ordinal,action,true,{}};
    };
    auto claim=[&](D::Group g,std::span<const D::Source> sources){
        g.sources=sources;
        return relay->claimDifficulty(h.entry,g);
    };
    auto expect=[&](const D::Target& t,Id id,unsigned phase,bool worm=false){
        unsigned total=worm?1u:count==4?3u:2u;
        CHECK(t.original==id && t.phase==phase && t.total==total);
        CHECK(t.additional==(phase==2?0:total-1));
        float expected=count>=3?130.f:100.f;
        CHECK(t.durability==(phase==2?2:1)*expected);
        CHECK(t.staggerResistance==(phase==2?1:2)*expected);
    };
    launch(40);
    D::Source mixed[]{
        {11,R::Enemy,O::NativeBase,0,100,200},{12,R::Enemy,O::NativeBase,0,100,200},
        {13,R::Ally},{14,R::Escort},{15,R::Player},{16,R::Obstacle},{17,R::WormPart},
        {11,R::Enemy,O::Replica,0,130,260},{18,R::IceWorm,O::NativeBase,1,100,200}
    };
    auto wave=issue({1,K::Wave,1},Act::ScaleWave,true);
    auto wrong=h.entry;
    ++wrong.generation;
    wave.sources=mixed;
    CHECK(!relay->claimDifficulty(wrong,wave));
    for(unsigned i=0;i<6;++i){
        auto bad=wave;
        if(i==0) ++bad.attempt.number;
        if(i==1) ++bad.sequence;
        if(i==2) ++bad.ordinal;
        if(i==3) bad.action=Act::StartBoss;
        if(i==4) bad.complete=false;
        if(i==5) ++bad.attempt.sortie;
        CHECK(!claim(bad,mixed));
    }
    for(auto invalid:{D::Source{11,R::Enemy,O::NativeBase,0,100,200},
                      D::Source{11,R::Escort},D::Source{12,R::Unknown},D::Source{12,R::Enemy,O::Adjusted,0,130,260},
                      D::Source{12,R::Enemy,O::NativeBase,0,0,200},
                      D::Source{12,R::Enemy,O::NativeBase,0,1,std::numeric_limits<float>::infinity()}}){
        D::Source bad[]{mixed[0],invalid};
        CHECK(!claim(wave,bad));
    }
    CHECK(!claim(wave,std::span(mixed).subspan(2)));
    if(players==3){
        D::Source overflow[]{{14,R::Enemy,O::NativeBase,0,std::numeric_limits<float>::max(),100}};
        CHECK(!claim(wave,overflow));
    }
    auto scaled=claim(wave,mixed);
    CHECK(scaled && scaled->size()==2 && !claim(wave,mixed));
    expect((*scaled)[0],11,0);expect((*scaled)[1],12,0);
    auto retry=relay->step(peers(),++tick,View::Playing);
    CHECK(!retry.command && retry.state==Relay::State::Delivered && !claim(wave,mixed));

    auto worm=issue({2,K::IceWorm,1},Act::StartBoss);
    auto single=claim(worm,mixed);
    CHECK(single && single->size()==1);
    expect(single->front(),18,1,true);
    auto adds=issue({3,K::Wave,2},Act::ScaleWave);
    CHECK(!claim(adds,mixed)); // The same original in another wave.
    mixed[0].original=21;mixed[1].original=22;
    auto reinforcements=claim(adds,mixed);
    CHECK(reinforcements && reinforcements->size()==2);
    expect(reinforcements->front(),21,0);
    auto dead=issue({4,K::WormFinal,1},Act::EncounterComplete);
    CHECK(!claim(dead,mixed));

    auto boss=issue({5,K::TwoPhase,2},Act::StartBoss);
    D::Source form[]{{50,R::TwoPhase,O::NativeBase,1,100,200}};
    CHECK(!claim(boss,mixed));
    auto first=claim(boss,form);
    CHECK(first && first->size()==1);
    expect(first->front(),50,1);
    const auto copies=first->front().total;
    for(unsigned i=1;i<copies;++i)
        CHECK(mission.submit(*room,a,{5+i,K::Defeat,2,1,i})==M::Delivery::Queued);
    auto next=issue({5+copies,K::Defeat,2,1,0},Act::StartSecond);
    CHECK(!claim(next,form));
    form[0]={50,R::TwoPhase,O::Adjusted,2,130,260};
    CHECK(!claim(next,form));
    form[0]={51,R::TwoPhase,O::NativeBase,2,200,100};
    CHECK(!claim(next,form));
    form[0].original=50;
    auto second=claim(next,form);
    CHECK(second && second->size()==1 && !claim(next,form));
    expect(second->front(),50,2);

    auto stale=issue({6+copies,K::Wave,3},Act::ScaleWave);
    ++a.number;
    CHECK(mission.begin(*room,a) && !claim(stale,mixed));
    relay.emplace(h.gate,h.entry,mission,a);
    auto checkpoint=issue({1,K::Wave,1},Act::ScaleWave);
    CHECK(!claim(wave,mixed));
    auto fresh=claim(checkpoint,mixed);
    CHECK(fresh && fresh->size()==2);
    expect(fresh->front(),21,0);
    mixed[0].original=31;mixed[1].original=32;
    auto ordinary=issue({2,K::SinglePhase,1},Act::StartBoss);
    D::Source solo[]{{80,R::SinglePhase,O::NativeBase,1,100,200}};
    auto regular=claim(ordinary,solo);
    CHECK(regular && regular->size()==1);
    expect(regular->front(),80,1);
    auto late=issue({3,K::Wave,2},Act::ScaleWave);
    CHECK(!relay->step(peers(),++tick,View::Movie).command && !claim(late,mixed));
    mixed[0].original=41;mixed[1].original=42;
    auto pending=issue({4,K::Wave,3},Act::ScaleWave);
    --count;
    h.api.size=count;
    CHECK(h.gate.left(h.entry,leader+count) && !claim(pending,mixed));
    CHECK(relay->step(peers(),++tick,View::Playing).state==Relay::State::Expired);
    if(count>=2){
        mixed[0].original=21;mixed[1].original=22;
        launch(41);
        auto again=issue({1,K::Wave,1},Act::ScaleWave);
        CHECK(!claim(checkpoint,mixed));
        auto reduced=claim(again,mixed);
        CHECK(reduced && reduced->size()==2);
        expect(reduced->front(),21,0);
    }
    std::printf("PASS %u pilots, difficulty eligibility, native forms, one-shot fan-out, checkpoint, departure\n",players);
}
} // namespace
