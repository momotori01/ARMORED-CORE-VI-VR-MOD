// The lock sight of the flat HUD: found only in the 1.09 layout, hidden by
// moving one pointer inside the game's own HUD data, and given back whenever
// the add-on is not drawing its own.
#include "marker_fake_memory.hpp"
#include <cstdio>

namespace {
int failures=0;
void check(bool ok,const char* what){
    if(!ok){ std::printf("FAIL %s\n",what); ++failures; }
}
using namespace ac6;
namespace o=lockhud::off;
using lockhud::State;

uint64_t pointer(const markertest::Fake& f,uintptr_t s,uint32_t at){
    uint64_t v{};
    (void)f.read(s+at,&v,8);
    return v;
}
}

int main(){
    {   // no HUD data: nothing found, nothing written
        markertest::Fake f; f.game(); f.writable=true;
        check(!lockhud::supported(f),"a build without the sight code is unsupported");
        const uintptr_t s=f.hud();
        check(lockhud::supported(f),"the 1.09 code is recognised");
        f.poke<uint64_t>(f.feMan+o::Fe_Data,0);
        check(!lockhud::sight(f),"no HUD data");
        check(lockhud::set(f,true)==State::absent && f.writes==0,"absent: no write");
        (void)s;
    }
    {   // hide and show
        markertest::Fake f; f.game(); f.writable=true;
        const uintptr_t s=f.hud();
        check(lockhud::sight(f)==s && lockhud::state(f)==State::shown,"found as built");
        check(f.hudFrame(true,960.f,545.5f,165)==1,"the view sees the sight");
        lockhud::Reading r{};
        check(lockhud::read(f,r) && !r.look && r.shown && r.x==960.f && r.y==545.5f && r.range==165,"reading");
        check(lockhud::set(f,false)==State::shown && f.writes==0,"show when shown: no write");
        check(lockhud::set(f,true)==State::hidden,"hidden");
        check(f.writes==2,"one spare byte and one pointer");
        check(pointer(f,s,o::Sight_ToShown)==s+o::Sight_Spare,"the pointer stays inside the object");
        uint8_t spare=1; (void)f.read(s+o::Sight_Spare,&spare,1);
        check(spare==0,"the spare byte is zero");
        check(f.hudFrame(true,961.f,544.f,164)==0,"the view no longer sees it");
        uint8_t shown=0; (void)f.read(s+o::Sight_Shown,&shown,1);
        check(shown==1,"the game's own byte is untouched");
        check(lockhud::read(f,r) && !r.look && r.shown && r.x==961.f,"the game's values are still read");
        check(pointer(f,s,o::Sight_ToPlace)==s+o::Sight_Place && pointer(f,s,o::Sight_ToRange)==s+o::Sight_Range &&
              pointer(f,s,o::Sight_ToBegan)==s+o::Sight_Began && pointer(f,s,o::Sight_ToExtra)==s+o::Sight_Extra,
              "the other pointers are untouched");
        const unsigned before=f.writes;
        check(lockhud::set(f,true)==State::hidden && f.writes==before,"hide when hidden: no write");
        f.poke<uint8_t>(s+o::Sight_Spare,7);   // should never happen; repaired without moving the pointer
        check(lockhud::set(f,true)==State::hidden && f.writes==before+1,"a dirty spare byte is cleared");
        check(lockhud::set(f,false)==State::shown,"shown again");
        check(pointer(f,s,o::Sight_ToShown)==s+o::Sight_Shown,"the constructor's pointer is back");
        check(f.hudFrame(true,960.f,545.f,165)==1,"the view sees it again");
    }
    {   // anything unexpected is left alone
        markertest::Fake f; f.game(); f.writable=true;
        const uintptr_t s=f.hud();
        f.poke<uint64_t>(s+o::Sight_ToShown,s+o::Sight_Extra);
        check(lockhud::state(f)==State::foreign && lockhud::set(f,true)==State::foreign && f.writes==0,"foreign pointer: no write");
        check(lockhud::set(f,false)==State::foreign && f.writes==0,"foreign pointer: not restored either");
        f.poke<uint64_t>(s+o::Sight_ToShown,s+o::Sight_Shown);
        f.poke<uint64_t>(s,f.image+lockhud::rva::SightVtable+8);
        check(!lockhud::sight(f) && lockhud::set(f,true)==State::absent && f.writes==0,"another vtable: not the sight");
        f.poke<uint64_t>(s,f.image+lockhud::rva::SightVtable);
        f.poke<uint64_t>(s+o::Sight_ToRange,s+o::Sight_Range+8);
        check(!lockhud::sight(f) && lockhud::set(f,true)==State::absent && f.writes==0,"another layout: not the sight");
    }
    {   // refused writes
        markertest::Fake f; f.game();
        const uintptr_t s=f.hud();
        check(lockhud::set(f,true)==State::failed,"read-only memory: failed");
        check(pointer(f,s,o::Sight_ToShown)==s+o::Sight_Shown,"and unchanged");
        f.writable=true;
        f.refuse=[&](uintptr_t a){ return a==s+o::Sight_ToShown; };
        check(lockhud::set(f,true)==State::failed,"pointer write refused: failed");
        check(pointer(f,s,o::Sight_ToShown)==s+o::Sight_Shown && f.hudFrame(true,1.f,2.f,3)==1,"the sight is still shown");
        f.poke<uint8_t>(s+o::Sight_Spare,0xCD);   // dirty again: the first attempt had cleared it
        f.refuse=[&](uintptr_t a){ return a==s+o::Sight_Spare; };
        check(lockhud::set(f,true)==State::failed && pointer(f,s,o::Sight_ToShown)==s+o::Sight_Shown,
              "spare byte refused: the pointer is not moved");
    }
    {   // the gate: hidden only while the add-on draws its own
        markertest::Fake f; f.game(); f.writable=true;
        const uintptr_t s=f.hud();
        lockhud::Gate g;
        const int64_t t=1'000'000'000;
        check(g.tick(f,t)==State::shown && f.writes==0,"nobody drawing: shown, no write");
        g.drawing(t);
        check(g.tick(f,t+11'000'000)==State::hidden,"drawing: hidden");
        check(g.tick(f,t-5'000'000)==State::hidden,"a tick slightly behind the present side still counts");
        g.drawing(t+11'000'000);
        check(g.tick(f,t+22'000'000)==State::hidden,"still hidden");
        check(g.tick(f,t+11'000'000+lockhud::Gate::grace)==State::hidden,"inside the grace time");
        check(g.tick(f,t+12'000'000+lockhud::Gate::grace)==State::shown,"present side silent: shown again");
        check(pointer(f,s,o::Sight_ToShown)==s+o::Sight_Shown,"restored");
        g.drawing(t+2*lockhud::Gate::grace);
        check(g.tick(f,t+2*lockhud::Gate::grace+1)==State::hidden,"hidden again");
        g.stopped();
        check(g.tick(f,t+2*lockhud::Gate::grace+2)==State::shown,"stopped: shown at once");
        // a new mission builds new HUD data: the old one is gone, the new one is as built
        g.drawing(t+3*lockhud::Gate::grace);
        check(g.tick(f,t+3*lockhud::Gate::grace)==State::hidden,"hidden before the reload");
        f.poke<uint64_t>(f.feMan+o::Fe_Data,0);
        check(g.tick(f,t+3*lockhud::Gate::grace+1)==State::absent,"loading: absent");
        (void)f.hud();
        check(lockhud::state(f)==State::shown,"new HUD data starts shown");
        check(g.tick(f,t+3*lockhud::Gate::grace+2)==State::hidden,"and is hidden on the next tick");
    }
    {   // another game build: never touched
        markertest::Fake f; f.game(); f.writable=true;
        const uintptr_t s=f.hud();
        f.bytes[f.image+lockhud::rva::ViewUpdate+2]^=1;
        lockhud::Gate g;
        g.drawing(5);
        check(g.tick(f,6)==State::absent && !g.usable() && f.writes==0,"unsupported build: no write");
        check(pointer(f,s,o::Sight_ToShown)==s+o::Sight_Shown,"unchanged");
    }
    if(!failures) std::printf("hud_lock_hide: ok\n");
    return failures?1:0;
}
