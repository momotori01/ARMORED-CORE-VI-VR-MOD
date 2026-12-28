// The host's line breaks, or its game ends (the user's word of 2026-12-27): the squad is disbanded, everybody who is left
// goes back to the garage, and the same people gather again at once. Whole rooms (coop_lobby_mock.hpp stands for Steam and
// the way between the PCs) and the watch over the host of every PC, wired as in addon.cpp.
#include "coop_home.hpp"
#include "coop_lobby_mock.hpp"
#include <cstdio>
#include <cstdlib>
#include <memory>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"disband line %d (%s): %s\n",__LINE__,about.c_str(),#x);std::exit(1);}}while(0)
namespace {
using namespace ac6::lobby;
namespace ch=ac6::coophome;
namespace pg=ac6::progress;
using Where=Link::Where;
std::string about;
constexpr int32_t kMission=7970;
constexpr uint64_t kSteam=9000;                                  // until Steam has taken a dead PC out of the room
enum class In{garage,loading,mission,down};
struct PC {
    Net::Port port;Room room;ch::Watch watch;pg::State state{};
    uint64_t loads=0,homeAt=0;unsigned homes=0;bool dead=false,down=false,led=false;std::wstring said;
    PC(Net& n,Id id):port(n,id,L"P"),room(id,port){port.lobby=&room;n.ports.push_back(&port);}
};
struct Party {
    Net net;std::vector<std::unique_ptr<PC>> pc;
    explicit Party(unsigned n){for(unsigned i=0;i<n;++i) pc.push_back(std::make_unique<PC>(net,10+i));}
    ~Party(){for(auto& p:pc) p->port.lobby=nullptr;}
    PC& operator[](size_t i){return *pc[i];}
    void frame(PC& p){
        const auto ms=net.ms;auto& s=p.state;
        const auto at=p.port.where();
        if(at==Where::Garage){s={};s.loaded=true;s.running=true;s.mission=pg::garage;}
        else if(at==Where::Away && ms>=p.loads){s.loaded=s.running=true;s.mission=kMission;s.outcome=pg::Outcome::open;}
        else {s={};}                                             // a black screen
        p.room.tick(ms,at==Where::Garage);
        const Id lead=p.room.in()?p.room.table_().seats.front().id:0;
        p.led=(lead && lead==p.port.me) || (p.led && p.room.crew()>0);   // as coop_story.hpp keeps it: from the sortie on
        const bool guest=p.room.crew()>0 && (p.room.cut() || !p.led);
        p.watch.step(s,guest,{lead!=0,p.room.hostQuiet(),lead && p.port.linked(0,lead),p.room.hostOut(),false,true,p.down},ms);
        if(const auto t=ch::text(p.watch.view(),true);!t.empty()) p.said=t;
        if(p.watch.due() && s.running){
            p.watch.went(true,ms);++p.homes;p.homeAt=ms;
            if(p.watch.parts()) p.room.part();
            p.loads=ms+4000;net.later(4000,[&p]{p.port.at=Where::Garage;p.down=false;});   // the way home is a black screen, too
            s={};
        }
    }
    void run(uint64_t ms){for(const auto end=net.ms+ms;net.ms<end;){net.tick(net.ms+16);for(auto& p:pc) if(!p->dead) frame(*p);}}
    void gather(size_t host){
        CHECK(pc[host]->room.open());run(400);CHECK(pc[host]->room.in());
        for(size_t i=0;i<pc.size();++i) if(i!=host){
            const auto all=pc[i]->port.offers(true);
            const auto it=std::find_if(all.begin(),all.end(),[&](const Offer& o){return o.host==pc[host]->port.me;});
            CHECK(it!=all.end() && pc[i]->room.join(*it));run(700);
        }
        for(auto& p:pc) CHECK(p->room.in() && p->room.seats().size()==pc.size());
    }
    void out(size_t host,uint64_t loads=3000){
        CHECK(pc[host]->room.mission(kMission));run(400);
        for(auto& p:pc) CHECK(p->room.ready());
        for(auto& p:pc) p->loads=net.ms+3500+loads;
        run(3900);
        for(auto& p:pc) CHECK(p->port.at==Where::Away && p->room.crew()==pc.size() && p->room.flight().size()==pc.size()-1);
    }
    // The line of `i` to everybody.
    void line(size_t i,bool on){for(size_t k=0;k<pc.size();++k) if(k!=i) net.cut(pc[i]->port.me,pc[k]->port.me,!on);}
};
void ends(unsigned n,In in,bool closed){
    about=std::to_string(n)+" pilots, in "+std::to_string(int(in))+(closed?", its game ends":", its line breaks");
    Party t(n);t.gather(0);
    const Id old=t[0].room.roomId();
    if(in!=In::garage){t.out(0,in==In::loading?20000:3000);t.run(in==In::loading?1000:15000);}
    if(in==In::down) for(auto& p:t.pc) p->down=true;             // all are down, the host is about to choose
    t[0].dead=closed;t.line(0,false);
    const auto from=t.net.ms;
    t[0].port.on=closed;
    t.net.later(kSteam,[&]{t.net.part(old,t[0].port.me);});
    // Nobody goes for a moment's silence.
    t.run(4000);
    for(size_t i=1;i<n;++i) CHECK(t[i].room.in() && !t[i].homes);
    t.run(40000);
    for(size_t i=1;i<n;++i){
        CHECK(t[i].port.at==Where::Garage && t[i].homes==(in==In::garage?0u:1u) && t[i].room.is()==Role::None && t[i].room.note()==Note::HostLost);
        CHECK(!t[i].room.crew() && t[i].room.flight().empty() && t[i].room.members().empty() && !t[i].room.roomId() && !t[i].watch.holds());
        if(in!=In::garage) CHECK(t[i].said==L"ホストの回線が切れたため解散。ガレージに戻ります。" && t[i].homeAt-from<=(in==In::loading?30000u:16500u));
    }
    if(!closed){                                                 // and the host itself, by its own line
        CHECK(t[0].room.is()==Role::None && t[0].room.note()==Note::CutOff && t[0].port.at==Where::Garage && !t[0].room.crew() && !t[0].watch.holds());
        CHECK(t[0].homes==(in==In::garage?0u:1u));
        if(in!=In::garage) CHECK(t[0].said==L"ホストの回線が切れたため解散。ガレージに戻ります。" && t[0].homeAt-from<=(in==In::loading?30000u:16500u));
    }
    CHECK(t.net.rooms.empty());                                  // the old room is gone, nobody took it over
    // At once again: first without the host, by the next one, and once more with it, by the old one.
    for(const size_t host:{size_t(1),size_t(0)}){
        if(host==0 || n==2){t[0].dead=false;t[0].port.at=Where::Garage;t[0].port.on=true;t.line(0,true);t.run(1500);CHECK(t[0].room.is()==Role::None);}
        else {
            CHECK(t[1].room.open());t.run(400);CHECK(t[1].room.in() && t[1].room.roomId()!=old);
            for(size_t i=2;i<n;++i){const auto all=t[i].port.offers(true);CHECK(!all.empty() && t[i].room.join(all[0]));t.run(700);CHECK(t[i].room.in() && t[i].room.seats().size()==i);}
            CHECK(t[1].room.leave());t.run(700);
            for(size_t i=2;i<n;++i) CHECK(t[i].room.is()==Role::None && t[i].room.note()==Note::HostLeft);   // pressed: another word
            continue;
        }
        t.gather(host);
        for(auto& p:t.pc) CHECK(p->room.roomId()!=old && !p->room.isReady() && !p->room.crew());
        t.out(host);t.run(20000);
        for(auto& p:t.pc) CHECK(p->port.at==Where::Away && p->room.crew()==n && !p->watch.holds() && p->watch.view().phase==ch::Watch::Phase::none);   // nothing of the old room
        for(auto& p:t.pc) p->port.at=Where::Garage;
        t.run(1500);
        for(size_t i=0;i<n;++i) if(i!=host) CHECK(t[i].room.leave());
        t.run(300);CHECK(t[host].room.leave());t.run(300);
    }
}
void own(){                                                      // whose line is it? Steam still has the room, and says at most that it is offline
    const auto party=[](unsigned n,const char* what){about=std::to_string(n)+" pilots, "+what;auto t=std::make_unique<Party>(n);t->gather(0);t->out(0);t->run(12000);return t;};
    const auto home=[](Party& t,uint64_t from,uint64_t most){CHECK(t[0].homes==1 && t[0].homeAt-from<=most && t[0].homeAt-from>=15000 && t[0].room.is()==Role::None && t[0].room.note()==Note::CutOff && t[0].port.at==Where::Garage);};
    const auto stays=[](Party& t){CHECK(!t[0].homes && t[0].room.is()==Role::Host && !t[0].room.cut() && t[0].port.at==Where::Away && t[0].watch.view().phase==ch::Watch::Phase::none);};
    for(unsigned n=3;n<=4;++n){auto t=party(n,"all silent at once");const auto from=t->net.ms;t->line(0,false);t->run(40000);home(*t,from,21500);}
    {auto t=party(2,"Steam is offline");const auto from=t->net.ms;t->line(0,false);t->net.later(7000,[&]{(*t)[0].port.on=false;});t->net.later(11000,[&]{(*t)[0].port.on=true;});t->run(40000);home(*t,from,21500);}
    {auto t=party(2,"Steam is away for a moment, the friend is heard");(*t)[0].port.on=false;t->run(60000);stays(*t);}
    // One friend whose PC or line is gone: the host plays on, with the others or alone.
    for(unsigned n=2;n<=4;++n) for(const bool closed:{false,true}){auto t=party(n,"the line of one guest");(*t)[1].dead=closed;t->line(1,false);t->run(60000);stays(*t);}
    {auto t=party(3,"two go one after the other");(*t)[1].dead=true;t->line(1,false);t->run(10000);(*t)[2].dead=true;t->line(2,false);t->run(60000);stays(*t);}
    {auto t=party(3,"one has gone, then the own line");auto& a=*t;a[2].dead=true;a.line(2,false);a.run(9000);a.net.part(a[0].room.roomId(),a[2].port.me);a.run(30000);stays(a);
     a.net.later(8000,[&]{a[0].port.on=false;});const auto from=a.net.ms;a.line(0,false);a.run(40000);home(a,from,21500);}
    {auto t=party(4,"all leave by hand");for(size_t i=1;i<4;++i) CHECK((*t)[i].room.leave());t->run(60000);stays(*t);}
    // All load, or hang, for half a minute on a line that stands.
    {auto t=party(4,"all are busy");for(size_t i=1;i<4;++i) (*t)[i].dead=true;t->run(30000);stays(*t);for(size_t i=1;i<4;++i) (*t)[i].dead=false;t->run(9000);stays(*t);CHECK((*t)[0].room.members().size()==3);}
}
void moment(){                                                   // a line that comes back in time
    for(const In in:{In::garage,In::mission}){
        about="a moment";Party t(3);t.gather(0);
        if(in==In::mission){t.out(0);t.run(12000);}
        t.line(0,false);t.run(9000);t.line(0,true);t.run(4000);
        for(auto& p:t.pc) CHECK(p->room.in() && !p->homes && p->room.members().size()==2);
    }
}
void together(){                                                 // all down, and the host has chosen the garage: after it at once
    about="after the host";
    for(const bool fell:{false,true}){
        Party t(3);t.gather(0);t.out(0);t.run(12000);
        for(auto& p:t.pc) p->down=fell;
        const auto from=t.net.ms;t[0].port.at=Where::Garage;t.run(12000);
        for(size_t i=1;i<3;++i) CHECK(t[i].homes==1 && t[i].room.in() && t[i].room.roomId()==t[0].room.roomId() && (t[i].homeAt-from<2200)==fell);
    }
}
}
int main(){
    for(unsigned n=2;n<=4;++n) for(const In in:{In::garage,In::loading,In::mission,In::down}) for(const bool closed:{false,true}) ends(n,in,closed);
    own();moment();together();
    std::puts("disband: 2 to 4 pilots, garage, loading, mission, all down, line and game, gathering again, the own line, a moment, after the host ok");
}
