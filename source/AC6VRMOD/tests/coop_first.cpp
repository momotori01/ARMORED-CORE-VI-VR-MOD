// Friends with new saves begin the first mission together (docs/coop_first.md): the way into it (coop_first.hpp) against a stand-in
// for GameMan, the lobby at the title and in that mission, its page, and a guest without a garage whose host is gone.
#include "coop_first.hpp"
#include "coop_home.hpp"
#include "coop_lobby_mock.hpp"
#include "coop_page.hpp"
#include "coop_title.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <vector>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"first line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
namespace {
using namespace ac6;
using coopsortie::Where;
constexpr int32_t kNew=2010,kOther=7970;                        // the mission a new save begins with, as the game numbers it
struct Game : mem::Memory {
    static constexpr uintptr_t image=0x140000000,man=0x7FF400000000,menu=0x7FF410000000,list=0x7FF420000000,window=0x7FF430000000,row=0x7FF440000000;
    mutable std::map<uintptr_t,std::vector<uint8_t>> blocks;
    uint8_t* at(uintptr_t a,size_t n) const {
        auto i=blocks.upper_bound(a);
        if(i==blocks.begin()) return nullptr;
        --i;
        return a+n<=i->first+i->second.size()?i->second.data()+(a-i->first):nullptr;
    }
    bool read(uintptr_t a,void* out,size_t n) const noexcept override {const auto* p=at(a,n);if(p) std::memcpy(out,p,n);return p!=nullptr;}
    bool write(uintptr_t a,const void* in,size_t n) const noexcept override {auto* p=at(a,n);if(p) std::memcpy(p,in,n);return p!=nullptr;}
    uintptr_t base() const noexcept override {return image;}
    template<class T> void poke(uintptr_t a,T v) const {CHECK(write(a,&v,sizeof(v)));}
    Game(){
        for(const auto& s:mem::kSignatures) blocks[image+s.rva]={s.bytes.begin(),s.bytes.begin()+s.size};
        blocks[image+0xB00660]={0x40,0x53,0x56,0x57,0x48,0x83,0xEC,0x50,0x48,0xC7,0x44,0x24,0x28,0xFE,0xFF,0xFF};
        blocks[image+coopsortie::rva::GameMan]=std::vector<uint8_t>(8);blocks[man]=std::vector<uint8_t>(0x1000);
        poke<uint64_t>(image+coopsortie::rva::GameMan,man);
        poke<int32_t>(man+coopsortie::off::Game_Request,-1);poke<int32_t>(man+coopsortie::off::Game_Mission,kNew);
        blocks[image+coopnative::rva::MenuMan]=std::vector<uint8_t>(8);blocks[menu]=std::vector<uint8_t>(0x600);blocks[list]=std::vector<uint8_t>(64);
    }
};
int calls;
bool says=true;
bool begin(){++calls;return says;}
void nothing(coopsortie::Choice*){}
void yes(const int32_t*){}
struct Run {
    Game g;
    coopsortie::Journey j{coopsortie::Start{&nothing,&yes},&begin};
    coopsortie::Journey::Now now;
    uint64_t ms=1000;
    Run(){calls=0;says=true;}
    void run(int for_){for(;for_>0;for_-=10){ms+=10;j.watch(now,ms);}}
    void title(){now={false,-1,true,false};}
    void load(int32_t mission){now={false,mission,true,false};}
    void film(int32_t mission){now={false,mission,false,false};}
    void play(int32_t mission){now={false,mission,false,true};}
    void garage(){now={true,9001,false,true};}
};
void ways(){
    {   // Only the game this was written for.
        Game g;CHECK(coopsortie::Again::game(g)==reinterpret_cast<coopsortie::Again::Call>(Game::image+0xB00660));
        for(const int at:{0,9,15}){Game other;*other.at(Game::image+0xB00660+uintptr_t(at),1)^=1;CHECK(!coopsortie::Again::game(other));}
        coopsortie::Journey none(coopsortie::Start{},nullptr);
        for(uint64_t ms=0;ms<2000;ms+=10) none.watch({false,kNew,ms<100,true},ms);
        CHECK(none.where()==Where::Own && !none.ask(kNew) && none.where()==Where::Own);
    }
    {   // A new save: title, load, film, play. Begun again, and once more.
        Run r;r.title();r.run(300);CHECK(r.j.where()==Where::Away);r.run(400);CHECK(r.j.where()==Where::Title && !r.j.ask(kNew));
        r.load(kNew);r.run(1200);CHECK(r.j.where()==Where::Busy && !r.j.ask(kNew));
        r.play(kNew);r.run(100);CHECK(r.j.where()==Where::Own);r.film(kNew);r.run(100);CHECK(r.j.where()==Where::Busy);r.play(kNew);r.run(100);
        for(const int n:{1,2}){
            CHECK(!r.j.ask(kOther) && !r.j.begins() && r.j.ask(kNew) && r.j.begins() && !r.j.ask(kNew) && r.j.where()==Where::Asked && calls==n-1);
            r.run(50);r.j.work(r.g);CHECK(calls==n-1);           // that is the garage's own way
            r.j.workOut(r.g);r.j.workOut(r.g);CHECK(calls==n && r.j.where()==Where::Asked);
            r.run(300);CHECK(r.j.where()==Where::Asked);
            r.load(kNew);r.run(10);CHECK(r.j.where()==Where::Busy && !r.j.begins() && (r.j.tellAgain()==coopsortie::Again::Told{unsigned(n),1}));
            r.run(1000);r.play(kNew);r.run(100);CHECK(r.j.where()==Where::Own);
        }
        // Won: the way home, and out of the garage as ever.
        r.load(9001);r.run(500);CHECK(r.j.where()==Where::Away);r.garage();r.run(1000);CHECK(r.j.where()==Where::Garage && r.j.ask(kNew) && r.j.where()==Where::Asked && !r.j.begins());
    }
    {   // The game does not come by, or it is about to go somewhere else, or it is another mission by now.
        Run r;r.load(kNew);r.run(100);r.play(kNew);r.run(100);CHECK(r.j.ask(kNew));r.run(3500);CHECK(r.j.where()==Where::Own && !calls);r.j.workOut(r.g);CHECK(!calls);
        r.g.poke<int32_t>(Game::man+coopsortie::off::Game_Request,9001);CHECK(r.j.ask(kNew));r.j.workOut(r.g);
        CHECK(!calls && r.j.where()==Where::Own && r.j.tellAgain().said==2);
        r.g.poke<int32_t>(Game::man+coopsortie::off::Game_Request,-1);r.g.poke<int32_t>(Game::man+coopsortie::off::Game_Mission,2020);
        CHECK(r.j.ask(kNew));r.j.workOut(r.g);CHECK(!calls && r.j.where()==Where::Own);
        r.g.poke<int32_t>(Game::man+coopsortie::off::Game_Mission,kNew);
        // Asked, and no load comes: after ten seconds it is this mission still.
        says=false;CHECK(r.j.ask(kNew));r.j.workOut(r.g);CHECK(calls==1 && r.j.tellAgain().said==0);r.run(9000);CHECK(r.j.where()==Where::Asked);r.run(1500);CHECK(r.j.where()==Where::Own);
    }
    {   // Out of the garage the number is the new one before the garage goes; another mission is neither of the two.
        Run r;r.garage();r.run(1000);r.now.mission=kNew;r.run(500);CHECK(r.j.where()==Where::Garage);
        r.film(kNew);r.run(1000);CHECK(r.j.where()==Where::Away);r.load(kNew);r.run(1000);r.play(kNew);r.run(100);CHECK(r.j.where()==Where::Own);
        r.load(2020);r.run(1000);CHECK(r.j.where()==Where::Away);r.play(2020);r.run(100);CHECK(r.j.where()==Where::Away && !r.j.ask(2020));
        // Back at the title, also when nothing can be read of a garage any more.
        r.garage();r.run(1000);r.now={std::nullopt,-1,false,false};r.run(1000);CHECK(r.j.where()==Where::Title && !r.j.ask(kNew));
    }
    for(const int32_t from:{9001,kNew,2020}){  // As the game does it (2026-12-27 17:54): the number of the map before stays, and the load never ends.
        Run r;if(from==9001) r.garage(); else r.play(from);
        r.run(1000);r.load(from);r.run(3000);const auto busy=from==kNew?Where::Busy:Where::Away;
        CHECK(r.j.where()==busy);                                // PRESS ANY BUTTON
        r.now.list=true;r.run(10);CHECK(r.j.where()==Where::Title && !r.j.ask(kNew));r.run(60000);CHECK(r.j.where()==Where::Title);
        r.now.list=false;r.run(10);CHECK(r.j.where()==busy);      // CONTINUE, and there is the garage again
        r.load(9001);r.run(1000);CHECK(r.j.where()==Where::Away);r.garage();r.run(1000);CHECK(r.j.where()==Where::Garage && r.j.ask(kNew));
        Run n;if(from==9001) n.garage(); else n.play(from);       // or NEW GAME
        n.run(1000);n.load(from);n.now.list=true;n.run(3000);n.now.list=false;n.run(500);n.load(kNew);n.run(2000);CHECK(n.j.where()==Where::Busy);
        n.play(kNew);n.run(100);CHECK(n.j.where()==Where::Own && n.j.ask(kNew));
    }
    {Game g;CHECK(!coopsortie::replays(g));g.poke<uint8_t>(Game::man+0xEBF,1);CHECK(coopsortie::replays(g));}
}

// ------------------------------------------------------------------ the lobby
using namespace lobby;
struct PC {
    Net::Port port;Room room;bool menu=true;
    PC(Net& n,Id id,std::wstring name):port(n,id,std::move(name)),room(id,port){port.lobby=&room;n.ports.push_back(&port);}
};
struct Party {
    Net net;std::vector<std::unique_ptr<PC>> pc;std::vector<bool> worn;
    explicit Party(std::initializer_list<Where> at){
        size_t i=0;
        for(const auto w:at){pc.push_back(std::make_unique<PC>(net,10+i,std::wstring(L"P")+wchar_t(L'A'+i)));go(i,w);++i;}
    }
    ~Party(){for(auto& p:pc) p->port.lobby=nullptr;}
    PC& operator[](size_t i){return *pc[i];}
    // At the title nothing is known of an AC.
    void go(size_t i,Where w){auto& p=pc[i]->port;p.at=w;p.own=w==Where::Title?std::function<std::optional<Gear>()>([]{return std::optional<Gear>{};}):nullptr;}
    void run(uint64_t ms){for(const auto end=net.ms+ms;net.ms<end;){net.tick(net.ms+16);for(auto& p:pc) p->room.tick(net.ms,p->menu && p->port.at==Where::Garage,false);}}
    void join(size_t i,size_t host=0){
        const auto all=pc[i]->port.offers(true);
        const auto it=std::find_if(all.begin(),all.end(),[&](const Offer& o){return o.host==pc[host]->port.me;});
        CHECK(it!=all.end() && pc[i]->room.join(*it));
    }
    void gather(){CHECK(pc[0]->room.open());run(400);for(size_t i=1;i<pc.size();++i){join(i);run(900);}for(auto& p:pc) CHECK(p->room.seats().size()==pc.size());}
    void ready(){for(auto& p:pc) if(!p->room.isReady()) CHECK(p->room.ready());run(600);}
    int32_t mission(size_t i=0){return pc[i]->room.table_().mission;}
    Phase phase(size_t i=0){return pc[i]->room.table_().phase;}
    Place place(size_t of,size_t at=0){return pc[at]->room.seats()[of].place;}
};
void together(){                                                 // two new saves: at the title, into the mission, and again from its beginning
    Party t{Where::Title,Where::Title};t.gather();
    CHECK(t.mission()==kNew && t.mission(1)==kNew && t.place(0,1)==Place::Title && t.place(1)==Place::Title);
    CHECK(t[0].room.voice().count==1 && t[0].room.voice().place==LobbyVoice::Place::Garage);
    t.ready();t.run(6000);CHECK(t.phase()==Phase::Gather && t[0].port.went.empty());   // nobody is there yet
    t.go(0,Where::Busy);t.run(1500);t.go(0,Where::Own);t.run(600);CHECK(t[0].room.isReady() && t.place(0,1)==Place::Own && t.phase()==Phase::Gather);   // the AC that is there now is no other one
    t.go(1,Where::Busy);t.run(6000);CHECK(t.phase()==Phase::Gather && t[1].room.isReady());   // a film
    t.go(1,Where::Own);t.run(1000);CHECK(t.phase()==Phase::Count && t.phase(1)==Phase::Count);
    t.go(1,Where::Busy);t.run(400);CHECK(t.phase()==Phase::Gather);t.go(1,Where::Own);t.run(5000);
    for(auto& p:t.pc) CHECK(p->port.went==std::vector<int32_t>{kNew} && p->port.at==Where::Busy && p->room.crew()==2 && p->room.flight().size()==1 && p->room.homeless() &&
                            p->room.place()==Place::Mission && p->room.difficulty()==2);
    t.go(0,Where::Own);t.go(1,Where::Own);t.run(3000);
    CHECK(t.phase()==Phase::Out && t.place(1)==Place::Mission && t[1].room.hostOut() && !t[0].room.canReady() && !t[1].room.canReady() && t[0].port.went.size()==1);
    // Won: in the garage it is the same lobby, and the next mission is chosen as ever.
    for(size_t i=0;i<2;++i) t.go(i,Where::Garage);t.run(1500);
    for(auto& p:t.pc) CHECK(p->room.in() && !p->room.crew() && !p->room.homeless() && p->room.place()==Place::Menu && !p->room.isReady());
    CHECK(t.phase()==Phase::Gather);CHECK(t[0].room.mission(kOther));t.run(600);t.ready();t.run(5000);
    for(auto& p:t.pc) CHECK((p->port.went==std::vector<int32_t>{kNew,kOther}) && p->port.at==Where::Away && !p->room.homeless());
}
void helper(){                                                   // one with a garage helps one with a new save
    for(const bool newHost:{false,true}){
        Party t{newHost?Where::Own:Where::Garage,newHost?Where::Garage:Where::Own};const size_t fresh=newHost?0:1,old=1-fresh;
        t.gather();t.run(300);CHECK(t.mission()==kNew && t.mission(1)==kNew);
        t.ready();t.run(6000);
        CHECK(t[old].port.at==Where::Away && t[fresh].port.at==Where::Busy && !t[old].room.homeless() && t[fresh].room.homeless() && t[0].room.crew()==2 && t[1].room.crew()==2);
    }
    // A chosen mission is not taken away. For it the new save cannot be READY. Nor does the one that came by itself stay.
    Party t{Where::Garage,Where::Title};CHECK(t[0].room.open());t.run(300);CHECK(t[0].room.mission(kOther));t.join(1);t.run(900);
    CHECK(t.mission()==kOther && !t[1].room.canReady() && !t[1].room.ready());CHECK(t[0].room.ready());t.run(5000);CHECK(t[0].port.went.empty());
    CHECK(t[0].room.mission(kNew));t.run(300);CHECK(t[1].room.canReady() && !t[0].room.isReady());
    t.go(1,Where::Garage);t.run(600);CHECK(t.mission()==kNew);     // chosen by hand
    Party u{Where::Garage,Where::Title};u.gather();u.run(300);CHECK(u.mission()==kNew);CHECK(u[1].room.ready());u.run(300);
    u.go(1,Where::Away);u.run(700);CHECK(!u[1].room.isReady() && u.mission()==0);u.go(1,Where::Garage);u.run(600);CHECK(!u[1].room.canReady() && u.place(1)==Place::Menu);
}
void called(){                                                   // "join" in Steam's window: at the title, and alone in the mission
    for(const auto at:{Where::Title,Where::Own,Where::Busy,Where::Away}){
        Party t{Where::Garage,at};CHECK(t[0].room.open());t.run(300);t[1].port.clicked=t[0].room.roomId();t.run(1200);CHECK(t[1].room.in()==(at!=Where::Away));
    }
}
void scenes(){                                                   // the lobby stays through every scene
    Party t{Where::Garage,Where::Garage};t.gather();const auto room=t[0].room.roomId();
    for(const auto at:{Where::Away,Where::Title,Where::Busy,Where::Own,Where::Away,Where::Garage,Where::Title,Where::Away,Where::Garage})
        for(const size_t i:{size_t{0},size_t{1}}){t.go(i,at);t.run(4000);CHECK(t[0].room.roomId()==room && t[1].room.roomId()==room && t[0].room.seats().size()==2 && t[1].room.seats().size()==2 && t[1].room.voice().count==1);}
    // Away in the middle of a sortie, to the title: it is over for this pilot, not for the other one.
    CHECK(t[0].room.mission(kOther));t.run(300);t.ready();t.run(5000);CHECK(t[1].room.crew()==2);
    t.go(1,Where::Title);t.run(1000);CHECK(t[1].room.crew()==2);t.run(3000);CHECK(!t[1].room.crew() && t[1].room.in() && t[0].room.crew()==2 && t.place(1)==Place::Title);
}
void left(){                                                     // one goes in the middle of the first mission
    {   // The host with a garage goes home: the guest flies on, and may begin again with the lobby.
        Party t{Where::Garage,Where::Own};t.gather();t.run(300);t.ready();t.run(5000);t.go(1,Where::Own);t.run(1000);CHECK(t[1].room.homeless() && !t[1].room.canReady());
        t.go(0,Where::Garage);t.run(1500);CHECK(t[1].room.crew()==2 && t.place(1)==Place::Own && t[1].room.homeless() && t[1].room.canReady() && t.mission()==kNew);
        t.ready();t.run(5000);CHECK(t[1].port.went.size()==2 && t[0].port.went.size()==2 && t[1].port.at==Where::Busy && t[1].room.crew()==2 && t[1].room.flight().size()==1);
    }
    {   // The host has the new save, and the helper goes home: the host is no longer out, and they can begin again.
        Party t{Where::Own,Where::Garage};t.gather();t.run(300);t.ready();t.run(5000);t.go(0,Where::Own);t.run(3000);CHECK(t.phase()==Phase::Out);
        t.go(1,Where::Garage);t.run(1500);CHECK(t.phase()==Phase::Gather && t.place(0,1)==Place::Own && t[0].room.canReady() && t[1].room.canReady());
        t.ready();t.run(5000);CHECK(t[0].port.went.size()==2 && t[1].port.went.size()==2 && t.phase()==Phase::Out);
    }
    {   // The lobby is left: he flies on, and may go to another one.
        Party t{Where::Garage,Where::Own,Where::Garage};t.gather();t.run(300);t.ready();t.run(5000);t.go(1,Where::Own);t.run(500);
        CHECK(t[1].room.leave());t.run(500);CHECK(!t[1].room.in() && t[1].room.crew() && t[1].room.flight().empty());
        t.go(2,Where::Garage);t.run(500);CHECK(t[2].room.leave());CHECK(t[2].room.open());t.run(500);t.join(1,2);t.run(900);
        CHECK(t[1].room.elsewhere() && !t[0].room.elsewhere() && !t[2].room.elsewhere());
        CHECK(t[1].room.in() && t[1].room.place()==Place::Own && t[1].room.canReady() && t[2].room.table_().mission==kNew);
    }
    {   // His game does not begin again: it is tried for a minute, as out of the garage. Then he stays, and reads it.
        Party t{Where::Own,Where::Own};t.gather();t[1].port.starts=false;t.ready();t.run(6000);
        CHECK(t[0].port.at==Where::Busy && t[1].port.at==Where::Own && t[1].port.went.empty() && t[1].room.note()!=Note::SortieFailed);t.run(64000);
        CHECK(!t[1].room.crew() && t[1].room.note()==Note::SortieFailed && t[1].room.place()==Place::Own && t[1].port.went.empty());
    }
}
void packets(){                                                     // the packets with the new places
    Table a;a.room=7;a.plan=3;a.turn=9;a.mission=kNew;
    for(const auto p:{Place::Menu,Place::Title,Place::Own,Place::Busy}) a.seats.push_back({uint64_t(20+int(p)),true,true,false,true,p,Stand::Done});
    const auto b=a.bytes();const auto c=Table::read(b);CHECK(c && c->seats==a.seats);
    auto bad=b;bad[49]=uint8_t(Place::Busy)+1;CHECK(!Table::read(bad));
    CHECK(Word::read(Word{7,8,9,Place::Busy}.bytes())->place==Place::Busy);auto w=Word{7,8,9,Place::Busy}.bytes();w[1]=uint8_t(Place::Busy)+1;CHECK(!Word::read(w));
}

// ------------------------------------------------------------------ the page
struct Player {
    Party t;coopnative::Desk desk;std::atomic<bool> hush{};cooppage::Page page;cooppage::Page::In in;bool closed{};
    explicit Player(std::initializer_list<Where> at):t(at),desk(t[0].room,t[0].port,[](int32_t id){return id==kOther?std::wstring(L"SEVEN"):std::wstring{};}){desk.mutes(hush);in.stands=true;in.japanese=true;}
    void run(uint64_t ms,unsigned held){
        for(uint64_t i=0;i<ms;i+=16){t.run(16);desk.tick();in.now=t.net.ms;in.held=held;closed|=page.step(desk,in);}
    }
    void press(unsigned key){run(60,key);run(60,0);}
    const cooppage::Face& f(){CHECK(page.face());return *page.face();}
    std::wstring caption(){return coopnative::rowText(f().at,f().view,true).caption;}
};
void page(){
    using namespace menuinput;
    using coopnative::Row;
    Player p{Where::Title,Where::Title,Where::Garage};
    p.run(100,Accept);CHECK(!p.page.takes() && !p.page.face() && !p.t[0].room.in());
    p.page.open(p.desk.view());p.run(500,Accept);CHECK(p.page.takes() && !p.t[0].room.in() && p.caption()==L"HOST LOBBY");   // still held from before
    p.run(60,0);p.press(Down);CHECK(p.caption()==L"JOIN LOBBY");p.press(Down);CHECK(p.caption()==L"HOST LOBBY");
    p.press(Accept);p.run(500,0);CHECK(p.t[0].room.in() && p.f().view.lines.size()==1 && p.f().view.mission==L"MISSION 1");
    CHECK((cooppage::rowsOf(p.f().view)==std::vector<Row>{Row::First,Row::Second,Row::Ready,Row::Scale,Row::Leave}));   // no lists of missions here
    // Two come. Each of them has a volume.
    p.t.join(1);p.t.join(2);p.run(1200,0);CHECK(p.f().view.lines.size()==3 && p.f().at==Row::First);
    p.press(Accept);CHECK(p.f().view.page==coopnative::Page::Voices && cooppage::rowsOf(p.f().view).size()==5);
    p.press(Down);p.press(Left);CHECK(p.t[0].room.sound(11).steps==9);p.press(Accept);CHECK(p.t[0].room.sound(11).muted);
    p.press(Down);p.press(Down);CHECK(p.caption()==L"MUTE ALL");p.press(Accept);CHECK(p.hush);p.press(Accept);CHECK(!p.hush);
    p.press(Back);CHECK(p.page.open() && p.f().view.page==coopnative::Page::Main && p.f().at==Row::First);
    // Invite: the page turns back by itself.
    p.press(Down);CHECK(p.caption()==L"INVITE FRIEND");p.press(Accept);CHECK(p.f().view.page==coopnative::Page::Invite);p.press(Back);CHECK(p.f().at==Row::Second);
    p.press(Down);CHECK(p.f().at==Row::Ready);p.press(Accept);CHECK(p.t[0].room.isReady() && p.caption()==L"READY OK");
    const auto says=coopnative::statusText(p.f().view,true);CHECK(says.find(L"最初のミッションに入ってください")!=std::wstring::npos);
    p.press(Down);CHECK(p.f().at==Row::Scale);p.press(Right);CHECK(p.t[0].room.table_().scale==Scale::Strengthen);
    // LEAVE LOBBY asks, and begins on NO (the user's word, 225). Neither NO nor BACK leaves, and nor does what is under it.
    p.press(Down);CHECK(p.f().at==Row::Leave && !p.f().asks);p.press(Accept);CHECK(p.f().asks && !p.f().yes && p.t[0].room.in());
    CHECK(cooppage::question(p.f().view,true).first==L"ロビーを解散します");p.press(Accept);CHECK(!p.f().asks && p.t[0].room.in() && p.f().at==Row::Leave);
    p.press(Accept);p.press(Up);CHECK(p.f().asks && p.f().yes);p.press(Back);CHECK(!p.f().asks && p.page.open() && p.t[0].room.in());
    p.press(Accept);CHECK(p.f().asks && !p.f().yes);p.press(Left);p.press(Right);CHECK(!p.f().yes);p.press(Back);p.press(Up);CHECK(p.f().at==Row::Scale && p.t[0].room.in() && p.t[0].room.members().size()==2);
    // The title's list is gone under it: closed, and the lobby stays.
    p.in.stands=false;p.run(30,0);CHECK(!p.page.takes() && !p.page.face() && p.t[0].room.in() && !p.closed);
    // Back closes it, and the game sees nothing before the key is up.
    p.in.stands=true;p.page.open(p.desk.view());p.run(60,0);CHECK(p.f().at==Row::Ready);p.run(200,Back);CHECK(p.closed && !p.page.open() && p.page.takes());p.run(30,0);CHECK(!p.page.takes());
    // A new face only when something in it is another one.
    p.page.open(p.desk.view());p.run(300,0);const auto one=p.page.face();p.run(300,0);CHECK(p.page.face()==one);p.press(Up);CHECK(p.page.face()!=one);
    // YES: disbanded, once, and the two others are out of it. Without a lobby there is nothing to ask.
    p.page.open(p.desk.view());p.run(60,0);while(p.f().at!=Row::Leave) p.press(Down);
    p.press(Accept);p.in.stands=false;p.run(30,0);p.in.stands=true;p.page.open(p.desk.view());p.run(60,0);CHECK(!p.f().asks && p.t[0].room.in());   // closed under the question
    while(p.f().at!=Row::Leave) p.press(Down);
    p.press(Accept);p.press(Down);CHECK(p.f().yes);p.press(Accept);p.run(900,0);
    CHECK(!p.f().asks && !p.t[0].room.in() && !p.t[1].room.in() && !p.t[2].room.in() && p.caption()==L"HOST LOBBY");
    p.press(Accept);p.run(500,0);CHECK(p.t[0].room.in());while(p.f().at!=Row::Leave) p.press(Down);
    p.press(Accept);CHECK(p.f().asks);CHECK(p.t[0].room.leave());p.run(60,0);CHECK(!p.f().asks && p.f().view.role==ac6::lobby::Role::None);   // gone under the question
}
void words(){                                                    // what each of them reads
    using coopnative::statusText;using coopnative::doing;
    Player p{Where::Own,Where::Title,Where::Garage};
    CHECK(p.t[0].room.open());p.run(400,0);p.t.join(1);p.run(900,0);p.t.join(2);p.run(900,0);
    const auto& v=p.desk.view();
    CHECK(doing(v.lines[0],true,true)==L"ホスト・最初のミッション" && doing(v.lines[1],false,true)==L"タイトル" && doing(v.lines[2],false,true).empty());
    p.t.ready();p.run(500,0);CHECK(statusText(v,true)==L"ミッションに入るのを待っています：PB");
    p.t.go(0,Where::Garage);p.run(1200,0);CHECK(p.t.mission()==kNew);p.t.go(1,Where::Garage);p.run(1200,0);CHECK(p.t.mission()==0);
    p.t.go(1,Where::Title);p.run(900,0);CHECK(p.t.mission()==kNew && !v.apart);CHECK(p.t[0].room.mission(kOther));p.run(900,0);
    CHECK(v.apart && statusText(v,true).find(L"最初のミッションだけ")!=std::wstring::npos);
    coopnative::Desk other(p.t[1].room,p.t[1].port,[](int32_t){return std::wstring(L"X");});other.tick();
    CHECK(statusText(other.view(),true).find(L"ガレージに入ると")!=std::wstring::npos);
}
void entry(){                                                    // over the title's own list only
    Game g;using cooptitle::own;using cooptitle::windows;
    CHECK(windows(g).empty() && !own(windows(g)));
    g.poke<uint64_t>(Game::image+coopnative::rva::MenuMan,Game::menu);
    const auto open=[&](std::vector<std::array<int64_t,3>> all){     // type, rows, selected
        for(size_t i=0;i<all.size();++i){
            const auto w=Game::window+i*0x10000;g.blocks[w]=std::vector<uint8_t>(0x1000);g.poke<uint64_t>(Game::list+i*8,w);
            g.poke<uint64_t>(w,Game::image+uint64_t(all[i][0]));g.poke<int32_t>(w+coopnative::off::Win_Rows,int32_t(all[i][1]));g.poke<int32_t>(w+coopnative::off::Win_Selected,int32_t(all[i][2]));
            g.blocks[Game::row]=std::vector<uint8_t>(0x308*8);g.poke<uint64_t>(w+coopnative::off::Win_RowArray,Game::row);
            for(int k=0;k<8;++k) g.poke<int32_t>(Game::row+uintptr_t(k)*0x308+coopnative::off::Row_Caption,100+k);
        }
        g.poke<uint64_t>(Game::menu+coopnative::off::Menu_WindowsBegin,Game::list);g.poke<uint64_t>(Game::menu+coopnative::off::Menu_WindowsEnd,Game::list+all.size()*8);
    };
    constexpr int64_t kList=coopnative::rva::ListWindow;
    open({{kList,5,0}});CHECK(own(windows(g)) && windows(g)[0].captions[4]==104 && windows(g)[0].captions[5]==0);
    open({{kList,5,0},{kList,2,0}});CHECK(!own(windows(g)) && windows(g).size()==2);
    // The title's own list is of the plain kind (3905CF8, seen in the game on 2026-12-27), not of the garage's.
    open({{0x3905CF8,5,1}});CHECK(own(windows(g)) && windows(g)[0].rows==5 && windows(g)[0].selected==1 && windows(g)[0].captions[0]==100);
    open({{0x3905CF8,5,0},{0x3905CF8,2,0}});CHECK(!own(windows(g)));
    open({{0x123456,5,0}});CHECK(!own(windows(g)) && windows(g)[0].type==0x123456 && windows(g)[0].rows==-1);
    {   // The captions tell the title's list from any other, with a question over it as well; without CONTINUE it is one row shorter.
        using cooptitle::titles;using cooptitle::Window;
        const auto is=[](std::vector<Window> all){return titles(all);};
        const Window five{0x3905CF8,5,0,{600010,600012,600013,600014,600020}},four{0x3905CF8,4,0,{600012,600013,600014,600020}},ask{0x3905CF8,2,0,{100001,100002}};
        CHECK(is({five}) && is({four}) && is({five,ask}) && !is({ask,five}) && !is({ask}) && !is({}));
        auto other=five;other.captions[4]=102002;CHECK(!is({other}));other=five;other.type=uint32_t(kList);CHECK(!is({other}));other=five;other.rows=-1;CHECK(!is({other}));
    }
    open({{kList,1,0}});CHECK(!own(windows(g)));open({});CHECK(windows(g).empty());
    cooptitle::Entry e;uint64_t ms=1000;const auto step=[&](bool list,bool down,int for_){unsigned n=0;for(;for_>0;for_-=16) n+=e.step(list,down,ms+=16);return n;};
    CHECK(!step(true,true,1000) && !step(true,false,100) && step(true,true,500)==1 && !step(true,false,100));   // held since before
    CHECK(!step(false,false,100) && !step(true,false,100) && !step(true,true,1000) && !step(true,false,50) && step(true,true,50)==1);   // too early
}
void alone(){                                                    // the host is gone, and this pilot has no garage to go to
    using coophome::Watch;using coophome::Host;
    progress::State s;s.mission=kNew;s.load=3;s.loaded=s.running=true;
    for(const bool lobby:{true,false}){
        Watch w;uint64_t t=1000;const auto host=[&](uint64_t quiet,bool here,bool in){Host h{in,quiet,false,here,false};h.stays=true;return h;};
        for(;t<9000;t+=16){w.step(s,true,host(100,true,true),t);CHECK(!w.holds() && w.view().phase==Watch::Phase::none);}
        unsigned told=0;const auto at=t;
        for(;t<at+60000;t+=16){w.step(s,true,host(lobby?t-at:0,true,lobby),t);CHECK(!w.due() && !w.view().hand);told+=w.view().phase!=Watch::Phase::none;}
        CHECK(told>100 && told<1500 && !w.holds() && w.view().phase==Watch::Phase::none);   // read, and then no more: who falls now has lost
        w.step(s,true,host(100,true,true),t);CHECK(!w.holds() && w.view().phase==Watch::Phase::none);
    }
    Watch::View v;v.phase=Watch::Phase::left;v.stays=true;CHECK(coophome::text(v,true).find(L"このまま続けられます")!=std::wstring::npos);
    v.phase=Watch::Phase::lost;v.soon=true;CHECK(coophome::text(v,false).find(L"You can play on")!=std::wstring::npos);
}
}
int main(){
    ways();together();helper();called();scenes();left();packets();page();words();entry();alone();
    std::puts("first: the way, together, a helper, calls, scenes, one goes, packets, the page, words, the title, alone ok");
}
