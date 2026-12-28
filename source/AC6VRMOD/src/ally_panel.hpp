#pragma once
// The striped button on the left (IFF OVERRIDE), what it does to the centre display, and the alert on the front monitor
// of those whose protection is gone (BACKLOG 55). Shader text only: the state comes from ally_lock.hpp, the press from
// ally_button.hpp. The instruments speak English in every language of the game.
namespace ac6 {
// After purgeLabelShader. `state` is travel.z: whole part = how far the red field is up, 0..255; rest = the press, 0...9.
inline constexpr char allyPanelShader[]=R"hlsl(
float allyOn(float state){return floor(state)/255.;}
float allyPress(float state){return frac(state)/.9;}
// The cap of the button has a place of its own on the texture.
bool allyCap(float2 uv){return uv.x>.5003 && uv.x<.5128 && uv.y>.6379 && uv.y<.6491;}
// S T A N D B Y R E O L I C F P G H M U W K, and 21 V, 22 X, 99 a space.
static const uint allyText[108]={
    11,13,13,               // IFF
    9,21,8,7,7,11,4,8,      // OVERRIDE
    9,21,7,4,               // OVRD
    0,6,0,1,8,17,           // 15 SYSTEM
    17,18,1,8,              // 21 MUTE (panel_buttons.hpp)
    13,7,11,8,3,4,10,6,99,10,9,12,20,99,8,3,2,5,10,8,4,          // 25 FRIENDLY LOCK ENABLED
    13,11,7,8,              // 46 FIRE, nowhere now
    // The placard at the right (panel_print.hpp).
    2,12,1,18,2,1,9,7,      // 50 ACTUATOR
    12,9,9,10,2,3,1,        // 58 COOLANT
    8,3,99,0,18,14,14,10,6, // 65 EN SUPPLY
    4,7,9,14,               // 74 DROP
    14,18,10,10,            // 78 PULL
    14,18,0,16,             // 82 PUSH
    10,2,1,12,16,           // 86 LATCH
    1,9,99,7,8,10,          // 91 TO REL
    1,9,99,10,9,12,20,      // 97 TO LOCK
    16,9,10,4,              // 104 HOLD
};
float allyGlyph(float2 p,uint id){return purgeGlyphDistance(p,id);} // V and X are in its table
float allyAdvance(uint id){return id==11u?58:id==99u?74:132;}
// q: millimetres from the middle of the word, y down. The I is a narrow letter.
float allyWord(float2 q,uint first,uint count,float2 size,float aa){
    float whole=-20,dist=200;
    [loop] for(uint k=0;k<count;++k) whole+=allyAdvance(allyText[first+k]);
    float2 scale=float2(whole,100)/size,p=(q+.5*size)*scale;
    [loop] for(uint i=0;i<count;++i){
        uint id=allyText[first+i];
        if(p.x>-16 && p.x<128 && id!=99u) dist=min(dist,allyGlyph(p+float2(id==11u?-11:0,0),id));
        p.x-=allyAdvance(id);
    }
    return saturate(.5+(8.8-dist)/max(aa*max(scale.x,scale.y),.01));
}
float allyHash(float2 p){
    float3 q=frac(p.xyx*float3(.1031,.1030,.0973));
    q+=dot(q,q.yzx+33.33);
    return frac((q.x+q.y)*q.z);
}
float allyGrain(float2 p){
    float2 i=floor(p),f=p-i;
    f=f*f*(3-2*f);
    return lerp(lerp(allyHash(i),allyHash(i+float2(1,0)),f.x),lerp(allyHash(i+float2(0,1)),allyHash(i+1),f.x),f.y);
}
// REBOOT, as wide as SYSTEM in the same letters.
static const uint knobText[6]={7,8,5,9,9,1};
float knobWord(float2 q,float2 size,float aa){
    float dist=200;
    float2 scale=float2(772,100)/size,p=(q+.5*size)*scale;
    [loop] for(uint i=0;i<6;++i){
        if(p.x>-16 && p.x<128) dist=min(dist,allyGlyph(p,knobText[i]));
        p.x-=132;
    }
    return saturate(.5+(8.8-dist)/max(aa*max(scale.x,scale.y),.01));
}
// The hazard stripes, as measured on the texture of the cabin: 44.5 degrees, a yellow and a white one in `pair` mm with a dark
// line between them. mm: x to the right, y down. turn: where they begin. Thinly worn, a few chips down to the dark ground.
float3 allyStripes(float2 mm,float pair,float turn,float aa){
    float s=(dot(mm,float2(.70091,.71325))/pair-turn)*2;       // one unit a stripe, whole numbers in the middle of the line
    float line_=(.5-abs(frac(s)-.5))*pair*.5;                  // millimetres to the nearest line
    float grain=allyGrain(mm*.42)*.6+allyGrain(mm*1.7)*.4;
    float3 paint_=frac(floor(s)*.5)<.25?float3(.845,.402,.026):float3(.662,.645,.610);
    paint_*=.86+.22*grain;
    float dark=saturate(.5+(.40-line_)/aa);
    // Chips: more of them along the lines, where the two paints meet.
    float chip=allyGrain(mm*1.5+17)*.66+allyGrain(mm*4.3+5)*.34+.12*saturate(1-line_/1.0);
    dark=max(dark,.66*saturate((chip-.845)/max(.05,.25*aa)));
    return lerp(paint_,float3(.060,.052,.040),dark);
}
float allyBox(float2 p,float2 low,float2 high,float aa){
    float2 d=min(p-low,high-p);
    return saturate(.5+min(d.x,d.y)/aa);
}
// What is painted anew on the two striped plates and the cap. pos: seat metres. rgb the paint, a where.
float4 allyPaint(float3 pos,bool cap,float4 wide){
    const float3 ink=float3(.78,.81,.80),plate=float3(.066,.066,.068);
    float2 mm=float2(pos.x+.4535,-dot(pos.yz-float2(.5790,.4060),float2(.74172,.67070)))*1000;
    float aa=max(.08,max(wide.x,wide.w));
    if(cap) return float4(lerp(float3(.098,.104,.120),ink,allyWord(mm-float2(0,1.2),11u,4u,float2(12.6,4.3),aa)),1);
    if(abs(dot(pos.yz,float2(.67070,-.74172))-.0762)>.0004) return 0;        // the screws stand on their own
    if(mm.y>-26.5){
        // IFF OVERRIDE: a frame of stripes with the button in it.
        // The old print is soft: 1.5 mm more all round get the colour of the plate.
        float around=allyBox(mm,float2(-27.4,-22.3),float2(25.0,23.9),1);
        if(around<=0) return 0;
        float frame=allyBox(mm,float2(-26.2,-21.1),float2(23.8,22.7),aa);
        float corner=saturate(.5+dot(mm-float2(-26.2,-5.2),float2(.8165,.5774))/aa);
        float label=allyBox(mm,float2(-30,-24),float2(16.3,-12.1),aa);
        float hole=allyBox(mm,float2(-11.7,-9.5),float2(12.0,13.0),aa),deep=allyBox(mm,float2(-10.4,-8.2),float2(10.7,11.7),1);
        float word=0;
        if(label>0){
            float2 q=mm+float2(.6,0);
            word=max(allyWord(q+float2(0,19.05),0u,3u,float2(8.7,3.5),aa),allyWord(q+float2(0,14.35),3u,8u,float2(28.4,3.5),aa));
        }
        float3 c=lerp(plate,allyStripes(mm,14.25,-.2873,aa),frame*corner*(1-label)*(1-hole));
        return float4(lerp(c,ink,word),around*(1-deep));
    }
    // REBOOT: stripes from the top of the plate down to the label, round the black seat of the knob.
    float s=dot(mm-float2(-12.5,-33.5),float2(.70091,.71325));
    if(mm.y>-27.6 || s<-4) return 0;
    float label=allyBox(mm,float2(-7.2,-37),float2(28.7,-20),aa),low=saturate(.5+(mm.y+32)/aa);
    float seat=saturate(.5+(7.6-length(mm-float2(13.65,-46)))/max(aa,.25));
    float word=label>0?knobWord(mm-float2(13.65,-32.4),float2(21.4,4.6),aa):0;
    float3 c=lerp(allyStripes(mm,14.20,-.321,aa),plate,max(label,low));
    c=lerp(lerp(c,float3(.006,.006,.007),seat),ink,word);
    return float4(c,saturate((s+4)/.6)*saturate((-27.6-mm.y)/1.2));
}
// The lit cap: the lamp sits behind its middle.
float3 allyGlow(float3 pos,float facing){
    float2 q=float2(pos.x+.4535,dot(pos.yz-float2(.5721,.4118),float2(.74172,.67070)))*float2(1000/9.,1000/8.2);
    float mid_=exp(-1.55*dot(q,q));
    return lerp(float3(.50,.011,.005),float3(1.06,.175,.060),mid_)*(.84+.16*facing);
}
// The centre display while allies can be locked. Millimetres on the display: x from its middle, y down from its top edge.
static const float2 allySheet=float2(616,231.5);
// To its edge: straight above and below, upright sides, sloped shoulders. x how far, y how far along the edge, z 1 at the foot.
float3 allyEdge(float2 mm){
    float2 q=float2(abs(mm.x),mm.y);
    float side=307.5-q.x,top=q.y-1.2,low=230.2-q.y;
    // The shoulder: from (175.5, 1.2) to (307.5, 63).
    float2 a=float2(175.5,1.2),d=float2(.90566,.42401);
    float slope=dot(q-a,float2(-d.y,d.x)),along=q.x;
    float near_=top;
    if(slope<near_){near_=slope;along=175.5+dot(q-a,d);}
    if(side<near_){near_=side;along=175.5+145.8+(q.y-63);}
    if(low<near_) return float3(low,mm.x,1);
    return float3(near_,along*(mm.x<0?-1:1),0);
}
// One line of letters. q: from its left end, half way up, millimetres, y down. gap: units between two letters more than usual.
float allyLine(float2 q,uint first,uint count,float high,float gap,float weight,float aa){
    float2 p=float2(q.x,q.y)*(100/high)+float2(0,50);
    if(p.y<-18 || p.y>118) return 0;
    float dist=200;
    [loop] for(uint i=0;i<count;++i){
        uint id=allyText[first+i];
        if(p.x>-18 && p.x<130 && id!=99u) dist=min(dist,allyGlyph(p+float2(id==11u?-11:0,0),id));
        p.x-=allyAdvance(id)+gap;
    }
    float soft=max(aa*100/high,.01);
    return saturate(.5+(weight-dist)/soft);
}
float allySpan(uint first,uint count,float high,float gap){
    float all_=-20-gap;
    [loop] for(uint i=0;i<count;++i) all_+=allyAdvance(allyText[first+i])+gap;
    return all_*high/100;
}
// Slanted bars, as beside the AP readout.
float allyHatch(float2 q,float2 half_,float pitch,float thick,float aa){
    if(abs(q.y)>half_.y+aa) return 0;
    float x=q.x+q.y*.62;
    return saturate(.5+(thick*.5-abs(frac(x/pitch+.5)-.5)*pitch)/aa)*saturate(.5+(half_.x-abs(x))/aa)*saturate(.5+(half_.y-abs(q.y))/aa);
}
// Behind the instruments the display goes nearly black, a deep red. That it is red shows along its edges, where nothing is
// written; the words stand in the empty band at the lower left. on 0..1: it opens from the middle, once, and closes the same way.
// plain: the instruments without any field. c: what the display shows without this one. low: AP is low, they glow orange.
// Low AP shows without a brighter ground: AP and its bar turn red, and the red along the edge grows and breathes, once in two
// seconds (beat: 0..2 s).
float3 allyField(float2 uv,float3 plain,float3 c,float on,bool low,float beat){
    float2 mm=float2((uv.x-.5)*allySheet.x,uv.y*allySheet.y);
    float aa=max(max(fwidth(mm.x),fwidth(mm.y)),.05);
    float half_=.52*on*(2-on),edge=half_-abs(uv.y-.5),fine=max(fwidth(uv.y),.0013);
    float inside=saturate(.5+edge/fine);
    float3 rim=allyEdge(mm);
    const float3 red=float3(.98,.105,.045);
    float swell=low?.5-.5*cos(beat*3.14159265):0;
    float3 field=float3(.0125,.0010,.0008)+float3(.150,.0058,.0026)*(exp(-max(rim.x,0)/4.2)+.16*exp(-max(rim.x,0)/17));
    if(low) field+=float3(.62,.022,.008)*(.12+.88*swell)*exp(-max(rim.x,0)/5.0);
    float ink=0;
    // One thin line of words in the empty band, held between slanted bars; a hairline round the display.
    float2 q=mm-float2(-161,210.5);
    float wide=allySpan(25u,21u,6.8,14);
    ink=allyLine(q+float2(wide*.5,0),25u,21u,6.8,14,5.6,aa);
    ink=max(ink,.85*allyHatch(float2(abs(q.x)-(wide*.5+14),q.y*(q.x<0?-1:1)),float2(7.4,3.4),3.7,1.3,aa));
    ink=max(ink,.55*saturate(.5+(.32-abs(rim.x-3.4))/aa));
    // What the game itself shows in red (EN running out) stays red.
    float warn=saturate((plain.r-1.6*max(plain.g,plain.b))*2.6)*saturate(plain.r*5);
    float bright=max(plain.r,max(plain.g,plain.b));
    float ap=saturate((.335-uv.y)/.01);
    float3 over=low?lerp(lerp(float3(1.1,.50,.19),float3(1.25,.135,.055),ap)*bright,plain*float3(1.1,.7,.7),warn):plain;
    ink*=1-saturate(bright*4);
    // The bright line that opens the field.
    float line_=on<1?exp(-pow(edge/.012,2))*(1-on*on):0;
    return lerp(c,field+red*ink+over,inside)+float3(.95,.16,.07)*line_;
}
)hlsl";
}  // namespace ac6
