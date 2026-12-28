// The parts of the lock-on sight: each is hidden and given back on its own,
// stays hidden while the game keeps moving it, and is left alone when it is
// not as the game builds it.
#include "marker_fake_sight.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>

namespace {
int failures=0;
void check(bool ok,const char* what){
    if(!ok){ std::printf("FAIL %s\n",what); ++failures; }
}
using namespace ac6;
namespace o=lockhud::off;
using lockhud::State; using lockhud::Part; using lockhud::bit;

struct Hud {
    markertest::Fake f;
    static const markertest::Fake& ready(markertest::Fake& f){ f.game();(void)f.hud();f.writable=true;return f; }
    const markertest::Fake& made=ready(f);
    markertest::Sight sight{f};
    static constexpr uintptr_t view=markertest::Sight::view,owner=markertest::Sight::owner;
    markertest::Tree& gauges=sight.gauges;
    uintptr_t reticle=sight.reticle;
    Hud(){ f.lockOn(0x10000001,{1,2,30}); }
    template<class T> T get(uintptr_t at) const { return sight.get<T>(at); }
    uint32_t frame(uint32_t at,bool shown,float dt=1/60.f){ return sight.frame(at,shown,dt); }
    bool gaugeSeen(size_t i) const { return sight.gaugeSeen(i); }
    uint32_t crossLook() const { return sight.crossLook(); }
};
bool all(const lockhud::States& s,State want){ return std::all_of(s.begin(),s.end(),[&](State x){ return x==want; }); }
State of(const lockhud::States& s,Part p){ return s[size_t(p)]; }
}

int main(){
    {   // a value goes in only where the one read before still is: in this very process, as in the game
        struct Block { alignas(8) uint64_t pointer{0x1122334455667788}; float frame{3.5f}; uint8_t byte{1},next{7}; alignas(4) std::array<uint32_t,3> padding{1,2,3}; };
        const auto block=std::make_unique<Block>();
        const auto& m=mem::process();
        const auto at=[](auto& x){ return reinterpret_cast<uintptr_t>(&x); };
        check(lockhud::replace(m,at(block->pointer),uint64_t{0x1122334455667788},uint64_t{5}) && block->pointer==5,"a pointer is replaced");
        check(!lockhud::replace(m,at(block->pointer),uint64_t{0x1122334455667788},uint64_t{6}) && block->pointer==5,"a pointer that changed meanwhile is left");
        check(lockhud::replace(m,at(block->frame),3.5f,lockhud::kFar) && block->frame==lockhud::kFar,"a float is replaced");
        check(!lockhud::replace(m,at(block->frame),3.5f,1.f) && block->frame==lockhud::kFar,"a float that changed meanwhile is left");
        check(lockhud::replace(m,at(block->byte),uint8_t{1},uint8_t{0}) && block->byte==0 && block->next==7,"a byte is replaced, not its neighbour");
        check(!lockhud::replace(m,at(block->byte),uint8_t{1},uint8_t{9}) && block->byte==0,"a byte that changed meanwhile is left");
        using Three=std::array<uint32_t,3>;
        check(lockhud::replace(m,at(block->padding),Three{1,2,3},Three{4,5,6}) && block->padding==Three{4,5,6},"twelve bytes, word by word");
        check(!lockhud::replace(m,at(block->padding),Three{1,5,6},Three{7,8,9}) && block->padding==Three{4,5,6},"the first word that changed stops it");
        check(!lockhud::replace(m,at(block->pointer)+4,uint64_t{0},uint64_t{1}),"never across two words");
        static const uint64_t inside=77;  // in the image: read only there, and refused before that matters
        check(!lockhud::replace(m,at(inside),uint64_t{77},uint64_t{78}) && inside==77,"never into the image");
        check(!lockhud::replace(m,uintptr_t{0x10000},uint64_t{0},uint64_t{1}),"nothing there: no write, no crash");
    }
    {   // everything, over a second of the game's own frames, and back
        Hud h;
        for(int i=0;i<60;++i){ h.frame(o::View_Ring,true);h.frame(o::View_Arcs,true); }
        check(h.get<uint32_t>(h.view+o::View_Ring+o::Clip_Frame)==1,"locked: the ring is shown");
        check(all(lockhud::hideParts(h.f,0),State::shown) && h.f.writes==0,"nothing to hide: no write");
        check(all(lockhud::hideParts(h.f,lockhud::kEveryPart),State::hidden),"all hidden");
        bool stays=true;
        for(int i=0;i<60;++i) stays=h.frame(o::View_Ring,true)>=4 && h.frame(o::View_Arcs,true)>=11 && stays;
        check(stays,"the clips stay on their last frame while the game wants them shown");
        check(h.crossLook()==2 && !h.gaugeSeen(0) && h.gaugeSeen(1),"white cross; only the locked target's gauge is gone");
        const unsigned before=h.f.writes;
        check(all(lockhud::hideParts(h.f,lockhud::kEveryPart),State::hidden) && h.f.writes==before,"hidden already: no write");
        check(all(lockhud::hideParts(h.f,0),State::shown),"all back");
        check(h.crossLook()==1 && h.gaugeSeen(0),"the game's own values are read again");
        check(h.get<float>(h.view+o::View_Ring+o::Clip_Now)==4.f && h.get<float>(h.view+o::View_Arcs+o::Clip_Now)==11.f,"the clips are back at the last frame");
        // given back, and hidden again before the game's next frame: its frame number is still the far one
        check(h.get<uint32_t>(h.view+o::View_Ring+o::Clip_Frame)==33554432 && all(lockhud::hideParts(h.f,0),State::shown),"given back: shown, whatever the frame number says");
        check(all(lockhud::hideParts(h.f,lockhud::kEveryPart),State::hidden) && all(lockhud::hideParts(h.f,0),State::shown),"hidden and back within one frame");
        for(int i=0;i<60;++i){ h.frame(o::View_Ring,true);h.frame(o::View_Arcs,true); }
        check(h.get<uint32_t>(h.view+o::View_Arcs+o::Clip_Frame)==1,"and fade in by themselves");
    }
    for(const float dt:{.034f,.1f,2.f}){   // a slow frame while hidden: 30*dt is no longer lost in rounding, the position moves a little
        Hud h;
        (void)lockhud::hideParts(h.f,lockhud::kEveryPart);
        (void)h.frame(o::View_Ring,true,dt);(void)h.frame(o::View_Arcs,true,dt);
        const float moved=h.get<float>(h.view+o::View_Ring+o::Clip_Now);
        check(moved<lockhud::kFar && moved>lockhud::kFar-100.f,"the slow frame moved it");
        check(all(lockhud::hideParts(h.f,lockhud::kEveryPart),State::hidden) && h.get<float>(h.view+o::View_Ring+o::Clip_Now)==lockhud::kFar &&
              h.get<float>(h.view+o::View_Arcs+o::Clip_Now)==lockhud::kFar,"still hidden, and put back to the far value");
        for(int i=0;i<100;++i){ (void)h.frame(o::View_Ring,true,dt);(void)h.frame(o::View_Arcs,true,dt); }   // nobody ticks for a while
        check(all(lockhud::hideParts(h.f,0),State::shown) && h.get<float>(h.view+o::View_Ring+o::Clip_Now)==4.f &&
              h.get<float>(h.view+o::View_Arcs+o::Clip_Now)==11.f,"and given back from wherever it drifted to");
    }
    {   // the lock moves to another target, then ends
        Hud h;
        (void)lockhud::hideParts(h.f,bit(Part::gauge));
        h.f.poke<uint64_t>(h.f.entry+targets::off::Entry_Point,h.f.object+0x1000);
        check(of(lockhud::hideParts(h.f,bit(Part::gauge)),Part::gauge)==State::hidden && h.gaugeSeen(0) && !h.gaugeSeen(1),"the first gauge is given back, the second hidden");
        h.f.release();
        check(of(lockhud::hideParts(h.f,bit(Part::gauge)),Part::gauge)==State::absent && h.gaugeSeen(0) && h.gaugeSeen(1),"no lock: every gauge is given back");
    }
    {   // another enemy's gauge that is drawn elsewhere goes too, whatever the parts say
        Hud h;
        const uintptr_t second[]{h.gauges.entry(1)};
        check(of(lockhud::hideParts(h.f,bit(Part::gauge),second),Part::gauge)==State::hidden && !h.gaugeSeen(0) && !h.gaugeSeen(1),"both gauges are gone");
        check(of(lockhud::hideParts(h.f,0,second),Part::gauge)==State::shown && h.gaugeSeen(0) && !h.gaugeSeen(1),"only the other one");
        (void)lockhud::hideParts(h.f,0);
        check(h.gaugeSeen(1),"and back");
        lockhud::SightGate g;
        constexpr int64_t t=1'000'000'000;
        (void)g.tick(h.f,t,second);
        check(!g.hiding() && h.gaugeSeen(1),"nobody draws: it stays");
        g.drawing(t);
        (void)g.tick(h.f,t+1,second);
        check(g.hiding() && !h.gaugeSeen(1),"drawn: gone");
        g.stopped();
        (void)g.tick(h.f,t+2,second);
        check(!g.hiding() && h.gaugeSeen(1),"and back when the drawing stops");
    }
    {   // one part is not as built: that one alone is left out
        struct Odd { Part part; uintptr_t at; uint64_t value; State now; };
        Hud base;
        const Odd odd[]{{Part::ring,base.view+o::View_Ring,1,State::absent},{Part::arcs,base.view+o::View_Arcs,1,State::absent},
            {Part::cross,base.reticle+0x40,base.reticle,State::absent},{Part::cross,base.reticle+o::Reticle_ToLock,base.reticle,State::foreign},
            {Part::gauge,base.gauges.entry(0)+o::Gauge_ToShown,base.gauges.entry(0),State::foreign},{Part::gauge,base.gauges.entry(0),1,State::absent}};
        for(const auto& x:odd){
            Hud h;
            h.f.poke<uint64_t>(x.at,x.value);
            const auto s=lockhud::hideParts(h.f,lockhud::kEveryPart);
            bool others=true;
            for(size_t i=0;i<lockhud::kParts;++i) if(i!=size_t(x.part)) others=others && s[i]==State::hidden;
            check(of(s,x.part)==x.now && others && h.get<uint64_t>(x.at)==x.value,"left out on its own");
        }
        Hud h;   // a clip position outside the clip is someone else's
        h.f.poke<float>(h.view+o::View_Ring+o::Clip_Now,900.f);
        check(of(lockhud::hideParts(h.f,lockhud::kEveryPart),Part::ring)==State::foreign && h.get<float>(h.view+o::View_Ring+o::Clip_Now)==900.f,"a foreign clip position is kept");
    }
    {   // the display side belongs to other HUD data, or the HUD data is not the 1.09 one
        Hud h;
        h.f.poke<uint64_t>(h.owner+o::Owner_Data,h.f.hudData+8);
        const auto s=lockhud::hideParts(h.f,lockhud::kEveryPart);
        check(of(s,Part::ring)==State::absent && of(s,Part::arcs)==State::absent && of(s,Part::box)==State::hidden,"another display side: no clip is touched");
        Hud g;
        g.f.poke<uint64_t>(g.f.hudData+o::Data_Sight,1);
        check(all(lockhud::hideParts(g.f,lockhud::kEveryPart),State::absent) && g.f.writes==0,"other HUD data: no write at all");
    }
    {   // a refused write
        Hud h;
        h.f.refuse=[&](uintptr_t a){ return a==h.reticle+o::Reticle_Spare || a==h.view+o::View_Ring+o::Clip_Now; };
        const auto s=lockhud::hideParts(h.f,lockhud::kEveryPart);
        check(of(s,Part::cross)==State::failed && of(s,Part::ring)==State::failed && h.crossLook()==1,"padding refused: the pointer is not moved");
        check(of(s,Part::arcs)==State::hidden && of(s,Part::gauge)==State::hidden,"the others are hidden");
    }
    {   // the gate
        Hud h;
        lockhud::SightGate g(bit(Part::ring)|bit(Part::arcs));
        constexpr int64_t t=1'000'000'000;
        check(all(g.tick(h.f,t),State::shown) && h.f.writes==0,"nobody drawing: nothing written");
        g.drawing(t);
        const auto s=g.tick(h.f,t+1);
        check(of(s,Part::ring)==State::hidden && of(s,Part::arcs)==State::hidden && of(s,Part::box)==State::shown && of(s,Part::cross)==State::shown,"only the chosen parts");
        check(all(g.tick(h.f,t+lockhud::Gate::grace+2),State::shown),"present side silent: all back");
        Hud other;
        other.f.bytes[other.f.image+lockhud::rva::ViewUpdate+2]^=1;
        lockhud::SightGate x(lockhud::kEveryPart);
        x.drawing(t);
        check(all(x.tick(other.f,t+1),State::absent) && !x.usable() && other.f.writes==0,"another build: never touched");
    }
    // ---- the FCS circle stays near the front (hud_sight_hold.hpp)
    using lockhud::Spot; using lockhud::Hold; using lockhud::Held;
    const uintptr_t circleByte=markertest::Sight::display+o::Circle_Follows;
    const Spot front{960.f,517.24f};
    const auto away=[](Spot s,Spot from){ return lockhud::apart(s,from); };
    {   // ordinary aiming: it follows, a frame late where it stood still before
        Hud h;h.sight.circle();
        Hold hold;
        float late=0;
        int lates=0;
        bool never=true;
        for(int i=0;i<200;++i){
            const Spot to{960.f+80.f*std::sin(float(i)*.1f),549.f};
            const float by=away(h.sight.aim(to),to);
            late=std::max(late,by);lates+=by>.5f;
            (void)hold.tick(h.f,true);
            never=never && !hold.away();
        }
        check(never && hold.usable() && late<=8.1f && lates<=20,"82 px is let through");
    }
    for(const float step:{5.f,20.f,78.f,-78.f}){   // a turn to the edge of the screen and back; 78 px a frame is the fastest seen
        Hud h;h.sight.circle();
        Hold hold;
        float most=0,jump=0,x=960.f;
        Spot last=h.sight.aim({x,549.f});(void)hold.tick(h.f,true);
        bool held=false,together=true;
        const int frames=int(800.f/std::fabs(step));
        for(int i=0;i<frames*2+20;++i){
            x+=i<frames?step:i<frames*2?-step:0.f;
            const Spot now=h.sight.aim({x,549.f});
            held=hold.tick(h.f,true)==State::hidden || held;
            together=together && h.sight.smallSight()==now && hold.current(Held::sight)==hold.current(Held::circle);
            most=std::max(most,away(now,front));jump=std::max(jump,away(now,last));last=now;
        }
        check(held && most<=110.f,"the circle stays near the front");
        check(together,"and the small sight with it");
        check(jump<=std::fabs(step)+100.f,"and does not fly when it follows again");
        check(!hold.away() && away(last,{960.f,549.f})<.01f && h.sight.gaugeAt(0)==last,"all three are where the game has them");
        const unsigned written=h.f.writes;
        for(int i=0;i<50;++i){ h.sight.aim({960.f,549.f});(void)hold.tick(h.f,true); }
        check(h.f.writes==written && hold.holding(),"at rest it waits, and nothing is written");
    }
    {   // the frame of the target assist: told with the place of the circle
        Hud h;h.sight.circle();
        Hold hold;
        const uintptr_t seen=h.f.hudData+o::Data_AssistFrame;
        h.f.poke<uint8_t>(seen,0);
        h.sight.aim(front);(void)hold.tick(h.f,true);
        check(!hudaim::assist().on,"no assist, no frame");
        h.f.poke<uint8_t>(seen,1);
        (void)hold.tick(h.f,true);
        auto a=hudaim::assist();
        check(a.on && a.x==0 && a.y==0,"the frame with the circle at rest");
        h.sight.aim({1000,500});(void)hold.tick(h.f,true);
        const Spot moved=h.sight.aim({1000,500});(void)hold.tick(h.f,true);
        a=hudaim::assist();
        check(a.on && std::fabs(a.x-(moved.x-front.x))<.13f && std::fabs(a.y-(moved.y-front.y))<.13f && a.x>30 && a.y<-10,"and with the circle where the game has it");
        for(float x=1000;x<1500;x+=30){ h.sight.aim({x,549.f});(void)hold.tick(h.f,true); }
        a=hudaim::assist();
        check(hold.holding() && a.on && a.x<130.f,"with the circle that is held, not with the enemy");
        h.f.poke<uint8_t>(seen,0);(void)hold.tick(h.f,true);
        check(!hudaim::assist().on && hudaim::assist().x>30.f,"the assist is off; where the circle is, is told all the same");
        h.f.poke<uint8_t>(seen,1);(void)hold.tick(h.f,true);
        check(hudaim::assist().on,"on again");
        h.f.poke<uint64_t>(markertest::Sight::display+o::Circle_Control,1);(void)hold.tick(h.f,true);
        check(!hudaim::assist().on,"no circle, no frame");
    }
    {   // the lock is lost out there: the place comes back in a few frames, the circle does not go out to meet it
        Hud h;h.sight.circle();
        Hold hold;
        float most=0;
        for(float x=960;x>100;x-=60){ most=std::max(most,away(h.sight.aim({x,549.f}),front));(void)hold.tick(h.f,true); }
        check(hold.holding(),"held");
        for(const Spot s:{Spot{743,528},Spot{946,518},Spot{959,517.2f},front,front,front,front,front,front,front}){ most=std::max(most,away(h.sight.aim(s,1),front));(void)hold.tick(h.f,true); }
        check(!hold.away() && most<=130.f && h.sight.aim(front,1)==front,"back at the front by the short way");
        // no lock and at rest somewhere else: not our business
        for(float x=960;x>100;x-=60){ h.sight.aim({x,549.f});(void)hold.tick(h.f,true); }
        for(unsigned i=0;i<Hold::settle+3;++i){ h.sight.aim({300,549.f},1);(void)hold.tick(h.f,true); }
        check(!hold.holding() && h.sight.aim({300,549.f},1).x==300.f,"a free circle at rest is given back wherever it is");
    }
    {   // A lock that begins far away: the game has the circle there at once, the small sight later (242164296 of the flight of 2026-12-25; BACKLOG 153).
        constexpr Spot small[]{{1013,521},{1217,537},{1335,549},{1377,554},{1392,558},{1386,561},{1363,564},{1332,566},{1310,567},{1284,567},{1259,566},{1218,557},{1110,535},{1010,520}};
        constexpr Spot enemy[]{{1672,568},{1594,569},{1530,569},{1479,570},{1407,570},{1342,570},{1291,571},{1252,570},{1233,568},{1217,567},{1178,556},{1114,535},{1040,522},{1005,519}};
        for(const Spot last:{front,Spot{961,522},Spot{960,520.6f}}){       // from rest, and creeping back from the lock before
            Hud h;h.sight.circle();
            Hold hold;
            for(int i=0;i<60;++i){ h.sight.aim(front,1);(void)hold.tick(h.f,true); }
            if(last!=front) for(int i=0;i<3;++i){ h.sight.aim({last.x,last.y-.3f*i},1);(void)hold.tick(h.f,true); }
            float most=0,arcs=0,cross=0;
            for(size_t i=0;i+1<std::size(small);++i) for(int k=0;k<4;++k){
                const auto at=[&](const Spot* p){return Spot{p[i].x+(p[i+1].x-p[i].x)*k/4.f,p[i].y+(p[i+1].y-p[i].y)*k/4.f};};
                const Spot circle=h.sight.aim(at(small),3,at(enemy));
                most=std::max(most,away(circle,front));cross=std::max(cross,away(h.sight.smallSight(),front));
                if(i || k) arcs=std::max(arcs,away(h.sight.gaugeAt(0),circle));
                (void)hold.tick(h.f,true);
            }
            check(most<=100.f && cross<=130.f && arcs<.01f,"the circle does not go out to a lock that begins far away");
            check(away(h.sight.aim({1000,520},3,{1000,520}),front)<=130.f,"and follows when that is near");
        }
    }
    {   // An enemy that is only seen (level 2), far to the left for a minute: the same, and that place is not taken for the front.
        Hud h;h.sight.circle();
        Hold hold;
        for(int i=0;i<60;++i){ h.sight.aim(front,1);(void)hold.tick(h.f,true); }
        float most=0;
        for(int i=0;i<600;++i){
            const float k=std::min(1.f,float(i)/20);
            most=std::max(most,away(h.sight.aim({960-717*k,517+175*k},2),front));(void)hold.tick(h.f,true);
        }
        check(most<=130.f,"a seen enemy does not take the circle along");
        for(int i=0;i<600;++i){ most=std::max(most,away(h.sight.aim({730,292},2),front));(void)hold.tick(h.f,true); }
        check(most<=130.f && hold.rest()==front,"nor does it move the front");
        for(int i=0;i<20;++i){ h.sight.aim(front,1);(void)hold.tick(h.f,true); }
        check(h.sight.aim(front,1)==front && !hold.away(),"and back at rest");
    }
    {   // the front is learned while nothing is locked, but never from a corner
        Hud h;h.sight.circle({0,0});
        Hold hold;
        for(unsigned i=0;i<Hold::settle*2;++i){ h.sight.aim({0,0},1);(void)hold.tick(h.f,true); }
        check(hold.rest()==front,"(0, 0) before the first aim is no front");
        for(unsigned i=0;i<Hold::settle*2;++i){ h.sight.aim({960,640},1);(void)hold.tick(h.f,true); }
        check(hold.rest()==Spot{960,640},"learned");
        h.sight.aim({960,670});
        bool near60=hold.tick(h.f,true)==State::shown;
        h.sight.aim({960,700});
        near60=hold.tick(h.f,true)==State::shown && near60;
        check(near60,"60 px from there is near");
    }
    {   // behind the camera there is no place; a HUD that cannot be read for a moment; switched off
        Hud h;h.sight.circle();
        Hold hold;
        for(float x=960;x<1500;x+=30){ h.sight.aim({x,549.f});(void)hold.tick(h.f,true); }
        const float nan=std::nanf("");
        h.sight.aim({nan,nan});
        check(hold.tick(h.f,true)==State::hidden,"no place: held as before");
        const uintptr_t clip=markertest::Sight::display+o::Circle_Control;
        const auto control=h.get<uint64_t>(clip);
        h.f.poke<uint64_t>(clip,1);
        check(hold.tick(h.f,true)==State::absent && hold.holding(),"unreadable for a moment: still known as ours");
        check(hold.current(Held::sight)==State::hidden,"the other part is not concerned");
        h.f.poke<uint64_t>(clip,control);
        check(hold.tick(h.f,true)==State::hidden && hold.tick(h.f,false)==State::shown && h.get<uint8_t>(circleByte)==1 && h.get<uint8_t>(h.view+o::View_Follows)==1,"and given back");
        h.sight.aim({1400,549.f});
        check(hold.tick(h.f,true)==State::shown && h.get<uint8_t>(circleByte)==1 && h.get<uint8_t>(h.view+o::View_Follows)==1,"it is not held out there");
    }
    {   // a new HUD follows by itself; a byte that is 0 without us stays 0
        Hud h;h.sight.circle();
        Hold hold;
        for(float x=960;x<1500;x+=30){ h.sight.aim({x,549.f});(void)hold.tick(h.f,true); }
        h.sight.circle();
        check(hold.tick(h.f,true)==State::hidden && h.sight.aim(front,1)==front,"a new HUD: it waits at the front");
        for(const float x:{985.f,990.f,995.f}){ h.sight.aim({x,549.f});(void)hold.tick(h.f,true); }
        check(h.sight.aim({1000,549.f}).x==1000.f,"and follows from there");
        Hud g;g.sight.circle();
        g.f.poke<uint8_t>(g.view+o::View_Follows,0);g.f.poke<uint8_t>(circleByte,0);
        Hold other;
        check(other.tick(g.f,true)==State::foreign && other.tick(g.f,false)==State::foreign && g.f.writes==0,"someone else's 0 is left alone");
        g.f.poke<uint8_t>(circleByte,7);
        check(other.tick(g.f,true)==State::foreign && g.f.writes==0,"and so is what is no flag");
        g.sight.circle();g.f.poke<uint8_t>(g.view+o::View_Follows,0);
        for(float x=960;x<1500;x+=30){ g.sight.aim({x,549.f});(void)other.tick(g.f,true); }
        check(other.current()==State::hidden && other.current(Held::sight)==State::foreign && g.get<uint8_t>(g.view+o::View_Follows)==0 && other.arcs()==State::hidden,"the circle is held, and the arcs with it, even when the small sight cannot be");
    }
    {   // refused writes, another build, no circle at all
        Hud h;h.sight.circle();
        h.f.refuse=[&](uintptr_t a){ return a==h.view+o::View_Follows || a==circleByte; };
        Hold hold;
        bool failed=false;
        for(float x=960;x<1100;x+=30){ h.sight.aim({x,549.f});failed=hold.tick(h.f,true)==State::failed || failed; }
        check(failed && !hold.holding(),"a refused write holds nothing");
        Hud g;g.sight.circle();g.f.bytes[g.f.image+lockhud::rva::ReticleUpdate+5]^=1;
        Hold other;
        g.sight.aim({1100,549.f});
        check(other.tick(g.f,true)==State::absent && !other.usable() && g.f.writes==0,"another build: never touched");
        Hud c;c.sight.circle();c.f.bytes[c.f.image+lockhud::rva::CircleMove+2]^=1;
        Hold third;
        c.sight.aim({1100,549.f});
        check(third.tick(c.f,true)==State::absent && !third.usable() && c.f.writes==0,"nor when only the white circle differs");
        Hold wide(200.f);wide.choose(1);Hud k;k.sight.circle();k.sight.aim({1070,517});
        check(wide.tick(k.f,true)==State::hidden,"a limit out of range is the usual one");
    }
    {   // The arcs over the circle stay on it. A lock of the flight of 2026-12-24 with the headset, 16:51:46, 20 places a
        // second, from where the circle was let go last: the game's own arcs were up to 350 px from the circle (BACKLOG 112).
        // Up to 293 here: on the straight way between two places the circle is held at x 844, in the flight it had got to 788.
        constexpr Spot flown[]{
            {944,532},{922,527},{886,522},{773,509},{734,506},{708,501},{690,493},{678,487},{672,483},{669,481},{669,486},{673,490},{681,496},
            {693,501},{701,508},{715,512},{725,510},{731,496},{739,484},{749,479},{757,475},{766,468},{781,460},{798,453},{817,452},{832,451},
            {853,447},{877,436},{907,428},{929,420},{961,410},{1003,397},{1026,394},{1046,392},{1062,395},{1071,397},{1075,404},{1080,395},
            {1084,394},{1084,390},{1085,389},{1082,388},{1086,403},{1096,415},{1109,424},{1113,426},{1118,429},{1122,430},{1125,434},{1129,437},
            {1132,443},{1137,498},{1123,520},{1107,542},{1080,551},{1049,554},{1017,563},{985,573},{953,574},{931,573},{905,571},{882,569},
            {861,566},{843,561},{822,555},{803,547},{787,539},{772,530},{763,522},{754,512},{752,503},{753,492},{756,483},{761,475},{762,486},
            {765,470},{777,449},{783,451},{788,454},{793,456},{797,456},{801,454},{806,451},{901,448},{958,422},{996,419},{1018,418},{1033,427},
            {1053,427},{1071,423},{1080,427},{1078,434},{1083,407},{1079,388},{1071,384},{1063,387},{1050,396},{1038,406},{998,445},{994,451},
            {986,461},{976,473},{971,479},{968,480},{967,486},{967,508},{965,534},{959,515},{960,503},{958,494},{958,487},{958,481},{956,482},
            {955,487},{957,489},{960,497},{962,500},{966,502},{967,506},{967,507},{966,506},{962,510},{903,447},{903,441},{893,435},{885,431},
            {886,431},{896,435},{914,444},{984,485},{1001,498},{1015,522},{1019,519},{1017,507},{1009,493},{998,484},{985,481},{976,480},{967,479},
            {963,478},{960,479},{959,485},{961,500},{967,515},{980,510},{999,508},{1024,506},{1043,508},{1058,510},{1063,510},{1068,511},{1077,513},
            {1085,514},{1090,515}};
        Hud h;h.sight.circle();
        h.f.poke(h.gauges.entry(1)+o::Gauge_Place,Spot{300,200});
        Hold hold;
        float most=0,alone=0;
        unsigned held=0,turns=0;
        bool was=false,other=true;
        for(size_t i=0;i+1<std::size(flown);++i) for(int k=0;k<3;++k){   // 60 frames a second
            const Spot a=flown[i],b=flown[i+1];
            const Spot at{a.x+(b.x-a.x)*k/3.f,a.y+(b.y-a.y)*k/3.f},circle=h.sight.aim(at);
            most=std::max(most,away(h.sight.gaugeAt(0),circle));
            alone=std::max(alone,away(at,circle));
            other=other && h.sight.gaugeAt(1)==Spot{300,200};
            const bool now=hold.tick(h.f,true)==State::hidden;
            check((hold.arcs()==State::hidden)==now,"the arcs are led while the circle is held, and only then");
            held+=now;turns+=now!=was;was=now;
        }
        std::printf("arcs over the circle: %u of %zu frames held in %u turns, the game's own way up to %.0f px off, now %.2f px\n",held,3*(std::size(flown)-1),turns,alone,most);
        check(held>250 && turns>=6 && alone>250.f,"the flight does ask for it");
        check(most<.01f,"the arcs are on the circle in every frame");
        check(other,"the gauge of another enemy goes its own way");
        (void)hold.tick(h.f,false);
        check(!hold.holding() && h.get<uint64_t>(h.gauges.entry(0)+o::Gauge_ToPlace)==h.gauges.entry(0)+o::Gauge_Place,"and given back");
    }
    {   // The lock goes from one enemy to the next while the circle is held; then nobody is locked; a pointer that is not the game's.
        Hud h;h.sight.circle();
        Hold hold;
        const auto turn=[&](float to,uint8_t level=3){for(float x=960;x!=to;x+=to>960?30.f:-30.f){h.sight.aim({x,549.f},level);(void)hold.tick(h.f,true);}};
        const auto to=[&](size_t i){return h.get<uint64_t>(h.gauges.entry(i)+o::Gauge_ToPlace);};
        const auto own=[&](size_t i){return uint64_t(h.gauges.entry(i)+o::Gauge_Place);};
        const uint64_t circle=markertest::Sight::display+o::Circle_Place;
        turn(1500);
        check(to(0)==circle && to(1)==own(1) && hold.arcs()==State::hidden,"the locked one is led");
        const uint64_t first=h.f.object;
        const auto lock=[&](uint64_t point){h.f.poke<uint64_t>(h.f.entry+ac6::targets::off::Entry_Point,point);};
        lock(first+0x1000);
        (void)hold.tick(h.f,true);
        check(to(0)==own(0) && to(1)==circle,"the next enemy: its arcs, and the first one's are given back");
        lock(first);
        h.sight.aim({960,549.f});(void)hold.tick(h.f,true);h.sight.aim({960,549.f});(void)hold.tick(h.f,true);
        check(to(0)==own(0) && to(1)==own(1) && !hold.holding(),"near the front all go their own way");
        h.f.poke<uint64_t>(h.gauges.entry(0)+o::Gauge_ToPlace,h.view);
        turn(1500);
        check(to(0)==h.view && hold.arcs()==State::foreign && hold.current()==State::hidden,"what is not as built is left alone, and the circle is held all the same");
        Hud g;g.sight.circle();
        g.f.refuse=[&](uintptr_t a){return a==g.gauges.entry(0)+o::Gauge_ToPlace;};
        Hold no;
        for(float x=960;x<1500;x+=30){g.sight.aim({x,549.f});(void)no.tick(g.f,true);}
        check(no.arcs()==State::failed && no.current()==State::hidden && g.get<uint64_t>(g.gauges.entry(0)+o::Gauge_ToPlace)==g.gauges.entry(0)+o::Gauge_Place,"a refused write");
        Hud c;c.sight.circle();c.f.bytes[c.f.image+lockhud::rva::GaugePlace+3]^=1;
        Hold strange;
        c.sight.aim({1100,549.f});
        check(strange.tick(c.f,true)==State::absent && !strange.usable() && c.f.writes==0,"another build: never touched");
    }
    if(!failures) std::printf("hud_sight_hide: ok\n");
    return failures?1:0;
}
