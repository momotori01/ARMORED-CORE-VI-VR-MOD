// The story on the PCs of a squad (BACKLOG 59): fake games whose missions ask their question, keep their turn and
// write the clear by the rules read from the running one, over a line that loses things. And the way home of a guest
// whose host is gone (coop_home.hpp).
#include "coop_home.hpp"
#include "coop_mission_news.hpp"
#include "coop_story.hpp"
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <random>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"story line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
namespace {
using namespace ac6;
using namespace ac6::coopstory;
using coopnews::Outcome;using coopnews::MissionFinish;
constexpr int kGarage=progress::garage;

struct Memory final:mem::Memory {
    static constexpr uintptr_t image=0x140000000ull,manager=0x20000000,head=0x20001000,data=0x20010000,game=0x21000000,menus=0x22000000,windows=0x22001000,shared=0x22002000,player=0x23000000,screen=0x23001000;
    mutable std::map<uintptr_t,std::vector<uint8_t>> parts;
    mutable int writes{};
    std::vector<uint32_t> keys;
    uint8_t* at(uintptr_t a,size_t n)const{auto i=parts.upper_bound(a);if(i==parts.begin())return nullptr;--i;return a+n>i->first+i->second.size()?nullptr:i->second.data()+(a-i->first);}
    bool read(uintptr_t a,void* o,size_t n)const noexcept override{const auto p=at(a,n);if(!p)return false;std::memcpy(o,p,n);return true;}
    bool write(uintptr_t a,const void* i,size_t n)const noexcept override{const auto p=at(a,n);if(!p)return false;++writes;std::memcpy(p,i,n);return true;}
    uintptr_t base()const noexcept override{return image;}
    template<class T>void poke(uintptr_t a,T v){const auto p=at(a,sizeof v);CHECK(p);std::memcpy(p,&v,sizeof v);}
    template<class T>T peek(uintptr_t a)const{T v;const auto p=at(a,sizeof v);CHECK(p);std::memcpy(&v,p,sizeof v);return v;}
    Memory(){
        parts[image+progress::rva::EventFlagMan].resize(8);parts[image+coopsortie::rva::GameMan].resize(8);parts[image+Question::kMenus].resize(8);parts[image+Question::kOpenKind].resize(4);parts[image+coophome::Way::kGameData].resize(8);parts[image+coophome::Way::kScreen].resize(8);
        parts[manager].resize(0x100);parts[game].resize(0x1000);parts[menus].resize(0x100);parts[windows].resize(0x400);parts[shared].resize(0x400);parts[player].resize(0x100);
        poke(image+coophome::Way::kGameData,uint64_t(player));poke(image+coophome::Way::kScreen,uint64_t(screen));poke(player+0x88,kGarage);poke(game+coopsortie::off::Game_Request,-1);
        poke(image+progress::rva::EventFlagMan,uint64_t(manager));poke(image+coopsortie::rva::GameMan,uint64_t(game));poke(image+Question::kMenus,uint64_t(menus));
        poke(menus+0x18,uint64_t(windows));poke(windows+8,uint64_t(shared));
        // The groups of the flags as a tree that leans to one side: 5 and 8, and those of the scripts, 999 for the rest of the missions.
        keys={5,8};for(const int s:{150,350,460,880,999})for(const int n:{2000,5000})keys.push_back(progress::flagOf(s,n)/1000);
        parts[head].resize(0x40);parts[data].resize(125*keys.size());
        poke(manager+0x1C,1000u);poke(manager+0x20,125u);poke(manager+0x24,uint32_t(keys.size()));poke(manager+0x28,uint64_t(data));poke(manager+0x38,uint64_t(head));
        poke(head+0x19,uint8_t(1));poke(head+8,uint64_t(head+0x1000));
        for(size_t i=0;i<keys.size();++i){
            const auto n=head+0x1000*(i+1);parts[n].resize(0x40);
            poke(n,uint64_t(head));poke(n+0x10,uint64_t(i+1<keys.size()?n+0x1000:head));poke(n+0x20,keys[i]);poke(n+0x28,1u);poke(n+0x30,uint32_t(i));
        }
    }
    bool flag(uint32_t id)const{const auto f=progress::Flags::open(*this);const auto v=f?f->get(*this,id):std::nullopt;CHECK(v);return *v;}
    void set(uint32_t id,bool on){CHECK(coopnews::putFlag(*this,id,on));}
    uint8_t replay()const{return peek<uint8_t>(game+coopsortie::off::Game_Replay);}
};

// One PC with its game.
struct Pc {
    Memory g;progress::State s;Story story;MissionFinish finish;
    bool host{},dropped{};int lag{};                           // dropped: the host's own way to Steam is broken
    // lag: how much later everything comes in this one's world
    // What the pilot does in this mission.
    int press{};uint64_t pressAfter{1000};uint64_t asksAt{5000},wonAt{20000},loads{2000};
    uint64_t began{},asked{},ended{};int phase{};
    int clears{};bool stuck{};
    coophome::Watch watch;coophome::Errand errand;coopnews::MissionNews news;
    int asked_{};uint64_t homeAt{};bool deaf{};bool out{true}; // asked_: how often the game was asked for the garage. deaf: and does nothing
    bool parted{};bool way{true};                              // way: the event that nobody is asked for happens here, on the way of 2100 and 5050
    int event(int n)const{const auto* f=fork(s.mission);return f?int(progress::flagOf(f->script,n)):0;}
    bool done(int n)const{return g.flag(uint32_t(event(n)));}
    void sortie(int mission,bool next,uint64_t t){
        CHECK(s.mission==kGarage || s.mission==-1);
        g.poke(Memory::game+coopsortie::off::Game_Replay,uint8_t(next?0:1));s.loaded=s.running=false;s.mission=mission;s.script=fork(mission)?fork(mission)->script:999;s.outcome=Outcome::open;asked_=0;parted=false;homeAt=0;g.poke(Memory::game+coopsortie::off::Game_Mission,mission);began=t;phase=1;ended=0;asked=0;stuck=false;
        for(const auto k:g.keys)if(k>1000)for(uint32_t i=0;i<1000;++i)if(g.flag(k*1000+i))g.set(k*1000+i,false);
    }
    void story_(uint32_t id){if(!g.replay())g.set(id,true);}   // 0x140AD4DD0
    void question(uint64_t t){
        if(phase==2 && t-began>=asksAt+uint64_t(lag)){phase=3;asked=t;g.poke(Memory::image+Question::kOpenKind,15);g.poke(Memory::shared+Question::kShown,1);g.poke(Memory::windows+Question::kAnswer,-1);}
        if(phase!=3)return;
        if(press && !story.waiting() && t-asked>=pressAfter && g.peek<int>(Memory::shared+Question::kShown)){g.poke(Memory::windows+Question::kAnswer,press);g.poke(Memory::shared+Question::kShown,0);}
    }
    void script(){
        if(phase==3 && !g.peek<int>(Memory::shared+Question::kShown))if(const int a=g.peek<int>(Memory::windows+Question::kAnswer);a==1 || a==2){
            phase=4;g.poke(Memory::image+Question::kOpenKind,0);
            if(s.mission==2170)g.set(uint32_t(event(a==1?2927:2923)),true);else g.set(uint32_t(event(a==1?2800:2801)),true);
        }
    }
    void end(){                                                // the first things after a success
        if(s.mission==2170){
            if(done(2923) || done(2928))story_(8103);else if(done(2927))story_(8104);else{stuck=true;return;}
        }
        else if(s.mission==2020)story_(done(2801)?8101:8102);
        else if(s.mission==2100 && done(2301))story_(8021);
        stuck=false;if(!g.replay())++clears;
        s.outcome=Outcome::succeeded;g.set(progress::flagOf(s.script,progress::common::won),true);
    }
    void quit(){s.running=false;s.mission=kGarage;s.loaded=true;++s.load;phase=0;ended=0;homeAt=0;g.poke(Memory::game+coopsortie::off::Game_Request,-1);g.poke(Memory::image+Question::kOpenKind,0);g.poke(Memory::shared+Question::kShown,0);}
    // The mission from the beginning, in another world.
    void again(uint64_t t){
        for(const auto k:g.keys)if(k>1000)for(uint32_t i=0;i<1000;++i)if(g.flag(k*1000+i))g.set(k*1000+i,false);
        s.loaded=s.running=false;s.outcome=Outcome::open;s.start=progress::Start::again;began=t;phase=1;ended=0;asked=0;stuck=false;g.poke(Memory::image+Question::kOpenKind,0);g.poke(Memory::shared+Question::kShown,0);
    }
    // The game's own "give up": the garage is asked for, and the world goes a moment later.
    void giveUp(uint64_t t){++asked_;if(!deaf){g.poke(Memory::game+coopsortie::off::Game_Request,kGarage);homeAt=t+300;}}
    void frame(uint64_t t,const coophome::Host& h,bool friendWon,bool cut=false){
        const bool asks=s.mission==2020 || s.mission==2170;
        if(s.mission>0 && s.mission!=kGarage){
            if(phase==1 && t-began>=loads){phase=asks?2:4;s.loaded=s.running=true;s.outcome=Outcome::open;++s.load;}
            if(s.running && s.outcome==Outcome::open){
                question(t);script();
                if(phase==4 && t-began>=wonAt+uint64_t(lag)){if(way && s.mission==5050){g.set(uint32_t(event(2112)),true);story_(8020);}if(way && s.mission==2100)g.set(uint32_t(event(2301)),true);end();}
                else if(g.flag(5051) || stuck)end();
                if(s.outcome!=Outcome::open)ended=t;
            }
            if(homeAt && s.outcome==Outcome::open)s.outcome=Outcome::abandoned;
            if(homeAt?t>=homeAt:ended && t-ended>=6000)quit();
        }
        // As followHost() of addon.cpp joins them.
        story.step(g,s,out && s.mission>0 && s.mission!=kGarage,host && !dropped,t,news.ended(),cut);
        if(const auto y=errand.reply();y!=coophome::Errand::Reply::none){watch.went(y!=coophome::Errand::Reply::refused,t);parted|=y==coophome::Errand::Reply::taken && watch.parts();}
        watch.step(s,out && s.mission>0 && s.mission!=kGarage && !story.leads(),h,t);
        if(watch.due())errand.want(s.mission,s.script);else errand.drop();
        if(s.running)errand.work(g,true,[&]{giveUp(t);});
        (void)finish.step(g,s,friendWon,t,[&]{return story.settle(g);});
    }
    bool home()const{return s.mission==kGarage;}
};
struct Squad {
    static constexpr uint64_t kHost=77;
    std::vector<std::unique_ptr<Pc>> pc;uint64_t t=1000;double loss;std::mt19937 rng{11};
    struct Mail{uint64_t due;int to;std::vector<uint8_t> bytes;uint64_t from=kHost;};std::deque<Mail> mail;
    bool all{};                                                // the guests tell their news as well, to the host and to one another, and the host's game is ended for all, too
    static uint64_t id(size_t i){return i?100+i:kHost;}
    std::vector<uint64_t> cutAt;std::vector<bool> cut,gone,line;std::vector<bool> stands;std::vector<HostLine> hears;int hostWon{};bool forAll{true};    // gone: out of the lobby. line: Steam still has the host's PC. forAll: won by the host is won by all
    explicit Squad(int n,double l=0):loss(l){for(int i=0;i<n;++i){pc.push_back(std::make_unique<Pc>());pc.back()->host=!i;pc.back()->s.mission=kGarage;pc.back()->s.loaded=true;pc.back()->s.load=uint32_t(10*i+1);}for(auto* v:{&cut,&gone,&line})v->resize(size_t(n));cutAt.resize(size_t(n));stands.resize(size_t(n));hears.resize(size_t(n));}
    Pc& operator[](size_t i){return *pc[i];}
    void step(){
        t+=16;
        for(size_t i=0;i<pc.size();++i){
            auto& p=*pc[i];
            const bool off=cut[i] || pc[0]->dropped;
            const auto host=p.news.of(kHost);
            if(!off)stands[i]=!pc[0]->home();                  // the host's list of the lobby (SteamSquad::hostOut)
            const uint64_t quiet=off?t-cutAt[i]:t%250;
            p.frame(t,{!gone[i],quiet,line[i],host && stands[i] && coophome::along(host->mission,p.s.mission),p.news.ended() && p.story.settled()},(i || all) && forAll && p.news.won(),i && hears[i].cut(gone[i]?0:kHost,quiet,line[i],p.news));
            p.news.step(coopnews::Facts::of(p.s),t);
            if(all){
                const auto send=[&](size_t k,const std::vector<uint8_t>& b){if(k!=i && !(i?!k && cut[i]:cut[k]))mail.push_back({t+20+rng()%120,int(k),b,id(i)});};
                if(i)if(const auto b=p.news.packet())for(size_t k=0;k<pc.size();++k)send(k,*b);
                for(const auto& [to,past]:p.news.answers())for(size_t k=0;k<pc.size();++k)if(id(k)==to){send(k,past);if(const auto turn=p.story.late())send(k,*turn);}
            }
            if(i)continue;
            if(p.s.outcome==Outcome::succeeded && p.s.running && !hostWon)hostWon=p.s.mission;
            const auto toss=[&](const std::optional<std::vector<uint8_t>>& b){if(b)for(size_t k=1;k<pc.size();++k)if(!cut[k] && !p.dropped && std::uniform_real_distribution<>()(rng)>=loss)mail.push_back({t+20+rng()%120,int(k),*b});};
            toss(p.story.packet());if(const auto b=p.news.packet();!p.home())toss(b);   // from the garage no news of a mission
        }
        for(size_t k=0;k<mail.size();)if(mail[k].due<=t){auto& p=(*this)[size_t(mail[k].to)];CHECK(mail[k].bytes[0]==kTurn?p.story.hear(mail[k].bytes):p.news.hear(mail[k].from,mail[k].bytes));mail.erase(mail.begin()+ptrdiff_t(k));}else ++k;
    }
    void run(uint64_t ms){for(const auto e=t+ms;t<e;)step();}
    void off(size_t i,bool on=true){cut[i]=on;cutAt[i]=t;}
    // Until the guest is home, and how long that took.
    uint64_t gives(size_t i,uint64_t most=80000){const auto from=t;while(t<from+most && !pc[i]->home())step();CHECK(pc[i]->home());return t-from;}
    void go(int mission,std::vector<bool> next){hostWon=0;for(size_t i=0;i<pc.size();++i)(*this)[i].sortie(mission,next[i],t);}
    void home(uint64_t most=90000){for(const auto e=t+most;t<e;){step();bool all=true;for(auto& p:pc)all&=p->home();if(all){run(500);return;}}const bool everybodyHome=false;CHECK(everybodyHome);}
};
bool same(Pc& a,Pc& b,std::initializer_list<uint32_t> flags){for(const auto f:flags)if(a.g.flag(f)!=b.g.flag(f))return false;return true;}
constexpr std::initializer_list<uint32_t> kAll{8020,8021,8101,8102,8103,8104};
bool none(Pc& a){for(const auto f:kAll)if(a.g.flag(f))return false;return true;}
bool clean(Pc& a){return !a.g.flag(5051) && a.home();}

// Everybody's next mission, one for whom it is locked: the host's answer is everybody's.
void answers(double loss){
    for(const int mission:{2020,2170})for(const int a:{1,2})for(const int lag:{-3000,0,4000,30000}){
        Squad q(4,loss);q[0].press=a;for(size_t i=1;i<4;++i){q[i].lag=int(i)==3?0:lag;q[i].press=3-a;}
        q.go(mission,{true,true,true,false});
        q.run(6000);if(lag<0)CHECK(q[1].story.waiting() && q[1].phase==3);
        // Long before the end every guest who has been asked has the answer, not only when the mission is ended for all.
        q.run(6000);for(size_t i=1;i<4;++i)if(q[i].lag<=4000)CHECK(q[i].story.answered==1 && q[i].phase==4 && q[i].done(mission==2020?2800:2927)==(a==1));
        q.home();
        CHECK(q[0].clears==1 && !none(q[0]));
        for(const size_t i:{1,2})CHECK(q[i].clears==1 && same(q[0],q[i],kAll) && clean(q[i]) && !q[i].story.waiting());
        CHECK(!q[3].clears && none(q[3]) && clean(q[3]) && q[3].g.replay()==1);  // not open yet: nothing is kept
        CHECK(q[0].g.flag(mission==2020?(a==1?8102:8101):(a==1?8104:8103)));
        // Once more, with the other answer, in the same run of the game: nothing of the last one is left.
        for(auto& p:q.pc)for(const auto f:kAll)p->g.set(f,false);
        q[0].press=3-a;q.go(mission,{false,true,false,true});q.home();
        CHECK(none(q[0]) && none(q[2]) && q[1].g.flag(mission==2020?(a==2?8102:8101):(a==2?8104:8103)) && same(q[1],q[3],kAll) && q[3].clears==1);
    }
}
// The guest was quicker, before anything of the host could stop it, and took the other way: at the end it is the host's.
void quicker(){
    for(const int mission:{2020,2170}){
        Squad q(2);q[0].press=2;q[1].press=1;q[1].lag=8000;q.go(mission,{true,true});
        q.run(4000);q[1].phase=4;q[1].g.set(uint32_t(q[1].event(mission==2020?2800:2927)),true);     // answered already
        q.home();CHECK(q[1].clears==1 && same(q[0],q[1],kAll) && clean(q[1]));
    }
}
// The other two turns, which nobody is asked for.
void silent(){
    for(const bool next:{true,false}){
        Squad q(2);q[1].lag=60000;q.go(5050,{true,next});q.home();
        CHECK(q[0].g.flag(8020) && q[1].g.flag(8020)==next && q[1].clears==int(next) && clean(q[1]));
        Squad r(2);r[1].lag=60000;r.go(2100,{true,next});r.home();CHECK(r[0].g.flag(8021) && r[1].g.flag(8021)==next && r[1].clears==int(next));
    }
    Squad q(3);q[1].lag=q[2].lag=60000;q.go(4030,{true,true,false});q.home();CHECK(q[1].clears==1 && !q[2].clears && clean(q[2]) && none(q[1]));
}
// What the evenings of coop_story_evening.cpp have found (12-24).
void evenings(){
    const auto until=[](Squad& q,auto&& what){for(const auto e=q.t+60000;!what();q.step())CHECK(q.t<e);};
    // Home, and what the save would keep of the guest's sortie is not touched any more once it is won.
    const auto keeps=[&](Squad& q,size_t i){until(q,[&]{if(q[i].s.running && q[i].s.outcome==Outcome::succeeded)CHECK(!q[i].g.replay());return q[i].home();});};
    // Each one's own script ends the mission, and the event that nobody is asked for happened on one PC only: the host's turn, before the save.
    for(const int mission:{2100,5050})for(const bool theirs:{true,false})for(const bool had:{false,true}){
        const uint32_t flag=mission==2100?8021:8020;
        Squad q(3);q[0].way=theirs;q[1].way=q[2].way=!theirs;if(had)q[1].g.set(flag,true);q.go(mission,{true,true,false});q.home();
        CHECK(q[0].clears==1 && q[1].clears==1 && !q[2].clears && q[0].g.flag(flag)==theirs && !q[2].g.flag(flag) && clean(q[1]));
        CHECK(q[1].g.flag(flag)==(theirs || had));             // what was there before the sortie is not taken away
    }
    // The guest has won, and the host begins again, before it is ended for all: the guest's clear stays, and the host ends with the same turn, not asked again.
    for(const int mission:{2020,2170,2100,5050})for(const int a:{1,2})for(const bool before:{false,true}){
        Squad q(2);q.all=true;q[0].press=a;q[0].wonAt=90000;q[1].wonAt=20000;q.go(mission,{true,true});
        if(before){q.run(17800);q[0].again(q.t);q[0].press=3-a;q[0].asksAt=4000;}
        until(q,[&]{return q[1].s.outcome==Outcome::succeeded;});
        if(!before){q.run(1000);q[0].again(q.t);q[0].press=3-a;}
        keeps(q,1);q.home();
        CHECK(q[1].clears==1 && q[0].clears==1 && same(q[0],q[1],kAll) && clean(q[0]) && clean(q[1]) && q[0].story.answered==0);
        if(mission==2020 || mission==2170)CHECK(q[1].g.flag(mission==2020?(a==1?8102:8101):(a==1?8104:8103)));
    }
    // Everybody begins again, and this time the host answers otherwise, and late: nobody takes the old answer.
    for(const int mission:{2020,2170})for(const int a:{1,2}){
        Squad q(2);q.all=true;q[0].press=a;q[0].asksAt=q[1].asksAt=2100;q.go(mission,{true,true});q.run(9000);CHECK(q[1].story.answered==1);
        q[1].again(q.t);q.run(300);q[0].again(q.t);q[0].press=3-a;q[0].pressAfter=6000;q.run(3000);CHECK(q[1].phase==3 && q[1].story.waiting() && q[1].story.answered==1);
        keeps(q,1);q.home();CHECK(q[1].clears==1 && same(q[0],q[1],kAll) && q[1].g.flag(mission==2020?(a==2?8102:8101):(a==2?8104:8103)));
    }
    // The same, and the host is through before the guest's world stands: also then it is the answer of this try.
    for(const int mission:{2020,2170})for(const int a:{1,2}){
        Squad q(2);q.all=true;q[0].press=a;q[0].asksAt=q[1].asksAt=2100;q.go(mission,{true,true});q.run(9000);CHECK(q[1].story.answered==1);
        q[1].again(q.t);q[1].loads=14000;q.run(300);q[0].again(q.t);q[0].press=3-a;q[0].wonAt=6000;
        until(q,[&]{return q[0].s.outcome==Outcome::succeeded;});q.run(5500);CHECK(q[1].news.ended() && !q[1].s.loaded);
        keeps(q,1);q.home();CHECK(q[1].clears==1 && same(q[0],q[1],kAll) && clean(q[1]) && q[1].g.flag(mission==2020?(a==2?8102:8101):(a==2?8104:8103)));
    }
    // The guest's first way in is long. The host has answered, won, and is gone before that world stands: it is won there all the same.
    for(const int mission:{2020,2170,2100,5050})for(const int a:{1,2})for(const bool leaves:{false,true}){
        Squad q(2);q.all=true;q[0].press=a;q[0].asksAt=q[1].asksAt=2100;q[0].wonAt=6000;q[1].wonAt=60000;q[1].loads=14000;q.go(mission,{true,true});
        until(q,[&]{return q[0].s.outcome==Outcome::succeeded;});q.run(1500);CHECK(q[1].news.ended() && !q[1].s.loaded);q.off(1);q.gone[1]=leaves;
        until(q,[&]{return q[1].home();});CHECK(q[1].clears==1 && !q[1].asked_ && same(q[0],q[1],kAll) && clean(q[1]));
    }
    // Twice the same mission, and the second time the host's world loads long and he answers otherwise: the guest waits for that answer.
    for(const int mission:{2020,2170})for(const int a:{1,2}){
        Squad q(2);q.all=true;q[0].press=a;q.go(mission,{true,true});q.home();CHECK(q[1].clears==1 && same(q[0],q[1],kAll));
        for(auto& p:q.pc)for(const auto f:kAll)p->g.set(f,false);
        q[0].press=3-a;q[0].loads=30000;q.go(mission,{true,true});q.run(20000);CHECK(!q[0].s.loaded && q[1].phase==3 && q[1].story.waiting());
        q.home();CHECK(q[1].clears==2 && same(q[0],q[1],kAll) && q[1].g.flag(mission==2020?(a==2?8102:8101):(a==2?8104:8103)));
    }
    // The line breaks at the question, and is back when the host has answered, won, and gone home: the turn comes from the garage.
    for(const int mission:{2020,2170}){
        Squad q(2);q.all=true;q[0].press=2;q[0].wonAt=8000;q[1].wonAt=60000;q.go(mission,{true,true});q.run(5500);CHECK(q[1].story.waiting());q.off(1);
        until(q,[&]{return q[0].home();});q.run(1000);CHECK(q[1].story.waiting() && !q[1].asked_);q.off(1,false);
        const auto ms=q.gives(1);CHECK(ms<20000 && !q[1].asked_ && q[1].clears==1 && same(q[0],q[1],kAll) && clean(q[1]));
    }
    // It does not come back, and a third pilot has won meanwhile: that holds nobody at a question for ever.
    for(const int mission:{2020,2170}){
        Squad q(3);q.all=true;q[0].press=1;q[0].wonAt=q[2].wonAt=12000;q[1].wonAt=60000;q.go(mission,{true,true,true});q.run(5500);CHECK(q[1].story.waiting());q.off(1);
        until(q,[&]{return q[2].s.outcome==Outcome::succeeded;});q.run(1000);CHECK(q[1].news.ended() && !q[1].story.settled());
        const auto ms=q.gives(1);CHECK(ms<9500 && q[1].asked_==1 && q[1].parted && !q[1].clears && none(q[1]) && clean(q[1]));q.home();CHECK(q[2].clears==1 && same(q[0],q[2],kAll));
    }
}
using Phase=coophome::Watch::Phase;
// Nothing of the mission is kept, once asked for the garage, and out of the lobby.
bool gaveUp(Pc& a){return a.home() && a.asked_==1 && a.parted && !a.clears && none(a) && clean(a) && !a.g.replay();}
void lines(){
    // The host is gone in the middle of the mission: told after 5 s, home after 15 s, nothing kept. Before the first
    // shot, at the question, and after its answer. The host plays on and wins alone, a third pilot with it.
    for(const int mission:{4030,2020,2170})for(const uint64_t at:{3000,5500,9000}){
        Squad q(3);q[0].press=1;q[1].press=2;q[1].wonAt=90000;q.go(mission,{true,true,true});q.run(at);   // its own win is far off
        const bool closed=q[1].story.waiting();q.off(1);q.run(4900);
        CHECK(q[1].watch.view().phase==Phase::none && q[1].watch.holds() && !q[1].asked_);
        q.run(200);auto v=q[1].watch.view();CHECK(v.phase==Phase::lost && v.seconds==10 && !v.soon && !v.busy && v.number==1);
        q.run(5000);v=q[1].watch.view();CHECK(v.phase==Phase::lost && v.seconds==5 && !v.soon);
        q.run(2100);CHECK(q[1].watch.view().soon && !q[1].asked_ && q[1].watch.holds() && q[1].story.waiting()==(closed || (mission!=4030 && at<5000)));
        const auto ms=q.gives(1);CHECK(ms>2500 && ms<3500 && gaveUp(q[1]));
        CHECK(!q[0].home() && !q[2].home());q.home();CHECK(q[0].clears==1 && q[2].clears==1 && q[0].asked_+q[2].asked_==0 && !q[2].parted && same(q[0],q[2],kAll));
        // The next sortie is as any other.
        q[1].wonAt=20000;q.off(1,false);q.go(5050,{true,true,true});q.home();CHECK(q[1].clears==1 && !q[1].asked_ && q[1].g.flag(8020));
    }
    // Back after ten seconds, or in the last moment: as if nothing had been, and at the question the host's answer comes.
    for(const int mission:{4030,2170})for(const uint64_t ms:{1500,4000,10000,14900}){
        Squad q(2);q[0].press=1;q[0].asksAt=q[1].asksAt=3000;q[0].pressAfter=20000;q[0].wonAt=q[1].wonAt=50000;q.go(mission,{true,true});q.run(9000);
        CHECK(q[1].story.waiting()==(mission==2170));q.off(1);q.run(ms);CHECK(q[1].watch.holds());q.off(1,false);q.run(100);
        CHECK(!q[1].watch.holds() && q[1].watch.view().phase==(ms>5000?Phase::back:Phase::none));q.run(3000);CHECK(q[1].watch.view().phase==Phase::none);
        q.home();CHECK(q[1].clears==1 && !q[1].asked_ && !q[1].parted && same(q[0],q[1],kAll) && q[1].story.answered==unsigned(mission==2170));
    }
    // The host gives up while the line is dead, and is home before it is back: nobody stays out there without it.
    for(const int mission:{4030,2020,5050})for(const uint64_t ms:{6000,12000}){
        Squad q(2);q[0].press=1;q[0].wonAt=q[1].wonAt=200000;q.go(mission,{true,true});q.run(9000);q.off(1);q.run(1000);q[0].giveUp(q.t);q.run(ms-1000);CHECK(q[0].home() && q[1].s.running && !q[1].asked_);
        q.off(1,false);const auto t=q.gives(1);CHECK(t>5000 && t<8000 && q[1].asked_==1 && !q[1].parted && !q[1].clears && none(q[1]) && clean(q[1]));
    }
    // The line breaks just before the end, and nobody was asked for the turn: the host's last word is that it has not happened
    // yet. It has here, and there as well. But where the host has won without it, that was no old word.
    for(const int mission:{2100,5050})for(const bool leaves:{false,true}){
        const uint32_t flag=mission==2100?8021:8020;
        Squad q(2);q.go(mission,{true,true});q.run(19000);q.off(1);q.gone[1]=leaves;q.home();CHECK(q[1].clears==1 && q[0].g.flag(flag) && q[1].g.flag(flag) && !q[1].asked_ && clean(q[1]));
        Squad r(2);r[0].way=false;r.go(mission,{true,true});while(!r.hostWon)r.step();r.run(400);r.off(1);r.gone[1]=leaves;r.home();CHECK(r[1].clears==1 && !r[0].g.flag(flag) && !r[1].g.flag(flag) && clean(r[1]));
        // It has lost, and says nothing while it loads again: that is no dead line.
        Squad l(2);l.all=true;l[0].way=false;l[0].wonAt=60000;l[0].loads=11000;l.go(mission,{true,true});l.run(15500);l[0].s.outcome=Outcome::failed;l.run(1500);l[0].again(l.t);if(leaves)l.run(300);l.off(1);l.line[1]=true;   // its last news: lost, or already that no mission runs
        while(!l[1].home())l.step();CHECK(!l[0].s.loaded && l[1].clears==1 && !l[1].g.flag(flag));l.off(1,false);l.line[1]=false;l.home();CHECK(l[0].clears==1 && !l[0].g.flag(flag) && clean(l[1]));
    }
    // Every silence begins to count anew.
    {Squad q(2);q[0].wonAt=q[1].wonAt=90000;q.go(4030,{true,true});q.run(4000);for(int i=0;i<4;++i){q.off(1);q.run(12000);q.off(1,false);q.run(300);}CHECK(q[1].s.running && !q[1].asked_ && q[1].watch.view().number==4);}
    // Right after the end is decided: it takes its course, and the clear is kept. After the own win, and after a win of
    // the host that this guest's own script has not seen yet, also when the host has left the lobby.
    for(const int mission:{4030,2170,5050})for(const int lag:{0,1500,40000})for(const bool leaves:{false,true}){
        Squad q(3);q[0].press=1;q[1].lag=lag;q[2].lag=lag;q.go(mission,{true,true,false});
        while(!q.hostWon)q.step();
        if(!lag){CHECK(q[1].s.outcome==Outcome::succeeded || mission!=4030);}
        q.run(400);for(const size_t i:{1,2}){q.off(i);q.gone[i]=leaves;}q.home();
        CHECK(q[1].clears==1 && !q[2].clears && q[2].g.replay()==1 && same(q[0],q[1],kAll) && none(q[2]));
        for(const size_t i:{1,2})CHECK(!q[i].asked_ && !q[i].parted && clean(q[i]) && q[i].watch.view().phase==Phase::none);
    }
    // The host wins, and goes home; its win is not everybody's (AC6VR_COOP_FINISH=0). A guest who needs two minutes and a
    // half more goes on alone, and keeps what it wins then. Also one who loads just when the host's win is told.
    for(const int mission:{4030,2170,5050}){
        Squad q(3);q.forAll=false;q[0].press=1;q[1].lag=150000;q[1].asksAt=0;q[2].lag=40000;q[2].asksAt=0;if(mission==2170)q[1].lag=q[2].lag=0,q[1].wonAt=170000,q[2].wonAt=60000;
        q.go(mission,{true,true,true});q.run(19000);
        q[2].s.running=q[2].s.loaded=false;while(!q.hostWon)q.step();q.run(5000);q[2].s.running=q[2].s.loaded=true;++q[2].s.load;
        q.home(200000);
        for(const size_t i:{1,2})CHECK(q[i].clears==1 && !q[i].asked_ && !q[i].parted && same(q[0],q[i],kAll) && clean(q[i]));
    }
    // Lost: decided as well. The way back is the normal one.
    {Squad q(2);q.go(4030,{true,true});q.run(5000);q[1].s.outcome=Outcome::failed;q.off(1);q.run(30000);CHECK(!q[1].asked_ && !q[1].watch.holds() && q[1].s.running);}
    // The host gives the mission up, or goes home after a defeat: so does the guest, 5 s after it was told; the lobby stays.
    for(const int lag:{-1000,0,30000}){
        Squad q(2);q[1].lag=lag;q.go(2020,{true,true});q.run(4500);q[0].quit();q.run(1200);const auto v=q[1].watch.view();CHECK(v.phase==Phase::left && v.soon && v.seconds==5);
        const auto ms=q.gives(1);CHECK(ms>4500 && ms<5500 && q[1].asked_==1 && !q[1].parted && !q[1].clears && none(q[1]) && clean(q[1]));
    }
    // It leaves the lobby in the middle: nothing to wait for.
    {Squad q(2);q[0].wonAt=q[1].wonAt=60000;q.go(4030,{true,true});q.run(5000);q.off(1);q.gone[1]=true;q.run(100);CHECK(q[1].watch.view().phase==Phase::lost && q[1].watch.view().soon);const auto ms=q.gives(1);CHECK(ms>4500 && ms<5500 && gaveUp(q[1]));}
    // Its game loads or hangs, and Steam still has it on the line: longer. Breaks the line then, it is over, but the pilot can read it.
    for(const bool breaks:{false,true}){
        Squad q(2);q[0].wonAt=q[1].wonAt=90000;q.go(4030,{true,true});q.run(5000);q.off(1);q.line[1]=true;q.run(30000);
        CHECK(!q[1].asked_ && q[1].watch.view().busy && !q[1].watch.view().soon);
        if(breaks)q.line[1]=false;const auto ms=q.gives(1);CHECK(breaks?ms>3000 && ms<3700:ms>14500 && ms<15700);CHECK(gaveUp(q[1]));
    }
    // The host's PC needs a minute to load: that is not gone. It never comes: home.
    {Squad q(2);q[0].wonAt=q[1].wonAt=150000;q.go(4030,{true,true});q[0].quit();q.run(55000);CHECK(!q[1].asked_ && q[1].watch.view().phase==Phase::none);q[0].sortie(4030,true,q.t);q.run(20000);CHECK(!q[1].asked_);
     q[0].quit();CHECK(q.gives(1)<7000);}
    {Squad q(2);q[0].wonAt=q[1].wonAt=150000;q.go(4030,{true,true});q[0].quit();const auto ms=q.gives(1,90000);CHECK(ms>64000 && ms<69000);}
    // He was seen on his way there, and gives up while the guest's world still loads: gone, and home soon after it stands.
    {Squad q(2);q[0].wonAt=q[1].wonAt=150000;q[1].loads=20000;q.go(4030,{true,true});q.run(8000);CHECK(q[0].s.running && !q[1].s.loaded);
     q[0].quit();q.run(11900);CHECK(!q[1].s.loaded && !q[1].asked_);const auto ms=q.gives(1);CHECK(ms>5900 && ms<7500 && !q[1].clears && clean(q[1]));}
    // The game does not take it: three times at most, and the pilot can still go by hand.
    {Squad q(2);q[0].wonAt=q[1].wonAt=200000;q[1].deaf=true;q.go(4030,{true,true});q.run(5000);q.off(1);q.run(60000);CHECK(q[1].s.running && q[1].asked_==3 && !q[1].parted && !q[1].watch.holds() && q[1].watch.view().hand);q[1].quit();q.run(100);CHECK(q[1].home());}
    {   // The host's own way to Steam breaks: it plays on as alone, is asked, and wins. Its guests go home.
        Squad q(3);q[0].press=2;q.go(2020,{true,true,true});q.run(3000);q[0].dropped=true;for(const size_t i:{0,1,2})q.cutAt[i]=q.t;q.home();
        CHECK(q[0].clears==1 && q[0].g.flag(8101) && !q[0].asked_ && !q[0].watch.holds() && gaveUp(q[1]) && gaveUp(q[2]));
        q[0].dropped=false;for(const auto f:kAll)q[0].g.set(f,false);q[0].press=1;q.go(2020,{true,true,true});q.home();CHECK(q[1].clears==1 && q[1].g.flag(8102) && q[0].clears==2);
    }
}
// The part by itself.
void watches(){
    using coophome::Watch;using coophome::Host;using coophome::along;
    progress::State s;s.mission=4200;s.load=3;s.loaded=s.running=true;
    CHECK(along(4030,4030) && along(4030,4200) && along(4200,4030) && along(9100,9100) && !along(kGarage,4200) && !along(9100,4200) && !along(0,4200) && !along(-1,4200));
    // In the second mission of the sortie, and the host two minutes longer in the first.
    {Watch w;for(uint64_t t=1000;t<120000;t+=16){w.step(s,true,{true,t%250,true,along(4030,s.mission),false},t);CHECK(w.view().phase==Phase::none && !w.holds() && !w.due());}}
    // This PC stood still for eight seconds: the silence of that time is its own. A real one after it is told as ever.
    // A pilot without a lobby is never held, also not after the own success.
    for(const auto how:{progress::Outcome::open,progress::Outcome::succeeded,progress::Outcome::failed}){Watch w;auto o=s;o.outcome=how;for(uint64_t t=1000;t<90000;t+=16){w.step(o,false,{},t);CHECK(!w.holds() && !w.due());}}
    // A friend has won it, and everybody leaves, or the host's program dies: held until the own end, for the host as well; not for ever.
    for(const bool guest:{true,false}){
        Watch w;uint64_t t=1000;for(;t<9000;t+=16){w.step(s,guest,{true,100,true,true,false},t);CHECK(!w.holds());}
        const auto at=t;
        for(;t<at+30000;t+=16){w.step(s,guest,{false,t-at,false,false,true},t);CHECK(w.holds()==(t-at<Watch::kEnds) && !w.due() && w.view().phase==Phase::none);}
        w.step(s,guest,{true,100,true,true,false},t);CHECK(!w.holds());w.step(s,guest,{true,100,true,true,true},t+=16);CHECK(w.holds());
        // The own end is there: held until the world goes, also when the lobby goes first.
        auto e=s;e.outcome=progress::Outcome::succeeded;w.step(e,guest,{true,100,true,true,true},t+=16);CHECK(w.holds());
        w.step(e,guest,{false,100,false,false,false},t+=5000);CHECK(w.holds() && !w.due());
        for(const auto from=t;t<from+400000;t+=16){w.step(e,guest,{false,t-from,false,false,false},t);CHECK(w.holds() && !w.due());}   // the film at the end of the story
        e.loaded=e.running=false;w.step(e,guest,{false,100,false,false,false},t+=16);CHECK(!w.holds());
        e=s;++e.mission;w.step(e,guest,{true,100,true,true,false},t+=16);CHECK(!w.holds());
    }
    {Watch w;uint64_t t=1000;for(;t<9000;t+=16)w.step(s,true,{true,100,true,true,false},t);
     t+=8000;for(int i=0;i<5;++i,t+=16){w.step(s,true,{true,8000,true,true,false},t);CHECK(w.view().phase==Phase::none && !w.holds());}
     for(int i=0;i<200;++i,t+=16){w.step(s,true,{true,100,true,true,false},t);CHECK(w.view().phase==Phase::none);}
     t+=8000;for(int i=0;i<50;++i,t+=16)w.step(s,true,{true,8000+uint64_t(i)*16,false,true,false},t);CHECK(w.view().phase==Phase::lost && w.holds());}
    // The game's own way is not there (another version): the pilot is told to do it, nothing is asked for, and who is shot down has lost.
    {Watch w;uint64_t t=1000;for(;t<40000;t+=16){w.step(s,true,{true,t-1000,false,true,false,false},t);CHECK(!w.due() && w.holds()==(t-1000>=1000 && t-1000<12000));}
     CHECK(w.view().hand && coophome::text(w.view(),true)==L"ホストとの接続が切れました。ポーズメニューから戻ってください。" && !coophome::text(w.view(),false).empty());
     w.step(s,true,{true,100,true,true,false,false},t);CHECK(w.view().phase==Phase::back && !w.view().hand);}
    // Something stands in its way in every frame: ten seconds later the pilot is told to do it, and nobody is held any more. In only some frames: it goes home.
    {Watch w;uint64_t t=1000,first=0;for(;t<60000;t+=16){w.step(s,true,{true,t-1000,false,true,false},t);if(w.due()){if(!first)first=t;CHECK(t-first<=10300);w.went(false,t);}}
     CHECK(first && w.view().hand && !w.holds());
     w.step(s,true,{true,100,true,true,false},t);CHECK(w.view().phase==Phase::back && !w.view().hand);}
    {Watch w;uint64_t t=1000;int asked=0;for(;t<30000 && !w.parts();t+=16){w.step(s,true,{true,t-1000,false,true,false},t);if(w.due())w.went(++asked>200,t);}
     CHECK(asked==201 && w.parts() && !w.view().hand);}
    // Refused once, and then a film of a minute: that is no reason.
    {Watch w;uint64_t t=1000;for(;!w.due();t+=16)w.step(s,true,{true,t-1000,false,true,false},t);w.went(false,t);
     for(const auto end=t+60000;t<end;t+=16)w.step(s,true,{true,t-1000,false,true,false},t);CHECK(w.due());w.went(false,t);w.step(s,true,{true,t-1000,false,true,false},t+=16);CHECK(w.due() && !w.view().hand);}
}
// The own lobby, AC TEST, and back in a garage that goes on being called 9100; then out as a guest of another lobby: not the host there.
void afterAcTest(){
    for(const int garage:{9100,kGarage})for(const bool opens:{true,false}){
        Memory g;Story story;progress::State s;uint64_t t=1000;
        const auto run=[&](bool out,bool leads,int frames){for(int i=0;i<frames;++i,t+=16)story.step(g,s,out,leads,t);};
        s.mission=kGarage;s.loaded=true;s.load=1;run(false,true,60);CHECK(story.leads());
        s.loaded=false;run(false,true,60);s.mission=9100;s.loaded=true;++s.load;run(false,true,60);s.running=true;run(false,true,60);
        s.running=s.loaded=false;run(false,true,60);s.mission=garage;s.loaded=true;++s.load;run(false,true,60);CHECK(story.leads());
        run(false,!opens,60);CHECK(story.leads()==!opens);     // into the friend's lobby, or not
        // The host's own way to Steam breaks on the sortie: it stays the host.
        run(true,!opens,10);s.loaded=false;s.mission=2020;run(true,!opens,60);s.loaded=true;++s.load;run(true,!opens,60);s.running=true;run(true,!opens,60);run(true,false,60);CHECK(story.leads()==!opens);
    }
}
void alone(){
    // Outside a sortie of the lobby, and in the garage, nothing is written and nothing asked for.
    Pc p;p.s.mission=2020;p.s.loaded=p.s.running=true;p.s.load=3;p.g.poke(Memory::image+Question::kOpenKind,15);p.g.poke(Memory::shared+Question::kShown,1);
    for(uint64_t t=0;t<60000;t+=16){p.story.step(p.g,p.s,false,false,t);p.watch.step(p.s,false,{},t);CHECK(!p.story.packet() && !p.story.waiting() && !p.story.settle(p.g) && !p.watch.due() && !p.watch.holds() && p.watch.view().phase==Phase::none);}
    CHECK(!p.g.writes);
    // Odd values where the question should be: hands off.
    Pc x;x.s=p.s;x.g.poke(Memory::image+Question::kOpenKind,15);x.g.poke(Memory::shared+Question::kShown,0x12345678);
    x.story.step(x.g,x.s,true,false,16);
    Pc h;h.host=true;h.s=p.s;h.story.step(h.g,h.s,true,true,16);const auto b=h.story.packet();CHECK(b && b->size()==12 && (*b)[0]==0x59);
    auto yes=*b;yes[11]=2;CHECK(x.story.hear(yes));const int w=x.g.writes;for(uint64_t t=32;t<3000;t+=16)x.story.step(x.g,x.s,true,false,t);CHECK(x.g.writes==w);
    // Packets that are none.
    std::mt19937 rng(5);for(size_t n=0;n<b->size();++n)CHECK(!x.story.hear(std::span(*b).first(n)));
    const std::vector<std::pair<size_t,uint8_t>> wrong{{0,0x54},{1,2},{10,8},{11,3}};
    for(const auto& [i,v]:wrong){auto c=*b;c[i]=v;CHECK(!x.story.hear(c));}
    for(int i=0;i<20000;++i){auto c=*b;for(int k=0;k<3;++k)c[rng()%c.size()]=uint8_t(rng());(void)x.story.hear(c);}
}
// The call itself: only into a game where nothing stands in its way, and a yes is not talked over by the no after it.
void errand(){
    using coophome::Errand;using coophome::Way;using R=Errand::Reply;
    Memory g;Errand e;int calls=0;const int script=999,mission=4030;
    const auto call=[&]{++calls;g.poke(Memory::game+coopsortie::off::Game_Request,kGarage);};
    g.poke(Memory::game+coopsortie::off::Game_Mission,mission);
    e.work(g,true,call);CHECK(!calls && e.reply()==R::none);                              // nobody wants it
    e.want(mission,script);e.work(g,false,call);CHECK(!calls && e.reply()==R::none);      // not now
    e.drop();e.work(g,true,call);CHECK(!calls);
    using B=Way::Bar;
    const auto refuses=[&](B why){e.want(mission,script);e.work(g,true,call);return !calls && e.reply()==R::refused && e.why()==why && *Way::name(why);};
    g.poke(Memory::game+coopsortie::off::Game_Request,2020);CHECK(refuses(B::asked));g.poke(Memory::game+coopsortie::off::Game_Request,-1);
    g.poke(Memory::game+coopsortie::off::Game_Mission,2020);CHECK(refuses(B::mission));g.poke(Memory::game+coopsortie::off::Game_Mission,mission);
    g.poke(Memory::player+0x88,1000);CHECK(refuses(B::base));g.poke(Memory::player+0x88,kGarage);
    g.poke(Memory::image+Way::kScreen,uint64_t(0));CHECK(refuses(B::unreadable));g.poke(Memory::image+Way::kScreen,uint64_t(Memory::screen));
    for(const int n:{progress::common::won,progress::common::wonShown,progress::common::lost,progress::common::lostShown,progress::common::over}){g.set(progress::flagOf(script,n),true);CHECK(refuses(B::decided));g.set(progress::flagOf(script,n),false);}
    e.want(mission,script);e.work(g,true,call);e.want(mission,script);e.work(g,true,call);CHECK(calls==1 && e.reply()==R::taken && e.reply()==R::none);
    // The words, one line in the HUD each.
    using V=coophome::Watch::View;
    CHECK(coophome::text({Phase::lost,9,false,false,1},true)==L"ホストとの接続が切れました。再接続待ち 9 秒" && coophome::text({Phase::lost,2,true,false,1},true)==L"ホストの回線が切れたため解散。ガレージに戻ります。");
    CHECK(coophome::text({Phase::lost,2,true,true,1},false)==L"Lost the host's connection. Squad disbanded, returning to the garage." && coophome::text(V{},true).empty() && !coophome::text({Phase::left,2,true,false,1},true).empty());
}
}
int main(){
    answers(0);answers(.2);quicker();silent();evenings();lines();watches();afterAcTest();alone();errand();
    std::printf("story: the host's answers, the turns, a lost host, the way home ok\n");
    return 0;
}
