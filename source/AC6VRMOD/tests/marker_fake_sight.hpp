#pragma once
// The game's lock-on sight (hud_sight_hide.hpp) in the test double's memory: the
// display side with its two fading clips, the reticle's data and the gauges.
#include "marker_fake_lists.hpp"
#include "hud_sight_hide.hpp"
#include "hud_sight_hold.hpp"
#include <algorithm>

namespace markertest {
struct Sight {
    Fake& f;
    static constexpr uintptr_t display=0x7FF400A00000,view=0x7FF400B00000,owner=0x7FF400C00000,told=0x7FF400D00000;
    Tree gauges{f,hudlist::Kind::gauge,0x7FF410000000};
    uintptr_t reticle=Fake::hudData+lockhud::off::Data_Reticle;
    explicit Sight(Fake& fake):f(fake){
        namespace o=lockhud::off;
        code(f);
        f.poke<uint64_t>(f.feMan+o::Fe_Display,display);
        f.poke<uint64_t>(display,f.image+lockhud::rva::DisplayVtable);
        f.poke<uint64_t>(display+o::Display_View,view);
        f.poke<uint64_t>(display+o::Display_Owner,owner);
        f.poke<uint64_t>(owner+o::Owner_Data,f.hudData);
        clip(o::View_Ring,4);clip(o::View_Arcs,11);
        for(size_t i=0;i<0x90;++i) f.bytes[reticle+i]=0xCD;
        f.poke<uint64_t>(reticle,reticle+0x58);f.poke<uint64_t>(reticle+0x40,reticle+0x87);
        f.poke<uint64_t>(reticle+o::Reticle_ToLock,reticle+o::Reticle_Lock);
        f.poke<uint32_t>(reticle+o::Reticle_Lock,1);
        gauges.set({{f.object,{1,2,30}},{f.object+0x1000,{5,2,40}}});
        for(size_t i=0;i<2;++i) gauge(gauges.entry(i));
    }
    // The FCS circle and the small sight in it: the place in the data and the two parts that follow it (hud_sight_hold.hpp).
    void circle(lockhud::Spot at={960.f,517.24f}){
        namespace o=lockhud::off;
        for(const auto& s:lockhud::kHoldSignatures) for(uint8_t i=0;i<s.size;++i) f.bytes[f.image+s.rva+i]=s.bytes[i];
        f.poke<uint64_t>(view+o::View_Control,f.image+lockhud::rva::ClipVtable);
        f.zero(view+o::View_Reticle+0x6C,0x10);
        f.poke<uint8_t>(view+o::View_Follows,1);
        f.poke<uint64_t>(display+o::Circle_Control,f.image+lockhud::rva::CircleClip);
        f.zero(display+o::Circle_Follows+4,0x10);
        f.poke<uint8_t>(display+o::Circle_Follows,1);
        f.poke<uint64_t>(display+o::Display_Told,told);
        aim(at,1);
    }
    lockhud::Spot smallSight() const { return get<lockhud::Spot>(view+lockhud::off::View_Place); }
    // One frame of the game: the data takes the place, then each part does if it follows (0x140FCF530, 0x140FDB1F0).
    // Returns where the white circle is. `enemy`: where the game has that go, when it is not (yet) where the small sight is to go.
    lockhud::Spot aim(lockhud::Spot at,uint8_t level=3){ return aim(at,level,at); }
    lockhud::Spot aim(lockhud::Spot at,uint8_t level,lockhud::Spot enemy){
        namespace o=lockhud::off;
        f.poke(reticle+o::Reticle_Place,at);f.poke<uint8_t>(reticle+o::Reticle_Level,level);
        f.poke(told+o::Told_Circle,enemy);
        if(level==3 && enemy.x==enemy.x) f.poke(gauges.entry(0)+o::Gauge_Place,enemy);   // the game's own place of the arcs: the lock point
        if(get<uint8_t>(view+o::View_Follows) && at.x==at.x){ f.poke(view+o::View_Place,at);f.poke<uint8_t>(view+o::View_Placed,1); }
        if(get<uint8_t>(display+o::Circle_Follows) && enemy.x==enemy.x){ f.poke(display+o::Circle_Place,enemy);f.poke<uint8_t>(display+o::Circle_Placed,1); }
        return get<lockhud::Spot>(display+o::Circle_Place);
    }
    void clip(uint32_t at,uint32_t total){
        f.poke<uint64_t>(view+at,f.image+lockhud::rva::ClipVtable);
        f.poke<uint32_t>(view+at+lockhud::off::Clip_Frame,total);f.poke<uint32_t>(view+at+lockhud::off::Clip_Total,total);
        f.poke<float>(view+at+lockhud::off::Clip_Now,float(total));
    }
    void gauge(uintptr_t g){
        f.zero(g+0x100,0x290);
        f.poke<uint64_t>(g,f.image+lockhud::rva::GaugeVtable);
        f.poke<uint64_t>(g+lockhud::off::Gauge_ToShown,g+lockhud::off::Gauge_Shown);f.poke<uint64_t>(g+lockhud::off::Gauge_ToShown+8,g+lockhud::off::Gauge_Shown+1);
        f.poke<uint64_t>(g+lockhud::off::Gauge_ToPlace,g+lockhud::off::Gauge_Place);
        f.poke<uint8_t>(g+lockhud::off::Gauge_Shown,1);f.poke<uint8_t>(g+lockhud::off::Gauge_Spare,0xCD);
    }
    template<class T> T get(uintptr_t at) const { T v{}; (void)f.read(at,&v,sizeof v); return v; }
    // 0x140C70A20: a step of 30*dt towards 1 (shown) or the last frame, then the frame is the whole part.
    uint32_t frame(uint32_t at,bool shown,float dt=1/60.f){
        const float total=float(get<uint32_t>(view+at+lockhud::off::Clip_Total)),target=shown?1.f:total;
        volatile float now=get<float>(view+at+lockhud::off::Clip_Now);
        if(now>target) now=std::max(target,float(now-30.f*dt));
        else if(now<target) now=std::min(target,float(now+30.f*dt));
        const uint32_t seen=uint32_t(float(now));   // not limited to the clip: 33554432 while hidden (measured 12-22 17:05)
        f.poke<float>(view+at+lockhud::off::Clip_Now,float(now));f.poke<uint32_t>(view+at+lockhud::off::Clip_Frame,seen);
        return seen;
    }
    lockhud::Spot gaugeAt(size_t i) const { return get<lockhud::Spot>(uintptr_t(get<uint64_t>(gauges.entry(i)+lockhud::off::Gauge_ToPlace))); }
    bool gaugeSeen(size_t i) const { return get<uint8_t>(uintptr_t(get<uint64_t>(gauges.entry(i)+lockhud::off::Gauge_ToShown)))!=0; }
    uint32_t crossLook() const { return get<uint32_t>(uintptr_t(get<uint64_t>(reticle+lockhud::off::Reticle_ToLock))); }
};
}
