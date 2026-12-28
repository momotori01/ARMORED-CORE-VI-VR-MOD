#pragma once
// What the picture of the cabin has too coarse on the two side panels, drawn anew: the rims of the speakers and the black placard at
// the right. A pixel of the picture is 1.2 mm there. Colours and brightness are those of the picture. Shader text only.
namespace ac6 {
// After allyPanelShader (the letters) and panelButtonsShader (the holes of the speakers).
inline constexpr char panelPrintShader[]=R"hlsl(
// The panel round a speaker, with what the picture has there: a blurred ring, a blurred shade below it.
bool speakerPanel(float3 pos){return abs(abs(pos.x)-.3927)<.0225 && abs(pos.y-.6516)<.0160 && pos.z>.465;}
// Millimetres from its middle: x to the right, y up the panel.
float2 speakerAt(float3 pos){
    float3 d=1000*(pos-float3(pos.x<0?-.39207:.39342,.65156,.48649));
    return float2(d.x,dot(d.yz,float2(.74172,.67070)));
}
// How much of the picture gives way: all of it as far as the ring goes, further down where its shade was.
float speakerSwap(float2 p){
    float r=max(length(p),.05);
    return saturate((17.3+4*saturate(-p.y/r)-r)/1.3);
}
// The bare panel comes from four clean places beside and below it. xy: from here to the place on the picture, z: its share.
float3 speakerSpot(uint k,float2 p,bool left){
    float2 share=float2(saturate(.5+p.x/32),saturate(-p.y/20)),at=k<2u?float2(k==0u?-20:20,0):float2(k==2u?-8:8,-20);
    return float3((at-p)*(left?.000411:.000417)*float2(1,-1),
                  ((k&1u)?share.x:1-share.x)*(k<2u?1-share.y:share.y));
}
// A round rim 2.6 mm wide with the grille a little lower inside it. xy: how far the surface leans to the right and up, z: what the
// joint to the panel, the wall inside and the shade under the rim leave of the light.
float3 speakerForm(float2 p,float aa){
    float r=max(length(p),.05),rim=saturate(.5+(1.3-abs(r-14.8))/aa);
    float joint=saturate(.5+(.17-abs(r-16.25))/aa)*min(1,.40/aa);
    float wall=r<13.5?smoothstep(11.6,13.5,r)*(.10+.34*saturate(.35+.65*p.y/r)):0;
    float below=.5*(1-smoothstep(15.6,18,length(p-float2(.25,-1.5))))*saturate((r-16)/.3);
    return float3(p/r*(.55*clamp((r-14.8)/1.3,-1.,1.)*rim),(1-.55*joint)*(1-wall)*(1-below));
}
// The placard, a plate of its own 1.2 mm above the panel. mm: from its lower left corner.
bool placardFace(float3 pos){
    float out_=dot(pos.yz,float2(.67070,-.74172)),up=dot(pos.yz,float2(.74172,.67070));
    return pos.x>.4155 && pos.x<.4790 && up>.6990 && up<.7625 && out_>.0768 && out_<.0778;
}
float2 placardAt(float3 pos){return float2(1000*pos.x-415.8,1000*dot(pos.yz,float2(.74172,.67070))-716.3);}
// Its words, each a run of allyText: size and place are those of the picture, the words are an AC's. The lever beside it opens by hand the
// latch that holds the machine under its transport or on its drop frame. Left end, middle of the letters, width, height.
static const float4 placardRows[11]={
    float4(4.2,40.4,23.0,3.4),float4(4.2,35.6,20.1,3.4),float4(4.2,30.8,24.7,3.4),   // ACTUATOR, COOLANT, EN SUPPLY
    float4(4.2,22.4,14.5,4.2),float4(22.0,22.4,18.3,4.2),                            // DROP, LATCH
    float4(4.2,17.0,11.3,3.4),float4(22.0,17.0,15.9,3.4),                            // PULL, TO REL
    float4(4.2,12.6,11.3,3.4),float4(22.0,12.6,18.8,3.4),                            // PUSH, TO LOCK
    float4(22.0,8.2,11.3,3.4),float4(35.9,4.0,11.3,3.4)                              // DROP and HOLD, the two places of the lever
};
static const uint2 placardText[11]={
    uint2(50,8),uint2(58,7),uint2(65,9),uint2(74,4),uint2(86,5),uint2(78,4),uint2(91,6),uint2(82,4),uint2(97,7),uint2(74,4),uint2(104,4)
};
float placardLine(float2 mm,float2 a,float2 b,float aa){
    float2 v=b-a;
    return saturate(.5+(.32-length(mm-a-v*saturate(dot(mm-a,v)/dot(v,v))))/aa);
}
float placardInk(float2 mm,float aa){
    // The marks at the two places of the lever.
    float ink=max(placardLine(mm,float2(30.8,1.9),float2(30.8,4.6),aa),placardLine(mm,float2(39.4,-3.9),float2(44.8,-.4),aa));
    uint at=11;
    [loop] for(uint k=0;k<11;++k){
        const float4 r=placardRows[k];
        if(mm.x>r.x-.5 && mm.x<r.x+r.z+.5 && abs(mm.y-r.y)<.5*r.w+.45) at=k;
    }
    [branch] if(at<11u){
        const float4 r=placardRows[min(at,10u)];
        const uint2 word=placardText[min(at,10u)];
        ink=max(ink,allyWord(float2(mm.x-r.x-.5*r.z,r.y-mm.y),word.x,word.y,r.zw,aa));
    }
    return ink;
}
)hlsl";
} // namespace ac6
