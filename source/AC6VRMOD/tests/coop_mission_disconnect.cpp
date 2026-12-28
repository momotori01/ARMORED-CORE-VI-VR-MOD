// Standalone integration test. Only synthetic local verification, menu input
// and the real in-process control queues. Never open Steam, devices or sockets.
#include "coop_control_local.hpp"
#include "coop_mission_restart.hpp"
#include <cstdio>
#include <cstdlib>
#if __has_include("coop_mission_progress.hpp")
#define MISSION_GUEST_REPLAY 1
#else
#define MISSION_GUEST_REPLAY 0
#endif

namespace {
using namespace ac6;
using namespace ac6::control;
using M=CoopMission;
using A=CoopMenu::Action;
using Page=CoopMenu::Page;
using Entry=CoopInvite::Entry;
using Access=CoopInvite::Access;
using Pair=control::LocalPair;
constexpr Id lobby=9001;
#define CHECK(t) do{if(!(t)){std::fprintf(stderr,"line %d: %s\n",__LINE__,#t);std::exit(1);}}while(0)

struct Reader final : CoopInviteSteam::Api,CoopInviteSteam::Checks {
    Id self{},missing{},leader=1;
    int players{};
    Id local() noexcept override {return self;}
    int relationship(Id) noexcept override {return 3;}
    Id owner(Id room) noexcept override {return room==lobby?leader:0;}
    int count(Id room) noexcept override {return room==lobby?players:0;}
    Id member(Id room,int i) noexcept override {return room==lobby && i>=0 && i<players?Id(i+1):0;}
    bool inviteOnlyNow(Entry e,Id,Id) noexcept override {return e.access==Access::Invited;}
    bool authenticated(Entry,Id,Id peer) noexcept override {return peer!=missing;}
};
struct Pilot {
    Reader reader;
    CoopInviteSteam steam{reader,&reader};
    CoopInvite gate{steam};
    CoopMenu menu;
    Entry entry{};
    explicit Pilot(Id id):menu(id){reader.self=id;}
    void open(Id serial,unsigned count,Access access){
        entry={lobby,serial*10+reader.self,access};
        reader.players=int(count);
        reader.missing=0;
        CHECK(menu.open(A::Coop) && steam.select(entry,reader.self,1));
        const bool invited=access==Access::Invited;
        CHECK(steam.duringEnter(entry,lobby,1,invited,[&]{
            if(reader.self==1) return gate.created(entry,1);
            return !invited || gate.entered({entry,serial,1,reader.self,true,true,true});
        }));
    }
    void retire(){
        gate.leave(entry);
        steam.clear(entry);
        menu.disconnect();
    }
};

// Keep the same admission adapters across reconnects, including their
// monotonically increasing receipt and entry generations.
struct Room {
    Pilot host{1};
    Pilot pilots[3]{Pilot{2},Pilot{3},Pilot{4}};
    std::array<std::unique_ptr<Pair>,3> links;
    std::array<Route,3> routes{};
    unsigned n{};
    M mission;
    M::Attempt run{};
    CoopLobby& room(){
        auto* p=host.gate.host(host.entry);
        CHECK(p);
        return *p;
    }
    CoopGuest& member(unsigned i){
        auto& p=pilots[i];
        auto* g=p.gate.guest(p.entry);
        CHECK(g);
        return *g;
    }
    static bool gear(CoopLobby::Request r,Id loadout,unsigned kits){
        return loadout==100+r.pilot && kits==2;
    }
    void views(){
        CHECK(host.gate.refresh(host.entry));
        CHECK(host.menu.update(CoopMenu::project(room(),1,host.gate.memberCount(host.entry))));
        for(unsigned i=0;i<n-1;++i){
            CHECK(links[i]->host.publish() && links[i]->pollGuest()==Event::View);
        }
    }
    void start(unsigned count,Access mode,Id serial){
        n=count;
        host.open(serial,1,mode);
        CHECK(host.menu.enter(A::Create,lobby,1,CoopMenu::project(room(),1,1)));
        for(unsigned i=0;i<n-1;++i){
            if(mode==Access::Invited)
                CHECK(host.gate.sent({host.entry,serial*10+i,1,i+2,true,true,true}));
            pilots[i].open(serial,n,mode);
            auto& p=pilots[i];
            const Id connection=100*serial+i+1;
            routes[i]={host.entry,1,i+2,connection};
            Route guest{p.entry,i+2,1,connection};
            links[i]=std::make_unique<Pair>(routes[i],host.gate,guest,p.steam,p.gate,p.menu);
            CHECK(links[i]->active());
        }
        host.reader.players=int(n);
        for(unsigned i=0;i<n-1 && mode==Access::Friends;++i){
            auto& link=*links[i];
            CHECK(link.guest.request() && link.pollHost(gear)==Event::Admission);
            CHECK(link.pollGuest()==Event::Admission);
        }
        mission=M{};
        launch(500+serial);
    }
    void launch(Id session){
        views();
        CHECK(host.menu.open(A::Mission) && host.menu.selectMission(room(),7));
        CHECK(host.menu.open(A::Garage) && host.menu.equipHost(room(),101,2));
        views();
        for(unsigned i=0;i<n-1;++i){
            auto& menu=pilots[i].menu;
            CHECK(menu.open(A::Garage));
            auto equipment=menu.equipGuest(102+i,2);
            CHECK(equipment && links[i]->guest.equipment(*equipment));
            CHECK(links[i]->pollHost(gear)==Event::Equipment);
            views();
        }
        for(unsigned i=0;i<n-1;++i){
            auto vote=pilots[i].menu.toggleReady();
            CHECK(vote && links[i]->guest.vote(*vote));
            CHECK(links[i]->pollHost(gear)==Event::Ready);
        }
        views();
        auto roster=host.menu.launch(room(),session);
        CHECK(roster && roster->count==n);
        run={lobby,session,roster->sortie,7,1};
        CHECK(mission.begin(room(),run));
        for(unsigned i=0;i<n-1;++i){
            auto& link=*links[i];
            CHECK(link.host.publish() && link.pollGuest()==Event::Staged);
            CHECK(link.pollGuest()==Event::Launch && member(i).roster()==roster);
#if MISSION_GUEST_REPLAY
            CHECK(link.guest.beginMission(run));
#endif
        }
    }
    void status(){
        for(unsigned i=0;i<n-1;++i){
            auto& link=*links[i];
            CHECK(link.host.recovery() && link.pollGuest()==Event::Recovery);
            CHECK(member(i).status()==room().status());
        }
    }
    void down(){
        CHECK(mission.submit(room(),run,{1,M::Kind::IceWorm,1})==M::Delivery::Queued);
#if MISSION_GUEST_REPLAY
        M::ProgressBatch start;
        auto c=mission.step(room(),run,1,M::View::Playing,&start);
        for(unsigned i=0;i<n-1;++i){
            auto& link=*links[i];
            CHECK(link.host.progress(mission,start,0) && link.pollGuest()==Event::MissionProgress);
            auto guest=link.guest.stepMission(run,1,M::View::Playing);
            CHECK(guest && guest->boss==M::Boss::IceWorm && guest->copies==1);
        }
#else
        auto c=mission.step(room(),run,1,M::View::Playing);
#endif
        CHECK(c && c->boss==M::Boss::IceWorm && c->copies==1);
        const CoopSession::Event stopped[]{{CoopSession::Action::Down,2,0}};
        CHECK(mission.resolve(room(),run,1,stopped).accepted && room().status()->downMask==2);
        status();
    }
    void retry(bool loaded=true){
        const auto stale=coopwire::missionRestart(run,2,1,1);
        ++run.number;
        CHECK(mission.begin(room(),run));
        CHECK(!coopwire::receiveMissionRestart(room(),mission,2,{run,1,2,2,1,1},stale));
#if MISSION_GUEST_REPLAY
        if(loaded) for(unsigned i=0;i<n-1;++i) CHECK(links[i]->guest.beginMission(run));
#else
        (void)loaded;
#endif
    }
    void restart(){
        // The host observation and the authenticated sender are supplied
        // separately. This direct wire decoder is not an AC6C restart route.
        const auto p=coopwire::missionRestart(run,2,1,1);
        const M::Restart proof{run,1,2,2,1,1};
        CHECK(coopwire::receiveMissionRestart(room(),mission,2,proof,p));
        CHECK(!coopwire::receiveMissionRestart(room(),mission,2,proof,p));
        CHECK(room().status()->kits[0]==2 && room().status()->downMask==2);
        CHECK(mission.standby(room(),run,2,1,1)); // host REBOOT READY, host nearby
    }
    void revive(){
        auto result=mission.resolve(room(),run,2,{});
        CHECK(result.accepted && result.count==1 && result.revived[0].pilot==2);
        // A restart consumes no kit.
        CHECK(room().status()->kits[0]==2 && room().status()->downMask==0);
        status();
    }
    void finish(){
        for(unsigned i=0;i<n-1;++i)
            CHECK(links[i]->host.garage() && links[i]->pollGuest()==Event::Garage);
        CHECK(room().returnToGarage(run.session) && !mission.sync(room()));
        views();
        CHECK(host.menu.page()==Page::Lobby);
        for(unsigned i=0;i<n-1;++i)
            CHECK(pilots[i].menu.page()==Page::Lobby && !pilots[i].menu.checked());
    }
    void retire(){
        for(unsigned i=0;i<n-1;++i){
            links[i]->close();
            pilots[i].retire();
        }
        host.retire();
    }
};

// Test-only integration order. The caller owns authenticated control
// closure events; never turn an enqueue failure or a VC outage into one.
bool stopOnClosedControl(Room& s,Route observed){
    if(observed.entry!=s.host.entry || !observed.valid()) return false;
    for(unsigned i=0;i<s.n-1;++i){
        if(s.routes[i]!=observed || s.links[i]->active()) continue;
        if(!s.host.gate.refresh(s.host.entry)) return s.mission.abort(s.run);
        if(!s.mission.sync(s.room())) return s.mission.status()==M::State::Detached;
        return s.mission.abort(s.run);
    }
    return false;
}

void fresh(Room& s,unsigned count,Access mode,Route old,M::Attempt attempt){
    s.retire();
    s.start(count,mode,2);
    CHECK(!stopOnClosedControl(s,old));
    CHECK(!s.host.gate.left(old.entry,old.peer));
    CHECK(s.run.session>attempt.session && s.mission.current(s.room(),s.run));
    s.down();s.retry();
    const auto late=coopwire::missionRestart(attempt,2,1,1);
    CHECK(!coopwire::receiveMissionRestart(s.room(),s.mission,2,{s.run,1,2,2,1,1},late));
    CHECK(!s.mission.resolve(s.room(),attempt,2,{}).accepted);
    CHECK(s.room().status()->kits[0]==2 && s.room().status()->downMask==2);
    s.restart();s.revive();s.finish();s.retire();
}

void cutAt(unsigned count,Access mode,unsigned peer,unsigned phase){
    Room s;
    s.start(count,mode,1);
    if(phase>=1) s.down();
    if(phase>=2) s.retry();
    if(phase>=3) s.restart();
    if(phase>=4){
        // After a committed host recovery a loss must not undo it. No kit
        // is consumed by a restart.
        CHECK(s.mission.resolve(s.room(),s.run,2,{}).count==1);
        CHECK(s.room().status()->kits[0]==2);
    }
    if(phase>=5) CHECK(s.links[peer]->host.recovery());
    const auto before=s.room().status();
    const auto route=s.routes[peer];
    CHECK(!stopOnClosedControl(s,route));
    s.links[peer]->close();
    CHECK(!s.links[peer]->pollGuest() && !s.links[peer]->host.recovery());
    auto stale=route;
    ++stale.connection;
    CHECK(!stopOnClosedControl(s,stale));
    CHECK(stopOnClosedControl(s,route) && !stopOnClosedControl(s,route));
    CHECK(!s.mission.nextSequence() && !s.mission.resolve(s.room(),s.run,2,{}).accepted);
    CHECK(!s.mission.resolve(s.room(),s.run,3,{}).accepted);
    CHECK(!s.mission.step(s.room(),s.run,3,M::View::Playing) && before==s.room().status());
    CHECK(s.mission.submit(s.room(),s.run,{2,M::Kind::WormFinal,1})==M::Delivery::Rejected);
    fresh(s,count,mode,route,s.run);
}

void authorityLost(Access mode,unsigned count){
    Room s;
    s.start(count,mode,1);
    s.down();s.retry();s.restart();
    // Owner replacement makes the borrowed lobby pointer invalid. Abort
    // using the saved attempt, without touching the previous lobby again.
    s.host.reader.leader=99;
    for(unsigned i=0;i<count-1;++i){
        s.links[i]->close();
        auto& p=s.pilots[i];
        p.reader.leader=99;
        CHECK(!p.gate.refresh(p.entry) && !p.gate.guest(p.entry));
        p.reader.leader=1;
    }
    CHECK(stopOnClosedControl(s,s.routes[0]) && !s.host.gate.host(s.host.entry));
    CHECK(s.mission.status()==M::State::Aborted && !s.mission.nextSequence());
    s.host.reader.leader=1;
    fresh(s,count,mode,s.routes[0],s.run);
}

void survivorFirst(Access mode,unsigned count){
    Room s;
    s.start(count,mode,1);
    s.down();s.retry();s.restart();
    // Survivor learns of a confirmed departure before the host. A later
    // recovery for the old roster cannot reattach that deployment.
    auto& survivor=s.pilots[0];
    survivor.reader.players=int(count-1);
    CHECK(survivor.gate.left(survivor.entry,count) && !s.member(0).roster());
    CHECK(s.links[0]->host.recovery() && s.links[0]->pollGuest()==Event::Rejected);
    CHECK(!s.member(0).status());
    s.links[count-2]->close();
    CHECK(stopOnClosedControl(s,s.routes[count-2]));
    CHECK(!s.mission.resolve(s.room(),s.run,2,{}).accepted && s.room().status()->kits[0]==2);
    s.host.reader.players=int(count-1);
    CHECK(s.host.gate.left(s.host.entry,count) && !s.room().roster());
    for(unsigned i=0;i<count-2;++i){
        s.pilots[i].reader.players=int(count-1);
        CHECK(s.links[i]->host.publish() && s.links[i]->pollGuest()==Event::View);
        CHECK(s.pilots[i].menu.page()==Page::Lobby && !s.pilots[i].menu.checked());
    }
    s.retire();
}

void congestion(Access mode){
    Room s;
    s.start(2,mode,1);
    s.down();s.retry();s.restart();
    auto& pair=*s.links[0];
    for(unsigned i=0;i<Pair::capacity;++i) CHECK(pair.host.recovery());
    CHECK(!pair.host.recovery() && pair.active() && !stopOnClosedControl(s,s.routes[0]));
    for(unsigned i=0;i<Pair::capacity;++i) CHECK(pair.pollGuest()==Event::Rejected);
    s.revive();s.finish();s.retire();
}

void departure(Access mode,unsigned count){
    Room s;
    s.start(count,mode,1);
    s.down();s.retry();s.restart();
    s.host.reader.missing=count;
    CHECK(s.host.gate.refresh(s.host.entry) && !s.room().roster());
    CHECK(!s.mission.sync(s.room()) && s.mission.status()==M::State::Detached);
    CHECK(!s.mission.resolve(s.room(),s.run,2,{}).accepted);
    s.links[count-2]->close();
    for(unsigned i=0;i<count-2;++i){
        auto& link=*s.links[i];
        // If observed too soon the new projection is not sufficient evidence
        // for a guest to revoke a still-verified deployment.
        if(link.host.publish()) (void)link.pollGuest();
    }
    s.host.reader.players=int(count-1);
    CHECK(s.host.gate.refresh(s.host.entry));
    for(unsigned i=0;i<count-2;++i){
        auto& p=s.pilots[i];
        auto& link=*s.links[i];
        p.reader.players=int(count-1);
        CHECK(p.gate.left(p.entry,count));
        CHECK(link.host.publish() && link.pollGuest()==Event::View);
        CHECK(!s.member(i).roster() && p.menu.page()==Page::Lobby && !p.menu.checked());
        CHECK(p.menu.state().count==count-1 && !p.menu.state().mission && !p.menu.state().loadout);
    }
    CHECK(s.host.menu.update(CoopMenu::project(s.room(),1,s.host.gate.memberCount(s.host.entry))));
    CHECK(s.host.menu.page()==Page::Lobby && !s.host.menu.enabled(A::Sortie));
    // Re-equip and vote again in the same entry, with a smaller squad.
    s.n=count-1;
    s.pilots[count-2].retire();
    s.launch(502);
    s.down();s.retry();s.restart();s.revive();s.finish();s.retire();
}

#if MISSION_GUEST_REPLAY
void loading(Access mode,bool failed){
    Room s;
    s.start(2,mode,1);
    s.down();s.retry(false);
    auto& link=*s.links[0];
    M::ProgressBatch b;
    CHECK(s.mission.submit(s.room(),s.run,{1,M::Kind::IceWorm,1})==M::Delivery::Queued);
    CHECK(s.mission.step(s.room(),s.run,1,M::View::Playing,&b) && link.host.progress(s.mission,b,0));
    CHECK(link.pollGuest()==Event::MissionWait && link.active());
    if(failed){
        // Local load actually failed. No invented successful load to pop
        // the notification, and no advancing the queue past its head.
        CHECK(link.host.garage() && link.pollGuest()==Event::MissionWait);
        link.close();
        CHECK(stopOnClosedControl(s,s.routes[0]));
        fresh(s,2,mode,s.routes[0],s.run);
        return;
    }
    s.restart();
    CHECK(s.mission.resolve(s.room(),s.run,2,{}).count==1 && link.host.recovery());
    CHECK(link.pollGuest()==Event::MissionWait && !stopOnClosedControl(s,s.routes[0]));
    CHECK(link.guest.beginMission(s.run) && link.pollGuest()==Event::MissionProgress);
    CHECK(link.pollGuest()==Event::Recovery && s.member(0).status()==s.room().status());
    auto c=link.guest.stepMission(s.run,1,M::View::Playing);
    CHECK(c && c->copies==1 && c->boss==M::Boss::IceWorm && !link.pollGuest());
    s.finish();s.retire();
}
#endif
} // namespace

int main(){
    unsigned cuts=0;
    for(auto mode:{Access::Invited,Access::Friends}){
        for(unsigned n=2;n<=4;++n)
            for(unsigned i=0;i<n-1;++i)
                for(unsigned phase=0;phase<6;++phase){cutAt(n,mode,i,phase);++cuts;}
        for(unsigned n=2;n<=4;++n) authorityLost(mode,n);
        for(unsigned n=3;n<=4;++n) survivorFirst(mode,n);
        congestion(mode);
        departure(mode,3);
        departure(mode,4);
#if MISSION_GUEST_REPLAY
        loading(mode,false);
        loading(mode,true);
#endif
    }
    std::printf("PASS %u control loss fixtures, 2 admission modes, 6 cut points, fresh launch + restart\n",cuts);
    std::puts("PASS 6 owner changes and 4 survivor-first detachments");
    std::puts("PASS 2 backpressure fixtures, 4 host-first detachments, smaller confirmed redeployment");
#if MISSION_GUEST_REPLAY
    std::puts("PASS 4 guest load fixtures: normal wait and failed load with pending Garage");
#endif
}
