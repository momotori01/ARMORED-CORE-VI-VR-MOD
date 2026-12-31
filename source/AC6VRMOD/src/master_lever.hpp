#pragma once
// The lever right of COM, the volume of everything (master_volume.hpp, BACKLOG 95). Three places, and it stays in the one it was put:
// up, upright, down. A finger or a thumb pushes it as it does COM. One push goes one place, so from one end to the other it stops
// upright. Here the lever and the finger; how loud, and when it counts, is not known here.
#include "voice_panel.hpp"
#include "purge_mount.hpp"

namespace ac6 {
struct MasterLever {
    static constexpr int part=82;       // of the mesh, the one after the caps of PanelButtons
    // Its axis, the same line as that of COM, and its end from there (CAB03).
    static constexpr Vec socket{-.365750f,.57688f,.42016f};
    static constexpr float length=.02856f,lean=.36f;    // metres; radians from upright to either end

    int place{};        // -1 down, 0 upright, 1 up
    float shown{};      // the same for the eye, on its way
    int by=-1;          // the hand that has just moved it, for one update
    bool moved{};       // and since the add-on has asked
    bool taken[2]{};    // hands with a finger in a start-up switch: they go by here (as VoicePanel::taken)
    Vec held[2]{};      // so far the hands come here from the real ones, for the index finger (HandStop::held). Before each update.
    float angle() const {return lean*shown;}
    Vec tip() const {return plus(socket,plus(scale(VoicePanel::out,length*std::cos(lean*float(place))),scale(VoicePanel::up,length*std::sin(lean*float(place)))));}
    // As it was left before this start of the game.
    void put(int to){
        place=std::clamp(to,-1,1);
        shown=float(place);
        moved=false;
        release();
    }
    void release(){for(auto& f:flicks) f.gone();by=-1;}
    bool busy() const {return std::ranges::any_of(flicks,[](const LeverFlick& f){return f.busy();});}     // a finger has its end
    // The eye sees it go over in 60 ms, also when the hand is away.
    void swing(float dt){
        if(!(dt>0)) return;
        const float way=std::min(dt,.1f)/.06f;
        shown+=std::clamp(float(place)-shown,-way,way);
    }
    void update(const GlovePose (&poses)[2],float dt,bool live){
        by=-1;
        if(!live || !(dt>0 && dt<=.20f)){release();return;}
        // As COM (LeverFlick): the way of a fingertip past its end, or its end taken along. The thumb only where no index finger points.
        const float lean_=lean*float(place),high=length*std::sin(lean_),far_=length*std::cos(lean_);
        for(int i=0;i<4;++i){
            const int side=i%2;
            const auto& g=poses[side];
            auto tip_=Ignition::point(g,side);
            const bool points=tip_.has_value() && !g.both;
            if(i>=2){
                if(points || !g.visible || !g.basis.usable() || g.actuator[3]!=0 || !(g.grip>=0 && g.grip<=1)) tip_.reset();
                else tip_=minus(AuxSwitches::thumbtip(g,side),held[side]);
            }
            if(taken[side]) tip_.reset();
            const int to=flicks[size_t(i)].step(tip_?std::optional<Vec>(minus(*tip_,socket)):std::nullopt,VoicePanel::up,VoicePanel::out,high,far_,place<1,place>-1,tip_?g.sway.at(*tip_):Vec{});
            if(!to) continue;
            place+=to;
            moved=true;
            release();
            by=side;
            return;
        }
    }
    // The lever as the shader knows it, in the copy that is drawn (see PanelButtons::map). On another mesh it stays decoration.
    static bool map(std::vector<PurgeMount::Vertex>& mesh){
        if(mesh.size()<PurgeMount::stockVertices) return false;
        for(unsigned i=first;i<end;++i){
            const auto& v=mesh[i];
            const Vec d=minus(v.pos,socket);
            const float high=dot(d,VoicePanel::out);
            if(v.part!=0 || !finite(d) || std::abs(d.x)>.0052f || std::abs(dot(d,VoicePanel::up))>.0050f || high<-.0020f || high>.0287f) return false;
        }
        for(unsigned i=first;i<end;++i) mesh[i].part=float(part);
        return true;
    }
private:
    static constexpr unsigned first=3*32170u,end=3*32278u;
    std::array<LeverFlick,4> flicks{};      // both index fingers, both thumbs
};
}
