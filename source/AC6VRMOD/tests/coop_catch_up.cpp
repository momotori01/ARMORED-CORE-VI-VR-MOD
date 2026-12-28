// The squad goes on together: a small mission on two to four PCs, over a bad line. docs/coop_catch_up.md
#include "coop_catch_up.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iterator>
#include <random>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"coop catch up line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
namespace {
using namespace ac6::catchup;
constexpr int kMission=4200,kScript=9990,kFirst=2300,kDoor=2301,kLast=2302,kNext=2303,kWall=3900,kScene=3120;
constexpr int kLift=2350,kSide=2400,kLoose=3950;               // shuts with its own instruction 3; hangs on nothing; shuts by itself
// The file that setup makes, for a mission that is not in the game.
std::string file(std::string text,bool end=true){
    text="AC6CATCHUP 2\n"+text;
    uint32_t f=0x811C9DC5;for(const char c:text)f=(f^uint8_t(c))*0x01000193u;
    char t[16];std::snprintf(t,sizeof t,"END %08x\n",f);
    return end?text+t:text;
}
const Table& table(){
    static const auto t=Table::read(file("S 9990\nW 2300 2301 2302 2303 2350 2400\nC 2350 3 2350\nC 3900 1 2300 2301\nC 3950 1\nM 3120 1\nS 9995\n"));
    CHECK(t);return *t;
}

// The map as the ray test sees it: a floor at 0 that may have holes, the wall of the door, things that came down, a part that
// this PC has not loaded, and the enemies.
struct Map {
    struct Box{Vec3 a,b;};
    bool closed=false,loaded=true;
    std::vector<Box> holes,blocks;                                        // holes: in the floor, x and z only
    float pit=-1000;                                                      // what is below a hole
    std::vector<Vec3> foes;
    static bool in(const Box& b,float x,float z){return x>=b.a.x && x<=b.b.x && z>=b.a.z && z<=b.b.z;}
    std::optional<Floor> floor(const Vec3& top,float depth) const {
        if(!loaded)return {};
        float y=0;bool steep=false;
        for(const auto& h:holes)if(in(h,top.x,top.z))y=pit;
        for(const auto& b:blocks)if(in(b,top.x,top.z) && b.b.y<=top.y)y=std::max(y,b.b.y);
        if(top.y<y || top.y-depth>y)return {};
        return Floor{y,steep};
    }
    bool open(const Vec3& a,const Vec3& b) const {
        if(!loaded)return true;
        if(closed && a.x<500 && (a.z<290)!=(b.z<290))return false;
        for(int k=0;k<=40;++k){const float t=float(k)/40;const Vec3 p{a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.z+(b.z-a.z)*t};
            for(const auto& x:blocks)if(in(x,p.x,p.z) && p.y>=x.a.y && p.y<=x.b.y)return false;}
        return true;
    }
    float foe(const Vec3& at) const {float d=1e6f;for(const auto& f:foes)d=std::min(d,apart(f,at));return d;}
};
// One PC with the game's own script of a mission: a corridor along +z. Every step waits for the one before.
struct Pc {
    CatchUp part{&table()};
    Facts f;
    std::vector<int> done;                 // events of the script
    std::vector<int> met;                  // ... of which the add-on said that their condition is met
    uint64_t wall{},scene{};               // when they come, 0 = not yet
    uint64_t wallAfter=1000;               // from the door event to the wall
    bool closed=false,downed=false;
    Map map;
    int moves=0,inside=0,saved=-1;float yaw=0;uint64_t movedAt=0;std::optional<Move> last;
    float up=0;                            // flies at this height, 0 = on the ground
    float speed=0,goal=0;                  // m/s along z
    struct Run{int line=1;uint64_t until=0;};
    std::map<int,Run> runs;                // the events that wait (line 1) or go on after that (2)
    uint64_t tail=0,scan=0;                // how long they do
    uint64_t slow=50,opens=700,begins=0,goes=0;int next=-1,tries=0;bool awake=false;   // a new try: how long the load takes, and the script until it says that it runs; when it does; since when the old world goes
    int32_t round() const {return part.round(f.load);}
    bool has(int n) const {return std::find(done.begin(),done.end(),n)!=done.end();}
    void fly(float to,float v=40){goal=to;speed=v;}
    // The areas are 10 m deep. The door is at z=290, the area of the door event behind it.
    bool in(float z,float x=0) const {return !downed && f.at && std::fabs(f.at->x-x)<100 && f.at->z>=z && f.at->z<z+10;}
    void script(uint64_t t){
        if(!f.running)return;
        const auto wait=[&](int n,bool own){
            if(has(n))return true;
            auto& e=runs[n];
            if(e.line==1){
                const bool pushed=std::find(met.begin(),met.end(),n)!=met.end();
                if(!own && !pushed)return false;
                e={2,t+tail};
            }
            if(t<e.until)return false;
            done.push_back(n);runs.erase(n);return true;
        };
        if(!wait(kFirst,in(100)))return;
        if(!wait(kDoor,in(300)))return;
        if(!has(kWall)){if(!wall)wall=t+wallAfter;if(t<wall)return;done.push_back(kWall);closed=true;f.place=saved=1;}
        if(!wait(kLast,in(500)))return;
        if(!has(kScene)){                  // the game's own scene: dark, then everybody is put down somewhere else
            if(!scene){scene=t+3000;f.scene=true;}
            if(t<scene)return;
            f.scene=false;f.at=Vec3{1000,0,0};goal=0;closed=false;done.push_back(kScene);f.place=saved=2;
        }
        (void)wait(kNext,in(200,1000));
    }
    void body(float dt){
        if(!f.at || f.scene || downed)return;
        const float way=goal-f.at->z,d=std::clamp(way,-speed*dt,speed*dt);
        float z=f.at->z+d;
        if(closed && f.at->x<500){if(f.at->z<290)z=std::min(z,289.f);else z=std::max(z,291.f);}
        f.at->z=z;f.at->y=up;f.ground=up==0;
    }
    std::vector<int> asked;
    void work(uint64_t t){                  // what coop_catch_up_native.hpp does on the game's thread
        const auto [script,want]=part.wanted();
        met.clear();
        for(const auto [n,line]:want){
            CHECK(script==kScript && line>1);
            const int before=n==kFirst?0:n==kDoor?kFirst:n==kLast?kWall:n==kNext?kScene:-1;
            CHECK(before>=0);
            if(before && !has(before))continue;                      // its script does not wait for that one yet
            const auto r=runs.find(n);
            if(r==runs.end() || r->second.line!=1)continue;
            met.push_back(n);part.forced(n,1);
            if(std::find(asked.begin(),asked.end(),n)==asked.end())asked.push_back(n);
        }
        if(t>=scan)if(const auto row=part.watched()){
            scan=t+100;
            std::vector<Now> all;for(const auto& [n,e]:runs)all.push_back({uint16_t(n),uint16_t(e.line),e.line==1});
            part.running(row,all);
        }
        map.closed=closed;
        if(const auto n=part.need();n.asked){
            CHECK(f.at && !f.scene);
            if(isInside(n,map)){part.settled({});++inside;}
            else if(const auto m=choose(n,map)){part.settled(m);f.at=m->at;up=m->at.y;goal=m->at.z;++moves;movedAt=t;last=m;yaw=m->turn?m->yaw:9;}
        }
    }
};
struct Squad {
    std::vector<Pc> pc;
    uint64_t t=1000;
    double loss,twice;
    std::mt19937 rng{11};
    struct Mail{uint64_t due;int from,to;std::vector<uint8_t> bytes;};
    std::vector<Mail> mail;
    std::vector<bool> here;
    size_t longest=0;
    explicit Squad(int n,double loss=0,double twice=0):pc(size_t(n)),loss(loss),twice(twice),here(size_t(n),true){
        for(int i=0;i<n;++i)start(i,-1,1);
    }
    void start(int i,int place,int attempt){
        auto& p=pc[size_t(i)];
        const auto old=p.f;
        const uint32_t load=old.load+(p.awake?0:uint32_t(i+1));p.awake=false;p.goes=p.begins=0;++p.tries;
        p.f={uint64_t(i+1),kMission,kScript,attempt,place,load,true,place>=0,false,true,Vec3{0,0,float(i)*15}};
        p.done.clear();p.runs.clear();p.met.clear();p.asked.clear();p.wall=p.scene=0;p.closed=false;p.downed=false;p.speed=0;p.up=0;p.goal=p.f.at->z;p.saved=place;
        if(place>=1){p.done={kFirst,kDoor,kWall};p.closed=true;p.f.at=Vec3{0,0,320+float(i)*15};p.goal=p.f.at->z;}
        if(place>=2){p.done.insert(p.done.end(),{kLast,kScene});p.closed=false;p.f.at=Vec3{1000,0,float(i)*15};p.goal=p.f.at->z;}
    }
    // As the game does it (four PCs, 2026-12-27, 1:34:18): it is asked, the script's flags go 0.1 s later, "begun" comes once more in the old
    // world, that goes after 1.7 s, and in the new one it comes again: two on the script's own count. From a checkpoint the flags stay: one.
    void retry(int i,int place){
        auto& p=pc[size_t(i)];
        if(p.goes || p.begins)return;                                         // it is on its way already
        p.f.asks=place<0?Again::beginning:Again::checkpoint;p.goes=t;p.next=place;
    }
    void change(int i){
        auto& p=pc[size_t(i)];
        const auto ago=t-p.goes;
        if(ago>=520)p.f.asks=Again::no;
        if(ago<110)return;
        if(ago<600){p.f.running=false;p.f.script=0;p.f.lost=false;p.done.clear();p.runs.clear();return;}
        if(!p.f.running && !p.f.loading){p.f.running=true;p.f.script=kScript;++p.f.attempt;}
        if(ago<1700)return;
        p.f.loading=true;
        if(ago<1700+p.slow)return;
        CHECK(p.part.again()==Again::no);                                     // the AC's first update there
        p.f.loading=false;p.f.load+=uint32_t(i+1);p.awake=true;p.goes=0;p.begins=t+(p.next<0?p.opens:1);
        if(p.next<0){p.f.running=false;p.f.script=0;++p.f.attempt;}
    }
    void run(uint64_t ms){
        std::uniform_real_distribution<> any;
        for(const auto end=t+ms;t<end;t+=16){
            for(int i=0;i<int(pc.size());++i)if(here[size_t(i)]){
                auto& p=pc[size_t(i)];
                if(p.goes)change(i);
                if(p.begins && t>=p.begins)start(i,p.next,p.f.attempt);
                if(!p.begins && !p.goes){p.body(.016f);p.script(t);}
                p.f.down=p.downed;
                std::vector<uint64_t> all;
                for(int k=0;k<int(pc.size());++k)if(k!=i && here[size_t(k)])all.push_back(uint64_t(k+1));
                p.part.keep(all);
                p.part.step(p.f,t,[&](int n){return p.has(n);});
                if(const auto b=p.part.packet()){
                    longest=std::max(longest,b->size());
                    for(const auto to:all)for(int k=any(rng)<twice?2:1;k--;)if(any(rng)>=loss)mail.push_back({t+10+rng()%200,i,int(to)-1,*b});
                }
                p.work(t);
                switch(p.part.again()){
                case Again::no:break;
                case Again::beginning:p.part.begun();retry(i,-1);break;
                case Again::checkpoint:p.part.begun();retry(i,p.saved);break;
                }
            }
            for(size_t k=0;k<mail.size();)if(mail[k].due<=t){
                if(here[size_t(mail[k].to)] && here[size_t(mail[k].from)])CHECK(pc[size_t(mail[k].to)].part.hear(uint64_t(mail[k].from)+1,mail[k].bytes));
                mail[k]=std::move(mail.back());mail.pop_back();
            }else ++k;
        }
    }
    bool same() const {for(size_t i=1;i<pc.size();++i)if(here[i] && here[0] && pc[i].done!=pc[0].done)return false;return true;}
};

void theTable(const char* real){
    std::string why;
    const auto bad=[&](const std::string& t){why.clear();return !Table::read(t,&why) && !why.empty();};
    const auto* r=table().of(kScript);
    CHECK(r && r->ways.size()==6 && r->closing.size()==3 && r->closing[1].gates==(std::vector<uint16_t>{2300,2301}) && r->scenes.size()==1 && r->isWay(2350) && !r->isWay(3900));
    CHECK(r->events==(std::vector<uint16_t>{2300,2301,2302,2303,2350,2400,3120,3900,3950}) && r->matters(3900) && !r->matters(3901) && !r->matters(-1));
    CHECK(table().of(9995) && table().of(9995)->ways.empty() && !table().of(0) && !table().of(860));
    CHECK(bad("") && bad(file("")) && bad(file("W 1\n")) && bad(file("S 1\nW 2 1\n")) && bad(file("S 1\nW 1\nW 2\n")) && bad(file("S 1\nC 1 2 3\n")) && bad(file("S 1\nX 2\n")) && bad(file("S 1\nM 2\n")));
    CHECK(bad(file("S 1\nW 5000\n")) && bad(file("S 1\nW 70000\n")) && bad(file("S 1\nW  2\n")) && bad(file("S 1\nW x\n")) && bad(file("S 2\nS 1\n")) && bad(file("S 1\n\nS 2\n")) && bad(file("S 1\n",false)));
    auto t=file("S 100\nW 2100 2101\n");CHECK(Table::read(t));t[17]^=1;CHECK(bad(t) && why=="damaged");
    // What we decided ourselves: the zones that only one pilot is in, a door behind one's own back, an enemy that nothing else wakes.
    const auto o=Table::read(file("S 460\nW 2003 2005\nS 1230\nW 2800 2810 3203\nC 2800 5 2800\nC 2810 4 2810\n"));
    CHECK(o && o->of(460)->ways==(std::vector<uint16_t>{2003,2702,2720}) && o->of(1230)->ways==(std::vector<uint16_t>{2800}) && o->of(1230)->closing.size()==1 && o->of(1230)->matters(2800) && !o->of(1230)->matters(2810));
    std::mt19937 g{5};
    const auto whole=file("S 9990\nW 2300 2301\nC 3900 1 2300\nM 3120 1\n");
    for(int i=0;i<50000;++i){auto x=whole;for(int k=1+int(g()%4);k--;)x[g()%x.size()]=char(g());if(g()%4==0)x.resize(g()%x.size());(void)Table::read(x);}
    if(!real)return;
    std::ifstream in(real,std::ios::binary);
    const auto all=Table::read(std::string{std::istreambuf_iterator<char>(in),{}},&why);
    if(!all)std::fprintf(stderr,"%s\n",why.c_str());
    CHECK(all);
    size_t ways=0,most=0,closing=0;
    for(const auto& x:all->all()){ways+=x.ways.size();most=std::max(most,x.ways.size());closing+=x.closing.size();CHECK(65+13*CatchUp::kMarks+8*x.ways.size()<=1100);}
    std::printf("the player's own file: %zu missions, %zu ways, most %zu, %zu closing\n",all->all().size(),ways,most,closing);
}
// One goes on, the others stay where they are.
void oneAhead(int n,double loss,double twice){
    Squad q(n,loss,twice);
    q.run(2000);
    auto& a=q.pc[0];
    a.fly(105);q.run(6000);
    CHECK(q.same() && a.has(kFirst));
    for(int i=1;i<n;++i)CHECK(q.pc[size_t(i)].moves==0 && q.pc[size_t(i)].f.at->z==float(i)*15 && q.pc[size_t(i)].part.isBehind());   // nobody is moved on the way
    // Through the door, which shuts a second later. The others are set down inside, on his way, in different places.
    a.fly(380);q.run(13000);
    CHECK(q.same() && a.has(kWall) && a.moves==0);
    for(int i=1;i<n;++i){
        const auto& p=q.pc[size_t(i)];
        CHECK(p.moves==1 && p.f.at->z>291 && p.f.at->z<381 && std::fabs(p.yaw)<.01f && !p.part.isBehind() && p.f.place==1);
        for(int k=0;k<n;++k)if(k!=i)CHECK(apart(*p.f.at,*q.pc[size_t(k)].f.at)>=11);
    }
    // The scene comes for all, once, and the game itself puts them down.
    a.fly(505);q.run(10000);
    CHECK(q.same() && a.has(kScene) && a.f.at->x==1000);
    for(int i=1;i<n;++i){const auto& p=q.pc[size_t(i)];CHECK(p.moves==1 && p.f.at->x==1000 && p.f.place==2 && std::count(p.done.begin(),p.done.end(),kScene)==1 && !p.part.isBehind());}
    CHECK(q.longest<1100);
}
// Together: nobody is moved, and nothing is taken as met for long.
void together(double loss){
    Squad q(4,loss);
    for(auto& p:q.pc)p.fly(505);
    q.run(26000);
    CHECK(q.same());
    for(auto& p:q.pc)CHECK(p.moves==0 && p.has(kScene) && p.f.at->x==1000);
}
// A few seconds behind, on the way there: he gets through by himself, or he is set down inside when the door was faster.
void aLittleBehind(){
    for(const float gap:{10.f,30.f,60.f,150.f}){
        Squad q(2);
        q.pc[0].f.at->z=gap;q.pc[1].f.at->z=0;
        q.pc[0].fly(400);q.pc[1].fly(400);
        q.run(16000);
        CHECK(q.same() && q.pc[0].moves==0 && q.pc[1].f.at->z>291);
        if(gap<=10)CHECK(q.pc[1].moves==0);
        CHECK(q.pc[1].moves==(gap>=150) || (gap==60 && q.pc[1].moves<=1));
    }
}
// Who looks around somewhere stays there while no way shuts.
void explorer(){
    Squad q(2);
    q.pc[1].f.at=Vec3{-80,0,-300};q.pc[1].goal=-300;
    q.pc[0].fly(200);q.run(80000);
    CHECK(q.same() && q.pc[1].moves==0 && q.pc[1].f.at->z==-300);
    // The way shuts long after the last area: still, nobody is left outside.
    for(auto& p:q.pc)p.wallAfter=90000;
    q.pc[0].fly(380);q.run(80000);
    CHECK(q.pc[1].has(kDoor) && !q.pc[1].has(kWall) && q.pc[1].moves==0 && q.pc[1].f.at->z==-300);
    q.run(25000);
    CHECK(q.same() && q.pc[1].has(kWall) && q.pc[1].moves==1 && q.pc[1].f.at->z>291);
}
// Shot down before the door, and one shot down inside: carried along as he is.
void downed(){
    Squad q(3);
    q.pc[1].downed=true;
    q.pc[0].fly(380);q.run(20000);
    CHECK(q.pc[1].moves==1 && q.pc[1].downed && q.pc[1].f.at->z>291 && apart(*q.pc[1].f.at,*q.pc[0].f.at)<100);
    q.pc[0].fly(505);q.run(10000);
    CHECK(q.pc[1].downed && q.pc[1].f.at->x==1000 && q.same());
    // Halfway: the one ahead goes down right behind the door, the other one is far.
    Squad p(2);
    p.pc[0].fly(301);
    while(!p.pc[0].has(kDoor))p.run(16);
    p.pc[0].downed=true;p.run(12000);
    CHECK(p.same() && p.pc[1].moves==1 && p.pc[1].f.at->z>291);
}
// The line is gone for a while: everybody goes on alone, and comes along when it is back. One leaves: the rest go on.
void line(){
    Squad q(3);
    q.run(1000);q.loss=1;
    q.pc[0].fly(400);q.run(15000);
    CHECK(q.pc[0].has(kWall) && !q.pc[1].has(kFirst) && q.pc[1].moves==0);
    q.loss=.3;q.run(15000);
    CHECK(q.same() && q.pc[1].moves==1 && q.pc[2].moves==1);
    for(int i=0;i<3;++i)CHECK(q.pc[size_t(i)].f.at->z>291 && apart(*q.pc[size_t(i)].f.at,*q.pc[size_t((i+1)%3)].f.at)>=11);   // three places
    q.here[0]=false;q.pc[1].fly(505);q.run(10000);
    CHECK(q.pc[1].done==q.pc[2].done && q.pc[2].has(kScene));
    // Alone: the part does nothing at all.
    q.here[1]=false;q.pc[2].fly(205);q.run(8000);
    CHECK(q.pc[2].has(kNext) && q.pc[2].moves==1);
}
// One begins again from the checkpoint: all do, from the same. A friend who comes later takes the squad's number, and nobody begins again for it.
void again(double loss){
    Squad q(3,loss);
    q.pc[0].fly(380);q.run(24000);
    CHECK(q.same() && q.pc[2].f.place==1);
    q.retry(1,1);q.run(8000);
    for(auto& p:q.pc)CHECK(p.round()==2 && p.tries==2 && p.f.resumed && p.f.place==1 && p.f.at->z>291);
    q.pc[0].fly(505);q.run(10000);CHECK(q.same() && q.pc[1].has(kScene));
    // From the beginning.
    q.retry(2,-1);q.run(8000);
    for(auto& p:q.pc)CHECK(p.round()==3 && p.tries==3 && !p.f.resumed && p.done.empty());
    // Two at the same time ask for it: one more try, not two.
    q.run(60000);q.retry(0,-1);q.retry(1,-1);q.run(8000);
    for(auto& p:q.pc)CHECK(p.round()==4 && p.tries==4);
    // One who comes later, after two tries of the friend: with him at once, and neither begins again for it.
    Squad p(2,loss);
    p.here[1]=false;p.run(2000);p.retry(0,-1);p.run(4000);p.retry(0,-1);p.run(4000);
    CHECK(p.pc[0].round()==3);
    p.here[1]=true;p.run(4000);
    CHECK(p.pc[0].round()==3 && p.pc[1].round()==3 && p.pc[0].tries==3 && p.pc[1].tries==1);
    p.pc[0].fly(105);p.run(6000);CHECK(p.pc[0].has(kFirst) && p.pc[1].has(kFirst) && p.pc[1].tries==1);
    // One who was out of the lobby for two tries of the others, in the middle of his own: the same.
    Squad o(2,loss);
    o.run(3000);o.here[1]=false;o.pc[1].part.keep(std::vector<uint64_t>{});o.retry(0,-1);o.run(4000);o.retry(0,-1);o.run(4000);
    o.here[1]=true;o.run(4000);CHECK(o.pc[0].round()==3 && o.pc[1].round()==3 && o.pc[0].tries==3 && o.pc[1].tries==1);
    // And he takes the friend along when he begins again himself.
    p.retry(1,-1);p.run(8000);CHECK(p.pc[0].round()==4 && p.pc[1].round()==4 && p.pc[0].tries==4 && p.pc[1].tries==2);
}
// Whatever is said, nobody is taken back twice in a row for a friend, and the numbers stay together: one who presses it again and again, one
// whose PC says a higher number with every world, and the game that says yes and does nothing.
void notTwice(double loss){
    Squad q(3,loss);q.run(3000);
    for(int k=0;k<5;++k){q.retry(0,-1);q.run(8000);for(auto& p:q.pc)CHECK(p.round()==k+2);}
    CHECK(q.pc[0].tries==6 && q.pc[1].tries==2 && q.pc[2].tries==2);
    // A minute of the mission, a step of it, or a failure in between: with him again.
    q.run(60000);q.retry(0,-1);q.run(8000);CHECK(q.pc[0].tries==7 && q.pc[1].tries==3 && q.pc[2].tries==3);
    q.pc[1].fly(105);q.run(8000);CHECK(q.same() && q.pc[0].has(kFirst));
    q.retry(0,-1);q.run(8000);CHECK(q.pc[0].tries==8 && q.pc[1].tries==4 && q.pc[2].tries==4);
    for(auto& p:q.pc){p.f.running=false;p.f.script=0;p.f.lost=true;}
    q.run(1000);q.retry(2,-1);q.run(8000);
    for(auto& p:q.pc)CHECK(p.f.running && p.round()==9);
    CHECK(q.pc[0].tries==9 && q.pc[1].tries==5 && q.pc[2].tries==5);
    // The world changes with nobody asking for it: the same try.
    q.pc[1].f.load+=7;q.run(3000);for(auto& p:q.pc)CHECK(p.round()==9);
    CHECK(!q.pc[0].part.round(12345) && !q.pc[0].part.round(0));
    // Asked for, and the old world stays.
    q.run(60000);q.pc[1].f.asks=Again::beginning;q.run(500);q.pc[1].f.asks=Again::no;q.run(20000);
    CHECK(q.pc[0].tries==10 && q.pc[2].tries==6 && q.pc[1].tries==6);
    for(auto& p:q.pc)CHECK(p.f.running && p.round()==10);
}
// The night of 2026-12-27: one of four has begun the last sortie once more by himself, and the counts were still up in the next one, where
// the four PCs come in one after the other. Here and there somebody hears nothing for a while.
void aNight(double loss){
    Squad q(4,loss);
    for(auto& p:q.pc)p.opens=6900,p.slow=100;
    q.run(5000);
    for(int i=0;i<4;++i)q.pc[size_t(i)].f.attempt=i==1?3:2;
    for(int i=0;i<4;++i){auto& p=q.pc[size_t(i)];p.f.mission=9001;p.f.running=false;p.f.script=0;}
    q.run(3000);
    for(int i=0;i<4;++i){auto& p=q.pc[size_t(i)];p.f.mission=kMission;p.f.loading=true;}
    q.run(1000);
    constexpr std::array<uint64_t,4> later{0,1500,900,2100};
    for(int i=0;i<4;++i){auto& p=q.pc[size_t(i)];p.f.loading=false;p.f.load+=uint32_t(i+1);p.awake=true;p.next=-1;p.begins=q.t+13000+later[size_t(i)];p.tries=0;++p.f.attempt;}
    q.run(120000);
    for(auto& p:q.pc)CHECK(p.f.running && p.tries==1 && p.round()==1);
    // One presses it: once for each of the others, and that is all.
    // In the old world, where the script says "begun" once more, it is still the old number.
    q.retry(2,-1);q.run(1200);CHECK(q.pc[2].f.running && q.pc[2].goes && q.pc[2].round()==1);q.run(120000);
    for(auto& p:q.pc)CHECK(p.f.running && p.tries==2 && p.round()==2);
}
// The load takes its time, and not the same on every PC: who hears of a friend's new try while his own is still coming does not begin once more.
void slowLoads(double loss){
    for(int first=0;first<3;++first){
        Squad q(3,loss);
        for(int i=0;i<3;++i)q.pc[size_t(i)].slow=std::array<uint64_t,3>{500,3000,9000}[size_t(i)];
        q.run(2000);q.retry(first,-1);q.run(25000);
        for(auto& p:q.pc)CHECK(p.f.running && p.round()==2 && p.tries==2);
        // Two ask for it themselves, one of them later.
        q.run(60000);
        q.retry(2,-1);q.run(400);if(q.pc[0].f.running)q.retry(0,-1);q.run(25000);
        for(auto& p:q.pc)CHECK(p.f.running && p.round()==3 && p.tries==3);
    }
}
// The friend leaves right after the door shut behind him: who was in a scene then is still set down on his way, if that ends soon.
// Later there is nobody to go to, and nothing looks for a place until a friend is back.
void leaves(){
    for(const uint64_t scene:{1000,9000}){
        Squad q(2);q.pc[0].fly(380);
        while(!q.pc[1].has(kDoor))q.run(16);
        q.pc[1].f.scene=true;
        while(!q.pc[1].has(kWall))q.run(16);
        q.here[0]=false;q.run(scene);
        CHECK(q.pc[1].moves==0);
        q.pc[1].f.scene=false;q.run(1000);
        CHECK(q.pc[1].moves==(scene<5000) && !q.pc[1].part.need().asked && (q.pc[1].f.at->z>291)==(scene<5000));
        q.here[0]=true;q.run(2000);
        CHECK(q.pc[1].moves==1 && q.pc[1].f.at->z>291 && !q.pc[1].part.isBehind());
    }
}
// Who has won is not taken back into the mission by a friend who has not.
void won(){
    for(const bool late:{false,true}){
        Squad q(2);q.pc[0].fly(505);q.run(24000);
        auto& f=q.pc[0].f;f.running=false;f.script=0;f.won=!late;
        q.retry(1,1);q.run(late?16:3000);
        f.won=true;q.run(5000);
        CHECK(q.pc[0].tries==1 && f.won && q.pc[1].tries==2);
    }
    // Who has lost it goes along.
    Squad q(2);q.run(2000);q.pc[0].f.running=false;q.pc[0].f.script=0;q.pc[0].f.lost=true;q.retry(1,-1);q.run(6000);CHECK(q.pc[0].tries==2 && q.pc[0].f.running && q.pc[0].round()==2);
}
// Two at the same time, each through something else: both are "behind" for a moment. The third one still has somebody to go to.
void crossed(){
    std::array<CatchUp,3> part{CatchUp{&table()},CatchUp{&table()},CatchUp{&table()}};std::array<Facts,3> f;std::array<std::vector<int>,3> done;
    for(size_t i=0;i<3;++i)f[i]={i+1,kMission,kScript,1,-1,uint32_t(i+1),true,false,false,true,Vec3{float(i)*100,0,i==2?100.f:400.f}};
    int asked=0;
    for(uint64_t t=1000;t<9000;t+=16){
        if(t==2008)done[0]={kFirst},done[1]={kDoor};
        if(t==4008)for(auto& d:done)d.push_back(kWall);
        for(size_t i=0;i<3;++i){
            if(i<2 && t>2008)f[i].at->z=std::min(460.f,400+float(t-2008)*.04f);
            part[i].step(f[i],t,[&](int n){return std::find(done[i].begin(),done[i].end(),n)!=done[i].end();});
            if(const auto b=part[i].packet())for(size_t k=0;k<3;++k)if(k!=i)CHECK(part[k].hear(i+1,*b));
            for(const auto [n,line]:part[i].wanted().second)part[i].forced(n,1),done[i].push_back(n);
        }
        if(const auto n=part[2].need();n.asked){++asked;const auto to=choose(n,Map{});CHECK(to && to->at.z>400 && (to->to==1 || to->to==2));}
    }
    CHECK(asked>100 && done[2].size()==3);
}
// Another checkpoint than the others' after a restart: with them again.
void otherPlace(){
    Squad q(2);
    q.pc[0].fly(505);q.run(24000);CHECK(q.pc[0].f.place==2);
    q.start(1,1,1);                         // it lost the second one
    q.run(12000);
    CHECK(q.same() && q.pc[1].f.at->x==1000);
}
// Three behind, one after the other over a slow line: nobody is set down on the trail of one who was outside himself.
void trails(){
    for(unsigned seed=1;seed<=12;++seed){
        Squad q(4,.4,.2);q.rng.seed(seed);
        q.run(1000);q.pc[0].fly(330);q.run(26000);
        CHECK(q.same());
        for(int i=1;i<4;++i)CHECK(q.pc[size_t(i)].moves==1 && q.pc[size_t(i)].f.at->z>291);
    }
}
// The place: what may have become of the friend's path since he walked it.
struct Two:Squad {
    Two(int n=2):Squad(n){}
    Pc& a(){return pc[0];}
    Pc& b(){return pc[1];}
    void toTheDoor(float on=380){run(1000);a().fly(on);while(!b().has(kWall))run(16);}
};
bool good(const Pc& p){return p.moves==1 && p.f.at->z>291 && p.map.foe(*p.f.at)>=12 && p.last && !p.last->blind;}
void safePlaces(){
    {   // The floor behind the door falls when he is over it: not into the hole.
        Two q;for(auto& p:q.pc)p.map.holes={{{-50,0,300},{50,0,372}}};
        q.toTheDoor();q.run(9000);
        CHECK(good(q.b()) && q.b().f.at->z>372 && q.b().f.at->y==0);
        // Everything has fallen, and he flies above it: nobody is sent after him, until he stands somewhere.
        Two r;for(auto& p:r.pc)p.map.holes={{{-500,0,291},{500,0,2000}}};
        r.a().up=30;r.toTheDoor();r.run(20000);CHECK(r.b().moves==0 && r.b().f.at->z<291);
        for(auto& p:r.pc)p.map.holes={{{-500,0,291},{500,0,390}}};
        r.a().up=0;r.a().fly(420);r.run(6000);CHECK(good(r.b()) && r.b().f.at->z>390);
    }
    {   // He flies all the way over solid ground: after a while the place in the air is good enough, over a floor.
        Two q;q.a().up=40;q.toTheDoor(480);q.run(3000);
        CHECK(q.b().moves==0);q.run(3000);
        CHECK(good(q.b()) && q.b().f.at->y==40);
        // One who is shot down cannot catch himself: to the ground below it.
        Two r;r.b().downed=true;r.a().up=40;r.toTheDoor(480);r.run(8000);
        CHECK(good(r.b()) && r.b().f.at->y==0 && r.b().downed);
    }
    {   // Something came down on the path, and a gate behind it: beside it, never on or in it.
        Two q;for(auto& p:q.pc)p.map.blocks={{{-20,0,340},{20,12,372}}};
        q.toTheDoor();q.run(9000);
        CHECK(good(q.b()) && q.b().f.at->y==0 && !Map::in(q.b().map.blocks[0],q.b().f.at->x,q.b().f.at->z));
        // Low enough to stand on, but it was not there when he walked: neither.
        Two r;for(auto& p:r.pc)p.map.blocks={{{-20,0,340},{20,3,372}}};
        r.toTheDoor();r.run(9000);
        CHECK(good(r.b()) && r.b().f.at->y==0);
    }
    {   // Enemies on the path: at least 30 m away; after a while 20, then 12, but never on top of one.
        Two q;for(auto& p:q.pc)p.map.foes={{0,0,372},{0,0,355}};
        q.toTheDoor();q.run(9000);
        CHECK(good(q.b()) && q.b().map.foe(*q.b().f.at)>=20);
        Two r;for(auto& p:r.pc)for(float z=291;z<420;z+=20)p.map.foes.push_back({0,0,z});       // everywhere
        r.toTheDoor();r.run(30000);CHECK(r.b().moves==0 || r.b().map.foe(*r.b().f.at)>=12);
        for(auto& p:r.pc)p.map.foes.clear();r.run(2000);CHECK(r.b().moves==1);
    }
    {   // The friend stops right behind the door: beside him, not back through the wall.
        for(const float stop:{301.f,305.f,309.f}){Two q;q.toTheDoor(stop);q.run(9000);CHECK(good(q.b()) && apart(*q.a().f.at,*q.b().f.at)>=11);}
    }
    {   // Three outside, one friend in a narrow place: three places, or as many as there are.
        Two q(4);for(auto& p:q.pc)p.map.blocks={{{-200,0,280},{-6,50,500}},{{6,0,280},{200,50,500}}};
        q.toTheDoor(330);q.run(20000);
        for(int i=1;i<4;++i)CHECK(q.pc[size_t(i)].moves==1 && q.pc[size_t(i)].f.at->z>291 && std::fabs(q.pc[size_t(i)].f.at->x)<6);
    }
    {   // So far ahead that this PC has no map there: what a friend has stood on, once, and it is said.
        Two q;q.b().f.at=Vec3{0,0,-600};q.b().goal=-600;q.b().map.loaded=false;
        q.toTheDoor();q.run(6000);
        CHECK(q.b().moves==1 && q.b().last->blind && q.b().f.at->z>291);
        // The same with him in the air: nothing to go by.
        Two r;r.b().map.loaded=false;r.a().up=30;r.toTheDoor();r.run(20000);CHECK(r.b().moves==0);
    }
}
// Who is in the middle of something.
void moments(){
    {   // A boost is let end; one that does not end is not waited for.
        Two q;q.b().f.boost=true;q.toTheDoor();const auto t=q.t;q.run(1500);CHECK(q.b().moves==0);
        q.b().f.boost=false;q.run(300);CHECK(good(q.b()) && q.b().movedAt<t+2000);
        Two r;r.b().f.boost=true;r.toTheDoor();const auto u=r.t;r.run(6000);CHECK(good(r.b()) && r.b().movedAt>=u+2900 && r.b().movedAt<u+4000);
    }
    {   // A scene of his own: afterwards.
        Two q;q.run(1000);q.b().f.scene=true;q.a().fly(380);q.run(30000);CHECK(q.b().moves==0);
        q.b().f.scene=false;q.run(3000);CHECK(good(q.b()));
        // The friend is in one: where he stands now says nothing. Afterwards beside him.
        Two r;r.toTheDoor();r.a().f.scene=true;const int before=r.b().moves;r.run(8000);
        CHECK(before || r.b().moves==0 || r.b().movedAt<r.t-7000);
        r.a().f.scene=false;r.run(8000);CHECK(good(r.b()));
    }
    {   // He has no AC for a moment (it is built anew): nothing happens until he has.
        Two q;const auto at=q.b().f.at;q.b().f.at.reset();q.toTheDoor();q.run(6000);CHECK(q.b().moves==0);q.b().f.at=at;q.run(3000);
        CHECK(good(q.b()));
    }
    {   // He came along by himself after the way was opened for him, and stands beside the door when it shuts, on either side.
        for(const float z:{270.f,286.f,296.f,330.f}){
            Two q;for(auto& p:q.pc)p.wallAfter=9000;
            q.b().f.at=Vec3{0,0,150};q.b().goal=150;
            q.a().fly(301);while(!q.b().has(kDoor))q.run(16);
            q.a().fly(340);q.b().fly(z,60);q.run(7000);
            CHECK(!q.b().closed && q.b().f.at->z==z);
            q.run(9000);
            CHECK(q.b().closed && q.b().f.at->z>291 && q.b().moves==(z<290) && !q.b().part.isBehind());
            if(z>290)CHECK(q.b().f.at->z==z);
        }
    }
    {   // Everybody shot down but one, who goes on: with him, on the ground, not on each other.
        Two q(4);for(int i=1;i<4;++i)q.pc[size_t(i)].downed=true;
        q.toTheDoor();q.run(16000);
        for(int i=1;i<4;++i){CHECK(q.pc[size_t(i)].moves==1 && q.pc[size_t(i)].f.at->z>291 && q.pc[size_t(i)].f.at->y==0);
            for(int k=0;k<i;++k)CHECK(apart(*q.pc[size_t(i)].f.at,*q.pc[size_t(k)].f.at)>=11);}
    }
}
// The parts alone, with a script by hand: events that wait, go on, and end. Lines as the game counts them: waiting at instruction 2 is line 3.
struct Bench {
    struct One{CatchUp part{&table()};Facts f;std::vector<int> done;std::map<int,Now> runs;std::vector<std::pair<int,int>> forced;bool twice=false;};
    std::array<One,2> pc;
    uint64_t t=1000;
    Bench(){for(size_t i=0;i<2;++i)pc[i].f={i+1,kMission,kScript,1,-1,uint32_t(i+1),true,false,false,true,Vec3{0,0,i?0.f:400.f}};}
    One& friendly(){return pc[0];}
    One& pilot(){return pc[1];}
    void wait(int n,int line,bool asks=true){for(auto& p:pc)p.runs[n]={uint16_t(n),uint16_t(line),asks};}
    static void on(One& p,int n,int line,bool asks=false){p.runs[n]={uint16_t(n),uint16_t(line),asks};}
    static void end(One& p,int n){p.runs.erase(n);p.done.push_back(n);}
    void run(uint64_t ms){
        for(const auto stop=t+ms;t<stop;t+=16){
            pc[0].f.at->z+=.4f;                                   // he walks on
            for(size_t i=0;i<2;++i){
                auto& p=pc[i];
                p.part.step(p.f,t,[&](int n){return std::find(p.done.begin(),p.done.end(),n)!=p.done.end();});
                if(const auto b=p.part.packet())CHECK(pc[1-i].part.hear(i+1,*b));
                for(const auto [n,line]:p.part.wanted().second)if(const auto r=p.runs.find(n);r!=p.runs.end() && r->second.asks && r->second.line<line){
                    p.part.forced(n,r->second.line);p.forced.push_back({n,r->second.line});r->second={uint16_t(n),uint16_t(r->second.line+1),p.twice && r->second.line==1};
                }
                if(t%96<16)if(const auto row=p.part.watched()){std::vector<Now> all;for(const auto& [n,e]:p.runs)all.push_back(e);p.part.running(row,all);}
            }
        }
    }
    bool shut(int i) const {return pc[size_t(i)].part.need().asked;}
};
void steps(){
    {   // A lift: it starts for both when the friend has pressed the button, not when his ride is over. Then it shuts, while the event still runs.
        Bench b;b.wait(kLift,1);b.run(2000);CHECK(b.pilot().forced.empty());
        Bench::on(b.friendly(),kLift,2);const auto at=b.t;b.run(400);
        CHECK(b.pilot().forced==(std::vector<std::pair<int,int>>{{kLift,1}}) && b.pilot().part.isBehind() && !b.friendly().part.isBehind() && b.t<at+500);
        b.run(3000);CHECK(!b.shut(1));
        for(auto& p:b.pc)Bench::on(p,kLift,3);                    // it waits just before the door comes: nothing is shut yet
        b.run(3000);CHECK(!b.shut(1) && !b.shut(0));
        Bench::on(b.pilot(),kLift,4);Bench::on(b.friendly(),kLift,4);b.run(1500);
        const auto n=b.pilot().part.need();CHECK(n.asked && !n.spots.empty() && !b.shut(0) && choose(n,Map{})->at.z>400);
        b.pilot().part.settled(choose(n,Map{}));CHECK(!b.pilot().part.isBehind());
        Bench::end(b.pilot(),kLift);Bench::end(b.friendly(),kLift);b.run(2000);CHECK(!b.shut(1) && !b.shut(0));
    }
    {   // It asks twice: only what the friend is past.
        Bench b;b.wait(kLift,1);b.run(1000);
        Bench::on(b.friendly(),kLift,2,true);b.run(1000);Bench::on(b.pilot(),kLift,2,true);b.run(3000);
        CHECK(b.pilot().forced.size()==1);
        Bench::end(b.friendly(),kLift);b.run(1000);CHECK(b.pilot().forced.size()==2 && b.pilot().forced[1]==std::pair(int(kLift),2));
    }
    {   // Both things it asks for are met for him between two looks: he was not there for either.
        Bench b;b.pilot().twice=true;b.wait(kLift,1);b.run(1000);
        Bench::end(b.friendly(),kLift);b.run(1000);
        CHECK(b.pilot().forced==(std::vector<std::pair<int,int>>{{kLift,1},{kLift,2}}) && b.pilot().part.isBehind());
        for(auto& p:b.pc)Bench::on(p,kLift,4);b.run(500);CHECK(b.shut(1) && !b.shut(0));
    }
    {   // A round that is over here while the friend is still in it: he is not ahead by it. In a world that has begun anew he is.
        Bench b;b.wait(kSide,1);b.run(1000);
        for(auto& p:b.pc)Bench::on(p,kSide,3);b.run(1000);CHECK(b.pilot().forced.empty());
        b.pilot().runs.erase(kSide);b.run(500);Bench::on(b.pilot(),kSide,1,true);b.run(2000);CHECK(b.pilot().forced.empty());
        b.pilot().runs.clear();b.pilot().f.load+=1;b.run(1000);Bench::on(b.pilot(),kSide,1,true);b.run(2000);
        CHECK(b.pilot().forced==(std::vector<std::pair<int,int>>{{kSide,1}}));
    }
    {   // An event that begins again: what was met for him in the round before does not count for what he does himself now.
        Bench b;b.pilot().twice=true;b.wait(kSide,1);b.run(1000);
        Bench::on(b.friendly(),kSide,3);b.run(1000);CHECK(b.pilot().forced.size()==2 && b.pilot().part.isBehind());
        Bench::on(b.friendly(),kSide,1,true);b.run(700);b.wait(kSide,1);b.run(1000);CHECK(b.pilot().forced.size()==2);
        Bench::on(b.pilot(),kSide,2);b.run(1000);CHECK(!b.pilot().part.isBehind());
    }
    {   // He did the last one of the ways himself: a way elsewhere that a friend has opened does not make him one who is outside.
        Bench b;b.pilot().f.at=Vec3{0,0,390};
        for(auto& p:b.pc)p.done={kFirst};b.wait(kDoor,1);b.wait(kSide,1);b.run(1000);
        for(auto& p:b.pc)Bench::on(p,kDoor,2);b.run(300);for(auto& p:b.pc)Bench::end(p,kDoor);b.run(500);
        b.friendly().f.at=Vec3{900,0,-900};b.run(100);Bench::end(b.friendly(),kSide);b.run(1000);
        CHECK(b.pilot().forced.size()==1 && b.pilot().part.isBehind());
        for(auto& p:b.pc)p.done.push_back(kWall);b.run(500);CHECK(!b.shut(0) && !b.shut(1));
    }
    {   // The other way round: something of his own elsewhere does not bring him inside.
        Bench b;b.wait(kFirst,1);b.wait(kSide,1);b.run(1000);
        Bench::end(b.friendly(),kFirst);b.run(1000);Bench::end(b.pilot(),kFirst);b.wait(kDoor,1);b.run(200);
        Bench::end(b.friendly(),kDoor);b.run(1000);Bench::end(b.pilot(),kDoor);b.run(200);
        Bench::on(b.pilot(),kSide,2);b.run(200);Bench::end(b.pilot(),kSide);b.run(1000);
        for(auto& p:b.pc)p.done.push_back(kWall);b.run(500);CHECK(b.shut(1) && !b.shut(0));
    }
    for(const uint64_t begun:{12000ull,2000ull}){             // A wall that comes by itself, and a moment later the way on; in the setting up of a mission it means nothing.
        Bench b;b.wait(kFirst,1);b.run(begun);
        for(auto& p:b.pc)p.done.push_back(kLoose);b.run(1000);CHECK(!b.shut(1));
        Bench::on(b.friendly(),kFirst,2);b.run(500);Bench::end(b.friendly(),kFirst);Bench::end(b.pilot(),kFirst);b.run(1500);
        CHECK(b.shut(1)==(begun>10000) && !b.shut(0));
    }
    {   // The way first, and then that wall.
        Bench b;b.wait(kFirst,1);b.run(12000);Bench::end(b.friendly(),kFirst);b.run(1000);Bench::end(b.pilot(),kFirst);b.run(60000);CHECK(!b.shut(1));
        for(auto& p:b.pc)p.done.push_back(kLoose);b.run(500);CHECK(b.shut(1) && !b.shut(0));
    }
    {   // Both walk through at the same time: neither is met for the other.
        Bench b;b.pilot().f.at=Vec3{5,0,400};b.wait(kLift,1);b.run(1000);
        for(auto& p:b.pc)Bench::on(p,kLift,2);b.run(500);for(auto& p:b.pc)Bench::on(p,kLift,4);b.run(1000);
        CHECK(!b.shut(0) && !b.shut(1) && b.pilot().forced.empty() && b.friendly().forced.empty());
    }
}
void strangers(){
    CatchUp c{&table()};
    Facts f{1,kMission,kScript,1,-1,5,true,false,false,true,Vec3{1,2,3}};
    c.step(f,1000,[](int n){return n==kFirst;});
    const auto b=c.packet();
    CHECK(b && (*b)[0]==kCatchUp && c.doneHere()==1);
    CatchUp d{&table()};f.self=2;f.load=9;d.step(f,1000,[](int){return false;});
    CHECK(d.hear(1,*b));d.step(f,1010,[](int){return false;});
    CHECK(d.wanted().first==kScript && d.wanted().second.size()==1 && d.wanted().second[0].event==kFirst && d.wanted().second[0].line==CatchUp::kDone);
    CHECK(d.hear(1,*b));                    // twice: nothing new
    for(size_t n=0;n<b->size();++n)CHECK(!d.hear(1,std::span(*b).first(n)));                       // cut off
    auto x=*b;x.push_back(0);CHECK(!d.hear(1,x));                                                   // too long
    x=*b;x[0]=0x54;CHECK(!d.hear(1,x));x=*b;x[1]=1;CHECK(!d.hear(1,x));                            // another kind, the version before
    std::mt19937 r{3};
    for(int i=0;i<200000;++i){x=*b;for(int k=1+int(r()%4);k--;)x[r()%x.size()]=uint8_t(r());(void)d.hear(1,x);d.step(f,1020,[](int){return false;});for(const auto& n:d.wanted().second)CHECK(table().of(kScript)->isWay(n.event));}
    // Another mission: nothing of it counts here.
    CatchUp e{&table()};f.mission=2010;f.script=9995;e.step(f,1000,[](int){return false;});CHECK(e.hear(1,*b));e.step(f,1010,[](int){return false;});CHECK(e.wanted().second.empty());
    // In the garage: no row, no events.
    CatchUp g{&table()};f.mission=9001;f.script=0;f.running=false;g.step(f,1000,[](int){return true;});CHECK(g.packet() && g.doneHere()==0 && !g.need().asked);
    // Without the file of the setup: nothing.
    CatchUp h;f.mission=kMission;f.script=kScript;f.running=true;h.step(f,1000,[](int){return true;});CHECK(h.hear(1,*b) && h.wanted().second.empty() && !h.watched() && !h.need().asked);
}
}
// A zone that he has to leave again (850: 3003): what hangs on it is on while somebody is in there, on everybody's PC. The one in there makes that wait himself.
void zone(){
    static const auto own=Table::read(file("S 850\nW 2050 3003\nC 2055 12 3003\n"));CHECK(own);
    struct One{CatchUp part{&*own};Facts f;int line=1;bool in=false,flag=false,shut=false;uint64_t on=0,off=0;std::vector<int> forced;};
    // in, out: when the first one comes in and leaves; gone: when he is not heard any more
    const auto play=[&](uint64_t in,uint64_t out,uint64_t gone,auto&& judge){
        std::array<One,3> pc;
        for(size_t i=0;i<3;++i)pc[i].f={i+1,8500,850,1,-1,uint32_t(i+1),true,false,false,true,Vec3{0,0,i?float(i)*15:400.f}};
        for(uint64_t t=1000;t<20000;t+=16){
            pc[0].in=t>=in && t<out;pc[0].f.at->z+=.2f;
            for(size_t i=0;i<3;++i){
                auto& p=pc[i];
                if(i==0 && t>=gone)continue;
                if(t>=15000)p.shut=true;
                p.part.step(p.f,t,[&](int n){return (n==3003 && p.line==0) || (n==2055 && p.shut);});
                if(const auto b=p.part.packet())for(size_t k=0;k<3;++k)if(k!=i)CHECK(pc[k].part.hear(i+1,*b));
                // The game's thread: what is taken as met, what is not to be left yet, and then the event itself.
                bool met=false;
                for(const auto [n,line]:p.part.wanted().second)if(n==3003 && p.line && p.line<line){met=true;p.forced.push_back(p.line);p.part.forced(3003,p.line);}
                const auto stay=p.part.stays();
                const bool kept=std::find(stay.begin(),stay.end(),3003)!=stay.end();
                if(p.line==1 && (p.in || met))p.line=3,p.flag=true,p.on=t;
                else if(p.line==3 && (met || (!p.in && !kept)))p.line=0,p.flag=false,p.off=t;
                if(t%96<16)if(const auto row=p.part.watched()){std::vector<Now> all;if(p.line)all.push_back({3003,uint16_t(p.line),true});p.part.running(row,all);}
            }
        }
        judge(pc);
    };
    play(4000,9000,99999,[](auto& pc){
        CHECK(pc[0].forced.empty() && pc[0].on<4020 && pc[0].off>=9000 && pc[0].off<9020 && !pc[0].part.isBehind() && !pc[0].part.need().asked);
        for(int i=1;i<3;++i){auto& p=pc[size_t(i)];CHECK(p.forced==std::vector<int>{1} && p.on<5000 && p.off>=9000 && p.off<10000 && p.part.isBehind() && p.part.need().asked);}
    });
    // Straight through: long enough for whoever looks at it once a second.
    play(4000,4050,99999,[](auto& pc){
        CHECK(pc[0].forced.empty() && pc[0].off<4080);
        for(int i=1;i<3;++i){auto& p=pc[size_t(i)];CHECK(p.on && p.off>=p.on+1900 && p.off<p.on+2200 && p.on<5000);}
    });
    // Nobody hears of him any more while he is in there: not for ever.
    play(4000,18000,7000,[](auto& pc){for(int i=1;i<3;++i){auto& p=pc[size_t(i)];CHECK(p.on && p.off>=7000 && p.off<13000);}});
    // The other one with such an event is in the player's own table, too.
    CHECK(ours::leaves(850,3003)==3 && ours::leaves(80,3440)==9 && !ours::leaves(850,2050) && !ours::leaves(9990,3003));
}
int main(int count,char** args){
    theTable(count>1?args[1]:nullptr);
    for(int n=2;n<=4;++n){oneAhead(n,0,0);oneAhead(n,.3,.3);}
    together(0);together(.3);
    aLittleBehind();explorer();downed();line();again(0);again(.3);slowLoads(0);slowLoads(.3);notTwice(0);notTwice(.3);aNight(0);aNight(.3);leaves();otherPlace();trails();won();crossed();safePlaces();moments();steps();zone();strangers();
    std::puts("coop catch up: ok");
}
