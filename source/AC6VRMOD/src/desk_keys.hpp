#pragma once
// The three keys before the right stick (BACKLOG 144 and 162, docs/cabin_functions.md), from the left ACCESS, REPAIR KIT, AUTO SCAN. They
// are caps of the bought cabin that did nothing. There they lay half on the black panel and half beside it, under the stick: now each
// stands on the panel below a switch of MAIN POWER. The fourth, BPS, is gone. The mesh stays as it is, the caps move in what is
// drawn. They lie on the side deck and go with it. What a finger does to them: aux_switches.hpp.
#include "ignition.hpp"
#include "start_deck.hpp"

namespace ac6 {
struct DeskKeys {
    enum : int {Access,Auto,Repair,Count};                          // as the shader numbers them, not as they stand
    static constexpr float ahead=.040f;                             // from where they stood
    static constexpr float stock[Count+1]={.325312f,.358033f,.391118f,.424396f};       // there, the lid last
    static constexpr float y=.513091f,z=.209192f+ahead,at[Count]={StartDeck::at[0],StartDeck::at[2],StartDeck::at[1]};
    // The black panel in the print of the deck, seat metres: every cap has 4 mm of it round itself at least. In the bought print it
    // ends at .3189 on the left, 1 mm beside the first cap; start_labels.hpp paints it 4.5 mm wider there.
    static constexpr float panel[4]={.31435f,.47800f,.22430f,.32960f};     // left, right, near, far
    static constexpr Vec push{0,-1,0};
    static constexpr Vec face(int k){return {at[k],y,z};}
    static constexpr int part=86;                                   // of the mesh: ACCESS, AUTO SCAN, REPAIR KIT
    // The caps in the copy that is drawn: numbered and moved, all or none.
    template<class Vertex> static bool map(std::vector<Vertex>& mesh){
        constexpr unsigned first[Count+1]={32912,32950,32836,32874},pieces=38;  // triangles of AC6CAB03
        for(int k=0;k<=Count;++k){
            if(mesh.size()<size_t(first[k]+pieces)*3) return false;
            const Vec stood{stock[k],y,z-ahead};
            for(unsigned i=3*first[k];i<3*(first[k]+pieces);++i){
                const Vec d=minus(mesh[i].pos,stood);
                if(mesh[i].part!=0 || !finite(d) || std::abs(d.x)>.0129f || std::abs(d.z)>.0122f || d.y>.00002f || d.y<-.0043f) return false;
            }
        }
        for(int k=0;k<Count;++k) for(unsigned i=3*first[k];i<3*(first[k]+pieces);++i){
            mesh[i].part=float(part+k);
            mesh[i].pos.x+=at[k]-stock[k];mesh[i].pos.z+=ahead;
        }
        // The lid: nothing of it is left to be seen or touched.
        for(unsigned i=3*first[Count];i<3*(first[Count]+pieces);++i) mesh[i].pos=mesh[3*first[Count]].pos;
        return true;
    }
    // A hand that points at one of them and has its other fingers closed (all that Touch and Vive know of pointing) is closer to the
    // stick than the 15 cm from where that is taken. It does not take the stick: its fingertip is at a key, and nearer to that than the
    // hand is to the stick, and the hand is off the stick. `slide`: how far that deck has been pushed.
    // Closer to the stick than that, over AUTO SCAN and REPAIR KIT, one thing tells the two apart: who has the finger straight down over a
    // cap has turned the wrist so that no stick can be gripped.
    static constexpr float reach=.055f,atStick=.075f,over=.020f,high=.052f,down=.88f,onStick=.035f;
    static constexpr float lightly=.50f;    // of the trigger: a finger that lies on it and presses it so far is one that rests there (FingerPoint)
    static bool meant(const HandInput& h,const Stands& at,float slide=0){
        GlovePose g;
        g.update(h,at.seen);
        if(!g.visible || (h.touch>0?h.trigger>lightly:g.index>.45f)) return false;     // the trigger is pulled: that hand means the stick
        g.index=GlovePose::pointing(h,g.index);
        const Vec tip=Ignition::fingertip(g,1),s=minus(at.hand(h,1,slide),plus(grips[1],{slide,0,0}));
        float nearest=1;
        bool above=false;
        for(int k=0;k<Count;++k){const Vec d=minus(tip,plus(face(k),{slide,0,0}));nearest=std::min(nearest,dot(d,d));above|=std::max(std::abs(d.x),std::abs(d.z))<over && d.y>-.02f && d.y<high;}
        if(above && g.basis.forward.y<-down) return dot(s,s)>onStick*onStick;
        return nearest<reach*reach && dot(s,s)>atStick*atStick && nearest<dot(s,s);
    }
};

// After scanShader, optionPadShader and startLabelsShader. Millimetres from the middle of a cap, x to the right, y ahead or up.
// cap: 0 ACCESS, 1 AUTO SCAN, 2 REPAIR KIT before the stick, 3 ALLY TAG on the panel, 4 LEVER DETACH above it.
inline constexpr char deskKeysShader[]=R"hlsl(
float2 deskPlace(float3 pos,uint cap){
    const float x[3]={.3325,.3975,.3650};
    if(cap<3u) return 1000*(pos.xz-float2(x[cap],.249192));
    float3 d=1000*(pos-(cap==4u?float3(.357082,.6587745,.4900075):float3(.357082,.6403855,.4733795)));
    return float2(d.x,dot(d.yz,float2(.74172,.67070)));
}
// Narrow letters, drawn twice, so that their upright strokes are as heavy as the others.
float deskWord(float2 q,uint2 word,float narrow,float aa){
    const float2 side=float2(.12,0);
    return max(startWord(q-side,word,4.9,narrow,8.6,aa),startWord(q+side,word,4.9,narrow,8.6,aa));
}
// White paint: one word, or two under the window of a lamp.
float deskInk(float2 mm,uint cap,float aa){
    float2 q=float2(mm.x,-mm.y);
    if(any(abs(mm)>float2(10.2,9.6))) return 0;
    if(cap==0u) return accessWord(q*1.26,aa*1.26);
    if(cap==1u) return q.y<1.9?scanWord((q-float2(0,-1.5))*1.30,4u,6.4,aa*1.30):scanWord((q-float2(0,5.3))*1.30,0u,6.4,aa*1.30);
    // The word first, then the letters once: every place that calls deskWord is all of its code again.
    const bool under=q.y>=(cap==2u?0.:2.);
    uint2 word=under?uint2(119,6):uint2(82,5);      // LEVER, DETACH
    float at=under?5.3:-1.2,narrow=under?.50:.56;
    if(cap==3u){word=under?uint2(145,3):uint2(87,4);narrow=.74;}         // ALLY, TAG
    if(cap==2u){word=under?uint2(116,3):uint2(110,6);at=under?3.5:-3.5;narrow=under?.56:.50;}
    return deskWord(q-float2(0,at),word,narrow,aa);
}
// AUTO SCAN and the two on the panel have a lamp, as the nine have.
float deskLamp(float2 mm,uint cap,float aa){
    float2 d=float2(5.0,1.0)-abs(mm-float2(0,cap>=3u?7.0:7.6));
    return cap==1u || cap>=3u?saturate(.5+min(d.x,d.y)/aa):0;
}
// How far one of the five keys is in: LEVER DETACH and ALLY TAG on the panel, ACCESS, AUTO SCAN, REPAIR KIT on the deck. AuxSwitches::packed.
float keyDown(float state,uint key){
    uint s=(uint)state;
    if((s&7u)!=1u) return 0;
    uint a=(s>>3)&255u,b=(s>>11)&255u;
    return max((a&7u)==key?(a>>3)/31.:0.,(b&7u)==key?(b>>3)/31.:0.);
}
)hlsl";
} // namespace ac6
