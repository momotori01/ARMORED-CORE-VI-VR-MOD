#pragma once
// SYSTEM, MUTE below it and REBOOT on the left panel (BACKLOG 86, 87 and 145, docs/cabin_functions.md). Here the caps, the finger and
// the paint. What a push does is in Cockpit::update: MUTE turns VoicePanel::mute over, SYSTEM asks for the menu of the game as the ring
// on the seat does, by the same call and under the same conditions, REBOOT puts the cabin out and lets it come up again. The lamp of
// MUTE is red while it is on, and else dark. The words are paint, they never glow.
#include "ignition.hpp"
#include "purge_mount.hpp"

namespace ac6 {
struct PanelButtons {
    enum Button {Mute,System,Reboot,Count};
    static constexpr int firstPart=79;      // of the mesh, one after the nine at the right (OptionPad)
    static constexpr int part(int k){return firstPart+(k==Mute?0:k==System?2:1);}       // the knob is 80, whatever it is called
    // The middle of the faces of the stock caps of CAB03, in metres. MUTE was MASTER CAUTION, a cap of 27 by 22 mm, SYSTEM the FIRE
    // above it, 24.8 mm on; REBOOT is the round knob in the stripes, 11 mm across, which stands 8.4 mm out of its black seat.
    static constexpr Vec face(int k){
        return k==Mute?Vec{-.357082f,.640385f,.473379f}:k==Reboot?Vec{-.439687f,.611639f,.439054f}:Vec{-.357082f,.658776f,.490009f};
    }
    static constexpr Vec push{0,-.67070f,.74172f},up{0,.74172f,.67070f};
    static std::span<const PushSpot> spot(int k){
        // MUTE and SYSTEM lie in one plane: up to the middle between the two, so that no finger goes into both.
        static constexpr std::array<PushSpot,Count> spots{{
            {Mute,face(Mute),push,.0175f,.0175f,.0150f,.0123f},{System,face(System),push,.0175f,.0175f,.0123f,.0140f},
            {Reboot,face(Reboot),push,.0105f,.0105f,.0105f,.0105f}
        }};
        return std::span(spots).subspan(size_t(k),1);
    }
    static constexpr float cap(int k){return k==Reboot?.0045f:.0020f;}      // how far it goes in

    float travel[Count]{};      // 0..1 of `cap`
    int by[Count]{-1,-1,-1};    // the hand that pushed it, in the update that says so
    void release(int k){for(auto& f:fingers[k]) f.gone();travel[k]=0;by[k]=-1;stay[k]={};}
    Vec aside(int i) const {Vec all{};for(const auto& f:fingers) all=plus(all,f[i].aside);return all;}
    FingerTouch touch(int i) const {
        for(int k=0;k<Count;++k) if(const auto& f=fingers[k][i];f.on) return {true,plus(face(k),scale(push,cap(k)*travel[k])),push,f.depth};
        return {};
    }
    void release(){for(int k=0;k<Count;++k) release(k);}
    // How far SYSTEM and REBOOT are in, in one number of the shader: 0..255 each.
    float packed() const {
        const auto byte=[](float t){return std::floor(std::clamp(t,0.f,1.f)*255+.5f);};
        return byte(travel[System])+256*byte(travel[Reboot]);
    }
    // Once per stereo pair for each, with the hands as they are. True once for every push: held down, it is still that one. After a
    // pause nothing goes on that began before it.
    bool update(int k,const GlovePose (&poses)[2],float dt,bool live){
        by[k]=-1;travel[k]=0;
        if(!live || !(dt>0 && dt<=.2f)){release(k);return false;}
        const bool was[2]{fingers[k][0].held,fingers[k][1].held};
        bool clicked=false;
        for(int i=0;i<2;++i){
            auto& f=fingers[k][i];
            f.step(Ignition::point(poses[i],i,f.on),spot(k),poses[i].sway);
            travel[k]=std::max(travel[k],f.part());
            clicked|=f.fired;
            if(f.fired && by[k]<0 && !was[1-i]) by[k]=i;    // one that is down already is not pushed again by the other hand
        }
        travel[k]=stay[k].see(travel[k],clicked,dt);
        return by[k]>=0;
    }
    // The caps as the shader knows them, in the copy that is drawn (see OptionPad::map). All three or nothing: on another mesh they
    // stay decoration.
    static bool map(std::vector<PurgeMount::Vertex>& mesh){
        if(mesh.size()<PurgeMount::stockVertices) return false;
        for(int k=0;k<Count;++k) for(unsigned i=first(k);i<end(k);++i){
            const auto& v=mesh[i];
            const Vec d=minus(v.pos,face(k));
            const float deep=dot(d,push),wide=k!=Reboot?.0136f:.0057f,high=k!=Reboot?.0112f:.0057f;
            if(v.part!=0 || !finite(d) || std::abs(d.x)>wide || std::abs(dot(d,up))>high || deep<-.00002f || deep>(k!=Reboot?.0033f:.0092f)) return false;
        }
        for(int k=0;k<Count;++k) for(unsigned i=first(k);i<end(k);++i) mesh[i].part=float(part(k));
        return true;
    }
private:
    PushFinger fingers[Count][2];
    CapStay stay[Count];
    static constexpr unsigned first(int k){return 3*(k==Mute?32502u:k==Reboot?32334u:32464u);}
    static constexpr unsigned end(int k){return 3*(k==Mute?32540u:k==Reboot?32368u:32502u);}
};

// After allyPanelShader, whose table holds the letters of the words (allyText 15 and 21) and which paints REBOOT below its knob.
// cabin[14]: x how bright the lamp of MUTE is, y how far that is down, z SYSTEM and REBOOT (packed), w how far the lever of the volume leans.
inline constexpr char panelButtonsShader[]=R"hlsl(
// k: the part of the mesh from 79 on, MUTE, the knob REBOOT, SYSTEM.
float panelButtonDown(uint k,float4 state){return k==0u?.0020*state.y:k==1u?.0045*floor(state.z/256)/255:.0020*fmod(state.z,256)/255;}
// The words on the caps of MUTE and, above it, SYSTEM. mm: from the middle of the face, x to the right, y up.
float2 muteCap(float3 pos,bool system){
    float3 d=1000*(pos-(system?float3(-.357082,.658776,.490009):float3(-.357082,.640385,.473379)));
    return float2(d.x,dot(d.yz,float2(.74172,.67070)));
}
float muteWord(float2 mm,bool system,float aa){
    return any(abs(mm)>float2(11.6,4.5))?0:allyWord(float2(mm.x,-mm.y),system?15u:21u,system?6u:4u,system?float2(20.6,5.4):float2(15.6,5.8),aa);
}
// Its lamp on the plate, 5.2 mm below the cap: from the middle of the lamp.
float2 muteLamp(float3 pos){
    float3 d=1000*(pos-float3(-.3571,.626848,.464157));
    return float2(d.x,dot(d.yz,float2(.74172,.67070)));
}
// The speakers at both sides (BACKLOG 91): one hole in the middle, eight 6.2 mm and twelve 11.14 mm from it, 2.2 mm wide, as the
// picture of the cabin has them, which has two pixels for each. From the middle of the nearest hole, mm; z: 1 on the grille.
float3 speakerHole(float3 pos){
    float3 d=1000*(pos-float3(pos.x<0?-.39207:.39342,.65156,.48649));
    float2 p=float2(d.x,dot(d.yz,float2(.74172,.67070)));
    float r=length(p),turn=r<8.67?.785398:.523599,a=round(atan2(p.x,p.y+1e-5)/turn)*turn;
    return float3(p-(r<3.1?0:(r<8.67?6.2:11.14)*float2(sin(a),cos(a))),r<13.55?1:0);
}
// x: how much of this pixel is hole, y: how much its edge, broken by .3 mm. Far away, the share of both in the grille.
float2 speakerInk(float3 h,float aa){
    float d=length(h.xy),open=saturate(.5+(1.1-d)/aa),both=saturate(.5+(1.4-d)/aa);
    return h.z*lerp(float2(open,both-open),float2(.15,.09),saturate((aa-1.2)/2));
}
)hlsl";
} // namespace ac6
