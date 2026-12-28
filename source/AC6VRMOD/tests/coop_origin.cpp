// The game counts places from an origin that it moves by 256 m, on every PC for itself (coop_origin.hpp). Whole PCs with
// different origins, and one of them moved in the middle of the mission: friends, enemies, copies and the ways of catching
// up have to stay where they are on the map. The fake games are those of coop_two_pcs.cpp, coop_foes_link.cpp and
// coop_catch_up_native.cpp. Nothing real is sent.
#include "coop_catch_up_live.hpp"
#include "coop_fighters.hpp"
#include "coop_foes_link.hpp"
#include "coop_foes_strain.hpp"
#include "coop_mission_news.hpp"
#include "coop_origin.hpp"
#include "coop_script_help.hpp"
#include "coop_skip.hpp"
#include "coop_squad_steam.hpp"
#include "coop_start_wait.hpp"
#include "coop_squadron.hpp"
#include "coop_partner_game.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>
// All that they include is known already, so that only their own parts are in the namespaces, their main among them.
#pragma warning(disable:4716)          // there it is a function like any other, and returns nothing
namespace twopcs {
#include "coop_two_pcs.cpp"
}
namespace linkside {
#include "coop_foes_link.cpp"
}
#undef CHECK
namespace catchside {
#include "coop_catch_up_native.cpp"
}
#undef CHECK
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"origin line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)

namespace {
using ac6::mem::Vec3;
Vec3 operator+(const Vec3& a,const Vec3& b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
Vec3 operator-(const Vec3& a,const Vec3& b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
float apart(const Vec3& a,const Vec3& b){return std::hypot(a.x-b.x,a.y-b.y,a.z-b.z);}
// As ac6_origin.hpp finds it in the game: a field area, one map block, and where that has its own origin in this world.
constexpr uintptr_t kField=0x7FF910000000,kWorldArea=0x7FF920000000,kBlocks=0x7FF930000000,kInfo=0x7FF940000000;
constexpr uint32_t kBlock=30u<<16;
template<class G> void setMoving(G& g,bool on){g.poke(kField+ac6::origin::off::Field_Asked,uint8_t(on));}
template<class G> void setLoaded(G& g,bool on){g.poke(kInfo+ac6::origin::off::Info_Loaded,uint8_t(on));}
template<class G> void setOrigin(G& g,const Vec3& o){
    using namespace ac6::origin;
    const auto field=g.base()+rva::Field;
    g.block(field,8);g.block(kField,0x2C0);g.block(kWorldArea,0x43D8);g.block(kBlocks,off::kBlockSize);g.block(kInfo,0x100);
    g.poke(field,kField);g.poke(kField+off::Field_World,kWorldArea);g.poke(kField+off::Field_Block,kBlock);
    g.poke(kWorldArea+off::World_Count,int32_t(1));g.poke(kWorldArea+off::World_Blocks,kBlocks);g.poke(kBlocks+off::Block_Info,kInfo);
    g.poke(kInfo+off::Info_Number,kBlock);g.poke(kInfo+off::Info_Loaded,uint8_t(1));g.poke(kInfo+off::Info_Origin,Vec3{0-o.x,0-o.y,0-o.z});
    setMoving(g,false);
}

// One world and the origin that it really has. The game moves the characters, and then says so, or the other way round:
// between the two whoever looks from another thread sees one without the other.
struct Ground {
    Game& g;uintptr_t me;std::map<uintptr_t,Vec3>* solid{};
    Vec3 origin{};
    std::vector<uintptr_t> all() const {
        std::vector<uintptr_t> v{me};
        for(unsigned i=0;i<g.count;++i) if(const auto c=Game::first+i*0x100000ull;g.at(c+0x30000,0x84)) v.push_back(c);
        return v;
    }
    void characters(const Vec3& by){
        for(const auto c:all()){
            for(const auto off:{ac6::coopplace::off::Now,ac6::mem::off::Phys_Position}) g.poke(c+0x30000+off,g.peek<Vec3>(c+0x30000+off)-by);
            if(const auto s=g.stands.find(c);s!=g.stands.end()) s->second=s->second-by;
            if(solid) if(const auto s=solid->find(c);s!=solid->end()) s->second=s->second-by;
        }
        origin=origin+by;
    }
    void says(){setOrigin(g,origin);}
    void move(const Vec3& by){characters(by);says();}
    // For several updates, and the game tells that it is at it. Which of the two comes first is not known.
    void begins(const Vec3& by,bool originFirst){
        rest=by;first=originFirst;
        if(first) setOrigin(g,origin+by); else characters(by);
        setMoving(g,true);
    }
    void ends(){if(first) characters(rest);says();}
    Vec3 rest{};bool first{};
    Vec3 onMap(uintptr_t c) const {return g.peek<Vec3>(c+0x30000+ac6::mem::off::Phys_Position)+origin;}
};

void helpers(){
    World w;
    const ac6::coopplace::Origin none(w);CHECK(apart(none.map({1,2,3}),{1,2,3})==0 && apart(none.here(Vec3{1,2,3}),{1,2,3})==0 && !ac6::coopplace::moves(w));   // not readable: as before
    setOrigin(w,Vec3{512,256,-256});
    const ac6::coopplace::Origin o(w);
    CHECK(apart(o.map({1,2,3}),{513,258,-253})==0 && apart(o.here(Vec3{513,258,-253}),{1,2,3})==0 && o.here(std::array<float,3>{513,258,-253})==(std::array<float,3>{1,2,3}));
    CHECK(!ac6::coopplace::moves(w));setMoving(w,true);CHECK(ac6::coopplace::moves(w));setMoving(w,false);
    setLoaded(w,false);CHECK(ac6::coopplace::moves(w));                                 // could be read in this mission, and cannot now: hands off
    w.poke(kField+ac6::origin::off::Field_Block,31u<<16);CHECK(!ac6::coopplace::moves(w));   // another mission, where it never could: as before
    setOrigin(w,Vec3{});CHECK(!ac6::coopplace::moves(w));
    ac6::coopplace::Steady s;
    const auto look=[&](float x,bool moving=false){return s.step({x,0,0},moving);};
    CHECK(look(0) && look(90) && !look(346) && !look(90) && look(91));                  // one look between the two
    CHECK(!look(900) && look(900));                                                     // put there by the mission
    CHECK(!look(1156,true) && !look(1156,true) && look(901));                           // told: nothing is believed, however often
}

// Friends: each PC has its own origin, then the one of the second PC moves, then that of the host, seen torn by the add-on.
void friends(unsigned n){
    twopcs::Party r(n);auto& pc=r.pc;
    std::vector<Ground> at;
    for(unsigned i=0;i<n;++i){at.push_back({pc[i]->w,World::me,&pc[i]->w.solid});at[i].move({512.f*i,256.f*i,-256.f*i});}
    r.run(4000);r.t.allReady();r.run(4500);
    for(auto& p:pc) p->go(twopcs::kTest);
    r.run(20000);
    const auto check=[&](float most){
        for(unsigned a=0;a<n;++a){
            CHECK(apart(at[a].onMap(World::me),pc[a]->spot())<.01f);
            for(unsigned b=0;b<n;++b) if(a!=b){
                const auto c=pc[a]->ac(r.id(b));CHECK(c);
                const float d=apart(at[a].onMap(c),pc[b]->spot());
                if(!(d<most)) std::fprintf(stderr,"%u sees %u at %.1f m from its place\n",a,b,d);
                CHECK(d<most);
            }
            // Who lies beside a friend is brought back by that friend: the distance is that on the map.
            const auto near_=pc[a]->acs.friends();CHECK(near_.up==n-1 && near_.nearest && std::fabs(near_.nearest->distance-40)<1);
        }
    };
    check(.5f);
    std::vector<int> jumps;for(auto& p:pc) jumps.push_back(p->w.taken);
    for(const unsigned who:{1u,0u}) for(int k=0;k<6;++k){
        at[who].move({k%2?-256.f:256.f,0,k%3?256.f:-512.f});
        for(int f=0;f<30;++f){r.run(1);check(1.f);}
    }
    // The same, with a look of the add-on right between the characters and the origin, at every moment of a packet's time.
    for(const unsigned who:{1u,0u}) for(int k=0;k<12;++k){
        at[who].characters({k%2?-256.f:256.f,0,0});
        pc[who]->flight.step(true,pc[who]->facts.load,pc[who]->facts.mission);
        at[who].says();
        for(int f=0;f<13+k;++f){r.run(1);check(1.f);}
    }
    // The game is at it for some updates, and says so. Nobody is moved by us in that time.
    for(const unsigned who:{1u,0u}) for(int k=0;k<8;++k){
        at[who].begins({k%4<2?-256.f:256.f,k%4<2?256.f:-256.f,0},k%2);
        for(int f=0;f<2+k;++f) r.run(1);
        at[who].ends();
        for(int f=0;f<20;++f){r.run(1);check(1.f);}
        setLoaded(at[who].g,false);r.run(3+k);at[who].says();                                // cannot be read for a moment
        for(int f=0;f<20;++f){r.run(1);check(1.f);}
    }
    for(unsigned i=0;i<n;++i) CHECK(pc[i]->w.taken==jumps[i]);     // nobody was put anywhere
    for(auto& p:pc){p->squad.shared.clear();p->squad.paints({});}
}

// Enemies: walked on every PC a little differently, kept together by the host's places.
void enemies(){
    linkside::Squad s(3,8,.2,3);
    std::vector<Ground> at;
    for(unsigned i=0;i<3;++i){at.push_back({s.pc[i]->g,s.pc[i]->me});at[i].move({-256.f*i,0,768.f*i});}
    float most=0;std::vector<int> torn(3);
    const auto play=[&](int f){
        for(size_t i=0;i<3;++i) if(torn[i] && !--torn[i]) at[i].says();
        // Every 45 updates the origin of the next PC goes. Two times of three it is seen torn: for one look, or for three
        // while the game says that it is at it.
        if(f>=200 && f%45==0){const auto i=size_t(f/45)%3;at[i].characters({f%2?256.f:-256.f,0,256});torn[i]=f/45%4;if(!torn[i]) at[i].says(); else if(torn[i]>1) setMoving(at[i].g,true);}
        for(size_t i=0;i<3;++i) for(size_t k=0;k<8;++k){
            auto& g=s.pc[i]->g;const auto c=s.pc[i]->foes[k];auto p=g.place(c);
            p.x+=.05f*std::sin(float(f)/60+float(k)+2.f*float(i));p.z+=.05f*std::cos(float(f)/45+float(i*k));g.place(c,p);
            if(f>200) most=std::max(most,apart(at[i].onMap(c),at[0].onMap(s.pc[0]->foes[k])));
        }
    };
    s.run(200,play);
    std::vector<unsigned> put;for(auto& p:s.pc) put.push_back(p->link.counts().put);
    s.run(1500,[&](int f){play(f+200);});
    std::printf("enemies: apart at most %.1f m while origins move\n",most);
    CHECK(most<6.f);
    for(size_t i=0;i<3;++i) CHECK(s.pc[i]->link.counts().put==put[i] && !s.pc[i]->link.counts().refused);
}

// A copy is asked for some updates after its original was seen. The origin moves in between.
void copies(){
    Game g;g.block(World::me+0x30000,0x300);
    Ground at{g,World::me};at.move({256,0,0});
    std::vector<uintptr_t> foe;
    for(int i=0;i<3;++i) foe.push_back(g.spawn(30201212,30,3020,470,{100.f*i,0,0}));
    g.update();g.update();
    cf::Reinforcements r;
    CHECK(r.plan(g,cf::enemies(g),{3,1.f,1.f})==3);
    for(unsigned n=0;n<400 && !r.done();++n){if(n%7==3 && n<40) at.move({n%2?256.f:-512.f,0,256});r.tick(g,n*16);g.update();}
    CHECK(r.done() && !r.failed() && r.replicas().size()==6);
    for(const auto& c:r.replicas()){
        const auto own=std::find_if(foe.begin(),foe.end(),[&](uintptr_t f){return g.peek<uint64_t>(f+cf::off::Chr_Handle)==c.original;});
        CHECK(own!=foe.end() && std::fabs(apart(at.onMap(c.chr),at.onMap(*own))-6)<1);
    }
}

// Catching up: the floor and the walls are asked for where they are in this world, and the AC is put there.
void ways(){
    using namespace catchside;
    catchside::World w;player(w);physics(w);
    const Vec3 o{256,256,-512};
    setOrigin(w,o);
    CHECK(apart(*whereIs(w,kPlayer),Vec3{1,2,3}+o)==0);
    ground={true,0};
    const ac6::catchup::Ground g(w,catchside::ray);
    const auto on=[&](float x,float y,float z){return Vec3{x,y,z}+o;};
    const auto as=[&](float x,float y,float z){const auto p=on(x,y,z);return ac6::catchup::Vec3{p.x,p.y,p.z};};
    // The floor of the fake world is at y=0 from z=0 on, and its wall at x=50, both as the game counts.
    const auto floor=g.floor(as(0,4,5),7);
    CHECK(floor && std::fabs(floor->y-256)<1e-4f && !floor->steep && !g.floor(as(0,4,-5),100));
    CHECK(g.open(as(0,4,5),as(40,4,5)) && !g.open(as(0,4,5),as(60,4,5)));
    seen={};
    Carrier c(calls());
    CHECK(c.put(w,kPlayer,{as(10,20,30),.5f,true,1}) && seen.places==1 && seen.at==(std::array<float,4>{10,20,30,1}));
    setOrigin(w,Vec3{0,256,0});
    CHECK(c.put(w,kPlayer,{as(10,20,30),.5f,true,1}) && seen.at==(std::array<float,4>{266,20,-482,1}));     // the same place, asked for after a move
}
}  // namespace

int main(){
    helpers();copies();ways();enemies();
    for(unsigned n=2;n<=3;++n) friends(n);
    std::puts("origin: friends, enemies, copies and ways stay where they are on the map: ok");
}
