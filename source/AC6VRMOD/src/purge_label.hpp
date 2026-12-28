#pragma once

namespace ac6 {
// Concatenate after startupPanelShader, before the cockpit pixel shader.
inline constexpr char purgeLabelShader[]=R"AC6(
// Keep the existing panel glyph IDs (S T A N D B Y R E O L I C).
// F and P omit the last stroke of E and R. Only G H M U W K need new paths.
static const uint purgeLetters[31]={
    10,8,13,1,             // LEFT
    7,11,15,16,1,          // RIGHT
    2,7,17,                // ARM
    0,16,9,18,10,4,8,7,    // SHOULDER
    19,8,2,14,9,3,         // WEAPON
    14,18,7,15,8           // PURGE
};
static const uint purgeOffsets[9]={0,9,12,16,21,25,28,30,32};
static const int4 purgePaths[32]={
    // G
    int4(-84,28,20,-20),int4(84,8,34,8),int4(-34,34,-26,-26),
    int4(8,34,8,66),int4(-34,66,-26,26),int4(34,92,82,92),
    int4(-82,70,22,22),int4(104,70,104,53),int4(104,53,60,53),
    // H
    int4(8,8,8,92),int4(8,50,104,50),int4(104,8,104,92),
    // M
    int4(8,92,8,8),int4(8,8,56,73),int4(56,73,104,8),int4(104,8,104,92),
    // U
    int4(8,8,8,66),int4(-34,66,-26,26),int4(34,92,78,92),
    int4(-78,66,26,26),int4(104,66,104,8),
    // W
    int4(8,8,27,92),int4(27,92,56,28),int4(56,28,85,92),int4(85,92,104,8),
    // K
    int4(8,8,8,92),int4(104,8,8,62),int4(42,43,104,92),
    // V
    int4(8,8,56,92),int4(56,92,104,8),
    // X
    int4(8,8,104,92),int4(104,8,8,92)
};

// Letters 0..22. One loop over both tables with one distance in it: the compiler writes every call of this out in full, and there
// are fifty of them. No index leaves its table, also on the side that is not taken: the compiler may read both.
float purgeGlyphDistance(float2 p,uint id){
    uint own=id==13u?8u:id==14u?7u:min(id,12u),extra=min(max(id,15u)-15u,7u);
    uint at=id<15u?panelOffsets[own]:66u+purgeOffsets[extra];
    uint end=id<15u?panelOffsets[own+1u]-(id>=13u?1u:0u):66u+purgeOffsets[extra+1u];
    float dist=200;
    [loop] for(;at<end;++at)
        dist=min(dist,panelDistance(p,(float4)(at<66u?panelPaths[min(at,65u)]:purgePaths[min(max(at,66u)-66u,31u)])));
    return dist;
}

// Print on the existing horizontal deck in seat millimetres. The name of
// each station runs alongside its rocker with the baseline facing the seat.
float purgeWord(float2 p,uint first,uint count,float2 size,float2 footprint){
    float width=132*count-20;
    float2 scale=float2(width,100)/size;
    p=p*scale+.5*float2(width,100);
    uint col=(uint)clamp(floor(p.x/132),0.0,(float)count-1);
    p.x-=132*col;
    float dist=purgeGlyphDistance(p,purgeLetters[first+col]);
    float aa=max(.25,max(footprint.x*scale.x,footprint.y*scale.y));
    return saturate(.5+(8.5-dist)/aa)*min(1,17/aa);
}
float purgeInk(float2 xz,float4 wide){
    float2 mm=1000*xz;
    float2 aa=max(wide.xz,.01);
    float2 p=float2(mm.x+467.18,mm.y);
    // The line continues down from the title and surrounds the whole bank.
    float2 rect=abs(p-float2(0,134))-float2(16.4,144);
    float2 edge=saturate(.5+(.70-abs(rect))/aa)*min(1,1.4/aa);
    float2 cap=saturate(.5+(.70-rect)/aa);
    float ink=max(edge.x*cap.y,edge.y*cap.x);
    float underline=saturate(.5+(.70-abs(p.y-278))/aa.y)*min(1,1.4/aa.y);
    ink=max(ink,underline*saturate(.5+(30.6-abs(p.x-46.6))/aa.x));
    if(p.y>274){
        float2 h=float2(p.x,285.0-p.y);
        ink=max(ink,purgeWord(h-float2(8,0),20,6,float2(48,9),aa));
        ink=max(ink,purgeWord(h-float2(57,0),26,5,float2(40,9),aa));
    }else if(p.x>18 && p.x<31){
        uint row=p.y>204?0u:p.y>133?1u:p.y>60?2u:3u;
        float z=row==0?239.78:row==1?169.02:row==2?96.69:23.55;
        float2 name=float2(p.y-z,p.x-23.7);
        bool shoulderStation=row<2;
        float w=shoulderStation?41:17;
        ink=max(ink,purgeWord(name+float2(.5*w+1.6,0),row%2==0?4u:0u,1,float2(5.2,8.5),aa.yx));
        ink=max(ink,purgeWord(name-float2(4.2,0),shoulderStation?12u:9u,shoulderStation?8u:3u,float2(w,8.5),aa.yx));
    }
    return ink;
}
)AC6";
} // namespace ac6
