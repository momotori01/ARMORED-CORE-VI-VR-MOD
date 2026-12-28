// All of a squad begin a mission at one spot: where each of them is set down instead, when, and when not. A fake game with a floor,
// walls and characters; its world has an origin of its own on every PC, and its scene of the arrival moves the AC, at the place that
// the scene has in its settings.
#include "coop_start_aside.hpp"
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <set>
#undef CHECK
#define CHECK(...) do{if(!(__VA_ARGS__)){std::fprintf(stderr,"start aside line %d: %s\n",__LINE__,#__VA_ARGS__);std::exit(1);}}while(0)
namespace {
using namespace ac6::coopaside;
namespace mem=ac6::mem;
namespace cu=ac6::catchup;
namespace cf=ac6::coopfoes;

// ---------------------------------------------------------------- the choice alone
struct Box { Vec3 a,b; };                                       // nothing goes through
struct Map {
    float y=0;                                                  // the floor, everywhere where `has`
    std::function<std::optional<cu::Floor>(float,float)> at=[](float,float){return cu::Floor{0};};
    std::vector<Box> walls;
    std::vector<Vec3> foes,allies;
    mutable int rays=0;
    std::optional<cu::Floor> floor(const Vec3& top,float depth) const {
        ++rays;
        const auto f=at(top.x,top.z);
        return f && f->y<=top.y && f->y>=top.y-depth?f:std::nullopt;
    }
    bool open(const Vec3& a,const Vec3& b) const {
        ++rays;
        for(const auto& w:walls){
            float in=0,out=1;
            const auto axis=[&](float p,float q,float lo,float hi){
                const float d=q-p;
                if(std::fabs(d)<1e-6f) return p>lo && p<hi;
                float s=(lo-p)/d,e=(hi-p)/d;if(s>e) std::swap(s,e);
                in=std::max(in,s);out=std::min(out,e);
                return in<out;
            };
            if(axis(a.x,b.x,w.a.x,w.b.x) && axis(a.y,b.y,w.a.y,w.b.y) && axis(a.z,b.z,w.a.z,w.b.z)) return false;
        }
        return true;
    }
    static float near_(const std::vector<Vec3>& all,const Vec3& p){float d=1e6f;for(const auto& v:all) d=std::min(d,cu::apart(v,p));return d;}
    float foe(const Vec3& p) const {return near_(foes,p);}
    float ally(const Vec3& p) const {return near_(allies,p);}
};
bool is(const std::optional<Vec3>& p,float x,float z){return p && std::hypot(p->x-x,p->z-z)<.01f;}
void sides(){
    // At yaw 0 an AC looks along -z: its right is -x, behind it is +z. A quarter further it looks along -x.
    const Vec3 o{};
    CHECK(is(beside(o,0,1,0,13),-13,0) && is(beside(o,0,-1,0,13),13,0) && is(beside(o,0,0,-1,13),0,13) && is(beside(o,0,0,1,13),0,-13));
    CHECK(is(beside(o,1.5707963f,0,1,13),-13,0) && is(beside(o,1.5707963f,1,0,13),0,13));
    CHECK(is(beside({5,1,7},0,1,-1,13),5-9.1924f,7+9.1924f));
    Map m;
    const float yaw=.7f;
    CHECK(!choose(o,yaw,{},0,m).to && !choose(o,yaw,{},4,m).to && !m.rays);               // the host, and somebody who is none of four
    std::vector<Vec3> all{o};
    const float s=std::sin(yaw),c=std::cos(yaw);
    for(unsigned seat=1;seat<4;++seat){
        const auto to=choose(o,yaw,{},seat,m).to;CHECK(to);
        for(const auto& p:all) CHECK(cu::apart(p,*to)>=11);
        all.push_back(*to);
        const float right=to->x*-c+to->z*s,front=to->x*-s+to->z*-c;
        CHECK(seat==1?right>12.9f:seat==2?right<-12.9f:front<-12.9f);
    }
}
void reasons(){
    const Vec3 o{};
    Vec3 in{};
    const auto why=[&](const Map& m){Vec3 to=beside(o,0,1,0,13);return judge(o,to,in,m);};    // to the right: x = -13
    Map flat;CHECK(why(flat)==Why::good);
    const auto with=[&](auto f){Map m;f(m);return why(m);};
    using F=std::optional<cu::Floor>;
    CHECK(with([](Map& m){m.at=[](float x,float){return x<-10?F{}:F{cu::Floor{0}};};})==Why::nothing);
    CHECK(with([](Map& m){m.at=[](float x,float){return F{cu::Floor{x<-10?-2.f:0.f}};};})==Why::step);
    CHECK(with([](Map& m){m.at=[](float x,float){return F{cu::Floor{x<-10?2.f:0.f}};};})==Why::step);
    CHECK(with([](Map& m){m.at=[](float x,float){return F{cu::Floor{x<-10?.8f:0.f}};};})==Why::good);
    CHECK(with([](Map& m){m.at=[](float x,float){return F{cu::Floor{0,x<-10}};};})==Why::steep);
    CHECK(with([](Map& m){m.at=[](float x,float){return x<-17?F{}:F{cu::Floor{0}};};})==Why::edge);         // a cliff 4 m behind the place
    CHECK(with([](Map& m){m.at=[](float,float z){return z>5?F{cu::Floor{-20}}:F{cu::Floor{0}};};})==Why::edge);
    CHECK(with([](Map& m){m.at=[](float x,float){return x<-4 && x>-7?F{}:F{cu::Floor{0}};};})==Why::gap);
    CHECK(with([](Map& m){m.walls={{{-20,9,-9},{-8,10,9}}};})==Why::low);
    CHECK(with([](Map& m){m.walls={{{-18,0,-9},{-17,20,9}}};})==Why::tight);
    CHECK(with([](Map& m){m.walls={{{-14,1,4},{-12,3,5}}};})==Why::tight);                                   // only as high as the knees
    CHECK(with([](Map& m){m.walls={{{-6,0,-30},{-5,20,30}}};})==Why::wall);
    CHECK(with([](Map& m){m.walls={{{-6,0,2.5f},{-5,20,30}}};})==Why::wall);                                 // a corner at the shoulder
    CHECK(with([](Map& m){m.foes={{-40,0,0}};})==Why::foe && with([](Map& m){m.foes={{-44,0,0}};})==Why::good);
    CHECK(with([](Map& m){m.allies={{-13,0,12}};})==Why::ally && with([](Map& m){m.allies={{-13,0,20}};})==Why::good);
    // The way in: sliding from 60 m behind (at yaw 0: from +z), or out of the sky. Only what stands on it counts, and only where the
    // way to the start itself is free.
    const auto shed=[](Map& m){m.walls={{{-20,0,30},{-8,20,31}}};};
    const auto roof=[](Map& m){m.walls={{{-20,60,-9},{-8,61,9}}};};
    CHECK(with(shed)==Why::good && with(roof)==Why::good);
    in={0,0,60};CHECK(with(shed)==Why::arrival && with(roof)==Why::good && with([](Map& m){m.walls={{{-20,0,30},{20,20,31}}};})==Why::good);
    in={0,230,0};CHECK(with(roof)==Why::arrival && with(shed)==Why::good);
    for(int i=0;i<=int(Why::taken);++i) CHECK(*name(Why(i)));
    for(int i=0;i<=int(End::looked);++i) CHECK(*name(End(i)));
}
void fallbacks(){
    const Vec3 o{};
    // A wall to the right: the second goes to the left, the third behind, and so on, on every PC the same.
    Map m;m.walls={{{-9,0,-60},{-8,20,60}}};
    CHECK(is(choose(o,0,{},1,m).to,13,0) && is(choose(o,0,{},2,m).to,0,13));
    const auto third=choose(o,0,{},3,m);
    CHECK(third.to && std::hypot(third.to->x-13,third.to->z)>=11 && std::hypot(third.to->x,third.to->z-13)>=11);
    // A bridge: only along it. One behind; nobody ahead of the host by 13 m to its middle, that is no side of ours.
    Map b;b.at=[](float x,float){return std::fabs(x)<6?std::optional(cu::Floor{0}):std::nullopt;};
    CHECK(is(choose(o,0,{},1,b).to,0,13) && !choose(o,0,{},2,b).to);
    // A small roof, a cell, an abyss: nobody.
    Map r;r.at=[](float x,float z){return std::hypot(x,z)<14?std::optional(cu::Floor{0}):std::nullopt;};
    const auto no=choose(o,0,{},1,r);CHECK(!no.to && no.looks==14);
    Map cell;cell.walls={{{-9,0,-9},{-8,20,9}},{{8,0,-9},{9,20,9}},{{-9,0,-9},{9,20,-8}},{{-9,0,8},{9,20,9}}};
    CHECK(!choose(o,0,{},1,cell).to);
    // A slope that an AC stands on: the floor there is lower by more than the feet are used to.
    Map s;s.at=[](float x,float){return std::optional(cu::Floor{x*.12f});};
    CHECK(is(choose(o,0,{},1,s).to,0,13));
    Map d;CHECK(choose(o,.3f,{},3,d).looks==3 && d.rays<200);
}

// ---------------------------------------------------------------- the whole of it, in a memory laid out like the game's
constexpr uintptr_t kBase=0x140000000,kWorld=0x30000000,kMe=0x31000000,kTable=0x31100000,kCtrl=0x31200000,kBody=0x32000000,kGame=0x33000000;
constexpr uintptr_t kRemo=0x34000000,kMan=0x34100000,kHead=0x34200000,kNode=0x34300000,kIns=0x34400000,kSet=0x34500000;
struct Game final:mem::Memory {
    mutable std::map<uintptr_t,uint8_t> bytes;
    mutable int writes=0;
    bool refuses=false;
    mem::Vec3 origin{};                                         // what has to be added to a place in memory
    std::array<float,3> body{};                                 // on the map: where the physics has it
    uintptr_t base() const noexcept override {return kBase;}
    bool read(uintptr_t a,void* out,size_t n) const noexcept override {
        for(size_t i=0;i<n;++i){const auto b=bytes.find(a+i);if(b==bytes.end())return false;static_cast<uint8_t*>(out)[i]=b->second;}
        return true;
    }
    bool write(uintptr_t a,const void* in,size_t n) const noexcept override {
        if(refuses) return false;
        CHECK(a==kSet+0x80 && n==12);                           // nothing is ever written but the place of the scene
        ++writes;
        for(size_t i=0;i<n;++i) bytes[a+i]=static_cast<const uint8_t*>(in)[i];
        return true;
    }
    void block(uintptr_t a,size_t n){for(size_t i=0;i<n;++i)bytes.try_emplace(a+i,uint8_t{});}
    template<class T> void poke(uintptr_t a,const T& v){const auto p=reinterpret_cast<const uint8_t*>(&v);for(size_t i=0;i<sizeof v;++i)bytes[a+i]=p[i];}
    template<class T> T peek(uintptr_t a) const {T v{};CHECK(read(a,&v,sizeof v));return v;}
    void stands(){
        const mem::Vec3 p{body[0]-origin.x,body[1]-origin.y,body[2]-origin.z};
        poke(kBody+ac6::coopplace::off::Now,p);poke(kBody+mem::off::Phys_Position,p);
    }
    void origins(const mem::Vec3& add){
        namespace o=ac6::origin;
        constexpr uintptr_t field=0x39000000,area=0x39100000,blocks=0x39200000,info=0x39300000;
        origin=add;
        block(field,0x300);block(area+o::off::World_Count,0x10);block(blocks,0x10);block(info,0xB0);
        poke<uintptr_t>(kBase+o::rva::Field,field);poke<uintptr_t>(field+o::off::Field_World,area);poke<uint32_t>(field+o::off::Field_Block,0x01080000);
        poke<int32_t>(area+o::off::World_Count,1);poke<uintptr_t>(area+o::off::World_Blocks,blocks);poke<uintptr_t>(blocks+o::off::Block_Info,info);
        poke<uint32_t>(info+o::off::Info_Number,0x01080000);poke<uint8_t>(info+o::off::Info_Loaded,uint8_t(1));
        poke(info+o::off::Info_Origin,mem::Vec3{0-add.x,0-add.y,0-add.z});
        stands();
    }
    explicit Game(const mem::Vec3& add={}){
        poke<uintptr_t>(kBase+mem::rva::WorldChrMan,kWorld);block(kWorld+mem::off::WCM_LocalPlayer,8);poke<uintptr_t>(kWorld+mem::off::WCM_LocalPlayer,kMe);
        poke<uint32_t>(kWorld+ac6::scene::off::World_Map,~0u);
        block(kMe,0x400);poke<uintptr_t>(kMe,kBase+mem::rva::PlayerInsVtable);block(kTable,0x200);block(kBody,0x300);
        poke<uintptr_t>(kMe+mem::off::Chr_Modules,kTable);poke<uintptr_t>(kTable+mem::off::Mod_Physics,kBody);
        poke(kBody+mem::off::Phys_Orientation,std::array<float,4>{0,0,0,1});
        poke<uintptr_t>(kBase+ac6::start::rva::GameMan,kGame);block(kGame,0xF00);
        poke<int32_t>(kGame+ac6::start::off::Mission,2030);poke<int32_t>(kGame+ac6::start::off::Request,-1);
        poke<int32_t>(kGame+ac6::start::off::SavedMission,-1);poke<int32_t>(kGame+ac6::start::off::SavedMap,-1);
        poke<uintptr_t>(kBase+cu::rva::Havok,0x35000000);block(0x35000000,0x100);poke<uintptr_t>(0x35000000+cu::off::Havok_World,0x36000000);
        block(0x36000000,0x40);poke<uintptr_t>(0x36000000+cu::off::World_Physics,0x37000000);
        namespace s=ac6::scene;
        poke<uintptr_t>(kBase+s::rva::Remo,kRemo);block(kRemo,0x20);poke<uintptr_t>(kRemo+s::off::Remo_Man,kMan);
        block(kMan,0x160);poke<uintptr_t>(kMan,kBase+s::rva::RemoVtable);poke<uintptr_t>(kMan+s::off::Man_List,kHead);block(kHead,0x20);poke<uintptr_t>(kHead,kNode);
        block(kNode,0x20);poke<uintptr_t>(kNode+0x10,kIns);block(kIns,0x100);poke<uintptr_t>(kIns,kBase+s::rva::InsVtable);poke<uintptr_t>(kIns+0xB0,kSet);block(kSet,0x100);
        body={486,1725,1157};
        origins(add);
    }
    // The scene `number` begins, at `at` on the map; `cut`: its picture is on. 0: it is over.
    void scene(int number,bool cut,const std::array<float,3>* at=nullptr){
        namespace s=ac6::scene;
        poke<uint32_t>(kMan+s::off::Man_Flags,number?cut?3u:1u:0u);poke<uint64_t>(kMan+s::off::Man_List+8,number?1u:0u);poke<int32_t>(kIns+s::off::Ins_Number,number);
        if(!at) return;
        poke(kSet+0x50,std::array<float,16>{1,0,0,0, 0,1,0,0, 0,0,1,0, (*at)[0]-origin.x,(*at)[1]-origin.y,(*at)[2]-origin.z,1});poke<uint8_t>(kSet+0x90,uint8_t(1));
    }
    std::array<float,3> stage() const {const auto p=peek<mem::Vec3>(kSet+0x80);return {p.x+origin.x,p.y+origin.y,p.z+origin.z};}
    void map(bool there){poke<uint32_t>(kWorld+ac6::scene::off::World_Map,there?0x1E000000u:~0u);}
};
Game* now_=nullptr;
Map* land=nullptr;                                              // on the map, not in memory
bool lands=true;                                                // the ground is there
bool ray(void* world,uint32_t what,const float* a,const float* w,float* hit,float* normal,void*,void*,void*,void*){
    CHECK(world==reinterpret_cast<void*>(uintptr_t(0x36000000)) && what==0x48);
    if(!lands) return false;
    const Vec3 from{a[0]+now_->origin.x,a[1]+now_->origin.y,a[2]+now_->origin.z},to{from.x+w[0],from.y+w[1],from.z+w[2]};
    if(w[0]==0 && w[2]==0 && w[1]<0){
        const auto f=land->floor(from,-w[1]);
        if(!f) return false;
        hit[0]=a[0];hit[1]=f->y-now_->origin.y;hit[2]=a[2];hit[3]=1;normal[0]=0;normal[1]=f->steep?.3f:1.f;normal[2]=0;
        return true;
    }
    if(land->open(from,to)) return false;
    for(int i=0;i<3;++i) hit[i]=a[i],normal[i]=0;
    return true;
}
// One sortie: 60 updates a second. The map is there after 1 s; the scene of the arrival is from 1.1 s to 6.5 s, its picture from 1.5 s on.
// It has the AC slide in from behind for 3 s, and leaves it where its own place is.
struct Sortie {
    Game g;Starter s;
    Map field;
    uint64_t ms=1000,begun=1000;
    uint64_t lead=400;                                          // from the scene to its picture
    int number=200012,story=0;                                  // story: another scene comes right before it, its picture is on the whole time
    uint64_t hitch=0;                                           // one picture of the game takes so long, the one in which the scene comes
    bool deaf=false,none=false;                                 // the scene keeps to the place it began with; there is none at all
    bool shown=false;                                           // it was moved while its picture was on
    float leap=0;                                               // the furthest that the AC went from one picture of the scene to the next
    std::array<float,3> start=g.body,stage=g.body,last{};
    bool on=false,had=false;
    std::vector<Report> said;
    void again(){begun=ms;g.body=stage=start;on=had=false;g.stands();}
    explicit Sortie(const mem::Vec3& add={}):g(add){field.at=[](float,float){return std::optional(cu::Floor{1725});};}
    void run(uint64_t until,const Plan& p){
        now_=&g;land=&field;
        for(;ms-begun<until;ms+=16){
            if(ms-begun>=1080) ms+=std::exchange(hitch,0);
            const auto t=ms-begun;
            const uint64_t from=story?21000:1100;
            const bool in=!none && t>=from && t<from+5400,cut=in && (story || t>=from+lead);
            g.map(t>=1000);
            if(story && t>=1100 && t<from) g.scene(story,true,&start);
            else if(in){g.scene(number,cut,on?nullptr:&start);on=true;}
            else g.scene(0,false);
            s.plan(p);
            const int w=g.writes;
            s.work(g,ray,ms);
            if(g.writes!=w && cut && t>=from+16) shown=true;
            if(in && !deaf) stage=g.stage();
            if(cut){
                g.body={stage[0],stage[1],stage[2]+std::max(0.f,(3000-float(t-from))/50)};
                if(std::exchange(had,true)) leap=std::max(leap,std::hypot(g.body[0]-last[0],g.body[2]-last[2]));
                last=g.body;
            }
            g.stands();
            if(const auto r=s.report()) said.push_back(*r);
        }
    }
    float moved() const {return std::hypot(g.body[0]-486,g.body[2]-1157);}
};
const Report& only(const Sortie& s,End e){
    if(s.said.size()!=1 || s.said[0].end!=e){for(const auto& r:s.said) std::fprintf(stderr,"%s\n",text(r).c_str());std::fprintf(stderr,"%zu reports, wanted: %s\n",s.said.size(),name(e));std::exit(1);}
    return s.said[0];
}
Plan plan(unsigned seat,unsigned crew,uint32_t load=5){return {load,2030,seat,crew};}

void theSecond(){
    Sortie s;s.run(12000,plan(1,2));
    const auto& r=only(s,End::aside);
    CHECK(std::fabs(s.moved()-13)<.05f && s.g.body[0]<486-12.9f && s.g.writes==1 && !s.shown && s.leap<1 && r.off<.1f && !r.cut && r.scene==200012);
    CHECK(std::fabs(s.g.body[1]-1725)<.01f && s.g.peek<std::array<float,4>>(kBody+mem::off::Phys_Orientation)==(std::array<float,4>{0,0,0,1}));   // as high, and it looks the same way
    CHECK(text(r).find("begins aside. mission=2030 pilot=2 of 2 looks=")!=std::string::npos && text(r).find(" scene=200012")!=std::string::npos && text(r).find("right 13: good")!=std::string::npos);
    CHECK(r.looks>=6 && r.looks<=9 && r.pause==16);
    // Nothing more in this mission, and again when it begins anew.
    s.run(60000,plan(1,2));CHECK(s.g.writes==1 && s.said.size()==1);
    s.again();s.run(12000,plan(1,2,6));
    CHECK(s.said.size()==2 && s.said[1].end==End::aside && s.g.writes==2 && std::fabs(s.moved()-13)<.05f);
    // The game had no time for more than one update before the picture, or for none.
    for(const uint64_t lead:{16u,0u}){Sortie q;q.lead=lead;q.run(12000,plan(1,2));CHECK(only(q,End::aside).cut==!lead && q.g.writes==1 && !q.shown && q.leap<1 && std::fabs(q.moved()-13)<.05f);}
    // The scene and its picture come in one long picture of the game. Longer than a second: nobody knows for how long it has been on.
    {Sortie q;q.lead=80;q.hitch=300;q.run(12000,plan(1,2));CHECK(only(q,End::aside).cut && q.said[0].pause==316 && q.g.writes==1 && q.leap<1 && std::fabs(q.moved()-13)<.05f);}
    {Sortie q;q.lead=80;q.hitch=1100;q.run(12000,plan(1,2));only(q,End::late);CHECK(!q.g.writes && !q.moved());}
    // A scene of the story comes first, 20 s long, and that one stays where it is.
    Sortie o;o.story=10000010;o.run(40000,plan(1,2));
    CHECK(only(o,End::aside).cut && o.g.writes==1 && !o.shown && o.leap<1 && std::fabs(o.moved()-13)<.05f);
}
void nobodyElse(){
    // Alone nothing is read and nothing is written, whatever the seat says.
    for(const unsigned crew:{0u,1u}) for(const unsigned seat:{0u,1u}){Sortie s;s.run(12000,plan(seat,crew));CHECK(s.said.empty() && !s.g.writes && !s.moved() && !s.field.rays);}
    {Sortie s;s.run(12000,plan(0,3));only(s,End::stays);CHECK(!s.g.writes && !s.moved());}                                       // the host
    {Sortie s;auto p=plan(1,2);p.mission=ac6::start::garage;s.run(12000,p);CHECK(s.said.empty() && !s.g.writes);}
    {Sortie s;auto p=plan(1,2);p.mission=2050;s.run(12000,p);CHECK(s.said.empty() && !s.g.writes);}                               // the picture thread is behind
    // From a checkpoint. One of another mission is none.
    {Sortie s;s.g.poke<int32_t>(kGame+ac6::start::off::SavedMap,0x1E000000);s.g.poke<int32_t>(kGame+ac6::start::off::SavedMission,2030);
     s.run(12000,plan(1,2));only(s,End::midway);CHECK(!s.g.writes && !s.moved());}
    {Sortie s;s.g.poke<int32_t>(kGame+ac6::start::off::SavedMap,0x1E000000);s.g.poke<int32_t>(kGame+ac6::start::off::SavedMission,7970);
     s.run(12000,plan(1,2));only(s,End::aside);}
    // In the air, on ground that never comes, with no room, once the picture is on, and without such a scene.
    {Sortie s;s.start[1]=1800;s.again();s.run(12000,plan(1,2));only(s,End::air);CHECK(!s.g.writes);}
    {Sortie s;lands=false;s.run(12000,plan(1,2));lands=true;only(s,End::air);CHECK(!s.g.writes);}
    {Sortie s;s.field.at=[](float x,float z){return std::hypot(x-486,z-1157)<8?std::optional(cu::Floor{1725}):std::nullopt;};
     s.run(12000,plan(1,2));only(s,End::noRoom);CHECK(!s.g.writes && !s.moved());}
    {Sortie s;s.run(2000,plan(0,0));s.run(12000,plan(1,2));CHECK(only(s,End::late).waited==0 && !s.g.writes && !s.moved());}
    {Sortie s;s.none=true;s.run(15000,plan(1,2));CHECK(s.said.empty());s.run(30000,plan(1,2));only(s,End::noScene);CHECK(!s.g.writes);}
    {Sortie s;s.number=210000;s.run(30000,plan(1,2));only(s,End::noScene);CHECK(!s.g.writes);}                                  // a scene of the story is never touched
    {Sortie s;auto p=plan(3,4);p.looks=true;s.run(12000,p);const auto& r=only(s,End::looked);CHECK(!s.g.writes && r.choice.looks==3 && r.choice.to && r.places<0);}
    {Sortie s;auto p=plan(3,4);p.all=true;s.run(12000,p);CHECK(only(s,End::aside).places==3 && s.said[0].stands && text(s.said[0]).find("places for 3 of 3")!=std::string::npos);}
    // The AC itself stands somewhere else than the scene plays: not the arrival at the start.
    {Sortie s;now_=&s.g;land=&s.field;s.g.map(true);const std::array<float,3> other{600,1725,1157};s.g.scene(200012,false,&other);
     s.s.plan(plan(1,2));for(uint64_t ms=1000;ms<3000;ms+=16) s.s.work(s.g,ray,ms);CHECK(!s.g.writes && !s.s.report());}
}
void trouble(){
    {Sortie s;s.deaf=true;s.run(12000,plan(1,2));CHECK(only(s,End::refused).off>12 && s.g.writes==1 && !s.moved());}            // the friends come when they are apart, as before
    {Sortie s;s.g.refuses=true;s.run(12000,plan(1,2));only(s,End::refused);CHECK(!s.moved());}
    // What is not a scene with a place of its own is left alone.
    const auto broken=[](auto f){Sortie s;now_=&s.g;land=&s.field;s.g.map(true);const std::array<float,3> at=s.g.body;s.g.scene(200012,false,&at);CHECK(Arrival::of(s.g));f(s.g);CHECK(!Arrival::of(s.g));
        s.s.plan(plan(1,2));for(uint64_t ms=1000;ms<3000;ms+=16) s.s.work(s.g,ray,ms);CHECK(!s.g.writes);};
    broken([](Game& g){g.poke<uint8_t>(kSet+0x90,uint8_t(0));});
    broken([](Game& g){g.poke<uintptr_t>(kIns,kBase+0x1000);});
    broken([](Game& g){g.poke<uintptr_t>(kIns+0xB0,uintptr_t(0));});
    broken([](Game& g){g.poke<uintptr_t>(kMan,uintptr_t(7));});
    broken([](Game& g){g.poke<uint64_t>(kMan+ac6::scene::off::Man_List+8,uint64_t(0));});
    broken([](Game& g){g.poke<float>(kSet+0x50,2.f);});
    broken([](Game& g){g.poke<float>(kSet+0x80,NAN);});
    broken([](Game& g){g.poke<float>(kSet+0x8C,0.f);});
    broken([](Game& g){g.poke<int32_t>(kIns+ac6::scene::off::Ins_Number,10000010);});
}
// Four PCs, each with an origin of its own, on uneven ground with a wall: nobody touches anybody, nobody leaves his floor.
void everybody(){
    for(int k=0;k<40;++k){
        std::vector<Vec3> all;
        for(unsigned seat=0;seat<4;++seat){
            Sortie s({float(256*(int(seat)-1)),0,float(-256*int(seat))});
            const float yaw=float(k)*.157f;
            s.g.poke(kBody+mem::off::Phys_Orientation,std::array<float,4>{0,std::sin(yaw/2),0,std::cos(yaw/2)});
            s.field.at=[](float x,float z){return std::optional(cu::Floor{1725+.6f*std::sin(x*.15f)*std::cos(z*.11f)-.6f*std::sin(486*.15f)*std::cos(1157*.11f)});};
            s.field.walls={{{470,1700,1100},{472,1760,1200}}};
            s.run(12000,plan(seat,4));
            CHECK(s.said.size()==1 && (seat?s.said[0].end==End::aside || s.said[0].end==End::noRoom:s.said[0].end==End::stays));
            if(seat && s.said[0].end==End::noRoom) continue;
            const Vec3 p{s.g.body[0],s.g.body[1],s.g.body[2]};
            CHECK(p.x>472+kRoom-.1f && std::fabs(p.y-s.field.at(p.x,p.z)->y)<.01f);
            for(const auto& o:all) CHECK(std::hypot(o.x-p.x,o.z-p.z)>=kApart-.1f);
            all.push_back(p);
        }
        CHECK(all.size()>=2);
    }
}
// Test runs: from the garage to one mission after the other. The second of the three does not let itself be asked for, the last has a long film.
void tours(){
    using Do=Tour::Do;
    Tour t({2010,2020,2030});
    std::vector<std::string> did;
    bool garage=true;uint64_t arrive=0,back=0;int at=0;
    for(uint64_t ms=1000;ms<600000;ms+=16){
        if(arrive && ms>=arrive) garage=false;
        if(back && ms>=back){garage=true;back=arrive=0;}
        const bool plays=!garage && ms>=arrive+(at==2030?60000u:8000u);
        switch(t.step(garage && !arrive,plays,plays,ms)){
        case Do::go: at=t.mission();did.push_back("go "+std::to_string(at));if(at!=2020) arrive=ms+4000;break;
        case Do::home: did.push_back("home "+std::to_string(at));CHECK(plays);back=ms+3000;break;
        case Do::over: did.push_back("over");break;
        case Do::nothing: break;
        }
    }
    CHECK((did==std::vector<std::string>{"go 2010","home 2010","go 2020","go 2030","home 2030","over"}));
    Tour none({});unsigned n=0;for(uint64_t ms=1;ms<30000;ms+=16) n+=none.step(true,false,false,ms)==Do::over;CHECK(n==1 && !none.mission());
}
}  // namespace
int main(){
    sides();reasons();fallbacks();theSecond();nobodyElse();trouble();everybody();tours();
    std::puts("start aside: places, reasons, fallbacks, the second, nobody else, trouble, everybody, tours: ok");
}
