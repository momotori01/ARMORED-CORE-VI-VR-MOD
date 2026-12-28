#include "coop_menu_prep.hpp"
#include "coop_messages.hpp"
#include "coop_mission_restart.hpp"
#include "coop_mission_supply.hpp"
#include "coop_streams.hpp"
#include "voice_squad.hpp"
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
using namespace ac6;
using Prep=CoopPrep;
using Id=Prep::Id;
using K=Prep::Key;
using A=Prep::Action;
using P=Prep::Page;
using S=Prep::Status;
using List=Prep::Catalog;
using Entry=Prep::Entry;
#define CHECK(c) do{if(!(c))throw std::runtime_error(std::to_string(__LINE__)+" " #c);}while(false)
constexpr Entry hostEntry{77,12},guestEntry{77,3};
struct Source final:CoopInvite::Source {
    CoopInvite::Snapshot s;
    Source(Id id,Entry e,unsigned n):s{e,id,1,true,true,{{{1,true,true},{2,true,true},{3,false,true}}},n}{}
    CoopInvite::Snapshot read() noexcept override {return s;}
};

Id select(Prep& p,const List& c,std::size_t i){
    Id token=p.show(c);
    CHECK(token && p.rows().size()==c.rows.size());
    CHECK(!p.key(token,K::Accept)); // opening button still held
    while(p.cursor()!=i){
        auto old=p.cursor();
        auto key=i>old?K::Down:K::Up;
        CHECK(!p.key(token,K::Released) && !p.key(token,key));
        auto next=p.cursor();
        CHECK(next!=old && !p.key(token,key) && p.cursor()==next);
    }
    CHECK(!p.key(token,K::Released) && p.key(token,K::Accept));
    return token;
}

struct Pair {
    Source local{1,hostEntry,1},peer{2,guestEntry,2};
    CoopInvite host{local},client{peer};
    Prep h{1},g{2};
    Id serial{};
    List missions{1,9,A::Mission,{{11,"MISSION 01",0,true},{12,"MISSION 02",0,false},{13,"MISSION 03",0,true}}};
    List own{1,4,A::Garage,{{31,"CALDERA",3,true},{32,"FROST",2,true}}};
    List other{2,8,A::Garage,{{41,"WREN",2,true},{42,"FINCH",1,true}}};
    CoopLobby& room(){auto* p=host.host(hostEntry);CHECK(p);return *p;}
    Prep::View view(Id id){
        auto& s=room().session();
        return {id==1?hostEntry:peer.s.entry,++serial,
                CoopMenu::project(room(),id,host.memberCount(hostEntry)),s.pilot(id)?s.pilot(id)->kits:0};
    }
    Pair(){
        CHECK(!h.open(Prep::Origin::Garage,false));
        CHECK(h.open(Prep::Origin::Main,true) && h.backToOrigin());
        CHECK(h.open(Prep::Origin::Garage,true) && g.open(Prep::Origin::Main,true));
        CHECK(host.created(hostEntry,1) && h.enter(1,view(1)));
        CHECK(h.status()==S::Membership && h.origin()==Prep::Origin::Garage);
        CHECK(host.sent({hostEntry,1,1,2,true,true,true}));
        CHECK(client.entered({guestEntry,1,1,2,true,true,true}));
        local.s.count=2;
        CHECK(host.refresh(hostEntry) && h.refresh(view(1)) && g.enter(1,view(2)));
        CHECK(!g.show(missions) && !g.show(own) && !g.vote(other));
        auto fake=missions;
        fake.viewer=2;
        CHECK(!g.show(fake) && !h.show(other) && !g.sortie(host,101,missions,other));
    }
    void hostSetup(){
        auto t=select(h,missions,2);
        CHECK(h.chooseHost(t,missions,host) && !h.chooseHost(t,missions,host));
        CHECK(h.status()==S::Equipment && room().session().mission()==13);
        CHECK(h.chooseHost(select(h,own,1),own,host));
        CHECK(g.refresh(view(2)) && !g.ui().state().loadout && !g.vote(other));
    }
    void equipment(){
        auto gear=g.chooseGuest(select(g,other,0),other);
        CHECK(gear && g.waiting() && g.status()==S::Confirming);
        CHECK(!g.enabled(A::Ready) && !g.enabled(A::Garage) && g.enabled(A::Leave));
        CHECK(!g.vote(other) && !g.show(other) && !g.ui().state().loadout);
        CHECK(!room().equipGuest(1,gear->request,gear->loadout,gear->kits));
        CHECK(room().equipGuest(2,gear->request,gear->loadout,gear->kits));
        auto ok=view(2);
        auto wrong=ok;
        ++wrong.kits;
        CHECK(!g.reply(gear->request,true,wrong) && g.waiting());
        CHECK(g.reply(gear->request,true,ok) && !g.waiting());
        CHECK(!g.reply(gear->request,true,ok));
        CHECK(h.refresh(view(1)) && h.ui().state().loadout==32 && g.ui().state().loadout==41);
    }
    void vote(bool value=true){
        auto v=g.vote(other);
        CHECK(v && v->ready==value && !g.vote(other) && !g.show(other));
        auto p=coopwire::ready(v->request,value);
        CHECK(coopwire::receiveReady(room(),2,p) && !coopwire::receiveReady(room(),2,p));
        CHECK(g.ui().checked()!=value && !g.reply(v->request,true,view(1)));
        CHECK(g.refresh(view(2)) && g.waiting() && !g.vote(other));
        CHECK(g.reply(v->request,true,view(2)) && g.ui().checked()==value);
        CHECK(h.refresh(view(1)) && h.ui().enabled(A::Sortie)==value);
    }
};

void picker(){
    Pair s;
    auto invalid=s.missions;
    invalid.rows[2].id=11;
    CHECK(!s.h.show(invalid));
    invalid=s.own;
    invalid.rows[0].kits=65536;
    CHECK(!s.h.show(invalid));
    auto id=s.h.show(s.missions);
    CHECK(id && !s.h.key(id,K::Released) && !s.h.key(id,K::Down));
    CHECK(!s.h.key(id,K::Released) && !s.h.key(id,K::Accept)); // locked mission
    CHECK(!s.h.key(id,K::Released) && !s.h.key(id,K::Back));
    CHECK(s.h.ui().page()==P::Lobby && !s.room().session().mission());
    auto stale=select(s.h,s.missions,0);
    s.h.lostFocus();
    auto fresh=select(s.h,s.missions,2);
    CHECK(!s.h.chooseHost(stale,s.missions,s.host));
    invalid=s.missions;
    std::swap(invalid.rows[0],invalid.rows[2]);
    CHECK(!s.h.chooseHost(fresh,invalid,s.host) && !s.room().session().mission());
    s.hostSetup();
}

void selectionChanges(){
    Pair s;
    s.hostSetup();
    auto stale=select(s.g,s.other,0);
    ++s.other.revision;
    CHECK(!s.g.chooseGuest(stale,s.other));
    stale=select(s.g,s.other,0);
    CHECK(s.h.chooseHost(select(s.h,s.missions,0),s.missions,s.host));
    CHECK(s.g.refresh(s.view(2)) && !s.g.chooseGuest(stale,s.other));
    s.equipment();
    auto revoked=s.other;
    revoked.rows[0].available=false;
    CHECK(!s.g.vote(revoked));
    auto v=s.g.vote(s.other);
    CHECK(v && !s.g.ui().checked());
    auto old=s.view(2);
    auto wrong=v->request;
    ++wrong.sequence;
    CHECK(!s.g.reply(wrong,false,old) && s.g.waiting());
    CHECK(s.g.reply(v->request,false,s.view(2)) && !s.g.waiting());
    CHECK(!s.g.refresh(old));
    s.vote();
    CHECK(!s.g.show(s.other));
    s.other.rows[0].available=false;
    s.vote(false);
    s.other.rows[0].available=true;
    s.vote();
    auto oldPlan=s.h.ui().state().plan;
    CHECK(s.h.chooseHost(select(s.h,s.missions,0),s.missions,s.host));
    CHECK(s.h.ui().state().plan==oldPlan && s.h.ui().enabled(A::Sortie));
    s.own.rows[1].kits=1;
    CHECK(!s.h.sortie(s.host,91,s.missions,s.own));
    CHECK(s.h.chooseHost(select(s.h,s.own,1),s.own,s.host));
    CHECK(s.g.refresh(s.view(2)) && !s.g.ui().checked() && !s.h.ui().enabled(A::Sortie));
    CHECK(s.room().session().pilot(2)->kits==2);
}

void revoked(){
    Pair s;
    s.hostSetup();s.equipment();
    auto v=s.g.vote(s.other);
    CHECK(v && s.g.waiting());
    auto late=s.view(2);
    auto revoked=s.view(2);
    revoked.state.count=1;
    revoked.state.loadout=0;
    CHECK(!s.g.refresh(revoked) && s.g.ui().page()==P::Main && !s.g.waiting());
    CHECK(!s.g.reply(v->request,true,late) && !s.g.vote(s.other));
}

void staleMember(){
    Pair s;
    s.hostSetup();s.equipment();s.vote();
    s.local.s.count=3;
    CHECK(!s.h.sortie(s.host,70,s.missions,s.own));
    s.local.s.count=2;
    CHECK(s.host.refresh(hostEntry));
    auto stale=s.view(2);
    CHECK(s.g.leave()==guestEntry && !s.g.leave());
    s.client.leave(guestEntry);
    CHECK(s.host.left(hostEntry,2));
    s.local.s.count=1;
    CHECK(s.host.refresh(hostEntry));
    CHECK(s.host.sent({hostEntry,2,1,2,true,true,true}));
    s.peer.s.entry.generation++;
    CHECK(s.client.entered({s.peer.s.entry,2,1,2,true,true,true}));
    s.local.s.count=2;
    CHECK(s.host.refresh(hostEntry));
    CHECK(s.g.open(Prep::Origin::Garage,true));
    CHECK(!s.g.enter(1,stale) && s.g.enter(1,s.view(2)));
    stale.serial=1000;
    CHECK(!s.g.refresh(stale) && !s.g.ui().state().loadout && !s.g.ui().checked());
    CHECK(!s.h.sortie(s.host,70,s.missions,s.own));
}

void joinedSortie(Pair& s,CoopGuest& guest,CoopMission& mission,CoopMission::Attempt a){
    auto& host=s.room();
    auto hs=streams::Sortie::from(host,1),gs=streams::Sortie::from(guest,2);
    CHECK(hs && gs && gs->lobby()==a.lobby && hs->lobby()==a.lobby && hs->roster()==gs->roster());
    streams::Arms tx(*gs),rx(*hs);
    CHECK(tx.change({*gs,streams::Kind::Arms,1,1},true));
    CHECK(rx.change({*hs,streams::Kind::Arms,2,1},true));
    armtrace::Frame pose{};
    pose.enabled=pose.driven=1;
    streams::Arms::Packet arm{};
    CHECK(tx.publish(pose,[&](Id to,const auto& p){arm=p;return to==1;})==1);
    CHECK(rx.receive(2,arm,1));

    using Event=CoopSession::Event;
    using Action=CoopSession::Action;
    const Event down[]{{Action::Down,2,0}};
    CHECK(mission.resolve(host,a,1,down).accepted);
    auto sendStatus=[&](){
        auto p=coopwire::recovery(host);
        CHECK(p && coopwire::receiveRecovery(guest,1,*p) && host.status()==guest.status());
    };
    sendStatus();
    auto voice=VoiceSquad::from(guest,2,100,100);
    CHECK(voice && voice->room==gs->voice() && voice->down);

    auto stale=coopwire::missionRestart(a,2,1,1);
    ++a.number;
    CHECK(mission.begin(host,a));
    CHECK(tx.refresh(streams::Sortie::from(guest,2)) && rx.refresh(streams::Sortie::from(host,1)));
    const CoopMission::Restart proof{a,1,2,2,1,1};
    auto press=coopwire::missionRestart(a,2,1,1);
    CHECK(!rx.receive(2,press,2) && !coopwire::receiveMissionRestart(host,mission,2,proof,arm));
    CHECK(!coopwire::receiveMissionRestart(host,mission,2,proof,stale));
    CHECK(coopwire::receiveMissionRestart(host,mission,2,proof,press));
    CHECK(!coopwire::receiveMissionRestart(host,mission,2,proof,press));
    CHECK(mission.standby(host,a,2,1,1)); // host REBOOT READY
    // The restart consumes no kit. The host uses one of its own in the same
    // tick, so its menu kit count still changes through verified state only.
    const Event spend[]{{Action::RepairUsed,1,0,2}};
    CHECK(mission.resolve(host,a,2,spend).count==1 && host.status()->kits[0]==1);
    auto hv=s.view(1),bad=hv;
    ++bad.kits;
    CHECK(!s.h.refresh(hv) && !s.h.refresh(hv,nullptr,&s.client) && !s.h.refresh(bad,nullptr,&s.host));
    CHECK(s.h.refresh(hv,nullptr,&s.host));
    sendStatus();
    voice=VoiceSquad::from(guest,2,200,200);
    CHECK(voice && voice->room==gs->voice() && !voice->down);

    const Event repair[]{{Action::RepairUsed,2,1,2}};
    CHECK(mission.resolve(host,a,3,repair).accepted && host.status()->kits[1]==1);
    auto gv=s.view(2);
    CHECK(!s.g.refresh(gv,&guest));
    sendStatus();
    CHECK(s.g.refresh(gv,&guest));
    struct Supply final:CoopMission::SupplySource {
        std::optional<CoopMission::Resupply> event;
        std::optional<CoopMission::Resupply> read() noexcept override {return event;}
    } source;
    auto after=*host.status();
    after.tick=4;
    after.kits[0]=after.kits[1]=2;
    source.event=CoopMission::Resupply{a,*host.roster(),*host.status(),after};
    CHECK(mission.resupply(host,a,source) && !mission.resupply(host,a,source));
    auto pair=coopwire::resupply(host,mission);
    gv=s.view(2);
    CHECK(pair && !s.g.refresh(gv,&guest) && !coopwire::receiveRecovery(guest,1,pair->status));
    CHECK(coopwire::receiveResupply(guest,a,1,pair->notice,1,pair->status));
    CHECK(!coopwire::receiveResupply(guest,a,1,pair->notice,1,pair->status));
    CHECK(s.g.refresh(gv,&guest) && s.h.refresh(s.view(1),nullptr,&s.host));
    auto end=coopwire::garage(host);
    CHECK(end && host.returnToGarage(a.session) && coopwire::receiveGarage(guest,1,*end));
    CHECK(!mission.sync(host) && !rx.refresh(streams::Sortie::from(host,1)));
    CHECK(!tx.refresh(streams::Sortie::from(guest,2)) && !VoiceSquad::from(guest,2,300,300));
    CHECK(s.h.refresh(s.view(1)) && s.g.refresh(s.view(2)));
    CHECK(s.h.status()==S::Mission && !s.g.ui().checked() && !s.g.refresh(gv,&guest));
}

void handoff(bool fail){
    Pair s;
    s.hostSetup();s.equipment();
    CHECK(!s.h.sortie(s.host,70,s.missions,s.own));
    s.vote();
    s.missions.rows[2].available=false;
    CHECK(!s.h.sortie(s.host,70,s.missions,s.own));
    s.missions.rows[2].available=true;
    auto launch=s.h.sortie(s.host,70,s.missions,s.own);
    CHECK(launch && launch->attempt.mission==13 && launch->roster.count==2);
    CHECK(s.h.status()==S::Loading);
    CHECK(!s.h.sortie(s.host,71,s.missions,s.own));
    auto* guest=s.client.guest(guestEntry);
    CHECK(guest && !s.g.refresh(s.view(2),guest));
    CoopMission mission;
    auto altered=*launch;
    ++altered.attempt.mission;
    CHECK(!s.h.failed(hostEntry,s.host,altered) && !s.h.begin(hostEntry,s.host,altered,mission));
    if(fail){
        CHECK(!s.h.failed(guestEntry,s.host,*launch) && s.h.failed(hostEntry,s.host,*launch));
        CHECK(!s.h.failed(hostEntry,s.host,*launch));
        CHECK(s.g.refresh(s.view(2)) && !s.g.ui().checked());
        CHECK(!s.h.ui().state().mission && !s.h.ui().state().loadout);
        CHECK(!s.g.ui().state().loadout && s.h.status()==S::Mission);
        s.hostSetup();s.equipment();s.vote();
        CHECK(!s.h.sortie(s.host,70,s.missions,s.own));
        CHECK(s.h.sortie(s.host,71,s.missions,s.own) && !s.h.failed(hostEntry,s.host,*launch));
        return;
    }
    CHECK(s.h.begin(hostEntry,s.host,*launch,mission));
    CHECK(s.h.status()==S::Deployed);
    CHECK(!s.h.begin(hostEntry,s.host,*launch,mission) && !s.h.failed(hostEntry,s.host,*launch));
    auto packet=coopwire::launch(s.room());
    CHECK(packet && mission.current(s.room(),launch->attempt));
    CHECK(coopwire::receiveLaunch(*guest,1,70,s.g.ui().state().plan,*packet));
    CoopGuest foreign(2,78,1);
    const CoopLobby::Member all[]{{1,true,true},{2,true,true}};
    CHECK(foreign.sync(78,2,1,true,all) && foreign.accept(1,78,70,launch->attempt.sortie,launch->roster));
    auto view=s.view(2);
    CHECK(!s.g.refresh(view,&foreign));
    CHECK(s.g.refresh(view,guest) && s.g.status()==S::Deployed);
    CHECK(!s.g.vote(s.other) && !s.g.show(s.other) && !s.h.show(s.missions));
    CHECK(!coopwire::receiveLaunch(*guest,1,70,launch->attempt.sortie,*packet));
    joinedSortie(s,*guest,mission,launch->attempt);
}

void fullSquad(unsigned count){
    Pair s;
    s.hostSetup();s.equipment();s.vote();
    for(unsigned i=3;i<=count;++i){
        CHECK(s.host.sent({hostEntry,i,1,i,true,true,true}));
        s.local.s.members[i-1]={i,true,true};
        s.local.s.count=i;
        CHECK(s.host.refresh(hostEntry));
        CHECK(s.room().equipGuest(i,{77,i,s.room().session().revision(),1},40+i,2));
    }
    CHECK(s.g.refresh(s.view(2)) && !s.g.ui().checked());
    auto v=s.g.vote(s.other);
    CHECK(v && coopwire::receiveReady(s.room(),2,coopwire::ready(v->request,true)));
    CHECK(s.g.reply(v->request,true,s.view(2)));
    for(unsigned i=3;i<=count;++i){
        CHECK(s.h.refresh(s.view(1)));
        CHECK(!s.h.sortie(s.host,99,s.missions,s.own));
        CHECK(s.room().ready(i,{77,i,s.room().session().revision(),2},true));
    }
    CHECK(s.h.refresh(s.view(1)));
    auto launch=s.h.sortie(s.host,99,s.missions,s.own);
    CoopMission mission;
    CHECK(launch && launch->roster.count==count && s.h.begin(hostEntry,s.host,*launch,mission));
}

void snapshot(const char* path){
    Pair s;
    std::ofstream out(path);
    out.exceptions(std::ios::failbit|std::ios::badbit);
    auto show=[&](const Prep& p,const char* stage){
        auto& m=p.ui();
        for(bool ja:{true,false}){
            out<<stage<<'\t'<<(ja?"ja":"en")<<'\t'<<m.state().viewer<<'\t'<<m.state().plan<<'\t'
               <<m.state().mission<<'\t'<<m.state().loadout<<'\t'<<m.checked()<<'\t'<<m.enabled(A::Sortie)
               <<'\t'<<Prep::caption(p.status(),ja)<<'\t'<<p.cursor();
            for(const auto& i:p.rows()) out<<'\t'<<i.id<<':'<<i.available<<':'<<i.label;
            out<<'\n';
        }
    };
    CHECK(select(s.h,s.missions,2) && s.h.status()==S::Selecting);show(s.h,"missions");
    s.h.lostFocus();s.hostSetup();
    CHECK(select(s.g,s.other,0));show(s.g,"garage");
    s.g.lostFocus();s.equipment();show(s.g,"unready");
    s.vote();show(s.g,"ready");show(s.h,"sortie");
    auto l=s.h.sortie(s.host,100,s.missions,s.own);
    CHECK(l && s.h.failed(hostEntry,s.host,*l));show(s.h,"recovered");
}
}

int main(int argc,char** argv){
    try{
        picker();selectionChanges();revoked();staleMember();handoff(false);handoff(true);
        fullSquad(3);fullSquad(4);
        if(argc>1)snapshot(argv[1]);
        std::cout<<"PASS selector, revision, ack, withdrawal, rejoin, mission, failed load, retry, media, checkpoint, kits and garage\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
