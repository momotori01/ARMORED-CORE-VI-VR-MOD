#pragma once
// PITCH LOCK, the lever at the lower left of the right panel that was HOOK (BACKLOG 98 and 114). The lever itself is plain. Its name stands
// on the panel at the lower right of its slot in the hand of ARM TRACE above it, with a line to the slot, and its lamp is in that line.
// The lever hides none of the three from the seat, up or down; only of the line what runs under it. Paint never glows; only the lamp does.
// Shader text only, after startLabelsShader (startWord's letters) and before the cabin's own.
namespace ac6 {
inline constexpr char pitchLabelShader[]=R"hlsl(
static const uint pitchText[9]={14,11,1,12,16, 10,9,12,20};     // PITCH LOCK, the letters of allyGlyph
static const float2 pitchHinge=float2(.481244,.428424);         // PitchLever::hinge, y and z
static const float2 pitchLampAt=float2(387.4,627);              // on the panel, in millimetres: x, and up along it
// One word from its lower left corner, as traceWord writes; the I is a narrow letter.
float pitchWord(float2 q,uint first,uint count,float aa){
    const float2 scale=float2(112,100)/float2(4.7,7.2);
    float2 p=float2(q.x,7.2-q.y)*scale;
    if(any(p<-20) || p.y>120) return 0;
    float dist=200;
    [loop] for(uint i=0;i<count;++i){
        const uint id=pitchText[first+i];
        if(p.x>-20 && p.x<132) dist=min(dist,allyGlyph(p+float2(id==11u?-11:0,0),id));
        p.x-=allyAdvance(id);
    }
    const float w=max(.25,aa*max(scale.x,scale.y));
    return saturate(.5+(8.5-dist)/w)*min(1,17/w);
}
// A line from a to b, .84 mm wide as that of ARM TRACE: how far from its edge.
float pitchRule(float2 mm,float2 a,float2 b){
    const float2 d=abs(mm-.5*(a+b))-.5*abs(b-a)-.42;
    return max(d.x,d.y);
}
// The line goes under the lever and up along the slot, with a tick at its upper end.
float pitchTie(float2 mm){
    return min(min(pitchRule(mm,float2(367.6,627),float2(382.8,627)),pitchRule(mm,float2(367.6,627),float2(367.6,682.6))),pitchRule(mm,float2(365.6,682.6),float2(367.6,682.6)));
}
float pitchInk(float2 mm,float aa){
    float rule=min(pitchTie(mm),pitchRule(mm,float2(392,627),float2(407.4,627)));
    return max(max(pitchWord(mm-float2(384,643.4),0u,5u,aa),pitchWord(mm-float2(384,632.6),5u,4u,aa)),saturate(.5-rule/aa)*min(1,.84/aa));
}
// The lamp: x its lens, y the ring round it.
float2 pitchLamp(float2 mm,float aa){return saturate(.5+(float2(2.2,3.1)-length(mm-pitchLampAt))/aa);}
)hlsl";
}  // namespace ac6
