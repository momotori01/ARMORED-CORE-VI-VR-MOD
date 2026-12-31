#pragma once
// What the button DISPLAY / SEE-THROUGH (display_switch.hpp, BACKLOG 247) has printed beside it on the plate below the centre display, and how the
// outside shows through behind the instruments. Paint never glows. Shader text only, after deckLabelShader (deckRule).
namespace ac6 {
inline constexpr char displayGlassShader[]=R"hlsl(
#ifndef GLASS_CLEAR
#define GLASS_CLEAR .95     // how much of a dark outside comes through
#define GLASS_HOLD .75      // and how far a bright one is held down: white to 54 %, half as bright to 80 %
#define GLASS_TINT 1.0      // the thin colour of its ground, 0 none
#endif
// DISPLAY, SEE-THROUGH; 98 is the hyphen.
static const uint glassText[18]={4,11,0,14,10,2,6, 0,8,8,98,1,16,7,9,18,15,16};
float glassGlyph(float2 p,uint id){return id==98u?panelDistance(p,float4(24,50,68,50)):allyGlyph(p+float2(id==11u?-11:0,0),id);}
float glassAdvance(uint id){return id==98u?92:allyAdvance(id);}
// One word from its lower left corner, in the letters of LEVER POSITION SETTING beside it.
float glassWord(float2 q,uint first,uint count,float aa){
    const float2 scale=float2(112,100)/float2(4.6,7.2);
    float2 p=float2(q.x,7.2-q.y)*scale;
    if(any(p<-20) || p.y>120) return 0;
    float dist=200;
    [loop] for(uint i=0;i<count;++i){
        const uint id=glassText[min(first+i,17u)];
        if(p.x>-20 && p.x<132) dist=min(dist,glassGlyph(p,id));
        p.x-=glassAdvance(id);
    }
    const float w=max(.25,aa*max(scale.x,scale.y));
    return saturate(.5+(8.5-dist)/w)*min(1,17/w);
}
// mm: x and y on the plate. The longest word ends 4 mm before the end of the plate (DisplaySwitch::shorter).
float glassInk(float2 mm,float aa){
    // A short line from the ring to them, in the middle of the head.
    const float rule=deckRule(mm,float2(-179.6,476.45),float2(-174.6,476.45));
    const float ink=saturate(.5-rule/aa)*min(1,1/aa);
    return max(ink,max(glassWord(mm-float2(-171,478.35),0u,7u,aa),glassWord(mm-float2(-171,467.35),7u,11u,aa)));
}
// The plate is longer than it was: where along it, in the stock cabin, is what stands at x now (DisplaySwitch::across).
float glassAcross(float x){
    const float from=-.1795,to=-.1718,end=to+DISPLAY_SHORTER;
    return x<from?x:x>end?x-DISPLAY_SHORTER:from+(x-from)*(to-from)/(end-from);
}
// What is known of the cabin (its shade) goes by the stock slot: the plate and the end of the slot as they were.
float3 glassStock(float3 pos,uint part){
    if(part==5u && pos.x>-.200 && pos.x<-.137+DISPLAY_SHORTER && pos.y>.459 && pos.y<.502 && pos.z>.476 && pos.z<.672) pos.x=glassAcross(pos.x);
    return pos;
}
// What a warning leaves of its field while the outside shows: a thin colour over all of it, more of it along the edge.
#ifndef GLASS_WARN
#define GLASS_WARN .18      // how much of its colour the outside takes on
#define GLASS_VEIL .008     // and how much of it lies over a dark outside
#endif
static const float3 glassRed=float3(1,.09,.05),glassGreen=float3(.07,1,.34);
// mm: on the display (allySheet).
float3 glassEdge(float2 mm,float3 colour){
    const float in_=max(allyEdge(mm).x,0);
    return colour*(.30*exp(-in_/3.2)+.045*exp(-in_/15));
}
// Dark close behind red writing, soft at its ends: how much of the outside stays there. low: ACS, which low AP turns red; else FRIENDLY LOCK ENABLED.
float glassWords(float2 mm,bool low){
    const float2 q=max(abs(mm-(low?float2(-253.5,94):float2(-161,210.5)))-(low?float2(21,7):float2(112,3.2)),0);
    return 1-(low?.65:.78)*exp(-dot(q,q)/14);
}
// Red writing is dark, and over snow or sand it would go under: brighter there, still red. c: the display without its field. Not the glow of the edge.
float3 glassLift(float3 c,float2 mm){
    const float red=saturate(1.3-3*max(c.g,c.b)/max(c.r,.001))*smoothstep(6,12,allyEdge(mm).x);
    return c+float3(0,.17,.09)*(red*min(c.r,1));
}
// c: the display without its field; ink: 0..1 how much of its writing is here; behind: the outside there, linear; hue: what the outside is multiplied by;
// veil: what lies over it; keep: how much of it stays (behind the words of a warning less).
float3 glassDisplay(float3 c,float ink,float3 behind,float3 hue,float3 veil,float keep,float amount){
    hue=lerp(1,hue,GLASS_TINT);
    // Nearly all of it comes through, and the writing stays the brightest thing on it. A pure colour, as of the marks on the enemies, is not held down.
    float top=max(behind.r,max(behind.g,behind.b));
    top*=1-.8*smoothstep(.65,.85,(top-min(behind.r,min(behind.g,behind.b)))/max(top,.01));
    behind*=keep*GLASS_CLEAR/(1+GLASS_HOLD*top*top);
    const float grey=dot(behind,float3(.2126,.7152,.0722));
    behind=lerp(grey,behind,1-.10*GLASS_TINT)*hue;
    // Faint lines and marks would go under on it. Not so much that the rim of a letter outshines the letter.
    c*=max(1,min(1+2.2*saturate(grey*4)*(1-ink)*amount,.8/max(max(c.r,max(c.g,c.b)),.01)));
    return c+(behind+GLASS_TINT*veil)*(amount*(1-ink));
}
)hlsl";
}  // namespace ac6
