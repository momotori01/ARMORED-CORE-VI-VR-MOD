#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

namespace ac6 {
// The centre LCD of an AC that is down, and what it asks for (docs/reboot_panel.md):
//   the dark             nothing
//   the emergency supply SYSTEM DOWN, in co-op with WAITING FOR ALLY
//   an ally is near      REBOOT STANDBY nn% with a bar; ALLY OUT OF RANGE while it runs back
//   100 %                REBOOT READY, SET ALL SWITCHES as long as one is down, then PRESS IGNITION
//   the starter          REBOOTING until the AC answers; then the dark, the start and its READY (boot_picture.hpp)
// The pilot has taken the power off himself (REBOOT, PowerCut): the bar fills without anybody near, and nothing is said of allies.
// Only a restart that the co-op took on (queued) ends with READY; a retry or a new AC starts without it.
struct RebootPanel {
    enum Shown : int { None, Down, Waiting, Filling, Draining, Ready, Rebooting, Restarted, ReadySwitches, Charging };
    struct Asked {
        bool lit{};        // there is power for the display
        bool active{};     // co-op follows the shutdown
        bool ready{},queued{};
        float progress{};  // 0..1
        bool switches{};   // all eight are up
        bool own{};        // not shot down: the pilot's own REBOOT
    };
    // Once per pair. dt in seconds.
    int step(const Asked& a,float dt) noexcept {
        const float now=std::isfinite(a.progress)?std::clamp(a.progress,0.f,1.f):0.f;
        // Near or not is told by the meter alone: it stands still only at its ends.
        if(now>last) near_=true;
        else if(now<last) near_=false;
        still=now==last?still+std::max(0.f,dt):0.f;
        last=now;
        if(!a.lit) return None;
        if(!a.active) return Down;
        if(a.ready) return a.queued?Rebooting:a.switches?Ready:ReadySwitches;
        if(a.own) return Charging;
        if(now<=0) return Waiting;
        return near_ && still<.5f?Filling:Draining;
    }
    // The same words for a view without the cabin. % goes behind the first line while it fills or drains.
    static constexpr const char* line(int shown) noexcept {
        return shown==Down || shown==Waiting?"SYSTEM DOWN":shown==Filling || shown==Draining || shown==Charging?"REBOOT STANDBY":
               shown==Ready || shown==ReadySwitches?"REBOOT READY":shown==Rebooting?"REBOOTING":shown==Restarted?"READY":"";
    }
    static constexpr const char* below(int shown) noexcept {
        return shown==Waiting?"WAITING FOR ALLY":shown==Filling?"ALLY IN RANGE":shown==Draining?"ALLY OUT OF RANGE":
               shown==Ready?"PRESS IGNITION":shown==ReadySwitches?"SET ALL SWITCHES":"";
    }
private:
    float last{},still{};
    bool near_{};
};
// The same for the view without the cabin (view_mode.hpp): one line for the screen, only in co-op. READY stays a moment.
class RebootNotice {
    RebootPanel panel;
    bool taken{};
    float left{};
public:
    static constexpr float stays=2.5f;  // s
    struct Text {
        std::wstring line;           // empty: nothing to show
        int shown{};                 // RebootPanel::Shown, for below() and the colour
        float fill{};                // the bar
    };
    // Once a frame. `lit` and `switches` do not matter here: there is no cabin.
    Text step(RebootPanel::Asked a,float dt){
        a.lit=a.switches=true;
        int shown=RebootPanel::None;
        if(a.active){
            shown=panel.step(a,dt);
            taken=a.queued;
            left=0;
        } else {
            if(taken) left=stays;
            taken=false;
            panel={};                // the next time down starts from nothing
            if(left>0) shown=RebootPanel::Restarted;
            left-=std::max(0.f,dt);
        }
        Text t;
        t.shown=shown;
        const float p=std::isfinite(a.progress)?std::clamp(a.progress,0.f,1.f):0.f;
        t.fill=shown>=RebootPanel::Ready?1.f:shown>=RebootPanel::Waiting?p:0.f;
        for(const char* c=RebootPanel::line(shown);*c;++c) t.line+=wchar_t(*c);
        if(shown==RebootPanel::Filling || shown==RebootPanel::Draining) t.line+=L' '+std::to_wstring(unsigned(p*100))+L'%';
        return t;
    }
};
// Behind startupPanelShader and purgeLabelShader: their letters, 112 x 100 with 20 between them. Only the digits 1-9 and %
// are new; zero is the O.
inline constexpr char panelRebootShader[]=R"hlsl(
static const int4 rebootPaths[62]={
    // 1
    int4(56,8,56,92),int4(56,8,30,30),
    // 2
    int4(-34,34,-26,-26),int4(34,8,78,8),int4(-78,34,26,-26),int4(-78,34,26,26),
    int4(78,60,8,92),int4(8,92,104,92),
    // 3
    int4(8,8,79,8),int4(-79,29,21,-21),int4(-79,29,21,21),int4(36,50,83,50),
    int4(-83,71,21,-21),int4(-83,71,21,21),int4(83,92,8,92),
    // 4
    int4(80,92,80,8),int4(80,8,8,66),int4(8,66,104,66),
    // 5
    int4(100,8,14,8),int4(14,8,10,46),int4(10,46,81,46),int4(-81,69,23,-23),
    int4(-81,69,23,23),int4(81,92,8,92),
    // 6
    int4(96,8,34,8),int4(-34,34,-26,-26),int4(8,34,8,66),int4(-34,66,-26,26),
    int4(34,92,78,92),int4(-78,66,26,26),int4(-78,66,26,-26),int4(78,40,8,40),
    // 7
    int4(8,8,104,8),int4(104,8,44,92),
    // 8
    int4(-35,29,-21,-21),int4(35,8,77,8),int4(-77,29,21,-21),int4(-77,29,21,21),
    int4(-35,29,-21,21),int4(-29,71,-21,-21),int4(29,50,83,50),int4(-83,71,21,-21),
    int4(-83,71,21,21),int4(83,92,29,92),int4(-29,71,-21,21),
    // 9
    int4(-34,34,-26,-26),int4(34,8,78,8),int4(-78,34,26,-26),int4(104,34,104,66),
    int4(-78,66,26,26),int4(78,92,16,92),int4(-34,34,-26,26),int4(34,60,104,60),
    // %
    int4(-28,26,-16,-16),int4(-28,26,16,-16),int4(-28,26,16,16),int4(-28,26,-16,16),
    int4(-84,74,-16,-16),int4(-84,74,16,-16),int4(-84,74,16,16),int4(-84,74,-16,16),
    int4(98,8,14,92)
};
static const uint rebootOffsets[11]={0,2,8,15,18,24,32,34,45,53,62};

// S T A N D B Y R E O L I C F P G H M U W K, 99 a space.
static const uint rebootText[123]={
    0,6,0,1,8,17,99,4,9,19,3, // 0 SYSTEM DOWN
    19,2,11,1,11,3,15,99,13,9,7,99,2,10,10,6, // 11 WAITING FOR ALLY
    7,8,5,9,9,1,99,0,1,2,3,4,5,6,99, // 27 REBOOT STANDBY
    2,10,10,6,99,11,3,99,7,2,3,15,8, // 42 ALLY IN RANGE
    2,10,10,6,99,9,18,1,99,9,13,99,7,2,3,15,8, // 55 ALLY OUT OF RANGE
    7,8,5,9,9,1,99,7,8,2,4,6, // 72 REBOOT READY
    14,7,8,0,0,99,11,15,3,11,1,11,9,3, // 84 PRESS IGNITION
    7,8,5,9,9,1,11,3,15, // 98 REBOOTING
    0,8,1,99,2,10,10,99,0,19,11,1,12,16,8,0  // 107 SET ALL SWITCHES
};
float rebootGlyph(float2 p,uint id){
    if(id>=99u) return 200;
    if(id<21u) return purgeGlyphDistance(p,id);
    float dist=200;
    uint k=min(id-41u,9u);          // 41..49 the digits, 50 percent
    [loop] for(uint j=rebootOffsets[k];j<rebootOffsets[k+1u];++j)
        dist=min(dist,panelDistance(p,(float4)rebootPaths[j]));
    return dist;
}
// One centred line. at: from its middle, in LCD widths and heights. percent: 0..100 behind the text, or -1.
float rebootLine(float2 at,uint first,uint count,int percent,float size,float weight,float2 aa){
    float2 unit=float2(.000312,.000832)*size;
    uint digits=percent<0?0u:percent>=100?3u:percent>=10?2u:1u;
    uint all_=count+(percent<0?0u:digits+1u);
    float2 p=at/unit+float2(.5*(132.*all_-20.),50);
    if(any(p<-14) || p.y>114 || p.x>132.*all_) return 0;
    uint slot=min((uint)(max(p.x+10,0.)/132.),all_-1u),id;
    if(slot<count) id=rebootText[first+slot];
    else if(slot==all_-1u) id=50u;
    else {
        uint place=all_-2u-slot,value=(uint)percent;
        value=(place==0u?value:place==1u?value/10u:value/100u)%10u;
        id=value==0u?9u:40u+value;
    }
    p.x-=132.*slot+(id==11u?48.:0.);
    float footprint=max(1.,max(aa.x/unit.x,aa.y/unit.y));
    return saturate(.5+(weight-rebootGlyph(p,id))/footprint);
}
// state: x RebootPanel::Shown, y progress 0..1, z percent. seconds: of the emergency supply. Linear RGB.
// Dim and slow: small bright changes only, never the whole display.
float3 rebootPanel(float2 uv,float4 state,float seconds){
    uint shown=(uint)(state.x+.5);
    // It comes on behind the lamp of the emergency supply, from left to right.
    float on=smoothstep(1.35,1.60,seconds);
    bool wait=shown==8u;                        // ready, but for the switches
    if(wait) shown=5u;
    bool own=shown==9u;                         // the same bar, with nobody to speak of
    if(own) shown=3u;
    if(shown==0u || shown>6u || on<=0) return 0;
    float2 aa=max(fwidth(uv),float2(.0005,.0013));
    bool ready=shown==5u || shown==6u,filling=shown==3u || shown==4u;
    const float3 amber=float3(.62,.30,.055),orange=float3(.62,.205,.050),green=float3(.10,.62,.22);
    float3 tint=ready?green:filling?amber:orange;
    float middle=shown==1u?.47:.375;
    float ink=rebootLine(uv-float2(.5,middle),shown<3u?0u:filling?27u:shown==6u?98u:72u,
                         shown<3u?11u:filling?15u:shown==6u?9u:12u,filling?(int)clamp(state.z,0.,100.):-1,shown<3u?1.22:1.,6.2,aa);
    // The line below: what it waits for.
    float slow=.5+.5*sin(seconds*3.4);          // about once in two seconds
    float below=0;
    if(shown==2u) below=rebootLine(uv-float2(.5,.735),11u,16u,-1,.62,7.4,aa)*(.62+.30*slow);
    if(shown==3u && !own) below=rebootLine(uv-float2(.5,.735),42u,13u,-1,.62,7.4,aa)*.80;
    if(shown==4u) below=rebootLine(uv-float2(.5,.735),55u,17u,-1,.62,7.4,aa)*(.60+.35*slow);
    if(shown==5u) below=rebootLine(uv-float2(.5,.735),wait?107u:84u,wait?16u:14u,-1,.62,7.4,aa)*(.62+.35*slow);
    // The bar with a tick every 10 %. Empty while nobody is there.
    float bar=0;
    if(shown>1u){
        float2 b=uv-float2(.5,.565);
        float outline=startupBox(b,float2(.36,.030),aa)-startupBox(b,float2(.3555,.0245),aa);
        float edge=-.35+.70*saturate(state.y);
        float fill=startupBox(b,float2(.35,.0185),aa)*saturate(.5+(edge-b.x)/aa.x)*step(.0005,state.y);
        float tx=abs(frac((b.x+.35)/.07+.5)-.5)*.07;
        float tick=startupBox(float2(tx,b.y+.046),float2(.0012,.008),aa)*step(abs(b.x),.352);
        bar=(outline*.5+tick*.35)*(shown==2u?.55:1)+fill*(shown==3u?.66+.12*slow:.72);
    }
    // A weak supply: the rows of the display are not all equally bright, and that crawls.
    float rows=.90+.10*sin(uv.y*46-seconds*1.7)*sin(uv.y*17+seconds*.6);
    float wipe=saturate((on*1.25-uv.x)/.12);
    return (float3(.0036,.0021,.0013)+tint*(ink+below+bar)*rows*.86)*wipe;
}
)hlsl";
} // namespace ac6
