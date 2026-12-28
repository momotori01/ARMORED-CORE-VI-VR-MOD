// The game's side of the catching up, in a memory laid out like the game's. docs/coop_catch_up.md
#include "coop_catch_up_live.hpp"
#include <cstdio>
#include <cstdlib>
#include <map>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"catch up native line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
namespace {
using namespace ac6::catchup;
namespace mem=ac6::mem;
std::string file(std::string text){
    text="AC6CATCHUP 2\n"+text;
    uint32_t f=0x811C9DC5;for(const char c:text)f=(f^uint8_t(c))*0x01000193u;
    char t[16];std::snprintf(t,sizeof t,"END %08x\n",f);
    return text+t;
}
const std::string kFile=file("S 9990\nW 2300 2301 2302 2303 2999\nC 3900 1 2300\n");
const Table& table(){static const auto t=Table::read(kFile);CHECK(t);return *t;}
constexpr uintptr_t kBase=0x140000000,kSystem=0x20000000,kPlayer=0x30000000;
struct World final:mem::Memory {
    mutable std::map<uintptr_t,uint8_t> bytes;
    mutable int writes=0;
    bool read(uintptr_t a,void* out,size_t n) const noexcept override {
        for(size_t i=0;i<n;++i){const auto b=bytes.find(a+i);if(b==bytes.end())return false;static_cast<uint8_t*>(out)[i]=b->second;}
        return true;
    }
    bool write(uintptr_t a,const void* in,size_t n) const noexcept override {
        for(size_t i=0;i<n;++i)if(!bytes.count(a+i))return false;
        for(size_t i=0;i<n;++i)bytes[a+i]=static_cast<const uint8_t*>(in)[i];
        ++writes;return true;
    }
    uintptr_t base() const noexcept override {return kBase;}
    void block(uintptr_t a,size_t n){for(size_t i=0;i<n;++i)bytes.try_emplace(a+i,uint8_t{});}
    template<class T> void poke(uintptr_t a,const T& v){const auto p=reinterpret_cast<const uint8_t*>(&v);for(size_t i=0;i<sizeof v;++i)bytes[a+i]=p[i];}
    template<class T> T peek(uintptr_t a) const {T v{};CHECK(read(a,&v,sizeof v));return v;}
    World(){
        for(const auto& s:kSites)for(size_t i=0;i<s.size;++i)poke(kBase+s.rva+i,s.bytes[i]);
        for(const auto& k:kPersonal)poke<uintptr_t>(kBase+k.vt+8,kBase+k.judge);
        poke<uintptr_t>(kBase+rva::ScriptSystem,kSystem);block(kSystem,0xD8);poke<uintptr_t>(kSystem+off::Script_Run,kBase+rva::ScriptRun);
    }
    uintptr_t last=0,made=0x21000000;
    // An event that waits for the conditions `kinds` (0: one that is not about the player).
    std::vector<uintptr_t> event(uint32_t number,std::vector<uint32_t> kinds,bool ofTheScript=true){
        const auto e=made;made+=0x1000;block(e,0xC0);
        poke<uintptr_t>(e,kBase+(ofTheScript?rva::EventVt:0x387D3B0));poke<uint32_t>(e+off::Event_Number,number);
        poke<uintptr_t>(last?last+off::Event_Next:kSystem,e);last=e;
        std::vector<uintptr_t> all;
        uintptr_t before=e+off::Event_First;
        for(const auto k:kinds){const auto c=made;made+=0x100;block(c,0x60);poke<uintptr_t>(c,kBase+(k?k:0x387B958));poke<uintptr_t>(before,c);before=c+off::Cond_Next;all.push_back(c);}
        return all;
    }
};
struct {int places=0,views=0,resumes=0,restarts=0;std::array<float,4> at{},turn{};float yaw=0;bool ok=true;} seen;
void* placed;
// A floor at y=0 from z=0 on (when it is there), and a wall at x=50.
struct {bool there=true;int calls=0;} ground;
bool ray(void* world,uint32_t what,const float* a,const float* w,float* hit,float* normal,void* p,void* q,void* r,void* s){
    CHECK(world==reinterpret_cast<void*>(uintptr_t(0x36000000)) && what==0x48 && !((uintptr_t(a)|uintptr_t(w)|uintptr_t(hit)|uintptr_t(normal))&15) && !p && !q && !r && !s && a[3]==1 && w[3]==0);
    ++ground.calls;
    if(!ground.there)return false;
    const auto put=[&](float t,float nx,float ny){for(int k=0;k<3;++k)hit[k]=a[k]+w[k]*t;hit[3]=1;normal[0]=nx;normal[1]=ny;normal[2]=normal[3]=0;return true;};
    if(w[0]!=0 && (50-a[0])/w[0]>=0 && (50-a[0])/w[0]<=1)return put((50-a[0])/w[0],-1,0);
    if(w[1]<0 && a[1]>=0 && a[1]+w[1]<=0 && a[2]>=0)return put(-a[1]/w[1],0,1);
    return false;
}
Carrier::Calls calls(){
    return {+[](void* c,const float* at,const float* turn,bool b){CHECK(b && !(uintptr_t(at)&15) && !(uintptr_t(turn)&15));placed=c;++seen.places;std::copy_n(at,4,seen.at.begin());std::copy_n(turn,4,seen.turn.begin());},
            +[](float p,float y,bool a,bool b){CHECK(p==0 && a && !b);++seen.views;seen.yaw=y;},
            +[]{++seen.resumes;return seen.ok;},+[]{++seen.restarts;return seen.ok;},ray};
}
void marks(){
    World w;
    CHECK(fits(w));
    CHECK(firstNumber(9990)==2199900000u && firstNumber(30)==2100300000u && firstNumber(1230)==2112300000u);
    constexpr uint32_t area=0x387BF20,nearby=0x3877540;
    const auto a=w.event(2199902300,{area,0});
    const auto b=w.event(2199902301,{nearby,area});
    const auto other=w.event(2199902302,{area});
    const auto foreign=w.event(2106402300,{area});              // the same number in another script
    const auto system=w.event(2199902300,{area},false);         // not a script's
    const auto taken=w.event(2199902303,{area});w.poke<uint8_t>(taken[0]+off::Cond_Taken,uint8_t(0x81));
    std::vector<int> told;
    const std::array<Want,4> want{{{2300,CatchUp::kDone},{2301,CatchUp::kDone},{2303,CatchUp::kDone},{2999,CatchUp::kDone}}};
    CHECK(takeAsMet(w,9990,want,[&](int n,int line){CHECK(line==0);told.push_back(n);})==4 && told==(std::vector<int>{2300,2301,2303}));
    const auto mark=[&](uintptr_t c){return w.peek<uint8_t>(c+off::Cond_Taken);};
    CHECK(mark(a[0])==3 && mark(a[1])==0 && mark(b[0])==3 && mark(b[1])==3 && mark(other[0])==0 && mark(foreign[0])==0 && mark(system[0])==0 && mark(taken[0])==0x83);
    // Again: nothing is written twice.
    w.writes=0;CHECK(takeAsMet(w,9990,want,[](int,int){})==0 && w.writes==0);
    CHECK(takeAsMet(w,9990,{},[](int,int){CHECK(false);})==0 && takeAsMet(w,0,want,[](int,int){CHECK(false);})==0);
    // Where they are, and a friend who is only a part of the way further: what comes after that is not met.
    const auto at=[&](uintptr_t c,int32_t line){w.poke<int32_t>(c-0x1000+off::Event_Line,line);};
    at(a[0],3);w.poke<uint8_t>(a[0]+off::Cond_Taken,uint8_t(0));
    const std::array<Want,1> three{{{2300,3}}},four{{{2300,4}}};
    CHECK(takeAsMet(w,9990,three,[](int,int){CHECK(false);})==0 && mark(a[0])==0);
    CHECK(takeAsMet(w,9990,four,[](int n,int line){CHECK(n==2300 && line==3);})==1 && mark(a[0])==3);
    const auto now=lookAt(w,*table().of(9990));
    CHECK(now.size()==4 && now[0].event==2300 && now[0].line==3 && now[0].asks && now[1].event==2301 && !now[1].line);
    // The wait until he has left a zone: held while a friend is in there, then the game's own again. Not the wait before it, not another event, not what was taken as met.
    {
        World z;const auto in=z.event(2108503003,{area});const auto other3=z.event(2108502050,{area});
        const auto of=[&](uintptr_t c){return z.peek<uint8_t>(c+off::Cond_Taken);};
        const std::array<uint16_t,1> stay{3003};
        holdIn(z,850,stay);CHECK(of(in[0])==0 && of(other3[0])==0);
        z.poke<int32_t>(in[0]-0x1000+off::Event_Line,3);z.poke<int32_t>(other3[0]-0x1000+off::Event_Line,3);
        holdIn(z,850,stay);CHECK(of(in[0])==1 && of(other3[0])==0);
        z.writes=0;holdIn(z,850,stay);CHECK(!z.writes);
        holdIn(z,850,{});CHECK(of(in[0])==0);
        z.writes=0;holdIn(z,850,{});CHECK(!z.writes);
        z.poke<uint8_t>(in[0]+off::Cond_Taken,uint8_t(3));holdIn(z,850,{});CHECK(of(in[0])==3);
        holdIn(z,9990,stay);holdIn(z,0,stay);CHECK(of(in[0])==3);
    }
    // The hits of 680 are somebody else's work.
    const auto hit=w.event(2106802300,{kHitVt});
    CHECK(takeAsMet(w,680,want,[](int,int){CHECK(false);})==0 && mark(hit[0])==0);
    // A list that ends in itself, and one that is broken.
    w.poke<uintptr_t>(w.last+off::Event_Next,w.last);(void)takeAsMet(w,9990,want,[](int,int){});
    w.poke<uintptr_t>(kSystem,uintptr_t(0x7770));CHECK(takeAsMet(w,9990,want,[](int,int){CHECK(false);})==0);
    w.poke<uintptr_t>(kBase+rva::ScriptSystem,0);CHECK(takeAsMet(w,9990,want,[](int,int){CHECK(false);})==0);
    World v;v.poke<uint8_t>(kBase+rva::Place+3,0x90);CHECK(!fits(v));
    World u;u.poke<uintptr_t>(kBase+kPersonal[3].vt+8,kBase);CHECK(!fits(u));
}
void player(World& w){
    w.block(kPlayer,0x400);
    const uintptr_t table=0x31000000,body=0x32000000;
    w.block(table,0x200);w.block(body,0x100);
    w.poke<uintptr_t>(kPlayer+mem::off::Chr_Modules,table);w.poke<uintptr_t>(table+mem::off::Mod_Physics,body);
    w.poke(body+mem::off::Phys_Orientation,std::array<float,4>{0,std::sin(.5f),0,std::cos(.5f)});w.poke(body+mem::off::Phys_Position,mem::Vec3{1,2,3});
}
void carry(){
    World w;player(w);
    CHECK(whereIs(w,kPlayer)->z==3 && !whereIs(w,0));
    Carrier c(calls());
    w.poke<uint8_t>(kPlayer+off::Chr_Warped,uint8_t(0x40));
    CHECK(c.put(w,kPlayer,{{10,20,30},.5f,true,1}) && seen.places==1 && seen.views==1 && placed==reinterpret_cast<void*>(kPlayer));
    CHECK(seen.at==(std::array<float,4>{10,20,30,1}) && std::fabs(seen.turn[1]-(.5f-3.14159265f))<1e-5f && seen.yaw==.5f && w.peek<uint8_t>(kPlayer+off::Chr_Warped)==0x42);
    CHECK(c.put(w,kPlayer,{{10,20,30},0,false,1}) && seen.places==2 && seen.views==1 && std::fabs(seen.turn[1]-1)<1e-5f);   // no way on: as he stood
    CHECK(!c.put(w,0,{}) && seen.places==2);
    Hop h;int n=0;for(uint64_t t=1000;t<60000;t+=16)if(const auto m=h.step({5,1,5},t)){++n;CHECK(m->at.y==1 && (n==2?m->at.x==5 && m->at.z==5:apart(m->at,{5,1,5})==30));}
    CHECK(n==3);
}
void physics(World& w){
    w.poke<uintptr_t>(kBase+rva::Havok,0x35000000);w.block(0x35000000,0x100);w.poke<uintptr_t>(0x35000000+off::Havok_World,0x36000000);
    w.block(0x36000000,0x40);w.poke<uintptr_t>(0x36000000+off::World_Physics,0x37000000);
}
void theGround(){
    World w;player(w);
    CHECK(!Ground(w,ray).works() && !Ground(w,ray).floor({0,4,5},100) && !ground.calls);                 // no physics: nothing is called
    physics(w);
    const Ground g(w,ray);
    CHECK(g.works() && std::fabs(g.floor({0,4,5},7)->y)<1e-4f && !g.floor({0,4,5},7)->steep && !g.floor({0,4,-5},100) && !g.floor({0,200,5},100));
    CHECK(g.open({0,4,5},{40,4,5}) && !g.open({0,4,5},{60,4,5}) && !g.open({60,4,5},{0,4,5}) && g.open({1,2,3},{1,2,3}) && g.foe({0,0,0})>1e5f && g.rays==7);
    CHECK(!Ground(w,nullptr).works());
    CHECK(boosting(22712) && boosting(122800) && boosting(26810) && !boosting(20210) && !boosting(0) && !boosting(25200) && !isBoosting(w,kPlayer) && !isDown(w,kPlayer) && !isDown(w,0));
}
// The origin of the world as ac6_origin.hpp finds it: a place on the map is the one in memory and `add`.
void originIs(World& w,const mem::Vec3& add){
    namespace o=ac6::origin;
    constexpr uintptr_t field=0x39000000,world=0x39100000,blocks=0x39200000,info=0x39300000;
    if(!w.bytes.count(field)){w.block(field,0x300);w.block(world+o::off::World_Count,0x10);w.block(blocks,0x10);w.block(info,0xB0);}
    w.poke<uintptr_t>(kBase+o::rva::Field,field);w.poke<uintptr_t>(field+o::off::Field_World,world);w.poke<uint32_t>(field+o::off::Field_Block,0x01080000);
    w.poke<int32_t>(world+o::off::World_Count,1);w.poke<uintptr_t>(world+o::off::World_Blocks,blocks);w.poke<uintptr_t>(blocks+o::off::Block_Info,info);
    w.poke<uint32_t>(info+o::off::Info_Number,0x01080000);w.poke<uint8_t>(info+o::off::Info_Loaded,uint8_t(1));
    w.poke(info+o::off::Info_Origin,mem::Vec3{0-add.x,0-add.y,0-add.z});
}
// The whole of the setting down: outside of a shut way, a friend inside who has walked on.
void setDown(){
    for(const int kind:{0,1,2}){                              // the map is there; it comes later and he falls; there is none for this place, ever
        World w;player(w);physics(w);seen={};ground={kind==0,0};
        w.block(kPlayer+0x200,0x400);
        const auto body=mem::ptr(w,mem::ptr(w,kPlayer+mem::off::Chr_Modules)+mem::off::Mod_Physics);
        w.poke(body+mem::off::Phys_Position,mem::Vec3{0,0,0});
        CatchUp here{&table()},there{&table()};
        std::vector<int> a,b;
        const auto has=[](std::vector<int>& v){return [&v](int n){return std::find(v.begin(),v.end(),n)!=v.end();};};
        Facts f{1,4200,9990,1,-1,5,true,false,false,true,Vec3{0,0,0}},g=f;
        g.self=2;g.load=7;g.at=Vec3{0,0,400};
        Carrier c(calls());
        std::optional<Move> to;
        uint64_t t=1000,moved=0;
        float off=0;                                          // how far the origin has been moved
        originIs(w,{0,0,0});
        for(;t<30000;t+=16){
            if(t>2000)g.at->z=std::min(400+float(t-2000)*.04f,520.f);
            if(t>2200 && b.empty())b={2300};
            there.step(g,t,has(b));if(const auto p=there.packet())CHECK(here.hear(2,*p));
            here.step(f,t,has(a));
            if(t==3000){CHECK(here.wanted().second.size()==1 && here.wanted().second[0].event==2300);here.forced(2300,0);a={2300};}
            if(t==4008){a.push_back(3900);b.push_back(3900);}
            const auto r=c.work(w,here,kPlayer,t);
            if(r.moved){CHECK(!to);to=r.moved;moved=t;f.at=r.moved->at;
                // kind 1: there is no floor yet, and he goes through; it is there two seconds later
                if(kind==1)w.poke(body+mem::off::Phys_Position,mem::Vec3{f.at->x,-20,f.at->z});}
            // The way there was so far that the game moves its origin, and the AC with it: he is held on, at the same place of the map.
            if(kind==1 && moved && t==moved+320){CHECK(seen.places>=2);seen.places=0;off=256;originIs(w,{off,0,0});w.poke(body+mem::off::Phys_Position,mem::Vec3{f.at->x-off,-20,f.at->z});}
            if(kind==1 && moved && t==moved+1600){CHECK(seen.places>=3 && std::fabs(seen.at[0]-(f.at->x-off))<.01f);ground.there=true;w.poke(body+mem::off::Phys_Position,mem::Vec3{f.at->x-off,0,f.at->z});}
            if(kind==1 && moved && t==moved+3200)seen.places=0,w.poke(body+mem::off::Phys_Position,mem::Vec3{f.at->x-off,-30,f.at->z});     // his own way down later on
        }
        CHECK(to && to->at.z>400 && to->at.z<525 && to->blind==(kind!=0) && !here.isBehind());
        CHECK(kind==1?seen.places==0:seen.places==1);
    }
    ground={};
}
// A friend begins again: the own game does, when it is ready for it, once.
void again(){
    World w;player(w);seen={};
    const uintptr_t man=0x33000000;
    w.poke<uintptr_t>(kBase+ac6::start::rva::GameMan,man);w.block(man,0x1000);
    w.poke<int32_t>(man+ac6::start::off::Mission,4200);w.poke<int32_t>(man+ac6::start::off::Request,4200);
    w.poke<int32_t>(man+ac6::start::off::SavedMission,4200);w.poke<int32_t>(man+ac6::start::off::SavedMap,0x01086000);
    ac6::progress::State s;s.mission=4200;
    CHECK(asksOf(w,s)==Again::checkpoint);s.mission=4210;CHECK(asksOf(w,s)==Again::no);s.mission=ac6::progress::garage;CHECK(asksOf(w,s)==Again::no);s.mission=4200;
    CatchUp here{&table()},there{&table()};
    const auto none=[](int){return false;};
    // A friend asks for it, and is in the next world. And this PC, once it has been asked for here.
    const auto press=[&](CatchUp& c,Facts& x,Again how,uint32_t load,uint64_t t){
        x.asks=how;c.step(x,t,none);x.asks=Again::no;x.load=load;x.resumed=how==Again::checkpoint;c.step(x,t+10,none);return *c.packet();
    };
    const auto goes=[&](CatchUp& c,Facts& x,uint32_t load,uint64_t t){
        x.asks=Again::beginning;c.step(x,t,none);x.asks=Again::no;x.running=false;x.script=0;c.step(x,t+100,none);
        x.load=load;c.step(x,t+200,none);CHECK(!c.round(load));x.running=true;x.script=9990;c.step(x,t+300,none);c.step(x,t+1400,none);
    };
    const auto tell=[&](Facts& o,Facts& f,uint64_t t){there.step(f,t,none);if(const auto b=there.packet())CHECK(here.hear(2,*b));here.step(o,t,none);};
    Facts o{1,4200,9990,1,1,5,true,false,false,true,Vec3{}},f=o;f.self=2;f.load=7;
    here.step(o,400,none);tell(o,f,500);tell(o,f,1500);CHECK(here.round(5)==1 && there.round(7)==1 && !here.round(7));
    CHECK(here.hear(2,press(there,f,Again::checkpoint,8,2000)));here.step(o,2050,none);
    Carrier c(calls());
    CHECK(c.work(w,here,kPlayer,2060).began==Again::no && !seen.resumes);                       // the game is on its way somewhere
    w.poke<int32_t>(man+ac6::start::off::Request,-1);CHECK(asksOf(w,s)==Again::no);
    CHECK(c.work(w,here,kPlayer,2100).began==Again::checkpoint && seen.resumes==1 && !seen.restarts);
    CHECK(c.work(w,here,kPlayer,2200).began==Again::no && seen.resumes==1);
    goes(here,o,6,2210);CHECK(here.round(6)==2 && there.round(8)==2 && !here.round(5));
    // No checkpoint here: from the beginning, and the rest is caught up with.
    tell(o,f,63700);CHECK(here.hear(2,press(there,f,Again::checkpoint,9,63800)));here.step(o,63850,none);
    w.poke<int32_t>(man+ac6::start::off::SavedMap,-1);w.poke<int32_t>(man+ac6::start::off::Request,4200);CHECK(asksOf(w,s)==Again::beginning);w.poke<int32_t>(man+ac6::start::off::Request,-1);
    CHECK(c.work(w,here,kPlayer,63900).began==Again::beginning && seen.restarts==1);
    goes(here,o,10,63910);CHECK(here.round(10)==3);
    // The game says no: asked twice a second, not in every update; after 10 s every 3 s, for as long as it takes. Then once.
    tell(o,f,125500);CHECK(here.hear(2,press(there,f,Again::beginning,12,125600)));here.step(o,125650,none);
    seen.ok=false;seen.restarts=0;for(uint64_t t=125700;t<126700;t+=10)CHECK(c.work(w,here,kPlayer,t).began==Again::no);
    CHECK(seen.restarts>=2 && seen.restarts<=4);
    for(uint64_t t=126700;t<185700;t+=100){tell(o,f,t);CHECK(c.work(w,here,kPlayer,t).began==Again::no);}
    CHECK(seen.restarts>=30 && seen.restarts<=40 && here.round(10)==3 && there.round(12)==4);
    seen.ok=true;seen.restarts=0;for(uint64_t t=185700;t<190000;t+=100){tell(o,f,t);(void)c.work(w,here,kPlayer,t);}
    CHECK(seen.restarts==1);
    goes(here,o,13,190000);CHECK(here.round(13)==4);
    // Not at all once the mission is won.
    tell(o,f,252000);CHECK(here.hear(2,press(there,f,Again::beginning,14,252100)));here.step(o,252150,none);CHECK(here.again()==Again::beginning);
    o.running=false;o.script=0;o.won=true;seen.restarts=0;
    for(uint64_t t=252200;t<257000;t+=100){tell(o,f,t);CHECK(c.work(w,here,kPlayer,t).began==Again::no);}
    CHECK(!seen.restarts);
    // The own new try is on its way, and the AC is updated there before the script runs: nothing more is asked for. Nor by a second friend who came along.
    CatchUp own{&table()},one{&table()},two{&table()};Carrier d(calls());
    Facts p{1,4200,9990,1,-1,1,true,false,false,true,Vec3{}},a=p,b=p;a.self=2,b.self=3;
    own.step(p,500,none);one.step(a,500,none);two.step(b,500,none);CHECK(own.hear(2,*one.packet()) && own.hear(3,*two.packet()));own.step(p,1500,none);
    CHECK(own.hear(2,press(one,a,Again::beginning,2,3000)));own.step(p,3020,none);
    CHECK(d.work(w,own,kPlayer,3030).began==Again::beginning && seen.restarts==1);
    CHECK(own.hear(3,press(two,b,Again::beginning,2,3100)));own.step(p,3130,none);CHECK(d.work(w,own,kPlayer,3600).began==Again::no);
    p.running=false;p.script=0;p.loading=true;own.step(p,3700,none);
    // The friend once more meanwhile: this PC has just begun again for him, so only his number is taken over.
    CHECK(own.hear(2,press(one,a,Again::beginning,3,3800)) && d.work(w,own,kPlayer,4400).began==Again::no);
    p.loading=false;p.load=2;own.step(p,5000,none);CHECK(d.work(w,own,kPlayer,5000).began==Again::no && d.work(w,own,kPlayer,7000).began==Again::no);
    p.running=true;p.script=9990;own.step(p,7100,none);own.step(p,8200,none);CHECK(d.work(w,own,kPlayer,8300).began==Again::no && seen.restarts==1 && own.round(2)==3);
}
void facts(){
    ac6::progress::State s;
    s.mission=4200;s.load=3;s.loaded=s.running=true;s.script=860;s.attempt=2;s.start=ac6::progress::Start::checkpoint;s.checkpoint=true;s.place=4;
    auto f=factsOf(s,9,false,mem::Vec3{1,2,3},true);
    CHECK(f.self==9 && f.running && f.script==860 && f.resumed && f.place==4 && f.at->y==2 && f.ground && f.attempt==2);
    CHECK(!f.won);s.outcome=ac6::progress::Outcome::succeeded;CHECK(factsOf(s,9,false,{},false).won && !factsOf(s,9,false,{},false).running);
    s.outcome=ac6::progress::Outcome::failed;f=factsOf(s,9,false,{},false);CHECK(!f.running && !f.script && !f.at && f.lost);
    s.outcome=ac6::progress::Outcome::open;s.mission=ac6::progress::garage;CHECK(!factsOf(s,9,false,{},false).running);
    Footing g;CHECK(!g.step({0,0,0},1000) && !g.step({5,0,0},1200) && g.step({9,.1f,0},1310) && !g.step({9,2,0},1400) && g.step({9,2,0},1701));
}
}
// One update of the script system: the game calls what is written in its task. `game` is what the game's own function finds.
int ran=0,found=0;
uintptr_t looksAt=0;
const World* its=nullptr;
void game(void* system,void* time){CHECK(system==reinterpret_cast<void*>(kSystem) && time==reinterpret_cast<void*>(uintptr_t(0x1234)));++ran;if(looksAt)found=its->peek<uint8_t>(looksAt);}
void tick(const World& w){
    const auto f=reinterpret_cast<scripttask::Run>(w.peek<uintptr_t>(kSystem+off::Script_Run));
    if(f!=&scripttask::run){CHECK(w.peek<uintptr_t>(kSystem+off::Script_Run)==kBase+rva::ScriptRun);return;}
    its=&w;scripttask::theirs.store(&game);f(reinterpret_cast<void*>(kSystem),reinterpret_cast<void*>(uintptr_t(0x1234)));
}
// The marks are set in the script system's own update, before its events run, and only while the own AC is there.
void inTheScript(){
    World w;player(w);
    w.poke<uintptr_t>(kBase+mem::rva::WorldChrMan,0x34000000);w.block(0x34000000,0xB000);w.poke<uintptr_t>(0x34000000+mem::off::WCM_LocalPlayer,kPlayer);
    w.poke<uintptr_t>(kPlayer,kBase+mem::rva::PlayerInsVtable);
    const auto c=w.event(2199902999,{0x387BF20,0});
    const auto first=w.last;const auto begins=w.event(2199902999,{0x387BF20});          // begins with the next update: not yet ours
    w.poke<uintptr_t>(first+off::Event_Next,uintptr_t{});w.poke<uintptr_t>(kSystem+8,w.last);
    const auto path=std::filesystem::temp_directory_path()/"ac6vr-catch-up-script-test.txt";
    {std::ofstream(path,std::ios::binary)<<kFile;}
    const auto mark=[&](uintptr_t at){return int(w.peek<uint8_t>(at+off::Cond_Taken));};
    ac6::progress::Watch none;
    {
        Live x(w,path);CHECK(x.works() && !x.inScript());
        tick(w);CHECK(!ran);                                   // the game's own function is there until the own AC is
        x.work(900);CHECK(x.inScript() && w.peek<uintptr_t>(kSystem+off::Script_Run)==reinterpret_cast<uintptr_t>(&scripttask::run));
        CHECK(scripttask::theirs.load()==reinterpret_cast<scripttask::Run>(kBase+rva::ScriptRun));
        w.writes=0;x.work(916);CHECK(!w.writes);               // once is enough
        Echo e(&table());Facts f{1,7950,9990,1,-1,3,true,false,false,true,Vec3{}};
        looksAt=c[0]+off::Cond_Taken;
        const auto update=[&](uint64_t t,bool there){
            e.look(w,9990);
            if(const auto b=e.step(f,t,none))CHECK(x.part.hear(Echo::kPilot,*b));
            x.part.step(f,t,[](int){return false;});
            if(there)x.work(t);
            CHECK(there || t<8000 || mark(c[0])==0);
            const int was=ran;tick(w);CHECK(ran==was+1);
        };
        uint64_t t=1000;
        for(;t<8000;t+=16)update(t,true);
        CHECK(mark(c[0])==0 && !x.report().marks);
        for(;t<12000;t+=16)update(t,false);                    // a map loads: the friend is through, and nothing is marked
        CHECK(mark(c[0])==0 && !x.report().marks && found==0);
        x.work(t);CHECK(mark(c[0])==0);                        // the own AC's update alone writes nothing into the script
        tick(w);CHECK(mark(c[0])==3 && found==3 && mark(c[1])==0 && mark(begins[0])==0 && x.report().marks==1);
    }
    CHECK(w.peek<uintptr_t>(kSystem+off::Script_Run)==kBase+rva::ScriptRun);              // as it was
    looksAt=0;
    // Something else is there, or no script system: left alone.
    {World v;player(v);v.poke<uintptr_t>(kSystem+off::Script_Run,uintptr_t(0x777));Live x(v,path);v.writes=0;x.work(1000);CHECK(!x.inScript() && !v.writes && v.peek<uintptr_t>(kSystem+off::Script_Run)==0x777);}
    {World v;player(v);v.poke<uintptr_t>(kBase+rva::ScriptSystem,uintptr_t{});Live x(v,path);x.work(1000);CHECK(!x.inScript());}
    std::filesystem::remove(path);
    // The parts of it: a wait that is held is let go again when nobody holds it any more, and the running events are told.
    World z;
    CatchUp own{&table()};Marks k;z.writes=0;
    CHECK(k.work(z,own,1000)==0 && !z.writes);
}
// The whole of it on one PC, with the friend who is not there: the way he is through with counts as met here, too.
void live(){
    World w;player(w);
    w.poke<uintptr_t>(kBase+mem::rva::WorldChrMan,0x34000000);w.block(0x34000000,0xB000);w.poke<uintptr_t>(0x34000000+mem::off::WCM_LocalPlayer,kPlayer);
    w.poke<uintptr_t>(kPlayer,kBase+mem::rva::PlayerInsVtable);
    const auto c=w.event(2199902999,{0x387BF20,0});
    const auto path=std::filesystem::temp_directory_path()/"ac6vr-catch-up-test.txt";
    {std::ofstream(path,std::ios::binary)<<kFile;}
    {const Live none(w,path.string()+".none");CHECK(!none.works() && none.why()=="not there");}
    {World v;v.poke<uint8_t>(kBase+rva::Place+3,0x90);const Live other(v,path);CHECK(!other.works() && other.why()=="another version of the game");}
    {std::ofstream(path.string()+".bad",std::ios::binary)<<kFile.substr(0,40);const Live b(w,path.string()+".bad");CHECK(!b.works() && b.why()=="cut off");}
    Live x(w,path);CHECK(x.works() && x.why().empty());x.alone();
    std::filesystem::remove(path);std::filesystem::remove(path.string()+".bad");
    ac6::progress::Watch none;                                 // no mission: nothing happens
    for(uint64_t t=1000;t<20000;t+=16){(void)x.step(none,1,false,t);x.work(t);tick(w);}
    CHECK(w.peek<uint8_t>(c[0]+off::Cond_Taken)==0 && !x.report().marks && x.echo->looked>1000 && !x.echo->moved);
    // The same with the mission's facts, by the parts.
    Echo e(&table());CatchUp own{&table()};
    Facts f{1,7950,9990,1,-1,3,true,false,false,true,Vec3{}};
    uint64_t t=1000;int told=0;
    for(;t<20000 && !told;t+=16){
        e.look(w,9990);                                        // every update, as Live does: a new world forgets what was seen
        if(const auto b=e.step(f,t,none))CHECK(own.hear(Echo::kPilot,*b));
        own.step(f,t,[](int){return false;});
        const auto [script,want]=own.wanted();
        (void)takeAsMet(w,script,want,[&](int n,int line){told=n;own.forced(n,line);});
    }
    CHECK(told==2999 && t>8900 && t<10000 && w.peek<uint8_t>(c[0]+off::Cond_Taken)==3 && w.peek<uint8_t>(c[1]+off::Cond_Taken)==0);
}
int main(){inTheScript();live();marks();carry();theGround();setDown();again();facts();std::puts("catch up native: ok");}
