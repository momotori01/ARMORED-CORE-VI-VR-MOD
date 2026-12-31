#include "cockpit.hpp"
#include "draw_order.hpp"
#include "view_mode.hpp"
#include "cabin_spark_sound.hpp"
#include "click_sound.hpp"
#include "master_volume.hpp"
#include "ally_sound.hpp"
#include "hide_sound.hpp"
#include "part_fade.hpp"
#include "arm_trace_panel.hpp"
#include "monitor.hpp"
#include "shader_cache.hpp"
#include "startup_panel.hpp"
#include "start_labels.hpp"
#include "pitch_label.hpp"
#include "sense_switches.hpp"
#include "deck_label.hpp"
#include "display_glass.hpp"
#include "deck_mesh.hpp"
#include "lever_lock.hpp"
#include "panel_reboot.hpp"
#include "purge_label.hpp"
#include "purge_mount.hpp"
#include "hud_stage.hpp"
#include "seat_mount.hpp"
#include "cabin_sharp.hpp"
#include "worn_print.hpp"
#include "scan_mesh.hpp"
#include "frame_cost.hpp"
#include "log.h"
#include <d3dcompiler.h>
#include <filesystem>
#include <cstring>

namespace ac6 {
namespace {
constexpr UINT stride=36;
static_assert(Pilot::jointCount==44);
// The palette ends with two render-only cuff transforms.
constexpr UINT suitBytes=((Pilot::jointCount+2)*12+4)*sizeof(float);
// Cabin state (REBOOT panel, emergency feed, ejection ring, seat, start-up
// switches) follows the palette in the same constant buffer:
// cbuffer Suit { jointRows[138]; sleeveRoll; cabin[29]; }.
constexpr UINT cabinBytes=29*4*sizeof(float);
constexpr UINT paletteSize=(suitBytes+cabinBytes+255u)&~255u;
constexpr UINT thinPalette=3*paletteSize;   // behind the three of the slots three more, for the pass of what is thin (seat_veil.hpp)
// Emergency copy and REBOOT panel: t5 of the SRVs per slot. t6..t8: the near shade of the cabin (cockpit_near.hpp),
// t9..t13: the light of the game's picture and the worn surface (scene_light.hpp).
// t14: what the emergency lamp sees (night_lamp.hpp).
constexpr UINT tableSize=nightlamp::firstView+1;
static_assert(nightlamp::firstView==scenelight::firstView+scenelight::views);
static void mapCuffs(std::vector<float>& src){
    // Original PLT02 hand islands. Keep the overlapping sleeves and all
    // other exports on their original joint indices. Never edit the asset.
    constexpr unsigned begin=8286,end=37836;
    if(src.size()!=55860*9) return;
    unsigned count[2]{};
    for(unsigned i=begin;i<end;++i){
        const float* v=&src[9*i];
        if(!(v[8]>=17 && v[8]<18 && v[6]>=0 && v[6]<=16777215 && std::abs(v[0])>.48f)) return;
        for(unsigned b=0;b<24;b+=6){
            unsigned j=(unsigned(v[6])>>b)&63u;
            if(j==3 || j==8) ++count[j==8];
        }
    }
    if(count[0]!=2131 || count[1]!=2131) return;
    for(unsigned i=begin;i<end;++i){
        float& code=src[9*i+6];
        unsigned p=unsigned(code);
        for(unsigned b=0;b<24;b+=6){
            unsigned j=(p>>b)&63u;
            if(j==3 || j==8) p=(p&~(63u<<b))|((j==3?44u:45u)<<b);
        }
        code=float(p);
    }
}
static void suitPalette(const Pilot& pilot,float* dest){
    pilot.fullPalette(dest);
    dest+=Pilot::jointCount*12;
    for(int i=0;i<2;++i){
        const auto cuff=pilot.turnedCuff(i);
        for(Vec row:{Vec{1,0,0},Vec{0,1,0},Vec{0,0,1}}){
            *dest++=dot(row,cuff.x); *dest++=dot(row,cuff.y);
            *dest++=dot(row,cuff.z); *dest++=dot(row,cuff.p);
        }
    }
    *dest++=pilot.sleeve[0]; *dest++=pilot.sleeve[1];
    *dest++=0; *dest=0;
}
// The pilot is stored with the arms held out. What counts for the order is the body in the seat, its hands on the sticks.
static void suitOrder(Pilot seated,std::vector<float>& corners){
    GlovePose hold[2]{};
    for(int i=0;i<2;++i){hold[i].visible=true;hold[i].onHandle(i,{});}
    Pair at{};
    at.home=SeatTravel::rest;
    for(auto& e:at.eye) e.cabin.position=at.home;
    seated.update(at,hold);
    float rows[suitBytes/sizeof(float)];
    suitPalette(seated,rows);
    draworder::nearFirst(corners.data(),corners.size()/9,9,[&](const float* v){
        // As the vertex shader does it.
        const unsigned bones=unsigned(v[6]),weights=unsigned(v[7]);
        float w[4]{float(weights&255u)/255,float(weights>>8&255u)/255,float(weights>>16&255u)/255};
        w[3]=1-w[0]-w[1]-w[2];
        float p[3]{};
        for(int i=0;i<4;++i) for(int k=0;k<3;++k){
            const float* r=rows+12*std::min(45u,bones>>(6*i)&63u)+4*k;
            p[k]+=w[i]*(r[0]*v[0]+r[1]*v[1]+r[2]*v[2]+r[3]);
        }
        return Vec{p[0],p[1],p[2]};
    });
}
constexpr char shader[]=
#ifdef AC6VR_PANEL_LAYERS_TEST
"#define AC6VR_PANEL_LAYERS_TEST 1\n"
#endif
R"(
cbuffer View:register(b0) {
    float4 rightAxis,upAxis,forwardAxis,origin,frustum,slopes;
    float4 handX,handY,handZ,handOrigin;
    float4 leftControl,rightControl;
    float4 power,travel,lamps;
};
cbuffer Suit:register(b1){
    float4 jointRows[138];
    float4 sleeveRoll;
    // [0] REBOOT mode, progress, percent, -   [1] feed intensity, seconds,
    // eject travel, eject hover/held           [2] world copy available,
    // seat shift up and forward, seat lever hover/held
    // [3][4] travel of the eight start-up switches   [5][6] their lamps
    // [7] the light of a spark: seat position, power
    // [8] disturbed picture: strength, seconds, number; the seams of the core
    // [9] the light of the game's picture: how much, the light of the centre display
    // [10] the seat against the AC: the sine of its tilt; the right stick about its column in radians; the sine for the cover of the neck; one free
    //      .z the tilt for the cover of the neck: 0 while the head goes with the seat
    // [11] the lid of the legs in seat space, radius of its patch, 0 none
    // [12] the middle of the wearer's head, one for both eyes: its shadow on the body before the start
    // [13] the seat turned in any way against the AC (monitorTurned): xyz, how far it holds
    // [14] the left panel (panel_buttons.hpp): the lamp of MUTE, how far that is down, SYSTEM and REBOOT, the lever of the volume
    // [15] .z how far the pedals stand ahead of their stock place (Pilot::seated), the others free
    // [15].xy the lever PITCH LOCK (pitch_lever.hpp): how far it leans up, in radians; its lamp
    float4 cabin[19]; // 16: the side decks, left and right, metres to the right; their lever, and its lamp (deck_slide.hpp)
    // The hand that may have a stick on it, left and right: the axes of its glove, and where it is. gone[0].w: 0 the stick is on its mount,
    // 1 on the glove, on its way in between (LeverDetach::Side::drawn). Where it is not seen: nothing of it is drawn (below 0).
    // gone[1].w: the clasps of its mount, 0 shut, 1 open. gone[2].w: the lamps of that lock (lever_lock.hpp). gone[3].w is free.
    float4 gone[8];
    // The back of the seat close to the eyes under PITCH LOCK (seat_veil.hpp). w: how much of it goes, below 0 in the pass that draws the rest of it.
    // x: 1 while the squad is awaited, and the centre display stays at STANDBY (Cockpit::awaited).
    float4 veil;  // y: depressed rockers. z: free palm arch depth, one byte per hand.
    // [17][18] the ends of the holders of the shoulder weapons in seat space, left and right, radius of their patch, 0 none
    float4 sense; // the levers SENS before the left and the right stick (SenseSwitches::packed). z and w are free.
    // sense.z: how much of the outside shows through the centre display; .w: how far its button is in, metres (display_switch.hpp).
};
Texture2D paint:register(t0);
Texture2D light:register(t1);
Texture2D screen:register(t2);
Texture2D instruments:register(t3);
Texture2DArray suitAtlas:register(t4);
Texture2D world:register(t5);
SamplerState surface:register(s0);
// Red rectangles from UI.jpg, minus the 107 px legend and coloured borders.
// The top edge of the physical LCD is narrower than its lower edge.
// UI.jpg is a 1916-wide reference. Native 1080p samples keep the same
// pixel coordinates for the four gauge rows. Leave unverified layouts alone.
#ifdef AC6VR_PANEL_LAYERS_TEST
bool nativeGaugeGrid(){return true;}
// Same UV as the existing LCD sections, with transparent padding around
// each command layer. Coverage outside the ink includes its own attenuation.
float4 jointSample(float2 uv,float4 dest,float4 source,float2 origin,float row){
    float2 at=(uv-dest.xy)/(dest.zw-dest.xy);
    float2 p=lerp(source.xy+.5,source.zw-.5,at);
    float2 texel=clamp(p-origin,float2(.5,.5),float2(639.5,63.5));
    return instruments.SampleLevel(surface,(texel+float2(0,row))/float2(640,256),0);
}
float3 overJoint(float4 src,float3 bg,float3 tint){
    return pow(saturate((src.rgb-.015)*1.54),1.72)*tint+(1-src.a)*bg;
}
float3 measuredJoint(float2 uv,float3 prior){
    const float4 title=float4(.245,.035,.755,.222),nativeTitle=float4(115,846,489,885);
    const float2 pairOrigin=float2(-18,845);
    float4 en=jointSample(uv,float4(.145,.496,.956,.592),float4(654,910,1268,938),float2(641,889),0);
    float4 label=jointSample(uv,title,nativeTitle,pairOrigin,64);
    float4 bar=jointSample(uv,float4(.118,.240,.882,.317),float4(121,888,482,904),pairOrigin,128);
    float4 digits=jointSample(uv,title,nativeTitle,pairOrigin,192);
    float3 c=overJoint(en,prior,1);
    c=overJoint(label,c,1);
    c=overJoint(bar,c,float3(.54,.95,1));
    return overJoint(digits,c,1);
}
#else
// The HUD's own 1920x1080 in a picture of any shape (hud_stage.hpp).
float4 gaugeStage(){
    uint w,h;
    instruments.GetDimensions(w,h);
    return hudStage(w,h);
}
bool nativeGaugeGrid(){
    uint w,h;
    instruments.GetDimensions(w,h);
    float4 stage=hudStage(w,h);
    return all(abs(float2(w,h)*stage.zw-float2(1920,1080))<.5);
}
float3 section(float2 uv,float4 dest,float4 bounds){
    float2 at=(uv-dest.xy)/(dest.zw-dest.xy);
    if(any(at<0) || any(at>1)) return 0;
    // Preserve both native weapon rows and the complete mask footprint.
    // The clear gap at offsets 41..67 takes 6% of the LCD slot instead
    // of 24%. Keep the mapping continuous even if an effect crosses it.
    if(bounds.y==907 && nativeGaugeGrid()){
        float d=at.y-.5;
        at.y=.5+sign(d)*(min(abs(d)/.03,1.)*13.+max(abs(d)-.03,0.)*(41./.47))/108.;
    }
    // The isolated 1080p repair and scan columns share a large vertical gap.
    // Keep the full source. Scale the two ink bands like the original LCD.
    if(bounds.y==917 && nativeGaugeGrid()){
        float y=at.y;
        if(at.x<.39){
            at.y=(y<.045 ? y*(10./.045) : y<.955 ?
                  10.+(y-.045)*(67./.91) : 77.+(y-.955)*(8./.045))/85.;
        }else{
            at.y=(y<.550 ? y*(34./.550) : y<.605 ? 34.+(y-.550)*(19./.055) :
                  y<.974 ? 53.+(y-.605)*(24./.369) : 77.+(y-.974)*(8./.026))/85.;
        }
    }
    // UI.jpg single-line objective, source offsets 13..48. Retain outer
    // margins at reduced scale; never discard a line or generate text.
    if(bounds.y==150){
        uint w,h;
        instruments.GetDimensions(w,h);
        if((h==1080u && (w==1916u || w==1920u)) || nativeGaugeGrid()){
            float d=at.y-.5;
            at.y=.5+sign(d)*(min(abs(d)/.415,1.)*17.5+max(abs(d)-.415,0.)*(13./.085))/61.;
        }
    }
    bool gauge=bounds.y==846 || bounds.y==888 || bounds.y==890 || bounds.y==910;
    float grid=gauge && nativeGaugeGrid()?1920.:1916.;
    float2 src=lerp(bounds.xy+.5,bounds.zw-.5,at)/float2(grid,1080);
    float4 stage=gaugeStage();
    // The game's writing is finer here than the points of the eye's picture: one look per point leaves strokes out, and others with
    // every small move of the head. Four looks, spread over what the point covers beyond the one texel that a look takes in itself:
    // where the writing is as large as the points or larger they fall together, and it is as crisp as it was.
    uint w,h;
    instruments.GetDimensions(w,h);
    const float2 at_=stage.xy+src*stage.zw,size=float2(w,h);
    float2 x=ddx(at_),y=ddy(at_);
    const float2 wide=max(float2(length(x*size),length(y*size)),1e-4);
    x*=min(max(wide.x-1,0),3)/wide.x;y*=min(max(wide.y-1,0),3)/wide.y;
    const float2 low_=stage.xy+(bounds.xy+.5)/float2(grid,1080)*stage.zw,high_=stage.xy+(bounds.zw-.5)/float2(grid,1080)*stage.zw;
    float3 sum=0;
    [unroll] for(int i=0;i<4;++i){
        const float2 to=i==0?float2(.125,.375):i==1?float2(-.375,.125):i==2?float2(.375,-.125):float2(-.125,-.375);
        float3 c=instruments.SampleLevel(surface,clamp(at_+x*to.x+y*to.y,low_,high_),0).rgb;
        // The load on the ACS is yellow, and red while the AC staggers. The game's own frame and its empty track are grey, and
        // they stay out: the panel has an outline of its own. hud_first_draw.hpp wipes them only while they are the first draw
        // of the interface, and in a fight a mark on an enemy comes before them (mission 2100, 2026-12-24). Told apart here,
        // before the contrast below, which bleaches the yellow: grey has a saturation of up to .12, the colours .46 and more.
        if(bounds.y==890){
            float top=max(c.r,max(c.g,c.b)),low=min(c.r,min(c.g,c.b));
            c*=smoothstep(.15,.30,(top-low)/max(top,.01));
        }
        // High contrast on the isolated HUD. Keep red EN warnings intact.
        sum+=pow(saturate((c-.015)*1.54),1.72);
    }
    return sum*.25;
}
#endif
float3 gauges(float2 uv){
    float2 aa=max(fwidth(uv),float2(.0005,.0013));
    float3 ice=float3(.54,.95,1), amber=float3(1,.52,.10);
#ifdef AC6VR_PANEL_LAYERS_TEST
    float3 data=0; // t3 is only the command atlas, never the flat HUD.
#else
    float3 data=section(uv,float4(.245,.035,.755,.222),float4(115,846,489,885));
    data+=section(uv,float4(.118,.240,.882,.317),float4(121,888,482,904))*ice;
    data+=section(uv,float4(.145,.360,.956,.452),float4(742,890,1179,908));
    data+=section(uv,float4(.145,.496,.956,.592),float4(654,910,1268,938));
    data+=section(uv,float4(.022,.625,.296,.823),float4(115,917,486,1003));
    data+=section(uv,float4(.477,.625,.978,.979),float4(1498,907,1806,1016));
    data+=section(uv,float4(.306,.676,.457,.772),float4(1292,904,1463,932))*ice;
    // The layout fixture has a known objective line. In live HUD frames
    // this area can also carry a world marker. Never duplicate that ink.
    if(rightAxis.w>1.5)
        data+=section(uv,float4(.042,.837,.437,.981),float4(42,150,390,212));
    // What a button at the right has changed stands here for three seconds (option_words.hpp).
    // Only the readings of the weapons give way to it, at the right of the upright line.
    if(uv.y>.616 && uv.x>.473) data*=1-cabin[12].w;
#endif
    // Only the two identifiers and scale ticks are generated. Never infer
    // fill from brightness or repaint the game's empty portions as full.
    data+=amber*statusLabel(uv,false);
    data+=ice*statusLabel(uv,true);
    float2 edge=float2(abs(uv.x-.5),uv.y);
    // Chamfered shoulders around the AP readout, subdued outlines for the
    // two empty tracks and a shared zero line below each instrument.
    float fin=edge.x-(uv.y-.04)*.28;
    float slat=1-smoothstep(.004,.005+aa.x,abs(frac((fin-.274)/.017+.5)-.5)*.017);
    if(fin>.265 && fin<.314 && uv.y>.120 && uv.y<.206)
        data+=ice*slat*(.41-(fin-.265)*6.);
    float2 tracks=float2(uv.x-.5505,abs(uv.y-.475)-.069);
    float2 outer=float2(.407,.046),inner=float2(.403,.039);
    if(nativeGaugeGrid() && uv.y<.475){
        // The 1080p composite includes a 421 x 11 frame absent from the
        // isolated texture. Fit only the existing outline, never infer ACS.
        float2 texel=float2(.811/436.,.092/17.);
        tracks.y=uv.y-(.406+.5*texel.y);
        outer=float2(210.5,5.5)*texel;
        inner=float2(209.5,4.5)*texel;
    }
    float outline=startupBox(tracks,outer,aa)-startupBox(tracks,inner,aa);
    data+=(uv.y<.475?amber:ice)*outline*.16;
    float rails=(startupBox(uv-float2(.467,.800),float2(.002,.172),aa)
               +startupBox(uv-float2(.240,.830),float2(.210,.002),aa)
               +startupBox(uv-float2(.301,.724),float2(.0015,.094),aa));
    float corners=startupBox(edge-float2(.388,.278),float2(.003,.039),aa)
                 +startupBox(uv-float2(.467,.637),float2(.003,.010),aa);
    data+=ice*(rails*.15+corners*.72);
    float px=uv.x-.5505;
    float acsStep=nativeGaugeGrid()?.0811*(419./436.):.0811;
    float x=abs(frac(px/acsStep+.5)-.5)*acsStep;
    if(abs(px)<.41){
        data+=amber*.32*startupBox(float2(x,uv.y-.461),float2(.0018,.011),aa);
        // Real EN spans [665,1257), excluding marker ticks and margins.
        // Keep the native pixels, including warning colours, untouched.
        float enStep=nativeGaugeGrid()?.0811*(592./613.):.0811;
        float enX=abs(frac(px/enStep+.5)-.5)*enStep;
        data+=ice*.32*startupBox(float2(enX,uv.y-.602),float2(.0018,.011),aa);
    }
    return data;
}
struct Varying {
    float4 clip:SV_Position; float3 normal:NORMAL; float2 uv:TEXCOORD0;
    float3 pos:TEXCOORD1; nointerpolation uint part:TEXCOORD2;
    nointerpolation float slide:TEXCOORD3; // how far it stands to the right of pos, its place in the stock cabin
    nointerpolation float back:TEXCOORD4;  // 1: of the back of the seat (seat_veil.hpp)
};
// Whatever leans with a stick on its mount: the stick, its ring and rubber, and the socket of the lock (BACKLOG 160). In the metres of the stock
// cabin, before the way of the deck.
void withLever(inout float3 p,inout float3 n,bool left){
    const float3 pivot=float3(left?-.369:.369,.499,.155);
    const float2 slope=left?slopes.xy:slopes.zw;
    const float3 up=normalize(float3(slope.x,1,slope.y)),right=normalize(cross(up,float3(0,0,1)));
    const float3x3 basis=float3x3(right,up,cross(right,up));
    p=pivot+mul(p-pivot,basis);
    n=mul(n,basis);
}
float2 bend(float2 p,float a){
    float s,c;
    sincos(a,s,c);
    return float2(c*p.x-s*p.y,s*p.x+c*p.y);
}
Varying vs(float3 p:POSITION,float3 n:NORMAL,float3 st:TEXCOORD0){
    Varying v;
    v.slide=0;
    v.back=st.z==2.5?1:0;
    if(st.z==2.5) st.z=2;
    if(st.z==25){
        float x=lerp(frustum.x,frustum.y,.5+.5*p.x);
        float y=lerp(frustum.w,frustum.z,.5+.5*p.y);
        v.clip=float4(p.xy,1,1); // the far end: behind all that is drawn before it
        v.pos=rightAxis.xyz*x+upAxis.xyz*y+forwardAxis.xyz;
        v.normal=float3(0,0,1);v.part=25;v.uv=float2(.5+.5*p.x,.5-.5*p.y);
        return v;
    }
    // The slab of a side deck and all that stands on it (deck_mesh.hpp marks it in u), and the sticks. Only where they are seen moves:
    // print, wear and what is known of the cabin go by the place in the stock one.
    if(st.x>7 && st.x<10 && (st.z<8 || st.z>18) && st.z<96){st.x-=8;v.slide=p.x<0?cabin[16].x:cabin[16].y;}
    else if(st.z==1 || st.z==3 || (st.z>=12 && st.z<16) || (st.z>=96 && st.z<106)) v.slide=p.x<0?cabin[16].x:cabin[16].y;
    // Local inserts collapse to a point on digitally masked sockets.
    if(st.z==44 || st.z==45){
        bool port=st.z==44;
        float scan=port?handX.y:handX.z;
        p=(port?handZ.xyz:handOrigin.xyz)+p*(scan>0?0:1);
    }
    // Existing controls only. The switches keep their original normals, UVs
    // and textures. Mechanical motion is shorter than the finger gesture.
    float3 down=float3(0,-.67070,.74173);
    if(st.z>=48 && st.z<56){
        // The start-up switches in Ignition order.
        uint k=(uint)st.z-48u;
        float t=cabin[3u+(k>>2)][k&3u];
        if(k==3u || k==4u) p+=down*t*.0026;
        else {
            // A tab stands up about its rod while it is off (Ignition::tabRod,
            // tabAngle), a whole toggle turns about the centre of its socket.
            float2 hinge=k<3u?float2(.524063,.371228):float2(.50996,.27847);
            float angle=k<3u?.70*(1-t):.23*t;
            p.yz=hinge+bend(p.yz-hinge,angle);
            n.yz=bend(n.yz,angle);
        }
    }
    if(st.z==24) p.z+=travel.w*.006;
    // The seat slides with SeatHome. Its ring (20) is drawn out of the seat
    // by EjectHandle::stroke: the feet stay in their sockets and lengthen.
    if(st.z==84) p.z+=cabin[15].z; // the pedals, on their rails
    if(st.z==2 || st.z==20){
        if(st.z==20) p.y+=cabin[1].z*.055*saturate((p.y-.2260)/.0200);
        p.yz+=cabin[2].yz;
    }
    // The existing BYPASS pin and ECM dial. Reuse the glove-only constants
    // for this draw. Glove orientation is uploaded after the cabin.
    if(st.z==46 || st.z==47){
        uint flags=((uint)upAxis.w>>21)&3;
        if(flags&(st.z==46?1u:2u)){
            float2 pivot=float2(.540334,.381415);
            p.yz=pivot+bend(p.yz-pivot,-.51);
            n.yz=bend(n.yz,-.51);
        }
    }
    if(st.z==34 || st.z==82){
        // COM, and on the same axis the lever of the volume of everything, which says itself how far it leans (master_lever.hpp).
        float2 hinge=float2(.57688,.42016);
        float angle=st.z==82?cabin[14].w:handX.w>.5?.31:-.30;
        p.yz=hinge+bend(p.yz-hinge,angle);
        n.yz=bend(n.yz,angle);
    }
    if(st.z==85){
        p.yz=deckHinge+bend(p.yz-deckHinge,cabin[16].z);
        n.yz=bend(n.yz,cabin[16].z);
    }
    if(st.z==90 && p.z<.480) p.z+=sense.w; // the face of the button DISPLAY; its foot stays in its ring
    if(st.z==83){
        p.yz=pitchHinge+bend(p.yz-pitchHinge,cabin[15].x);
        n.yz=bend(n.yz,cabin[15].x);
    }
    if(st.z==89){ // the levers SENS before the sticks
        const float up=1.75*senseUp(p.x,sense.xy);
        p.yz=senseHinge+bend(p.yz-senseHinge,up);
        n.yz=bend(n.yz,up);
    }
    // The ribbed wheel of ARM TRACE (trace_dial.hpp): its ribs go by, those at the two ends of what is seen of it stay, so no gap opens there.
    if(st.z==0 && cabin[15].w!=0 && abs(p.x-.41895)<.0082){
        const float2x2 panel=float2x2(.74172,.67070,.67070,-.74172);        // up it, out of it
        const float2 at=mul(panel,p.yz-float2(.530179,.392347));
        const float far_=length(at);
        if(far_>.0284 && far_<.0312 && at.y>.0100){
            const float a=cabin[15].w*(1-smoothstep(.9425,1.0123,abs(atan2(at.x,at.y))));
            const float2x2 on=float2x2(cos(a),sin(a),-sin(a),cos(a));
            p.yz+=mul(mul(on,at)-at,panel);
            n.yz=mul(mul(on,mul(panel,n.yz)),panel);
        }
    }
    if(st.z==35){
        float2 vertical=float2(.74172,.67070);
        float angle=-.29-5.05*handZ.w;
        float2 xy=float2(p.x+.390758,dot(p.yz-float2(.62029,.45025),vertical));
        float2 delta=bend(xy,angle)-xy;
        p.x+=delta.x;p.yz+=vertical*delta.y;
        xy=float2(n.x,dot(n.yz,vertical));
        delta=bend(xy,angle)-xy;
        n.x+=delta.x;n.yz+=vertical*delta.y;
    }
    if(st.z==0 && allyCap(st.xy)) p+=down*(.0045*allyPress(travel.z));
    if(st.z>=70 && st.z<79) p+=down*(.002*optionPress(cabin[10].w,(uint)st.z-70u));
    if(st.z>=79 && st.z<82) p+=down*panelButtonDown((uint)st.z-79u,cabin[14]);
    if(st.z>=86 && st.z<89) p.y-=.002*keyDown(upAxis.w,(uint)st.z-84u);
    if((st.z>=26 && st.z<=30) || st.z==39){
        uint sel=(uint)upAxis.w;
        uint slot=(uint)st.z-25u;           // of a purge rocker, 2..5
        float fraction=((sel&7u)==slot)?((sel>>3)&255u)/255.:0;
        if(st.z==26 || st.z==39) p+=down*.002*keyDown(upAxis.w,st.z==39?1u:0u);
        else {
            // The live finger can operate another key while all four
            // rockers independently remember their depressed positions.
            if(((uint)veil.y & (1u<<(slot-2u)))!=0u) fraction=1;
            // Tilt the raised end of the original rocker into its bezel.
            float pivot=st.z==30?.23964:st.z==29?.16888:st.z==28?.09655:.02341;
            float2 joint=float2(.5125,pivot);
            p.yz=joint+bend(p.yz-joint,-.46*fraction);
            n.yz=bend(n.yz,-.46*fraction);
        }
    }
    if((st.z>=16 && st.z<19) || st.z>=1048576){
        uint bones=(uint)st.x, weights=(uint)st.y;
        float4 w=float4(weights&255,(weights>>8)&255,(weights>>16)&255,0)/255.;
        w.w=1-w.x-w.y-w.z;
        float4 x=0,y=0,z=0;
        float2 palmWeight=0,sleeveWeight=0;
        float3 normalRoll=0;
        [unroll] for(uint i=0;i<4;++i){
            uint j=3*min(45u,(bones>>(6*i))&63u);
            x+=jointRows[j]*w[i]; y+=jointRows[j+1]*w[i]; z+=jointRows[j+2]*w[i];
            if(j==9) sleeveWeight.x+=w[i];
            if(j==24) sleeveWeight.y+=w[i];
            if(j==36) palmWeight.x+=w[i];
            if(j==84) palmWeight.y+=w[i];
        }
        float4 pt=float4(p,1);
        p=float3(dot(x,pt),dot(y,pt),dot(z,pt));
        // Roll the sleeve progressively around its own axis, in bind
        // space. Rotating the radius avoids the collapse of linear skinning
        // halfway through a half turn. No displacement at the elbow or wrist.
        [branch] if(sleeveWeight.x+sleeveWeight.y>0){
            bool rightArm=sleeveWeight.y>sleeveWeight.x;
            float side=rightArm?1:-1;
            float3 start=float3(side*.378035,.283092,-.084452);
            float3 span=float3(side*.586532,.065954,-.074236)-start;
            float3 k=normalize(span),rel=pt.xyz-start;
            float u=smoothstep(.09,.94,dot(rel,span)/dot(span,span));
            float sn,cs;
            sincos(u*(rightArm?sleeveRoll.y:sleeveRoll.x),sn,cs);
            float3 dp=(rel-k*dot(rel,k))*(cs-1)+cross(k,rel)*sn;
            float3 dn=(n-k*dot(n,k))*(cs-1)+cross(k,n)*sn;
            uint j=rightArm?24u:9u;
            float3x3 arm=float3x3(jointRows[j].xyz,jointRows[j+1].xyz,jointRows[j+2].xyz);
            float share=sleeveWeight.x+sleeveWeight.y;
            p+=share*mul(arm,dp);
            normalRoll=share*mul(arm,dn);
        }
        // Skin the transverse arch into the palm itself. Weight only the
        // palm bone; the phalanges already follow their displaced roots.
        if(veil.z>0 && (palmWeight.x+palmWeight.y)>0){
            bool left=palmWeight.x>palmWeight.y;
            uint h=left?36u:84u;
            float3 radial=float3(left?-.72194:.72194,.69196,0);
            float height=(abs(pt.x)-.586532)*.69196+(.065954-pt.y)*.72194;
            float cup=(((uint)veil.z>>(left?0u:8u))&255u)/255.;
            // The two eminences surround the hollow. Only the palmar
            // side recedes, leaving the back, finger bases and wrist intact.
            float along=(abs(pt.x)-.586532)*.72194+(pt.y-.065954)*.69196;
            float2 d=float2((pt.z+.069)/.036,(height-.048)/.042);
            float q=saturate(1-dot(d,d)),face=1-smoothstep(-.011,.010,along);
            float weight=cup*saturate(palmWeight.x+palmWeight.y);
            float bowl=.0045*weight*q*q*face;
            float rim=.005*weight*smoothstep(.01,.08,height)*smoothstep(.059,.108,-pt.z);
            float3 ray=float3(dot(jointRows[h].xyz,radial),dot(jointRows[h+1].xyz,radial),dot(jointRows[h+2].xyz,radial));
            p+=(bowl-rim)*ray;
            float3 lengthwise=float3(left?-.69196:.69196,-.72194,0);
            n+=.018*weight*q*face*dot(n,radial)*(float3(0,0,d.x/.036)+lengthwise*(d.y/.042));
        }
        n=normalRoll+float3(dot(x.xyz,n),dot(y.xyz,n),dot(z.xyz,n));
        if(st.z>=1048576){
            uint packedUV=(uint)st.z-1048576u;
            st.xy=float2(packedUV&2047u,(packedUV>>11)&2047u)/2047.;
            st.z=36+(packedUV>>22);
        }else st.xy=float2(2*frac(st.z),0);
    }
#ifdef NEW_GRIP
    // A hand around the new stick is stored as it lies there. Thumb and index go along with what they are on: joints
    // of the stored hand, for the right one in metres from the contact point. st.y holds how much a corner belongs to
    // the thumb (whole part, in 200ths) and to the index (the rest, times .9).
    if(st.z>=8 && st.z<=11 && (handX.w>0?leftControl:rightControl).w>.5){
        bool left=handX.w>0;
        float4 inputs=left?leftControl:rightControl;
        float2 pressed=left?travel.xy:lamps.xy;
        float over=saturate(pressed.x+pressed.y);
        float3 rest=float3(57-p.z,97-p.x,p.y-343)*.00064,face=float3(-n.z,-n.x,n.y);
        float3 q=rest,m=face;
        float2 share=float2(floor(st.y)/200,frac(st.y)/.9);
        float amount[6]={(left?-inputs.x:inputs.x)*(1-over),inputs.y*(1-over),inputs.w>1.5?1-over:0,pressed.x,pressed.y,max(0,inputs.z)};
        for(uint f=0;f<2;++f) if(share[f]>0){
            float3 a=rest,b=face,shift=f==0?gripLift*(4*over*(1-over)):0;
            for(uint i=f*5;i<5+f;++i) shift+=amount[i]*gripShift[i];
            for(int j=2;j>=0;--j){
                uint k=3*f+j;
                float3 turn=0;
                for(uint i=f*5;i<5+f;++i) turn+=amount[i]*gripTurn[3*i+j];
                if(f==1) turn+=max(0,-inputs.z)*gripPoint[j];
                float whole=length(turn);
                float part=smoothstep(-gripAxis[k].w,gripAxis[k].w,dot(rest-gripJoint[k],gripAxis[k].xyz));
                if(j==0) shift*=part;
                if(whole>1e-5 && part>0){
                    float3 axis=turn/whole,d=a-gripJoint[k];
                    float s,c;
                    sincos(whole*part,s,c);
                    a=gripJoint[k]+d*c+cross(axis,d)*s+axis*(dot(axis,d)*(1-c));
                    b=b*c+cross(axis,b)*s+axis*(dot(axis,b)*(1-c));
                }
            }
            q+=share[f]*(a+shift-rest);
            m+=share[f]*(b-face);
        }
        // Slightly convex middle of the extended index. Its pad stays on
        // the calibrated end and the closed trigger grip never changes.
        float reach=saturate((q.z-gripJoint[3].z)/.086);
        float raisedIndex=share[1]*saturate(-inputs.z);
        q.x+=.0017*raisedIndex*4*reach*(1-reach);
        p=handOrigin.xyz+handX.xyz*(left?-q.x:q.x)+handY.xyz*q.y+handZ.xyz*q.z;
        float4 guide=left?rightControl:leftControl;
        if(guide.w==-1) p+=guide.xyz*raisedIndex*smoothstep(.12,.94,reach);
        n=handX.xyz*(left?-m.x:m.x)+handY.xyz*m.y+handZ.xyz*m.z;
        st.y=0;
    } else
#endif
    if(st.z>=8 && st.z<=11){
        // The local glove is authored in a partly closed pose. Blend across
        // the knuckles and the next bend, then reflect the palm for hand 2.
        float4 inputState=handX.w>0?leftControl:rightControl;
        bool thumb=st.z==8;
        bool held=inputState.w>.5;
        float curl=st.z==9?handY.w:handZ.w;
        // The separate glove is authored partly closed at .55. Give
        // the last two joints extra travel at full closure, retaining the
        // old fingertip position at .15 and the controls of a held stick.
        if(!held && st.z>=10) curl=.49+.73*saturate((curl-.15)/.85);
        if(!held && st.z==9) curl+=.22*saturate((curl-.55)/.45);
        if(held && thumb) curl=.94;
        if(held && st.z==10) curl=.55;
        float2 base=thumb?float2(295,43):float2(355-max(p.x-105,0)*.28,4);
        float reach=p.y-base.x+.48*max(p.z-base.y,0);
        float first=(curl-.55)*(thumb?.38:1.02)*smoothstep(-10,27,reach);
        float second=(curl-.55)*(thumb?.12:1.25)*smoothstep(48,90,reach);
        if(st.z==9 && !held){
            float soften=1-smoothstep(.15,.5,curl);
            first-=.042*soften*smoothstep(-10,27,reach);
            second+=.087*soften*smoothstep(48,90,reach);
        }
        if(thumb && !held){
            float oppose=handOrigin.w<=1?handOrigin.w:0,lift=saturate(handOrigin.w-1);
            first+=(.48*oppose-.092*lift)*smoothstep(-10,27,reach);
            second+=(.64*oppose+.045*lift)*smoothstep(48,90,reach);
            float tipWeight=smoothstep(8,86,reach);
            p.x+=(53*oppose-18*lift)*tipWeight;
            p.y-=12*lift*tipWeight;
        }
        // The separate glove uses local millimetre-like coordinates;
        // soften the ulnar edge on this mesh as well.
        if(!held && st.z>=10){
            float cup=1-smoothstep(.15,1,handZ.w);
            float2 xy=(p.xy-float2(97,289))/float2(56,63);
            float q=saturate(1-dot(xy,xy)),face=smoothstep(4,40,p.z);
            p.z+=cup*(7.8*smoothstep(99,162,p.x)*smoothstep(274,347,p.y)-7*q*q*face);
            n.xy-=28*cup*q*face*n.z*xy/float2(56,63);
        }
        float2 joint=base+float2(54,24);
        p.yz=joint+bend(p.yz-joint,second);
        p.yz=base+bend(p.yz-base,first);
        n.yz=bend(n.yz,first+second);
        float3x3 basis=float3x3(-handY.xyz,handZ.xyz,handX.xyz*handX.w);
        p=handOrigin.xyz+mul((p-float3(97,343,57))*.00064,basis);
        n=mul(n,basis);
        if(held && thumb){
            float3 tip=handX.xyz*(inputState.x*.005)+handY.xyz*(.015+inputState.y*.005)
                       -handZ.xyz*(inputState.w>1.5?.003:.005);
            p+=tip*smoothstep(10,85,reach);
        }
        float4 guide=handX.w>0?rightControl:leftControl;
        if(!held && ((guide.w==-2 && thumb) || (guide.w==-1 && st.z==9))) p+=guide.xyz*smoothstep(12,88,reach);
        if(held && st.z==9) p-=handY.xyz*(.013*smoothstep(16,87,reach));
    }
#ifdef NEW_STICK
    if(st.z==1 || st.z==3 || (st.z>=12 && st.z<16) || (st.z>=96 && st.z<106)){
        const bool mount=st.z>=102;     // the ring, the rubber and the lock: they stay
        if(st.z>=104) lockClasp(p,n,st.z==104,gone[st.z==104?1:5].w);
        if(mount) st.z=st.z==102 || st.z==104?1:3;
        bool left=st.z==1 || st.z==12 || st.z==14 || (st.z>=96 && st.z<99);
        float4 inputs=left?leftControl:rightControl;
        // The face with the hat and the two buttons looks back and up at the pilot.
        const float3 outward=float3(0,.541,-.841),upward=float3(0,.841,.541);
        float2 pressed=left?travel.xy:lamps.xy;
        if(st.z==12 || st.z==13){
            float2 hinge=float2(.697,.172);
            p.yz=hinge+bend(p.yz-hinge,.20*max(0,inputs.z));
            n.yz=bend(n.yz,.20*max(0,inputs.z));
        }
        if(st.z==14 || st.z==15){
            // The hat leans in its rubber: its foot stays.
            float high=saturate(dot(p-float3(left?-.3369:.3369,.7104,.1395),outward)/.0088);
            p+=(float3(.0032*inputs.x,0,0)+upward*(.0032*inputs.y)-outward*(inputs.w>1.5?.0012:0))*high;
        }
        if(st.z>=96){
            uint which=(uint)st.z%3u;
            if(which<2u) p-=outward*(.0020*(which==0u?pressed.x:pressed.y));
        }
#else
    if(st.z==1 || st.z==3 || (st.z>=12 && st.z<16)){
        bool left=st.z==1 || st.z==12 || st.z==14;
        float4 inputs=left?leftControl:rightControl;
        if(st.z==12 || st.z==13){
            float2 hinge=float2(.699,.168);
            p.yz=hinge+bend(p.yz-hinge,.245*inputs.z);
            n.yz=bend(n.yz,.245*inputs.z);
        }
        if(st.z==14 || st.z==15) p+=float3(.005*inputs.xy,inputs.w>1.5?.002:0);
#endif
#ifdef NEW_STICK
        const uint by=left?0:4;
        const float on=mount?0:gone[by].w;
        const float3 mine=p-float3(left?-.385:.385,.661,.121),face=n;       // from GlovePose::contact
#endif
        // TWIST STICK: about the column of the grip (twistColumn), the rubber below it gives way. Then the lean.
        if(!left && cabin[10].y!=0){
            const float3 foot=float3(.361,.515,.129),column=float3(0,.99520647,.09779630);
            float s,c;
            sincos(cabin[10].y*smoothstep(.500,.530,p.y),s,c);
            float3 d=p-foot;
            p=foot+d*c+cross(column,d)*s+column*(dot(column,d)*(1-c));
            n=n*c+cross(column,n)*s+column*(dot(column,n)*(1-c));
        }
        withLever(p,n,left);
#ifdef NEW_STICK
        if(on!=0){
            const float3x3 hand=float3x3(gone[by].xyz,gone[by+1].xyz,gone[by+2].xyz);
            p=lerp(p+float3(v.slide,0,0),gone[by+3].xyz+mul(mine,hand),abs(on));
            n=normalize(lerp(n,mul(face,hand),abs(on)));
            v.slide=0;
            if(on<0) p=0;
        }
#endif
    }
    float3 delta=p+float3(v.slide,0,0)-origin.xyz;
    float z=dot(delta,forwardAxis.xyz);
    float x=dot(delta,rightAxis.xyz);
    float y=dot(delta,upAxis.xyz);
    v.clip=float4((2*x-(frustum.y+frustum.x)*z)/(frustum.y-frustum.x),
                  (2*y-(frustum.z+frustum.w)*z)/(frustum.z-frustum.w),
                  (z-.025)*1.00250627,z);
    // Negative modes below cinema are reserved for offscreen layout views.
    if(forwardAxis.w< -1.5){
        v.clip=float4(x/frustum.y,y/frustum.z,z*.20,1);
        if(forwardAxis.w< -2.5 && st.z==2) v.clip.z=-1;
    }
    v.normal=n;v.uv=st.xy;v.pos=p;v.part=(uint)st.z;
    return v;
}
// Use the same line and arc alphabet as the purge station on the left.
// Dimensions are in millimetres on the original slanted face plate.
static const uint radioText[10]={12,9,17,9,3,9,13,13,9,10}; // COM ON OFF O L
float radioWord(float2 q,uint start,uint count,float2 size,float aa){
    float width=132*count-20;
    float2 scale=float2(width,100)/size;
    float2 p=q*scale+.5*float2(width,100);
    uint i=(uint)clamp(floor(p.x/132),0.,(float)count-1);
    p.x-=i*132;
    float d=purgeGlyphDistance(p,radioText[start+i]);
    return saturate(.5+(8.5-d)/max(aa*max(scale.x,scale.y),.01));
}
float radioInk(float2 mm,float aa){
    if(mm.y<64){
        float2 p=float2(mm.x-10.8,-mm.y);
        return max(radioWord(p+float2(0,59.2),0,3,float2(20,5.0),aa),
               max(radioWord(p+float2(0,53),3,2,float2(11,4.1),aa),
                   radioWord(p+float2(0,14.2),5,3,float2(15.8,4.4),aa)));
    }
    float2 dial=mm-float2(23.24,88.52);
    float a=atan2(dial.x,dial.y);
    float r=length(dial);
    float tick=abs(frac(a/0.505+.5)-.5)*.505*r;
    float d=max(abs(r-17.25)-1.35,tick-.34);
    d=min(d,abs(r-15.2)-.28);
    float ink=saturate(.5-max(d,(abs(a)-2.56)*r)/aa);
    float2 p=float2(mm.x-46.8,88.52-mm.y);
    float2 v=p+float2(0,9.3);
    float vDist=panelDistance(float2(abs(v.x),v.y)+float2(0,3.25),float4(0,6.5,3.45,0));
    return max(ink,max(saturate(.5+(.62-vDist)/aa),
               max(radioWord(p,8,1,float2(7.4,7.1),aa),
                   radioWord(p-float2(0,9.3),9,1,float2(7.4,7.1),aa))));
}
)";
// ... and the light of the game between the two (scenelight::shader).
constexpr char shaderMain[]=R"(
#ifdef CABIN_SHARP
// cabin_sharp.hpp: the pictures are twice as fine, so every level of them named by its number is the next one.
#define PAINT sharpPaint(v.uv,v.part)
#define SOFTER (v.part>=96?.6:0)
#define FINE(n) (n+1)
#else
#define PAINT paint.Sample(surface,v.uv).rgb
#define SOFTER .6
#define FINE(n) n
#endif
float4 ps(Varying v):SV_Target{
    // How far one pixel goes, for the edges of what we print: seat millimetres along x, y, z and down the slope of the side panels.
    // Taken here, before any branch. Behind one, a pixel at the edge of a plate has neighbours that have left already, and a
    // difference with them is anything: a white line stood above MAIN POWER, of another length in every frame.
    const float4 printWide=1000*fwidth(float4(v.pos,dot(v.pos.yz,float2(.74172,.67070))));
    const float2 uvWide=fwidth(v.uv);
    if(v.part==25){
        if(forwardAxis.w<0){
            float3 h=handX.xyz+v.uv.x*handY.xyz+v.uv.y*handZ.xyz;
            if(h.z>0 && all(abs(h.xy)<=h.z)) discard;
            return float4(0,0,0,1);
        }
        if(forwardAxis.w>1.5){
            // Shutdown: WreckPicture draws it. Without that: black, then the emergency camera after the blackout.
            if(cabin[1].x<=0) return float4(0,0,0,1);
            float4 feed=emergencyFeed(v.uv,float4(cabin[1].x*cabin[2].x*3,0,0,0),world,surface,origin.w<.5);
            if(origin.w<.5) feed.rgb=pow(saturate(feed.rgb),1/2.2);
            return feed;
        }
        if(power.w>=1 || power.z>0){
#ifdef MONITOR_TURNED
            monitorTurned=cabin[13];
#endif
            float4 seen=monitorPicture(origin.xyz,v.pos,v.uv,handX.yz,handZ.xyz,handOrigin.xyz,handY,cabin[11],cabin[17],cabin[18],cabin[10].xz,origin.w,handX.x,
                                       cabin[8].w,float4(cabin[8].xyz,cabin[2].x),
                                       float4x4(rightAxis,upAxis,forwardAxis,frustum),world,surface);
            // power.z: the outside alone, in a cabin before its start (cabin_ride.hpp). The game's picture behind this
            // one has to come up with it.
            if(power.w<1){
                float dark=1-power.z*(1-seen.a);
                seen=float4(seen.rgb*(power.z*seen.a/max(dark,1e-4)),dark);
            }
            return seen;
        }
        // Dark before the start. The power-up itself is BootPicture's: without it the picture comes out of the dark.
#ifdef NIGHT_LAMP
        if(cabin[0].w>0){
            float3 glow=unringed(nightHaze(origin.xyz,normalize(v.pos),9,false)*saturate(1-power.x),v.clip.xy);
            return float4(origin.w<.5?pow(saturate(glow),1/2.2):glow,1-smoothstep(0,1,power.w));
        }
#endif
        return float4(0,0,0,1-smoothstep(0,1,power.w));
    }
    if((v.part>=8 && v.part<=11) || (v.part>=16 && v.part<19) || (v.part>=36 && v.part<=38))
        clip(monitorClearance(v.pos));
    // The back of the seat close to the eyes of a pilot who looks level is left out here and comes afterwards, all of it equally thin.
    float solid=1;
    [branch] if(v.back>0 && veil.w!=0){
        solid=1+veil.w;
        if(veil.w>0) discard;
    }
    // A side deck that has come in stands over the frame of the seat, and a raised seat brings that up into the slab. What would be in the
    // slab or come out of it is left out, in the outline of the slab with its front corner (deck_mesh.hpp).
    if(v.part==2 && v.pos.y>.4802 && v.pos.z>-.0214 && v.pos.z<.3551 &&
       abs(v.pos.x)>.3024-(v.pos.x<0?cabin[16].x:-cabin[16].y)+.634*max(0,v.pos.z-.3134)) discard;
    // Seat-space footwell from the green outline. Keep pedal faces, rails
    // and supports in front of the exterior view on both sides.
    if(v.part==0 || v.part==5){
        float x=abs(v.pos.x),y=v.pos.y,z=v.pos.z;
        if(y<.463 && z>.30 && x<.274){
            bool rail=(x>.134 && x<.162) || (x>.219 && x<.246);
            bool pedals=v.part==0 && x>.109 && y>.018 && y<.28 && z<.916 && (z>.70 || rail);
            if(!pedals && (x<.112 || y<.29 || z>.915)) discard;
        }
    }
    // The display stands on the cabin (docs/monitor.md): of the hood, the rim and the rails nothing is seen beyond it. Its foot is
    // the canopy trim. Beside the pilot it moves out over the rail, .125 m at the shoulders, more than any rail reaches beyond a
    // display (.115): so its rubber comes in under it in one long line, and the wall behind the seat stays. So does what an eye sees
    // through the footwell, and everything for an eye outside. seal: 0 at the display, 1 from 14 mm before it.
    float seal=1;
    [branch] if(v.part<8 && forwardAxis.w>-1.5 && v.pos.z>-.42 && (v.pos.z>.30 || abs(v.pos.x)>.50)){
        Seams form=seamsOf(cabin[8].w);
        float3 at=float3(max(0,abs(v.pos.x)-.125*saturate((.30-v.pos.z)/.68)),v.pos.yz);
        float inside=monitorFill(at,form);
        [branch] if(inside>=1){
            float3 way=v.pos-origin.xyz,foot=origin.xyz+way*monitorReach(origin.xyz,way,form);
            if(monitorFill(origin.xyz,form)<1 && foot.y-(.4894+(.7371-foot.z)*.2146)>-.045) discard;
        }else if(v.pos.y-(.4894+(.7371-v.pos.z)*.2146)>-.045){
            float3 outward=float3(at.x,0,at.z+.05);
            seal=saturate((1-inside)/max(1e-4,monitorFill(at+.014*normalize(outward),form)-inside));
        }
    }
    float3 n=normalize(v.normal);
    if(v.part==90) v.part=5; // the head of DISPLAY is one of the plate it stands on
    if(v.part==84 || v.part==89) v.part=0; // a pedal is out of the opening of the footwell, from here on a panel like any other; so is a lever of SENS
    const float3 real=v.pos+float3(v.slide,0,0); // v.pos is the place in the stock cabin
    deckGone=v.slide;
    float3 eye=normalize(origin.xyz-real);
    if(dot(n,eye)<0) n=-n;
    float3 key=normalize(float3(.35,.9,.42));
    float diff=saturate(dot(n,key));
    float rim=pow(saturate(1-dot(n,eye)),4);
    float shine=pow(saturate(dot(normalize(key+eye),n)),32);
    float3 base=PAINT;
#ifdef CABIN_SHARP
    // The small labels that came with the picture, drawn anew.
    float labelled=0;
    [branch] if(v.part==0){
        const float4 own=wornPrint(v.uv,v.pos.x<0);
        base=lerp(base,own.rgb,own.a);
        labelled=own.a;
    }
#endif
    base*=lerp(.10,1,smoothstep(.80,.95,seal)); // the seal at the foot of the display
    float3 emissive=light.Sample(surface,v.uv).rgb;
    const bool lockLamp=(v.part==1 || v.part==3) && v.uv.y>4; // of the lock under a stick: a lens
    if(lockLamp){base=float3(.012,.016,.013);emissive=0;}
    // Only lamps, screens and the starter button give light. Everything we
    // print (labels, lines) and every handle is paint, the same in any state.
    const float3 white=float3(.83,.85,.83);
    if(v.part==19 && seatPlate(v.uv))
        base=lerp(paint.SampleLevel(surface,float2(.6716,clamp(v.uv.y,.2040,.2069)),FINE(1)).rgb,
                  float3(.010,.009,.008),seatInk(v.uv,uvWide));
    float3 panel=0; // the painted centre display, only until the game's own instruments are there
    [branch] if(v.part==6 && rightAxis.w<=.5) panel=screen.SampleGrad(surface,v.uv,ddx(v.uv),ddy(v.uv)).rgb;
    float3 tint=lerp(float3(.16,.20,.23),float3(.91,.95,1.02),diff);
    float3 c=base*tint+float3(.35,.52,.65)*(.08*rim+.11*shine)+1.45*emissive;
#ifdef SCENE_LIGHT
    // The same place as a material under the game's light. Everything we print is matt paint on top of it.
    Skin skin;
    skin.rough=.58;skin.metal=0;skin.ao=1;skin.n=n;
    skin.reach=v.part==1 || v.part==3 || v.part>=12 && v.part<16 || v.part==20 || v.part==24 || v.part>=26 && v.part<31 ||
               v.part==34 || v.part==35 || v.part==39 || v.part>=46 && v.part<64 || v.part>=70 && v.part<89 || v.part>=96?1:smoothstep(.24,.50,v.pos.y)*step(v.pos.y,.98);
    float3 wear=0; // what use has done to the clean colour
#ifdef SCENE_SURFACE
    {
        float3 f=finish.SampleBias(surface,v.uv,.6).rgb;
        skin.ao=f.r;skin.rough=clamp(f.g,.16,1);skin.metal=f.b;
        skin.n=bump(n,v.pos,v.uv,relief.SampleBias(surface,v.uv,.6).rg*2-1);
        // A little softer than the writing: the game's own picture is not as fine as this one could be.
#ifdef CABIN_SHARP
        float3 clean=sharpPlain; // the same look at the same picture; only the sticks take theirs softer
        [branch] if(v.part>=96) clean=paint.SampleGrad(surface,v.uv,1.516*sharpX,1.516*sharpY).rgb;
#else
        float3 clean=paint.SampleBias(surface,v.uv,.6).rgb;
#endif
        if(!(v.part==19 && seatPlate(v.uv))) wear=wornPaint.SampleBias(surface,v.uv,SOFTER).rgb-clean;
        wear=lerp(dot(wear,float3(.2126,.7152,.0722)),wear,.45); // dust and bare metal, hardly any rust
        wear=clamp(wear,-.22*clean,.45*clean+.006); // white lettering stays white, black rubber black
#ifdef CABIN_SHARP
        [branch] if(labelled>0){ // the dirt on a label stays, without the old print in it
            const float dirt=dot(wornPaint.SampleLevel(surface,v.uv,5).rgb-paint.SampleLevel(surface,v.uv,5).rgb,float3(.2126,.7152,.0722));
            wear=lerp(wear,base*clamp(6*dirt,-.3,.3),labelled);
            skin.n=normalize(lerp(skin.n,n,labelled));skin.rough=lerp(skin.rough,.55,labelled);skin.metal*=1-labelled;
        }
#endif
    }
#endif
#if defined(CABIN_SHARP) && defined(SCENE_LIGHT)
    [branch] if(v.part==2){ // the seat slides, and its cover with it
        const float4 grain=cabinGrain(v.pos-float3(0,cabin[2].yz),n)*(1-smoothstep(.25,.6,skin.metal));
        base*=1+.035*grain.w;
        skin.n=normalize(skin.n-.05*grain.xyz);skin.rough=clamp(skin.rough+.04*grain.w,.16,1);
    }
#endif
    float printed=0;
#define PRINT(ink) printed=max(printed,ink)
#else
    Skin skin; // without the game's light: only for the cabin of an AC that is down, which has a light of its own
    skin.paint=base;skin.rough=.58;skin.metal=0;skin.ao=1;skin.n=n;skin.reach=0;
    float3 wear=0;float printed=0;
#define PRINT(ink)
#endif
    float startInk=0;
    if((v.part==0 || v.part==51 || v.part==52) && (v.pos.x<-.33 && v.pos.z>.29 || v.pos.x>.30 && v.pos.z>.027) && v.pos.y>.503 && v.pos.y<.635){
        // The names of the switches; the old print under them gives way to the panel.
        StartPrint fresh=startPrint(v.pos,n,v.part!=0,printWide);
        if(fresh.hide>0){
            float3 bare=lerp(paint.SampleLevel(surface,v.uv+fresh.a,FINE(2)).rgb,paint.SampleLevel(surface,v.uv+fresh.b,FINE(2)).rgb,fresh.t);
            // Only where the texture is brighter than the panel is print. The mask is soft, so nothing of its shape stays.
            const float3 grey=float3(.2126,.7152,.0722);
            const float ground=dot(bare,grey);
            if(fresh.whole<.5) fresh.hide*=smoothstep(.07,.20,max(dot(base,grey),dot(paint.SampleLevel(surface,v.uv,FINE((v.pos.x>0?2:3))).rgb,grey))/max(ground,.001)-1);
            base=lerp(base,bare,fresh.hide);
            // Without the light of the game a whole plate has the sheen of the plate around it.
            c=lerp(c,bare*tint+fresh.whole*float3(.35,.52,.65)*(.08*rim+.11*shine),fresh.hide);
#ifdef SCENE_SURFACE
            // The metal goes on under it as well.
            const float2 one=v.uv+fresh.a,two=v.uv+fresh.b;
            const float3 f=lerp(finish.SampleLevel(surface,one,FINE(2)).rgb,finish.SampleLevel(surface,two,FINE(2)).rgb,fresh.t);
            const float3 worn_=lerp(wornPaint.SampleLevel(surface,one,FINE(2)).rgb,wornPaint.SampleLevel(surface,two,FINE(2)).rgb,fresh.t)-bare;
            skin.ao=lerp(skin.ao,f.r,fresh.hide*(1-fresh.own))*(1-.5*fresh.under);skin.rough=lerp(skin.rough,clamp(f.g,.16,1),fresh.hide);skin.metal=lerp(skin.metal,f.b,fresh.hide);
            wear=lerp(wear,clamp(lerp(dot(worn_,float3(.2126,.7152,.0722)),worn_,.45),-.22*bare,.45*bare+.006),fresh.hide);
            skin.n=normalize(lerp(skin.n,n,.8*fresh.hide));
#endif
        }
        startInk=fresh.ink;
    }
    if(v.part==5 && abs(v.pos.x-.2622)<.017 && v.pos.y>.4915 && n.z<-.99){
        const float ink=startIgnition(v.pos,printWide);
        PRINT(ink);
        base=lerp(base,white,ink);
        c=lerp(c,white*tint,ink);
    }
    float radioLED=0;
    float3 down=float3(0,-.67070,.74172);
    if(v.part==0 && v.pos.x>-.420 && v.pos.x<-.362 && v.pos.y>.55 && v.pos.y<.65){
        float3 d=(v.pos-float3(-.414,.55,.396))*1000;
        float2 mm=float2(d.x,dot(d.yz,float2(.74172,.67070)));
        float aa=max(.08,max(printWide.x,printWide.w));
        if(abs(dot(d.yz,down.yz)+.99)<.15 && dot(n,-down)>.995){
            bool writing=(mm.y>64 && mm.y<114 && mm.x>-4 && mm.x<51) ||
                         (mm.x>-.9 && mm.x<23.8 && ((mm.y>45 && mm.y<=64) || (mm.y>9 && mm.y<23)));
            float lamp=length(mm-float2(2.5,118.5));
            if(writing || lamp<5.8){
                float ink=writing?radioInk(mm,aa):0;
                base=lerp(float3(.075,.076,.078),float3(.78,.81,.80),ink);
                c=base*tint;
                PRINT(1);
                radioLED=saturate(.5+(3.1-lamp)/aa);
            }
        }
    }
    [branch] if(v.part==0 && speakerPanel(v.pos) && dot(n,-down)>.995){
        // The speakers: the bare panel instead of the picture, on it the rim with the grille inside, then the holes, dark, a little
        // less so on the side that the light from above reaches, and their broken edge.
        const float3 h=speakerHole(v.pos),dx=1000*ddx(v.pos),dy=1000*ddy(v.pos);
        const float2 p=speakerAt(v.pos);
        const float aa=max(.08,1.4*max(length(dx),length(dy))),under=speakerSwap(p);
        float3 bare=0,f=0,worn_=0;
        [unroll] for(uint k=0;k<4;++k){
            const float3 spot=speakerSpot(k,p,v.pos.x<0);
            bare+=spot.z*paint.SampleLevel(surface,v.uv+spot.xy,FINE(1)).rgb;
#ifdef SCENE_SURFACE
            f+=spot.z*finish.SampleLevel(surface,v.uv+spot.xy,FINE(1)).rgb;
            worn_+=spot.z*wornPaint.SampleLevel(surface,v.uv+spot.xy,FINE(1)).rgb;
#endif
        }
        base=lerp(base,bare,under);
#ifdef SCENE_SURFACE
        worn_-=bare;
        skin.ao=lerp(skin.ao,f.r,under);skin.rough=lerp(skin.rough,clamp(f.g,.16,1),under);skin.metal=lerp(skin.metal,f.b,under);
        wear=lerp(wear,clamp(lerp(dot(worn_,float3(.2126,.7152,.0722)),worn_,.45),-.22*bare,.45*bare+.006),under);
#endif
        const float3 form=speakerForm(p,aa),leans=normalize(n+form.x*float3(1,0,0)+form.y*float3(0,.74172,.67070));
        base*=form.z*(1+.45*dot(form.xy,float2(.34,.94)));
        wear*=form.z;
        c=lerp(c,base*lerp(float3(.16,.20,.23),float3(.91,.95,1.02),saturate(dot(leans,key)))+float3(.35,.52,.65)*(.08*rim+.11*shine),under);
        skin.n=normalize(lerp(skin.n,leans,under));
        const float2 ink=speakerInk(h,aa),to=-h.xy/max(length(h.xy),.05);
        const float3 edge=normalize(n+.9*(to.x*float3(1,0,0)+to.y*float3(0,.74172,.67070)));
        const float lit=saturate(dot(edge,key));
        base=lerp(base,base*(.55+1.5*lit*lit),ink.y);
        base=lerp(base,float3(.0045,.0048,.0052)+.010*smoothstep(-.2,1.1,-h.y),ink.x);
        c=lerp(c,base*tint+float3(.35,.52,.65)*(.08*rim+.11*shine)*(1-ink.x),saturate(ink.x+ink.y));
        skin.n=normalize(lerp(lerp(skin.n,edge,ink.y),n,ink.x));
        skin.rough=lerp(skin.rough,.9,ink.x);skin.metal*=1-ink.x;skin.ao=lerp(skin.ao,.5,ink.x);
        PRINT(ink.x);
    }
    // The black placard beside the nine buttons: its plate and its words, as the picture has them, but not blurred.
    [branch] if(v.part==0 && placardFace(v.pos) && dot(n,-down)>.99){
        const float3 dx=1000*ddx(v.pos),dy=1000*ddy(v.pos);
        base=lerp(float3(.0241,.0245,.0238),float3(.37,.38,.37),placardInk(placardAt(v.pos),max(.08,max(length(dx),length(dy)))));
        c=base*tint+float3(.35,.52,.65)*(.08*rim+.11*shine);
#ifdef SCENE_SURFACE
        skin.ao=finish.SampleLevel(surface,v.uv,FINE(3)).r;
#endif
        skin.n=n;
        PRINT(1);
    }
    // The lamp of MUTE: a small lens in a dark ring, on the plate below the cap.
    float muteLens=0;
    if(v.part==0 && abs(v.pos.x+.3571)<.0045 && abs(v.pos.y-.62685)<.0035 && dot(n,-down)>.995){
        float2 mm=muteLamp(v.pos);
        float aa=max(.08,max(printWide.x,printWide.w)),r=length(mm);
        float ring=saturate(.5+(3.3-r)/aa);
        base=lerp(base,float3(.030,.031,.033),ring);
        c=lerp(c,base*tint+float3(.35,.52,.65)*(.08*rim+.11*shine),ring);
        PRINT(ring);
        muteLens=saturate(.5+(2.5-r)/aa);
    }
    // PITCH LOCK: the grip is plain, the old word gone under its own paint.
    [branch] if(v.part==83){
        const float2 texel=v.uv*2048,d=min(texel-float2(400.4,201.4),float2(449.4,209.9)-texel);
        const float gone=saturate(min(d.x,d.y)+.5);
        const float2 one=float2(v.uv.x,200.6/2048),two=float2(v.uv.x,210.9/2048);
        const float3 bare=.5*(paint.SampleLevel(surface,one,0).rgb+paint.SampleLevel(surface,two,0).rgb);
        base=lerp(base,bare,gone);
#ifdef SCENE_SURFACE
        const float3 worn_=.5*(wornPaint.SampleLevel(surface,one,0).rgb+wornPaint.SampleLevel(surface,two,0).rgb)-bare;
        wear=lerp(wear,clamp(lerp(dot(worn_,float3(.2126,.7152,.0722)),worn_,.45),-.22*bare,.45*bare+.006),gone);
        const float3 f=.5*(finish.SampleLevel(surface,one,0).rgb+finish.SampleLevel(surface,two,0).rgb);
        skin.ao=lerp(skin.ao,f.r,gone);skin.rough=lerp(skin.rough,clamp(f.g,.16,1),gone);skin.metal=lerp(skin.metal,f.b,gone);
        skin.n=normalize(lerp(skin.n,n,.8*gone));
#endif
        c=base*tint+float3(.35,.52,.65)*(.08*rim+.11*shine);
    }
    // Its name, the line to its slot and its lamp, on the panel beside it.
    float pitchLens=0;
    [branch] if(v.part==0 && v.pos.x>.353 && v.pos.x<.410 && v.pos.z>.36 && v.pos.y>.513 && v.pos.y<.560 && dot(n,-down)>.995){
        const float2 mm=float2(v.pos.x,dot(v.pos.yz,float2(.74172,.67070)))*1000;
        const float aa=max(.05,max(fwidth(mm.x),fwidth(mm.y)));
        startInk=max(startInk,pitchInk(mm,aa));
        const float2 lamp=pitchLamp(mm,aa);
        base=lerp(base,float3(.030,.031,.033),lamp.y);
        c=lerp(c,base*tint+float3(.35,.52,.65)*(.08*rim+.11*shine),lamp.y);
        PRINT(lamp.y);
        pitchLens=lamp.x;
    }
    // LEVER POSITION SETTING: its name on the plate below the display, the line and the lamp on the box beside the lever.
    float deckLens=0;
    [branch] if((v.part==0 || v.part==5) && v.pos.x>-.3205 && v.pos.x<-.262 && v.pos.z>.380 && v.pos.z<.4945 && v.pos.y>.4615 && v.pos.y<.4995 && (v.pos.z>.490?n.z<-.99:n.y>.99)){
        const bool plate=v.pos.z>.490;
        const float2 mm=float2(v.pos.x,plate?v.pos.y:v.pos.z)*1000;
        const float aa=max(.05,plate?max(printWide.x,printWide.y):max(printWide.x,printWide.z));
        startInk=max(startInk,deckInk(mm,plate,aa));
        const float2 lamp=plate?0:deckLamp(mm,aa);
        base=lerp(base,float3(.030,.031,.033),lamp.y);
        c=lerp(c,base*tint+float3(.35,.52,.65)*(.08*rim+.11*shine),lamp.y);
        PRINT(lamp.y);
        deckLens=lamp.x;
    }
    // SENS on the plates before the sticks. Where the picture has its four coloured lamps there is the paint from a little further on.
    float senseLens=0;
    [branch] if(v.part==0 && v.pos.z>.0645 && v.pos.z<.0950 && abs(abs(v.pos.x)-.374)<.0545 && abs(v.pos.y-.520)<.0002){
        const float2 mm=float2(v.pos.x-(v.pos.x<0?-.374575:.374575),v.pos.z)*1000;
        const float aa=max(.05,max(printWide.x,printWide.z));
        const float4 old=float4(27.6,9.0,-10.4,-27.0)*(v.pos.x<0?-1:1)-mm.x;
        const float4 r=sqrt(old*old+(mm.y-72)*(mm.y-72));
        const float gone_=saturate(6-min(min(r.x,r.y),min(r.z,r.w)));
        const float2 bare=float2(v.uv.x,.7940);
        const float3 plain_=paint.SampleLevel(surface,bare,FINE(0)).rgb;
        base=lerp(base,plain_,gone_);
        emissive*=1-gone_;
#ifdef SCENE_SURFACE
        const float3 f=finish.SampleLevel(surface,bare,FINE(0)).rgb;
        skin.ao=lerp(skin.ao,f.r,gone_);skin.rough=lerp(skin.rough,clamp(f.g,.16,1),gone_);skin.metal=lerp(skin.metal,f.b,gone_);
        skin.n=normalize(lerp(skin.n,n,gone_));
        const float3 worn_=wornPaint.SampleLevel(surface,bare,FINE(0)).rgb-plain_;
        wear=lerp(wear,clamp(lerp(dot(worn_,float3(.2126,.7152,.0722)),worn_,.45),-.22*plain_,.45*plain_+.006),gone_);
#endif
        const float3 ink=senseInk(mm,aa);
        startInk=max(startInk,ink.x);
        base=lerp(base,float3(.030,.031,.033),ink.y);
        c=base*tint+float3(.35,.52,.65)*(.08*rim+.11*shine)+1.45*emissive;
        PRINT(ink.y);
        senseLens=ink.z;
    }
    // DISPLAY / SEE-THROUGH, on the plate below the centre display.
    [branch] if(v.part==5 && v.pos.x>-.180 && v.pos.x<-.100 && v.pos.z>.4915 && v.pos.z<.4925 && v.pos.y>.4615 && v.pos.y<.4995 && n.z<-.97)
        startInk=max(startInk,glassInk(v.pos.xy*1000,max(.05,max(printWide.x,printWide.y))));
    if(startInk>0){
        PRINT(startInk);
        base=lerp(base,white,startInk);
        c=lerp(c,white*tint,startInk);
    }
    if(v.part==0 && v.pos.x>-.490 && v.pos.x<-.381 && v.pos.z>-.014 && v.pos.z<.295
       && v.pos.y>.509 && v.pos.y<.514 && abs(n.y)>.96){
        float ink=purgeInk(v.pos.xz,printWide);
        PRINT(ink);
        base=lerp(base,white,ink);
        c=lerp(c,white*tint,ink);
    }
    bool allyLit=false;
    if(v.part==0 && v.pos.x<-.4225 && v.pos.x>-.4855 && v.pos.y>.555 && v.pos.y<.628 && dot(n,-down)>.995){
        const bool cap=allyCap(v.uv);
        const float4 fresh=allyPaint(v.pos,cap,printWide);
        base=lerp(base,fresh.rgb,fresh.a);
        c=lerp(c,base*tint,fresh.a);
        PRINT(fresh.a);
        allyLit=cap && fresh.g<.45;
    }
    const uint traced=((uint)upAxis.w&8388608u)?((uint)upAxis.w>>21)&3u:0u;
    if(v.part==0 && v.pos.x>.372 && v.pos.x<.490 && v.pos.y>.49 && v.pos.y<.59){
        float ink=traceInk(v.pos,n);
        PRINT(ink);
        base=lerp(base,white,ink);
        c=lerp(c,white*tint,ink);
    }
    if(v.part==6){
        if(forwardAxis.w>1.5 || power.w<1 && cabin[0].x<0){
            const float4 says=float4(cabin[0].x<0?-1-cabin[0].x:cabin[0].x,cabin[0].yzw);
            float3 d=rebootPanel(v.uv,says,cabin[1].y);
            // Ready but for the switches: which ones.
            if(says.x>7.5 && says.x<8.5 && cabin[1].y>1.6) d+=startStates(v.uv,cabin[3],cabin[4],true);
            if(origin.w<.5) d=pow(saturate(d),1/2.2);
            return float4(d,1);
        }
        c=rightAxis.w>.5 ? gauges(v.uv)+float3(.003,.007,.009) : panel*.09;
        if(rightAxis.w>.5 && power.w>=1 && power.y<6.1) c=bootGauges(v.uv,c,power.y,cabin[0].x>6.5);
#ifdef AC6VR_PANEL_LAYERS_TEST
        if(rightAxis.w>.5) c=measuredJoint(v.uv,c);
#endif
        const float3 plain=c;
        if(forwardAxis.w>.5){
            // Retain the red field and native red-only warnings. Lift the
            // bright LCD strokes without changing the empty rails or lamps.
            float ink=rightAxis.w>.5?smoothstep(.06,.65,min(c.g,c.b)):0;
            c=float3(.123,.003,.001)+float3(1,.19,.095)*c;
            c+=float3(.06,.24,.155)*ink;
        }
        else if(power.w<1){
            const bool slow=handOrigin.w<-1.5;      // the long power-up, with the current that comes up first
            float3 display=slow && power.y>-bootLead+.16 && power.y<=0?bootTest(v.uv,power.y):
                           handOrigin.w<0 && power.y>(slow?0:.30)?bootDisplay(v.uv,power.y,cabin[0].x>6.5):
                           (startupPanel(v.uv,cabin[3]-veil.x,cabin[4])+startStates(v.uv,cabin[3],cabin[4],false))*(1-(slow?rise(.03,.16,power.y+bootLead):rise(.12,.30,power.y)));
            if(origin.w<.5) display=pow(saturate(display),1/2.2);
            return float4(display,1);
        }
        else if(((uint)upAxis.w&8388608u) && (((uint)upAxis.w>>21)&3u)){
            // Arm tracking: weapons safe. Green field behind the unchanged
            // instruments. The low AP red field above takes precedence.
            c=float3(.006,.105,.034)+float3(.80,1,.86)*c;
        }
        if(forwardAxis.w<1.5 && allyOn(travel.z)>0){
            c=allyField(v.uv,plain,c,allyOn(travel.z),forwardAxis.w>.5,handOrigin.w);
        }
        // Either arm: every weapon is held safe (armtrace::WeaponGate).
        float keep=1;
        if(traced) c=weaponLock(v.uv,c,allyOn(travel.z)>.5?float3(.0125,.0010,.0008):forwardAxis.w>.5?float3(.123,.003,.001):float3(.006,.105,.034),sense.z,keep);
        // SEE-THROUGH: the outside behind the writing. It is there to keep an enemy in sight, so a warning hides no more of it: of its field a thin
        // colour stays, and more along the edge. The writing, the frame and LOCKED say the rest.
        [branch] if(sense.z>0){
            float3 behind=world.Load(int3(v.clip.xy,0)).rgb;
            if(origin.w<.5) behind=pow(saturate(behind),2.2);
            const bool low=forwardAxis.w>.5,iff=allyOn(travel.z)>.5,safe=!low && !iff && traced;
            const float3 ground=iff?float3(.0125,.0010,.0008):low?float3(.123,.003,.001):safe?float3(.006,.105,.034):0,colour=safe?glassGreen:glassRed;
            float3 on=max(0,c-ground);
            const float ink=smoothstep(.05,.45,max(max(plain.r,max(plain.g,plain.b)),max(on.r,max(on.g,on.b))));
            if(low) on*=lerp(1,clamp(1/max(max(on.r,max(on.g,on.b)),.01),1.35,1.7),sense.z);
            const float2 mm=float2((v.uv.x-.5)*allySheet.x,v.uv.y*allySheet.y);
            if(low || iff) on=lerp(on,glassLift(on,mm),sense.z);
            if(iff) keep*=lerp(1,glassWords(mm,false),sense.z);
            if(low) keep*=lerp(1,glassWords(mm,true),sense.z);
            const bool warns=low || iff || safe;
            c=glassDisplay(on+ground*(1-sense.z),ink,behind,warns?lerp(1,colour,GLASS_WARN):float3(.88,1,1.03),warns?colour*GLASS_VEIL:float3(.0022,.0060,.0077),keep,sense.z);
            if(warns && !iff) c+=glassEdge(mm,colour)*sense.z;      // IFF OVERRIDE has an edge of its own
        }
    }
    if(v.part>=8 && v.part<=11){
        float3 fabric=v.uv.x<.5?float3(.05613,.06848,.08228):float3(.027,.030,.034);
        if(v.uv.x>1.5) fabric=float3(.095,.110,.12);
        c=fabric*tint+float3(.53,.62,.70)*(.07*rim+.055*shine);
        if(v.part==11) c=float3(.009,.006,.005);
#ifdef SCENE_LIGHT
        base=v.part==11?float3(.012,.010,.009):fabric;emissive=wear=0;
        skin.ao=1;skin.metal=0;skin.n=n;skin.rough=v.uv.x<.5?.72:v.uv.x>1.5?.60:.52;
#endif
    }
    if(v.part>=36 && v.part<=38){
        float3 suit=suitAtlas.Sample(surface,float3(v.uv,v.part-36)).rgb;
        // The source is a white and grey suit. Dye its light, colourless cloth
        // the brown of the user's flight suit drawing (sRGB 108,92,71 at mid
        // tone). Keep the dark fasteners, gloves and coloured marks.
        float light=dot(suit,float3(.2126,.7152,.0722));
        float top=max(suit.r,max(suit.g,suit.b)),low=min(suit.r,min(suit.g,suit.b));
        float dye=smoothstep(.012,.060,light)*saturate(1.6-2.4*(top-low)/(top+.004));
        suit=lerp(suit,light*float3(.82,.59,.335),dye);
        c=suit*tint+float3(.53,.57,.61)*(.026*rim+.041*shine);
#ifdef SCENE_LIGHT
        // The yellow tag on the chest is brighter than white paper: in a dark place it looked lit. No cloth reaches .36.
        base=suit/(1+2*max(0,max(suit.r,max(suit.g,suit.b))-.36));emissive=wear=0; // cloth, the dark fasteners and the gloves a little smoother
        skin.ao=1;skin.metal=0;skin.n=n;skin.rough=lerp(.62,.86,dye);
#endif
    }
    if(v.part>=16 && v.part<19)
    {
        c=float3(.107,.096,.083)*v.uv.x*tint+float3(.44,.42,.39)*(.038*rim+.06*shine);
#ifdef SCENE_LIGHT
        base=float3(.107,.096,.083)*v.uv.x;emissive=wear=0;
        skin.ao=1;skin.metal=0;skin.n=n;skin.rough=.82;
#endif
    }
    float optionGlass=0,detachGlass=0;
    bool optionOn=false;
    if(v.part>=70 && v.part<79){
        // The nine caps: grey, the one that puts everything back dark red. White paint for the words, and a window for the lamp.
        uint k=v.part-70u;
        float2 mm=optionPlace(v.pos,k);
        float aa=max(.06,max(fwidth(mm.x),fwidth(mm.y))),front=step(.995,dot(n,-down));
        base=lerp(k==8u?float3(.150,.030,.022):float3(.105,.112,.122),white,optionWord(mm,k,aa)*front);
        emissive=0;
        PRINT(1);
        c=base*tint+float3(.35,.52,.65)*(.08*rim+.11*shine);
        optionGlass=optionLamp(mm,k,aa)*front;
        optionOn=((uint)cabin[10].w>>k&1u)!=0;
    }
    if(v.part==79 || v.part==81){
        // MUTE and SYSTEM: one grey, the word in white paint. REBOOT is the knob that was there.
        bool system=v.part==81;
        float2 mm=muteCap(v.pos,system);
        float aa=max(.06,max(fwidth(mm.x),fwidth(mm.y)));
        base=lerp(float3(.118,.114,.120),white,muteWord(mm,system,aa)*step(.995,dot(n,-down)));
        emissive=0;
        PRINT(1);
        c=base*tint+float3(.35,.52,.65)*(.08*rim+.11*shine);
    }
    if(v.part==35){
        float2 mm=float2(v.pos.x+.390758,dot(v.pos.yz-float2(.62029,.45025),float2(.74172,.67070)))*1000,to;
        sincos(5.05*handZ.w-2.525,to.x,to.y);           // clockwise from upright
        float aa=max(.06,max(fwidth(mm.x),fwidth(mm.y))),far_=dot(mm,to),beside=abs(dot(mm,float2(to.y,-to.x)));
        float ink=saturate(.5+(min(far_-3.6,11-far_))/aa)*saturate(.5+(.62-beside)/aa)*step(.995,dot(n,-down));
        base=lerp(base,white,ink);
        PRINT(ink);
        c=lerp(c,base*tint+float3(.35,.52,.65)*(.08*rim+.11*shine),ink);
    }
    if(v.part==26 || v.part==39 || v.part>=86 && v.part<89){
        // LEVER DETACH and ALLY TAG on the panel, grey as the nine, and before the right stick ACCESS and AUTO SCAN, blue, and REPAIR KIT.
        uint k=v.part==26?4u:v.part==39?3u:v.part-86u;
        float2 mm=deskPlace(v.pos,k);
        float aa=max(.06,max(fwidth(mm.x),fwidth(mm.y))),front=step(.995,k>=3u?dot(n,-down):n.y);
        base=lerp(k>=3u?float3(.105,.112,.122):k==2u?float3(.074,.118,.066):float3(.070,.205,.280),white,deskInk(mm,k,aa)*front);
        emissive=0;
        PRINT(1);
        c=base*tint+float3(.35,.52,.65)*(.08*rim+.11*shine);
        const float lamp=deskLamp(mm,k,aa)*front;
        optionGlass=k==4u?0:lamp;detachGlass=k==4u?lamp:0;      // drawn apart: through the lamp of the others WARP lost the device
        optionOn=((uint)(k==3u?cabin[10].w*.25:upAxis.w)&524288u)!=0;      // bit 21 of the one, 19 of the other
    }
#ifdef NIGHT_LAMP
    if(v.part==64){
        // The emergency lamp: grey paint, worn to the steel along the edges, a rubber cable.
        float edge=v.uv.x*saturate(.72+.5*sin(v.pos.x*410+sin(v.pos.y*530)*2)*sin(v.pos.z*380+v.pos.x*90));
        base=v.uv.y>1.5?float3(.012,.012,.012):v.uv.y>.5?float3(.36,.35,.33):lerp(float3(.052,.056,.052),float3(.34,.32,.29),edge);
        emissive=wear=0;
        skin.ao=1;skin.n=n;skin.metal=v.uv.y>1.5?0:v.uv.y>.5?.9:edge*.85;skin.rough=v.uv.y>1.5?.74:v.uv.y>.5?.36:lerp(.52,.38,edge);
        c=base*tint+float3(.35,.52,.65)*(.08*rim+.11*shine);
    }
    if(v.part==65){
        base=float3(.115,.050,.016);emissive=wear=0;
        skin.ao=1;skin.n=n;skin.metal=0;skin.rough=.16;
        c=base*tint+float3(.35,.52,.65)*(.08*rim+.11*shine);
    }
#endif
    if(v.part==40){
        // The three lenses beside ALLY TAG: glass without a lamp.
        base=float3(.022,.016,.012);
        emissive=0;
        c=base*tint+.10*shine;
    }
#ifdef SCENE_LIGHT
    skin.paint=base; // before the dark cabin takes the colour out of the caps
#endif
#ifdef NIGHT_LAMP
    if(power.x<1 && forwardAxis.w<.5 && cabin[0].w>0){
        const bool cloth=v.part>=8 && v.part<=18 || v.part>=36 && v.part<48,hand=v.part>=8 && v.part<=11;
        Skin s=skin;
        // Lit before the power-up are only the lamps. In the amber light a coloured cap or stripe could pass for one: they turn dark.
        if(v.part<8 || v.part>11 && v.part<16 || v.part>18 && v.part<36 && v.part!=24 || v.part>38 && v.part<48 || v.part>85 && v.part<89 || v.part>=96){
            float top=max(s.paint.r,max(s.paint.g,s.paint.b)),low=min(s.paint.r,min(s.paint.g,s.paint.b));
            s.paint*=v.part==40?.015:lerp(1,.12,smoothstep(.35,.75,(top-low)/(top+.004))*smoothstep(.04,.16,top));
        }
        // What use has worn off shows its bare edges in this light.
        float bare=saturate(dot(wear,float3(.2126,.7152,.0722))*26-.08)*(1-printed)*(cloth?0:1);
        s.paint=max(s.paint+wear*(1-printed)*1.3,0);
        s.metal=max(s.metal*(1-printed),bare*.7);s.rough=lerp(lerp(s.rough,.55,printed),.34,bare*.6);
        const float seen=lampSeen(real,n)*(cloth?headSeen(v.pos,cabin[12].xyz):1);
        float3 dark=night(s,real,n,eye,hand,hand?handSeen(seen):seen);
        if(v.part==64){
            // The body of the lamp has its light right beside it.
            float3 l=lampAt+float3(clamp(v.pos.x,-.05,.05),0,0)-v.pos;
            float far2=dot(l,l);
            dark+=answer(s,l*rsqrt(far2+1e-6),eye,.12)*lampColour*(cabin[0].w*.012/(.0006+far2))+s.paint*lampColour*cabin[0].w*.027;
        }
        if(v.part==65){
            // The glass: ribbed, the tube behind it bright, its ends and edges a deep orange.
            float through=saturate(dot(n,eye)),ribs=.74+.26*cos(v.pos.x*1250);
            float core=pow(through,5)*smoothstep(.058,.046,abs(v.pos.x))*ribs;
            dark=(lerp(float3(.30,.050,.004),float3(.80,.250,.036),through*ribs)+float3(.75,.50,.20)*core)*min(cabin[0].w*1.25,1.15);
        }
        dark+=nightHaze(origin.xyz,-eye,length(origin.xyz-real),hand);
        c=lerp(unringed(dark,v.clip.xy),c,power.x);
    }
    else
#endif
    if(power.x<1 && forwardAxis.w<.5){
        // Two recessed warm pools at the console edges. Keep the canopy dark
        // and suppress the painted daytime emission while power is down.
        float3 offset=abs(v.pos*float3(1,0,0))+float3(0,v.pos.y,v.pos.z)-float3(.335,.614,.338);
        offset*=float3(3.9,3.4,3.1);
        float glow=1/(1+dot(offset,offset));
        float3 material=(v.part>=8 && v.part<=18 || v.part>=36 && v.part<48)?c:base;
        // Lit before the power-up are only the lamps of the eight switches and of COM. In the warm light coloured caps,
        // lenses and stripes would look switched on: they turn dark. Not the switches, the starter and the clothes.
        // The eight throw their light on the switches and the lettering around them, so that they are found at a glance.
        if(v.part<8 || v.part>11 && v.part<16 || v.part>18 && v.part<36 && v.part!=24 || v.part>38 && v.part<48 || v.part>85 && v.part<89 || v.part>=96){
            float top=max(material.r,max(material.g,material.b)),low=min(material.r,min(material.g,material.b));
            material*=v.part==40?.015:lerp(1,.070,smoothstep(.35,.75,(top-low)/(top+.004))*smoothstep(.04,.16,top));
        }
        float3 night=material*float3(1,.445,.156)*(.0245+.378*glow*glow);
        static const float column[8]={-.4686,-.4418,-.4150,-.3815,-.3555,.3325,.3650,.3975};
        [unroll] for(uint k=0;k<8;++k){
            // The three on the right stand on a wide deck: each reaches further.
            float3 d=float3(column[k],k<5?.5493:.5320,k<5?.3798:.3005)-v.pos;
            float far2=dot(d,d);
            float spill=(k<5?.000220:.000880)/((k<5?.000200:.000550)+far2)*saturate(1-far2/(k<5?.0056:.0085))*
                        (.25+.75*saturate(dot(n,d)*rsqrt(.000001+far2)));
            const float on=cabin[5u+(k>>2)][k&3u];
            night+=(material+.020)*spill*(on>=1?float3(.05,1,.16):float3(1,.05,.02)*(on<=0?saturate(-2*on):1));
        }
        c=lerp(night,c,power.x);
    }
    // The current comes up: the small lamps of the cabin one after another, wherever its light picture has some.
    if(power.x<1 && forwardAxis.w<.5 && handOrigin.w<-1.5 && v.part!=6 && !(v.part>=56 && v.part<64))
        c+=emissive*(1.45*bootLampOn(v.pos,power.y)*(1-power.x));
#define MATTER c
#ifdef SCENE_LIGHT
    // What the spark below falls on: the colour, not what the game's light has made of it.
    float3 plain=c;
#undef MATTER
#define MATTER (forwardAxis.w<1.5?plain:c)
    if(cabin[9].x>0 && v.part!=6 && v.part!=40 && forwardAxis.w<1.5 && power.w>0){
#ifdef CABIN_NEAR
        nearPart(v.part,cabin[2].yz,slopes);nearSticks(abs(float2(gone[0].w,gone[4].w)));
#endif
        skin.paint=max(skin.paint+wear*(1-printed),0);
        skin.metal*=1-printed;skin.rough=lerp(skin.rough,.55,printed);
        if(printed>0) emissive*=1-printed;
        ownLight=saturate(6*max(emissive.r,max(emissive.g,emissive.b)));
        c=lerp(c,lit(skin,glassStock(v.pos,v.part),n,eye)*max(1,cabin[9].x)+1.45*emissive,saturate(cabin[9].x)*saturate(power.w));
    }
    else if(cabin[9].x>0 && v.part!=6 && v.part!=40 && forwardAxis.w<.5 && power.z>0){
        // Not started yet, but the monitor shows the outside of a cutscene: its light falls into the dark cabin.
#ifdef CABIN_NEAR
        nearPart(v.part,cabin[2].yz,slopes);nearSticks(abs(float2(gone[0].w,gone[4].w)));
#endif
        skin.paint=max(skin.paint+wear*(1-printed),0);
        skin.metal*=1-printed;skin.rough=lerp(skin.rough,.55,printed);
        c+=lit(skin,glassStock(v.pos,v.part),n,eye)*(saturate(cabin[9].x)*power.z*.55);
    }
#endif
    if(v.part>=56 && v.part<64){
        // The lamp above each start-up switch: red off, green on, like COM and
        // AUTO SCAN. A finger on the switch brightens the red.
        uint k=v.part-56u;
        float state=cabin[5u+(k>>2)][k&3u];
        // Before the power-up they are what has to be seen first.
        // And while the AC is down, as each comes back: in the dark they alone say where the switches are.
        float cold=forwardAxis.w<.5 || forwardAxis.w>1.5?saturate(1-power.x):0;
        c=(state>=1?float3(.040,.80,.115):float3(.90,.024,.008)*(state<=0 && forwardAxis.w<1.5?max(-2*state,.004):state>.5?1:lerp(.72,1,cold)))
          *((.62+.38*saturate(dot(n,-down)))*(1+.90*cold)*(forwardAxis.w>1.5?max(saturate(state*2),.004):1))+(forwardAxis.w>1.5?0:.05*shine);
    }
    if(forwardAxis.w>1.5 && v.part!=6 && !(v.part>=56 && v.part<64)){
        // The supply is gone: no lamp is lit but those of the start-up switches, the emergency lamp, the radio's and the starter's. A coloured cap could pass for one.
        Skin s=skin;
        s.paint=(v.part>=8 && v.part<=18 || v.part>=36 && v.part<48)?s.paint:base;
        if(v.part<8 || v.part>11 && v.part<16 || v.part>18 && v.part<36 && v.part!=24 || v.part>38 && v.part<48 || v.part>85 && v.part<89 || v.part>=96){
            float top=max(s.paint.r,max(s.paint.g,s.paint.b)),low=min(s.paint.r,min(s.paint.g,s.paint.b));
            s.paint*=lerp(1,.22,smoothstep(.35,.75,(top-low)/(top+.004))*smoothstep(.04,.16,top));
        }
        s.paint=max(s.paint+wear*(1-printed)*.8,0);
        s.metal*=1-printed;s.rough=lerp(s.rough,.55,printed);
        float passed=1;
#ifdef NIGHT_LAMP
        if(v.part>=8 && v.part<=18 || v.part>=36 && v.part<48) passed=headSeen(v.pos,cabin[12].xyz); // the same lamp behind the same head
#endif
        c=downCabin(s,real,n,eye,v.part>=8 && v.part<=11,passed);
#ifdef NIGHT_LAMP
        if(v.part==65 && cabin[0].w>0){
            float through=saturate(dot(n,eye)),ribs=.74+.26*cos(v.pos.x*1250);
            float core=pow(through,5)*smoothstep(.058,.046,abs(v.pos.x))*ribs;
            c=(lerp(float3(.30,.050,.004),float3(.80,.250,.036),through*ribs)+float3(.75,.50,.20)*core)*min(cabin[0].w*1.25,1.15);
        }
#endif
    }
    if(v.part==24 && lamps.w>0){
        // Light the existing button itself: dark until all the switches
        // latch, then a red blink. Also through the shutdown wash (REBOOT).
        c=lerp(c,float3(.95,.045,.012),.85*saturate(lamps.w));
    }
    if(v.part==0 && v.pos.x>.372 && v.pos.x<.490 && v.pos.y>.49 && v.pos.y<.59 && forwardAxis.w<1.5)
        c=tracePanel(c,v.pos,n,power.x>0?traced:0);
    // The cap itself is the lamp, as with the other lit push buttons.
    if(allyLit && allyOn(travel.z)>0 && forwardAxis.w<1.5) c=lerp(c,allyGlow(v.pos,saturate(dot(n,-down))),allyOn(travel.z));
    if(detachGlass>0) c=lerp(c,((uint)cabin[10].w>>22&1u)?float3(1,.46,.09)*(.80+.35*saturate(dot(n,eye))):float3(.022,.016,.012)+.10*shine,detachGlass);
    if(optionGlass>0){
        // The lamp behind its window: brighter in the middle. Out: dark glass.
        c=lerp(c,optionOn?float3(1,.46,.09)*(.80+.35*saturate(dot(n,eye))):float3(.022,.016,.012)+.10*shine,optionGlass);
    }
    if(lockLamp){
        // Above 0 it is green, below 0 amber.
        const float shines=gone[v.part==1?2:6].w;
        c=lerp(float3(.012,.018,.014)+.10*shine,(shines>0?float3(.035,.72,.10):float3(1,.46,.09))*(.80+.35*saturate(dot(n,eye))),abs(shines)*lerp(.006,1,lamps.z));
    }
    // MUTE is on: red, brightest in the middle of the lens. Off: dark glass.
    if(muteLens>0) c=lerp(c,cabin[14].x>0?float3(.93,.026,.009)*(.80+.35*saturate(dot(n,eye)))*cabin[14].x:float3(.022,.012,.011)+.10*shine,muteLens);
    if(radioLED>0) c=lerp(c,(handX.w>.5?float3(.045,.92,.13):float3(.93,.026,.009))*lerp(.006,1,lamps.z),radioLED);
    if(deckLens>0) c=lerp(c,cabin[16].w>.5?float3(.022,.45,.064)*(.80+.35*saturate(dot(n,eye)))*lerp(.006,1,lamps.z):float3(.012,.022,.014)+.10*shine,deckLens);
    if(senseLens>0){
        const bool here=(v.pos.x<0?sense.x:sense.y)>=0 && senseUp(v.pos.x,sense.xy)>.5;
        c=lerp(c,here?float3(.022,.45,.064)*(.80+.35*saturate(dot(n,eye)))*lerp(.006,1,lamps.z):float3(.012,.022,.014)*(1+shine),senseLens);
    }
    if(pitchLens>0) c=lerp(c,cabin[15].y>.5?float3(.022,.45,.064)*(.80+.35*saturate(dot(n,eye)))*lerp(.006,1,lamps.z):float3(.012,.022,.014)+.10*shine,pitchLens);
    if(cabin[7].w>0 && v.part!=6){
        // The flash of a spark (SparkFx::lamp) on the panels around it.
        float3 d=cabin[7].xyz-v.pos;
        float far2=dot(d,d);
        float3 material=(v.part>=8 && v.part<=18 || v.part>=36 && v.part<48)?MATTER:base;
        // Of hot metal, and only near the place: a flash must not light up the whole cabin.
        c+=(material+.012)*float3(1,.502,.251)*(cabin[7].w*(.25+.75*saturate(dot(n,d)*rsqrt(.0004+far2)))*.055/(.012+far2)*pow(saturate(1-far2/.42),2));
    }
    if(origin.w<.5) c=pow(saturate(c),1/2.2);
    return float4(c,solid);
}
)";
bool buffer(ID3D12Device* d,UINT64 bytes,ID3D12Resource** out){
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_UPLOAD};
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width=bytes;desc.Height=1;
    desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
    desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    return SUCCEEDED(d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
        D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(out)));
}
}
void Cockpit::keepOnCard(ID3D12Device* d){
    moves.clear();moved.clear();
    wchar_t option[4]{};
    quick=!(GetEnvironmentVariableW(L"AC6VR_CABIN_QUICK",option,4)==1 && option[0]==L'0');
    if(!quick){LOGI("Cabin drawing: meshes and order as before (AC6VR_CABIN_QUICK=0)");return;}
    for(int i=0;i<4;++i){
        const auto& from=mesh(i);
        if(!from) continue;
        D3D12_HEAP_PROPERTIES local{D3D12_HEAP_TYPE_DEFAULT};
        const auto desc=from->GetDesc();
        Ptr<ID3D12Resource> to;
        if(SUCCEEDED(d->CreateCommittedResource(&local,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&to))))
            moves.push_back({from,to,i});
    }
}
void Cockpit::resend(){
    sceneLight.resend();
    cabinNear.resend();
    stick.resend();
    if(moved.empty()) return;
    for(auto& m:moved) mesh(m.mesh)=m.from;
    moves=std::move(moved);
    moved.clear();
}
bool Cockpit::loadMap(ID3D12Device* d,std::ifstream& in,int index,bool fine){
    UINT meta[3]{};
    if(!in.read(reinterpret_cast<char*>(meta),sizeof(meta)) ||
        meta[0]!=(fine?4096u:index==2?1024u:2048u) || meta[1]!=(fine?13u:index==2?11u:12u)) return false;
    Map& map=maps[index];
    map.count=meta[1];
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width=desc.Height=meta[0];
    desc.DepthOrArraySize=desc.SampleDesc.Count=1;
    desc.MipLevels=static_cast<UINT16>(map.count);
    desc.Format=fine?DXGI_FORMAT_BC7_UNORM_SRGB:DXGI_FORMAT_BC1_UNORM_SRGB;
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    if(FAILED(d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
              D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&map.texture)))) return false;
    UINT rows[13];UINT64 sizes[13],total{};
    d->GetCopyableFootprints(&desc,0,map.count,0,map.levels,rows,sizes,&total);
    if(total>(fine?32:8)*1024*1024 || !buffer(d,total,map.upload.GetAddressOf())) return false;
    char* dest=nullptr;
    D3D12_RANGE empty{};
    if(FAILED(map.upload->Map(0,&empty,reinterpret_cast<void**>(&dest)))) return false;
    UINT64 used=0;
    for(UINT j=0;j<map.count;++j){
        const auto& level=map.levels[j];
        for(UINT k=0;k<rows[j];++k)
            in.read(dest+level.Offset+k*level.Footprint.RowPitch,sizes[j]);
        used+=sizes[j]*rows[j];
    }
    map.upload->Unmap(0,nullptr);
    if(!in || used!=meta[2]) return false;
    for(unsigned i=0;i<3;++i){
        auto cpu=srv->GetCPUDescriptorHandleForHeapStart();
        cpu.ptr+=(tableSize*i+index)*increment;
        d->CreateShaderResourceView(map.texture.Get(),nullptr,cpu);
    }
    return true;
}
bool Cockpit::shaders(ID3D12Device* d,DXGI_FORMAT format){
    D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,tableSize};
    D3D12_ROOT_PARAMETER params[3]{};
    params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants={0,0,60};
    params[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable={1,&range};
    params[1].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
    params[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[2].Descriptor={1,0};
    // Joint palette (vertex) and the cabin state (both stages).
    params[2].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter=D3D12_FILTER_ANISOTROPIC;
    sampler.MaxAnisotropy=4;
    sampler.MaxLOD=D3D12_FLOAT32_MAX;
    sampler.AddressU=sampler.AddressV=sampler.AddressW=D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    sampler.ComparisonFunc=D3D12_COMPARISON_FUNC_ALWAYS;
    sampler.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
    const bool lit=sceneLight.ready(),shaded=lit && cabinNear.ready(),lamp=lit && nightLamp.ready();
    const D3D12_STATIC_SAMPLER_DESC samplers[]={sampler,CockpitNear::sampler()};
    D3D12_ROOT_SIGNATURE_DESC root{3,params,shaded?2u:1u,samplers,D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
    Ptr<ID3DBlob> data,error,vs,ps;
    if(FAILED(D3D12SerializeRootSignature(&root,D3D_ROOT_SIGNATURE_VERSION_1,&data,&error)) ||
       FAILED(d->CreateRootSignature(0,data->GetBufferPointer(),data->GetBufferSize(),IID_PPV_ARGS(&signature)))) return false;
    // Without the light of the game's picture the shader is word for word the old one.
    std::string head=hudStageShader;
    if(lit) head+="#define SCENE_LIGHT 1\n";
    if(lit && sceneLight.hasMaps()) head+="#define SCENE_SURFACE 1\n";
    if(sharp) head+="#define CABIN_SHARP 1\n";
    if(shaded) head+="#define CABIN_NEAR 1\n";
    if(lamp) head+="#define NIGHT_LAMP 1\n";
    if(stick.ready()) head+="#define NEW_STICK 1\n"+stick.shader();
    head+="#define DISPLAY_SHORTER "+std::to_string(DisplaySwitch::shorter)+"\n";
    const std::string source=head+startupPanelShader+purgeLabelShader+allyPanelShader+panelButtonsShader+panelPrintShader+startLabelsShader+pitchLabelShader+deckLabelShader+displayGlassShader+senseShader+bootWordsShader+seatLabelShader+scanShader+optionPadShader+deskKeysShader+leverLockShader+armtrace::panelShader+monitorShader+
                             panelRebootShader+emergencyShader+shader+(shaded?cabinNear.shader():"")+(lit?scenelight::shader:"")+deckSlideShader+(lamp?nightlamp::shader:"")+downCabinShader+(sharp?std::string(cabinSharpShader)+wornPrintShader:std::string())+shaderMain;
    if(FAILED(shadercache::compile(source.data(),source.size(),"cockpit","vs","vs_5_0",0,&vs,&error)) ||
       FAILED(shadercache::compile(source.data(),source.size(),"cockpit","ps","ps_5_0",0,&ps,&error))){
        LOGE("Cockpit shader: %s",error?static_cast<char*>(error->GetBufferPointer()):"error");
#ifdef AC6VR_SIMULATED_XR
        if(error) std::fputs(static_cast<char*>(error->GetBufferPointer()),stderr);
#endif
        return false;
    }
    D3D12_INPUT_ELEMENT_DESC attrs[]={
        {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0},
        {"NORMAL",0,DXGI_FORMAT_R32G32B32_FLOAT,0,12},
        {"TEXCOORD",0,DXGI_FORMAT_R32G32B32_FLOAT,0,24}};
    D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
    p.InputLayout={attrs,3};
    p.pRootSignature=signature.Get();
    p.VS={vs->GetBufferPointer(),vs->GetBufferSize()};
    p.PS={ps->GetBufferPointer(),ps->GetBufferSize()};
    p.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;
    p.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
    p.RasterizerState.DepthClipEnable=TRUE;
    p.BlendState.RenderTarget[0].RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
    p.DepthStencilState.DepthEnable=TRUE;
    p.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ALL;
    p.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_LESS;
    p.DSVFormat=DXGI_FORMAT_D32_FLOAT;
    p.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    p.SampleMask=UINT_MAX;
    p.SampleDesc.Count=p.NumRenderTargets=1;
    p.RTVFormats[0]=format;
    view[15]=format==DXGI_FORMAT_R8G8B8A8_UNORM?0.f:1.f;
    if(FAILED(d->CreateGraphicsPipelineState(&p,IID_PPV_ARGS(&pipeline)))) return false;
    auto solid=p;
    if(lamp && !nightLamp.prepare(d,p)) LOGE("Emergency lamp unavailable");
    p.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_LESS_EQUAL;
    p.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
    auto& mix=p.BlendState.RenderTarget[0];
    mix.BlendEnable=TRUE;
    mix.SrcBlend=D3D12_BLEND_SRC_ALPHA;
    mix.DestBlend=D3D12_BLEND_INV_SRC_ALPHA;
    mix.BlendOp=mix.BlendOpAlpha=D3D12_BLEND_OP_ADD;
    mix.SrcBlendAlpha=D3D12_BLEND_ONE;
    mix.DestBlendAlpha=D3D12_BLEND_ZERO;
    if(FAILED(d->CreateGraphicsPipelineState(&p,IID_PPV_ARGS(&exposure))))
        LOGE("Startup exposure unavailable");
    {
        // The depth of the back of the seat while it is thin: the holes of the panels and nothing else, as brief has it. Without it the seat stays whole.
        const auto text=CabinShort::holes(CabinShort::text(source,CabinShort::shell));
        Ptr<ID3DBlob> own;
        auto only=solid;
        only.BlendState.RenderTarget[0].RenderTargetWriteMask=0;
        if(!text.empty() && SUCCEEDED(shadercache::compile(text.data(),text.size(),"cockpit","ps","ps_5_0",0,&own,&error))){
            only.PS={own->GetBufferPointer(),own->GetBufferSize()};
            if(FAILED(d->CreateGraphicsPipelineState(&only,IID_PPV_ARGS(&seatDepth)))) seatDepth.Reset();
        }
        LOGI("Seat close to the eyes: %s",seatDepth && exposure?"gets thin under PITCH LOCK":"stays whole");
    }
    brief.start(d,source,solid,p,signature.Get(),vs.Get());
    if(monitorTurn.open()){ // for measurements: monitor_turn.hpp
        const auto text=monitorTurn.in(source,monitorShader);
        Ptr<ID3DBlob> own;
        if(!text.empty() && SUCCEEDED(D3DCompile(text.data(),text.size(),"cockpit",nullptr,nullptr,"ps","ps_5_0",0,0,&own,&error))){
            solid.PS=p.PS={own->GetBufferPointer(),own->GetBufferSize()};
            monitorTurn.ready=SUCCEEDED(d->CreateGraphicsPipelineState(&solid,IID_PPV_ARGS(&earlier[0]))) &&
                              SUCCEEDED(d->CreateGraphicsPipelineState(&p,IID_PPV_ARGS(&earlier[1])));
        }
        LOGI("Monitor turn: %s",monitorTurn.ready?"ready":"unavailable");
    }
    if(!boot.open(d,format)) LOGE("Monitor power-up unavailable");
    return true;
}
bool Cockpit::fit(unsigned w,unsigned h){
    worldCopy.Reset();       // made anew with the first picture of the other size (reserveWorld)
    partFade.anew();
    worldRefused=false;
    D3D12_HEAP_PROPERTIES local{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    const bool smooth=CabinEdges::wanted() && scenelight::requested();
    desc.Width=w;desc.Height=h;desc.Format=smooth || depthForWindow?DXGI_FORMAT_R32_TYPELESS:DXGI_FORMAT_D32_FLOAT;
    desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
    desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    D3D12_CLEAR_VALUE clear{DXGI_FORMAT_D32_FLOAT};
    clear.DepthStencil.Depth=1;
    if(FAILED(device->CreateCommittedResource(&local,D3D12_HEAP_FLAG_NONE,&desc,
       D3D12_RESOURCE_STATE_DEPTH_WRITE,&clear,IID_PPV_ARGS(&depth)))) return false;
    D3D12_DEPTH_STENCIL_VIEW_DESC depthView{};
    depthView.Format=DXGI_FORMAT_D32_FLOAT;depthView.ViewDimension=D3D12_DSV_DIMENSION_TEXTURE2D;
    device->CreateDepthStencilView(depth.Get(),&depthView,dsv->GetCPUDescriptorHandleForHeapStart());
    depthRight.Reset();
    depthAt[0]=depthAt[1]=0;
    if(depthForWindow){
        if(SUCCEEDED(device->CreateCommittedResource(&local,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_DEPTH_WRITE,&clear,IID_PPV_ARGS(&depthRight)))){
            auto at=dsv->GetCPUDescriptorHandleForHeapStart();
            at.ptr+=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
            device->CreateDepthStencilView(depthRight.Get(),&depthView,at);
        }else depthRight.Reset();
        LOGI("Cabin depth for the window: %s",depthRight?"both eyes":"unavailable");
    }
    if(smooth) LOGI("Cabin outlines: %s",edges.open(device,markerFormat,depth.Get(),depthRight.Get())?"softened":"unavailable");
    return true;
}
bool Cockpit::open(ID3D12Device* d,unsigned w,unsigned h,DXGI_FORMAT format,const std::wstring& path,
                   const wchar_t* gloveFile){
    std::ifstream in(std::filesystem::path(path),std::ios::binary);
    char tag[8]{};
    if(!in.read(tag,8) || memcmp(tag,"AC6CAB03",8) || !in.read(reinterpret_cast<char*>(&count),4) ||
       !count || count>600000 || count%3) return false;
    std::vector<PurgeMount::Vertex> mesh(count);
    if(!in.read(reinterpret_cast<char*>(mesh.data()),stride*count)) return false;
    const bool stockCabin=CockpitSparkMounts::matches(std::span<const PurgeMount::Vertex>(mesh));
    if(original) original(mesh);
    if(count==PurgeMount::stockVertices){
        // Zero-based triangle spans in the locally converted AC6CAB03 model.
        // The original orange rockers are already part of the deck.
        struct Range {unsigned first,end; int part;};
        constexpr Range ranges[]={
            // Start-up switches 48 + Ignition::Slot, and 56 + slot for the lamps.
            {25999,26125,48},{26125,26251,49},{26251,26377,50},{31690,31728,51},{31728,31766,52},
            {32662,32680,53},{32818,32836,54},{32800,32818,55},{61228,61266,24},
            {31490,31530,56},{31530,31570,57},{31570,31610,58},{31610,31650,59},{31650,31690,60},
            {32680,32720,61},{32720,32760,62},{32760,32800,63},
            {32278,32296,34},{32368,32464,35},
            {34162,34208,46},{34208,34254,47}
        };
        if(!ScanMount::map(mesh) || !PurgeMount::map(mesh)) return false;
        for(auto r:ranges) for(unsigned j=r.first*3;j<r.end*3;++j) mesh[j].part=float(r.part);
        switchesMapped=true;
    }
    // The stock seat, its lever and its ejection ring. Without them the starter
    // keeps its legacy second role as the pause key and the seat stays put.
    seatMapped=switchesMapped && SeatMount::map(mesh);
    ignition.legacyPause=!seatMapped;
    if(!startup) ignition.running(); // until enableIgnition(true)
    shellCount=count;
    if(switchesMapped && CoreCover::append(mesh)) count=static_cast<unsigned>(mesh.size());
    char* dest=nullptr;
    D3D12_RANGE empty{};
    const unsigned stockShell=shellCount;
    if(!buffer(d,stride*(count+DeckMesh::room+LeverLock::room+DisplaySwitch::room),vertices.GetAddressOf()) ||
       FAILED(vertices->Map(0,&empty,reinterpret_cast<void**>(&dest)))) return false;
    {
        // Only in what is drawn: `mesh` goes on as the measure of the stock cabin.
        auto shown=mesh;
        optionsMapped=switchesMapped && OptionPad::map(shown);
        if(switchesMapped) LOGI("The nine buttons at the right: %s",optionsMapped?"ready":"not in this cabin");
        deskMapped=switchesMapped && DeskKeys::map(shown);
        if(switchesMapped) LOGI("The three keys before the right stick: %s",deskMapped?"ready":"not in this cabin");
        buttonsMapped=switchesMapped && PanelButtons::map(shown);
        if(switchesMapped) LOGI("MUTE and SYSTEM at the left: %s",buttonsMapped?"ready":"not in this cabin");
        masterMapped=switchesMapped && MasterLever::map(shown);
        if(switchesMapped) LOGI("The lever of the volume at the left: %s",masterMapped?"ready":"not in this cabin");
        pitchMapped=switchesMapped && PitchLever::map(shown);
        if(switchesMapped) LOGI("PITCH LOCK at the right: %s",pitchMapped?"ready":"not in this cabin");
        senseMapped=switchesMapped && SenseSwitches::map(shown);
        if(switchesMapped) LOGI("SENS before the sticks: %s",senseMapped?"ready":"not in this cabin");
        if(switchesMapped) LOGI("Pedals on their rails: %s",SeatMount::mapPedals(shown)?"ready":"not in this cabin");
        if(switchesMapped) StartDeck::move(shown.data(),count);
        // After all that knows a triangle of the cabin by its number, before the old sticks go out of the way.
        deckMapped=switchesMapped && DeckLever::map(shown) && DeckMesh::split(shown,shellCount);
        count+=shellCount-stockShell;
        if(switchesMapped) LOGI("The side decks can be moved: %s",deckMapped?"ready":"not in this cabin");
        if(stick.open(d,std::filesystem::path(path).parent_path()/L"stick.ac6mesh")){
            StickMount::hide(shown.data(),count);
            // Only these sticks come off.
            const unsigned before=shellCount;
            const bool locks=switchesMapped && LeverLock::append(mesh,shown,shellCount);
            count+=shellCount-before;
            if(switchesMapped) LOGI("The locks under the sticks: %s",locks?"ready":"not in this cabin");
        }
        const unsigned withLocks=shellCount;
        glassMapped=switchesMapped && DisplaySwitch::map(shown,shellCount);
        count+=shellCount-withLocks;
        if(switchesMapped) LOGI("DISPLAY below the centre display: %s",glassMapped?"ready":"not in this cabin");
        displayAt.clear();
        for(const auto& v:shown) if(v.part==6 && std::ranges::none_of(displayAt,[&](Vec q){const Vec gap=minus(q,v.pos);return dot(gap,gap)<1e-8f;})) displayAt.push_back(v.pos);
        // Last: the two above go by the number of a triangle.
        if(draworder::wanted()) draworder::nearFirst(reinterpret_cast<float*>(shown.data()),shellCount,9,
                                                     [](const float* v){return Vec{v[0],v[1],v[2]};});
        if(switchesMapped) HandSolidParts::fill(handStop.solid,std::span<const PurgeMount::Vertex>(shown.data(),shellCount));
        // The very last: it marks what it takes.
        if(seatMapped) if(const auto own=veil.take(std::span<PurgeMount::Vertex>(shown.data(),shellCount));!own.empty()){
            void* to=nullptr;
            if(buffer(d,stride*own.size(),seatOnly.GetAddressOf()) && SUCCEEDED(seatOnly->Map(0,&empty,&to))){
                memcpy(to,own.data(),stride*own.size());
                seatOnly->Unmap(0,nullptr);
                seatOnlyCount=unsigned(own.size());
            }
        }
        memcpy(dest,shown.data(),stride*count);
        ownParts=std::none_of(shown.begin(),shown.begin()+count,[](const PurgeMount::Vertex& v){return v.part==25 || v.part>=36 && v.part<=38;});
    }
    LOGI("Control sticks: %s",stick.ready()?"stick.ac6mesh":"of the cabin");
    pilot.newStick=stick.ready();
    vertices->Unmap(0,nullptr);
    device=d;
    markerFormat=format;
    increment=d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,4*tableSize,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    if(!in || FAILED(d->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&srv)))) return false;
    {
        // The colours at their full size stand first in a file of their own. A torn or missing file: those of the cabin's.
        std::ifstream full;
        sharp=CabinSharp::open(std::filesystem::path(path).parent_path(),full) && loadMap(d,full,0,true);
        for(int i=0;i<3;++i){
            UINT meta[3]{};
            if(i || !sharp){if(!loadMap(d,in,i)) return false;}
            else if(!in.read(reinterpret_cast<char*>(meta),sizeof(meta)) || !in.seekg(meta[2],std::ios::cur)) return false;
        }
        LOGI("Cabin pictures: %s",sharp?"4096, sharp":"2048");
    }
    heap={D3D12_DESCRIPTOR_HEAP_TYPE_DSV,2,D3D12_DESCRIPTOR_HEAP_FLAG_NONE};
    if(FAILED(d->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&dsv)))) return false;
    if(!fit(w,h)) return false;
    shadercache::open(path,d); // before the first shader
    // Before the shaders: they carry the light only when it is there.
    sceneLight.open(d,std::filesystem::path(path).parent_path()/L"cockpit.ac6surf",
                    sharp?std::filesystem::path(path).parent_path()/CabinSharp::file:std::filesystem::path{});
    if(sceneLight.ready()){
        const auto from=std::filesystem::path(path).parent_path()/L"cockpit.ac6near";
        std::ifstream shade(from,std::ios::binary);
        bool here=shade && cabinNear.open(d,shade,mesh.data(),stockShell);
        if(shade && !here && seatMapped){
            auto before=mesh;
            SeatMount::asShaded(before);
            std::ifstream again(from,std::ios::binary);
            here=again && cabinNear.open(d,again,before.data(),stockShell);
        }
        if(stick.ready()) cabinNear.stick(StickMount::shadeLow,StickMount::shadeHigh,StickMount::shadeRadius);
        LOGI("Cabin near shade: %s",here?"ready":shade?"not for this cabin":"no cockpit.ac6near");
    }
    boot.prepare();
    if(sceneLight.ready()) LOGI("Emergency lamp: %s",nightLamp.open(d)?"ready":"off");
    if(!shaders(d,format)) return false;
    // The fourth table is that of the sticks: nothing in it changes from picture to picture.
    for(unsigned i=0;i<4;++i){
        auto at=srv->GetCPUDescriptorHandleForHeapStart();
        at.ptr+=(tableSize*i+6)*increment;
        D3D12_SHADER_RESOURCE_VIEW_DESC none{};
        none.Format=DXGI_FORMAT_R8_UNORM;none.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
        none.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;none.Texture2D.MipLevels=1;
        for(unsigned k=6;k<tableSize;++k,at.ptr+=increment) d->CreateShaderResourceView(nullptr,&none,at);
        if(cabinNear.ready()){
            at=srv->GetCPUDescriptorHandleForHeapStart();
            at.ptr+=(tableSize*i+6)*increment;
            cabinNear.views(d,at,increment);
        }
        if(sceneLight.ready()){
            at=srv->GetCPUDescriptorHandleForHeapStart();
            at.ptr+=(tableSize*i+scenelight::firstView)*increment;
            sceneLight.bind(at,increment);
        }
        if(nightLamp.ready()){
            at=srv->GetCPUDescriptorHandleForHeapStart();
            at.ptr+=(tableSize*i+nightlamp::firstView)*increment;
            nightLamp.view(d,at);
        }
        if(i==3){
            at=srv->GetCPUDescriptorHandleForHeapStart();
            at.ptr+=tableSize*i*increment;
            stick.bind(d,at,increment);
        }
    }
    auto handPath=gloveFile?std::filesystem::path(gloveFile):
        std::filesystem::path(path).parent_path()/L"glove.ac6mesh";
#if defined(AC6VR_SIMULATED_XR) || defined(AC6VR_FITTING)
    // Exercise the new pose without touching the installed glove.
    if(!gloveFile && std::filesystem::exists(L"build/grip-candidate/glove.ac6mesh"))
        handPath=L"build/grip-candidate/glove.ac6mesh";
#endif
    std::ifstream hand(handPath,std::ios::binary);
    unsigned size=0;
    if(hand.read(tag,8) && !memcmp(tag,"AC6GLV02",8) && hand.read(reinterpret_cast<char*>(&size),4) &&
       size && size<=540000 && size%3==0 && buffer(d,2*stride*size,glove.GetAddressOf()) &&
       SUCCEEDED(glove->Map(0,&empty,reinterpret_cast<void**>(&dest)))){
        if(hand.read(dest,2*stride*size)) gloveCount=size;
        // The second copy is the hand closed around the stick: around the new one it is another.
        if(gloveCount && stick.held.size()==size_t(9)*size) memcpy(dest+size_t(stride)*size,stick.held.data(),size_t(stride)*size);
        else if(gloveCount && !stick.held.empty()){
            // Its shares of thumb and index mean nothing on this one: the old grip stays, and stays still.
            LOGE("The grip in stick.ac6mesh is for another glove");
            for(size_t i=0;i<size;++i) memset(dest+(size+i)*stride+28,0,4);
        }
        glove->Unmap(0,nullptr);
        LOGI("Glove mesh: %u triangles",gloveCount/3);
    }
    if(!buffer(d,2*thinPalette,joints.GetAddressOf())) return false;
    constexpr float cover[]={-1,-1,0,0,0,1,0,0,25, -1,3,0,0,0,1,0,0,25, 3,-1,0,0,0,1,0,0,25};
    if(!buffer(d,sizeof(cover),fullscreen.GetAddressOf()) ||
       FAILED(fullscreen->Map(0,&empty,reinterpret_cast<void**>(&dest)))) return false;
    memcpy(dest,cover,sizeof(cover));
    fullscreen->Unmap(0,nullptr);
    std::ifstream body(std::filesystem::path(path).parent_path()/L"pilot.ac6mesh",std::ios::binary);
    if(body.read(tag,8) && (!memcmp(tag,"AC6PLT01",8) || !memcmp(tag,"AC6PLT02",8)) && body.read(reinterpret_cast<char*>(&size),4) &&
       size && size<=150000 && size%3==0 && buffer(d,stride*size,suit.GetAddressOf()) &&
       SUCCEEDED(suit->Map(0,&empty,reinterpret_cast<void**>(&dest)))){
        std::vector<float> src(9*size);
        if(body.read(reinterpret_cast<char*>(src.data()),stride*size)){
            pilot.nativeHands=!memcmp(tag,"AC6PLT02",8);
            if(pilot.nativeHands) mapCuffs(src);
            // Expand the legacy 12-joint palette to six-bit indices on upload.
            if(!pilot.nativeHands) for(unsigned k=0;k<size;++k){
                float& code=src[9*k+6];
                if(!(code>=0 && code<=65535)) return false;
                unsigned v=unsigned(code);
                code=float((v&15u)|((v&240u)<<2)|((v&3840u)<<4)|((v&61440u)<<6));
            }
            for(unsigned k=0;k<size;++k){
                float& code=src[9*k+6];const float share=src[9*k+7];
                if(code>=0 && code<=16777215 && share>=0 && share<=16777215) code=float(Pilot::ownBones(unsigned(code),unsigned(share)));
            }
            suitCount=size;
            std::vector<XrVector2f> uv;
            auto dir=std::filesystem::path(path).parent_path();
            // The fine pictures have a name of their own: a version that cannot read them still finds the others.
            if(fabric.open(d,dir/L"pilot-fine.ac6cloth",uv,size) || fabric.open(d,dir/L"pilot.ac6cloth",uv,size) ||
               fabric.open(d,dir.parent_path().parent_path()/L"build/pilot.ac6cloth",uv,size)){
                // Material and 11-bit UVs fit in a float's exact integer range.
                for(unsigned k=0;k<size;++k){
                    auto encode=[](float x){return unsigned(std::lround(2047*std::clamp(x,0.f,1.f)));};
                    unsigned mat=unsigned(src[9*k+8]);
                    if(mat<16 || mat>18) return false;
                    src[9*k+8]=float(1048576u+((mat-16)<<22)+(encode(uv[k].y)<<11)+encode(uv[k].x));
                }
                suitCloth=true;
            }
            if(draworder::wanted()) suitOrder(pilot,src);
            memcpy(dest,src.data(),stride*size);
        }
        suit->Unmap(0,nullptr);
        LOGI("Pilot suit: %u triangles",suitCount/3);
    }
    D3D12_SHADER_RESOURCE_VIEW_DESC suitView{};
    suitView.Format=fabric.pixels();
    suitView.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
    suitView.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    suitView.Texture2DArray.ArraySize=3;
    suitView.Texture2DArray.MipLevels=fabric.levels();
    for(unsigned i=0;i<3;++i){
        auto handle=srv->GetCPUDescriptorHandleForHeapStart();
        handle.ptr+=(tableSize*i+4)*increment;
        d->CreateShaderResourceView(fabric.texture.Get(),&suitView,handle);
    }
    {
        // Local pictures of the game's own discharge. Optional.
        const auto dir=std::filesystem::path(path).parent_path();
        sparks.ready=stockCabin && (sparkPass.open(d,format,dir/L"sparks-metal.ac6tex") ||
            sparkPass.open(d,format,dir.parent_path().parent_path()/L"build/sparks-metal.ac6tex"));
        if(sparks.ready) sparks.settle(std::span<const PurgeMount::Vertex>(mesh)); // what the grains fall on
        LOGI("Cabin sparks: %s",sparks.ready?"ready":"unavailable");
    }
    if(!clicksound::desk.has()){
        // The clicks of the switches, from the same place. Without them the game's engine plays its own.
        std::ifstream in(std::filesystem::path(path).parent_path()/clicksound::kFile,std::ios::binary);
        std::vector<std::uint8_t> all(1<<18);
        in.read(reinterpret_cast<char*>(all.data()),std::streamsize(all.size()));
        all.resize(size_t(std::max<std::streamsize>(in.gcount(),0)));
        LOGI("Switch clicks: %s",clicksound::desk.load(all)?"ready":"no file, the game's sound engine plays them");
    }
    if(!partFade.open(d,format)) LOGE("Band over the own parts unavailable: they go and come at once");
    LOGI("Friendly protection alert: %s",allyNotice.open(d,format)?"ready":"unavailable");
    LOGI("Co-op notice on the front monitor: %s",coopLine.open(d,format)?"ready":"unavailable");
    LOGI("Words of the nine buttons: %s",optionSay.open(d,format)?"ready":"unavailable");
    {
        wchar_t option[4]{};
        allyTrial.wanted=GetEnvironmentVariableW(L"AC6VR_TEST_IFF",option,4)==1 && option[0]==L'1';
    }
    keepOnCard(d);
    LOGI("Shaders: %u compiled, %u kept from an earlier start, %u came with the MOD",shadercache::compiled.load(),shadercache::read.load(),shadercache::given.load());
    LOGI("Cockpit ready: %u triangles, %ux%u independent depth%s",count/3,w,h,
         seatMapped?", seat lever and ejection ring":"");
    return true;
}
// Out of sight, out of hearing: in the game's own view.
static void hushCabin(unsigned warning){
    spark::player().hush();
    allysound::player().frame(GetTickCount64(),warning,false,{});
}
void Cockpit::hush(){hushCabin(allyView.warning);}
void Cockpit::bind(ervr::BlitParams& bp,const Eye& eye,ID3D12Resource* hud,int index,ID3D12Resource* world){
    if(!index) outsideHidden=shutdownBackdrop=false;
    if(viewmode::dark()){
        // The first pictures after a change of the view still carry the smear of the other camera.
        currentHud=nullptr;
        bp.overlay=[](void*,ID3D12GraphicsCommandList* l,D3D12_CPU_DESCRIPTOR_HANDLE rtv,int){
            const float black[4]{0,0,0,1};
            l->ClearRenderTargetView(rtv,black,0,nullptr);
        };
        return;
    }
    if(plain && !cinema){
        currentHud=nullptr;
        hushCabin(allyView.warning);
        return;
    }
    if(!ready()) return;
    if(cinema && (!frameMask || !exposure || unsigned(index)>1)) return;
    markerEye=unsigned(index);
    currentHud=gaugeHud=nullptr;
    currentWorld=!cinema?world:nullptr;
    gamePicture={};
    pictureEye=&eye;
    partfade::fade().pause(inputPaused || menuUp);
    fadeStep=cinema?partfade::Fade::Step{}:partfade::fade().eye(markerEye,writtenAt,lastCabin,viewmode::desktop()?1u:3u);
    if(sceneLight.ready() && !cinema) bp.staged=&gamePicture;
    if(hud && !cinema){
        auto desc=hud->GetDesc();
        if(desc.Format==DXGI_FORMAT_R8G8B8A8_UNORM && !(desc.Flags&D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE) &&
           desc.Dimension==D3D12_RESOURCE_DIMENSION_TEXTURE2D && desc.SampleDesc.Count==1 &&
           desc.DepthOrArraySize==1 && desc.MipLevels==1) currentHud=hud;
    }
    gaugeHud=currentHud;
    const auto page=pageHold.step(menuUp,lastCabin);
    if((ride.on || covered || page) && !cinema)
        if(auto* const last=kept.picture(ride.on || covered?0:page)) gaugeHud=last;
#ifdef AC6VR_PANEL_LAYERS_TEST
    view[3]=commandPanel.bind(currentHud,lastCabin) && !starting() &&
            !cinema && damageState()!=2 && !referenceObjective ? 1.f : 0.f;
#else
    // rightAxis.w: no panel, ordinary instruments, or UI layout fixture.
    view[3]=gaugeHud && !starting()?1.f:0.f;
#if defined(AC6VR_FITTING)
    if(view[3]) view[3]=2.f;
#elif defined(AC6VR_SIMULATED_XR)
    if(view[3] && referenceObjective) view[3]=2.f;
#endif
#endif
    // The frame mask and gloves are mutually exclusive. Reuse their constants
    // to stay below the 64 DWORD limit of the root signature.
    view[31]=0; // A glove curl from the preceding eye is not a collar radius.
    cabinState[40]=cabinState[42]=cabinState[47]=0;
    cabinState[71]=cabinState[75]=0;
    cabinState[52]=cabinState[53]=cabinState[54]=cabinState[55]=0;
    if(cinema) memcpy(view+24,frameMask->eye[index].warp.data(),12*sizeof(float));
    else if(cover && cover->valid()){
        view[24]=scanPhase;
        const auto& root=CoreCover::root(CoreCover::arms.load(std::memory_order_relaxed));
        view[25]=socketsVisible() && cover->leftScan && (fadeStep.lids&partfade::Arms)?cover->seen(root.radius)*std::clamp(cover->sockets,0.f,1.f):0.f;
        view[26]=socketsVisible() && cover->rightScan && (fadeStep.lids&partfade::Arms)?cover->seen(root.radius)*std::clamp(cover->sockets,0.f,1.f):0.f;
        const Vec port=cover->hub(false,root.depth),starboard=cover->hub(true,root.depth),neck=cover->seen(cover->neck);
        memcpy(view+32,&port,12);
        memcpy(view+36,&starboard,12);
        memcpy(view+28,&neck,12);
        view[29]=cover->neckHeight(fadeStep.lids&partfade::Head);
        view[31]=cover->patch(); // radius, length and lean
        cabinState[40]=std::isfinite(cover->tilt)?std::sin(std::clamp(cover->tilt,-1.5f,1.5f)):0.f;
        cabinState[42]=cover->neckOnSeat?0.f:cabinState[40];
        if(const auto q=cover->turn.value_or(Rot{0,0,0,0}); std::isfinite(q.x+q.y+q.z+q.w) && cover->turn){
            const float side=q.w<0?-1.f:1.f;
            cabinState[52]=q.x*side;
            cabinState[53]=q.y*side;
            cabinState[54]=q.z*side;
            cabinState[55]=cover->neckOnSeat?1.f:2.f;
        }
        if((fadeStep.lids&partfade::Legs) && finite(cover->waist) && dot(cover->waist,cover->waist)>0 && cover->waist.y<eyePoint.y-.4f){
            const Vec waist=cover->seen(cover->waist);
            memcpy(cabinState+44,&waist,12);
            cabinState[47]=cover->seen(CoreCover::lid(CoreCover::legs.load(std::memory_order_relaxed)).radius);
        }
        // The holders of the shoulder weapons: they go with the weapons, and with what armclear leaves out near the eye.
        const unsigned holders=socketsVisible() && (fadeStep.lids&partfade::Weapons)?CoreCover::holders.load(std::memory_order_relaxed):0u;
        for(int k=0;k<2;++k) if((holders>>k&1) && finite(cover->hangs[k]) && dot(cover->hangs[k],cover->hangs[k])>0){
            const Vec at=cover->seen(cover->hangs[k]);
            memcpy(cabinState+68+4*k,&at,12);
            cabinState[71+4*k]=cover->seen(CoreCover::hangRadius)*std::clamp(cover->sockets,0.f,1.f);
        }
    }
    view[7]=scan.pack(aux.packed());
#ifdef AC6VR_SIMULATED_XR
    const unsigned traceMask=armPanel.mask()|previewTrace;
#else
    const unsigned traceMask=armPanel.mask();
#endif
    if(traceSession && !cinema) view[7]+=float((4u|traceMask)<<21);
    cabinState[63]=armPanel.dial.angle();                   // cabin[15].w: the wheel beside the rockers
    if(!cinema){
        view[27]=voice.lampSignal();
        view[35]=voice.volume;
    }
    const unsigned alert=damageState();
    view[11]=cinema?-1.f:float(alert);
#ifdef AC6VR_SIMULATED_XR
    if(layout && parallelView) view[11]=omitSeat?-3.f:-2.f;
#endif
    view[39]=alert?float(lastCabin%2000000000LL)*1e-9f:ignition.slowly()?-2.f:ignition.powered?-1.f:0.f;
    const bool cold=startup || rebooting;
    const bool off=cut.on && !ignition.powered && alert!=2;     // REBOOT: no power until the starter
    view[48]=alert==2?.035f:off?cut.light():cold?ignition.light:1.f;
    view[49]=ignition.seconds;
    view[50]=cold && !cinema?ride.shown():0.f;
    view[51]=cold?ignition.reveal:1.f;
    view[54]=cinema?0.f:ally.packed();   // IFF OVERRIDE: its lamp, the red field, the push. [58]: the lamps of COM and MUTE, out while the voice of an AC that is down is cut.
    view[58]=alert==2?emergency.radio(lastCabin):1.f;
    for(int k=0;k<Ignition::switches;++k){
        const bool up=ignition.travel[k]>=1;
        const float back=off?cut.back.shows(k,cut.seconds,up):0.f;
        cabinState[12+k]=ignition.travel[k];
        // Down: 0..0.5 is how bright the red lamp is, 1 is green. The same after REBOOT, but the red below 0: before a start every
        // lamp that is not green is red, however dark the cabin.
        cabinState[20+k]=alert==2?emergency.lampOf(k,lastCabin,up):off?back>=1?1.f:-back:startLamp(k,starting());      // not `cold`, which stays set after the power-up
    }
    // The starter cap follows the restart stroke while the AC is down.
    view[55]=alert==2?std::clamp(reboot.press,0.f,1.f):ignition.travel[Ignition::Starter];
    view[59]=starterLight();
    cabinState[41]=levers.side[1].turn(); // cabin[10].y: the right stick about its column
    cabinState[43]=optionPad.packed(!starting() && alert!=2)+(starting() || alert==2?0.f:(tagLit?float(1<<21):0.f)+(detachLit?float(1<<22):0.f));     // cabin[10].w; `cold` stays set after the power-up
    for(int i=0;i<2;++i) cabinState[112+i]=sense.packed(i,!starting() && alert!=2);         // `sense`: its lamps go with those of the option pad
    cabinState[51]=cinema?0.f:optionSay.shade();            // cabin[12].w
    cabinState[56]=voice.mute?view[58]:0.f;                 // cabin[14]: with the current of the lamp of COM
    cabinState[59]=master.angle();                          // cabin[14].w
    cabinState[60]=pitchLever.angle();                      // cabin[15].xy
    cabinState[61]=pitchLever.lamp();
    cabinState[64]=decks.off[0];                            // cabin[16]
    cabinState[65]=decks.off[1];
    cabinState[66]=deckLever.angle();
    cabinState[67]=deckLever.lamp();
    cabinState[114]=!cinema && view[3]>0?glass.amount:0.f;  // sense.zw
    cabinState[115]=displaySwitch.in();
    cabinState[57]=cinema?0.f:panelButtons.travel[PanelButtons::Mute];
    cabinState[58]=cinema?0.f:panelButtons.packed();
    // How far A and B (X and Y) of the hands that hold a stick are pressed: left travel.xy, right lamps.xy.
    for(int k=0;k<2;++k){view[52+k]=poses[0].press[k];view[56+k]=poses[1].press[k];}
    // What the centre display says while the AC is down, and that this start is a restart (panel_reboot.hpp).
    const float progress=std::clamp(std::isfinite(reboot.progress)?reboot.progress:0.f,0.f,1.f);
    // After REBOOT the same words below 0, one further down: -1 is a dark display, 0 the one before an ordinary start.
    cabinState[0]=alert==2?float(rebootWords):off?-1.f-float(rebootWords):revived && rebooting?float(RebootPanel::Restarted):0.f;
    cabinState[1]=alert==2?(reboot.ready?1.f:progress):off?cut.progress():0.f;
    cabinState[2]=alert==2?(reboot.ready?100.f:float(unsigned(progress*100.f))):off?float(unsigned(cut.progress()*100.f)):0.f;
    cabinState[4]=alert==2?emergency.intensity(lastCabin):0.f;
    cabinState[5]=off?std::max(0.f,cut.seconds-LampsBack::first+1.35f):emergency.seconds(lastCabin);   // rebootPanel() comes on at 1.35
    cabinState[6]=eject.travel;
    cabinState[7]=eject.owner>=0?1.f:eject.hover?.5f:0.f;
    const auto seated=Pilot::seated(home,bodysize::scale());
    cabinState[9]=seated.seat.y;
    cabinState[10]=seated.seat.z;
    cabinState[62]=seated.pedals;
    cabinState[108]=awaited?1.f:0.f;
    cabinState[109]=float(purged);
    cabinState[110]=float(int(255*pilot.cup[0]+.5f)+256*int(255*pilot.cup[1]+.5f));
    cabinState[111]=!cinema && seatOnlyCount && seatDepth && exposure?veil.share(seated.seat):0.f;
    cabinState[11]=seat.owner>=0?1.f:seat.hover?.5f:0.f;
    const bool disturbed=alert!=2 && glitch.level>0;
    cabinState[32]=disturbed?glitch.level:0.f;
    cabinState[33]=disturbed?glitch.seconds:0.f;
    cabinState[34]=disturbed?float(glitch.seed):0.f;
    const unsigned coreBefore=seamCore;
    if(cover && cover->core) seamCore=cover->core;
    const unsigned seams=monitorSettings.style(seamCore);
    cabinState[35]=float(seams);
    if(seams!=seamStyle || seamCore!=coreBefore){
        const auto& row=MonitorSeams::rows[seams&31];
        if(seams!=seamStyle) sparks.follow(row);
        // The plate of the warnings stands on the display of this core.
        allyNotice.way=WordPlate::onDisplay(row);
        coopLine.place(allyNotice.way);
        seamStyle=seams;
        headroom::display.store(seams&31,std::memory_order_relaxed); // how far the head can go
        LOGI("Monitor seams: core %u, form %u, style %u",seamCore,row.core,seams);
    }
    if(markerEye==0 && (monitorTurn.ready || monitorTurn.earlier)){
        if(monitorTurn.step(GetTickCount64(),starting()))
            LOGI("Monitor turn: %s tick=%llu",monitorTurn.earlier?"earlier version":"this version",GetTickCount64());
        framecost::variant=!monitorTurn.earlier;
    }
    if(monitorTurn.earlier) cabinState[35]=0; // its style: the same division on every core
    auto& c=eye.cabin;
    auto pos=plus(c.position,eyePoint);
    memcpy(view,&c.right,12);memcpy(view+4,&c.up,12);
    memcpy(view+8,&c.forward,12);memcpy(view+12,&pos,12);
    if(markerEye==0){
        const auto as=[](Vec v){return nightlamp::P3{v.x,v.y,v.z};};
        const auto head=nightlamp::headOf(as(c.right),as(c.up),as(c.forward),as(pos));
        memcpy(cabinState+48,&head,12);
    }
    view[16]=eye.l;view[17]=eye.r;view[18]=eye.u;view[19]=eye.d;
    for(int i=0;i<2;++i){
        auto slope=leverSlope(levers.side[i].lean());
        view[20+i*2]=slope.x;
        view[21+i*2]=slope.y;
        for(int k=0;k<4;++k)
            view[40+i*4+k]=poses[i].actuator[3]>0 ? poses[i].actuator[k] : 0;
        // The index is on the trigger or straight, not both: below 0 it is straight.
        if(poses[i].straight>0 && poses[i].actuator[3]>0) view[40+i*4+2]=-poses[i].straight;
        // A stick that is on a glove goes with it.
        float* const to=cabinState+76+16*i;
        const float shines=markerEye==0?LeverLock::shine(detach.lamp(i),GetTickCount64()):to[11];     // the same for both eyes
        const auto& hand=poses[i].basis;
        const Vec rows[4]{hand.right,hand.up,hand.forward,hand.position};
        for(int k=0;k<4;++k){memcpy(to+4*k,&rows[k],12);to[4*k+3]=0;}
        // A hand that has it takes it all the way (track()); from one that has let go of it, it goes home by itself.
        const float part=detach.side[i].drawn;
        to[3]=(part>0 && (detach.out(i) || levers.side[i].latched)?1.f:part)*(poses[i].visible && hand.usable()?1.f:-1.f);
        to[7]=LeverLock::eased(detach.side[i].jaws);
        to[11]=shines;
    }
    bp.context=this;
    bp.overlay=[](void* ctx,ID3D12GraphicsCommandList* l,D3D12_CPU_DESCRIPTOR_HANDLE rtv,int slot){
        static_cast<Cockpit*>(ctx)->draw(l,rtv,slot);
    };
}
// Once per stereo pair, before the first eye: both eyes see the same light.
void Cockpit::light(ID3D12GraphicsCommandList* l,int slot){
    cabinState[36]=cabinState[37]=cabinState[38]=cabinState[39]=0;
    if(!sceneLight.ready()) return;
    sceneLight.upload(l);
    cabinNear.copy(l);
    if(cinema) return;
    if(markerEye==0) sceneLight.turn(lastCabin);
    if(markerEye==0 && gamePicture.picture && pictureEye)
        sceneLight.take(l,slot,gamePicture.picture,gamePicture.encoded,*pictureEye,lastCabin);
    if(!sceneLight.live()) return;
    cabinState[36]=sceneLight.amount();
    // The centre display shines on what is around it, in the colour that it shows.
    const unsigned alert=damageState();
    const bool tracing=traceSession && ((unsigned(view[7])>>21)&3u);
    const float on=alert==2 || starting() || !gaugeHud?0.f:1.f;
    const float to[3]{on*(alert==1?.17f:tracing?.012f:.022f),on*(alert==1?.013f:tracing?.050f:.036f),on*(alert==1?.008f:tracing?.020f:.044f)};
    const float dt=displayTime && lastCabin>displayTime?float(lastCabin-displayTime)*1e-9f:markerEye?0.f:1.f;
    const float part=1-std::exp(-std::min(dt,1.f)/.12f);
    if(markerEye==0){
        for(int i=0;i<3;++i) displayLight[i]+=(to[i]-displayLight[i])*part;
        displayTime=lastCabin;
    }
    memcpy(cabinState+37,displayLight,12);
}
float Cockpit::starterLight() const {
    const double seconds=double(lastCabin%(600*1000000000LL))*1e-9;
    if(damageState()==2){
        // REBOOT READY and all eight switches up: the starter (SeatRestart). Lit while a restart stroke or request is in progress.
        if(!reboot.active || !reboot.ready) return 0;
        if(reboot.queued || reboot.press>0) return 1;
        if(!ignition.ready()) return 0;
        return Ignition::blink(seconds);
    }
    if(!(startup || deck || cut.on)) return -1;
    return ignition.starterLamp(seconds);
}
static DXGI_FORMAT typelessOf(DXGI_FORMAT f){
    switch(f){
    case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return DXGI_FORMAT_R8G8B8A8_TYPELESS;
    case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return DXGI_FORMAT_B8G8R8A8_TYPELESS;
    case DXGI_FORMAT_R10G10B10A2_UNORM: return DXGI_FORMAT_R10G10B10A2_TYPELESS;
    case DXGI_FORMAT_R16G16B16A16_FLOAT: return DXGI_FORMAT_R16G16B16A16_TYPELESS;
    default: return DXGI_FORMAT_UNKNOWN;
    }
}
bool Cockpit::reserveWorld(){
    if(worldRefused) return false;
    if(!currentWorld) return false;
    const auto desc=currentWorld->GetDesc();
    if(desc.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D || desc.SampleDesc.Count!=1 ||
       desc.DepthOrArraySize!=1 || desc.MipLevels!=1 ||
       (desc.Format!=markerFormat && desc.Format!=typelessOf(markerFormat))) return false;
    if(worldCopy){
        // Never replace a copy that a frame in flight may still sample.
        const auto have=worldCopy->GetDesc();
        if(have.Width!=desc.Width || have.Height!=desc.Height || have.Format!=desc.Format) return false;
    } else {
        D3D12_RESOURCE_DESC copy=desc;
        copy.Alignment=0;
        copy.Layout=D3D12_TEXTURE_LAYOUT_UNKNOWN;
        copy.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET; // the soft outlines draw on it while no picture is kept there
        D3D12_CLEAR_VALUE clear{};
        clear.Format=markerFormat;
        D3D12_HEAP_PROPERTIES local{D3D12_HEAP_TYPE_DEFAULT};
        if(FAILED(device->CreateCommittedResource(&local,D3D12_HEAP_FLAG_NONE,&copy,
                  D3D12_RESOURCE_STATE_COPY_DEST,&clear,IID_PPV_ARGS(&worldCopy)))){
            worldCopy.Reset();
            currentWorld=nullptr;
            worldRefused=true; // once: this is asked for with every picture
            LOGE("Monitor picture copy unavailable");
            return false;
        }
        worldState=D3D12_RESOURCE_STATE_COPY_DEST;
    }
    return true;
}
// `leave`: the part of it that copyGlass() has taken already, and that stays as it is.
bool Cockpit::copyWorld(ID3D12GraphicsCommandList* l,const D3D12_BOX* leave){
    if(!reserveWorld()) return false;
    // The overlay runs with this eye's image bound as the render target.
    D3D12_RESOURCE_BARRIER b[2]{};
    b[0].Transition={currentWorld,0,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE};
    UINT n=1;
    if(worldState!=D3D12_RESOURCE_STATE_COPY_DEST){
        b[1].Transition={worldCopy.Get(),0,worldState,D3D12_RESOURCE_STATE_COPY_DEST};
        n=2;
    }
    l->ResourceBarrier(n,b);
    if(!leave) l->CopyResource(worldCopy.Get(),currentWorld);
    else{
        const auto s=currentWorld->GetDesc();
        const UINT wide=UINT(s.Width),high=s.Height;
        copyPart(l,{0,0,0,wide,leave->top,1});copyPart(l,{0,leave->bottom,0,wide,high,1});
        copyPart(l,{0,leave->top,0,leave->left,leave->bottom,1});copyPart(l,{leave->right,leave->top,0,wide,leave->bottom,1});
    }
    std::swap(b[0].Transition.StateBefore,b[0].Transition.StateAfter);
    b[1].Transition={worldCopy.Get(),0,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
    l->ResourceBarrier(2,b);
    worldState=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    return true;
}
void Cockpit::copyPart(ID3D12GraphicsCommandList* l,const D3D12_BOX& part){
    if(part.left>=part.right || part.top>=part.bottom) return;
    D3D12_TEXTURE_COPY_LOCATION from{},to{};
    from.pResource=currentWorld;to.pResource=worldCopy.Get();
    from.Type=to.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    l->CopyTextureRegion(&to,part.left,part.top,0,&from,&part);
}
// SEE-THROUGH (display_switch.hpp): what this eye has of the outside where the centre display stands. The display shows it at the same
// place, so it is as far off as the outside is. Nothing else of the picture is copied.
std::optional<D3D12_BOX> Cockpit::copyGlass(ID3D12GraphicsCommandList* l){
    if(!(cabinState[114]>0) || cinema || starting() || damageState()==2 || !reserveWorld()) return {};
    const auto s=currentWorld->GetDesc();
    const float lens[4]{view[16],view[17],view[18],view[19]};
    const auto at=[&](int i){return Vec{view[i],view[i+1],view[i+2]};};
    const auto p=DisplayGlass::place(displayAt,at(12),at(0),at(4),at(8),lens,long(s.Width),long(s.Height));
    if(p[0]>=p[2] || p[1]>=p[3]) return {};     // it is not in this picture
    const D3D12_BOX part{UINT(p[0]),UINT(p[1]),0,UINT(p[2]),UINT(p[3]),1};
    D3D12_RESOURCE_BARRIER b[2]{};
    b[0].Transition={currentWorld,0,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE};
    UINT n=1;
    if(worldState!=D3D12_RESOURCE_STATE_COPY_DEST) b[n++].Transition={worldCopy.Get(),0,worldState,D3D12_RESOURCE_STATE_COPY_DEST};
    l->ResourceBarrier(n,b);
    copyPart(l,part);
    std::swap(b[0].Transition.StateBefore,b[0].Transition.StateAfter);
    b[1].Transition={worldCopy.Get(),0,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
    l->ResourceBarrier(2,b);
    worldState=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    return part;
}
// A part of the own AC goes or comes (part_fade.hpp). First of all in the picture: markers and the monitor lie over it.
void Cockpit::fadeParts(ID3D12GraphicsCommandList* l,D3D12_CPU_DESCRIPTOR_HANDLE rtv,int slot){
    const auto now=GetTickCount64();
    if(const auto cue=partfade::fade().cue();cue.serial!=fadeTold){
        fadeTold=cue.serial;
        LOGI("Own parts: band %u, parts %u %s, %u so far without one",cue.serial,cue.parts,cue.leaving?"go":"come",partfade::fade().plain());
    }
    partFade.idle(now);
    // A dark monitor shows no band: the parts change without one then.
    if(cinema || !(fadeStep.keep || fadeStep.draw) || !currentWorld || !pictureEye || starting() || damageState()==2) return;
    const PartFadePass::Picture picture{currentWorld,scenedepth::store.ready(device),scenedepth::store.lens(),
                                        scenedepth::store.columns(),scenedepth::store.rows(),pictureEye};
    if(fadeStep.keep){
        if(partFade.keep(device,l,markerEye,picture,now)) partfade::fade().kept(markerEye);
        return;
    }
    // What comes is torn as well: that needs the picture it is in.
    ID3D12Resource* const copied=!fadeStep.leaving && copyWorld(l)?worldCopy.Get():nullptr;
    partFade.draw(device,l,rtv,slot,markerEye,fadeStep,picture,copied,view[15]<.5f,now);
}
void Cockpit::gloveConstants(float* to,int i) const {
    const auto& hand=poses[i];
    const auto& b=hand.basis;
    const float size=bodysize::scale();
    const Vec right=scale(b.right,size),up=scale(b.up,size),forward=scale(b.forward,size);
    memcpy(to,&right,12);to[3]=i?-1.f:1.f;
    memcpy(to+4,&up,12);to[7]=hand.index;
    memcpy(to+8,&forward,12);to[11]=hand.grip;
    memcpy(to+12,&b.position,12);to[15]=pilot.fold[i]<0?1-pilot.fold[i]:pilot.fold[i];
}
// The crack of a spark, from the gap it flies out of. Once for both eyes.
static void hearSparks(const SparkFx& fx,const float (&view)[60],std::int64_t now,unsigned& heard){
    auto& player=spark::player();
    const int crack=viewmode::cockpit()?spark::chosen():0;                  // the game's own view has no cabin
    auto& own=ownsound::table();
    if(viewmode::cockpit() && own.frame()) LOGI("Own table of sounds: %s%s",own.why().c_str(),own.ready()?"":"; the game's own numbers are played");
    const spark::Head head{{view[0],view[1],view[2]},{view[4],view[5],view[6]},{view[8],view[9],view[10]},{view[12],view[13],view[14]}};
    static unsigned ended;
    if(const auto e=player.frame(now,viewmode::cockpit(),head);e.what==spark::Player::Said::Ended){
        own.ended(e.event,e.ms);
        if(ended<24 && ++ended) LOGI("Spark sound: ended event=%u playing=%u ms=%lld",e.event,e.playing,static_cast<long long>(e.ms));
    }
    if(fx.cracks()==heard) return;
    heard=fx.cracks();
    const auto& cue=fx.latest();
    if(now<cue.nowNs || now-cue.nowNs>150'000'000) return;                   // too late to belong to the light
    auto s=player.crack(cue,head,crack,own.ready());
    if(s.what==spark::Player::Said::Resting) return;
    if(s.lost){own.lost();s=player.crack(cue,head,crack);}
    static unsigned told;
    if(told<24 && ++told) LOGI("Spark sound: %s event=%u playing=%u gain=%.2f way=%.2f,%.2f,%.2f ears=%.2f,%.2f,%.2f",
        s.what==spark::Player::Said::Started?"started":s.what==spark::Player::Said::Silent?"off":s.what==spark::Player::Said::NoEngine?"no sound engine":
        s.what==spark::Player::Said::NoPlace?"no listener":"refused",s.event,s.playing,s.gain,s.way.x,s.way.y,s.way.z,s.ears.ahead.x,s.ears.ahead.y,s.ears.ahead.z);
}
// By the short way, heard when the push is seen (click_sound.hpp). False: it is for the game's engine.
static bool clickAtOnce(int hand,const spark::Vec& at,const spark::Head& head,int which,float loud,soundgate::Kind kind){
    static const auto engine=boot::Engine::of(GetModuleHandleW(nullptr));
    if(!clicksound::desk.ready(which-1) || !engine.usable() || !engine.initialized()) return false;
    const float x=at.x-head.at.x,y=at.y-head.at.y,z=at.z-head.at.z,reach=std::sqrt(x*x+y*y+z*z);
    if(!(reach>.05f && reach<5)) return false;
    // The settings of the game, and the lever of the panel, count for it as for all its sounds. In the pause none of this kind is heard.
    loud*=clicksound::gain(which-1)*mastervolume::gain();
    for(const auto id:boot::kVolumes){
        const float v=engine.whole(id,-1);
        if(v<0) return false;
        loud*=v;
    }
    if(engine.whole(boot::kPause,0)>0) return true;
    const auto side=clicksound::sides((x*head.right.x+y*head.right.y+z*head.right.z)/reach);
    return clicksound::desk.play(which-1,hand,{side.left*loud,side.right*loud},picture::clock(),picture::seen,kind)!=0;
}
// What a hand has just worked, from where it stands. Once for both eyes, in the frame of the push.
static void clickSwitches(const SwitchFeel& feel,const float (&view)[60],std::int64_t now,unsigned (&heard)[2],unsigned (&heardUp)[2]){
    const spark::Head head{{view[0],view[1],view[2]},{view[4],view[5],view[6]},{view[8],view[9],view[10]},{view[12],view[13],view[14]}};
    static unsigned timed;
    for(clicksound::Desk::Heard h;clicksound::desk.last(h);)
        if(h.due && timed<200 && ++timed) LOGI("Switch sound heard: %.1f ms after the picture",double(h.at-h.due)/1e6);
    for(int i=0;i<2;++i){
        const auto& c=feel.click[i];
        if(c.serial==heard[i]) continue;
        heard[i]=c.serial;
        if(now<c.at || now-c.at>150'000'000 || !viewmode::cockpit()) continue;
        auto& own=ownsound::table();
        const int which=spark::clickChosen()==spark::kClickFirst && fingerfeel::now().sound?fingerfeel::now().sound:spark::clickChosen();
        const float loud=c.loud*(c.big?1.25f:c.faint?.35f:1.f);
        const bool atOnce=clickAtOnce(i,{c.x,c.y,c.z},head,which,loud,c.faint?soundgate::Kind::Wheel:soundgate::Kind::Switch);
        const auto s=atOnce?spark::Player::Said{spark::Player::Said::Started,ownsound::id('e',ownsound::Click+which-1)}:
            own.ready()?spark::player().click(now,i,{c.x,c.y,c.z},head,which,loud,c.faint?soundgate::Kind::Wheel:soundgate::Kind::Switch):spark::Player::Said{spark::Player::Said::NoEngine};
        if(s.lost) own.lost();
        static unsigned told,ribs;
        if(c.faint?ribs<20 && ++ribs:told<200 && ++told) LOGI(c.faint?"Wheel sound: %s hand=%d event=%u playing=%u at=%.3f,%.3f,%.3f way=%.2f,%.2f,%.2f":
            "Switch sound: %s hand=%d event=%u playing=%u at=%.3f,%.3f,%.3f way=%.2f,%.2f,%.2f",
            s.what==spark::Player::Said::Started?"started":s.what==spark::Player::Said::Silent?"off":s.what==spark::Player::Said::NoEngine?"no table of our own":
            s.what==spark::Player::Said::NoPlace?"no listener":"refused",i,s.event,s.playing,c.x,c.y,c.z,s.way.x,s.way.y,s.way.z);
    }
    // And the quiet one of a button that comes up again.
    for(int i=0;i<2;++i){
        const auto& c=feel.undo[i];
        if(c.serial==heardUp[i]) continue;
        heardUp[i]=c.serial;
        if(now<c.at || now-c.at>150'000'000 || !viewmode::cockpit() || clickAtOnce(i,{c.x,c.y,c.z},head,spark::clickChosen(),fingerfeel::upLoud,soundgate::Kind::Up) ||
           !ownsound::table().ready()) continue;
        spark::player().click(now,i,{c.x,c.y,c.z},head,spark::clickChosen(),fingerfeel::upLoud,soundgate::Kind::Up);
    }
}
void Cockpit::draw(ID3D12GraphicsCommandList* l,D3D12_CPU_DESCRIPTOR_HANDLE rtv,int slot){
    if(!moves.empty()){
        for(auto& m:moves){
            l->CopyResource(m.to.Get(),m.from.Get());
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Transition={m.to.Get(),0,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER};
            l->ResourceBarrier(1,&barrier);
            mesh(m.mesh)=m.to;
        }
        moved=std::move(moves); // the sources stay: the GPU still has to read them
        moves.clear();
    }
    if(!uploaded){
        for(auto& m:maps){
            for(UINT i=0;i<m.count;++i){
                D3D12_TEXTURE_COPY_LOCATION src{},dst{};
                src.pResource=m.upload.Get();src.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                src.PlacedFootprint=m.levels[i];
                dst.pResource=m.texture.Get();dst.SubresourceIndex=i;
                l->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
            }
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Transition={m.texture.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
            l->ResourceBarrier(1,&barrier);
        }
        fabric.copy(l);
        uploaded=true;
    }
    stick.copy(l);
    fabric.trim();
    if(sharp && mapAge<=60 && ++mapAge>60) for(auto& m:maps) m.upload.Reset(); // the copy is long done
    if(!cinema && allyView.warning){
        allyNotice.want(allyView.name);
        allyNotice.copy(l,slot);
    }
    coopLine.copy(l,slot);
    optionSay.copy(l,slot);
    framecost::mark(l,framecost::Gpu::warp); // the game's picture is in place: AC6VR_FRAME_COST
    light(l,slot);
    framecost::mark(l,framecost::Gpu::light);
    fadeParts(l,rtv,slot);
    // Render spatial HUD after the world warp and before the cabin conceals
    // it. The cabin pass below rebinds all of its own pipeline and root state.
    if(!cinema && !starting() && damageState()!=2)
        markers.draw(device,l,rtv,slot,markerEye,currentHud);
    // What SEE-THROUGH shows, in this very picture of this eye: with the marks on the enemies, or they would be lost behind the display. Before the
    // game's own board (onDisplay): its subtitles and messages would lie across the readouts.
    const auto shows=copyGlass(l);
    if(onDisplay.call && !cinema && !starting() && damageState()!=2)
        onDisplay.call(onDisplay.context,l,rtv,slot,monitorTurn.earlier?0u:seamStyle&31u);
    framecost::mark(l,framecost::Gpu::markers);
    // Copy the world before the monitor pass hides it: for the emergency
    // camera, and while a hit disturbs the picture. The memory is taken with
    // the first picture, not at the first hit.
    if(!cinema && exposure) reserveWorld();
    const bool down=!cinema && exposure && view[11]>1.5f && boot.wreckReady();
    const bool feed=!cinema && exposure && !starting() && !down &&
                    cabinState[damageState()==2?4:32]>0 && copyWorld(l,shows?&*shows:nullptr);
    // Match a brief loss of the outside picture to a real monitor effect
    // or a failed scene copy, even between two report screenshots.
    if(!markerEye){
        const unsigned mode=down?3u:cinema || !exposure || starting() || cabinState[32]<=0?0u:feed?1u:2u;
        static unsigned was=0,lines=0;
        if(mode!=was && lines<2048){
            was=mode;
            ++lines;
            LOGI("Monitor state: %s at %lld, disturbance=%.3f age=%.3f phase=%u",
                 mode==3?"wreck":mode==2?"no copy":mode?"hit":"clear",lastCabin,cabinState[32],cabinState[33],unsigned(emergency.phase));
        }
    }
    const bool spare=down && emergency.pictured(lastCabin) && copyWorld(l) &&
                     boot.spread(device,l,worldCopy.Get(),markerFormat,view[15]<.5f);
    // The monitor comes up. The picture of the game is not to be seen in its first second.
    const bool coming=!cinema && starting() && ignition.powered && damageState()!=2 && boot.ready();
    const bool seen=coming && ignition.seconds>=.95f && copyWorld(l) &&
                    boot.spread(device,l,worldCopy.Get(),markerFormat,view[15]<.5f);
    framecost::mark(l,framecost::Gpu::world);
    // The cabin occludes the world, but has its own depth. The XR HUD comes last.
    auto* const cabinPass=(monitorTurn.earlier?earlier[0]:pipeline).Get();
    // While the AC runs: the short shaders, each as soon as the compiler is done with it.
    const bool runs=!cinema && !monitorTurn.earlier && CabinShort::runs(view);
    // Before the start, with the emergency lamp on (`dark` below): the same.
    const bool sleeps=!cinema && !monitorTurn.earlier && nightLamp.ready() && !(rebooting && ignition.powered) && CabinShort::sleeps(view);
    const auto brisk=[&](CabinShort::Kind k,ID3D12PipelineState* whole){
        const bool fits=k==CabinShort::suit?suitCloth:k!=CabinShort::shell || ownParts;
        auto* const own=(runs || sleeps) && fits?brief.ready(CabinShort::Kind(k+(sleeps?CabinShort::things:0))):nullptr;
        return own?own:whole;
    };
    auto ds=dsv->GetCPUDescriptorHandleForHeapStart();
    auto* const cabinDepth=depthOf(int(markerEye));
    if(cabinDepth==depthRight.Get() && depthRight) ds.ptr+=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    depthAt[markerEye&1]=lastCabin;
    l->ClearDepthStencilView(ds,D3D12_CLEAR_FLAG_DEPTH,1,0,0,nullptr);
    l->OMSetRenderTargets(1,&rtv,FALSE,&ds);
    l->SetPipelineState(cabinPass);
    l->SetGraphicsRootSignature(signature.Get());
    ID3D12DescriptorHeap* heaps[]={srv.Get()};
    l->SetDescriptorHeaps(1,heaps);
    l->SetGraphicsRoot32BitConstants(0,60,view,0);
    auto fourth=srv->GetCPUDescriptorHandleForHeapStart();
    fourth.ptr+=(slot*tableSize+3)*increment;
#ifdef AC6VR_PANEL_LAYERS_TEST
    // The command atlas already arrived in PIXEL_SHADER_RESOURCE state.
    auto* surface=commandPanel.retain(unsigned(slot));
    device->CreateShaderResourceView(surface?surface:maps[2].texture.Get(),nullptr,fourth);
#else
    device->CreateShaderResourceView(gaugeHud?gaugeHud:maps[2].texture.Get(),nullptr,fourth);
#endif
    // t5: this eye's world image for the emergency camera, else a null view.
    auto sixth=srv->GetCPUDescriptorHandleForHeapStart();
    sixth.ptr+=(slot*tableSize+5)*increment;
    D3D12_SHADER_RESOURCE_VIEW_DESC flat{};
    flat.Format=markerFormat;
    flat.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
    flat.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    flat.Texture2D.MipLevels=1;
    device->CreateShaderResourceView(feed || shows?worldCopy.Get():nullptr,&flat,sixth);
    if(!shows) cabinState[114]=0;
    auto table=srv->GetGPUDescriptorHandleForHeapStart();
    table.ptr+=slot*tableSize*increment;
    l->SetGraphicsRootDescriptorTable(1,table);
    // The blitter waits on the fence for this slot before calling draw.
    UINT offsetJoints=UINT(slot)*paletteSize;
    bool drawPilot=!cinema && showPilot && hasPilot();
    cabinState[8]=feed?1.f:0.f;
    // Before the power is on the emergency lamp is the light of the cabin (cabin[0].w). A restart after a stop has its own.
    const bool dark=nightLamp.ready() && !cinema && view[11]<.5f && view[48]<1 && !(rebooting && ignition.powered && !cut.on);
    // An AC that is down has it again, once its emergency supply is on, and weaker.
    const float supply=nightLamp.ready() && !cinema && view[11]>1.5f?emergency.supply(lastCabin)*EmergencyCamera::lamp:0.f;
    cabinState[3]=dark?NightLamp::level(lastCabin):supply;
    sparks.air=view[11]>1.5f?.0015f:.03f;                                    // smoke is seen by the light that there is
    if(cinema) spark::player().hush();
    else{
        hearSparks(sparks,view,lastCabin,heardCracks);
        clickSwitches(feel,view,lastCabin,heardClicks,heardUps);
    }
    // With the alert on the monitor, and gone with it.
    if(const auto s=allysound::player().frame(GetTickCount64(),allyView.warning,!cinema && allyStand.open && viewmode::cockpit(),allysound::plan(ownsound::table().ready()));
       s.what!=allysound::Player::Said::Nothing){
        if(s.what==allysound::Player::Said::Ended) ownsound::table().ended(s.event,static_cast<int64_t>(s.ms));
        if(s.what==allysound::Player::Said::Refused && s.event==ownsound::id('e',ownsound::Alarm)) ownsound::table().lost();
        LOGI("Friendly protection sound: %s cue=%zu event=%u playing=%u ms=%llu",s.what==allysound::Player::Said::Ended?"ended":s.what==allysound::Player::Said::Started?"started":s.what==allysound::Player::Said::Hushed?"hushed":
            s.what==allysound::Player::Said::Late?"too late":s.what==allysound::Player::Said::Refused?"refused":"no sound engine",s.cue,s.event,s.playing,static_cast<unsigned long long>(s.ms));
    }
    // The noise over a part of the own AC that is put away or comes back.
    if(const auto s=hidesound::player().frame(GetTickCount64(),partfade::fade().cue().serial,hidesound::chosen(),ownsound::table().ready());
       s.what!=hidesound::Player::Said::Nothing){
        if(s.what==hidesound::Player::Said::Ended) ownsound::table().ended(s.event,static_cast<int64_t>(s.ms));
        if(s.what==hidesound::Player::Said::Refused && ownsound::table().ready()) ownsound::table().lost();
        LOGI("Own parts sound: %s event=%u playing=%u ms=%llu",s.what==hidesound::Player::Said::Ended?"ended":s.what==hidesound::Player::Said::Started?"started":
            s.what==hidesound::Player::Said::Refused?"refused":"no sound engine",s.event,s.playing,static_cast<unsigned long long>(s.ms));
    }
    const auto flash=cinema?SparkFx::Lamp{}:sparks.lamp(lastCabin);
    cabinState[28]=flash.pos.x;cabinState[29]=flash.pos.y;cabinState[30]=flash.pos.z;cabinState[31]=flash.power;
    {
        D3D12_RANGE empty{};
        void* mapped=nullptr;
        if(SUCCEEDED(joints->Map(0,&empty,&mapped))){
            auto* base=static_cast<char*>(mapped)+offsetJoints;
            if(drawPilot) suitPalette(pilot,reinterpret_cast<float*>(base));
            memcpy(base+suitBytes,cabinState,cabinBytes);
            D3D12_RANGE written{offsetJoints+(drawPilot?0:suitBytes),offsetJoints+suitBytes+cabinBytes};
            joints->Unmap(0,&written);
        } else drawPilot=false;
    }
    if(cabinState[111]>0 && cabinState[111]<1){
        // The same once more, but for the pass that draws what the others leave out.
        D3D12_RANGE empty{};
        void* mapped=nullptr;
        if(SUCCEEDED(joints->Map(0,&empty,&mapped))){
            const UINT at=thinPalette+offsetJoints+suitBytes;
            const float share=-cabinState[111];
            memcpy(static_cast<char*>(mapped)+at,cabinState,cabinBytes);
            memcpy(static_cast<char*>(mapped)+at+111*sizeof(float),&share,sizeof(share));
            const D3D12_RANGE written{at,at+cabinBytes};
            joints->Unmap(0,&written);
        }
    }
    l->SetGraphicsRootConstantBufferView(2,joints->GetGPUVirtualAddress()+offsetJoints);
#ifndef AC6VR_PANEL_LAYERS_TEST
    if(!cinema && !ride.on && !covered && !pageHold.step(menuUp,lastCabin) && !inputPaused && !starting() && damageState()!=2 && markerEye==0) kept.take(device,l,currentHud,lastCabin);
    D3D12_RESOURCE_BARRIER change{};
    if(currentHud){
        change.Transition={currentHud,0,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
        l->ResourceBarrier(1,&change);
    }
#endif
    D3D12_VERTEX_BUFFER_VIEW vb{vertices->GetGPUVirtualAddress(),count*stride,stride};
    l->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    if(dark || supply>0){
        // What the lamp sees decides the shadows: of the cabin with its moving parts, of the body and of the hands.
        nightLamp.see(l,view,markerEye==0,[&](const float* own){
            l->IASetVertexBuffers(0,1,&vb);
            l->DrawInstanced(shellCount,1,0,0);
            stick.draw(l);
            if(drawPilot){
                D3D12_VERTEX_BUFFER_VIEW sv{suit->GetGPUVirtualAddress(),suitCount*stride,stride};
                l->IASetVertexBuffers(0,1,&sv);
                l->DrawInstanced(suitCount,1,0,0);
            }
            if(gloveCount && !(drawPilot && pilot.nativeHands)) for(int i=0;i<2;++i){
                if(!poses[i].visible) continue;
                float hand[16];
                memcpy(hand,own+24,sizeof(hand));
                gloveConstants(hand,i);
                l->SetGraphicsRoot32BitConstants(0,16,hand,24);
                D3D12_VERTEX_BUFFER_VIEW gv{glove->GetGPUVirtualAddress()+(poses[i].actuator[3]>0?gloveCount*stride:0),gloveCount*stride,stride};
                l->IASetVertexBuffers(0,1,&gv);
                const Vec v=pilot.assist[i];
                const bool guided=dot(v,v)>0;
                const float pad[4]{v.x,v.y,v.z,pilot.assistThumb[i]?-2.f:-1.f};
                if(guided) l->SetGraphicsRoot32BitConstants(0,4,pad,44-i*4);
                l->DrawInstanced(gloveCount,1,0,0);
                if(guided) l->SetGraphicsRoot32BitConstants(0,4,own+44-i*4,44-i*4);
            }
        });
        const auto s=(currentWorld?currentWorld:cabinDepth)->GetDesc();
        const D3D12_VIEWPORT port{0,0,float(s.Width),float(s.Height),0,1};
        const D3D12_RECT all{0,0,LONG(s.Width),LONG(s.Height)};
        l->RSSetViewports(1,&port);l->RSSetScissorRects(1,&all);
        l->OMSetRenderTargets(1,&rtv,FALSE,&ds);
        l->SetPipelineState(cabinPass);
        l->SetGraphicsRoot32BitConstants(0,60,view,0);
    }
    // The full-screen picture: the monitor with its seams, the power coming up, the mask of a film. It comes behind the
    // pilot and the cabin, whose depth spares it (and the cabin behind the pilot) the pixels that nobody would see.
    const auto screen=[&]{
#ifdef AC6VR_SIMULATED_XR
        if(layout) return false;
#endif
        if(!exposure) return false;
        if(coming || down){
            const auto phase=emergency.phase;
            if(!markerEye) shutdownBackdrop=emergency.shareBackdrop(down);
            using Phase=EmergencyCamera::Phase;
            // The preview of a stop has no phases: it is simply dark.
            if(down) boot.wreck(l,view,{phase==Phase::Camera?2.f:phase==Phase::Reboot?3.f:1.f,phase==Phase::Normal?60.f:emergency.seconds(lastCabin),
                                        emergency.running(lastCabin),emergency.cameraRan,cabinState+28},spare,cabinState[35],cabinState+40);
            else boot.draw(l,view,ignition.seconds,seen,cabinState[35],cabinState+40);
            l->SetPipelineState(cabinPass);
            l->SetGraphicsRootSignature(signature.Get());
            l->SetDescriptorHeaps(1,heaps);
            l->SetGraphicsRoot32BitConstants(0,60,view,0);
            l->SetGraphicsRootDescriptorTable(1,table);
            l->SetGraphicsRootConstantBufferView(2,joints->GetGPUVirtualAddress()+offsetJoints);
            framecost::mark(l,framecost::Gpu::monitor);
            return true;
        }
        D3D12_VERTEX_BUFFER_VIEW sv{fullscreen->GetGPUVirtualAddress(),3*stride,stride};
        l->IASetVertexBuffers(0,1,&sv);
        l->SetPipelineState(brisk(CabinShort::monitor,(monitorTurn.earlier?earlier[1]:exposure).Get()));
        l->DrawInstanced(3,1,0,0);
        if(!markerEye) outsideHidden=!cinema && !monitorTurn.earlier && darkeye::black(view,ignition.powered);
        framecost::mark(l,framecost::Gpu::monitor);
        if(!cinema) l->SetPipelineState(cabinPass);
        return true;
    };
    const auto body=[&]{
        if(drawPilot){
            D3D12_VERTEX_BUFFER_VIEW sv{suit->GetGPUVirtualAddress(),suitCount*stride,stride};
            l->IASetVertexBuffers(0,1,&sv);
            l->SetPipelineState(brisk(CabinShort::suit,cabinPass));
            l->DrawInstanced(suitCount,1,0,0);
            l->SetPipelineState(cabinPass);
        }
        framecost::mark(l,framecost::Gpu::pilot);
    };
    const auto shell=[&]{
        auto* const panels=brisk(CabinShort::shell,cabinPass);
        // Its depth alone, and then the shader for what is seen of it (cabin_short.hpp).
        auto* const depthFirst=panels!=cabinPass?brief.first(sleeps):nullptr;
#ifdef AC6VR_SIMULATED_XR
        if(!hideCabin)
#endif
        for(int pass=depthFirst?0:1;pass<2;++pass){
            l->IASetVertexBuffers(0,1,&vb);
            l->SetPipelineState(pass?panels:depthFirst);
            l->DrawInstanced(socketsVisible()?count:shellCount,1,0,0);
            nightLamp.draw(l);
            if(stick.ready()){
                auto own=srv->GetGPUDescriptorHandleForHeapStart();
                own.ptr+=UINT64(3*tableSize)*increment;
                l->SetGraphicsRootDescriptorTable(1,own);
                stick.draw(l);
                l->SetGraphicsRootDescriptorTable(1,table);
            }
        }
        l->SetPipelineState(cabinPass);
        framecost::mark(l,framecost::Gpu::cabin);
    };
    if(cinema && screen()) return;
    if(quick && !cinema){body();shell();screen();}
    else{ // as it was until 41t
        if(!cinema) screen();
        shell();body();
    }
    float asPanels[16];     // the hands take the place of what the panels had there
    memcpy(asPanels,view+24,sizeof(asPanels));
    if(gloveCount && !(drawPilot && pilot.nativeHands)) for(int i=0;i<2;++i){
        const auto& hand=poses[i];
        if(!hand.visible) continue;
        gloveConstants(view+24,i);
        l->SetGraphicsRoot32BitConstants(0,16,view+24,24);
        UINT offset=hand.actuator[3]>0 ? gloveCount*stride : 0;
        D3D12_VERTEX_BUFFER_VIEW gv{glove->GetGPUVirtualAddress()+offset,gloveCount*stride,stride};
        l->IASetVertexBuffers(0,1,&gv);
        const Vec v=pilot.assist[i];
        const bool guided=dot(v,v)>0;
        const float pad[4]{v.x,v.y,v.z,pilot.assistThumb[i]?-2.f:-1.f};
        if(guided) l->SetGraphicsRoot32BitConstants(0,4,pad,44-i*4);
        l->DrawInstanced(gloveCount,1,0,0);
        if(guided) l->SetGraphicsRoot32BitConstants(0,4,view+44-i*4,44-i*4);
    }
    framecost::mark(l,framecost::Gpu::pilot);
    if(seatOnlyCount && cabinState[111]>0 && cabinState[111]<1 && !cinema){
        // The back of the seat close to the eyes of a pilot who looks level (seat_veil.hpp), over all that has been drawn. Its depth first: one layer of it shows.
        auto* const thin=runs || sleeps?brief.thin(sleeps):nullptr;
        const D3D12_VERTEX_BUFFER_VIEW sv{seatOnly->GetGPUVirtualAddress(),seatOnlyCount*stride,stride};
        l->SetGraphicsRootConstantBufferView(2,joints->GetGPUVirtualAddress()+thinPalette+offsetJoints);
        l->SetGraphicsRoot32BitConstants(0,60,view,0);
        l->SetGraphicsRoot32BitConstants(0,16,asPanels,24);
        l->IASetVertexBuffers(0,1,&sv);
        for(auto* const state:{seatDepth.Get(),thin?thin:exposure.Get()}){
            l->SetPipelineState(state);
            l->DrawInstanced(seatOnlyCount,1,0,0);
        }
        l->SetGraphicsRootConstantBufferView(2,joints->GetGPUVirtualAddress()+offsetJoints);
        l->SetPipelineState(cabinPass);
        framecost::mark(l,framecost::Gpu::cabin);
    }
    // Soft outlines of the finished cabin. The sparks and the film mask are not its business.
    // Where the game's light or the emergency lamp falls on the cabin: after a stop every pixel is as it was.
    // The picture they are made on has one size: with eyes of two sizes neither gets soft outlines. Decided by the first eye for both.
    if(currentWorld){
        const auto s=currentWorld->GetDesc();
        eyeSize[markerEye]=s.Width<<32|s.Height;
        if(markerEye==0) eyesAlike=!eyeSize[1] || eyeSize[0]==eyeSize[1];
    }
    if(edges.ready() && !cinema && eyesAlike && (dark || cabinState[36]>0 && view[51]>0) && view[11]<1.5f && reserveWorld() &&
       (edges.direct(currentWorld,worldCopy.Get(),markerFormat) || copyWorld(l))){
        if(edges.direct(currentWorld,worldCopy.Get(),markerFormat)) edges.lay(l,slot,rtv,currentWorld,worldCopy.Get(),worldState,markerFormat,cabinDepth,view[15]<.5f);
        else edges.draw(l,slot,rtv,worldCopy.Get(),markerFormat,cabinDepth,view[15]<.5f);
        l->OMSetRenderTargets(1,&rtv,FALSE,&ds);
        framecost::mark(l,framecost::Gpu::light);
    }
    // On the glass of the centre display, behind hands and sticks.
    if(!cinema && !starting() && damageState()!=2) optionSay.draw(l,view);
    // Last: the sparks bind their own pipeline and heap over the cabin's depth.
    sparkPass.draw(l,slot,view,sparks,lastCabin);
    // The alert of the other side stands on the front monitor, behind hands and sticks.
    if(!cinema && allyStand.open && !coopLine.stands())
        allyNotice.draw(l,view,allyStand.age,allyView.left,allyNotice.shows(allyView.name));     // never with the name of the one before
    coopLine.draw(l,view);     // in its place, whatever the cabin is doing
    framecost::mark(l,framecost::Gpu::sparks);
#ifndef AC6VR_PANEL_LAYERS_TEST
    if(currentHud){
        std::swap(change.Transition.StateBefore,change.Transition.StateAfter);
        l->ResourceBarrier(1,&change);
    }
#endif
}
}
