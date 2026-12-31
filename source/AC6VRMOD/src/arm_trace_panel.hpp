#pragma once

namespace ac6::armtrace {
// Concatenate after purgeLabelShader. Only the two stock CAB03 rockers and
// the blank plate left of the ribbed wheel: the right stick hides the deck in
// front of the rockers from the seat, that plate stays in view. No extra
// geometry or texture in the shared mesh.
inline constexpr char panelShader[]=R"AC6(
static const uint traceLetters[8]={2,7,17, 1,7,2,12,8}; // ARM / TRACE
// One left-aligned word: q in mm from its lower left corner.
float traceWord(float2 q,uint first,uint count,float2 cell,float aa){
    float2 scale=float2(112,100)/cell;
    float2 p=float2(q.x,cell.y-q.y)*scale;
    float w=max(.25,aa*max(scale.x,scale.y));
    if(any(p<-20) || p.y>120 || p.x>132*count) return 0;
    uint col=(uint)clamp(floor(p.x/132),0.,(float)count-1);
    p.x-=132*col;
    return saturate(.5+(8.5-purgeGlyphDistance(p,traceLetters[first+col]))/w)*min(1,17/w);
}
// The caption, its line to the rockers, L and R. Plain print: the same in every
// state, lit by the cabin only. On or off shows in the rocker, the stock lamp
// beside the wheel and the centre display. Also outside a co-op sortie.
float traceInk(float3 pos,float3 n){
    float2 uv=float2(pos.x,dot(pos.yz,float2(.74172,.67070)))*1000;
    float depth=dot(pos.yz,float2(.67070,-.74172))*1000;
    float aa=max(.05,max(fwidth(uv.x),fwidth(uv.y)));
    if(abs(depth-76.15)>.16 || abs(dot(n.yz,float2(.67070,-.74172)))<.99) return 0;
    // The lever PITCH LOCK hides x below 382 mm from the design eye when it stands up. The wheel begins at 411.
    if(uv.x>381.5 && uv.x<411 && uv.y>658 && uv.y<681 && (uv.x<400 || uv.y<670))
        return max(traceWord(uv-float2(383,671.8),0u,3u,float2(4.7,7.2),aa),
                   traceWord(uv-float2(383,661),3u,5u,float2(4.7,7.2),aa));
    // L and R under their own rocker.
    if(uv.y<633){
        float2 q=float2(uv.x-(uv.x>459.78?473.18:446.37)+2.6,628.6+3.3-uv.y);
        float2 scale=float2(112/5.2,100/6.6);
        if(any(q<-.6) || q.x>5.8 || q.y>7.2) return 0;
        float w=max(.25,aa*scale.x);
        return saturate(.5+(9-purgeGlyphDistance(q*scale,uv.x>459.78?7u:10u))/w)*min(1,18/w);
    }
    // From the caption over the wheel and down to both rockers.
    float2 a=abs(uv-float2(426.8,686.3))-float2(46.8,.42);
    float rule=max(a.x,a.y);
    float2 q=abs(uv-float2(380.4,673.6))-float2(.42,13.1);
    rule=min(rule,max(q.x,q.y));
    q=abs(uv-float2(uv.x>459.78?473.18:446.37,685.4))-float2(.42,1.3);
    rule=min(rule,max(q.x,q.y));
    return saturate(.5-rule/aa)*min(1,.84/aa);
}
float3 tracePanel(float3 c,float3 pos,float3 n,uint mask){
    float2 uv=float2(pos.x,dot(pos.yz,float2(.74172,.67070)))*1000;
    float depth=dot(pos.yz,float2(.67070,-.74172))*1000;
    float aa=max(.08,max(fwidth(uv.x),fwidth(uv.y)));
    if(abs(depth-76.15)>.16 || dot(n.yz,float2(.67070,-.74172))<.99) return c;
    // Change the original green pilot lamp next to the ribbed wheel.
    float lamp=length(uv-float2(403.7,681.8));
    if(mask && lamp<5.5 && uv.y<685.7){ // never over the printed line
        c=lerp(c,float3(.028,.030,.035),saturate(.5+(4.6-lamp)/aa));
        float hot=saturate(1-lamp/3);
        c+=float3(.19,.008,.002)*saturate(1-lamp/5);
        c=lerp(c,float3(.94,.009,.004)+hot*float3(.2,.09,.04),saturate(.5+(2.9-lamp)/max(.7,aa)));
    }
    return c;
}
// The LB, RB, LA and RA counts of the centre display while an arm is traced:
// hatched, dimmed to a faint reading and marked LOCKED. `field` is the
// background below the instruments, which stays as it is.
static const uint lockLetters[6]={10,9,12,20,8,4};
// clear: how much the outside shows through (SEE-THROUGH): thinner stripes. keep: how much of it stays, less round the letters.
float3 weaponLock(float2 uv,float3 c,float3 field,float clear,inout float keep){
    const float aspect=2.57;    // display width over height
    float2 aa=max(fwidth(uv),float2(.0005,.0013));
    float2 centre=float2(.7275,.802);
    float inside=startupBox(uv-centre,float2(.2475,.176),aa);
    if(inside<=0) return c;
    // LOCKED across the middle, 13% of the display height.
    float2 p=(uv-centre)*float2(aspect,1)*(100/.13)+float2(386,50);
    float w=max(.25,max(aa.x*aspect,aa.y)*(100/.13));
    float ink=0,gap=0;
    if(p.x>-40 && p.x<812 && p.y>-40 && p.y<140){
        uint col=(uint)clamp(floor((p.x+10)/132),0.,5.);
        float d=purgeGlyphDistance(p-float2(132*col,0),lockLetters[col]);
        ink=saturate(.5+(10.5-d)/w);
        gap=saturate(.5+(24-d)/w);      // no stripe touches a letter
    }
    float slant=(uv.x*aspect+uv.y)/.062;
    float stripe=abs(frac(slant)-.5);
    float edge=max(fwidth(slant),.01);
    float hatch=saturate(.5+(.13-stripe)/edge)*(1-gap);
    float frame=inside-startupBox(uv-centre,float2(.2445,.168),aa);
    float3 amber=float3(1,.36,.045);
    float3 lit=field+.28*(c-field)+amber*((.21-.12*clear)*hatch+.55*frame);
    keep*=1-.6*gap*clear;
    lit=lerp(lit,amber*float3(1,1.15,1.6),ink);
    return lerp(c,lit,inside);
}
)AC6";
} // namespace ac6::armtrace
