// What the PCs of a squad tell each other about the mission, over a bad line, and the one flag that ends it for all.
#include "coop_mission_news.hpp"
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <random>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"mission news line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
namespace {
using namespace ac6;
using namespace ac6::coopnews;
using What=Word::What;
constexpr int kMission=2010,kGarage=progress::garage;
using Words=std::vector<Word>;

struct Pc {
    MissionNews news;
    progress::State s;
    Words heard;
    void go(int mission,bool running,Outcome o=Outcome::open){if(mission!=s.mission || !s.loaded)++s.load;s.loaded=true;s.mission=mission;s.running=running;s.outcome=o;}
    void world(){++s.load;}
};
struct Squad {
    std::vector<Pc> pc;
    uint64_t t=1000;
    double loss{};
    bool cut=false;                                            // no line at all
    unsigned answered=0;
    std::mt19937 rng{7};
    struct Mail{uint64_t due;int from,to;std::vector<uint8_t> bytes;};
    std::vector<Mail> mail;
    explicit Squad(int n,double loss=0):pc(size_t(n)),loss(loss){for(int i=0;i<n;++i)pc[size_t(i)].s.load=uint32_t(100*i);}
    void run(uint64_t ms){
        for(const auto end=t+ms;t<end;t+=16){
            for(int i=0;i<int(pc.size());++i){
                auto& p=pc[size_t(i)];
                p.news.step(Facts::of(p.s),t);
                if(const auto b=p.news.packet())for(int k=0;k<int(pc.size());++k)
                    if(k!=i && !cut && std::uniform_real_distribution<>()(rng)>=loss)mail.push_back({t+10+rng()%150,i,k,*b});
                for(const auto& [to,b]:p.news.answers()){++answered;if(!cut)mail.push_back({t+10+rng()%150,i,int(to)-1,b});}
                for(const auto& w:p.news.said())p.heard.push_back(w);
            }
            for(size_t k=0;k<mail.size();)if(mail[k].due<=t){CHECK(pc[size_t(mail[k].to)].news.hear(uint64_t(mail[k].from)+1,mail[k].bytes));mail[k]=std::move(mail.back());mail.pop_back();}else ++k;
        }
    }
    bool said(int who,const Word& w){auto& h=pc[size_t(who)].heard;return std::count(h.begin(),h.end(),w)==1;}
};

void oneSortie(double loss){
    Squad q(3,loss);
    for(auto& p:q.pc)p.go(kGarage,false);
    q.run(3000);
    for(auto& p:q.pc){p.go(kMission,false);p.world();}
    q.run(3000);
    for(auto& p:q.pc)p.go(kMission,true);
    q.run(3000);
    for(auto& p:q.pc)CHECK(p.heard.empty() && !p.news.won());
    // The first comes to the boss. The second is there a moment later and hears nothing new; the third is told.
    q.pc[1].s.bosses[0].name=30001;
    q.pc[0].s.bosses[0].name=30001;q.run(4000);
    CHECK(q.said(2,{1,What::boss,30001}) && q.said(2,{2,What::boss,30001}) && q.pc[2].heard.size()==2);
    q.pc[2].s.bosses[0].name=30001;q.run(2000);
    // One is shot down for good and goes on from the checkpoint.
    q.pc[1].s.outcome=Outcome::failed;q.run(4000);
    CHECK(q.said(0,{2,What::failed,kMission}) && !q.pc[0].news.won());
    q.pc[1].world();q.pc[1].s.running=false;q.run(3000);q.pc[1].s.running=true;q.pc[1].s.outcome=Outcome::open;q.run(3000);
    CHECK(q.said(0,{2,What::again,kMission}));
    // Won by one. The own script of the second sees it by itself, the third is still at it.
    q.pc[0].s.outcome=Outcome::succeeded;q.run(2500);
    CHECK(q.said(1,{1,What::succeeded,kMission}) && q.said(2,{1,What::succeeded,kMission}) && !q.pc[1].news.won() && !q.pc[2].news.won());
    q.pc[1].s.outcome=Outcome::succeeded;
    q.run(4000);
    CHECK(!q.pc[0].news.won() && !q.pc[1].news.won() && q.pc[2].news.won());
    // The first is back in the garage before the third has loaded again: it still counts.
    q.pc[0].go(kGarage,false,Outcome::succeeded);
    q.pc[2].world();q.run(2000);CHECK(q.pc[2].news.won());
    q.pc[2].s.outcome=Outcome::succeeded;q.run(1000);CHECK(!q.pc[2].news.won());
    q.pc[1].go(kGarage,false,Outcome::succeeded);q.run(1000);
    // Back in the garage as the last one, and out to the same mission at once: nobody has won that one.
    q.pc[2].go(kGarage,false,Outcome::succeeded);q.run(3000);
    for(auto& p:q.pc)p.heard.clear();
    for(const int i:{2,0,1}){q.pc[size_t(i)].s.mission=kMission;q.run(700);q.pc[size_t(i)].world();q.run(700);}   // the number first, then the world, the outcome is still the old one
    for(const int i:{2,1,0}){q.pc[size_t(i)].s.running=true;q.pc[size_t(i)].s.outcome=Outcome::open;q.pc[size_t(i)].s.bosses={};q.run(1500);}
    q.run(20000);
    for(auto& p:q.pc)CHECK(!p.news.won() && p.heard.empty());
    // One gives up.
    q.pc[2].s.outcome=Outcome::abandoned;q.run(1500);q.pc[2].go(kGarage,false,Outcome::abandoned);q.run(4000);
    CHECK(q.said(0,{3,What::abandoned,kMission}) && q.said(1,{3,What::abandoned,kMission}) && !q.pc[0].news.won());
}

// Who still flies this mission by its news, and how old the last of them is: also in a film, as nothing but the state counts.
void stillThere(){
    MissionNews a,b;
    const Facts out{kMission,5,true},own{kMission,9,true};
    const auto tell=[&](const Facts& f,uint64_t ms){a.step(f,ms);b.step(own,ms);const auto p=a.packet();CHECK(p && b.hear(1,*p));};
    b.step(own,1000);CHECK(!b.aloft(1));
    tell(out,1000);CHECK(b.aloft(1)==0u && !b.aloft(2));
    b.step(own,4000);CHECK(b.aloft(1)==3000u);
    tell(out,4000);CHECK(b.aloft(1)==0u);
    b.step(own,90000);CHECK(b.aloft(1)==86000u);
    uint64_t t=91000;
    for(const auto& f:{Facts{kMission,5,true,Outcome::failed},Facts{kMission,5,true,Outcome::succeeded},Facts{kMission,5,true,Outcome::abandoned},Facts{kMission,6,false},Facts{2020,7,true},Facts{kGarage,8,false}}){
        tell(f,t+=1000);CHECK(!b.aloft(1));tell(out,t+=1000);CHECK(b.aloft(1)==0u);
    }
    b.step({kMission,10,false},t);CHECK(!b.aloft(1));          // it is loaded anew here
    b.step({kMission,10,true},t);CHECK(b.aloft(1)==0u);b.forget(1);CHECK(!b.aloft(1) && !b.home(1));
    // Who has given up, lost or gone home helps nobody; who loads the same mission may come back, and who has won is no loss.
    MissionNews c,d;t=1000;
    const auto says=[&](const Facts& f){c.step(f,t+=1000);d.step(own,t);const auto p=c.packet();CHECK(p && d.hear(1,*p));return d.home(1);};
    d.step(own,t);CHECK(!d.home(1));
    CHECK(!says(out) && says({kMission,5,true,Outcome::failed}) && !says({kMission,6,false}) && !says({kMission,6,true}));
    CHECK(says({kMission,6,false,Outcome::abandoned}) && says({kGarage,7,false}) && !says({kMission,8,true}));
    CHECK(!says({kMission,8,true,Outcome::succeeded}) && !says({kGarage,9,false}));
}

// Two are still on their way back when a slower friend's win is told: another mission, another day.
void notHere(){
    MissionNews a,b;
    Facts f{kMission,5,true,Outcome::succeeded},in{2020,9,true};
    a.step(f,1000);b.step(in,1000);
    const auto p=a.packet();CHECK(p && b.hear(1,*p));
    b.step(in,20000);CHECK(!b.won() && b.said().empty());
    b.step({kMission,10,true},21000);b.step({kMission,10,true},40000);CHECK(!b.won());
    CHECK(b.hear(1,*p));b.step({kMission,10,true},60000);CHECK(!b.won());      // the same win, told again
    f.load=6;a.step(f,60000);const auto next=a.packet();CHECK(next && b.hear(1,*next));
    b.step({kMission,10,true},64000);CHECK(!b.won());
    b.step({kMission,10,true},66000);CHECK(b.won());
    b.step({kMission,10,true},200000);CHECK(!b.won() && b.ended());               // too long ago to end it here as well; it is won all the same
    b.step({kMission,10,true},66000);CHECK(b.won());b.forget(1);CHECK(!b.won());
    CHECK(!b.ended() && b.hear(1,*next) && b.ended());
    b.keep(std::vector<uint64_t>{2});CHECK(b.of(1) && b.ended());              // gone since: it has won this mission all the same
    b.step({2020,11,true},67000);CHECK(!b.ended());b.keep(std::vector<uint64_t>{2});CHECK(!b.of(1));
    // Told while this PC loads the mission again: it counts, and once.
    MissionNews c;c.step({kMission,20,false},1000);CHECK(c.hear(1,*next) && c.ended() && !c.won());c.step({kMission,20,false},9000);CHECK(!c.won());
    c.step({kMission,21,true},9016);CHECK(c.won() && c.said().size()==1 && c.hear(1,*next) && c.said().empty());
    // The friend is through with the mission after it by now, and this PC still in the first one.
    a.step({kMission+1,7,true,Outcome::succeeded},70000);const auto far_=a.packet();CHECK(far_ && c.hear(1,*far_) && c.ended() && c.said().empty());
    c.step({kGarage,22,false},80000);CHECK(!c.ended());
}

// The line is dead while one of them wins and goes home. The other one is told as soon as it is back.
void lateWin(){
    for(const bool again:{false,true}){
        Squad q(2);
        for(auto& p:q.pc)p.go(kGarage,false);
        q.run(3000);
        for(auto& p:q.pc)p.go(kMission,true);
        q.run(5000);q.cut=true;q.run(1000);
        q.pc[0].s.outcome=Outcome::succeeded;q.run(6000);q.pc[0].go(kGarage,false,Outcome::succeeded);q.run(5000);
        CHECK(q.pc[1].heard.empty() && !q.pc[1].news.ended() && !q.answered);
        // Tried again from the checkpoint meanwhile: the same mission still.
        if(again)q.pc[1].world();
        q.cut=false;q.run(1200);
        CHECK(q.answered && q.said(1,{1,What::succeeded,kMission}) && q.pc[1].heard.size()==1 && q.pc[1].news.ended() && !q.pc[1].news.won());
        q.run(6000);CHECK(q.pc[1].news.won() && q.pc[1].heard.size()==1);
        q.pc[1].s.outcome=Outcome::succeeded;q.run(1000);CHECK(!q.pc[1].news.won());
        q.pc[1].go(kGarage,false,Outcome::succeeded);const auto n=q.answered;q.run(3000);CHECK(q.answered<=n+1);
        // Out to the same mission once more, and the one who won is slower: that win is an old one.
        q.pc[1].heard.clear();q.pc[1].go(kMission,true);q.run(9000);
        CHECK(q.answered>n+5 && q.pc[1].heard.empty() && !q.pc[1].news.ended());
        q.pc[0].go(kMission,true);q.run(1000);const auto last=q.answered;q.run(5000);CHECK(q.answered==last && !q.pc[1].news.ended());
    }
    // Never heard of it, and out again without him: neither counts. After two minutes nobody is answered any more.
    MissionNews a,b;
    a.step({kMission,5,true,Outcome::succeeded},1000);a.step({kGarage,6,false},9000);
    b.step({kGarage,8,false},1000);b.step({kMission,9,true},20000);
    auto p=b.packet();CHECK(p && a.hear(2,*p));a.step({kGarage,6,false},20100);auto w=a.answers();CHECK(w.size()==1 && w[0].first==2 && w[0].second.size()==14 && a.answers().empty());
    CHECK(b.hear(1,w[0].second) && !b.ended() && b.said().empty());
    b.step({kMission,9,true},20600);p=b.packet();a.step({kGarage,6,false},121100);CHECK(p && a.hear(2,*p) && a.answers().empty());
    for(size_t n=0;n<w[0].second.size();++n)CHECK(!b.hear(1,std::span(w[0].second).first(n)));
    auto more=w[0].second;more.push_back(0);CHECK(!b.hear(1,more));more.pop_back();more[1]=2;CHECK(!b.hear(1,more));
}
// 4030 goes on into 4200 without the garage, and a friend is through with both while this PC is still in the first: won here
// as well, once this PC is there. Whether he still stands in it or is home, and only what was won on this sortie.
void straightOn(){
    constexpr int kFirst=4030,kSecond=4200;
    for(const bool home:{false,true}){
        MissionNews a,b;uint64_t t=1000;Words said;
        const auto run=[&](const Facts& f,const Facts& own,uint64_t ms){
            for(const auto end=t+ms;t<end;t+=100){
                a.step(f,t);b.step(own,t);
                if(const auto p=a.packet())CHECK(b.hear(1,*p));
                if(const auto p=b.packet())CHECK(a.hear(2,*p));
                for(const auto& [to,x]:a.answers())CHECK(to==2 && b.hear(1,x));
                for(const auto& w:b.said())said.push_back(w);
            }
        };
        run({kGarage,1},{kGarage,2},3000);run({kFirst,3,true},{kFirst,4,true},5000);
        run({kFirst,3,true,Outcome::succeeded},{kFirst,4,true},3000);CHECK(b.ended() && (said==Words{{1,What::succeeded,kFirst}}));
        run({kSecond,5,true},{kFirst,4,true},6000);CHECK(b.won());said.clear();
        run({kSecond,5,true,Outcome::succeeded},{kFirst,4,true,Outcome::succeeded},9000);CHECK(said.empty());
        if(home)run({kGarage,6},{kFirst,4,true,Outcome::succeeded},4000);
        const Facts he=home?Facts{kGarage,6}:Facts{kSecond,5,true,Outcome::succeeded};
        run(he,{kSecond,4,false},300);CHECK(b.ended()==!home && !b.won());
        run(he,{kSecond,7,true},4000);CHECK(b.ended() && !b.won() && (said==Words{{1,What::succeeded,kSecond}}));
        run(he,{kSecond,7,true},3000);CHECK(b.won() && said.size()==1);
        run(he,{kSecond,7,true,Outcome::succeeded},6000);CHECK(!b.won());run(he,{kGarage,8},3000);CHECK(!b.ended() && said.size()==1);
    }
    // From the garage, which goes on being called 9100 after AC TEST, or from any other mission: what a friend has won before that is an old one.
    for(const int from:{int(kGarage),9100,0,-1,2020}){
        MissionNews a,b;a.step({kSecond,5,true,Outcome::succeeded},1000);b.step({from,2},1000);
        const auto p=a.packet();CHECK(p && b.hear(1,*p));b.step({from,2},2000);
        b.step({kSecond,3,true},3000);b.step({kSecond,3,true},30000);CHECK(!b.ended() && !b.won() && b.said().empty());
    }
    // Home, and out to the same mission once more: who is there already, while it still loads here, is not behind. From the garage he would be.
    for(const bool out:{false,true}){
        MissionNews a,b;a.step({kMission,5,true,Outcome::succeeded},1000);a.step({kGarage,6},9000);b.step({kGarage,8},1000);b.step({kMission,9,true},20000);
        if(out)a.step({kMission,6,false},19000);
        const auto p=b.packet();CHECK(p && a.hear(2,*p));CHECK(a.answers().empty()==out);
    }
    // Won on the sortie before this one, and not a word of him since: an old one, too.
    MissionNews a,b;a.step({kSecond,5,true,Outcome::succeeded},1000);b.step({kGarage,2},1000);
    const auto p=a.packet();CHECK(p && b.hear(1,*p));b.step({kFirst,3,true},3000);b.step({kSecond,4,true},60000);b.step({kSecond,4,true},70000);CHECK(!b.ended() && !b.won());
}
void packets(){
    MissionNews a,b;
    CHECK(!a.packet());a.step({},10);CHECK(!a.packet());                        // nothing was loaded yet
    a.step({kMission,3,true,Outcome::open,{30001,-1,-1}},20);
    const auto p=a.packet();CHECK(p && p->size()==28 && (*p)[0]==kNews && !a.packet());
    a.step({kMission,3,true,Outcome::open,{30001,-1,-1}},519);CHECK(!a.packet());
    a.step({kMission,3,true,Outcome::open,{30001,-1,-1}},520);CHECK(a.packet());
    a.step({kMission,3,true,Outcome::failed},536);const auto q=a.packet();CHECK(q);  // a change at once
    CHECK(b.hear(7,*q) && b.hear(7,*p) && b.of(7)->outcome==Outcome::failed);   // the older one came later
    std::mt19937 rng(3);
    for(size_t n=0;n<p->size();++n)CHECK(!b.hear(7,std::span(*p).first(n)));
    auto more=*p;more.push_back(0);CHECK(!b.hear(7,more));
    for(int i=0;i<20000;++i){auto x=*p;for(int k=0;k<3;++k)x[rng()%x.size()]=uint8_t(rng());(void)b.hear(7,x);}
    auto bad=*p;bad[0]=0x53;CHECK(!b.hear(7,bad));bad=*p;bad[1]=2;CHECK(!b.hear(7,bad));bad=*p;bad[15]=9;CHECK(!b.hear(7,bad));
    CHECK(b.said().size()<=64);
}

struct Memory final:mem::Memory {
    static constexpr uintptr_t image=0x140000000ull,manager=0x20000000,head=0x20001000,node=0x20002000,data=0x20003000;
    mutable std::map<uintptr_t,std::vector<uint8_t>> parts;
    mutable int writes{};
    bool stuck{};
    uint8_t* at(uintptr_t a,size_t n)const{auto i=parts.upper_bound(a);if(i==parts.begin())return nullptr;--i;return a+n>i->first+i->second.size()?nullptr:i->second.data()+(a-i->first);}
    bool read(uintptr_t a,void* o,size_t n)const noexcept override{const auto p=at(a,n);if(!p)return false;std::memcpy(o,p,n);return true;}
    bool write(uintptr_t a,const void* i,size_t n)const noexcept override{const auto p=at(a,n);if(!p||stuck)return false;++writes;std::memcpy(p,i,n);return true;}
    uintptr_t base()const noexcept override{return image;}
    template<class T>void poke(uintptr_t a,T v){std::memcpy(at(a,sizeof v),&v,sizeof v);}
    Memory(){
        parts[image+progress::rva::EventFlagMan].resize(8);for(const auto a:{manager,head,node,data})parts[a].resize(0x100);
        poke(image+progress::rva::EventFlagMan,uint64_t(manager));
        poke(manager+0x1C,1000u);poke(manager+0x20,125u);poke(manager+0x24,1u);poke(manager+0x28,uint64_t(data));poke(manager+0x38,uint64_t(head));
        poke(head+0x19,uint8_t(1));poke(head+8,uint64_t(node));
        poke(node,uint64_t(head));poke(node+0x10,uint64_t(head));poke(node+0x20,5u);poke(node+0x28,1u);poke(node+0x30,0u);
    }
    // The groups of a script's own flags: 2000 to 2999, 3000 to 3999 and 5000 to 5999.
    void own(int script){
        parts[data].resize(0x200);poke(manager+0x24,4u);uintptr_t last=node;
        for(const int n:{2000,3000,5000}){
            const auto at=last+0x1000000;parts[at].resize(0x100);poke(last+0x10,uint64_t(at));
            poke(at,uint64_t(head));poke(at+0x10,uint64_t(head));poke(at+0x20,progress::flagOf(script,n)/1000);poke(at+0x28,1u);poke(at+0x30,uint32_t((at-node)>>24));last=at;
        }
    }
    // The own machine.
    static constexpr uintptr_t world=0x40000000,player=0x41000000,table=0x42000000,body=0x43000000;
    void machine(int32_t ap){
        parts[image+mem::rva::WorldChrMan].resize(8);parts[world].resize(0xB000);parts[player].resize(0x400);parts[table].resize(0x40);parts[body].resize(0x400);
        poke(image+mem::rva::WorldChrMan,uint64_t(world));poke(world+mem::off::WCM_LocalPlayer,uint64_t(player));poke(player,uint64_t(image+mem::rva::PlayerInsVtable));
        poke(player+mem::off::Chr_Modules,uint64_t(table));poke(table+mem::off::Mod_Data,uint64_t(body));poke(body+0x278,ap);
    }
    bool has(int script,int n){const auto f=progress::Flags::open(*this);return f && f->get(*this,progress::flagOf(script,n)).value_or(false);}
    uint8_t& bits(){return parts[data][51/8];}
    bool on(){const auto f=progress::Flags::open(*this);const auto v=f?f->get(*this,5051):std::nullopt;CHECK(v);return *v;}
};
// A game whose missions look at the flag as the scripts do: at the start, too.
struct Script {
    Memory g;MissionFinish e;progress::State s;uint64_t t=1000;
    MissionFinish::State frame(bool won=false){
        t+=16;
        if(s.running && s.outcome==Outcome::open && g.on())s.outcome=Outcome::succeeded;
        return e.step(g,s,won,t);
    }
    void go(int mission){s.running=s.loaded=false;(void)frame();s.mission=mission;(void)frame();++s.load;s.loaded=true;(void)frame();s.running=true;s.outcome=Outcome::open;}
};
void after(){
    using S=MissionFinish::State;
    {   // 4030 is won by a friend, and 4200 follows without the garage: it is played.
        Script x;x.go(4030);CHECK(x.frame()==S::idle);
        CHECK(x.frame(true)==S::set);CHECK(x.frame(true)==S::ended && x.s.outcome==Outcome::succeeded && !x.g.on());
        x.go(4200);for(int i=0;i<1000;++i)CHECK(x.frame()==S::idle && x.s.outcome==Outcome::open);
        CHECK(x.frame(true)==S::set && x.frame(true)==S::ended && !x.g.on());       // and can be won for all as well
    }
    {   // Shot down in the very moment: the mission is lost, and the next try is not over before it began.
        Script x;x.go(kMission);CHECK(x.frame(true)==S::set && x.g.on());
        x.s.outcome=Outcome::failed;CHECK(x.frame()==S::ended && !x.g.on());
        x.go(kMission);for(int i=0;i<1000;++i)CHECK(x.frame()==S::idle && x.s.outcome==Outcome::open);
    }
    {   // Another world without a sign of the end in between, and one that was given up.
        Script x;x.go(kMission);CHECK(x.frame(true)==S::set);x.s.outcome=Outcome::open;++x.s.load;CHECK(x.e.step(x.g,x.s,false,x.t)==S::idle && !x.g.on());
        x.go(kMission);CHECK(x.frame(true)==S::set);x.s.running=false;CHECK(x.frame()==S::ended && !x.g.on());
    }
    {   // The bit cannot be written for a while: tried until it is off, and nothing new is asked for before.
        Script x;x.go(kMission);CHECK(x.frame(true)==S::set);x.g.stuck=true;
        for(int i=0;i<50;++i)CHECK(x.frame()==S::ended && x.g.on());
        ++x.s.load;x.s.outcome=Outcome::open;CHECK(x.e.step(x.g,x.s,true,x.t)==S::idle && x.g.on());
        x.g.stuck=false;CHECK(x.e.step(x.g,x.s,false,x.t)==S::idle && !x.g.on());
    }
    {   // A turn of the story that is not known yet: the own script goes on until it is.
        Script x;x.go(2020);bool known=false;int asked=0;
        const auto step=[&]{x.t+=16;return x.e.step(x.g,x.s,true,x.t,[&]{++asked;return known;});};
        for(int i=0;i<1000;++i)CHECK(step()==S::own && !x.g.writes);
        CHECK(asked==1000);known=true;CHECK(step()==S::set && x.g.on() && asked==1001);CHECK(step()==S::set && asked==1001);
        x.s.outcome=Outcome::succeeded;CHECK(step()==S::ended && !x.g.on());
    }
}
// Over for all, and then the script waits for its own last events: a friend is far ahead, and here they have not even begun.
void lastEvents(){
    using S=MissionFinish::State;
    struct Wait{int mission,script;std::vector<std::vector<int>> one;};        // one of each
    const std::vector<Wait> all{{5110,100,{{2820}}},{2240,180,{{2220,2221,2222}}},{2030,250,{{2753}}},{2050,260,{{2904,2950},{2904}}},{2055,260,{{2904}}},
        {2120,370,{{2613,2218}}},{2230,390,{{2006,2010}}},{5100,470,{{2390,2391,2392},{2360,2390}}},{5105,470,{{2390,2391,2392},{2360,2390}}},{5020,530,{{2735}}},
        {4030,640,{{2224}}},{4035,640,{{2224}}},{3230,680,{{2973},{2975},{2010}}},{6000,750,{{2708}}},{6010,760,{{2350},{2330}}},{6020,780,{{2860},{2861},{2032}}},
        {2200,810,{{3500,3501,3502},{2910}}},{3011,890,{{2891}}},{7910,1020,{{2530,2531}}},{kMission,1160,{}}};
    for(const auto& w:all)for(const bool done:{false,true}){
        Memory g;g.own(w.script);g.machine(done?1:8000);MissionFinish e;
        progress::State s;s.mission=w.mission;s.script=w.script;s.load=4;s.loaded=s.running=true;
        const auto put=[&](int n){CHECK(putFlag(g,progress::flagOf(w.script,n),true));};
        if(done)for(const auto& r:w.one)put(r.back());                              // its own way went as far as that
        const auto count=[&]{int n=0;for(const auto& r:w.one)for(const int x:r)n+=g.has(w.script,x);return n;};
        const int before=count();uint64_t t=1000,over=0;S is{};
        for(int i=0;i<4000 && s.outcome==Outcome::open;++i){
            t+=16;is=e.step(g,s,true,t);CHECK(is==S::set && g.on());
            if(i==60){put(progress::common::over);over=t;}                          // the script has seen the flag, a second later
            if(!over || t-over<4900)CHECK(count()==before);                         // its own events get their time
            if(over && std::all_of(w.one.begin(),w.one.end(),[&](const auto& r){return std::any_of(r.begin(),r.end(),[&](int x){return g.has(w.script,x);});}))s.outcome=Outcome::succeeded;
        }
        CHECK(s.outcome==Outcome::succeeded && t-over<(done || w.one.empty()?100u:5200u) && (!done || count()==before));
        CHECK(e.step(g,s,true,t+16)==S::ended && !g.on());
    }
    {   // Nobody has won: a script that is over by itself is left alone. And one that does not listen gets nothing either.
        Memory g;g.own(250);g.machine(8000);MissionFinish e;progress::State s;s.mission=2030;s.script=250;s.load=4;s.loaded=s.running=true;
        CHECK(putFlag(g,progress::flagOf(250,progress::common::over),true));const auto w=g.writes;
        for(uint64_t t=1000;t<20000;t+=16)CHECK(e.step(g,s,false,t)==S::idle && g.writes==w && !g.has(250,2753));
        CHECK(putFlag(g,progress::flagOf(250,progress::common::over),false));
        for(uint64_t t=20000;t<79000;t+=16)CHECK(e.step(g,s,true,t)==S::set && !g.has(250,2753));
        CHECK(e.step(g,s,true,81000)==S::refused && !g.on() && !g.has(250,2753));
    }
    for(const auto& w:all)for(const bool up:{false,true}){   // 231: over by itself as won before the friend's win is heard of, and its last event never comes. The machine stands (up) or not.
        Memory g;g.own(w.script);g.machine(up?8000:0);MissionFinish e;progress::State s;s.mission=w.mission;s.script=w.script;s.load=4;s.loaded=s.running=true;
        const auto done=[&]{return std::all_of(w.one.begin(),w.one.end(),[&](const auto& r){return std::any_of(r.begin(),r.end(),[&](int x){return g.has(w.script,x);});});};
        const auto none=[&]{for(const auto& r:w.one)for(const int x:r)if(g.has(w.script,x))return false;return true;};
        CHECK(putFlag(g,progress::flagOf(w.script,progress::common::over),true));
        for(uint64_t t=1000;t<25900;t+=16)CHECK(e.step(g,s,true,t)==S::set && none());
        CHECK(e.step(g,s,true,26100)==S::set && (up?done():none()));
        s.outcome=up?Outcome::succeeded:Outcome::failed;CHECK(e.step(g,s,true,26116)==S::ended && !g.on());
    }
    {   // The bit cannot be written for a while: tried until it is there. The turn of the story is not touched here.
        Memory g;g.own(250);g.machine(8000);MissionFinish e;progress::State s;s.mission=2030;s.script=250;s.load=4;s.loaded=s.running=true;
        CHECK(e.step(g,s,true,1000)==S::set && putFlag(g,progress::flagOf(250,progress::common::over),true));g.stuck=true;
        for(uint64_t t=1016;t<9000;t+=16)CHECK(e.step(g,s,true,t)==S::set && !g.has(250,2753));
        g.stuck=false;CHECK(e.step(g,s,true,9000)==S::set && g.has(250,2753));
        for(const auto& r:kLast)CHECK(r.script!=150 && r.script!=460 && r.events[0]);
    }
    for(const auto& w:all){   // The script has decided on a loss by itself a moment before: over as well, with the machine standing, and "lost" is known ten seconds later only.
        Memory g;g.own(w.script);g.machine(8000);MissionFinish e;progress::State s;s.mission=w.mission;s.script=w.script;s.load=4;s.loaded=s.running=true;
        const auto over=progress::flagOf(w.script,progress::common::over);const auto none=[&]{for(const auto& r:w.one)for(const int x:r)if(g.has(w.script,x))return false;return true;};
        CHECK(putFlag(g,over,true));for(uint64_t t=1000;t<21000;t+=16)CHECK(e.step(g,s,true,t)==S::set && none());
        s.outcome=Outcome::failed;CHECK(e.step(g,s,true,21000)==S::ended && !g.on() && none());
        // The next try begins as ever, and is won for all.
        CHECK(putFlag(g,over,false));++s.load;s.outcome=Outcome::open;CHECK(e.step(g,s,false,30000)==S::idle && e.step(g,s,true,30016)==S::set);
        CHECK(putFlag(g,over,true));for(uint64_t t=30032;t<36000;t+=16)CHECK(e.step(g,s,true,t)==S::set);
        CHECK(none()==w.one.empty());
    }
    for(const bool there:{false,true}){   // Destroyed in the very moment in which it is won for all: over as well, and lost, which is known ten seconds later only.
        Memory g;g.own(250);if(there)g.machine(0);MissionFinish e;progress::State s;s.mission=2030;s.script=250;s.load=4;s.loaded=s.running=true;
        CHECK(e.step(g,s,true,1000)==S::set && putFlag(g,progress::flagOf(250,progress::common::over),true));
        for(uint64_t t=1016;t<21000;t+=16)CHECK(e.step(g,s,true,t)==S::set && !g.has(250,2753));
        s.outcome=Outcome::failed;CHECK(e.step(g,s,true,21000)==S::ended && !g.on() && !g.has(250,2753));
    }
}
void finish(){
    using S=MissionFinish::State;
    Memory g;MissionFinish e;
    progress::State s;s.mission=kMission;s.load=4;s.loaded=s.running=true;
    g.bits()=0x83;
    uint64_t t=1000;
    CHECK(e.step(g,s,false,t)==S::idle && !g.writes);
    CHECK(e.step(g,s,true,t+=16)==S::set && g.on() && g.bits()==0x93 && *g.at(Memory::manager+0x60,1)==1);
    const auto w=g.writes;CHECK(e.step(g,s,true,t+=16)==S::set && g.writes==w);
    // Decided: the flag is off at once, not first in the garage.
    s.outcome=Outcome::succeeded;CHECK(e.step(g,s,false,t+=1000)==S::ended && !g.on() && g.bits()==0x83);
    const auto w2=g.writes;(void)e.step(g,s,false,t+=6000);
    s.mission=kGarage;s.running=false;s.loaded=false;(void)e.step(g,s,false,t+=1000);
    s.loaded=true;++s.load;CHECK(e.step(g,s,false,t+=1000)==S::idle && g.writes==w2);
    // The next mission, and a game that does not listen: taken back, and not tried again before the next load.
    s.mission=kMission;s.running=true;s.outcome=Outcome::open;++s.load;
    CHECK(e.step(g,s,false,t+=16)==S::idle && e.step(g,s,true,t+=16)==S::set && g.on());
    CHECK(e.step(g,s,true,t+=11600)==S::set && g.on() && e.step(g,s,true,t+=48000)==S::set && e.step(g,s,true,t+=1000)==S::refused && !g.on());
    CHECK(e.step(g,s,true,t+=20000)==S::refused && !g.on());
    ++s.load;CHECK(e.step(g,s,true,t+=16)==S::set && g.on());
    after();
    // Never in the garage, before the mission runs, while it loads, or when it is decided.
    for(int i=0;i<4;++i){
        Memory h;MissionFinish x;progress::State c;c.mission=i==0?kGarage:kMission;c.load=1;c.loaded=i!=2;c.running=i!=1;c.outcome=i==3?Outcome::failed:Outcome::open;
        for(int k=0;k<3;++k)CHECK(x.step(h,c,true,1000+uint64_t(k)*16)==S::idle && !h.writes);
    }
    // Memory that is not what it should be: nothing is written.
    for(int i=0;i<4;++i){
        Memory h;MissionFinish x;progress::State c;c.mission=kMission;c.load=1;c.loaded=c.running=true;
        if(i==0)h.poke(Memory::node+0x20,6u);else if(i==1)h.poke(Memory::manager+0x1C,999u);else if(i==2)h.stuck=true;else h.poke(Memory::manager+0x60,uint8_t(9));
        CHECK(x.step(h,c,true,1000)==S::refused && !h.writes && x.step(h,c,true,1016)==S::refused);
    }
}
}
int main(){oneSortie(0);oneSortie(.3);oneSortie(.5);stillThere();notHere();lateWin();straightOn();packets();finish();lastEvents();std::printf("mission news: told, won by all, the flag ok\n");}
