#pragma once

namespace ac6 {
// Prepend to the cockpit shader. Use normalized Ignition::travel (not metres).
// Behind the starter button bootDisplay takes over (boot_picture.hpp). The panel emits linear RGB even with cabin lights off.
inline constexpr char startupPanelShader[]=R"hlsl(
// Coordinates are in hundredths of cap height, +Y down. Each primitive is
// either a centreline segment (x0,y0,x1,y1), or, for negative X, a quarter
// circle (-cx,cy,signed radius X,signed radius Y). Round joins and tangent
// arcs keep the long flat shoulders of the AP and BOOST ON lettering.
static const int4 panelPaths[66]={
    // S
    int4(-88,23,15,-15),
    int4(88,8,29,8),
    int4(-29,29,-21,-21),
    int4(-29,29,-21,21),
    int4(29,50,83,50),
    int4(-83,71,21,-21),
    int4(-83,71,21,21),
    int4(83,92,24,92),
    int4(-24,77,-15,15),
    // T
    int4(8,8,104,8),
    int4(56,8,56,92),
    // A
    int4(8,92,48,8),
    int4(48,8,64,8),
    int4(64,8,104,92),
    int4(24,65,88,65),
    // N
    int4(8,92,8,8),
    int4(8,8,15,8),
    int4(15,8,97,92),
    int4(97,92,104,92),
    int4(104,92,104,8),
    // D
    int4(8,8,8,92),
    int4(8,8,74,8),
    int4(-74,38,30,-30),
    int4(104,38,104,62),
    int4(-74,62,30,30),
    int4(74,92,8,92),
    // B
    int4(8,8,8,92),
    int4(8,8,79,8),
    int4(-79,29,21,-21),
    int4(-79,29,21,21),
    int4(8,50,83,50),
    int4(-83,71,21,-21),
    int4(-83,71,21,21),
    int4(83,92,8,92),
    // Y
    int4(8,8,56,56),
    int4(104,8,56,56),
    int4(56,56,56,92),
    // R
    int4(8,8,8,92),
    int4(8,8,81,8),
    int4(-81,31,23,-23),
    int4(104,31,104,33),
    int4(-81,33,23,23),
    int4(81,56,8,56),
    int4(73,56,104,92),
    // E
    int4(8,8,8,92),
    int4(8,8,104,8),
    int4(8,49,98,49),
    int4(8,92,104,92),
    // O
    int4(-34,34,-26,-26),
    int4(34,8,78,8),
    int4(-78,34,26,-26),
    int4(104,34,104,66),
    int4(-78,66,26,26),
    int4(78,92,34,92),
    int4(-34,66,-26,26),
    int4(8,66,8,34),
    // L
    int4(8,8,8,92),
    int4(8,92,104,92),
    // I
    int4(8,8,8,92),
    // C
    int4(-82,30,22,-22),
    int4(82,8,34,8),
    int4(-34,34,-26,-26),
    int4(8,34,8,66),
    int4(-34,66,-26,26),
    int4(34,92,82,92),
    int4(-82,70,22,22)
};
// S T A N D B Y R E O L I C and one end offset.
static const uint panelOffsets[14]={0,9,11,15,20,26,34,37,44,48,56,58,59,66};
static const uint panelLetters[23]={
    0,1,2,3,4,5,6, // STANDBY
    7,8,2,4,6, // READY
    9,3,10,11,3,8, // ONLINE
    2,12,0, // ACS
    8,3 // EN
};

float panelDistance(float2 p,float4 path){
    if(path.x<0){
        float2 q=(p-float2(-path.x,path.y))*sign(path.zw);
        float radius=abs(path.z);
        if(min(q.x,q.y)>=0) return abs(length(q)-radius);
        return length(q-(q.x>q.y?float2(radius,0):float2(0,radius)));
    }
    float2 d=path.zw-path.xy;
    float2 v=p-path.xy;
    return length(v-d*saturate(dot(v,d)/dot(d,d)));
}

// The I in ONLINE uses a 36-unit advance. Other capitals are 112 wide
// with 20 units of space. Calculate the pixel footprint before branching.
float panelWord(float2 p,uint first,uint count,float width,float weight){
    if(first==12u && p.x>=422) p.x+=96;
    if(any(p<0) || p.y>100 || p.x>=132*count-20) return 0;
    uint slot=min((uint)(p.x/132),count-1u);
    p.x-=132*slot;
    uint letter=panelLetters[first+slot];
    float dist=200;
    [loop] for(uint i=panelOffsets[letter];i<panelOffsets[letter+1u];++i)
        dist=min(dist,panelDistance(p,(float4)panelPaths[i]));
    return saturate(.5+(weight-dist)/width);
}

float statusLabel(float2 uv,bool energy){
    // Match the projected AP legend (25 x 14 px for two letters in the
    // seated preview). Keep the right alignment against the gauge bezel.
    float2 lo=energy?float2(.077,.499):float2(.051,.363);
    float2 hi=energy?float2(.126,.582):float2(.126,.446);
    float2 p=(uv-lo)/(hi-lo)*float2(energy?244:376,112)-float2(0,6);
    float2 aa=fwidth(p);
    // The original HUD is filtered when sampled by the LCD. Let the
    // softened edge extend past the cap line and into the side bearings.
    float width=max(.1,max(aa.x,aa.y)*2.2);
    if(any(p< -10) || p.y>110 || p.x>=(energy?254:386)) return 0;
    uint slot=(uint)((p.x+10)/132);
    p.x-=132*slot;
    uint letter=panelLetters[(energy?21u:18u)+slot];
    float dist=200;
    [loop] for(uint i=panelOffsets[letter];i<panelOffsets[letter+1u];++i)
        dist=min(dist,panelDistance(p,(float4)panelPaths[i]));
    float ink=saturate(.5+(9.7-dist)/width);
    return ink*lerp(.68,1.,ink);
}

float startupBox(float2 p,float2 extent,float2 footprint){
    float2 coverage=saturate(.5+(extent-abs(p))/footprint);
    return coverage.x*coverage.y;
}

// Channels: TabLeft..BattLeft and BattCentre, BattRight, in Ignition order.
float3 startupPanel(float2 uv,float4 first,float4 second){
    float2 aa=max(fwidth(uv),float2(.0005,.0013));
    bool ready=all(first>=1) && all(second>=1);
    // A small warm-white legend on an otherwise unlit LCD. Keep thin strokes
    // stable at the preview's 15-pixel cap height, including the narrow I.
    float2 unit=float2(.00024,.00064);
    float2 p=(uv-float2(.5,.40))/unit;
    p+=float2(ready?320:452,50);
    float footprint=max(aa.x/unit.x,aa.y/unit.y);
    float ink=panelWord(p,ready?7u:0u,ready?5u:7u,footprint,5.9);
    float3 textColor=float3(.30,.235,.16);
    // The names of the switches below it: startStates (start_labels.hpp).
    return textColor*ink;
}
)hlsl";
} // namespace ac6
