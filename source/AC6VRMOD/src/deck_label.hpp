#pragma once
// LEVER POSITION SETTING, the small lever in the slot at the lower left of the centre display (deck_slide.hpp, BACKLOG 141). The lever
// itself is plain. Its name stands on the upright plate below the display, just behind it, and a line leads from there over the box
// beside the slot along the lever, with the lamp in it. Seen from the seat all of it is free while the lever rests; over, its
// knob stands before the middle of the name, and the display says the name then. Paint never glows; only the lamp does. Shader text only, after startLabelsShader (allyGlyph) and before the cabin's own.
namespace ac6 {
inline constexpr char deckLabelShader[]=R"hlsl(
static const uint deckText[20]={10,8,21,8,7, 14,9,0,11,1,11,9,3, 0,8,1,1,11,3,15};  // LEVER POSITION SETTING
static const float2 deckHinge=float2(.4207,.4144);              // DeckLever::hinge, y and z
static const float2 deckLampAt=float2(-315,452);                // on the top of the box, in millimetres: x and z
// One word from its lower left corner, as pitchWord writes, a little larger: it is further away.
float deckWord(float2 q,uint first,uint count,float aa){
    const float2 scale=float2(112,100)/float2(5.4,8.2);
    float2 p=float2(q.x,8.2-q.y)*scale;
    if(any(p<-20) || p.y>120) return 0;
    float dist=200;
    [loop] for(uint i=0;i<count;++i){
        const uint id=deckText[first+i];
        if(p.x>-20 && p.x<132) dist=min(dist,allyGlyph(p+float2(id==11u?-11:0,0),id));
        p.x-=allyAdvance(id);
    }
    const float w=max(.25,aa*max(scale.x,scale.y));
    return saturate(.5+(8.5-dist)/w)*min(1,17/w);
}
// A line along one axis from a to b, 1 mm wide: how far from its edge.
float deckRule(float2 mm,float2 a,float2 b){
    const float2 d=abs(mm-.5*(a+b))-.5*abs(b-a)-.5;
    return max(d.x,d.y);
}
// face: on the plate, x and y in millimetres, else on the box, x and z.
float deckInk(float2 mm,bool face,float aa){
    const float rule=face?deckRule(mm,float2(-315,458),float2(-315,495.3)):
                          min(deckRule(mm,float2(-315,384),float2(-315,447.8)),deckRule(mm,float2(-315,456.2),float2(-315,492)));
    float ink=saturate(.5-rule/aa)*min(1,1/aa);
    if(face) ink=max(ink,max(deckWord(mm-float2(-311,487.6),0u,5u,aa),max(deckWord(mm-float2(-311,476.4),5u,8u,aa),deckWord(mm-float2(-311,465.2),13u,7u,aa))));
    return ink;
}
// The lamp: x its lens, y the ring round it.
float2 deckLamp(float2 mm,float aa){return saturate(.5+(float2(2.3,3.2)-length(mm-deckLampAt))/aa);}
)hlsl";
}  // namespace ac6
