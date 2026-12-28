// No real Steam API, devices, sockets or game. Each endpoint has its own
// policy and reader. Only bytes cross the queues. No remote object references.
#include "coop_control_local.hpp"
#include "coop_arms.hpp"
#include "coop_equipment.hpp"
#include "coop_signal_motion.hpp"
#include "pad_delivery.hpp"
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <vector>

namespace {
using namespace ac6;
using namespace ac6::control;
using Access=CoopInvite::Access;
using Entry=CoopInvite::Entry;
using A=CoopMenu::Action;
using Page=CoopMenu::Page;
constexpr Id room=0x18600000000001aULL,owner=0x110000100000001ULL;
constexpr Id gear(Id who){return who+0xa000000000000000ULL;}
#define CHECK(c) do{if(!(c)){std::fprintf(stderr,"control line %d: %s\n",__LINE__,#c);std::exit(1);}}while(0)

struct Steam final : CoopInviteSteam::Api,CoopInviteSteam::Checks {
    Id me{},leader=::owner,unverified{},unfriended{};
    unsigned size{};
    Entry entry{};
    Id local() noexcept override {return me;}
    int relationship(Id id) noexcept override {return id!=unfriended && (me==leader || id==leader)?3:0;}
    Id owner(Id lobby) noexcept override {return lobby==room?leader:0;}
    int count(Id lobby) noexcept override {return owner(lobby)?int(size):0;}
    Id member(Id lobby,int i) noexcept override {
        // The local roster order is deliberately different on every machine.
        return owner(lobby) && i>=0 && unsigned(i)<size?
               ::owner+(unsigned(i)+unsigned(me-::owner))%size:0;
    }
    bool inviteOnlyNow(Entry e,Id self,Id host) noexcept override {
        return e==entry && self==me && host==leader && e.access==Access::Invited;
    }
    bool authenticated(Entry e,Id self,Id peer) noexcept override {
        return e==entry && me==self && unverified!=peer;
    }
};

struct Endpoint {
    Steam api;
    CoopInviteSteam source{api,&api};
    CoopInvite gate{source};
    CoopMenu menu;
    Entry entry;
    explicit Endpoint(Id me,Entry e):menu(me),entry(e){
        api.me=me;
        api.entry=e;
        CHECK(menu.open(A::Coop) && source.select(e,me,owner));
    }
};

struct Transfer {
    Route from;
    std::vector<std::uint8_t> bytes;
};
struct Queue final : Transport {
    std::deque<Transfer> data;
    unsigned failAt{},sent{};
    bool enqueue(Route r,Input body) override {
        if(++sent==failAt) return false;
        CHECK(r.valid() && body.size()<=128 && data.size()<32);
        data.push_back({r,{body.begin(),body.end()}});
        return true;
    }
    Transfer take(){
        CHECK(!data.empty());
        auto result=std::move(data.front());
        data.pop_front();
        return result;
    }
};
struct Pair {
    Endpoint remote;
    Route hostRoute,guestRoute;
    Queue toGuest,toHost;
    Host host;
    Guest guest;
    Pair(Endpoint& leader,Id id,Entry e,Id connection)
        :remote(id,e),hostRoute{leader.entry,owner,id,connection},
         guestRoute{e,id,owner,connection},host(hostRoute,toGuest,leader.gate),
         guest(guestRoute,toHost,remote.source,remote.gate,remote.menu){}
    static Route observed(const Transfer& t,Route receiver){
        CHECK(t.from.peer==receiver.local && t.from.local==receiver.peer);
        // Receiver captures its own local entry with the authenticated origin.
        return {receiver.entry,receiver.local,t.from.local,t.from.connection};
    }
    static bool inventory(CoopLobby::Request req,Id loadout,unsigned kits){
        return loadout==gear(req.pilot) && kits==2;
    }
    Event atHost(const Transfer& t){return host.receive(observed(t,hostRoute),t.bytes,inventory);}
    Event atGuest(const Transfer& t){return guest.receive(observed(t,guestRoute),t.bytes);}
    void expectGuest(Event expected){CHECK(atGuest(toGuest.take())==expected);}
    void expectHost(Event expected){CHECK(atHost(toHost.take())==expected);}
};

struct Squad {
    unsigned count;
    Endpoint local;
    std::array<std::unique_ptr<Pair>,3> peers;
    Squad(unsigned n,Access mode,Id cycle):count(n),local(owner,{room,cycle,mode}){
        auto e=local.entry;
        bool locked=mode==Access::Invited;
        local.api.size=1;
        CHECK(local.source.duringEnter(e,room,1,locked,[&]{return local.gate.created(e,owner);}));
        CHECK(local.menu.enter(A::Create,room,owner,CoopMenu::project(lobby(),owner,1)));
        for(unsigned i=1;i<n;++i){
            if(locked) CHECK(local.gate.sent({e,i,owner,owner+i,true,true,true}));
            Entry guest{room,cycle*10+i,mode};
            peers[i-1]=std::make_unique<Pair>(local,owner+i,guest,cycle*100+i);
        }
        local.api.size=n;
        for(unsigned i=1;i<n;++i){
            auto& p=peer(i);
            auto& g=p.remote;
            g.api.size=n;
            CHECK(g.source.duringEnter(g.entry,room,1,locked,[&]{
                return !locked || g.gate.entered({g.entry,i,owner,owner+i,true,true,true});
            }));
        }
    }
    Pair& peer(unsigned i){return *peers.at(i-1);}
    CoopLobby& lobby(){
        CHECK(local.gate.refresh(local.entry));
        auto h=local.gate.host(local.entry);
        CHECK(h);
        return *h;
    }
    void admit(bool testRetry=false){
        for(unsigned i=1;i<count;++i){
            auto& p=peer(i);
            if(local.entry.access==Access::Friends){
                CHECK(!p.host.publish());
                if(testRetry){
                    p.remote.api.unverified=owner;
                    CHECK(!p.guest.request());
                    p.remote.api.unverified=0;
                    p.toHost.failAt=1;
                    CHECK(!p.guest.request() && p.toHost.data.empty());
                    CHECK(p.guest.request());
                    p.toGuest.failAt=1;
                    p.expectHost(Event::Rejected);
                    CHECK(!lobby().session().pilot(owner+i) && p.toGuest.data.empty());
                }
                CHECK(p.guest.request());
                auto join=p.toHost.take();
                CHECK(!p.remote.gate.guest(p.remote.entry));
                CHECK(p.atHost(join)==Event::Admission && p.atHost(join)==Event::Rejected);
                CHECK(!p.remote.gate.guest(p.remote.entry));
                auto grant=p.toGuest.take();
                CHECK(p.atGuest(grant)==Event::Admission && p.atGuest(grant)==Event::Rejected);
            }
            CHECK(!p.guest.request() && p.remote.menu.page()==Page::Entry);
        }
        views();
    }
    void views(){
        auto& h=lobby();
        CHECK(local.menu.update(CoopMenu::project(h,owner,local.gate.memberCount(local.entry))));
        for(unsigned i=1;i<count;++i){
            auto& p=peer(i);
            CHECK(p.host.publish());
            auto v=p.toGuest.take();
            CHECK(v.bytes.size()==116);
            // There must be no other player's opaque loadout in the packet.
            for(unsigned j=0;j<count;++j) if(j!=i){
                std::array<std::uint8_t,8> pattern{};
                control::detail::put(pattern,0,gear(owner+j));
                CHECK(std::search(v.bytes.begin(),v.bytes.end(),pattern.begin(),pattern.end())==v.bytes.end());
            }
            CHECK(p.atGuest(v)==Event::View && p.atGuest(v)==Event::Rejected);
            auto& screen=p.remote.menu;
            CHECK(screen.page()==Page::Lobby && !screen.host() && !screen.enabled(A::Sortie));
            CHECK(screen.state().viewer==owner+i && screen.state().count==count);
            CHECK(screen.state().loadout==h.session().pilot(owner+i)->loadout);
        }
    }
    void equip(){
        CHECK(local.menu.open(A::Mission) && local.menu.selectMission(lobby(),7));
        CHECK(local.menu.open(A::Garage) && local.menu.equipHost(lobby(),gear(owner),2));
        views();
        for(unsigned i=1;i<count;++i){
            auto& p=peer(i);
            auto& m=p.remote.menu;
            CHECK(!m.enabled(A::Ready) && m.open(A::Garage));
            auto edit=m.equipGuest(gear(owner+i),2);
            CHECK(edit && p.guest.equipment(*edit) && !m.state().loadout);
            auto t=p.toHost.take();
            auto fake=t;
            fake.bytes[48+24]=3;
            CHECK(p.atHost(fake)==Event::Rejected);
            fake=t;fake.bytes[48+16]^=1;
            CHECK(p.atHost(fake)==Event::Rejected && !lobby().session().pilot(owner+i)->loadout);
            CHECK(p.atHost(t)==Event::Equipment && p.atHost(t)==Event::Rejected);
            CHECK(!m.state().loadout);
            views();
        }
    }
    Transfer vote(unsigned i){
        auto& p=peer(i);
        auto choice=p.remote.menu.toggleReady();
        CHECK(choice && p.guest.vote(*choice));
        return p.toHost.take();
    }
    void ready(){
        for(unsigned i=1;i<count;++i){
            CHECK(!local.menu.enabled(A::Sortie));
            auto t=vote(i);
            auto& p=peer(i);
            CHECK(p.atHost(t)==Event::Ready && !p.remote.menu.checked());
            views();
            CHECK(p.remote.menu.checked());
        }
        CHECK(local.menu.enabled(A::Sortie) && !lobby().roster());
    }
    void launch(Id session,bool retry){
        CHECK(local.menu.launch(lobby(),session));
        for(unsigned i=1;i<count;++i){
            auto& p=peer(i);
            auto& g=p.remote;
            if(retry){
                p.toGuest.failAt=p.toGuest.sent+2;
                CHECK(!p.host.publish());
                p.expectGuest(Event::Staged);
                CHECK(!g.gate.guest(g.entry)->roster() && g.menu.page()==Page::Lobby);
            }
            CHECK(p.host.publish());
            auto view=p.toGuest.take(),launch=p.toGuest.take();
            if(!retry) CHECK(p.atGuest(launch)==Event::Rejected);
            CHECK(p.atGuest(view)==Event::Staged);
            auto bad=launch;
            bad.bytes[48+16]^=1;
            CHECK(p.atGuest(bad)==Event::Rejected && !g.gate.guest(g.entry)->roster());
            if(count>2){
                bad=launch;
                std::swap_ranges(bad.bytes.begin()+96,bad.bytes.begin()+104,bad.bytes.begin()+104);
                CHECK(p.atGuest(bad)==Event::Rejected && !g.gate.guest(g.entry)->roster());
            }
            CHECK(p.atGuest(launch)==Event::Launch && p.atGuest(launch)==Event::Rejected);
            CHECK(g.menu.page()==Page::Deployed && g.gate.guest(g.entry)->roster()==lobby().roster());
            CHECK(p.host.publish());
            p.expectGuest(Event::Rejected);
            p.expectGuest(Event::Rejected);
        }
        auto r=lobby().roster();
        CoopSession::Event down{CoopSession::Action::Down,owner+1,0};
        CHECK(r && lobby().resolve(session,r->sortie,1,{&down,1}).accepted);
        for(unsigned i=1;i<count;++i){
            auto& p=peer(i);
            CHECK(p.host.recovery());
            p.expectGuest(Event::Recovery);
            CHECK(p.remote.gate.guest(p.remote.entry)->status()==lobby().status());
        }
    }
    void garage(Id session){
        for(unsigned i=1;i<count;++i){
            auto& p=peer(i);
            CHECK(p.host.garage());
            p.expectGuest(Event::Garage);
            CHECK(!p.remote.gate.guest(p.remote.entry)->roster());
            CHECK(p.remote.menu.page()==Page::Returning && !p.remote.menu.checked());
            CHECK(!p.remote.menu.state().deployed && !p.remote.menu.state().session);
            CHECK(!p.remote.menu.state().mission && !p.remote.menu.state().loadout);
        }
        CHECK(lobby().returnToGarage(session));
        views();
        for(unsigned i=1;i<count;++i) CHECK(!peer(i).remote.menu.checked());
    }
};

void stale(){
    Squad cancelled(2,Access::Friends,8);
    auto& x=cancelled.peer(1);
    CHECK(x.guest.request());
    x.expectHost(Event::Admission);
    CHECK(x.remote.menu.back());
    x.expectGuest(Event::Rejected);
    CHECK(!x.remote.gate.guest(x.remote.entry));
    Squad a(3,Access::Friends,1),b(3,Access::Friends,2);
    for(auto* s:{&a,&b}){s->admit();s->equip();}
    auto& p=a.peer(1);
    auto& q=b.peer(1);
    auto old=a.vote(1);
    CHECK(q.atHost(old)==Event::Rejected);
    CHECK(q.host.receive(q.hostRoute,old.bytes,Pair::inventory)==Event::Rejected);
    auto current=b.vote(1);
    auto badRoute=q.hostRoute;
    badRoute.entry=a.local.entry;
    CHECK(q.host.receive(badRoute,current.bytes,Pair::inventory)==Event::Rejected);
    badRoute=q.hostRoute;
    ++badRoute.peer;
    CHECK(q.host.receive(badRoute,current.bytes,Pair::inventory)==Event::Rejected);
    for(unsigned off:{0u,4u,5u,6u,7u,8u,16u,24u,32u,48u,88u}){
        auto broken=current;
        broken.bytes[off]^=32;
        CHECK(q.atHost(broken)==Event::Rejected);
    }
    for(std::size_t n=0;n<current.bytes.size();++n)
        CHECK(q.host.receive(q.hostRoute,Input(current.bytes).first(n),Pair::inventory)==Event::Rejected);
    CHECK(q.atHost(current)==Event::Ready);
    CHECK(q.host.publish());
    auto yes=q.toGuest.take();
    CHECK(b.lobby().session().pilot(owner+1)->ready && !q.remote.menu.checked());
    CHECK(q.atGuest(yes)==Event::View && q.remote.menu.checked());
    CHECK(q.host.publish());
    auto delayed=q.toGuest.take();
    auto no=b.vote(1);
    CHECK(q.atHost(no)==Event::Ready && q.host.publish());
    auto latest=q.toGuest.take();
    for(unsigned off:{48u,80u,88u,96u,112u,113u,114u,115u}){
        auto broken=latest;
        broken.bytes[off]^=0x80;
        if(off==48) std::fill_n(broken.bytes.begin()+48,8,std::uint8_t{0});
        CHECK(q.atGuest(broken)==Event::Rejected && q.remote.menu.checked());
    }
    CHECK(q.atGuest(latest)==Event::View && q.atGuest(delayed)==Event::Rejected);
    CHECK(!q.remote.menu.checked());
    CHECK(b.local.menu.open(A::Mission) && b.local.menu.selectMission(b.lobby(),8));
    CHECK(q.atHost(b.vote(1))==Event::Rejected);
    b.views();
    CHECK(!b.local.menu.enabled(A::Sortie));
    p.host.retire();
    CHECK(p.atHost(old)==Event::Rejected && !p.host.publish());
    q.remote.api.leader=owner+1;
    CHECK(q.host.publish());
    q.expectGuest(Event::Rejected);
    CHECK(!q.remote.gate.guest(q.remote.entry));
    b.local.api.unfriended=owner+2;
    CHECK(!b.peer(2).host.publish() && !b.lobby().session().pilot(owner+2));
}

// Exercise the bounded backend without access to its packet bytes. A full
// queue to pilot 1 must not stall or deliver a frame to either other pilot.
void localMission(Squad& s,std::array<std::unique_ptr<LocalPair>,3>& links){
    using M=CoopMission;
    using K=M::Kind;
    using V=M::View;
    using Act=M::Action;
    M m;
    M::ProgressBatch batch;
    M::Attempt a{room,77,s.lobby().session().revision(),8,1};
    CHECK(m.begin(s.lobby(),a));
    auto before=s.lobby().status();
    Id tick=0,sequence=0;
    auto add=[&](K kind,Id ordinal,unsigned stage=0,unsigned slot=0){
        CHECK(m.submit(s.lobby(),a,{++sequence,kind,ordinal,stage,slot})==M::Delivery::Queued);
    };
    auto advance=[&](Act expected){
        auto c=m.step(s.lobby(),a,++tick,V::Playing,&batch);
        CHECK(c && c->action==expected && c->sequence==sequence);
        return *c;
    };
    auto send=[&](LocalPair& link){
        for(unsigned i=0;i<batch.events().size();++i)
            CHECK(link.host.progress(m,batch,i));
        CHECK(!link.host.progress(m,batch,batch.events().size()));
    };
    auto drain=[&](LocalPair& link){
        for(unsigned i=0;i<batch.events().size();++i) CHECK(link.pollGuest()==Event::MissionProgress);
        CHECK(!link.pollGuest());
    };

    // Each guest independently confirms its selected mission and loading.
    add(K::Wave,1);
    advance(Act::ScaleWave);
    for(auto& link:links){
        send(*link);
        CHECK(link->pollGuest()==Event::MissionWait);
        auto wrong=a;
        ++wrong.mission;
        CHECK(!link->guest.beginMission(wrong) && link->pollGuest()==Event::MissionWait);
        CHECK(link->guest.beginMission(a) && !link->guest.beginMission(a));
        drain(*link);
        CHECK(!link->guest.stepMission(a,1,V::Movie));
    }
    // The first 64 waves fill a guest's reorder window during the movie.
    // Wave 65 must remain in the route until the guest can consume it.
    for(unsigned i=2;i<=M::window+1;++i){
        add(K::Wave,i);
        advance(Act::ScaleWave);
        for(auto& link:links){
            send(*link);
            if(i<=M::window) drain(*link);
            else CHECK(link->pollGuest()==Event::MissionWait);
        }
    }
    for(auto& link:links){
        CHECK(link->guest.nextMissionSequence()==1);
        for(unsigned i=1;i<=M::window+1;++i){
            auto c=link->guest.stepMission(a,i+1,V::Playing);
            CHECK(c && c->sequence==i && c->copies==3 && c->action==Act::ScaleWave);
            if(i==1) drain(*link);
        }
    }
    const CoopSession::Event falls[]{{CoopSession::Action::Down,owner+1,0}};
    CHECK(m.resolve(s.lobby(),a,2,falls).accepted);
    for(auto& link:links) CHECK(link->host.recovery() && link->pollGuest()==Event::Recovery);
    auto& fallen=*links[0];
    CHECK(!links[1]->guest.requestRestart(a,1,1));
    CHECK(fallen.guest.requestRestart(a,1,1) && !fallen.guest.requestRestart(a,1,1));
    CHECK(fallen.pollRestart(m,{a,2,3,owner+1,1,1})==Event::RestartQueued);
    CHECK(!fallen.pollRestart(m,{a,2,3,owner+1,1,1}));
    CHECK(s.lobby().status()->downMask==2 && s.lobby().status()->kits[0]==2);
    CHECK(m.standby(s.lobby(),a,owner+1,1,owner)); // host REBOOT READY
    CHECK(m.resolve(s.lobby(),a,3,{}).count==1);
    before=s.lobby().status();
    CHECK(!before->downMask && before->kits[0]==2); // a restart uses no kit
    auto old=a;
    ++a.number;
    CHECK(m.begin(s.lobby(),a));
    for(auto& link:links) CHECK(!link->host.progress(m,batch,0));
    sequence=tick=0;
    add(K::TwoPhase,1);
    advance(Act::StartBoss);
    for(auto& link:links){
        send(*link);
        CHECK(link->pollGuest()==Event::MissionWait && link->guest.beginMission(a));
        drain(*link);
        CHECK(!link->guest.stepMission(old,999,V::Playing));
        auto start=link->guest.stepMission(a,1,V::Playing);
        CHECK(start && start->copies==3 && start->action==Act::StartBoss);
    }
    add(K::Defeat,1,1,0);
    add(K::Defeat,1,1,0);
    add(K::Defeat,1,1,1);
    add(K::Cleared,0);
    CHECK(!m.step(s.lobby(),a,++tick,V::Playing,&batch) && batch.events().size()==4);
    for(auto& link:links){
        send(*link);
        drain(*link);
        CHECK(!link->guest.stepMission(a,tick,V::Playing));
    }
    auto compare=[&](Act expected){
        auto host=advance(expected);
        for(auto& link:links){
            send(*link);
            drain(*link);
            auto guest=link->guest.stepMission(a,tick,V::Playing);
            CHECK(guest && guest->action==expected && guest->sequence==host.sequence &&
                  guest->copies==host.copies && guest->boss==host.boss && guest->ordinal==host.ordinal);
        }
    };
    add(K::Defeat,1,1,2);
    compare(Act::StartSecond);
    for(unsigned i=0;i<3;++i) add(K::Defeat,1,2,i);
    compare(Act::EncounterComplete);
    add(K::IceWorm,2);
    compare(Act::StartBoss);
    add(K::Defeat,2,1,0);
    add(K::Cleared,0);
    add(K::WormFinal,2);
    compare(Act::EncounterComplete);
    add(K::Cleared,0);
    compare(Act::MissionComplete);
    CHECK(before==s.lobby().status());
    for(auto& link:links) CHECK(!link->guest.nextMissionSequence() && !link->guest.beginMission(a));
}

void localTransport(){
    Squad s(4,Access::Friends,900);
    std::array<std::unique_ptr<LocalPair>,3> links;
    for(unsigned i=1;i<4;++i){
        auto& p=s.peer(i);
        auto& g=p.remote;
        auto wrong=p.guestRoute;
        ++wrong.connection;
        LocalPair invalid(p.hostRoute,s.local.gate,wrong,g.source,g.gate,g.menu);
        CHECK(!invalid.active() && !invalid.guest.request());
        auto& link=links[i-1];
        link=std::make_unique<LocalPair>(p.hostRoute,s.local.gate,p.guestRoute,g.source,g.gate,g.menu);
        CHECK(link->active() && link->guest.request());
        CHECK(!link->pollGuest() && !g.gate.guest(g.entry));
        CHECK(link->pollHost(Pair::inventory)==Event::Admission);
        CHECK(!link->pollHost(Pair::inventory) && !g.gate.guest(g.entry));
        CHECK(link->pollGuest()==Event::Admission && !link->pollGuest());
    }
    auto broadcast=[&]{
        CHECK(s.local.menu.update(CoopMenu::project(s.lobby(),owner,4)));
        for(auto& link:links) CHECK(link->host.publish());
        for(auto& link:links) CHECK(link->pollGuest()==Event::View && !link->pollGuest());
    };
    broadcast();
    CHECK(s.local.menu.open(A::Mission) && s.local.menu.selectMission(s.lobby(),8));
    CHECK(s.local.menu.open(A::Garage) && s.local.menu.equipHost(s.lobby(),gear(owner),2));
    broadcast();
    for(unsigned i=1;i<4;++i){
        auto& m=s.peer(i).remote.menu;
        CHECK(m.open(A::Garage));
        auto edit=m.equipGuest(gear(owner+i),2);
        CHECK(edit && links[i-1]->guest.equipment(*edit));
        CHECK(links[i-1]->pollHost(Pair::inventory)==Event::Equipment);
        broadcast();
    }
    for(unsigned i=1;i<4;++i){
        auto vote=s.peer(i).remote.menu.toggleReady();
        CHECK(vote && links[i-1]->guest.vote(*vote));
    }
    for(auto& link:links) CHECK(link->pollHost(Pair::inventory)==Event::Ready);
    broadcast();
    auto& first=*links[0];
    for(unsigned i=0;i<LocalPair::capacity-1;++i) CHECK(first.host.publish());
    CHECK(s.local.menu.launch(s.lobby(),77));
    CHECK(!first.host.publish());
    for(unsigned i:{1u,2u}){
        CHECK(links[i]->host.publish() && links[i]->pollGuest()==Event::Staged);
        CHECK(links[i]->pollGuest()==Event::Launch && !links[i]->pollGuest());
    }
    CHECK(s.peer(1).remote.menu.page()==Page::Lobby);
    for(unsigned i=0;i<LocalPair::capacity-1;++i) CHECK(first.pollGuest()==Event::View);
    CHECK(first.pollGuest()==Event::Staged && !first.pollGuest());
    CHECK(first.host.publish() && first.pollGuest()==Event::Staged);
    CHECK(first.pollGuest()==Event::Launch && !first.pollGuest());
    CHECK(s.lobby().resolve(77,s.lobby().session().revision(),1,{}).accepted);
    localMission(s,links);
    for(auto& link:links){
        CHECK(link->host.recovery() && link->pollGuest()==Event::Recovery);
        CHECK(link->host.garage() && link->pollGuest()==Event::Garage);
    }
    CHECK(s.lobby().returnToGarage(77));
    broadcast();

    auto& p=s.peer(1);
    auto& g=p.remote;
    CHECK(first.host.publish() && g.menu.open(A::Garage));
    auto edit=g.menu.equipGuest(gear(owner+1),2);
    CHECK(edit && first.guest.equipment(*edit));
    first.close();
    CHECK(!first.active() && !first.pollGuest() && !first.pollHost(Pair::inventory));
    CHECK(!first.host.publish() && !first.guest.equipment(*edit));
    CHECK(s.local.gate.left(s.local.entry,owner+1));
    CHECK(!s.lobby().session().pilot(owner+1));
    g.gate.leave(g.entry);
    g.source.clear(g.entry);
    g.menu.disconnect();
    ++g.entry.generation;
    g.api.entry=g.entry;
    CHECK(g.source.select(g.entry,owner+1,owner) && g.menu.open(A::Coop));
    CHECK(g.source.duringEnter(g.entry,room,1,false,[]{return true;}));
    auto h=p.hostRoute;
    auto c=p.guestRoute;
    c.entry=g.entry;
    c.connection=++h.connection;
    LocalPair again(h,s.local.gate,c,g.source,g.gate,g.menu);
    CHECK(!again.pollGuest() && !again.pollHost(Pair::inventory));
    CHECK(again.guest.request() && again.pollHost(Pair::inventory)==Event::Admission);
    CHECK(again.pollGuest()==Event::Admission && again.host.publish());
    CHECK(again.pollGuest()==Event::View && !g.menu.state().loadout && !g.menu.checked());
    CHECK(!again.guest.equipment(*edit));
}

void loadingProgress(){
    Squad s(2,Access::Invited,234);
    s.admit();
    s.equip();
    s.ready();
    s.launch(65,false);
    auto& peer=s.peer(1);
    auto& lobby=s.lobby();
    CoopMission host;
    CoopMission::Attempt a{room,65,lobby.session().revision(),lobby.session().mission(),1};
    CoopMission::ProgressBatch batch;
    CHECK(host.begin(lobby,a));
    CHECK(host.submit(lobby,a,{1,CoopMission::Kind::IceWorm,1})==CoopMission::Delivery::Queued);
    CHECK(host.step(lobby,a,1,CoopMission::View::Playing,&batch));
    CHECK(peer.host.progress(host,batch,0));
    auto good=peer.toGuest.take();
    CHECK(good.bytes.size()==128);
    for(unsigned pos:{4u,6u,7u,8u,16u,24u,32u,48u,52u,53u,54u,56u,64u,72u,88u,112u,120u,127u}){
        auto bad=good;
        bad.bytes[pos]^=0x80;
        CHECK(peer.atGuest(bad)==Event::Rejected);
    }
    auto missing=good;
    missing.bytes[80]=0;
    CHECK(peer.atGuest(missing)==Event::Rejected && peer.atGuest(good)==Event::MissionWait);
    CHECK(peer.guest.beginMission(a));
    CHECK(peer.atGuest(good)==Event::MissionProgress && peer.atGuest(good)==Event::Rejected);
    auto start=peer.guest.stepMission(a,1,CoopMission::View::Playing);
    CHECK(start && start->boss==CoopSession::Boss::IceWorm && start->copies==1);
    CHECK(peer.guest.abortMission(a) && !peer.guest.nextMissionSequence());
    s.garage(65);
}

void reverseProgress(){
    using M=CoopMission;
    using V=M::View;
    Squad s(2,Access::Invited,235);
    s.admit();s.equip();s.ready();s.launch(65,false);
    auto& p=s.peer(1);
    auto& roomState=s.lobby();
    M host;
    M::Attempt a{room,65,roomState.session().revision(),roomState.session().mission(),1};
    CHECK(host.begin(roomState,a) && p.guest.beginMission(a));
    M::ProgressBatch batch;
    auto send=[&](Id i,M::Kind kind){
        CHECK(host.submit(roomState,a,{i,kind,kind==M::Kind::Cleared?0:i})==M::Delivery::Queued);
        CHECK(host.step(roomState,a,i,V::Playing,&batch));
        CHECK(p.host.progress(host,batch,0));
        return p.toGuest.take();
    };
    std::vector<Transfer> frames;
    for(Id i=1;i<=M::window;++i) frames.push_back(send(i,M::Kind::Wave));
    for(auto it=frames.rbegin();it!=frames.rend();++it){
        CHECK(p.atGuest(*it)==Event::MissionProgress && p.atGuest(*it)==Event::Rejected);
        CHECK(!p.guest.stepMission(a,1,V::Movie));
    }
    for(Id i=1;i<=M::window;++i){
        auto c=p.guest.stepMission(a,1+i,V::Playing);
        CHECK(c && c->sequence==i && c->action==M::Action::ScaleWave);
    }
    CHECK(host.resolve(roomState,a,roomState.status()->tick+1,{}).accepted && p.host.recovery());
    auto status=p.toGuest.take();
    auto next=send(65,M::Kind::Wave);
    CHECK(p.atGuest(next)==Event::MissionProgress && p.atGuest(status)==Event::Recovery);
    CHECK(p.atGuest(status)==Event::Rejected && p.atGuest(frames.front())==Event::Rejected);
    auto last=send(66,M::Kind::Cleared);
    CHECK(p.host.garage());
    auto back=p.toGuest.take();
    CHECK(p.atGuest(back)==Event::MissionWait && p.atGuest(last)==Event::MissionProgress);
    CHECK(p.atGuest(back)==Event::MissionWait && !p.guest.stepMission(a,66,V::Loading));
    auto wave=p.guest.stepMission(a,67,V::Playing);
    CHECK(wave && wave->sequence==65 && p.atGuest(back)==Event::MissionWait);
    auto clear=p.guest.stepMission(a,68,V::Playing);
    CHECK(clear && clear->action==M::Action::MissionComplete && p.atGuest(back)==Event::Garage);
    CHECK(p.atGuest(back)==Event::Rejected && p.atGuest(last)==Event::Rejected);
    std::puts("PASS reverse 64 authenticated frames, status, duplicates, deferred return");

    // New launch on the same routes. Consume only the worm start before
    // retrying. The host really did process all of the delayed facts.
    CHECK(roomState.returnToGarage(65));
    s.views();
    s.equip();s.ready();s.launch(66,false);
    a={room,66,roomState.session().revision(),roomState.session().mission(),1};
    CHECK(host.begin(roomState,a) && p.guest.beginMission(a));
    CHECK(p.atGuest(send(1,M::Kind::IceWorm))==Event::MissionProgress);
    auto worm=p.guest.stepMission(a,1,V::Playing);
    CHECK(worm && worm->boss==M::Boss::IceWorm);
    frames.clear();
    for(Id i=2;i<=M::window;++i) frames.push_back(send(i,M::Kind::Wave));
    CHECK(host.submit(roomState,a,{M::window+1,M::Kind::WormFinal,1})==M::Delivery::Queued);
    auto final=host.step(roomState,a,M::window+1,V::Playing,&batch);
    CHECK(final && final->action==M::Action::EncounterComplete && p.host.progress(host,batch,0));
    auto delayed=p.toGuest.take();
    ++a.number;
    CHECK(host.begin(roomState,a) && p.guest.beginMission(a) && p.host.garage());
    auto ret=p.toGuest.take();
    CHECK(p.atGuest(ret)==Event::MissionWait);
    CHECK(p.atGuest(delayed)==Event::Rejected && p.atGuest(ret)==Event::MissionWait);
    for(auto it=frames.rbegin();it!=frames.rend();++it){
        CHECK(p.atGuest(ret)==Event::MissionWait);
        CHECK(p.atGuest(*it)==Event::Rejected && p.atGuest(*it)==Event::Rejected);
    }
    CHECK(p.atGuest(delayed)==Event::Rejected);
    CHECK(!p.guest.stepMission(a,1,V::Playing) && p.guest.nextMissionSequence()==1);
    CHECK(p.atGuest(ret)==Event::Garage);
    std::puts("PASS reversed 63 old adds + WormFinal, actual missing predecessor blocks Garage");
}

#include "coop_arm_cases.hpp"
#include "coop_equipment_cases.hpp"
#include "coop_signal_cases.hpp"
void run(){
    signalCases();
    equipmentCases();
    armCases();
    loadingProgress();
    reverseProgress();
    localTransport();
    stale();
    for(Id round=1;round<=32;++round){
        for(auto mode:{Access::Friends,Access::Invited}) for(unsigned n:{2u,3u,4u}){
            Squad s(n,mode,round);
            s.admit(true);
            for(Id session:{51u,52u}){
                s.equip();
                s.ready();
                s.launch(session,session==52);
                s.garage(session);
            }
        }
    }
}
} // namespace

int main(){
    run();
    std::puts("PASS guest mission: delayed load, 65 waves, checkpoint, three bosses, worm and clear");
    std::puts("PASS local duplex: four pilots, backpressure, partial launch retry, close + rejoin");
    std::puts("PASS control: 192 rooms, 384 sorties, 768 guest launch commits, direct + invited, "
              "private gear, Ready, recovery, garage, enqueue retry, stale and malformed packets");
}
