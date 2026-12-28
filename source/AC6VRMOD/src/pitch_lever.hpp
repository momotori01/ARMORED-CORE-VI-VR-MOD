#pragma once
// PITCH LOCK, the lever at the lower left of the right panel (BACKLOG 98 and 114, docs/cabin_functions.md). Down: the seat never tilts
// (pitch_lock.hpp) and the lamp beside it is green. Up: it tilts with the torso, and the lamp is dark. It stays where it was put, over
// sorties and starts of the game, because it stands as the setting does. A closed hand takes it and moves it; a finger does nothing to
// it. Which hand has it is known in grip_pick.hpp. Here is how the lever goes along; the setting is the add-on's.
#include "purge_mount.hpp"
#include "voice_panel.hpp"

namespace ac6 {
struct PitchLever {
    static constexpr int part=83;           // of the mesh, one after the lever of the volume
    static constexpr Vec up=VoicePanel::up,out=VoicePanel::out;
    static constexpr Vec hinge{.35675f,.481244f,.428424f};      // its axis, behind the panel (CAB03, seat metres)
    static constexpr float over=.314f;      // radians from locked, where the stock lever stands, up to free
    // The grip, with the lever down, from the axis. Along up: its lower edge, middle and upper edge. Along out: its front, and the slope at
    // the lower edge. To the side: half of its width.
    static constexpr float bottom=-.0372f,middle=-.0123f,top=.0128f,face=.0986f,slope=.0902f,half=.0110f;

    bool locked=true;       // the end that it was at last. Between the ends nothing has changed yet
    int by=-1;              // the hand that has just brought it to an end, for one update: it clicks
    // Radians up from where it is locked, as it is drawn: for the shader, and for the glove that holds it.
    float angle() const {return lean;}
    float lamp() const {return locked?1.f:0.f;}
    // A place on the grip, metres from the axis with the lever down; seat metres as the lever stands now.
    static Vec turned(float along,float high,float angle){
        const float c=std::cos(angle),s=std::sin(angle);
        return plus(hinge,plus(scale(up,along*c+high*s),scale(out,high*c-along*s)));
    }
    Vec tip() const {return turned(middle,face,lean);}
    // What a hand has put it to since the add-on asked last: 1 locked, 0 free, -1 nothing.
    int take(){return std::exchange(asked,-1);}

    // Once per stereo pair. `holder`: the hand that has the lever, or -1; `at`: a place on that hand, always the same one, in seat metres.
    // `setting`: is it locked. The lever goes there whoever has changed it. Without `live` nobody holds it.
    void update(int holder,Vec at,float dt,bool live,bool setting){
        by=-1;
        const bool was=locked;
        locked=asked>=0?asked==1:setting;
        if(!(dt>0 && dt<=.2f)){         // no time that can be used: as after a release
            held=-1;
            if(!loose || !seen) lean=pull=end(locked);
            seen=true;
            return;
        }
        if(!live || holder>1 || !finite(at)) holder=-1;
        const float height=dot(minus(at,hinge),up);
        if(!loose && locked!=was) pull=end(locked);     // somebody else has changed it
        if(holder>=0){
            // It goes with the hand, not after it: past an end nothing is saved up, on the way back it comes along at once.
            const float gone=held==holder?height-last:0;
            if(std::abs(gone)<jump) pull=std::clamp(pull+gone/face,0.f,over);
            last=height;
            hand=holder;
            if(!loose && std::abs(pull-end(locked))>leave) loose=true;
        }else if(loose) pull=pull<=.5f*over?0:over;     // let go, or lost: on to the nearer end
        held=holder;
        const float to=loose?pull:end(locked),way=over*std::min(dt,.1f)/.06f;
        lean=!seen || std::abs(to-lean)<=way?to:lean+std::copysign(way,to-lean);
        seen=true;
        if(!loose) return;
        // An end draws it in over the last 3 mm.
        for(const float stop:{0.f,over}) if(std::abs(pull-stop)<=catches && std::abs(lean-stop)<=catches){
            lean=pull=stop;
            loose=false;
            by=hand;
            if((stop==0)!=locked){locked=!locked;asked=locked;}
            break;
        }
    }
    // The lever as the shader knows it, in the copy that is drawn (see PanelButtons::map). On another mesh it stays decoration.
    static bool map(std::vector<PurgeMount::Vertex>& mesh){
        if(mesh.size()<PurgeMount::stockVertices) return false;
        for(unsigned i=first;i<last_;++i){
            const auto& v=mesh[i];
            const Vec d=minus(v.pos,hinge);
            const float along=dot(d,up),high=dot(d,out);
            if(v.part!=0 || !finite(d) || std::abs(d.x)>.0116f || along<-.0385f || along>.0136f || high<.0430f || high>.0994f) return false;
        }
        for(unsigned i=first;i<last_;++i) mesh[i].part=float(part);
        return true;
    }
private:
    static constexpr unsigned first=3*34254u,last_=3*34360u;
    // Radians: so far from an end the end takes it, and so far from it the hand has it free again (3 and 6 mm at the grip).
    static constexpr float catches=.031f,leave=.062f;
    static constexpr float jump=.12f;       // metres in one frame: no hand, the tracking
    static float end(bool locked){return locked?0.f:over;}
    float lean{};           // as it is drawn
    float pull{};           // where the hand has it
    float last{};           // height of that hand along the panel, one update ago
    int held=-1,hand=-1;    // the hand that has it now; the one that had it last
    int asked=-1;
    bool loose{};           // off its ends
    bool seen{};
};
}  // namespace ac6
