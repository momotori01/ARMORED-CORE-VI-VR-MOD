// The whole squad is down, two to four PCs, and only the host is asked what now (BACKLOG 223). On every PC the real cabin side
// (CoopAir, the voice that carries the shutdown, EmergencyCamera), the real rule for a new try (CatchUp) and for the way home
// (coophome::Watch), joined as addon.cpp joins them, over a line with delay, jitter and loss. The game is a stand-in with what the
// recordings of 2026-12-27 show: an AC that is given up is destroyed, the mission is failed 7 s later, the question stands 7 s after
// that, and behind it the world stops: no update of the own AC, so nothing can be asked of the game from there (4 updates in 10 s).
// coop_wipe_test.exe old: every PC gives up by itself, as before. That has to fail.
static const char* const kTest="coop wipe";
#include "coop_down_game.hpp"
#include "cabin_emergency.hpp"
#include "coop_air.hpp"
#include "coop_catch_up.hpp"
#include "coop_home.hpp"
#include <cstring>
#include <memory>
#include <random>

namespace {
using namespace ac6::coopdown;
using ac6::catchup::Again;using ac6::catchup::CatchUp;
using Phase=EmergencyCamera::Phase;
using Outcome=ac6::progress::Outcome;
constexpr int32_t kGarage=9001,kMission=3230,kFull=9000;
constexpr uint64_t kRoom=900,kFail=7000,kAsk=7000,kGoes=140;   // ms, of the recordings
constexpr int64_t kMs=1'000'000;
const downed::Body body=downed::Body::around({0,0,0});
bool old=false;
unsigned wrong=0;
#define IS(x) do{if(!(x)){if(wrong++<20) std::fprintf(stderr,"%s line %d (%s): %s\n",kTest,__LINE__,way,#x);}}while(0)

enum class Pick {beginning,checkpoint,garage};
struct Word {bool down{},home{},loading{};uint64_t at{};};         // what a PC tells of its AC, and when it was heard
struct Pc {
    Game g;VoiceExchange exchange;CoopAir air{exchange};CoopAir::Cabin c;EmergencyCamera camera;
    CatchUp part;ac6::coophome::Watch watch;ac6::catchup::Facts f;ac6::progress::State s;
    std::map<uint64_t,Word> of;
    uint64_t id{},load=1,failAt{},askAt{},loads{},standsAt{},pickAt{},wipedAt{};
    Again how{};unsigned starts{},tries{};bool here=true,asked=false,seenDown=false;
    bool question() const {return askAt!=0;}
    bool garage() const {return s.mission==kGarage;}
    void world(bool home){
        ++load;s.load=uint32_t(load*10+id);s.mission=home?kGarage:kMission;s.loaded=s.running=true;s.outcome=Outcome::open;
        g.character(Game::a,kFull,{});camera.reset();failAt=askAt=pickAt=wipedAt=0;asked=seenDown=false;standsAt=0;
    }
};
struct Squad {
    struct Mail {uint64_t due;int from,to;Word word;std::vector<uint8_t> bytes;};
    std::vector<std::unique_ptr<Pc>> pc;std::vector<Mail> mail;std::mt19937 rng;
    uint64_t t=1000;uint32_t least,most;double loss;const char* way;
    Pick pick=Pick::beginning;uint64_t thinks=5000;bool line=true;   // line: the host's
    Squad(int n,unsigned seed,uint32_t a,uint32_t b,double l,const char* w):rng(seed),least(a),most(b),loss(l),way(w){
        for(int i=0;i<n;++i){pc.push_back(std::make_unique<Pc>());pc.back()->id=uint64_t(i+1);pc.back()->world(false);}
    }
    Pc& host(){return *pc[0];}
    void leave(Pc& p,Pick how){                                    // the game does it: asked, a moment later the world goes
        p.asked=true;p.how=how==Pick::checkpoint?Again::checkpoint:Again::beginning;
        p.loads=t+kGoes;p.standsAt=t+kGoes+1500+rng()%2500;
        p.s.mission=p.s.mission;p.f.asks=how==Pick::garage?Again::no:p.how;p.pickAt=how==Pick::garage?1:0;
    }
    void frame(){
        t+=16;
        for(auto& x:pc) if(x->here) step(*x);
        for(size_t k=0;k<mail.size();) if(mail[k].due<=t){
            auto& m=mail[k];
            if(m.bytes.empty()){auto w=m.word;w.at=t;auto& o=pc[size_t(m.to)]->of[uint64_t(m.from+1)];o=w;}
            else (void)pc[size_t(m.to)]->part.hear(uint64_t(m.from+1),m.bytes);
            mail.erase(mail.begin()+int64_t(k));
        } else ++k;
    }
    void step(Pc& p){
        const bool lead=p.id==1;
        const int64_t now=int64_t(t)*kMs;
        // The game.
        if(p.asked && t>=p.loads && p.s.loaded){p.s.loaded=p.s.running=false;++p.load;p.g.character(Game::a,kFull,{});p.failAt=p.askAt=0;}
        if(p.asked && t>=p.standsAt){const bool home=p.pickAt==1;p.world(home);p.f.asks=Again::no;++p.tries;}
        if(p.s.loaded && !p.garage() && p.g.gone(Game::a)){
            if(!p.failAt) p.failAt=t+kFail;
            if(t>=p.failAt && p.s.outcome==Outcome::open) p.s.outcome=Outcome::failed;
            if(t>=p.failAt+kAsk && !p.askAt) p.askAt=t;
        }
        if(p.question() && !p.asked && (lead || old) && t>=p.askAt+(lead?thinks:thinks+3000*p.id)) leave(p,lead?pick:Pick::beginning);
        // flySquad.
        const bool out=!p.garage();
        unsigned company=0;Friends friends;
        std::vector<uint64_t> all;
        for(auto& x:pc) if(x->id!=p.id && (line || (x->id!=1 && !lead))) all.push_back(x->id);
        const auto& h=p.of[1];
        for(const auto& [id,w]:p.of) if(id!=p.id && w.at && t-w.at<5000 && !w.home){++company;if(w.loading || !w.down) ++friends.up;}
        if(!lead){
            ac6::coophome::Host k{true,t-h.at,false,!h.home,false};
            [&](auto& x){if constexpr(requires{x.fell;}) x.fell=p.air.fell();}(k);
            p.watch.step(p.s,out,k,t);
        }
        const bool kept=!old && out && !lead && ((!p.watch.view().hand) || p.watch.holds());
        if(out && p.watch.holds() && !p.air.fell()){company=std::max(company,1u);friends.up=std::max(friends.up,1u);}
        p.c=p.air.step(p.g,now,p.load,out && p.s.loaded?company:0,friends,{},{},kept);
        if(out && p.s.loaded) (void)p.air.voice(p.id,kRoom,kMission,std::array<uint64_t,1>{p.id%4+1},now,VoiceSquad::Sample{now,Game::a,p.g.ap(Game::a),kFull,false});
        // The new try.
        auto& f=p.f;
        f.self=p.id;f.leads=lead;f.mission=p.s.mission;f.script=out?100*32+30:0;f.attempt=int32_t(p.tries);f.load=p.s.load;
        f.running=out && p.s.loaded && p.s.outcome==Outcome::open;f.lost=p.s.outcome==Outcome::failed;f.loading=!p.s.loaded;f.down=p.air.own().down;
        p.part.keep(all);
        p.part.step(f,t,[](int){return false;});
        if(const auto b=p.part.packet()) send(p,{},*b);
        if(t%64<16) send(p,{p.air.own().down || p.g.ap(Game::a)<=1,!out,!p.s.loaded},{});
        // The game's thread, while the world runs.
        if(p.s.loaded && !p.question()){
            if(out && !p.asked){
                if(const auto a=p.part.again();a!=Again::no){p.part.begun();leave(p,a==Again::checkpoint?Pick::checkpoint:Pick::beginning);}
                else if(p.watch.due() && p.s.outcome==Outcome::open){p.watch.went(true,t);leave(p,Pick::garage);}
            }
            if(out){p.g.press(Game::a);(void)p.air.desk.update(p.g,Game::a,body,double(t)*1e-3);p.g.motion(Game::a);}
        }
        // The cabin: not on the flat screen of a load.
        if(!p.s.loaded || !out) return;
        const auto heard=p.exchange.frame(now);
        p.camera.step(now,heard && heard->down,p.c.lost,p.c.lost);
        if(p.camera.restartEdge) ++p.starts;
        if(p.c.lost && !p.wipedAt) p.wipedAt=t;
        if(p.wipedAt && !p.asked){
            IS(p.camera.phase==Phase::Blackout);IS(!p.c.active);
            if(!old) IS(p.c.obeys!=lead || lead);
            if(!lead){IS(p.c.obeys);IS(!p.g.gone(Game::a));IS(!p.question());}
        }
    }
    void send(Pc& p,Word w,std::vector<uint8_t> bytes){
        if(!line && p.id==1) return;
        std::uniform_real_distribution<> any;
        for(auto& x:pc) if(x->id!=p.id && any(rng)>=loss) mail.push_back({t+least+rng()%(most-least+1),int(p.id-1),int(x->id-1),w,bytes});
    }
    void run(uint64_t ms){for(const auto end=t+ms;t<end;) frame();}
    template<class F> bool until(uint64_t ms,F&& done){for(const auto end=t+ms;t<end;){frame();if(done()) return true;}return false;}
    void shoot(int i){pc[size_t(i)]->air.desk.shoot();}
    bool every(auto&& is){return std::all_of(pc.begin(),pc.end(),[&](auto& p){return is(*p);});}
};
// The squad goes down in this order, the host chooses, all are in the same new try, begun in the same way, once each.
void tries(int n,unsigned seed,uint32_t a,uint32_t b,double loss,int first,const char* way){
    Squad q(n,seed,a,b,loss,way);
    q.run(4000);
    for(int round=0;round<3;++round){                          // the second and the third within a minute of the one before
        q.pick=round%2?Pick::checkpoint:Pick::beginning;q.thinks=round==1?300:4000+q.rng()%9000;
        std::vector<unsigned> had;for(auto& p:q.pc) had.push_back(p->tries);
        for(int k=0;k<n;++k){q.shoot((first+k)%n);q.run(k+1<n?200+q.rng()%14000:0);}
        IS(q.until(9000,[&]{return q.every([](Pc& p){return p.c.lost;});}));
        IS(q.until(60000,[&]{return q.host().tries>had[0];}));
        IS(q.until(9000,[&]{return q.every([&](Pc& p){return p.tries>had[p.id-1] && p.s.loaded;});}));
        q.run(6000);
        for(auto& p:q.pc){
            IS(p->tries==had[p->id-1]+1);                      // once
            IS(p->how==(q.pick==Pick::checkpoint?Again::checkpoint:Again::beginning));
            IS(!p->starts);                                   // nothing started up again on the way
            IS(p->part.round(p->s.load)==q.host().part.round(q.host().s.load) && p->part.round(p->s.load)==round+2);
            IS(!p->c.lost && !p->c.obeys && !p->air.fell() && !p->g.gone(Game::a) && p->camera.phase==Phase::Normal);
        }
    }
}
void home(int n,unsigned seed,uint32_t a,uint32_t b,double loss,const char* way){
    Squad q(n,seed,a,b,loss,way);q.pick=Pick::garage;q.thinks=6000;
    q.run(4000);for(int k=n;k--;){q.shoot(k);q.run(900);}
    IS(q.until(60000,[&]{return q.host().garage();}));
    IS(q.until(15000,[&]{return q.every([](Pc& p){return p.garage();});}));
    for(auto& p:q.pc) IS(p->tries==1 && !p->starts);
}
// The host's line goes while its question stands: the guests are home by the rule there is, the host has his own answer.
void cut(int n,unsigned seed,const char* way){
    Squad q(n,seed,30,200,.05,way);q.thinks=600000;
    q.run(4000);for(int k=0;k<n;++k){q.shoot(k);q.run(700);}
    IS(q.until(30000,[&]{return q.host().question();}));q.run(3000);
    q.line=false;
    IS(q.until(ac6::coophome::kWait+12000,[&]{return q.every([](Pc& p){return p.id==1 || p.garage();});}));
    for(auto& p:q.pc) if(p->id!=1) IS(!p->starts && p->tries==1);
    IS(q.host().question() && q.host().c.lost);
}
// The host alone is down, and a guest stands: as before, nobody loses anything, and the lamp of the emergency camera is there.
void stands(unsigned seed,const char* way){
    Squad q(3,seed,30,150,.05,way);q.run(4000);q.shoot(0);q.shoot(1);q.run(30000);
    IS(q.host().c.active && !q.host().c.lost && q.host().camera.phase==Phase::Camera && !q.host().g.gone(Game::a));
    IS(q.pc[1]->c.active && !q.pc[1]->c.lost && !q.pc[1]->c.obeys && !q.pc[2]->c.active);
}
}
int main(int argc,char** argv){
    old=argc>1 && !std::strcmp(argv[1],"old");
    unsigned seed=1;
    for(int n=2;n<=4;++n) for(int first=0;first<n;++first) for(int k=0;k<4;++k)
        tries(n,seed++,k==2?400:20,k==2?900:120,k==3?.3:.03,first,k==2?"a slow line":k==3?"a third is lost":"a good line");
    for(int n=2;n<=4;++n) for(int k=0;k<3;++k){home(n,seed++,k==1?400:20,k==1?900:120,k==2?.3:.03,"to the garage");cut(n,seed++,"the host's line is cut");}
    for(int k=0;k<3;++k) stands(seed++,"one still stands");
    if(wrong){std::fprintf(stderr,"%s: %u things wrong\n",kTest,wrong);return 1;}
    std::puts("coop wipe: 2 to 4 PCs, whoever falls first, new tries, checkpoint, garage, a cut line: dark, once, and as the host chose");
}
