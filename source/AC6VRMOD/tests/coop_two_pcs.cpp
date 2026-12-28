// Whole PCs of a squad, two to four in one process, each with its own game: the real squad on the stand-in for Steam
// (coop_squad_steam.cpp), the real ACs on the fake game (coop_partner_game.hpp) and the news of the mission, joined
// as addon.cpp joins them. Every part alone was right in 41u, and yet no AC would have moved: the outfit and the
// movement had the same first byte. Nothing real is sent.
#include "coop_fighters.hpp"
#include "coop_squad_steam.hpp"
#include "coop_squadron.hpp"
#include "coop_mission_news.hpp"
#include "coop_skip.hpp"
#include "coop_catch_up.hpp"
#include "coop_partner_game.hpp"
#include "coop_foes_strain.hpp"
#include "coop_script_help.hpp"
#include "coop_start_wait.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#undef CHECK
#define main steam_main
namespace steamside {
#include "coop_squad_steam.cpp"
}
#undef main
#undef CHECK
#define main skip_main
namespace skipside {                   // the stand-in for the game's cutscenes
#include "coop_skip.cpp"
}
#undef main
#undef CHECK
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"two pcs line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)

namespace {
// A mission that is not in the game, as setup would write it.
const ac6::catchup::Table& catchUpTable(){
    static const auto t=[]{
        std::string text="AC6CATCHUP 2\nS 9990\nW 2300\n";
        uint32_t f=0x811C9DC5;for(const char c:text)f=(f^uint8_t(c))*0x01000193u;
        char end[16];std::snprintf(end,sizeof end,"END %08x\n",f);
        return ac6::catchup::Table::read(text+end);
    }();
    CHECK(t);return *t;
}
using ac6::steamsquad::SteamSquad;
using Id=ac6::steamsquad::Id;
constexpr uint64_t kPress=0x20;
constexpr int32_t kTest=9100,kGarage=9001;
uint64_t ticks=1000;
uint64_t clockNow(){return ticks;}
bool burst(const ac6::mem::Memory&,ac6::downed::Burst){return true;}
cp::Parts variant(int n){auto p=mine;p.id[Slot::Head]+=n*100;return p;}

struct Cabin {                         // what the add-on of one PC has beside the squad
    World w;
    cp::Squadron acs{w,reset,clockNow,burst};
    SteamSquad& squad;
    cp::Flight<SteamSquad> flight{squad,acs};
    ac6::coopnews::MissionNews news;
    ac6::coopnews::Facts facts{kGarage,1};
    std::vector<ac6::coopnews::Word> words;
    skipside::Game film;
    ac6::coopskip::Skips skips{uint32_t(ticks)+1};
    ac6::coopskip::Grip grip;
    bool button=false;unsigned notes=0;
    ac6::coopwait::StartWait wait;std::vector<std::string> lines;
    unsigned ended=0;uint64_t over=0,start=0;                  // of a mission that begins with a film: its end, and when the AC could be started
    ac6::catchup::CatchUp ahead{&catchUpTable()};std::vector<int> through;
    std::map<uintptr_t,cp::Parts> made;     // the parts an AC was created with
    std::map<uintptr_t,std::pair<unsigned,uint64_t>> told;
    unsigned known=0,pressed=0;int number;bool radio=true;
    // What the PCs tell each other about the enemies and the scripts, each over its own first byte.
    using Strain=ac6::coopfoes::SharedStrain;
    static inline const ac6::coopfoes::Key foe{0x13800001,30200000,0};
    ac6::coopscript::ScriptHelp help;
    Strain strain;
    ac6::coopfoes::SharedDamage ap;
    std::map<uint8_t,unsigned> heard;
    Strain::Added mine,theirs;bool falls=false;unsigned begun=0,fellWith=0;int32_t left=100000;
    void enemies(uint64_t ms){
        if(facts.load!=begun){begun=facts.load;strain.begin(facts.mission,begun,ms);ap.begin(facts.mission,begun,ms);left=100000;mine=theirs={};}
        help.keep(squad.others());help.step(facts.mission,facts.load,ms,[](uint32_t){return false;});
        std::vector<std::vector<uint8_t>> out;
        if(const auto b=help.packet(ms)) out.push_back(*b);
        if(facts.mission!=kGarage){
            const auto more=strain.step(foe,{std::exchange(mine,{}),{},{}},std::exchange(falls,false),ms);
            theirs.quick+=more.quick;theirs.lasting+=more.lasting;
            if(more.begins){++fellWith;falls=true;}        // the next hit does it
            if(const auto now=ap.step(foe,left,ac6::coopfoes::SharedDamage::By::Own,ms)) left=*now;
            for(auto& b:strain.packets(ms)) out.push_back(std::move(b));
            if(const auto b=ap.packet(ms)) out.push_back(*b);
        }
        for(const auto& b:out){CHECK(b.size()<=cp::motion::kMost);for(const Id id:squad.others()) (void)squad.toss(id,b);}
    }
    Cabin(SteamSquad& s,int n):squad(s),number(n){
        w.poke(World::me+0x30000+ac6::mem::off::Phys_Position,spot());
        w.poke(World::me+0x30000+ac6::mem::off::Phys_Orientation,std::array<float,4>{0,1,0,0});
        w.block(World::me+0x20000,0x400);w.poke<uint64_t>(World::me+0x10000+ac6::mem::off::Mod_Data,World::me+0x20000);
        w.poke<int32_t>(World::me+0x20000+ac6::revive::off::Data_Hp,7000+n);w.poke<int32_t>(World::me+0x20000+ac6::revive::off::Data_MaxHp,11510);
        w.poke(World::own+cp::Paint::kAt,colours(n+1).raw);
        squad.paints([this]{return cp::Paint::own(w);});
        squad.shared.push_back([this](Id from,std::span<const uint8_t> b){(void)ahead.hear(from,b);});
        squad.shared.push_back([this](Id from,std::span<const uint8_t> b){
            const int takers=int(news.hear(from,b))+int(help.hear(from,b,ticks))+int(strain.hear(from,b,ticks))+int(ap.hear(from,b,ticks));
            CHECK(takers<=1);                                  // no packet is for two of them
            heard[b[0]]+=unsigned(takers);
        });
        squad.shared.push_back([this](Id from,std::span<const uint8_t> b){(void)skips.hear(from,from==squad.leader(),b);});
        squad.shared.push_back([this](Id from,std::span<const uint8_t> b){(void)wait.hear(from,b);});
        acs.onGameThread();
    }
    ~Cabin(){acs.end();}
    ac6::mem::Vec3 spot() const {return {100.f+40*number,5,50};}
    void go(int32_t mission){facts={mission,facts.load+1,mission!=kGarage};}
    void begin(int32_t mission){go(mission);facts.running=false;ended=film.ended;over=start=0;}
    uintptr_t ac(Id id) const {return acs.character(id);}
    void step(uint64_t ms){
        const bool out=facts.mission!=kGarage;
        news.step(facts,ms);news.keep(squad.others());
        if(const auto b=news.packet()) for(const Id id:squad.others()) (void)squad.toss(id,*b);
        for(const auto& x:news.said()) words.push_back(x);
        enemies(ms);
        const auto seen=ac6::coopskip::look(film);const auto all=squad.others();
        const auto want=skips.step({facts.mission,facts.load,!out,squad.self(),squad.leader(),all,button},seen,ms);
        (void)grip.step(film,seen,want);notes+=want.note;
        if(const auto b=skips.packet()) for(const Id id:all) (void)squad.toss(id,*b);
        film.update(11,button);
        if(out && !facts.running && film.ended>ended){facts.running=true;over=ms;}
        wait.step({facts.mission,facts.load,true,facts.running,!film.number,film.number!=0,0},all,[this](Id id)->std::optional<ac6::coopwait::Told>{
            const auto f=news.of(id);
            return f?std::optional(ac6::coopwait::Told{f->mission,f->load,f->running,f->outcome==ac6::progress::Outcome::succeeded}):std::nullopt;
        },ms);
        if(const auto b=wait.packet()) for(const Id id:all) (void)squad.toss(id,*b);
        for(const auto& x:wait.said()) lines.push_back(ac6::coopwait::line(x,[](uint64_t id){return id;}));
        if(over && !start && !wait.waits()) start=ms;
        const auto at=spot();
        ahead.step({squad.self(),facts.mission,out?9990:0,1,-1,facts.load,out,false,false,true,ac6::catchup::Vec3{at.x,at.y,at.z}},ms,[this](int k){return std::count(through.begin(),through.end(),k)!=0;});
        ahead.keep(squad.others());
        if(const auto b=ahead.packet()) for(const Id id:squad.others()) (void)squad.toss(id,*b);
        flight.step(true,facts.load,facts.mission);
        squad.radio(radio,out?facts.mission:0);
        acs.work();w.update();
        for(;known<w.count;++known){const auto c=Game::first+known*0x100000ull;w.ac(c,5,cp::rva::AiControllerVt);made[c]=w.worn();
            w.poke<int32_t>(c+0x20000+ac6::revive::off::Data_MaxHp,11510);}   // of its parts; the stand-in gives every AC 470
        const bool press=out && ms/11%23==uint64_t(number);pressed+=press;
        World::real(w.bodies.at(World::me)->request.data()+cp::off::Req_Now+8)=press?kPress:0;
        for(const Id id:squad.others()) if(const auto c=ac(id)){
            w.think(c);
            const auto now=cp::intent(w,c)->request[1];auto& [n,last]=told[c];n+=now && !last;last=now;
        }
    }
};
struct Party {
    steamside::Table t;
    std::vector<std::unique_ptr<Cabin>> pc;
    explicit Party(unsigned n):t(n){
        for(unsigned i=0;i<n;++i) t[i].ac=ac6::steamsquad::gearOf(variant(int(i)).id);
        t.gather();
        CHECK(t[0].mission(7970));t.run(60);
        for(unsigned i=0;i<n;++i) pc.push_back(std::make_unique<Cabin>(*t[i].squad,int(i)));
    }
    static Id id(size_t i){return steamside::kFirst+i;}
    void run(uint64_t ms){for(const auto end=t.ms+ms;t.ms<end;){t.frame();ticks=t.ms;for(auto& p:pc) p->step(ticks);}}
};
ac6::mem::Vec3 placeOf(const World& w,uintptr_t c){return w.peek<ac6::mem::Vec3>(c+0x30000+ac6::mem::off::Phys_Position);}

// Only the host skips a cutscene, and then it is over on every PC; without the host everybody skips for oneself.
void films(unsigned n){
    Party r(n);auto& pc=r.pc;
    r.run(4000);r.t.allReady();r.run(4500);
    for(auto& p:pc) CHECK(p->squad.crew()==n);
    for(auto& p:pc) p->go(kTest);
    r.run(8000);
    CHECK(pc[0]->squad.leader()==pc[0]->squad.self());
    for(auto& p:pc) p->film.play(20200010,90000);
    pc[n-1]->button=true;r.run(5000);pc[n-1]->button=false;
    for(auto& p:pc) CHECK(p->film.number==20200010);
    CHECK(pc[n-1]->notes>20 && !pc[0]->notes);
    pc[0]->button=true;r.run(3000);pc[0]->button=false;
    for(auto& p:pc) CHECK(!p->film.number && p->film.last=="skipped");
    for(auto& p:pc) p->film.play(20200020,90000);
    r.run(2000);
    for(unsigned i=1;i<n;++i) CHECK(pc[i]->film.shut());
    CHECK(r.t[0].press(ac6::coopnative::Row::Leave));r.run(3000);
    for(unsigned i=1;i<n;++i) CHECK(!pc[i]->film.shut() && pc[i]->film.number);
    for(unsigned i=1;i<n;++i){pc[i]->button=true;r.run(2000);for(unsigned k=1;k<n;++k) CHECK((pc[k]->film.number==0)==(k<=i));}
    for(auto& p:pc){p->squad.shared.clear();p->squad.paints({});}
}

// The start of a mission (BACKLOG 203), over the real lobby and beside the rule of the films: the PC of a friend needs 19 s more until its
// film begins, as on 12-26; then the host's does; then somebody leaves while the others wait for him.
void begin(unsigned n){
    Party r(n);auto& pc=r.pc;
    r.run(4000);r.t.allReady();r.run(4500);
    for(auto& p:pc) CHECK(p->squad.crew()==n);
    const auto play=[&](unsigned late,uint64_t by){
        for(auto& p:pc) p->begin(kTest);
        r.run(4000);
        for(auto& p:pc) CHECK(p->wait.waits());
        for(unsigned i=0;i<n;++i) if(i!=late) pc[i]->film.play(20200010,40000);
        r.run(by);
        pc[late]->film.play(20200010,40000);
    };
    const auto together=[&]{
        uint64_t last=0;
        for(auto& p:pc){CHECK(p->over && p->start);last=std::max(last,p->over);}
        for(auto& p:pc) CHECK(p->start>=last && p->start<last+400);
        return last;
    };
    play(n-1,19000);r.run(40000);
    const auto last=together();
    CHECK(pc[n-1]->over==last && last>pc[0]->over && last-pc[0]->over<5000);         // his ends soon after the host's, as before (coop_skip.hpp)
    for(auto& p:pc) CHECK(p->lines.size()>=2 && p->lines.front().starts_with("begun mission=9100") && p->lines.back().find("all there")!=std::string::npos);
    for(auto& p:pc) p->go(kGarage);
    r.run(3000);
    for(auto& p:pc) CHECK(!p->wait.waits());
    play(0,19000);r.run(45000);
    CHECK(together()==pc[0]->over && pc[0]->over-pc[1]->over>=18500);
    for(auto& p:pc) p->go(kGarage);
    r.run(3000);
    if(n>2){
        play(n-1,50000);                                       // his film has only just begun when theirs has been over for some seconds
        for(unsigned i=0;i+1<n;++i) CHECK(pc[i]->over && pc[i]->wait.waits());
        CHECK(r.t[n-1].press(ac6::coopnative::Row::Leave));r.run(3000);
        for(unsigned i=0;i+1<n;++i) CHECK(pc[i]->start && pc[i]->start-pc[i]->over<25000 && pc[i]->lines.back().find("all there")!=std::string::npos);
    }
    for(auto& p:pc){p->squad.shared.clear();p->squad.paints({});}
}

void sortie(unsigned n){
    Party r(n);auto& pc=r.pc;
    r.run(4000);
    for(auto& p:pc) CHECK(!p->w.count && p->flight.flyingWith().empty() && p->words.empty());
    // Everybody has gone into an AC TEST of its own: nobody sees the AC of somebody else.
    for(unsigned i=0;i<n;++i) r.t[i].at=ac6::coopsortie::Where::Away;
    for(auto& p:pc) p->go(kTest);
    r.run(6000);
    for(auto& p:pc) CHECK(!p->w.count && p->flight.flyingWith().empty() && p->squad.nearby(kTest).empty() && p->squad.members().size()==n-1);
    for(auto& p:pc) p->go(kGarage);
    for(unsigned i=0;i<n;++i) r.t[i].at=ac6::coopsortie::Where::Garage;
    r.run(1500);r.t.allReady();r.run(4500);
    for(auto& p:pc) CHECK(p->squad.crew()==n);
    for(auto& p:pc) p->go(kTest);
    r.run(20000);
    std::vector<std::vector<unsigned>> before(n,std::vector<unsigned>(n));std::vector<unsigned> was(n);
    for(size_t a=0;a<n;++a){was[a]=pc[a]->pressed;for(size_t b=0;b<n;++b) if(a!=b) before[a][b]=pc[a]->told[pc[a]->ac(r.id(b))].first;}
    r.run(12000);
    for(size_t a=0;a<n;++a){
        auto& me=*pc[a];
        CHECK(me.w.count==n-1 && me.flight.flyingWith().size()==n-1 && me.acs.company()==n-1);
        for(size_t b=0;b<n;++b) if(a!=b){
            const auto c=me.ac(r.id(b));CHECK(c && me.made.at(c)==variant(int(b)));
            // Where it is on its own PC, with its AP and its colours; and it does what its pilot does.
            const auto p=placeOf(me.w,c),want=pc[b]->spot();
            CHECK(std::abs(p.x-want.x)<.5f && std::abs(p.z-want.z)<.5f);
            CHECK(me.w.peek<int32_t>(c+0x20000+ac6::revive::off::Data_Hp)==7000+int(b));
            CHECK(me.w.painted(c)==colours(int(b)+1));
            const int done=int(me.told[c].first-before[a][b]),did=int(pc[b]->pressed-was[b]);
            if(std::abs(done-did)>2) std::fprintf(stderr,"%zu sees %zu: %d of %d\n",a,b,done,did);
            CHECK(did>40 && std::abs(done-did)<=2);
        }
        CHECK(me.squad.deaf().empty() && me.squad.nearby(kTest).size()==n-1);
    }
    // The second one shoots alone: its AP counts for all, its strain in part (friendPart), its hit for every script. Every fifth
    // packet is lost here; what was in it comes again half a second later.
    for(auto& p:pc) p->theirs={};
    pc[1]->left-=300;pc[1]->mine={100,40};CHECK(pc[1]->help.hit(500,77,true,ticks));
    std::vector<char> hit(n);unsigned took=0;
    const int quick=int(std::lround(100*ac6::coopfoes::friendPart(2))),lasting=int(std::lround(40*ac6::coopfoes::friendPart(2)));CHECK(quick>0 && lasting>0);
    for(bool all=false;!all && took<2000;took+=50){
        r.run(50);all=true;
        for(size_t a=0;a<n;++a){
            const auto& me=*pc[a];
            if(pc[a]->help.hit(500,77,false,ticks)) hit[a]=1;
            all=all && me.left==100000-300 && me.theirs.quick==(a==1?0:quick) && me.theirs.lasting==(a==1?0:lasting) && (hit[a]!=0)==(a!=1);
        }
    }
    std::printf("%u PCs: one's hits are known to all after %u ms\n",n,took);std::fflush(stdout);
    for(size_t a=0;a<n;++a){
        auto& me=*pc[a];
        CHECK(me.left==100000-300);
        CHECK(me.theirs.quick==(a==1?0:quick) && me.theirs.lasting==(a==1?0:lasting));
        CHECK((hit[a]!=0)==(a!=1));                            // the own hit is the game's to know
        CHECK(!me.help.hit(500,78,false,ticks) && !me.fellWith);
        for(const uint8_t kind:{0x51,0x54,0x56,0x58}) CHECK(me.heard[kind]>0 || (a==1 && (kind==0x51 || kind==0x58)));  // of hits only from who has hit
    }
    r.run(3000);for(size_t a=0;a<n;++a) CHECK(!pc[a]->help.hit(500,77,false,ticks) && pc[a]->theirs.quick==(a==1?0:quick));
    // Its gauge is full: it staggers for everybody, once.
    pc[1]->falls=true;r.run(4000);
    for(size_t a=0;a<n;++a) CHECK(pc[a]->fellWith==unsigned(a!=1) && pc[a]->strain.staggers(Cabin::foe)==1);
    // One switches the radio off: the others do not send to it.
    pc[1]->radio=false;r.run(1500);
    CHECK(pc[0]->squad.deaf()==std::vector<Id>{r.id(1)} && pc[1]->squad.deaf().empty());
    // One is through with a way of the mission: all the others are asked to go on, and nobody else is once they have.
    for(auto& p:pc) CHECK(p->ahead.wanted().second.empty());
    pc[0]->through={2300};r.run(1500);
    for(size_t a=0;a<n;++a) CHECK(pc[a]->ahead.wanted().second.size()==size_t(a!=0) && (!a || (pc[a]->ahead.wanted().first==9990 && pc[a]->ahead.wanted().second[0].event==2300)));
    for(auto& p:pc) p->through={2300};
    r.run(1500);for(auto& p:pc) CHECK(p->ahead.wanted().second.empty() && p->ahead.doneHere()==1);
    // One has won: everybody hears it once, and after a while it is time to end it here, too.
    pc[1]->facts.outcome=ac6::progress::Outcome::succeeded;r.run(3000);
    CHECK(!pc[0]->news.won());r.run(4000);CHECK(pc[0]->news.won() && !pc[1]->news.won());
    using Word=ac6::coopnews::Word;
    for(size_t a=0;a<n;++a) CHECK(std::count(pc[a]->words.begin(),pc[a]->words.end(),Word{r.id(1),Word::What::succeeded,kTest})==int(a!=1));
    // Who is back in the garage flies with nobody; the others keep their squad.
    pc[1]->go(kGarage);r.run(1000);CHECK(pc[1]->flight.flyingWith().empty());
    const auto gone=pc[0]->ac(r.id(1));CHECK(gone && r.t[1].press(ac6::coopnative::Row::Leave));r.run(9000);
    CHECK(!pc[0]->ac(r.id(1)) && std::count(pc[0]->w.removed.begin(),pc[0]->w.removed.end(),gone)==1 && pc[0]->flight.flyingWith().size()==n-2);
    for(auto& p:pc){p->squad.shared.clear();p->squad.paints({});}
}
// How many can fight (coop_fighters.hpp), joined as addon.cpp joins it.
void fighting(unsigned n){
    Party r(n);auto& pc=r.pc;
    std::vector<ac6::coopfighters::Fighters> able(n);std::vector<char> down(n),plays(n);
    for(unsigned i=0;i<n;++i) pc[i]->squad.shared.push_back([&,i](Id from,std::span<const uint8_t> b){(void)able[i].hear(from,from==pc[i]->squad.leader(),b);});
    const auto run=[&](uint64_t ms){
        for(const auto end=r.t.ms+ms;r.t.ms<end;){
            r.run(1);                                          // one frame
            for(unsigned i=0;i<n;++i){
                auto& s=pc[i]->squad;const auto others=s.others();const auto& f=pc[i]->facts;
                able[i].step({f.mission==kGarage?0:f.mission,f.load,plays[i]!=0,down[i]!=0,s.leader()==s.self()},others,r.t.ms);
                if(const auto b=able[i].packet()) for(const Id id:others) (void)s.toss(id,*b);
            }
        }
    };
    const auto all=[&](unsigned want,size_t but=9){for(size_t i=0;i<n;++i) if(i!=but && able[i].total()!=want) return false;return true;};
    run(1500);r.t.allReady();run(4500);for(auto& p:pc) CHECK(p->squad.crew()==n);CHECK(all(0));
    for(auto& p:pc) p->go(kTest);
    run(2000);CHECK(all(0));
    for(unsigned i=0;i<n;++i){plays[i]=1;run(300);CHECK(all(i+1));}
    down[1]=1;run(300);CHECK(all(n-1));down[0]=1;run(300);CHECK(all(n-2));
    down[1]=0;run(300);CHECK(all(n-1));down[0]=0;run(300);CHECK(all(n));
    // One goes back to the garage and leaves; then the host does, and everybody is alone.
    pc[1]->go(kGarage);plays[1]=0;run(300);CHECK(all(n-1,1) && !able[1].total());
    CHECK(r.t[1].press(ac6::coopnative::Row::Leave));run(1500);CHECK(all(n-1,1));
    pc[0]->go(kGarage);plays[0]=0;run(300);for(unsigned i=2;i<n;++i) CHECK(able[i].total()==n-2);
    CHECK(r.t[0].press(ac6::coopnative::Row::Leave));run(3000);for(unsigned i=2;i<n;++i) CHECK(able[i].total()==1);
    for(auto& p:pc){p->squad.shared.clear();p->squad.paints({});}
}
}  // namespace

int main(){
    for(unsigned n=2;n<=4;++n){films(n);begin(n);}
    for(unsigned n=2;n<=4;++n){sortie(n);fighting(n);}
    std::puts("two pcs: squad, parts, colours, movement, presses, AP, radio, news and leaving over the stand-in Steam ok");
}
