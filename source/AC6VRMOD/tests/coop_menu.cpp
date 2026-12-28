#include "coop_menu.hpp"
#include "coop_invite.hpp"
#include "coop_messages.hpp"
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using namespace ac6;
using Menu=CoopMenu;
using A=Menu::Action;
using P=Menu::Page;
using Id=Menu::Id;
using Lobby=CoopLobby;
#define CHECK(expr) do{if(!(expr)) throw std::runtime_error(std::to_string(__LINE__)+" " #expr);}while(false)

constexpr Lobby::Member members[]{{101,true,false},{102,true,true},{103,true,true},{104,true,true}};
constexpr Id room=77,owner=101;

// Optional tab-separated fixture. The renderer consumes the same ordered rows,
// availability and check state as the menu, with no second readiness policy.
void capture(std::ostream* out,const char* name,const Menu& m,A focus,bool invitation=false){
    if(!out) return;
    const auto& s=m.state();
    for(bool ja:{true,false}){
        *out<<"frame\t"<<name<<'\t'<<(ja?"ja":"en")<<'\t'<<s.viewer<<'\t'<<s.mission
            <<'\t'<<s.loadout<<'\t'<<s.deployed<<'\n';
        for(auto a:m.rows()){
            *out<<"row\t"<<coopMenuLabel(a,ja)<<'\t'<<m.enabled(a,invitation)<<'\t'
                <<(focus==a)<<'\t'<<(a==A::Ready?(m.checked()?1:0):-1)<<'\n';
        }
        for(unsigned i=0;i<s.count;++i){
            auto seat=s.seats[i];
            *out<<"seat\t"<<seat.pilot<<'\t'<<seat.equipped<<'\t'<<seat.ready<<'\n';
        }
    }
}

struct Squad {
    Lobby lobby{owner,room};
    Menu host{owner};
    Menu guests[3]{Menu(102),Menu(103),Menu(104)};
    unsigned count;
    Menu::State state(Id id) const {return Menu::project(lobby,id,count);}
    void sync(){
        CHECK(lobby.sync(room,owner,owner,true,{members,count}));
    }
    void refresh(){
        CHECK(host.update(state(owner)));
        for(unsigned i=1;i<count;++i){
            auto& g=guests[i-1];
            auto view=state(owner+i);
            if(auto roster=lobby.roster()){
                CoopGuest client(owner+i,room,owner);
                CHECK(client.sync(room,owner+i,owner,true,{members,count}));
                CHECK(!g.update(view) && !g.update(view,&client));
                auto packet=coopwire::launch(lobby);
                CHECK(packet && coopwire::receiveLaunch(client,owner,roster->sessionId,roster->sortie,*packet));
                CHECK(g.update(view,&client));
            }else CHECK(g.update(view));
        }
    }
    explicit Squad(unsigned n,std::ostream* out=nullptr):count(1){
        sync();
        CHECK(!host.enter(A::Create,room,owner,state(owner)));
        capture(out,"01-main",host,A::Coop);
        CHECK(host.open(A::Coop) && host.enabled(A::Create) && !host.enabled(A::Accept));
        CHECK(host.enabled(A::Accept,true) && host.back() && host.open(A::Coop));
        capture(out,"02-entry",host,A::Create);
        CHECK(!host.enter(A::Accept,room,owner,state(owner)));
        CHECK(host.enter(A::Create,room,owner,state(owner)));
        CHECK(host.enabled(A::Invite) && !host.launch(lobby,1000));
        for(unsigned i=1;i<n;++i) CHECK(lobby.invited(owner+i,true,true));
        count=n;
        sync();
        CHECK(host.update(state(owner)));
        CHECK(host.enabled(A::Invite)==(n<4));
        for(unsigned i=1;i<n;++i){
            auto& g=guests[i-1];
            CHECK(g.open(A::Coop) && !g.enter(A::Create,room,owner,state(owner+i)));
            CHECK(!g.enter(A::Accept,room,owner,state(owner)));
            CHECK(g.enter(A::Accept,room,owner,state(owner+i)));
            CHECK(g.rows().size()==3 && g.rows()[0]==A::Garage && g.rows()[1]==A::Ready &&
                  g.rows()[2]==A::Leave);
            CHECK(!g.open(A::Mission) && !g.enabled(A::Invite) && !g.toggleReady());
            CHECK(!g.selectMission(lobby,2) && g.open(A::Garage));
            CHECK(!g.equipHost(lobby,999,1) && !g.equipGuest(0,1) && !g.equipGuest(33,65536));
            CHECK(g.back());
        }
        CHECK(!host.toggleReady() && !host.selectMission(lobby,1));
        CHECK(host.rows().size()==5 && host.rows()[3]==A::Sortie);
        CHECK(host.open(A::Mission) && !host.selectMission(lobby,0));
        CHECK(host.selectMission(lobby,1) && host.open(A::Garage));
        CHECK(!host.equipGuest(333,2) && host.equipHost(lobby,501,3));
        refresh();
        for(unsigned i=1;i<n;++i){
            auto& g=guests[i-1];
            CHECK(!g.toggleReady() && g.open(A::Garage));
            auto gear=g.equipGuest(501+i,2);
            CHECK(gear && gear->request.pilot==owner+i && !g.state().loadout);
            CHECK(!lobby.equipGuest(owner,gear->request,gear->loadout,gear->kits));
            CHECK(lobby.equipGuest(owner+i,gear->request,gear->loadout,gear->kits));
            refresh();
            CHECK(g.state().loadout==501+i && host.state().loadout==501);
        }
    }
    void toggle(unsigned i){
        auto& g=guests[i];
        auto v=g.toggleReady();
        CHECK(v && v->ready!=g.checked());
        auto packet=coopwire::ready(v->request,v->ready);
        CHECK(!coopwire::receiveReady(lobby,owner,packet));
        CHECK(coopwire::receiveReady(lobby,owner+1+i,packet));
        CHECK(!coopwire::receiveReady(lobby,owner+1+i,packet));
        refresh();
        CHECK(g.checked()==v->ready);
    }
    void allReady(){
        for(unsigned i=0;i<count-1;++i){
            CHECK(!host.enabled(A::Sortie) && !host.launch(lobby,1000));
            toggle(i);
        }
        CHECK(host.enabled(A::Sortie) && !lobby.roster());
    }
};

void sortie(unsigned count,std::ostream* out){
    Squad squad(count,out);
    auto& h=squad.host;
    auto& g=squad.guests[0];
    auto& l=squad.lobby;
    capture(out,"03-mission",h,A::Mission);
    capture(out,"04-guest",g,A::Ready);
    squad.allReady();
    capture(out,"05-ready",g,A::Ready);
    squad.toggle(0);
    CHECK(!h.launch(l,1000));
    squad.toggle(0);
    CHECK(!g.launch(l,1000) && !g.selectMission(l,2));
    auto stale=g.toggleReady();
    auto before=g.state();
    CHECK(h.open(A::Mission) && h.selectMission(l,1) && h.enabled(A::Sortie));
    CHECK(h.open(A::Mission) && h.selectMission(l,2) && !h.enabled(A::Sortie));
    CHECK(stale && !l.ready(102,stale->request,stale->ready));
    squad.refresh();
    CHECK(!g.update(before) && !g.checked() && g.state().mission==2);
    capture(out,"06-change",g,A::Ready);
    squad.allReady();
    CHECK(h.open(A::Garage) && h.equipHost(l,501,2)); // kit-only change
    squad.refresh();
    squad.allReady();
    CHECK(g.open(A::Garage));
    auto gear=g.equipGuest(601,2);
    CHECK(gear && l.equipGuest(102,gear->request,gear->loadout,gear->kits));
    CHECK(!h.launch(l,1000)); // host still displaying old plan
    squad.refresh();
    CHECK(h.state().loadout==501 && g.state().loadout==601);
    for(unsigned i=1;i<count-1;++i) CHECK(squad.guests[i].state().loadout==502+i);
    squad.allReady();
    capture(out,"07-sortie",h,A::Sortie);
    CHECK(!h.launch(l,0));
    auto roster=h.launch(l,1000);
    CHECK(roster && roster->count==count && roster->sortie==h.state().plan);
    squad.refresh();
    CHECK(g.page()==P::Deployed && !g.toggleReady() && !g.open(A::Garage));
    CHECK(h.page()==P::Deployed && !h.open(A::Mission) && !h.launch(l,1001));
    CHECK(h.rows().empty() && g.rows().empty());
    capture(out,"08-launch",h,A::Sortie);
    CHECK(l.returnToGarage(roster->sessionId));
    squad.refresh();
    CHECK(!g.checked() && !g.state().loadout && !h.state().mission && h.page()==P::Lobby);
}

void departures(){
    Squad s(3);
    s.allReady();
    auto& h=s.host;
    auto& l=s.lobby;
    auto& g=s.guests[1];
    auto stale=g.toggleReady();
    CHECK(h.open(A::Mission) && g.leave()==room && !g.leave() && !g.toggleReady());
    s.count=2;
    s.sync();
    CHECK(!h.selectMission(l,9));
    s.refresh();
    CHECK(h.page()==P::Lobby && !h.enabled(A::Sortie) && !s.guests[0].checked());
    CHECK(stale && !l.ready(103,stale->request,true));
    s.allReady();
    // Present but not admitted. No extra checkbox and no false launch affordance.
    s.count=3;
    s.sync();
    CHECK(!h.launch(l,1000));
    CHECK(h.update(s.state(owner)));
    CHECK(!h.enabled(A::Sortie) && !h.enabled(A::Invite));
    s.count=2;
    s.sync();
    s.refresh();
    CHECK(h.enabled(A::Sortie));
    auto foreign=s.state(102);
    foreign.room++;
    CHECK(!s.guests[0].update(foreign) && s.guests[0].checked());
    s.count=1;
    s.sync();
    CHECK(!s.guests[0].update(s.state(102)) && s.guests[0].page()==P::Main);
    CHECK(h.update(s.state(owner)) && !h.launch(l,1000));
    CHECK(h.leave()==room && !h.selectMission(l,2) && !h.state().loadout);
    l.close();
    Squad closing(2);
    closing.lobby.close();
    CHECK(!closing.guests[0].update(closing.state(102)));
    CHECK(closing.guests[0].page()==P::Main);
}

void reorderedEdits(){
    Squad s(2);
    auto& g=s.guests[0];
    auto& h=s.host;
    auto& l=s.lobby;
    auto ready=g.toggleReady();
    CHECK(ready && g.open(A::Garage));
    auto unchanged=g.equipGuest(502,2);
    CHECK(unchanged && unchanged->request.sequence>ready->request.sequence);
    CHECK(l.equipGuest(102,unchanged->request,502,2));
    CHECK(!l.ready(102,ready->request,true)); // older than the same-plan equipment request
    s.allReady();
    auto cancel=g.toggleReady();
    CHECK(cancel && l.ready(102,cancel->request,false));
    CHECK(h.enabled(A::Sortie) && !h.launch(l,55)); // host UI has not refreshed yet
    s.refresh();
    CHECK(!h.enabled(A::Sortie) && !g.checked());
    CHECK(g.open(A::Garage) && h.open(A::Mission));
    auto delayed=g.equipGuest(610,1);
    CHECK(delayed && h.selectMission(l,2));
    CHECK(!l.equipGuest(102,delayed->request,610,1));
    s.refresh();
    CHECK(g.state().loadout==502 && h.state().loadout==501);
    s.allReady();
    CHECK(h.launch(l,55));
    s.refresh();
    s.count=1;
    s.sync();
    CHECK(!l.roster() && h.update(s.state(owner)) && h.page()==P::Lobby);
    CHECK(!g.update(s.state(102)) && g.page()==P::Main);
}

// Two independently timed Steam snapshots. Only the source and delivery
// schedule are simulated. Gate, lobby, menu and wire functions are real.
using Gate=CoopInvite;
using Entry=Gate::Entry;
constexpr Id visitor=102,third=103;
constexpr Entry created{room,7};
struct LocalSource final:Gate::Source {
    Gate::Snapshot data;
    LocalSource(Id local,Entry entry)
        :data{entry,local,owner,true,true,
              {{{owner,true,true},{visitor,true,true},{third,false,true}}},local==owner?1u:2u}{}
    Gate::Snapshot read() noexcept override {return data;}
};

struct InviteMock {
    LocalSource server{owner,created},client{visitor,{room,1}};
    Gate a{server},b{client};
    Menu h{owner},g{visitor};
    Entry current() const {return client.data.entry;}
    Lobby& lobby(){
        auto* p=a.host(created);
        CHECK(p);
        return *p;
    }
    Menu::State view(Id who){
        auto s=Menu::project(lobby(),who,a.memberCount(created));
        if(who==visitor) s.complete &= b.guest(current()) && b.memberCount(current())==s.count;
        return s;
    }
    void refresh(){
        CHECK(a.refresh(created) && b.refresh(current()));
        CHECK(h.update(view(owner)) && g.update(view(visitor),b.guest(current())));
    }
    InviteMock(){
        CHECK(h.open(A::Coop) && a.created(created,owner));
        CHECK(h.enter(A::Create,room,owner,view(owner)));
    }
    void join(Id generation){
        client.data.entry={room,generation};
        CHECK(g.open(A::Coop) && h.enabled(A::Invite));
        CHECK(a.sent({created,generation,owner,visitor,true,true,true}));
        CHECK(b.entered({current(),generation,owner,visitor,true,true,true}));
        // Guest sees entry first. Host has yet to confirm that same pilot.
        server.data.count=2;
        server.data.members[1].authenticated=false;
        CHECK(a.refresh(created) && h.update(view(owner)));
        CHECK(!g.enter(A::Accept,room,owner,view(visitor)));
        CHECK(!g.toggleReady() && !h.enabled(A::Sortie));
        server.data.members[1].authenticated=true;
        CHECK(a.refresh(created) && h.update(view(owner)));
        CHECK(g.enter(A::Accept,room,owner,view(visitor)) && !g.checked());
        CHECK(h.open(A::Mission) && h.selectMission(lobby(),3));
        CHECK(h.open(A::Garage) && h.equipHost(lobby(),501,2));
        refresh();
        CHECK(!g.toggleReady() && g.open(A::Garage));
        auto gear=g.equipGuest(502,3);
        CHECK(gear && lobby().equipGuest(visitor,gear->request,gear->loadout,gear->kits));
        refresh();
    }
    coopwire::Packet vote(){
        auto v=g.toggleReady();
        CHECK(v && v->ready && !g.checked());
        return coopwire::ready(v->request,v->ready);
    }
    // Do not borrow a client across refresh or derive expected IDs from a packet.
    bool deliver(Entry captured,const coopwire::Packet& packet){
        auto* guest=b.guest(captured);
        auto confirmed=lobby().roster();
        if(!guest || !confirmed || g.page()!=P::Lobby || g.state().plan!=confirmed->sortie)
            return false;
        return coopwire::receiveLaunch(*guest,owner,confirmed->sessionId,confirmed->sortie,packet)
            && g.update(view(visitor),guest);
    }
};

void approvalOrder(){
    for(unsigned timing=0;timing<3;++timing){
        InviteMock m;
        m.join(1);
        CHECK(m.a.sent({created,2,owner,third,true,true,true}));
        auto ready=m.vote();
        auto deliver=[&]{return coopwire::receiveReady(m.lobby(),visitor,ready);};
        if(timing==0) CHECK(deliver());
        m.client.data.count=3; // guest sees an authenticating third pilot first
        m.refresh();
        CHECK(!m.b.guest(m.current()) && !m.g.toggleReady());
        m.server.data.count=3;
        m.refresh();
        if(timing==1) CHECK(deliver());
        m.refresh();
        CHECK(m.g.checked()==(timing<2));
        CHECK(!m.h.enabled(A::Sortie) && !m.h.launch(m.lobby(),99));
        m.server.data.members[2].authenticated=true;
        m.refresh(); // new pilot admitted, previous plan is no longer current
        CHECK(!deliver() && !m.g.checked() && !m.g.toggleReady());
        m.client.data.members[2].authenticated=true;
        m.refresh();
        CHECK(m.b.guest(m.current()) && m.g.enabled(A::Ready));
        CHECK(coopwire::receiveReady(m.lobby(),visitor,m.vote()));
        m.refresh();
        CHECK(m.g.checked() && !m.h.launch(m.lobby(),99)); // still missing third vote
    }
}

void reentry(){
    InviteMock m;
    Entry previous{};
    Menu::State oldView{};
    coopwire::Packet oldReady{},oldLaunch{};
    for(Id n=1;n<=32;++n){
        m.join(n);
        if(previous.room){
            CHECK(!m.b.guest(previous) && !m.b.refresh(previous));
            CHECK(!coopwire::receiveReady(m.lobby(),visitor,oldReady));
            CHECK(!m.deliver(previous,oldLaunch) && !m.deliver(m.current(),oldLaunch));
            CHECK(!m.g.update(oldView,m.b.guest(m.current())) && m.g.page()==P::Lobby);
            CHECK(!m.h.launch(m.lobby(),100+n));
        }
        auto ready=m.vote();
        CHECK(coopwire::receiveReady(m.lobby(),visitor,ready));
        m.refresh();
        if(previous.room) CHECK(!m.h.launch(m.lobby(),oldView.session));
        CHECK(m.h.launch(m.lobby(),100+n));
        auto current=m.view(visitor);
        auto packet=coopwire::launch(m.lobby());
        CHECK(packet && !m.g.update(current,m.b.guest(m.current())));
        if(previous.room){
            CHECK(!m.deliver(previous,*packet) && !m.deliver(m.current(),oldLaunch));
            CHECK(!m.b.guest(m.current())->roster() && m.g.page()==P::Lobby);
        }
        CHECK(m.deliver(m.current(),*packet) && m.g.page()==P::Deployed);
        CHECK(!m.deliver(m.current(),*packet));
        auto mismatch=current;
        ++mismatch.session;
        CHECK(!m.g.update(mismatch,m.b.guest(m.current())));
        previous=m.current();
        oldReady=ready;
        oldLaunch=*packet;
        oldView=current;
        m.b.leave(previous);
        m.g.disconnect();
        CHECK(m.a.left(created,visitor)); // same ID already back in source, still uninvited
        CHECK(!m.lobby().roster() && !m.lobby().session().pilot(visitor));
        m.server.data.count=1;
        CHECK(m.a.refresh(created) && m.h.update(m.view(owner)));
        CHECK(m.h.page()==P::Lobby && !m.h.enabled(A::Sortie));
    }
}
}

int main(int argc,char** argv){
    try{
        std::ofstream out;
        if(argc>1){out.exceptions(std::ios::failbit|std::ios::badbit);out.open(argv[1]);}
        for(unsigned n=2;n<=4;++n) sortie(n,n==3 && argc>1?&out:nullptr);
        departures();
        reorderedEdits();
        approvalOrder();
        reentry();
        if(out.is_open()) out.close();
        std::cout<<"PASS coop menu: 2/3/4 pilots, private gear, Ready, launch, stale input, departures\n";
        std::cout<<"PASS CoopInvite + menu: 3 Ready timings, 32 entries, stale Launch and duplicate callbacks\n";
        return 0;
    }catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
}
