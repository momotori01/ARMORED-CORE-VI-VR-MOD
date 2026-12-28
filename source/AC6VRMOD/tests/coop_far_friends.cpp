// Three PCs in one mission whose film takes everybody to another part of the map, each one at its own time, and one of which
// stands for a while (the first sortie of three, 2026-12-26, BACKLOG 200). Whole PCs as in coop_down_pcs.cpp: the real
// squad on the stand-in for Steam, the real ACs and the real cabin on the fake game. Every PC has its own origin, which the game
// moves along with its own AC. Nothing real is sent.
#include "coop_squad_steam.hpp"
#include "coop_squadron.hpp"
#include "coop_air.hpp"
#include "coop_origin.hpp"
#include "coop_partner_game.hpp"
#include <algorithm>
#include <array>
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
// All that it includes is known already, so that only its own parts are in the namespace, its main among them.
#pragma warning(disable:4716)
namespace pcs {
#include "coop_down_pcs.cpp"
}
#undef CHECK
#undef STAGE
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"far friends line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)

namespace {
using ac6::mem::Vec3;
using pcs::Cabin;using pcs::Party;
Vec3 operator+(const Vec3& a,const Vec3& b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
Vec3 operator-(const Vec3& a,const Vec3& b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
float apart(const Vec3& a,const Vec3& b){return std::hypot(a.x-b.x,a.y-b.y,a.z-b.z);}

// Goes on, so that one run shows everything that is not right.
unsigned wrong=0;
void stage(bool ok,int line,const char* what,double km,size_t on,size_t of){
    if(ok) return;
    std::fprintf(stderr,"far friends line %d: %s (%.1f km, on PC %zu, friend %zu)\n",line,what,km,on,of);++wrong;
}

// As ac6_origin.hpp finds it in the game.
constexpr uintptr_t kField=0x7FF910000000,kWorldArea=0x7FF920000000,kBlocks=0x7FF930000000,kInfo=0x7FF940000000;
constexpr uint32_t kBlock=30u<<16;
void setOrigin(World& g,const Vec3& o){
    using namespace ac6::origin;
    const auto field=g.base()+rva::Field;
    g.block(field,8);g.block(kField,0x2C0);g.block(kWorldArea,0x43D8);g.block(kBlocks,off::kBlockSize);g.block(kInfo,0x100);
    g.poke(field,kField);g.poke(kField+off::Field_World,kWorldArea);g.poke(kField+off::Field_Block,kBlock);
    g.poke(kWorldArea+off::World_Count,int32_t(1));g.poke(kWorldArea+off::World_Blocks,kBlocks);g.poke(kBlocks+off::Block_Info,kInfo);
    g.poke(kInfo+off::Info_Number,kBlock);g.poke(kInfo+off::Info_Loaded,uint8_t(1));g.poke(kInfo+off::Info_Origin,Vec3{0-o.x,0-o.y,0-o.z});
}

constexpr uintptr_t kRows=0x2000;
constexpr uint32_t kFlag=0x28;
// The table of what the game explains, as it has it: 48 bytes a row, a kind, a flag. Rows 1 to 4: a line at the side, two windows, and one with a flag of its own.
constexpr std::array<int16_t,4> kKinds{0,100,105,101};
constexpr std::array<uint32_t,4> kFlags{0,0,0,777};
uintptr_t guides(World& w,const char* type="TUTORIAL_PARAM_ST"){
    w.table(ac6::coopguide::kTable,uint16_t(kKinds.size()));
    const auto file=ac6::coopfoes::paramFile(w,ac6::coopguide::kTable);CHECK(file);
    w.poke<int64_t>(file+0x10,0x1800);
    for(size_t i=0;i<=std::strlen(type);++i) w.poke(file+0x1800+i,type[i]);
    for(size_t i=0;i<kKinds.size();++i){
        w.poke<int64_t>(file+0x48+i*24,int64_t(kRows+i*48));w.poke(file+kRows+i*48,kKinds[i]);w.poke(file+kRows+i*48+kFlag,kFlags[i]);
    }
    return file;
}
std::array<uint32_t,4> flags(const World& w){
    std::array<uint32_t,4> f{};const auto file=ac6::coopfoes::paramFile(w,ac6::coopguide::kTable);
    for(size_t i=0;i<f.size();++i) f[i]=w.peek<uint32_t>(file+kRows+i*48+kFlag);
    return f;
}
// 777 is a flag that the game itself asks for: that row is left alone.
constexpr std::array<uint32_t,4> kShut{0,0x7FFFFFFF,0x7FFFFFFF,777};

struct Trip {
    Party r{3,[](World& w){setOrigin(w,{});}};
    std::array<Vec3,3> origin{};
    static constexpr uintptr_t body(uintptr_t c){return c+0x30000;}
    Trip(){for(size_t i=0;i<3;++i) take(i,whereIs(i));run(500);}
    // As Party::run, and with the news of the mission, which go on in a film and behind a window (addon.cpp: friendNews).
    void run(uint64_t ms){
        for(const auto end=r.t.ms+ms;r.t.ms<end;){
            r.t.frame();pcs::ticks=r.t.ms;
            for(size_t on=0;on<3;++on) for(size_t of=0;of<3;++of) if(on!=of) r.pc[on]->acs.news(Party::id(of),200,false);
            for(auto& p:r.pc) p->step(pcs::ticks);
        }
    }
    // On the map.
    Vec3 whereIs(size_t i) const {return r.pc[i]->w.peek<Vec3>(body(World::me)+ac6::mem::off::Phys_Position)+origin[i];}
    Vec3 whereOn(size_t on,size_t of) const {
        const auto c=r.pc[on]->acs.character(Party::id(of));
        return c?r.pc[on]->w.peek<Vec3>(body(c)+ac6::coopplace::off::Now)+origin[on]:Vec3{NAN,NAN,NAN};
    }
    // The game puts the own AC there. Its origin goes along, and everything else keeps its place on the map.
    void take(size_t i,const Vec3& to){
        auto& p=*r.pc[i];const Vec3 o{std::floor(to.x/256)*256,std::floor(to.y/256)*256,std::floor(to.z/256)*256},by=o-origin[i];
        for(size_t k=0;k<3;++k) if(k!=i) if(const auto c=p.acs.character(Party::id(k))){
            for(const auto at:{ac6::coopplace::off::Now,ac6::mem::off::Phys_Position}) p.w.poke(body(c)+at,p.w.peek<Vec3>(body(c)+at)-by);
            if(const auto s=p.w.solid.find(c);s!=p.w.solid.end()) s->second=s->second-by;
            if(const auto s=p.w.stands.find(c);s!=p.w.stands.end()) s->second=s->second-by;
        }
        origin[i]=o;setOrigin(p.w,o);p.w.poke(body(World::me)+ac6::mem::off::Phys_Position,to-o);
    }
    void walk(size_t i,const Vec3& by){auto& p=*r.pc[i];const auto at=body(World::me)+ac6::mem::off::Phys_Position;p.w.poke(at,p.w.peek<Vec3>(at)+by);}
    // Everybody whose world runs sees everybody where he is.
    void together(int line,double km,std::array<bool,3> stands={}){
        for(size_t on=0;on<3;++on) for(size_t of=0;of<3;++of) if(on!=of && !stands[on] && !stands[of]){
            stage(apart(whereOn(on,of),whereIs(of))<.5f,line,"the friend's AC is not where he is",km,on,of);
            const auto told=r.pc[on]->acs.report(Party::id(of));CHECK(told);
            stage(told->stage==cp::Squadron::Stage::here && !told->unplaced,line,"what the log says of him",km,on,of);
        }
        for(auto& p:r.pc) CHECK(p->acs.company()==2 && !p->c.active && !p->doomed());
    }
};

// Everybody is in the film and is taken `to`; it is over for each one at its own time.
void film(const Vec3& from,const Vec3& to,std::array<uint64_t,3> over){
    Trip g;const double km=double(apart(from,to))/1000;
    const auto spot=[](const Vec3& at,size_t i){return at+Vec3{40.f*float(i),0,25.f*float(i)};};
    for(size_t i=0;i<3;++i) g.take(i,spot(from,i));
    g.run(3000);g.together(__LINE__,km);
    for(auto& p:g.r.pc) p->film=true;
    g.run(4000);
    std::array<bool,3> in{true,true,true};
    uint64_t at=0;
    for(const auto end=*std::max_element(over.begin(),over.end());;at+=500){
        for(size_t i=0;i<3;++i) if(in[i] && at>=over[i]){g.take(i,spot(to,i));g.r.pc[i]->film=false;in[i]=false;}
        g.run(500);
        // Those who are out of it for two seconds see each other, however long the last one takes.
        auto not_yet=in;for(size_t i=0;i<3;++i) not_yet[i]=at<over[i]+2000;
        g.together(__LINE__,km,not_yet);
        if(at>=end+2500) break;
    }
    // On from there: 30 m/s, each his own way.
    for(int n=0;n<30;++n){g.walk(0,{3,0,0});g.walk(1,{0,0,3});g.walk(2,{-2,1,2});g.run(100);}
    g.run(1500);g.together(__LINE__,km);
}

// The world of one PC stands (a window of the game that is open already). The two others go on, and see each other all the time; when
// it goes on again, it has both where they are now, though they have been taken away meanwhile.
void stands(){
    Trip g;g.r.pc[1]->film=true;
    for(int n=0;n<200;++n){
        g.walk(0,{2,0,1});g.walk(2,{-1,0,2});g.run(100);
        if(n==120){g.take(0,{9000,300,-7000});g.take(2,{9060,300,-7000});}
        if(n%20==19){g.run(1200);g.together(__LINE__,11.4,{false,true,false});}
    }
    const auto lies=g.whereIs(1);
    g.run(26000);                                             // 46 s and more in all, as on one PC of the sortie
    for(const size_t on:{size_t(0),size_t(2)}) CHECK(apart(g.whereOn(on,1),lies)<.5f);
    g.r.pc[1]->film=false;g.run(2500);g.together(__LINE__,11.4);
}

// Shot down while the friends are in the film they were in already when this PC came: not one moment of them has come, and nobody helps yet, but
// nobody has lost either. Then the film is over for one of them, he walks up, and the AC gets up again.
void met(uint64_t film){
    Trip g;auto& a=*g.r.pc[0];auto& b=*g.r.pc[1];auto& c=*g.r.pc[2];const Vec3 at{7975,2849,-6756};
    for(auto* p:{&b,&c}) p->film=true;
    for(auto& p:g.r.pc) p->go(pcs::kTest);
    for(size_t i=0;i<3;++i) g.take(i,at+Vec3{60.f*float(i),0,0});
    g.run(6000);
    const auto unmet=[&](int line){
        const auto f=a.acs.friends();
        stage(f.up==2 && !f.nearest && a.acs.company()==2 && !a.acs.character(Party::id(1)),line,"he is not away in a film",0,0,1);
    };
    unmet(__LINE__);a.air.desk.shoot();g.run(1000);CHECK(a.c.active && a.ap()==1);
    for(uint64_t t=0;t<film;t+=1000){g.run(1000);unmet(__LINE__);CHECK(a.c.active && !a.c.ready && a.c.progress==0 && !a.doomed());}
    b.film=false;g.run(3000);
    CHECK(a.acs.friends().up==2 && a.acs.friends().nearest && std::abs(a.acs.friends().nearest->distance-60)<.1f && a.c.progress==0);
    g.take(1,at+Vec3{9,0,0});g.run(2500);CHECK(a.c.active && a.c.progress>.4f && a.c.progress<.6f && !a.doomed());
    g.run(3000);CHECK(a.c.ready);a.air.press();g.run(600);CHECK(!a.c.active && a.ap()==pcs::kFull/2 && !a.doomed());
}

// The windows: shut on every PC as long as somebody else is there, and as the game has them when alone and at home.
void windows(){
    Party r(3);
    for(auto& p:r.pc) guides(p->w);
    r.run(100);for(auto& p:r.pc) CHECK(flags(p->w)==kShut && p->air.windowsShut()==2);
    // Two go home. The one who is left has nobody any more: its windows come again.
    r.pc[1]->go(Cabin::kHome);r.pc[2]->go(Cabin::kHome);r.run(25000);
    for(auto& p:r.pc) CHECK(!p->acs.company() && flags(p->w)==kFlags && !p->air.windowsShut());
    // Out again: shut again.
    for(auto& p:r.pc) p->go(pcs::kTest);
    r.run(20000);for(auto& p:r.pc) CHECK(p->acs.company()==2 && flags(p->w)==kShut);
}
// The table alone: another one in its place, one of another kind, one that cannot be read for a moment, the add-on loaded anew.
void table(){
    World w;ac6::coopguide::ShutWindows s;
    CHECK(!s.step(w,true));                                    // none there yet
    const auto file=guides(w);
    CHECK(!s.step(w,false) && flags(w)==kFlags);               // alone: not touched
    CHECK(s.step(w,true)==2 && flags(w)==kShut);
    ac6::coopguide::ShutWindows anew;CHECK(anew.step(w,true)==2 && !anew.step(w,false) && flags(w)==kFlags);
    CHECK(s.step(w,true)==2);
    const auto entry=w.repo+ac6::coopguide::kTable*72ull+0x88;const auto was=w.peek<uint64_t>(entry);
    w.poke<uint64_t>(entry,0);CHECK(s.step(w,true)==2 && s.step(w,false)==2);
    w.poke(entry,was);CHECK(!s.step(w,false) && flags(w)==kFlags);
    CHECK(s.step(w,true)==2 && flags(w)==kShut);
    w.poke<uint64_t>(entry,0);w.block(file,0x4000);w.poke(entry,was);CHECK(!s.step(w,false));     // empty now: nothing is written
    guides(w,"TUTORIAL_PARAM_XX");CHECK(!s.step(w,true) && flags(w)==kFlags && !s.step(w,false) && flags(w)==kFlags);
    guides(w);w.poke<uint16_t>(ac6::coopfoes::paramFile(w,ac6::coopguide::kTable)+0x0A,uint16_t(0xFFFF));CHECK(!s.step(w,true) && flags(w)==kFlags);
}
}  // namespace

int main(){
    table();windows();stands();met(8000);met(60000);
    // From and to where the film of the sortie took them, and when it was over on each PC.
    const Vec3 from{7975,2849,-6756},to{1160,401,-1394};
    film(from,to,{2000,0,2500});
    film(from,to,{0,19000,1000});                              // nobody skips, and one began 19 s later
    film(from,{to.x+3000,to.y,to.z+13400},{0,2000,0});         // 15 km
    film(from,{from.x+1500,from.y,from.z},{0,2000,500});       // not far
    if(wrong){std::fprintf(stderr,"far friends: %u things wrong\n",wrong);return 1;}
    std::puts("far friends: three PCs after a film that ends at different times, 1.5 to 15 km away, one that stands, one who comes out of the film to help, the windows shut and back ok");
}
