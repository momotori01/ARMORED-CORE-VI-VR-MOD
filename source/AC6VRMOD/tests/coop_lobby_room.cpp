// Two to four whole lobbies in one process (coop_lobby_mock.hpp stands for Steam and the way between the PCs).
#include "coop_lobby_mock.hpp"
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"lobby line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
namespace {
using namespace ac6::lobby;
using Where=Link::Where;
struct PC {
    Net::Port port;Room room;bool menu=true,list=false;
    PC(Net& n,Id id,std::wstring name):port(n,id,std::move(name)),room(id,port){port.lobby=&room;n.ports.push_back(&port);}
    bool in() const {return room.in();}
    size_t seen() const {return room.seats().size();}
};
struct Party {
    Net net;std::vector<std::unique_ptr<PC>> pc;
    explicit Party(unsigned n,unsigned delay=40,unsigned lost=0){net.delay=delay;net.lost=lost;for(unsigned i=0;i<n;++i) pc.push_back(std::make_unique<PC>(net,10+i,std::wstring(L"P")+wchar_t(L'A'+i)));}
    ~Party(){for(auto& p:pc) p->port.lobby=nullptr;}
    PC& operator[](size_t i){return *pc[i];}
    void step(){net.tick(net.ms+16);for(auto& p:pc) p->room.tick(net.ms,p->menu && p->port.at==Where::Garage,p->list);}
    void run(uint64_t ms){for(const auto end=net.ms+ms;net.ms<end;) step();}
    void join(size_t i,size_t host=0){
        const auto all=pc[i]->port.offers(true);
        const auto it=std::find_if(all.begin(),all.end(),[&](const Offer& o){return o.host==pc[host]->port.me;});
        CHECK(it!=all.end() && pc[i]->room.join(*it));
    }
    void gather(){CHECK(pc[0]->room.open());run(400);CHECK(pc[0]->in());for(size_t i=1;i<pc.size();++i){join(i);run(900);}for(auto& p:pc) CHECK(p->in() && p->seen()==pc.size());}
    void ready(size_t i){CHECK(pc[i]->room.ready());}
    void back(size_t i){pc[i]->port.at=Where::Garage;}
    unsigned lamps(size_t at){unsigned n=0;for(const auto& s:pc[at]->room.seats()) n+=s.ready;return n;}
};
constexpr int32_t kFirst=7970,kSecond=7920;

void whole(unsigned n,unsigned delay,unsigned lost){
    Party t(n,delay,lost);const uint64_t slow=lost?2500:600;
    t.gather();
    // The names come in the order they came in, the host first, the same on every PC.
    for(auto& p:t.pc){const auto s=p->room.seats();for(size_t i=0;i<n;++i) CHECK(s[i].id==t[i].port.me && s[i].linked);}
    CHECK(t.net.rooms.begin()->second.pilots==n);
    for(auto& p:t.pc) CHECK(!p->room.canReady());                // nothing is chosen
    CHECK(!t[1].room.mission(kFirst) && t[0].room.mission(kFirst));t.run(slow);
    for(auto& p:t.pc) CHECK(p->room.table_().mission==kFirst && p->room.canReady());
    CHECK(t.net.rooms.begin()->second.mission==kFirst);
    for(size_t i=1;i<n;++i){t.ready(i);t.run(slow);for(size_t a=0;a<n;++a) CHECK(t.lamps(a)==i);}
    CHECK(t[0].room.table_().phase==Phase::Gather);              // the host is one of them
    t.ready(0);t.run(1000);
    for(auto& p:t.pc) if(!lost) CHECK(p->room.table_().phase==Phase::Count && p->room.table_().left>10 && p->room.table_().left<=25);
    for(auto& p:t.pc) CHECK(p->port.went.empty());
    t.run(3500+slow);
    for(auto& p:t.pc){
        CHECK(p->port.went==std::vector<int32_t>{kFirst} && p->port.at==Where::Away && p->room.crew()==n && p->room.flight().size()==n-1);
        for(size_t i=0;i<n;++i) CHECK(t[i].room.order()==i);   // each of them has another place to start at (coop_start_aside.hpp)
        CHECK(p->room.voice().place==ac6::LobbyVoice::Place::Mission && p->room.voice().mission==kFirst && p->room.voice().count==n-1);
    }
    CHECK(t.net.rooms.begin()->second.out);
    // One is back early, waits, and cannot press anything. Then the host, then the rest.
    t.back(1);t.run(1500);CHECK(!t[1].room.crew() && !t[1].room.order() && t[1].room.flight().empty() && !t[1].room.canReady() && t[1].room.table_().phase==Phase::Out && t[0].room.crew()==n);
    t.back(0);t.run(1500);
    for(size_t a=0;a<n;++a) CHECK(t.lamps(a)==0 && t[a].room.table_().phase==Phase::Gather && t[a].room.table_().mission==kFirst);
    CHECK(!t.net.rooms.begin()->second.out);
    if(n>2){CHECK(t[2].room.crew()==n);t.ready(0);t.ready(1);t.run(5000);CHECK(t[0].port.went.size()==1);t.back(2);}
    for(size_t i=3;i<n;++i) t.back(i);
    t.run(1500);
    for(size_t i=0;i<n;++i) if(!t[i].room.isReady()) t.ready(i);
    t.run(3700+2*slow);for(auto& p:t.pc) CHECK(p->port.went.size()==2 && p->room.crew()==n);
}
void taking(){                                                   // READY goes off, and with it the count
    Party t(3);t.gather();CHECK(t[0].room.mission(kFirst));t.run(300);
    const auto all=[&]{for(size_t i=0;i<3;++i) if(!t[i].room.isReady()) t.ready(i);t.run(1500);CHECK(t[0].room.table_().phase==Phase::Count);};
    const auto stopped=[&](unsigned lamps){t.run(5000);CHECK(t[0].room.table_().phase==Phase::Gather && t[0].port.went.empty());for(size_t a=0;a<3;++a) CHECK(t.lamps(a)==lamps);};
    all();t.ready(1);stopped(2);                                 // pressed again
    all();t[2].port.ac.print=99;stopped(2);                      // another AC
    all();t[2].menu=false;stopped(2);t[2].menu=true;t.run(300);CHECK(!t[2].room.isReady());  // into the assembly
    all();t[1].port.at=Where::Away;t.run(400);CHECK(t[0].room.seats()[1].place==Place::Test);stopped(2);t.back(1);t.run(300);  // AC TEST
    all();t[0].menu=false;stopped(2);t[0].menu=true;t.run(300);  // the host itself
    all();t[0].list=true;stopped(2);CHECK(t[0].room.place()==Place::Menu);t[0].list=false;t.run(300);  // looks for another mission
    all();CHECK(t[0].room.mission(kFirst));t.run(100);CHECK(t[0].room.table_().phase==Phase::Count);  // the same mission is no change
    CHECK(t[0].room.mission(kSecond));stopped(0);
    // One is cut off from the host. It sees no count that stands still, and after a while no lamp but its own.
    all();t.net.cut(10,12);t.run(1300);CHECK(t[2].room.table_().phase==Phase::Gather && !t[2].room.hostSilent());
    t.run(4700);CHECK(t[0].room.table_().phase==Phase::Gather && t[0].port.went.empty() && t.lamps(0)==2 && t.lamps(1)==2 && t.lamps(2)==1 && t[2].room.hostSilent());
    t.net.cut(10,12,false);t.run(600);CHECK(t[0].room.seats()[2].linked);t.run(300);
    // Back within the time: the count begins from the start. The one that was cut off is still READY.
    CHECK(t[2].room.isReady());t.run(1000);
    if(t[0].port.went.empty()) t.run(3000);CHECK(t[0].port.went.size()==1);
    // A menu that is gone for a moment is no reason.
    for(size_t i=0;i<3;++i) t.back(i);t.run(1500);all();t[1].menu=false;t.run(300);t[1].menu=true;t.run(200);CHECK(t[1].room.isReady());
    t[1].list=true;t.run(300);t[1].list=false;t.run(200);CHECK(t[1].room.isReady());
}
void coming(){                                                   // people come and go while it counts
    Party t(4);CHECK(t[0].room.open());t.run(400);
    CHECK(t[0].room.mission(kFirst));t.ready(0);t.run(6000);CHECK(t[0].port.went.empty() && t[0].room.isReady());  // alone: it waits
    t.join(1);t.run(900);t.ready(1);t.run(1500);CHECK(t[0].room.table_().phase==Phase::Count);
    t.join(2);t.run(400);CHECK(t[0].room.table_().phase==Phase::Gather && t.lamps(0)==2);t.run(4000);CHECK(t[0].port.went.empty() && t[2].seen()==3);
    t.ready(2);t.run(1500);CHECK(t[0].room.table_().phase==Phase::Count);
    CHECK(t[2].room.leave());t.run(200);CHECK(t[0].seen()==2);
    // The two who stay are both READY: it goes on without the one who left.
    t.run(4000);CHECK(t[0].port.went.size()==1 && t[1].port.went.size()==1 && t[2].port.went.empty() && t[0].room.crew()==2);
    // Closed while it is out, and the list says so.
    const auto o=t[3].port.offers(true);CHECK(o.size()==1 && o[0].out && !t[3].room.join(o[0]) && t[3].room.note()==Note::OutNow);
    auto quick=o[0];quick.out=false;CHECK(t[3].room.join(quick));t.run(600);CHECK(t[3].room.is()==Role::None && t[3].room.note()==Note::Gone);
    t.back(0);t.back(1);t.run(1000);t.join(3);t.run(900);CHECK(t[3].in() && t[0].seen()==3);
    // The host leaves: everybody reads why, nothing of the room is left.
    CHECK(t[0].room.leave());t.run(400);
    for(const size_t i:{size_t{1},size_t{3}}) CHECK(!t[i].in() && t[i].room.is()==Role::None && t[i].room.note()==Note::HostLeft && t[i].room.about()==10);
    CHECK(t.net.rooms.empty() && t[2].port.offers(true).empty());
}
void leavingOut(){                                               // out on the mission, and somebody goes
    Party t(3);t.gather();CHECK(t[0].room.mission(kFirst));t.run(300);for(size_t i=0;i<3;++i) t.ready(i);t.run(4500);
    for(auto& p:t.pc) CHECK(p->room.crew()==3);
    CHECK(t[2].room.leave());t.run(500);
    CHECK(t[0].room.crew()==3 && t[0].room.flight()==std::vector<Id>{11} && t[1].room.flight()==std::vector<Id>{10});
    CHECK(t[0].room.leave());t.run(500);CHECK(t[1].room.note()==Note::HostLeft && t[1].room.crew()==3 && t[1].room.flight().empty());
    for(size_t i=0;i<3;++i) t.back(i);t.run(300);for(auto& p:t.pc) CHECK(!p->room.crew());
}
void full(){
    Party t(6);CHECK(t[0].room.open());t.run(400);
    // Five want in at once. Four seats: one more in the Steam room reads that it is full.
    for(size_t i=1;i<6;++i) t.join(i);
    t.run(1500);unsigned in=0,told=0;for(size_t i=1;i<6;++i){in+=t[i].in();told+=t[i].room.note()==Note::Full && t[i].room.is()==Role::None;}
    CHECK(in==3 && told==2 && t[0].seen()==4 && t.net.rooms.begin()->second.members.size()==4);
    for(size_t i=1;i<6;++i) if(!t[i].in()){const auto o=t[i].port.offers(true);CHECK(o.size()==1 && o[0].pilots==4 && !t[i].room.join(o[0]) && t[i].room.note()==Note::Full);}
    for(auto& p:t.pc) if(p->in()) CHECK(!p->room.join(Offer{1}) && !p->room.open());
}
void versions(){
    Party t(3);t[1].port.version=2;CHECK(t[0].room.open());t.run(400);
    auto o=t[1].port.offers(true);CHECK(o.size()==1 && o[0].mark==Mark::Other && !t[1].room.join(o[0]) && t[1].room.note()==Note::OtherVersion);
    o[0].mark=Mark::Unknown;CHECK(t[1].room.join(o[0]));t.run(400);CHECK(t[1].room.is()==Role::None && t[1].room.note()==Note::OtherVersion && t.net.rooms.begin()->second.members.size()==1);
    // One that stays in the room all the same: no seat, not counted, and the host reads why.
    t.net.rooms.begin()->second.members.push_back(11);t.run(300);CHECK(t[0].room.note()==Note::GuestVersion && t[0].room.about()==11 && t[0].seen()==1);
    t.join(2);t.run(900);CHECK(t[0].seen()==2 && t[2].in());CHECK(t[0].room.mission(kFirst));t.run(300);t.ready(0);t.ready(2);t.run(4500);
    CHECK(t[0].room.crew()==2 && t[2].room.crew()==2 && t[0].room.note()==Note::None);
}
void strangers(){                                                // in the Steam room, and no friend of the host
    Party t(3);t[0].port.strangers={12};t[2].port.strangers={10};CHECK(t[0].room.open());t.run(400);
    CHECK(t[2].port.offers(true).empty());t.net.rooms.begin()->second.members.push_back(12);
    t.join(1);t.run(900);CHECK(t[0].seen()==2 && t[1].seen()==2);CHECK(t[0].room.mission(kFirst));t.run(300);t.ready(0);t.ready(1);t.run(4500);CHECK(t[1].room.crew()==2);
    // One who comes in by itself is not let in, and does not wait for ever.
    Party u(2);u[0].port.strangers={11};CHECK(u[0].room.open());u.run(400);
    CHECK(u[1].room.join(Offer{u.net.rooms.begin()->first,10,1}));u.run(1000);CHECK(!u[1].in());u.run(21000);CHECK(u[1].room.is()==Role::None && u[1].room.note()==Note::EnterFailed);
    // A guest does not go into the room of a host it does not know, whoever invited it.
    Party v(2);v[1].port.strangers={10};CHECK(v[0].room.open());v.run(400);CHECK(v[1].room.join(Offer{v.net.rooms.begin()->first,10,1}));v.run(400);CHECK(v[1].room.is()==Role::None && v[0].seen()==1);
}
void crossing(){                                                 // taken back in the last moment
    for(const bool early:{true,false}){
        Party t(2,60);t.gather();CHECK(t[0].room.mission(kFirst));t.run(300);t.ready(0);t.ready(1);
        while(t[0].room.table_().phase!=Phase::Count) t.step();
        while(t[0].port.went.empty() && !(early && t[0].room.table_().left<=1 && t[0].room.table_().left)) t.step();
        if(early){t.ready(1);t.run(100);                          // the word is there before the end of the count
            CHECK(t[0].room.table_().phase==Phase::Gather);t.run(4000);CHECK(t[0].port.went.empty() && t[1].port.went.empty());}
        else{CHECK(t[1].room.canReady());t.ready(1);t.run(3000);  // the host's game is on its way: both go
            CHECK(t[0].port.went.size()==1 && t[1].port.went.size()==1 && t[1].room.crew()==2);}
    }
    // Into the assembly in that moment: nothing is torn away, it follows when the player is back at the menu.
    Party t(2,60);t.gather();CHECK(t[0].room.mission(kFirst));t.run(300);t.ready(0);t.ready(1);
    while(t[0].port.went.empty()) t.step();
    t[1].menu=false;t.run(8000);CHECK(t[0].room.crew()==2 && t[1].port.went.empty());t[1].menu=true;t.run(1000);CHECK(t[1].port.went.size()==1 && t[1].room.crew()==2);
    // Never back: the others are out, this one stays in the lobby.
    for(size_t i=0;i<2;++i) t.back(i);t.run(1000);t.ready(0);t.ready(1);while(t[0].port.went.size()<2) t.step();
    t[1].menu=false;t.run(62000);CHECK(t[1].in() && t[1].port.went.size()==1 && t[1].room.note()==Note::SortieFailed && !t[1].room.crew());
}
void late(){                                                     // the host's game has gone, and a guest hears of it late
    const auto count=[](Party& t){t.gather();CHECK(t[0].room.mission(kFirst));t.run(300);for(size_t i=0;i<t.pc.size();++i) t.ready(i);t.run(1000);CHECK(t[0].room.table_().phase==Phase::Count);};
    {   // Cut off while it counts. Still READY: it goes after the others when it can hear them again.
        Party t(2);count(t);t.net.fade(10,11);t.run(4000);CHECK(t[0].room.crew()==2 && t[1].port.went.empty() && t[1].room.isReady());
        t.net.fade(10,11,false);t.run(1000);CHECK(t[1].port.went.size()==1 && t[1].room.crew()==2);
    }
    for(const unsigned wait:{0u,1500u,3000u}){   // READY taken back where the host could not hear it, before and after it left
        Party t(2);count(t);t.net.fade(10,11);t.run(wait);t.ready(1);CHECK(!t[1].room.isReady());t.run(4500-wait);CHECK(t[0].room.crew()==2);
        t.net.fade(10,11,false);t.run(3000);CHECK(t[1].port.went.empty() && !t[1].room.crew() && t[1].in() && t[1].room.table_().phase==Phase::Out && t[1].room.place()==Place::Menu);
        t.back(0);t.run(1000);t.ready(0);t.ready(1);t.run(4500);CHECK(t[1].port.went.size()==1 && t[1].room.crew()==2);  // the next one, as ever
    }
    {   // Into the assembly while it was cut off: the same.
        Party t(2);count(t);t.net.fade(10,11);t[1].menu=false;t.run(4000);t.net.fade(10,11,false);t.run(500);t[1].menu=true;t.run(3000);CHECK(t[0].room.crew()==2 && t[1].port.went.empty());
    }
    {   // The minute is the host's, not one from when the news came.
        Party t(2);count(t);t.net.fade(10,11);t.run(63000);CHECK(t[0].room.crew()==2);t.net.fade(10,11,false);t.run(3000);CHECK(t[1].port.went.empty() && t[1].in() && t[1].room.isReady()==false);
    }
    for(const bool again:{false,true}){   // The host is back before this one could go: nobody goes alone.
        Party t(3);count(t);while(t[0].port.went.empty()) t.step();
        t[1].menu=false;t.run(3000);CHECK(t[1].port.went.empty() && t[1].room.place()==Place::Mission && t[2].room.crew()==3);
        t.back(0);t.back(2);t.run(600);CHECK(t[1].room.place()==Place::Garage && !t[1].room.canReady());
        if(again){CHECK(t[1].room.in() && t[0].room.mission(kSecond));t.run(300);}
        t[1].menu=true;t.run(3000);CHECK(t[1].port.went.empty() && t[1].room.note()==Note::None && t[1].room.canReady() && !t[1].room.crew());
        for(size_t i=0;i<3;++i) t.ready(i);t.run(4500);CHECK(t[1].port.went.size()==1 && t[1].port.went[0]==(again?kSecond:kFirst) && t[1].room.crew()==3);
    }
    {   // Back at the menu in the last moment, and the game takes its time.
        Party t(2);count(t);t[1].port.startMs=4000;while(t[0].port.went.empty()) t.step();
        t[1].menu=false;t.run(58500);t[1].menu=true;t.run(5000);CHECK(t[1].port.went.size()==1 && t[1].room.crew()==2 && t[1].room.note()==Note::None);
    }
    {   // One left before another heard that they are out: all say how many went.
        Party t(3);count(t);t.net.fade(10,12);t.run(2700);CHECK(t[0].room.crew()==3 && t[2].port.went.empty());
        CHECK(t[1].room.leave());t.run(300);t.net.fade(10,12,false);t.run(1500);
        CHECK(t[2].room.crew()==3 && t[0].room.crew()==3 && t[2].room.flight()==std::vector<Id>{10} && t[0].room.flight()==std::vector<Id>{12});
    }
}
void radio(){                                                    // what the voice is told while they are out
    Party t(2);t.gather();CHECK(t[0].room.mission(kFirst));t.run(300);
    t.net.cut(10,11);t.run(100);CHECK(!t[0].room.voice().count);t.net.cut(10,11,false);t.run(600);CHECK(t[0].room.voice().count==1);   // in the garage: whoever can be heard
    t.ready(0);t.ready(1);t.run(4500);
    for(size_t i=0;i<2;++i) CHECK(t[i].room.voice().count==1 && t[i].room.voice().mission==kFirst);
    t.net.cut(10,11);t.run(3000);for(size_t i=0;i<2;++i) CHECK(t[i].room.voice().count==1 && t[i].room.voice().mission==kFirst);t.net.cut(10,11,false);
    // The host is back first and chooses the next one: for the other one it is still the same sortie.
    t.back(0);t.run(1000);CHECK(!t[0].room.voice().mission && t[0].room.mission(kSecond));t.run(500);
    const auto v=t[1].room.voice();CHECK(t[1].room.table_().mission==kSecond && v.mission==kFirst && v.place==ac6::LobbyVoice::Place::Mission && v.count==1 && v.others[0].place==ac6::LobbyVoice::Place::Garage);
    t.back(1);t.run(500);CHECK(!t[1].room.voice().mission && t[1].room.voice().place==ac6::LobbyVoice::Place::Garage);
}
void failing(){                                                  // a game that does not go
    for(const bool asks:{false,true}){
        Party t(2);t.gather();CHECK(t[0].room.mission(kFirst));t.run(300);
        if(asks){t[0].port.depart=[&](int32_t){t[0].port.asked=t.net.ms;t[0].port.at=Where::Asked;t[0].port.starts=false;t[0].port.went.push_back(1);return true;};}
        else t[0].port.depart=[&](int32_t){t[0].port.went.push_back(1);return false;};
        t.ready(0);t.ready(1);t.run(12000);
        CHECK(t[0].port.went.size()==1 && t[1].port.went.empty() && t[0].room.note()==Note::SortieFailed && t.lamps(0)==0 && t.lamps(1)==0);  // once, not every three seconds
        CHECK(t[0].room.table_().phase==Phase::Gather && t[0].room.canReady());
    }
    Party t(2);t.gather();t[1].port.starts=false;CHECK(t[0].room.mission(kFirst));t.run(300);t.ready(0);t.ready(1);t.run(70000);
    CHECK(t[0].room.crew()==2 && t[1].in() && !t[1].room.crew() && t[1].room.note()==Note::SortieFailed);
}
void silence(){                                                  // the way between two PCs is gone, nobody has left
    Party t(3);t.gather();CHECK(t[0].room.mission(kFirst));t.run(300);
    t.net.cut(10,12);t.run(6000);CHECK(t[0].room.seats()[2].silent && !t[0].room.seats()[2].ready && t[2].room.hostSilent() && t[2].in());
    t.ready(0);t.ready(1);t.run(5000);CHECK(t[0].port.went.empty());  // for a while the others wait
    t.run(20000);CHECK(t[0].room.crew()==2 && t[1].room.crew()==2 && t[2].port.went.empty());
    t.net.cut(10,12,false);t.run(600);CHECK(!t[2].room.hostSilent() && !t[2].room.crew() && t[2].room.table_().phase==Phase::Out && t[2].port.went.empty());
    // A host that Steam does not answer, a room that never comes, an answer that comes too late.
    Party u(2);u[0].port.steam=false;CHECK(!u[0].room.open() && u[0].room.note()==Note::OpenFailed);
    u[0].port.steam=true;u[0].port.answers=false;CHECK(u[0].room.open());u.run(21000);CHECK(u[0].room.is()==Role::None && u[0].room.note()==Note::OpenFailed);
    u[0].port.answers=true;CHECK(u[0].room.open());CHECK(u[0].room.leave());u.run(500);CHECK(u.net.rooms.empty() && u[0].room.is()==Role::None);
    CHECK(u[0].room.open());u.run(500);u.join(1);CHECK(u[1].room.leave());u.run(500);CHECK(u.net.rooms.begin()->second.members.size()==1 && !u[1].in());
}
void steamWindow(){                                              // "join" in Steam's own window, and an invitation
    Party t(3);CHECK(t[0].room.open());t.run(400);const Id room=t[0].room.roomId();
    CHECK(t[0].room.invite({11,L"PB"}) && t[0].room.note()==Note::Invited && t[0].room.about()==11);
    const auto o=t[1].port.offers(true);CHECK(o.size()==1 && o[0].invited && !t[2].port.offers(true)[0].invited);
    t[1].menu=false;t[1].port.clicked=room;t.run(600);CHECK(!t[1].in());  // not out of the assembly
    t[1].menu=true;t.run(1200);CHECK(t[1].in());                 // but when the player is back at the menu
    t[2].list=true;t[2].port.clicked=room;t.run(600);CHECK(!t[2].in());t[2].list=false;t.run(1200);CHECK(t[2].in());  // nor over a list of the game's missions
}
void sounds(){
    Party t(3);t.gather();auto& r=t[0].room;
    CHECK(r.voice().self==10 && r.voice().room==r.roomId() && r.voice().count==2 && r.voice().others[0].id==11 && r.voice().others[0].volume==1.f && r.voice().send==1.f);
    r.louder(11,-3);r.mute(12);r.louder(10,50);auto v=r.voice();
    CHECK(std::abs(v.others[0].volume-.7f)<1e-6f && v.others[1].muted && !v.others[0].muted && v.send==2.f && !v.sendMuted);
    r.mute(10);CHECK(r.voice().sendMuted);r.louder(11,-90);CHECK(r.voice().others[0].volume==0.f);
    CHECK(t[1].room.leave());t.run(300);CHECK(r.voice().count==1);t.join(1);t.run(900);
    v=r.voice();CHECK(v.count==2 && v.others[0].id==12 && v.others[1].id==11 && v.others[1].volume==0.f);   // the same person, the same volume
    t[2].port.at=Where::Away;t.run(400);CHECK(r.voice().others[0].place==ac6::LobbyVoice::Place::Test && t[2].room.voice().place==ac6::LobbyVoice::Place::Test && r.voice().place==ac6::LobbyVoice::Place::Garage);
    CHECK(r.leave() && r.voice()==ac6::LobbyVoice{});
}
void packets(){                                                  // whatever comes in, nothing breaks
    Party t(2);t.gather();auto& r=t[1].room;const auto good=t[0].room.table_();
    {const auto was=t.net.packets;t.run(10000);const auto n=t.net.packets-was;CHECK(n>=70 && n<=90);}  // four a second each way while nothing happens, and more only when something does
    auto b=good.bytes();const auto back=Table::read(b);CHECK(back && back->seats==good.seats && back->mission==good.mission && back->plan==good.plan && back->turn==good.turn);
    for(size_t n=0;n<b.size();++n) CHECK(!Table::read(Bytes(b).first(n)));
    {auto o=good;o.gone=43210;o.party=3;const auto p=Table::read(o.bytes());CHECK(p && p->gone==43210 && p->party==3);o.party=5;CHECK(!Table::read(o.bytes()));}
    unsigned dice=1;const auto roll=[&]{dice=dice*1103515245u+12345u;return dice>>16;};
    for(int i=0;i<20000;++i){auto x=b;for(int k=0;k<3;++k) x[roll()%x.size()]=uint8_t(roll());if(const auto y=Table::read(x)) CHECK(!y->seats.empty() && y->seats.size()<=4 && y->seats[0].id);}
    for(int i=0;i<2000;++i){std::vector<uint8_t> x(roll()%60);for(auto& v:x) v=uint8_t(roll());if(!x.empty()) x[0]=uint8_t(0x20+roll()%2);t[0].room.hear(11,x);r.hear(10,x);}
    // An older table does not win, nor one of another room or from somebody who is not the host.
    auto old=good;old.turn=1;old.mission=5;r.hear(10,old.bytes());auto other=good;other.turn=t.net.ms+5000;other.room=5;other.mission=5;r.hear(10,other.bytes());other.room=good.room;r.hear(12,other.bytes());
    CHECK(r.table_().mission==0);t.run(500);CHECK(r.in() && t[0].seen()==2);
    CHECK(!Word::read(Bytes(b)) && Word::read(Word{7,8,9,Place::Test}.bytes())->place==Place::Test);
}
}
int main(){
    for(unsigned n=2;n<=4;++n) for(const unsigned delay:{16u,120u}) whole(n,delay,0);
    for(unsigned n=2;n<=4;++n) whole(n,60,30);
    taking();coming();leavingOut();full();versions();strangers();crossing();late();radio();failing();silence();steamWindow();sounds();packets();
    std::puts("lobby room: gather, ready, count, sortie, return, leaving, full, versions, strangers, failures, sound, packets ok");
}
