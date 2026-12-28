// The Steam side of the lobby (coop_squad_steam.hpp), two to four PCs in one process. The function table is filled with a small
// stand-in for Steam: lobbies, call results that come later, notifications that are called through the raw table
// of the registered object as the library does it, what stands in a room for those outside, and packets on their way.
// The library itself is not loaded: no lobby is made, nobody is invited, nothing is sent.
#include "coop_squad_steam.hpp"
#include "coop_record.hpp"
#include <cstdio>
#include <cstdlib>
#include <thread>

#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"steam squad line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)

namespace {
using namespace ac6;
using namespace ac6::coopnative;
using namespace ac6::steamsquad;
using lobby::Note;using lobby::Role;using lobby::Phase;
constexpr Id kFirst=0x110000100000001ULL;
std::wstring nameOf(int32_t id){return id==7970?L"沿岸砲台の制圧":id==7920?L"第四区画１３５掃討":L"";}

struct World;
struct Client {                       // the Steam client of one PC: `self` of every function
    World* world{};Id me{};
    std::map<int,void*> listeners;    // number -> object
    std::string persona;
    Id playing=kGame;
    bool offline{};                     // Steam is not logged on
    bool crowded{},silent{},refuse{},noData{}; // full queue / no answers / no lobby / lobby data refused
    int invitesSent{},lobbiesLeft{},ownerLate{};
    std::vector<Id> strangers;          // the players of this game who are no friends of this one
    std::map<Id,int> seesData;          // rooms whose data was asked for, and when it is there
    std::map<Id,int> asks;
};
struct Lobby { Id owner{};std::vector<Id> members;std::map<std::string,std::string> data;bool open=true;size_t most=8; };
struct Packet { Id from,to;int due;std::vector<uint8_t> bytes; };
struct Call { Id pc;int number;int due;std::array<uint8_t,24> event{};int size{};bool failed{}; };
struct Mailing { Id to;int due;LobbyInvite event; };
struct Parcel { Message head;std::vector<uint8_t> bytes; };
struct World {
    int frame{};Id counter=100;
    std::map<Id,Client*> clients;
    std::map<Id,Lobby> lobbies;
    std::map<Id,Call> calls;
    std::vector<Mailing> mail;
    std::deque<Packet> packets;
    std::map<std::pair<Id,Id>,bool> open;    // (who, whom): has a session with
    std::map<std::pair<Id,Id>,int> broken;   // the same pair, 4 or 5
    bool connects=true;int delay=2;int parcels{},posted{},tossed{},nth=5;   // every nth one is lost on the way, 0: none
    void out(Id room,Id pilot){
        auto& l=lobbies[room];std::erase(l.members,pilot);
        if(l.owner==pilot && !l.members.empty()) l.owner=l.members[0];
    }
    void cut(Id a,Id b,int why=5){
        std::erase_if(packets,[&](const Packet& p){return (p.from==a && p.to==b) || (p.from==b && p.to==a);});
        for(const auto k:{std::pair(a,b),std::pair(b,a)}) if(open[k]){open[k]=false;broken[k]=why;}
    }
};
Client& C(void* self){return *static_cast<Client*>(self);}
template<class E> Id answerLater(Client& c,E e,bool failed=false,int due=3){
    auto& w=*c.world;Call call{c.me,E::number,c.silent?1<<30:w.frame+due,{},int(sizeof(E)),failed};
    std::memcpy(call.event.data(),&e,sizeof(e));w.calls[++w.counter]=call;return w.counter;
}
Id idOf(const Identity* i){Id v;std::memcpy(&v,i->storage.data()+8,8);return v;}
bool knows(const Client& c,Id id){return id!=c.me && std::find(c.strangers.begin(),c.strangers.end(),id)==c.strangers.end();}
Flat table(Client& c){
    Flat f;
    f.friends=f.rooms=f.messages=f.utils=&c;
    f.appId=[](void*)->uint32_t{return uint32_t(kGame);};
    f.completed=[](void* s,Id call,bool*){auto& w=*C(s).world;return w.calls.contains(call) && w.calls[call].pc==C(s).me && w.calls[call].due<=w.frame;};
    f.result=[](void* s,Id call,void* out,int size,int number,bool* failed){
        auto& w=*C(s).world;const auto& a=w.calls.at(call);
        CHECK(a.number==number && a.size==size && a.due<=w.frame);
        std::memcpy(out,a.event.data(),size_t(size));*failed=a.failed;w.calls.erase(call);return true;
    };
    f.friendCount=[](void* s,int flags){CHECK(flags==4);int n=0;for(auto& [id,c]:C(s).world->clients) n+=knows(C(s),id);return n;};
    f.friendAt=[](void* s,int i,int){for(auto& [id,c]:C(s).world->clients) if(knows(C(s),id) && !i--) return id;return Id{};};
    f.playing=[](void* s,Id id,GameInfo* g){
        auto& w=*C(s).world;auto* c=w.clients.at(id);g->game=c->playing;
        for(auto& [room,l]:w.lobbies) if(std::find(l.members.begin(),l.members.end(),id)!=l.members.end()) g->lobby=room;
        return c->playing!=0;
    };
    f.persona=[](void* s,Id id)->const char*{auto& all=C(s).world->clients;return all.contains(id)?all[id]->persona.c_str():"";};
    f.createLobby=[](void* s,int type,int most)->Id{
        CHECK(type==1 && most==8);
        auto& c=C(s);auto& w=*c.world;LobbyCreated e;
        if(c.refuse) e.m_eResult=2; else{e.m_eResult=1;e.m_ulSteamIDLobby=++w.counter;w.lobbies[w.counter]={c.me,{c.me},{},true,8};}
        return answerLater(c,e);
    };
    f.joinLobby=[](void* s,Id room)->Id{
        auto& c=C(s);auto& w=*c.world;LobbyEnter e;e.m_ulSteamIDLobby=room;
        if(!w.lobbies.contains(room) || w.lobbies[room].members.empty()) e.m_EChatRoomEnterResponse=2;
        else{
            auto& l=w.lobbies[room];
            e.m_EChatRoomEnterResponse=!l.open?3:l.members.size()>=l.most?4:1;
            if(e.m_EChatRoomEnterResponse==1 && std::find(l.members.begin(),l.members.end(),c.me)==l.members.end()) l.members.push_back(c.me);
        }
        return answerLater(c,e);
    };
    f.leaveLobby=[](void* s,Id room){CHECK(room);++C(s).lobbiesLeft;C(s).world->out(room,C(s).me);};
    f.inviteUser=[](void* s,Id room,Id guest){
        auto& c=C(s);CHECK(c.world->lobbies.contains(room));++c.invitesSent;
        c.world->mail.push_back({guest,c.world->frame+2,{c.me,room,kGame}});return true;
    };
    f.setData=[](void* s,Id room,const char* k,const char* v){auto& l=C(s).world->lobbies.at(room);if(l.owner!=C(s).me || C(s).noData) return false;l.data[k]=v;return true;};
    f.getData=[](void* s,Id room,const char* k)->const char*{
        auto& c=C(s);auto& w=*c.world;if(!w.lobbies.contains(room)) return "";
        auto& l=w.lobbies[room];const bool in=std::find(l.members.begin(),l.members.end(),c.me)!=l.members.end();
        if(!in && !(c.seesData.contains(room) && c.seesData[room]<=w.frame)) return "";
        return l.data.contains(k)?l.data[k].c_str():"";
    };
    f.askData=[](void* s,Id room){auto& c=C(s);++c.asks[room];if(!c.seesData.contains(room)) c.seesData[room]=c.world->frame+4;return true;};
    f.setJoinable=[](void* s,Id room,bool open){auto& l=C(s).world->lobbies.at(room);CHECK(l.owner==C(s).me);l.open=open;return true;};
    f.setId=[](Identity* i,Id v){std::memcpy(i->storage.data()+8,&v,8);};
    f.getId=[](const Identity* i){return idOf(i);};
    f.post=[](void* s,const Identity* to,const void* p,uint32_t n,int flags,int channel){
        auto& c=C(s);auto& w=*c.world;const Id peer=idOf(to);const std::pair mine{c.me,peer};
        CHECK(channel==kChannel && n && w.clients.contains(peer) && ((flags&8)?n==28:flags==5 && n<=1112));
        if(c.crowded) return 25;
        if(!(flags&8) && w.nth && ++w.tossed%w.nth==0) return 1;    // lost on the way
        if(w.broken[mine]){if(!(flags&32)) return 3;w.broken[mine]=0;}
        w.open[mine]=true;++w.posted;
        const auto* b=static_cast<const uint8_t*>(p);w.packets.push_back({c.me,peer,w.frame+w.delay,{b,b+n}});
        return 1;
    };
    f.poll=[](void* s,int channel,void** out,int most){
        auto& c=C(s);auto& w=*c.world;CHECK(channel==kChannel && most==1);
        if(!w.connects) return 0;
        for(auto it=w.packets.begin();it!=w.packets.end();++it)
            if(it->to==c.me && it->due<=w.frame && w.open[{c.me,it->from}]){ // nothing before this side has accepted
                auto* m=new Parcel;m->bytes=std::move(it->bytes);m->head.payload=m->bytes.data();m->head.length=int(m->bytes.size());
                std::memcpy(m->head.peer.storage.data()+8,&it->from,8);w.packets.erase(it);++w.parcels;*out=m;return 1;
            }
        return 0;
    };
    f.release=[](void* m){delete static_cast<Parcel*>(m);};
    f.closeChannel=[](void* s,const Identity* to,int channel){
        auto& c=C(s);auto& w=*c.world;const Id peer=idOf(to);CHECK(channel==kChannel);
        std::erase_if(w.packets,[&](const Packet& p){return (p.from==c.me && p.to==peer) || (p.from==peer && p.to==c.me);});
        w.open[{c.me,peer}]=false;w.broken[{c.me,peer}]=0;
        if(w.open[{peer,c.me}]){w.open[{peer,c.me}]=false;w.broken[{peer,c.me}]=4;}
        return true;
    };
    f.linkState=[](void* s,const Identity* to,void* a,void* b){
        CHECK(!a==!b);auto& w=*C(s).world;const Id peer=idOf(to);const std::pair mine{C(s).me,peer};
        const int is=w.broken[mine]?w.broken[mine]:w.open[mine]?(w.open[{peer,mine.first}] && w.connects?3:1):0;
        if(a && is){                                           // as the public headers have them; an address stands beside
            auto* info=static_cast<uint8_t*>(a);auto* quick=static_cast<uint8_t*>(b);
            const int end=is==4?1000:is==5?5003:0,ping=42;const float arrives[2]{.99f,.97f};
            std::memcpy(info+8,&peer,8);std::memcpy(info+176,&is,4);std::memcpy(info+180,&end,4);std::memset(info+148,0x7F,18);
            std::memcpy(quick,&is,4);std::memcpy(quick+4,&ping,4);std::memcpy(quick+8,arrives,8);
        }
        return is;
    };
    return f;
}
struct Reader final : CoopInviteSteam::Api {
    Client& c;explicit Reader(Client& x):c(x){}
    Id local() noexcept override {return c.offline?0:c.me;}
    int relationship(Id p) noexcept override {return c.world->clients.contains(p) && knows(c,p)?3:0;}
    Id owner(Id room) noexcept override {                      // nil to those outside, and for one look to one who has just come in
        const auto& l=c.world->lobbies[room];
        return std::find(l.members.begin(),l.members.end(),c.me)==l.members.end() || (c.ownerLate && c.ownerLate--)?0:l.owner;
    }
    int count(Id room) noexcept override {return int(c.world->lobbies[room].members.size());}
    Id member(Id room,int i) noexcept override {return c.world->lobbies[room].members[size_t(i)];}
};
const std::array<int32_t,12> kParts{1000001,1000001,-1,1000005,50000000,51000000,52000000,53000000,60000000,65000000,70000000,-1};
std::array<int32_t,12> head(int n){auto p=kParts;p[4]=50000000+n;return p;}
using Where=coopsortie::Where;
struct PC {
    Client client;
    Post box;                          // of this PC; the add-on has one for the process
    lobby::Gear ac=gearOf(kParts);
    bool garage=true,steps=true,wears=true;
    Where at=Where::Garage;uint64_t left{};World& world;std::vector<int32_t> went;
    std::unique_ptr<SteamSquad> squad;
    PC(World& w,Id id,std::string name):world(w){
        client.world=&w;client.me=id;client.persona=std::move(name);w.clients[id]=&client;
        client.listeners={{LobbyInvite::number,&box.invites},{JoinRequested::number,&box.requests}};
        squad=std::make_unique<SteamSquad>(table(client),std::make_unique<Reader>(client),box,[this]{return wears?std::optional(ac):std::nullopt;},nameOf);
        squad->travels([this](int32_t m){if(at!=Where::Garage) return false;at=Where::Asked;left=uint64_t(world.frame)+20;went.push_back(m);return true;},
                       [this]{if(at==Where::Asked && uint64_t(world.frame)>=left) at=Where::Away;return at;});
    }
    const View& now() const {return squad->desk().view();}
    lobby::Room& room() const {return squad->desk().lobby();}
    Text row(Row r) const {return rowText(r,now(),true);}
    bool press(Row r){return squad->desk().press(r);}
    bool mission(int32_t id){return squad->desk().mission(id);}
    size_t seen() const {return now().lines.size();}
    bool in() const {return now().in();}
};
// The way the library calls an object: result, notification, size (read from steam_api64.dll).
void ring(void* object,void* event,int size){
    auto** entry=*reinterpret_cast<void***>(object);
    CHECK(reinterpret_cast<int(*)(void*)>(entry[2])(object)==size);
    reinterpret_cast<void(*)(void*,void*)>(entry[1])(object,event);
}
struct Table {
    World world;uint64_t ms=1000;
    std::vector<std::unique_ptr<PC>> pcs;
    // `bare`: the first of them has no AC yet when the game begins.
    explicit Table(unsigned n,bool bare=false){for(unsigned i=0;i<n;++i) pcs.push_back(std::make_unique<PC>(world,kFirst+i,std::string("PILOT ")+char('A'+i)));if(bare) pcs[0]->wears=false;run();}
    PC& operator[](size_t i){return *pcs[i];}
    Lobby& chamber(){for(auto& [id,l]:world.lobbies) if(!l.members.empty()) return l;CHECK(false);return world.lobbies.begin()->second;}
    size_t chambers() const {size_t n=0;for(auto& [id,l]:world.lobbies) n+=!l.members.empty();return n;}
    void frame(){
        ms+=11;++world.frame;
        // Another thread than the lobby's, in the add-on: the window's.
        if(std::any_of(world.mail.begin(),world.mail.end(),[&](const Mailing& m){return m.due<=world.frame;})) std::thread([&]{
            std::erase_if(world.mail,[&](Mailing& m){
                if(m.due>world.frame) return false;
                ring(world.clients.at(m.to)->listeners.at(LobbyInvite::number),&m.event,24);return true;
            });
        }).join();
        for(auto& p:pcs) if(p->steps) p->squad->tick(ms,p->garage && p->at==Where::Garage);
    }
    void tell(){
        for(auto& p:pcs) std::fprintf(stderr,"pc %c role=%d members=%zu note=%d phase=%d place=%d\n",char('A'+(p->client.me-kFirst)),int(p->room().is()),p->seen(),int(p->room().note()),int(p->room().table_().phase),int(p->room().place()));
        std::fprintf(stderr,"frame %d delay %d posted %d received %d waiting %zu\n",world.frame,world.delay,world.posted,world.parcels,world.packets.size());
    }
    void run(int frames=60){while(frames--) frame();}
    void open(size_t i=0){CHECK((*this)[i].press(Row::First));run();CHECK((*this)[i].room().is()==Role::Host && (*this)[i].seen()==1);}
    // JOIN LOBBY, the one of that host, wherever it stands in the list.
    bool choose(size_t i,const std::wstring& host){
        auto& p=(*this)[i];if(p.now().page!=Page::Join) CHECK(p.press(Row::Second));   // it stays there when a lobby was full
        CHECK(p.now().page==Page::Join);run(120);
        for(size_t k=0;k<p.now().choices.size();++k) if(p.now().choices[k].name==host){
            while(p.now().sheet!=k/kChoices) CHECK(p.press(Row::Ready));
            return p.press(kRows[1+k%kChoices]);
        }
        (void)p.press(Row::Leave);return false;
    }
    void bring(size_t i,size_t host=0){
        CHECK(choose(i,std::wstring(L"PILOT ")+wchar_t(L'A'+int(host))));run();
        if(!(*this)[i].in()) tell();
        CHECK((*this)[i].in() && (*this)[i].room().is()==Role::Guest && (*this)[i].now().page==Page::Main);
    }
    void gather(){open();for(size_t i=1;i<pcs.size();++i) bring(i);run(20);for(auto& p:pcs) CHECK(p->seen()==pcs.size());}
    void allReady(){for(auto& p:pcs) if(p->in() && !p->now().ready) CHECK(p->press(Row::Ready));}
    void out(){allReady();run(400);}
    void back(){for(auto& p:pcs) p->at=Where::Garage;run(120);}
};
void whole(unsigned n,int delay){
    Table t(n);t.world.delay=delay;
    auto& host=t[0];
    t.gather();
    for(auto& p:t.pcs) CHECK(p->now().lines[0].name==L"PILOT A" && p->now().lines[p->now().self].name.back()==wchar_t(L'A'+int(p->client.me-kFirst)));
    auto& l=t.chamber();
    // The numbers for the log: each only on the PC that asked.
    for(auto& p:t.pcs){
        const auto& x=p->squad->trace();const bool opened=p->client.me==kFirst;
        CHECK(x.made==(opened?1:-1) && x.entered==(opened?-1:1) && x.hello==1 && x.refused==-1 && !x.joins && !x.invites);
        if(!opened) CHECK(x.playing==n-1 && x.rooms==1 && x.shown==1 && x.friends==n-1);
        CHECK(x.opens==(opened?1u:0u) && x.marked==(opened?1:-1) && x.enters==(opened?0u:1u) && !x.unasked && !x.version);
    }
    CHECK(t.world.lobbies.size()==1 && l.data[kKey]==kPrivate && l.data[kHost]==std::to_string(kFirst) && l.data[kPilots]==std::to_string(n) && l.data[kMission]=="0");
    CHECK(host.mission(7970));t.run(60);CHECK(l.data[kMission]=="7970");
    for(auto& p:t.pcs) CHECK(p->now().mission==L"沿岸砲台の制圧" && p->now().canReady);
    // Another AC takes the own READY off, and the colours and parts of everybody are known.
    CHECK(t[1].press(Row::Ready));t.run(60);CHECK(host.now().lines[1].ready);
    t[1].ac=gearOf(head(9));t.run(60);CHECK(!host.now().lines[1].ready && t[1].now().canReady);
    t.run(140);                                          // told every half second, and every fifth packet gets lost
    for(size_t a=0;a<n;++a) for(size_t b=0;b<n;++b) if(a!=b){const auto p=t[a].squad->parts(kFirst+b);CHECK(p && p->id[4]==(b==1?50000009:50000000));}
    // Leave, come back into the same lobby. The old packets do not matter.
    CHECK(t[n-1].press(Row::Leave));t.run();CHECK(host.seen()==n-1 && l.members.size()==n-1);
    t.bring(n-1);
    for(auto& p:t.pcs) CHECK(p->squad->others().empty() && p->squad->members().size()==n-1 && !p->squad->crew());
    t.out();
    for(auto& p:t.pcs){
        if(p->went!=std::vector<int32_t>{7970}) t.tell();
        CHECK(p->went==std::vector<int32_t>{7970} && p->at==Where::Away && p->squad->crew()==n && p->squad->others().size()==n-1);
    }
    CHECK(!l.open && l.data[kOut]=="1");
    t.back();CHECK(l.open && l.data[kOut]=="0");
    for(auto& p:t.pcs) CHECK(p->in() && p->seen()==n && !p->now().ready && p->squad->others().empty() && p->now().canReady);
    // The host closes it.
    CHECK(host.press(Row::Leave));t.run();
    for(size_t i=1;i<n;++i) CHECK(!t[i].in() && t[i].room().note()==Note::HostLeft && t[i].row(Row::First).help==L"ホストが退出したため、ロビーは解散しました");
    CHECK(!t.chambers() && t.world.packets.empty());
    t.open(1);t.bring(0,1);CHECK(t[1].seen()==2);
}
void entering(){
    {   // An invitation: first in the list, and the friend is asked only once per press.
        Table t(4);t.open();t.open(2);
        CHECK(t[2].press(Row::Second) && t[2].now().page==Page::Invite);
        size_t k=0;while(t[2].now().choices[k].name!=L"PILOT B") ++k;
        CHECK(t[2].press(kRows[1+k]) && t[2].now().page==Page::Main && t[2].client.invitesSent==1);t.run(30);
        CHECK(t[1].now().invitedBy==L"PILOT C" && t[3].now().invitedBy.empty());
        CHECK(t[1].press(Row::Second));t.run(120);const auto& c=t[1].now().choices;
        CHECK(c.size()==2 && c[0].name==L"PILOT C" && c[0].invited && c[1].name==L"PILOT A" && !c[1].invited);
        CHECK(t[1].press(Row::First));t.run();CHECK(t[1].in() && t[2].seen()==2 && t[1].now().invitedBy.empty());
        CHECK(t[3].press(Row::Second));t.run(120);CHECK(t[3].now().choices.size()==2);
        for(const auto& x:t[3].now().choices) CHECK(x.pilots==(x.name==L"PILOT C"?2u:1u));
    }
    {   // Steam does not know the owner yet in the moment it lets us in.
        Table t(2);t.open();t[1].client.ownerLate=1;t.bring(1);CHECK(!t[1].client.ownerLate && t[1].squad->trace().entered==1);
    }
    {   // "Join" in Steam's own window: into the friend's lobby, never into a room that is not one of ours.
        Table t(3);t.open();const Id room=t[0].room().roomId();
        JoinRequested e{SteamId(room),SteamId(kFirst)};ring(&t[1].box.requests,&e,16);t.run(90);CHECK(t[1].in() && t[1].squad->trace().joins==1);
        t.world.lobbies[777]={kFirst+2,{kFirst+2},{},true,8};
        JoinRequested other{SteamId(777),SteamId(kFirst+2)};ring(&t[1].box.requests,&other,16);CHECK(t[1].press(Row::Leave));t.run(1200);
        CHECK(!t[1].in() && t.world.lobbies[777].members.size()==1);
        // The same from the way Steam starts the game for an invitation, and nothing else of a command line.
        const auto line=L"\"S:\\games\\ac6.exe\" -x +connect_lobby "+std::to_wstring(room);
        CHECK(startedFor(line)==room && startedFor(line+L" -y")==room && startedFor(L"+connect_lobby 12")==12);
        CHECK(!startedFor(L"") && !startedFor(L"ac6.exe") && !startedFor(L"ac6.exe +connect_lobby") && !startedFor(L"ac6.exe +connect_lobby ") && !startedFor(L"+connect_lobbyist 5"));
        CHECK(!startedFor(L"ac6.exe +connect_lobby 12a") && !startedFor(L"ac6.exe +connect_lobby -12") && !startedFor(L"ac6.exe x+connect_lobby 12") && !startedFor(L"+connect_lobby 123456789012345678901"));
        JoinRequested first{SteamId(startedFor(line)),SteamId(0)};t[2].box.requests.onEvent(&first);t.run(90);CHECK(t[2].in());
        CHECK(t[2].press(Row::Leave));t.run(90);CHECK(!t[2].in());
        // Neither is it shown.
        CHECK(t[1].press(Row::Second));t.run(120);CHECK(t[1].now().choices.size()==1 && t[1].now().choices[0].name==L"PILOT A");
    }
    {   // A room of somebody who is no friend, with a friend in it: not shown. The same room is one line, whoever is in it.
        Table t(4);t[3].client.strangers={kFirst};t[0].client.strangers={kFirst+3};t.open();t.bring(1);t.bring(2);
        CHECK(t[3].press(Row::Second));t.run(150);CHECK(t[3].now().choices.empty());
        JoinRequested e{SteamId(t[0].room().roomId()),SteamId(kFirst+1)};ring(&t[3].box.requests,&e,16);t.run(200);CHECK(!t[3].in() && t.chamber().members.size()==3);
        // In the room all the same: no seat, no packet from the host, and it holds nobody up.
        t.chamber().members.push_back(kFirst+3);const auto way=[&]{return t.world.open[{kFirst,kFirst+3}];};const auto met=way();t.run(60);
        CHECK(!met && !way() && t[0].seen()==3 && t[0].mission(7970));t.run(60);t.out();
        for(size_t i=0;i<3;++i) CHECK(t[i].squad->crew()==3);
        // For one who is in, the room is listed once.
        t.back();CHECK(t[2].press(Row::Leave));t.run();CHECK(t[2].press(Row::Second));t.run(150);CHECK(t[2].now().choices.size()==1 && t[2].now().choices[0].pilots==2);
    }
    {   // Four seats, a fifth friend.
        Table t(6);t.open();for(size_t i=1;i<4;++i) t.bring(i);
        CHECK(!t.choose(4,L"PILOT A") && t[4].room().note()==Note::Full && !t[4].in());
        // Quicker than the number in the room's data: told by the host.
        t.chamber().data[kPilots]="3";CHECK(t.choose(4,L"PILOT A"));t.run(90);CHECK(!t[4].in() && t[4].room().note()==Note::Full && t[0].seen()==4 && t.chamber().members.size()==4);
        // Out: closed.
        CHECK(t[3].press(Row::Leave) && t[0].mission(7970));t.run(60);t.out();CHECK(t[2].squad->crew()==3);
        CHECK(!t.choose(5,L"PILOT A") && t[5].room().note()==Note::OutNow);
        t.back();t.bring(5);CHECK(t[0].seen()==4);
    }
    {   // Other versions of the mod: shown with the reason, not entered; and one that is in the room all the same.
        Table t(3);t.open();auto& mark=t.chamber().data[kKey];mark="private-2";
        CHECK(t[1].press(Row::Second));t.run(120);CHECK(t[1].now().choices.size()==1 && t[1].now().choices[0].mark==lobby::Mark::Other && t[1].row(Row::First).help.find(L"バージョン")!=std::wstring::npos);
        CHECK(!t[1].press(Row::First) && t[1].room().note()==Note::OtherVersion && !t[1].in());
        mark="something";t.run(10);CHECK(t[1].now().choices[0].gone && !t[1].press(Row::First));mark=kPrivate;CHECK(t[1].press(Row::Leave));
        t.chamber().members.push_back(kFirst+2);t[2].steps=false;t.run(10);
        const std::vector<uint8_t> old{'A','6',1,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};
        t.world.packets.push_back({kFirst+2,kFirst,0,old});t.run(10);
        CHECK(t[0].seen()==1 && t[0].room().note()==Note::GuestVersion && t[0].row(Row::First).caption==L"MEMBERS 1/4" && t[0].now().about==L"PILOT C");
        t.bring(1);CHECK(t[0].seen()==2 && t[0].mission(7970));t.run(60);CHECK(t[0].press(Row::Ready) && t[1].press(Row::Ready));t.run(400);CHECK(t[1].squad->crew()==2);
    }
    // The host on a sortie with one friend, who is not heard any more. Steam has no line here: it is the own one, and the
    // squad is disbanded. Steam has one: his PC may be gone, and the host flies on.
    for(const bool offline:{true,false}){
        Table t(2);t.open();t.bring(1);CHECK(t[0].mission(7970));t.run(60);t.out();CHECK(t[0].squad->crew()==2 && !t[0].squad->cut());
        t[1].steps=false;t[0].client.offline=offline;const auto from=t.ms;
        while(t.ms-from<14000) t.frame();
        CHECK(t[0].in() && !t[0].squad->cut());
        while(t.ms-from<50000) t.frame();
        CHECK(t[0].squad->cut()==offline && t[0].in()!=offline && t[0].squad->crew()==2);
        if(offline) CHECK(t[0].room().note()==Note::CutOff);
    }
    {   // The number in the mark is read whole: neither the last version, nor one that begins or goes on with the same digits, is ours.
        const unsigned own=kVersion;
        CHECK(std::string(kPrivate)=="private-"+std::to_string(own));
        for(const unsigned other:{own-1,own+1,own/10,own*10}) if(other){
            Table t(2);t.open();t.chamber().data[kKey]="private-"+std::to_string(other);
            CHECK(t[1].press(Row::Second));t.run(120);CHECK(t[1].now().choices.size()==1 && t[1].now().choices[0].mark==lobby::Mark::Other);
            CHECK(!t[1].press(Row::First) && t[1].room().note()==Note::OtherVersion && !t[1].in() && t[0].seen()==1);
        }
        // One of the last version who is in the room all the same: his packets count for nothing, and the host reads why.
        Table t(2);t.open();t.chamber().members.push_back(kFirst+1);t[1].steps=false;t.run(10);
        std::vector<uint8_t> last(28);last[0]='A';last[1]='6';last[2]=uint8_t(own-1);last[3]=1;
        t.world.packets.push_back({kFirst+1,kFirst,0,last});t.run(10);
        CHECK(t[0].seen()==1 && t[0].room().note()==Note::GuestVersion && t[0].row(Row::First).caption==L"MEMBERS 1/4");
    }
    {   // 12: at the title there is no AC yet. The radio goes out all the same, and the parts do not, until there are some.
        Table t(2,true);t.open();t.bring(1);t.run(200);
        t[0].squad->radio(true,0);t[1].squad->radio(true,0);t.run(200);
        CHECK(t[1].squad->deaf().empty() && t[0].squad->deaf().empty() && !t[1].squad->parts(kFirst) && t[0].squad->parts(kFirst+1));
        t[0].wears=true;t.run(200);CHECK(t[1].squad->parts(kFirst).has_value());
    }
    {   // The game without the mod in the room: a line without an answer, and after 20 seconds the others can go.
        Table t(3);t.open();t[2].steps=false;t.chamber().members.push_back(kFirst+2);t.bring(1);CHECK(t[0].mission(7970));t.run(60);
        CHECK(t[0].press(Row::Ready) && t[1].press(Row::Ready));t.run(500);CHECK(t[0].went.empty() && t[0].seen()==3 && t[0].now().lines[1].silent);
        t.run(1800);CHECK(t[0].squad->crew()==2 && t[1].squad->crew()==2 && t[0].squad->others()==std::vector<Id>{kFirst+1});
    }
}
void trouble(){
    {   // No lobby, an answer that never comes, an answer that comes too late.
        Table t(2);auto& a=t[0];
        a.client.refuse=true;CHECK(a.press(Row::First));t.run();CHECK(a.room().note()==Note::OpenFailed && a.room().is()==Role::None && a.squad->trace().made==2 && a.squad->trace().opens==1 && a.squad->trace().marked==-1);
        a.client.refuse=false;a.client.noData=true;CHECK(a.press(Row::First));t.run();
        CHECK(a.room().is()==Role::None && a.client.lobbiesLeft==1 && a.room().note()==Note::OpenFailed && a.squad->trace().made==1 && a.squad->trace().opens==2 && a.squad->trace().marked==0);
        a.client.noData=false;a.client.silent=true;CHECK(a.press(Row::First));t.run(2000);
        CHECK(a.room().note()==Note::OpenFailed && a.squad->trace().opens==3);a.client.silent=false;   // asked, and `made` is still that of the one before
        CHECK(a.press(Row::First));for(auto& [id,c]:t.world.calls) c.due=0;t.run();
        CHECK(a.room().is()==Role::Host && a.client.lobbiesLeft==2 && t.chambers()==1); // the late one was left, the new one is used
    }
    {   // Somebody who gave up on entering does not stay in the lobby when Steam lets it in after all.
        Table t(2);t.open();t[1].client.silent=true;CHECK(t.choose(1,L"PILOT A"));t.run(2000);
        CHECK(t[1].room().is()==Role::None && t[1].room().note()==Note::EnterFailed);
        t.chamber().members={kFirst,kFirst+1};for(auto& [id,c]:t.world.calls) c.due=0;
        t.run();CHECK(t.chamber().members.size()==1);
        t[1].client.silent=false;t.bring(1);CHECK(t[0].seen()==2);
    }
    {   // An invitation to another game, one from somebody unknown, a list that is full of them.
        Table t(3);t[0].client.strangers={kFirst+2};LobbyInvite e{kFirst+1,777,kGame+1},u{kFirst+2,777,kGame};t.world.lobbies[777]={kFirst+1,{kFirst+1},{{kKey,kPrivate},{kHost,std::to_string(kFirst+1)}},true,8};
        ring(&t[0].box.invites,&e,24);ring(&t[0].box.invites,&u,24);t.run(300);CHECK(t[0].now().invitedBy.empty());
        for(int i=0;i<100;++i) ring(&t[0].box.invites,&e,24);
        t.run(3);e={kFirst+1,777,kGame};ring(&t[0].box.invites,&e,24);t.run(300);CHECK(t[0].now().invitedBy==L"PILOT B");
        // It leads nowhere: nobody of the mod is behind it.
        CHECK(t.choose(0,L"PILOT B"));t.run(2100);CHECK(!t[0].in() && t[0].room().note()==Note::EnterFailed && t.world.lobbies[777].members.size()==1);t.open();
    }
    {   // Friends in another game or offline are not offered.
        Table t(4);t[1].client.playing=570;t[2].client.playing=0;t[3].client.persona="\xE3\x83\x86\xE3\x82\xB9\xE3\x83\x88";
        t.run(600);t.open();CHECK(t[0].press(Row::Second));CHECK(t[0].now().choices.size()==1);
        CHECK(t[0].row(Row::First).help.find(L"テスト")!=std::wstring::npos && t[0].row(Row::First).caption==L"FRIEND 1");
    }
    {   // No way between the two PCs, then there is one.
        Table t(2);t.world.connects=false;t.open();CHECK(t.choose(1,L"PILOT A"));t.run(2100);
        CHECK(!t[1].in() && t[1].room().note()==Note::EnterFailed && t[0].seen()==1 && t.world.posted<300);
        t.world.connects=true;t.run();t.bring(1);CHECK(t[0].seen()==2);
    }
    for(const int why:{4,5}){   // The connection breaks: it builds itself again, nobody is thrown out.
        Table t(3);t.gather();CHECK(t[0].mission(7970));t.run();CHECK(t[2].press(Row::Ready));t.run(30);
        t.world.cut(kFirst,kFirst+1,why);t.run(120);
        for(auto& p:t.pcs) CHECK(p->seen()==3 && p->now().lines[1].linked && p->now().lines[2].ready);
        t.out();for(auto& p:t.pcs) CHECK(p->squad->crew()==3);
    }
    {   // Movement: to the right pilot, only over a living connection, nothing of an old one, losses do not matter.
        Table t(3);t.gather();
        std::map<std::pair<Id,Id>,std::vector<uint8_t>> got;
        for(auto& p:t.pcs) p->squad->moved=[&got,me=p->client.me](Id from,control::Input b){got[{from,me}].push_back(b[0]);CHECK(b.size()==1100 || b.size()==1);};
        std::vector<uint8_t> big(1100,7),one{9};
        CHECK(!t[0].squad->toss(kFirst+1,std::vector<uint8_t>(1101)) && !t[0].squad->toss(kFirst+1,{}) && !t[0].squad->toss(kFirst+9,one) && !t[0].squad->toss(kFirst,one));
        for(int i=0;i<50;++i){big[0]=uint8_t(i<16?i:i+32);CHECK(t[0].squad->toss(kFirst+1,big) && t[2].squad->toss(kFirst+1,one));t.run(1);}  // 0x10 and 0x20 have their own meaning
        t.run(5);
        {   // What is told of the mission goes to its own place, and never to the movement.
            std::vector<uint8_t> told;const auto before=got[{kFirst,kFirst+1}].size();
            unsigned second=0;t[1].squad->shared={[&](Id from,control::Input b){CHECK(from==kFirst);told.push_back(b[0]);},[&](Id,control::Input){++second;}};
            for(int i=0;i<20;++i){const std::vector<uint8_t> x{uint8_t(0x50+i),1};CHECK(t[0].squad->toss(kFirst+1,x));t.run(1);}
            t.run(5);const auto after=got[{kFirst,kFirst+1}].size();CHECK(told.size()>=10 && told.size()<=20 && after==before && second==told.size());t[1].squad->shared.clear();
        }
        const auto& a=got[{kFirst,kFirst+1}];const auto& b=got[{kFirst+2,kFirst+1}];
        CHECK(a.size()+b.size()>=60 && a.size()+b.size()<=100 && a.size()>=20 && std::is_sorted(a.begin(),a.end()) && std::all_of(b.begin(),b.end(),[](uint8_t v){return v==9;}) && got.size()==2);
        t.world.delay=6;CHECK(t[0].squad->toss(kFirst+1,one) && t[0].squad->toss(kFirst+1,one));CHECK(t[1].press(Row::Leave));t.run(1);
        CHECK(!t[1].squad->toss(kFirst,one));const auto before=a.size();t.run(20);CHECK(a.size()==before && !t[0].squad->toss(kFirst+1,one));
        t.world.delay=2;t.bring(1);CHECK(t[0].squad->toss(kFirst+1,one) || t[0].squad->toss(kFirst+1,one));CHECK(t[0].seen()==3);
        for(auto& p:t.pcs) p->squad->moved=nullptr;
    }
    {   // What the ACs really send (coop_partner_stream.hpp) arrives as movement, whole, next to the outfits and the lobby.
        namespace mo=ac6::cooppartner::motion;
        Table t(2);for(size_t i=0;i<2;++i) t[i].ac=gearOf(head(int(i)));
        t.gather();unsigned arrived=0;uint32_t last=0;
        t[1].squad->moved=[&](Id from,control::Input b){const auto p=mo::decode(b);CHECK(from==kFirst && p && p->moments.size()==3 && p->moments[2].ms==p->first*33+66);++arrived;last=p->first;};
        for(uint32_t i=0;i<60;++i){
            mo::Packet p;p.first=i;p.moments.resize(3);for(uint32_t k=0;k<3;++k) p.moments[k].ms=(i+k)*33;
            CHECK(t[0].squad->toss(kFirst+1,mo::encode(p)));t.run(1);
        }
        t.run(5);CHECK(arrived>=35 && last>=50);const auto parts=t[1].squad->parts(kFirst);CHECK(parts && parts->id[4]==50000000);t[1].squad->moved=nullptr;
    }
    {   // Everybody knows the parts of everybody, also a guest those of another guest; a change arrives, who left is forgotten.
        Table t(4);for(size_t i=0;i<4;++i) t[i].ac=gearOf(head(int(i)));
        const auto of=[&](size_t who,size_t at){const auto p=t[at].squad->parts(kFirst+who);return p?p->id[4]-50000000:-1;};
        t.gather();t.run(200);
        for(size_t a=0;a<4;++a) for(size_t b=0;b<4;++b) CHECK(of(a,b)==(a==b?-1:int(a)));
        t[2].ac=gearOf(head(77));t.run(200);CHECK(of(2,0)==77 && of(2,1)==77 && of(2,3)==77);
        t[2].ac=gearOf(head(99-50000000));t.run(200);CHECK(of(2,0)==77 && of(2,1)==77); // numbers that no AC has are not taken
        // The colours, from who sends them; painted over later.
        const auto coat=[&](size_t who,size_t at){const auto p=t[at].squad->paint(kFirst+who);return p?int(p->raw[8]):-1;};
        std::array<int,4> tint{-1,11,-1,33};
        for(size_t i=1;i<4;++i) t[i].squad->paints([&tint,i]()->std::optional<ac6::cooppartner::Paint>{if(tint[i]<0) return {};ac6::cooppartner::Paint p;p.raw.fill(uint8_t(tint[i]));return p;});
        CHECK(coat(1,0)==-1);t.run(900);
        CHECK(coat(1,0)==11 && coat(1,2)==11 && coat(1,3)==11 && coat(3,1)==33 && coat(0,1)==-1 && coat(2,1)==-1 && t[2].squad->paint(kFirst+1)->raw.back()==11);
        tint[1]=12;tint[2]=22;t.run(900);CHECK(coat(1,0)==12 && coat(2,0)==22 && coat(2,3)==22 && of(1,0)==1);
        // Who hears the others: wherever they are.
        const auto deaf=[&](size_t at){return t[at].squad->deaf().size();};
        CHECK(deaf(0)==3 && t[0].squad->reached()==3 && t[3].squad->reached()==3);
        t[1].squad->radio(true,0);t[2].squad->radio(true,7970);t[3].squad->radio(false,9100);t.run(200);
        CHECK(deaf(0)==1 && deaf(3)==1 && deaf(1)==2 && t[0].squad->deaf()==std::vector<Id>{kFirst+3} && t[0].squad->nearby(9100).empty());
        // Two in their own AC TEST at once are not on the same sortie.
        t[0].at=t[1].at=Where::Away;t[0].squad->radio(true,9100);t[1].squad->radio(true,9100);t.run(200);
        CHECK(t[0].squad->nearby(9100).empty() && t[0].squad->others().empty() && t[0].room().place()==lobby::Place::Test && t[2].now().lines[1].place==lobby::Place::Test);
        t.back();CHECK(t[0].mission(7970));t.run(60);t.out();for(auto& p:t.pcs) p->squad->radio(true,7970);t.run(200);
        CHECK(t[0].squad->nearby(7970).size()==3 && t[0].squad->nearby(7920).empty() && !deaf(0) && t[0].squad->self()==kFirst && t[0].squad->room());
        t[2].squad->radio(false,7970);t.run(200);CHECK(deaf(0)==1 && t[0].squad->nearby(7970).size()==3);
        CHECK(t[3].press(Row::Leave));t.run(60);CHECK(coat(3,0)==-1 && coat(0,3)==-1 && coat(1,2)==12 && of(3,0)==-1 && of(3,1)==-1 && of(0,3)==-1 && of(1,2)==1 && t[0].squad->crew()==4);
    }
    {   // In and out many times, with one host and then with the other: always let in again.
        Table t(2);t.gather();
        for(int i=0;i<12;++i){CHECK(t[1].press(Row::Leave));t.run(20);t.bring(1);CHECK(t[0].seen()==2);}
        CHECK(t[0].press(Row::Leave));t.run(20);t.open(1);
        for(int i=0;i<6;++i){t.bring(0,1);CHECK(t[1].seen()==2 && t[0].press(Row::Leave));t.run(20);}
    }
    {   // Only one side notices the break.
        Table t(2);t.gather();
        t.world.broken[{kFirst+1,kFirst}]=5;t.world.open[{kFirst+1,kFirst}]=false;t.run(120);
        CHECK(t[0].seen()==2 && t[1].in() && t[0].now().lines[1].linked && t[1].now().lines[0].linked);
    }
    {   // Full queues: later, and the last one counts.
        Table t(3);t.gather();t[0].client.crowded=true;
        CHECK(t[0].mission(7970) && t[0].mission(7920) && t[0].mission(7970));t.run();
        CHECK(t[1].now().mission.empty());t[0].client.crowded=false;t.run();
        CHECK(t[1].now().mission==L"沿岸砲台の制圧");
    }
    {   // Packets of an old connection, of a stranger, of a wrong size or kind.
        Table t(3);t.gather();CHECK(t[2].press(Row::Leave));t.run();
        for(const Id from:{kFirst+1,kFirst+2}) for(const size_t n:{1,3,12,13,28,28,200}) for(const int kind:{0,1,2,3,9}){
            std::vector<uint8_t> b(n,0x5A);const uint8_t top[]{'A','6',kVersion,uint8_t(kind)};std::copy_n(top,std::min<size_t>(4,n),b.begin());
            t.world.packets.push_back({from,kFirst,0,b});
        }
        t.run(120);CHECK(t[0].seen()==2 && t[1].in() && t[0].mission(7970));t.run();t.out();CHECK(t[0].squad->crew()==2 && t[1].squad->crew()==2);
    }
    {   // Out of the garage menu for a while; then the owner of the lobby is gone without a word.
        Table t(3);t.gather();for(auto& p:t.pcs) p->garage=false;t.run(300);
        for(auto& p:t.pcs){CHECK(p->seen()==3 && p->now().lines[0].place==lobby::Place::Garage);p->garage=true;}
        t.world.out(t[0].room().roomId(),kFirst);t.run();
        for(size_t i=1;i<3;++i) CHECK(!t[i].in() && t[i].room().note()==Note::HostLeft);
        CHECK(!t[0].in() && t[0].room().note()==Note::CutOff && !t.chambers());
    }
    {   // The rooms outside are not asked about all the time.
        Table t(2);t.open();CHECK(t[1].press(Row::Second));t.run(3000);  // 33 s
        CHECK(t[1].client.asks[t[0].room().roomId()]<=13);
    }
}
// The game is closed while its PC is in a lobby: the others see it at once, and nothing goes to Steam from there any more.
void closing(){
    for(const bool out:{false,true}) for(const size_t who:{size_t(0),size_t(1)}){
        Table t(3);
        t.gather();
        if(out){CHECK(t[0].mission(7970));t.run(60);t.out();}
        auto& p=t[who];
        CHECK(p.in() && t.chambers()==1);
        p.squad->close();
        CHECK(!p.in() && p.client.lobbiesLeft==1 && !p.squad->room() && p.squad->others().empty());
        const uint8_t word[]{0x50,1,2,3};
        CHECK(!p.squad->toss(kFirst+2,word));
        t.run(10);
        CHECK(!who?!t[2].in():t[2].in() && t[2].seen()==2);
        t.world.packets.clear();
        p.squad->close();t.run(200);
        CHECK(p.client.lobbiesLeft==1 && !p.in());
        for(const auto& x:t.world.packets) CHECK(x.from!=p.client.me);
    }
}
void small(){
    CHECK(gearOf(head(1)).print!=gearOf(head(2)).print && gearOf(head(1))==gearOf(head(1)) && gearOf(head(1)).ids==head(1));
    CHECK(!Flat::game() && !attach(nullptr,{},nameOf)); // the library is not in this process
    static int runs;                                         // the task runs once, on the thread of the window
    static DWORD ran;
    std::atomic<HWND> window{};std::atomic<bool> stop{};
    std::thread ui([&]{
        window=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,1,1,HWND_MESSAGE,nullptr,nullptr,nullptr);
        MSG m;while(!stop){while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)) DispatchMessageW(&m);Sleep(1);}
        DestroyWindow(window);
    });
    while(!window) Sleep(1);
    const DWORD uiThread=GetWindowThreadProcessId(window,nullptr);
    const auto task=[]{++runs;ran=GetCurrentThreadId();};
    CHECK(!WindowThread::run(nullptr,task) && !WindowThread::run(GetDesktopWindow(),task) && !runs);
    int tries=0;while(!WindowThread::run(window,task) && ++tries<1000) Sleep(1);
    CHECK(runs==1 && ran==uiThread && WindowThread::run(window,task));Sleep(20);CHECK(runs==1);
    stop=true;ui.join();
}
}
// What the log says of the lines (coop_record.hpp): the same marks on every PC, the state, the reason, and nothing that names a pilot.
void recorded(){
    namespace cr=ac6::cooprecord;
    static_assert(cr::mark(0)==0 && cr::tag(0,5)==0 && cr::tag(5,0)==0 && cr::mark(1)<=0xFFFFFF && cr::tag(1,2)<=0xFFFF);
    std::set<uint32_t> marks,tags;
    for(Id i=1;i<=1000;++i){CHECK(cr::mark(kFirst+i));marks.insert(cr::mark(kFirst+i));tags.insert(cr::tag(77,kFirst+i));}
    CHECK(marks.size()>990 && tags.size()>980);
    CHECK(cr::tag(77,kFirst)!=cr::tag(78,kFirst));              // another lobby: nobody is known again by the four characters
    cr::Due due;const cr::Lobby none{},two{9,1,1,{2}},three{9,1,1,{2,3}};
    CHECK(due.step(none,5) && !due.step(none,6) && due.step(two,7) && !due.step(two,8) && due.step(three,9) && due.step(two,10) && !due.step(two,599999) && due.step(two,600010) && !due.step(two,600011));
    Table t(3);
    CHECK(t[0].squad->wires().empty() && !t[0].squad->relay());
    t.gather();t.run(400);
    for(size_t a=0;a<3;++a){
        const auto all=t[a].squad->wires();CHECK(all.size()==2);
        for(const auto& w:all){
            CHECK(w.peer!=t[a].client.me && w.is.host==(w.peer==kFirst) && w.is.friendly && w.is.linked && w.is.theirs && w.is.seen && !w.is.foreign);
            CHECK(w.is.state==3 && !w.is.end && w.ping==42 && w.near_==.99f && w.far_==.97f && w.greeted && w.sent>2 && w.heard>2 && !w.refused);
        }
        CHECK(cr::mark(t[a].squad->room())==cr::mark(t[0].squad->room()) && t[a].squad->leader()==kFirst);
    }
    // Steam does not take anything for a while: counted, and the reason of a line that broke.
    t[1].client.crowded=true;t.run(120);t[1].client.crowded=false;
    CHECK(t[1].squad->wires()[0].refused>0);
    t.world.connects=false;t.run(5);
    bool waits=false;for(const auto& w:t[2].squad->wires()) waits|=w.is.state==1;
    CHECK(waits);t.world.connects=true;
    t.world.broken[{kFirst+2,kFirst}]=5;
    bool told=false;for(const auto& w:t[2].squad->wires()) told|=w.peer==kFirst && w.is.state==5 && w.is.end==5003;
    CHECK(told);
    t.run(200);CHECK(t[2].press(Row::Leave));t.run();CHECK(t[2].squad->wires().empty() && t[0].squad->wires().size()==1);
}
// The log: every change, but not a line that comes and goes for hours.
static void traceLines(){
    ac6::steamsquad::SteamSide::Told line;ac6::steamsquad::SteamSide::Trace t;
    CHECK(!line.step(t,1000));
    t.made=1;CHECK(line.step(t,1000) && !line.step(t,1001));
    unsigned lines=0;
    for(uint64_t ms=2000;ms<3602000;ms+=500){t.hello=t.hello==1?2:1;t.state=t.state==4?5:4;lines+=line.step(t,ms);}    // an hour
    CHECK(lines>=20 && lines<=20+360);
    t.entered=1;CHECK(line.step(t,3602001));                                       // anything else: at once
    t.state=3;CHECK(!line.step(t,3602002) && !line.step(t,3612000) && line.step(t,3612001) && !line.step(t,3699999));   // and the last of them, too
}
int main(){
    CHECK(lacking()=="steam_api64.dll is not loaded");
    traceLines();
    small();recorded();
    for(unsigned n=2;n<=4;++n) for(const int delay:{0,2,9}) whole(n,delay);
    entering();
    trouble();
    closing();
    std::puts("steam lobby: 2 to 4 PCs over the function table, lists, invitations, versions, late answers, breaks and strangers ok");
    return 0;                                                  // coop_two_pcs.cpp takes this in under another name
}
