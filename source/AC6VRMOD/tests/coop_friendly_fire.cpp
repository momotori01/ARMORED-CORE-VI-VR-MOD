// Pilots of one squad shoot at each other: two and three PCs in one process, each with its own game (coop_fire_game.hpp), the
// real ACs and the real packets over a bad line. The PC of the pilot who is shot at decides.
#include "coop_ally_lock.hpp"
#include "coop_squadron.hpp"
#include "coop_fire_game.hpp"
#include <random>

namespace {
uint64_t ticks=1000;
uint64_t clockNow(){return ticks;}
bool burst(const mem::Memory&,downed::Burst){return true;}
std::mt19937 dice(5);
constexpr uint64_t kGun=1,kMissile=2;

struct Pc {
    uint64_t id;FireWorld w;allylock::Board board;allylock::News news;cp::Squadron s{w,reset,clockNow,burst};
    unsigned known=0;uint64_t pull=0;bool playing=true;std::function<mem::Vec3(uint64_t)> path;std::vector<mem::Vec3> trail;unsigned warned=0,pulled=0;std::map<uint64_t,unsigned> warnedOf;
    std::map<uint64_t,cp::Parts> mates;
    explicit Pc(uint64_t id):id(id){s.arms(id,board,glance,w.tables);s.onGameThread();}
    uintptr_t ac(uint64_t who) const {return s.character(who);}
};
struct Mail {uint64_t due,from;std::vector<uint8_t> bytes;};
struct Sky {
    std::vector<std::unique_ptr<Pc>> pc;std::vector<std::vector<Mail>> mail;
    double loss=0,twice=0;int least=40,most=60;bool cutOff=false;std::vector<Mail> old;   // everything that was ever sent
    int shutter=0;                                 // a trigger pull every so many updates, 0 = none
    explicit Sky(unsigned n){for(unsigned i=0;i<n;++i) add();}
    Pc& add(){
        const auto id=11ull*(pc.size()+1);pc.push_back(std::make_unique<Pc>(id));mail.emplace_back();
        auto& p=*pc.back();const float x=60.f*float(pc.size());p.path=[x](uint64_t){return mem::Vec3{x,5,50};};
        for(auto& a:pc) for(auto& b:pc) if(a!=b && !a->mates.contains(b->id)){
            a->mates[b->id]=mine;const cp::Squadron::Pilot who{b->id,mine};
            if(a->mates.size()==1) CHECK(a->s.begin(std::vector<cp::Squadron::Pilot>(1,who)));else CHECK(a->s.join(who));
        }
        return p;
    }
    void one(){
        ticks+=11;
        const auto chance=[&](double p){return std::uniform_real_distribution<>(0,1)(dice)<p;};
        for(size_t i=0;i<pc.size();++i){
            auto& p=*pc[i];auto& w=p.w;
            std::erase_if(mail[i],[&](auto& m){if(m.due>ticks) return false;(void)p.s.hear(m.from,m.bytes);return true;});
            p.s.step(p.playing,1,9100);
            for(const auto& [id,parts]:p.mates) if(const auto word=p.s.ally(id);word && p.news.hear(id,*word,ticks)){p.board.warn(std::to_wstring(id),int64_t(ticks)*1000000);++p.warned;++p.warnedOf[id];}
            p.trail.push_back(p.path(ticks));w.poke(World::me+0x30000+mem::off::Phys_Position,p.trail.back());
            const bool now=shutter && ticks/11%shutter==0 && p.pull;p.pulled+=now;
            World::real(w.bodies.at(World::me)->request.data()+cp::off::Req_Now+16)=now?p.pull:0;
            p.s.work();w.update();
            // In the game the AC of a friend walks by itself, as its owner's does: from the same requests, as late as they are shown here.
            for(const auto& [id,parts]:p.mates) if(const auto c=p.ac(id)){
                const auto& way=pc[size_t(id/11-1)]->trail;constexpr size_t late=12;
                if(way.size()<late+2) continue;
                const auto to=way[way.size()-1-late],from=way[way.size()-2-late];
                if(FireWorld::span(to,from)>2) continue;       // the test has put it somewhere else
                const auto at=FireWorld::add(FireWorld::add(w.at(c),to,1),from,-1);
                w.place(c,at);if(const auto i=w.solid.find(c);i!=w.solid.end()) i->second=at;
            }
            for(;p.known<w.count;++p.known){const auto c=Game::first+p.known*0x100000ull;w.ac(c,5,cp::rva::AiControllerVt);w.fit(c);w.poke<int32_t>(c+0x20000+revive::off::Data_MaxHp,9000);}
            for(const auto& [id,parts]:p.mates) if(const auto c=p.ac(id)) w.think(c);
            w.fight(ticks);
            if(const auto b=p.s.packet()) for(size_t k=0;k<pc.size();++k) if(k!=i){
                old.push_back({ticks,p.id,*b});
                if(cutOff || chance(loss)) continue;
                for(int n=0;n<(chance(twice)?2:1);++n) mail[k].push_back({ticks+std::uniform_int_distribution<>(least,most)(dice),p.id,*b});
            }
        }
    }
    void run(uint64_t ms){for(const auto end=ticks+ms;ticks<end;) one();}
    Pc& operator[](size_t i){return *pc[i];}
};
std::function<mem::Vec3(uint64_t)> weave(float x,float z,float wide,float speed){return [=](uint64_t t){return mem::Vec3{x+wide*std::sin(float(t%1000000)*.001f*speed/wide),5,z};};}
uint64_t cell(const Pc& p,int a,int b){return p.w.peek<uint64_t>(p.w.rel(ff::rva::Opponent)+(a*34+b)*8ull)-p.w.rel(0);}
int steers(const Pc& p){int n=0;for(const auto& f:p.w.flying) n+=p.w.follows(f);return n;}
uint64_t seeks(const Pc& p){return p.w.peek<uint64_t>(World::me+0x81000+ff::off::Shoot_Target);}

void two(){
    static Sky g(2);auto& a=g[0];auto& b=g[1];
    g.run(9000);
    CHECK(a.ac(22) && b.ac(11) && a.s.armed(22) && b.s.armed(11) && a.w.team(a.ac(22))==15 && b.w.team(b.ac(11))==15 && a.w.team(World::me)==1);
    CHECK(a.board.friendly(a.w.handle(a.ac(22))) && !a.board.friendly(a.w.handle(World::me)) && a.w.ap(a.ac(22))==9000);
    // As the own pilot, against everybody of the game; not an opponent while the switches are off, and still hurt.
    for(int k=0;k<15;++k) for(const auto t:{ff::rva::Attack,ff::rva::Opponent}) if(k!=1 && k!=2){
        const auto at=[&](int x,int y){return a.w.peek<uint64_t>(a.w.rel(t)+(x*34+y)*8ull);};CHECK(at(15,k)==at(1,k) && at(k,15)==at(k,1));}
    CHECK(cell(a,1,15)==ff::rva::Friend && cell(a,15,1)==ff::rva::Friend && a.w.foe(ff::rva::Attack,World::me,a.ac(22)) && a.w.foe(ff::rva::Attack,a.ac(22),World::me));

    // Off: no lock however long the pilot looks at the friend. By hand, it hits. The one who is hit works it out, once.
    a.w.want=a.w.handle(a.ac(22));a.w.hand={60,1,0};a.pull=kGun;g.shutter=30;g.run(4000);
    CHECK(a.w.lock(World::me)==mem::kNoHandle && !a.board.view().ally && !a.board.view().on && !b.warned);
    g.shutter=0;g.run(1500);
    CHECK(a.pulled>8 && a.w.took.empty() && glances>0 && b.w.took.size()==1 && b.w.took[World::me]==int(a.pulled));
    const int hurt=int(a.pulled)*FireWorld::kHurt;
    CHECK(b.w.ap(World::me)==9000-hurt && a.w.ap(a.ac(22))==9000-hurt && a.w.ap(World::me)==9000 && b.w.ap(b.ac(11))==9000);
    CHECK(b.w.strain(World::me)==50*int(a.pulled) && a.w.strain(a.ac(22))==b.w.strain(World::me));
    CHECK(a.w.loaded(World::me,0)==30-int(a.pulled) && b.w.loaded(b.ac(11),0)==a.w.loaded(World::me,0));

    // On: the lock is there in the next update, the other one is warned once, by name.
    CHECK(a.board.press());g.run(22);CHECK(a.w.lock(World::me)==a.w.want && a.board.view().ally);
    g.run(300);const auto alert=b.board.view(int64_t(ticks)*1000000);CHECK(b.warned==1 && alert.name==L"11" && alert.left>4.f && !a.warned);
    CHECK(cell(b,15,1)==ff::rva::Enemy && cell(b,1,15)==ff::rva::Friend && b.w.lock(b.ac(11))==b.w.handle(World::me));   // only that way round
    // The one who is shot at moves, over a line of 50 ms: here it is seen meters behind the place it has on its own PC, and the shots
    // go to that one. Straight on at 60 m/s, then from side to side as slowly as a shot of 0.7 s can be led at all.
    for(const bool straight:{true,false}){
        b.w.poke<int32_t>(World::me+0x20000+revive::off::Data_Hp,9000);a.w.poke<int32_t>(FireWorld::weapon(World::me,0)+cp::off::Weapon_Loaded,30);
        if(straight) b.path=[from=ticks](uint64_t t){return mem::Vec3{-90+float(t-from)*.060f,5,250};};else b.path=weave(60,250,200,30);
        g.run(1500);a.pulled=0;const int had=b.w.took[World::me];a.pull=kGun;g.shutter=20;g.run(3000);g.shutter=0;g.run(1500);
        std::printf("%s: %d of %u shots hit on its own PC\n",straight?"straight on":"from side to side",b.w.took[World::me]-had,a.pulled);
        CHECK(a.pulled>10 && a.w.took.empty() && b.w.took[World::me]-had>=int(a.pulled)*3/4);
    }
    CHECK(a.w.ap(a.ac(22))==b.w.ap(World::me));

    // Missiles under way, and the switch goes off: the lock, the next shots and those in the air let go in the same update here.
    b.path=weave(120,430,40,60);g.run(1500);a.pull=kMissile;g.shutter=9;g.run(500);g.shutter=0;
    CHECK(steers(a)>=3 && seeks(a)==a.w.want);
    g.run(120);CHECK(steers(b)>=3);
    const int safe=b.w.took[World::me];
    CHECK(!a.board.press());g.one();
    CHECK(!steers(a) && a.w.lock(World::me)==mem::kNoHandle && seeks(a)==mem::kNoHandle && !a.board.view().ally && a.s.cut()>=3);
    CHECK(cell(a,1,15)==ff::rva::Friend);
    g.run(140);CHECK(!steers(b) && b.w.lock(b.ac(11))==mem::kNoHandle && cell(b,15,1)==ff::rva::Friend);                  // one way of the line later
    g.run(2600);CHECK(b.w.took[World::me]==safe);                                                                         // and nothing hits any more
    // A missile that is nobody's, on its way to this pilot, is not taken for a friend's.
    a.w.shoot(a.ac(22),1);const auto stray=a.w.flying.back().at;a.w.poke<uint64_t>(stray+ff::off::Bullet_Owner,0);a.w.poke<uint64_t>(stray+ff::off::Bullet_Target,a.w.handle(World::me));
    g.run(60);CHECK(a.w.flying.back().at==stray && steers(a)==1);g.run(2600);CHECK(!steers(a));
    // On again at once: the lock is back. No second warning within ten seconds, then it comes.
    CHECK(a.board.press());g.run(300);CHECK(a.w.lock(World::me)==a.w.want && b.warned==2);                               // more than 10 s since the first
    for(int i=0;i<6;++i){(void)a.board.press();g.run(400);}
    CHECK(a.board.on() && b.warned==2);g.run(8000);CHECK(b.warned==3);g.run(15000);CHECK(b.warned==3);

    // The packet that says "off" is lost: the next one says it. Old ones come late: nothing is on again.
    g.cutOff=true;(void)a.board.press();g.run(60);g.cutOff=false;g.run(150);CHECK(cell(b,15,1)==ff::rva::Friend);
    const auto stale=g.old;for(size_t i=stale.size()>400?stale.size()-400:0;i<stale.size();++i) if(stale[i].from==11) g.mail[1].push_back(stale[i]);
    g.run(300);CHECK(cell(b,15,1)==ff::rva::Friend && b.warned==3 && !allylock::Word::from(*b.s.ally(11)).on);
    // The line is dead while it is on: a second later that pilot can seek nobody here. Heard again: on, as it is there.
    (void)a.board.press();g.run(1000);CHECK(cell(b,15,1)==ff::rva::Enemy);
    g.cutOff=true;g.run(900);CHECK(cell(b,15,1)==ff::rva::Enemy);g.run(300);CHECK(cell(b,15,1)==ff::rva::Friend && !b.s.ally(11) && !steers(b));
    g.cutOff=false;g.run(300);CHECK(cell(b,15,1)==ff::rva::Enemy);

    // A bad line: one in five packets lost, one in ten twice, 30 to 200 ms. Shots and rounds are the same on both PCs afterwards.
    b.w.poke<int32_t>(World::me+0x20000+revive::off::Data_Hp,9000);
    for(size_t i=0;i<2;++i) for(auto* p:{&a,&b}) p->w.poke<int32_t>(FireWorld::weapon(p==&a?World::me:b.ac(11),i)+cp::off::Weapon_Loaded,30);
    g.loss=.2;g.twice=.1;g.least=30;g.most=200;b.path=weave(120,130,40,60);g.run(1000);
    a.pull=kGun|kMissile;g.shutter=45;const auto fired=a.w.fired,there=b.w.fired;g.run(12000);g.shutter=0;g.run(3000);
    std::printf("a bad line: %u shots, %u there\n",a.w.fired-fired,b.w.fired-there);
    CHECK(a.w.fired-fired>30 && std::abs(int(a.w.fired-fired)-int(b.w.fired-there))<=2);
    for(size_t i=0;i<2;++i) CHECK(b.w.loaded(b.ac(11),i)==a.w.loaded(World::me,i));
    CHECK(a.w.ap(a.ac(22))==b.w.ap(World::me) && a.w.took.empty());
    // A silence that swallows whole pulls of the trigger: the rounds are put right.
    g.loss=g.twice=0;g.least=40;g.most=60;a.w.poke<int32_t>(FireWorld::weapon(World::me,0)+cp::off::Weapon_Loaded,25);
    g.run(1000);CHECK(b.w.loaded(b.ac(11),0)==25);
    a.pull=kGun;g.shutter=20;g.cutOff=true;g.run(1500);g.cutOff=false;g.shutter=0;g.run(1000);
    CHECK(a.w.loaded(World::me,0)<20 && b.w.loaded(b.ac(11),0)==a.w.loaded(World::me,0));

    // Shot down: no lock on a wreck, and hits do nothing more. Up again: as before.
    CHECK(a.board.on() && a.w.lock(World::me)==a.w.want);
    b.w.poke<int32_t>(World::me+0x20000+revive::off::Data_Hp,1);g.run(200);CHECK(a.w.lock(World::me)==mem::kNoHandle && !a.board.view().ally && a.board.on());
    b.path=[](uint64_t){return mem::Vec3{120,5,130};};a.w.hand={60,1,80};g.shutter=20;g.run(1000);CHECK(b.w.ap(World::me)==1 && a.w.ap(a.ac(22))==1);g.shutter=0;g.run(1500);
    b.w.poke<int32_t>(World::me+0x20000+revive::off::Data_Hp,4500);g.run(200);CHECK(a.w.lock(World::me)==a.w.want);g.run(200);CHECK(b.w.ap(World::me)==4500 && a.w.ap(a.ac(22))==4500);

    // Without control, in a menu or a film: a switch taken back lets go as well, on both sides.
    b.path=weave(120,430,40,60);g.run(1500);
    for(size_t i=0;i<2;++i) for(auto* p:{&a,&b}) p->w.poke<int32_t>(FireWorld::weapon(p==&a?World::me:b.ac(11),i)+cp::off::Weapon_Loaded,30);
    g.run(1000);a.pull=kMissile;g.shutter=9;g.run(500);g.shutter=0;g.run(120);CHECK(steers(a)>=3 && steers(b)>=3 && cell(b,15,1)==ff::rva::Enemy);
    a.playing=b.playing=false;g.run(33);CHECK(steers(b)>=3);CHECK(!a.board.press());g.one();
    CHECK(!steers(a) && a.w.lock(World::me)==mem::kNoHandle && cell(a,1,15)==ff::rva::Friend);
    a.playing=true;g.run(150);CHECK(!steers(b) && cell(b,15,1)==ff::rva::Friend);b.playing=true;g.run(300);

    // The friend leaves: the AC goes off the map as the game made it.
    const auto gone=a.ac(22);uint64_t type=0;int team=0;a.w.removing=[&](uintptr_t c){if(c==gone){type=a.w.peek<uint64_t>(c+0x80000);team=a.w.team(c);}};
    CHECK(a.w.team(gone)>=15);
    a.s.lost(22);a.mates.clear();g.run(9000);
    CHECK(team==1 && type==a.w.rel(ff::rva::DamageVt) && !a.ac(22) && a.w.lock(World::me)==mem::kNoHandle && !a.board.friendly(a.w.want) && !a.board.view().ally);
    a.w.removing={};a.s.end();b.s.end();
}
// Who comes later is warned of a switch that is on already, once; three shoot at each other.
void three(){
    static Sky g(2);auto& a=g[0];g.run(9000);(void)a.board.press();g.run(500);CHECK(g[1].warnedOf[11]==1);
    auto& c=g.add();auto& b=g[1];c.path=[](uint64_t){return mem::Vec3{180,5,90};};g.run(9000);   // not behind the second one: he would be hit
    CHECK(c.warned==1 && c.warnedOf[11]==1 && b.warned==1 && !a.warned && c.ac(11) && c.ac(22) && c.w.team(c.ac(11))!=c.w.team(c.ac(22)));
    a.w.want=a.w.handle(a.ac(33));g.run(500);CHECK(a.w.lock(World::me)==a.w.want);
    // On the PC of the second pilot, too, the first one aims at the third.
    CHECK(b.w.lock(b.ac(11))==b.w.handle(b.ac(33)));
    a.pull=kMissile;a.pulled=0;g.shutter=40;g.run(2000);g.shutter=0;g.run(1500);
    CHECK(a.pulled>3 && c.w.took[World::me]==int(a.pulled) && c.w.took.size()==1 && b.w.took.empty() && a.w.took.empty());
    CHECK(b.w.ap(b.ac(33))==c.w.ap(World::me) && a.w.ap(a.ac(33))==c.w.ap(World::me));
    for(auto& p:g.pc) p->s.end();
}
// This copy of the game uses one of the free numbers: nothing is changed, the friends stay the own team.
void refused(){
    static Sky g(2);auto& w=g[0].w;const auto odd=w.rel(ff::rva::Opponent)+(16*34+3)*8ull;w.poke<uint64_t>(odd,w.rel(ff::rva::Enemy));
    g.run(9000);
    CHECK(g[0].ac(22) && !g[0].s.armed(22) && w.team(g[0].ac(22))==1 && w.peek<uint64_t>(g[0].ac(22)+0x80000)==w.rel(ff::rva::DamageVt));
    unsigned used=0;for(int c=0;c<34*34;++c) if(c/34>14||c%34>14) for(const auto t:{ff::rva::Opponent,ff::rva::Attack}) used+=w.peek<uint64_t>(w.rel(t)+c*8ull)!=w.rel(ff::rva::Nothing);
    CHECK(used==1 && g[1].s.armed(11));
    (void)g[0].board.press();w.want=w.handle(g[0].ac(22));g.run(500);CHECK(w.lock(World::me)==mem::kNoHandle && g[0].board.friendly(w.want));
    for(auto& p:g.pc) p->s.end();
}
// What is written into the program itself: the cells of the two tables, with one of the four relations. And which hits of the
// game may be shown on a friend.
void borders(){
    static FireWorld w;
    const auto cell=[&](uint32_t rva,uint64_t v,size_t n=8){return w.tables.write(w.rel(rva),&v,n);};
    const auto enemy=w.rel(ff::rva::Enemy);
    CHECK(cell(ff::rva::Attack,enemy) && w.peek<uint64_t>(w.rel(ff::rva::Attack))==enemy);
    CHECK(cell(ff::rva::Opponent+(34*34-1)*8,enemy) && w.peek<uint64_t>(w.rel(ff::rva::Opponent+(34*34-1)*8))==enemy);
    CHECK(!cell(ff::rva::Opponent+34*34*8,enemy) && !cell(ff::rva::Friend,enemy) && !cell(ff::rva::Attack-8,enemy) && !cell(ff::rva::DamageVt,enemy));
    CHECK(!cell(ff::rva::Attack+4,enemy) && !cell(ff::rva::Attack,enemy,4) && !cell(ff::rva::Attack,enemy+8*4) && !cell(ff::rva::Attack,0));
    // Everything else of the add-on writes nothing into the program, as in the running game (mem::ProcessMemory).
    CHECK(!mem::put(w,w.rel(ff::rva::Attack),enemy) && !mem::put(w,w.rel(ff::rva::BulletMan),uint64_t{1}));

    struct Table {int (*entry[3])(void*);} characters{{nullptr,nullptr,[](void*){return 1;}}},things{{nullptr,nullptr,[](void*){return 2;}}};
    struct {Table* t;} chr{&characters},thing{&things};
    std::array<uint8_t,0x290> hit{};
    CHECK(ff::Shell::shows(&chr,hit.data()) && !ff::Shell::shows(&thing,hit.data()) && !ff::Shell::shows(nullptr,hit.data()) && !ff::Shell::shows(&chr,nullptr));
    hit[ff::off::Hit_Kind]=0xF7;CHECK(ff::Shell::shows(&chr,hit.data()));
    hit[ff::off::Hit_Kind]=8;CHECK(!ff::Shell::shows(&chr,hit.data()));
    hit[ff::off::Hit_Kind]=0;hit[ff::off::Hit_Direct]=1;CHECK(!ff::Shell::shows(&chr,hit.data()));
}
// The switch goes back by itself; the warnings on their own.
void kickSound(){
    static FireWorld w;
    static ff::KickCue cue;
    static uint64_t t=1000;
    static unsigned shown=0;
    const auto mate=w.friendAt({0,0,8});
    constexpr uintptr_t hit=0x7FF4D0000000ull;
    w.block(hit,0x2B0);
    ff::Shell shell;
    CHECK(shell.attach(w,mate,+[](void*,void* by,void* info){
        cue.observe(w,uintptr_t(by),uintptr_t(info),t);
        ++shown;
    }));
    const auto part=mate+0x80000;
    const auto receive=reinterpret_cast<ff::Shell::Hit*>(w.peek<uint64_t>(part))[7];
    const auto contact=[&](uintptr_t by,int row){
        w.poke<int32_t>(hit+0x68,row);
        const auto before=shown;
        receive(reinterpret_cast<void*>(part),reinterpret_cast<void*>(by),reinterpret_cast<void*>(hit));
        CHECK(shown==before+1 && w.peek<int32_t>(hit+0x68)==row);
    };
    CHECK(!cue.take(t,true));                         // missed
    for(int row:{712,732,752,772}){
        contact(mate,row);                           // somebody else's kick
        contact(World::me,row+4);                    // secondary, zero damage
        contact(World::me,10500000);                 // gunfire
        contact(World::me,20100100);                 // another melee weapon
        CHECK(!cue.take(t,true));
        contact(World::me,row);
        CHECK(cue.take(t+8,true) && !cue.take(t+8,true));
        t+=70;
        contact(World::me,row);
        CHECK(!cue.take(t,true));
        t+=1400;
    }
    cue.observe(w,World::me,0,t);
    cue.observe(w,World::me,hit+0x900,t);
    CHECK(!cue.take(t,true));
    contact(World::me,712);
    CHECK(!cue.take(t,false) && !cue.take(t+5,true)); // loading consumes it
    t+=1200;
    contact(World::me,712);
    CHECK(!cue.take(t+201,true));                    // paused too long
    CHECK(w.ap(mate)==9000 && !w.strain(mate) && w.took.empty());
    shell.release(w);
    std::puts("kick: four leg types, only local contacts, duplicates and stale hits silent, AP and strain unchanged");
}

void rules(){
    allylock::Board b;allylock::Keeper k;
    using Now=allylock::Keeper::Now;const Now fly{5,true,true,false};
    CHECK(k.step(b,fly));(void)b.press();CHECK(!k.step(b,fly) && b.on());
    const Now garage{5,false,true,false},plain{5,true,false,false},down{5,true,true,true};
    for(const Now& off:{garage,plain,down}){
        if(!b.on()) (void)b.press();
        CHECK(!k.step(b,fly) && b.on() && !k.step(b,off) && !b.on());}
    const Now next{6,true,true,false};
    (void)b.press();b.warn(L"x");CHECK(b.view().left>0 && k.step(b,next) && !b.on() && b.view().left==0);
    allylock::News n;const auto on=[](uint32_t turn){return turn<<1|1;};
    CHECK(!n.hear(1,2<<1,0) && n.hear(1,on(3),0) && !n.hear(1,on(3),50000) && n.hear(1,on(5),50000) && !n.hear(1,on(7),59999) && n.hear(1,on(7),60000));
    CHECK(n.hear(2,on(1),60000) && !n.hear(2,on(1),60001));n.left(2);CHECK(n.hear(2,on(1),60002));n.clear();CHECK(n.hear(1,on(7),60003));
}
}  // namespace

int main(){
    rules();borders();kickSound();two();three();refused();
    std::puts("friendly fire: hits by the one who is hit, lock and missiles with the switch, warnings, rounds, wrecks, leaving ok");
    return 0;
}
