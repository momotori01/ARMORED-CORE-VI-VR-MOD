#pragma once
// The nine buttons at the right (BACKLOG 78, docs/cabin_functions.md): eight settings, each a push for its next value, and one that
// puts them back. Which settings and what they say: options::kPad, pause_settings.hpp. Here only the caps, the finger and the lamps.
// A lamp is lit while its setting is not as it was at the first start; those of STB and DMP while they are not off (options::lampOn). The words on the caps are paint, they never glow.
#include "ignition.hpp"
#include "purge_mount.hpp"

namespace ac6 {
struct OptionPad {
    static constexpr int Count=9,columns=3,firstPart=70;
    // The faces of the stock caps of CAB03, in metres; rows from the top, from the left. A row is 20.7 mm high.
    static constexpr Vec face(int k){
        constexpr float x[]={.350257f,.371808f,.392846f},y[]={.610385f,.594972f,.580120f},z[]={.446253f,.432317f,.418887f};
        return {x[k%columns],y[k/columns],z[k/columns]};
    }
    static constexpr Vec push{0,-.67070f,.74172f},up{0,.74172f,.67070f};
    static constexpr float cap=.002f;
    // Up to the middle between two each has its own; outside, the pad of a fingertip round the cap.
    static std::span<const PushSpot> spots(){
        static const auto all=[]{
            std::array<PushSpot,Count> s{};
            for(int k=0;k<Count;++k) s[size_t(k)]={k,face(k),push,k%3==0?.0149f:k%3==1?.0108f:.0106f,k%3==0?.0108f:k%3==1?.0106f:.0149f,
                                                   k/3==2?.0142f:.0104f,k/3==0?.0142f:.0104f};
            return s;
        }();
        return all;
    }

    int pressed=-1;             // until it is taken: Display::optionPress
    unsigned lit{};             // one bit a button, from the settings
    int by=-1;                  // the hand that pushed one, in the update that says so
    int over=-1;                // the button a finger is on
    float travel{};             // 0..1 of `cap`, of that one
    void release(){for(auto& f:fingers) f.gone();by=over=-1;travel=0;stay={};}
    Vec aside(int i) const {return fingers[i].aside;}
    FingerTouch touch(int i) const {
        const auto& f=fingers[i];
        return f.on?FingerTouch{true,plus(face(f.over),scale(push,cap*f.part())),push,f.depth}:FingerTouch{};
    }
    // For the shader, in one float: 9 bits lamps, 4 bits which button is down (0 none), 8 bits how far.
    float packed(bool power) const {
        const unsigned down=over<0?0:unsigned(over+1)<<9|unsigned(std::clamp(travel,0.f,1.f)*255.f+.5f)<<13;
        return float((power?lit&511u:0u)|down);
    }
    // Once per stereo pair, with the hands as they are. One push is one press.
    void update(const GlovePose (&poses)[2],float dt,bool live){
        by=over=-1;travel=0;
        if(!live || !(dt>0 && dt<=.2f)){release();return;}
        int down[2]{-1,-1};
        bool clicked=false;
        for(int i=0;i<2;++i) if(fingers[i].held) down[i]=fingers[i].over;
        for(int i=0;i<2;++i){
            auto& f=fingers[i];
            f.step(Ignition::point(poses[i],i,f.on),spots(),poses[i].sway);
            if(f.over<0) continue;
            if(over<0 || f.part()>travel){over=f.over;travel=f.part();}
            if(f.fired && by<0 && down[1-i]!=f.over){pressed=f.over;by=i;}
            if(f.fired){clicked=true;stayed=f.over;}
        }
        // Only one of the nine is drawn down: the one that has clicked last, unless a finger is in another by now.
        const float seen=stay.see(0,clicked,dt);
        if(seen>travel && (travel<=0 || over==stayed)){over=stayed;travel=seen;}
    }
    // The caps as the shader knows them, in the copy that is drawn: the shade of the cabin goes by the numbers of the other one
    // (NearField::shapeOf). Everything or nothing: on another mesh the buttons stay decoration.
    static bool map(std::vector<PurgeMount::Vertex>& mesh){
        if(mesh.size()<PurgeMount::stockVertices) return false;      // the covers of the core stand behind the stock cabin
        for(int k=0;k<Count;++k) for(unsigned i=0;i<corners;++i){
            const auto& v=mesh[first(k)+i];
            const Vec d=minus(v.pos,face(k));
            const float deep=dot(d,push);
            if(v.part!=0 || !finite(d) || std::abs(d.x)>.0099f || std::abs(dot(d,up))>.0092f || deep<-.00002f || deep>.0033f) return false;
        }
        for(int k=0;k<Count;++k) for(unsigned i=0;i<corners;++i) mesh[first(k)+i].part=float(firstPart+k);
        return true;
    }
private:
    PushFinger fingers[2];
    CapStay stay;
    int stayed=-1;
    static constexpr unsigned corners=3*38;
    static constexpr unsigned first(int k){
        constexpr unsigned triangles[Count]={33606,33644,33834,33682,33720,33872,33758,33796,33910};
        return 3*triangles[k];
    }
};

// After purgeLabelShader. state: OptionPad::packed.
inline constexpr char optionPadShader[]=R"hlsl(
static const uint optionLetters[27]={
    11,3,21, 1,7,3, 0,1,5,          // INV TRN STB
    4,17,14, 16,8,4, 2,7,17,        // DMP HED ARM
    10,8,15, 12,9,12, 7,0,1         // LEG CQC RST: there is no Q, see below
};
float optionPress(float state,uint k){
    uint s=(uint)state;
    return ((s>>9)&15u)==k+1u?((s>>13)&255u)/255.:0;
}
// Millimetres on the cap, x to the right, y up, where it stands when nobody touches it.
float2 optionPlace(float3 pos,uint k){
    const float x[3]={.350257,.371808,.392846},y[3]={.610385,.594972,.580120},z[3]={.446253,.432317,.418887};
    float3 d=1000*(pos-float3(x[k%3u],y[k/3u],z[k/3u]));
    return float2(d.x,dot(d.yz,float2(.74172,.67070)));
}
// The three letters, as those of ACCESS: drawn twice, so that the upright strokes are as heavy as the others.
float optionWord(float2 mm,uint k,float aa){
    mm.y+=k==8u?0:1.9;
    if(any(abs(mm)>float2(7.6,4.2))) return 0;
    float2 scale=float2(376/12.6,100/5.8);
    float2 p=float2(mm.x,-mm.y)*scale+float2(188,50);
    uint col=(uint)clamp(floor(p.x/132),0.,2.),id=optionLetters[3u*k+col];
    p.x-=132*col+(id==11u?48:0);
    float2 side=float2(.10*scale.x,0);
    float d=min(purgeGlyphDistance(p-side,id),purgeGlyphDistance(p+side,id));
    if(3u*k+col==22u) d=min(d,min(panelDistance(p-side,float4(62,58,106,100)),panelDistance(p+side,float4(62,58,106,100))));  // O to Q
    float width=max(.25,aa*max(scale.x,scale.y));
    return saturate(.5+(8.8-d)/width)*min(1,17.6/width);
}
// The window of the lamp in the upper part of a cap. The last button has none: it is not on or off.
float optionLamp(float2 mm,uint k,float aa){
    float2 d=float2(4.6,.95)-abs(mm-float2(0,5.0));
    return k==8u?0:saturate(.5+min(d.x,d.y)/aa);
}
)hlsl";
} // namespace ac6
