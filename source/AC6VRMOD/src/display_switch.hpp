#pragma once
// DISPLAY / SEE-THROUGH: the right one of the two round heads at the lower left of the centre display (BACKLOG 247), a push button that
// stays where it is put. Out: the display as it was. In: behind its writing the outside shows through a thin tint. Every full push of a
// fingertip or a thumb changes it, and it stands as the setting SEE_THROUGH does (view_choice.hpp), whoever has changed that.
// The left head stays decoration. The slot at the right of the plate begins further to the right, that leaves room for the words.
#include "aux_switches.hpp"
#include "finger_push.hpp"
#include "ignition.hpp"
#include "purge_mount.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace ac6 {
struct DisplaySwitch {
    static constexpr int part=90;           // of the mesh
    static constexpr Vec push{0,0,1};       // the plate stands upright and faces the pilot
    static constexpr Vec socket{-.19315f,.47645f,.4893f};   // the middle of its ring (CAB03)
    // So far its face stands out of the ring: free, pushed in to stay, and at its stop under the finger. The stock head has 12.4 mm.
    static constexpr float high=.0165f,low=.0045f,stop=.0025f,round=.00825f;
    static constexpr float moves=.050f;     // seconds from the one to the other

    bool through{};         // how it stands: in, SEE-THROUGH
    int by=-1;              // the hand that has just pushed it, for one update
    bool taken[2]{};        // hands that have something else, or close round the lever below: they go by here
    static constexpr float beside=.040f;    // from that lever. A thumb that means this button has its hand 50 mm and more from it
    bool grips[2]{};        // hands so near that lever: their thumbs do nothing here
    Vec held[2]{};          // as MasterLever::held
    // What a hand has put it to since the add-on asked last: 1 see-through, 0 normal, -1 nothing.
    int take(){return std::exchange(asked,-1);}
    static constexpr float rest(bool in){return in?low:high;}
    static constexpr Vec face(float out){return {socket.x,socket.y,socket.z-out};}
    Vec tip() const {return face(rest(through));}
    // How far it is in from where it stands free, metres: for the shader.
    float in() const {return high-shown;}
    // Its face for a finger, as it stands out and as it stays in. A finger that only goes out must go through neither (FingerPoint).
    static constexpr float half=round+PushSpot::seam;
    static constexpr std::array<PushSpot,2> spots{{
        {part,{socket.x,socket.y,socket.z-high},push,half,half,half,half,false,fingerfeel::rise,0,true},
        {part,{socket.x,socket.y,socket.z-low},push,half,half,half,half,false,fingerfeel::rise,0,true}
    }};
    static constexpr const PushSpot& spot(bool in){return spots[in];}
    void release(){
        for(auto& f:fingers) f.gone();
        under.fill(false);
        by=-1;travel=0;stay={};lets=high;
    }
    bool busy(int side) const {return fingers[size_t(side)].busy() || fingers[size_t(side)+2].busy();}
    // Once per stereo pair, after update(): under a finger it is where that has it, else it springs to its place.
    void swing(float dt){
        if(!(dt>0)) return;
        // It comes out no faster than the finger that has pushed it goes back.
        const float to=std::min(rest(through)+(stop-rest(through))*travel,lets),way=std::min(dt,.1f)/moves*(high-low);
        if(!seen) shown=to;
        seen=true;
        shown+=std::clamp(to-shown,-way,way);
    }
    // Once per stereo pair, with the hands as they are. `setting`: is it see-through. The button goes there whoever has changed it.
    void update(const GlovePose (&poses)[2],float dt,bool live,bool setting){
        by=-1;travel=0;lets=high;
        through=asked>=0?asked==1:setting;
        if(!live || !(dt>0 && dt<=.20f)){release();return;}
        // For a finger it is where that has found it until the finger is out in front of it again: one way in is one push.
        if(std::ranges::none_of(under,[](bool u){return u;}) && std::ranges::none_of(fingers,[](const PushFinger& f){return f.on || f.busy();})) found=through;
        const PushSpot at[1]{spot(found)};
        const std::array<bool,4> was{fingers[0].held,fingers[1].held,fingers[2].held,fingers[3].held};
        int pushed=-1;
        bool clicked=false;
        for(int i=0;i<4;++i){
            const int hand=i%2;
            const auto& g=poses[hand];
            auto& f=fingers[size_t(i)];
            auto tip_=Ignition::point(g,hand,f.on);
            if(i>=2){
                // The thumb of a hand whose forefinger does not point at anything, as at the levers of the small panel.
                if((tip_ && !g.both) || grips[hand] || !g.visible || !g.basis.usable() || g.actuator[3]!=0 || !(g.grip>=0 && g.grip<=1)) tip_.reset();
                else tip_=minus(AuxSwitches::thumbtip(g,hand),held[hand]);
            }
            if(taken[hand]) tip_.reset();
            f.step(tip_,at,g.sway);
            travel=std::max(travel,f.part());
            clicked|=f.fired;
            // One that is down already is not pushed again by another finger.
            bool down=false;
            for(int k=0;k<4;++k) down|=k!=i && was[size_t(k)];
            if(f.fired && pushed<0 && !down) pushed=hand;
            under[size_t(i)]|=f.fired;
            if(under[size_t(i)]){
                const Vec in_=tip_?spot(false).in(*tip_):Vec{};
                under[size_t(i)]=tip_ && in_.z>-PushFinger::off && in_.z<PushFinger::away && spot(false).beside(in_)<=PushFinger::slip;
                if(under[size_t(i)]) lets=std::min(lets,std::clamp(high-in_.z,stop,high));
            }
        }
        travel=stay.see(travel,clicked,dt);
        if(pushed<0) return;
        through=!through;
        asked=through;
        by=pushed;
    }
    // For the hand that is drawn: the finger that is on the face of it.
    FingerTouch touch(int hand) const {
        const auto& f=fingers[size_t(hand)];
        return f.on?FingerTouch{true,face(shown),push,f.depth}:FingerTouch{};
    }
    Vec aside(int hand) const {return fingers[size_t(hand)].aside;}

    // The slot begins so far further to the right, for the words.
    static constexpr float shorter=.052f;
    // Where along the plate, in the stock cabin, is what stands at x now. Round the two heads, whose shade is in the picture of the cabin, and in the
    // 10 mm beside the slot all is as it was; the plain paint between is drawn out. The same in the shader: glassAcross (display_glass.hpp).
    static constexpr float plain=-.1795f,ends_=-.1718f;
    static constexpr float across(float x){return x<plain?x:x>ends_+shorter?x-shorter:plain+(x-plain)*(ends_-plain)/(ends_+shorter-plain);}
    static constexpr float paint(float stock){return .0669f+(stock+.3197f)*.31856f;}     // where the picture of the cabin has that, from side to side
    static constexpr unsigned room=3*24;    // vertices that are added at most
    // The head as the shader knows it, in the copy that is drawn, and the end of the slot. `shell`: the end of the cabin in `mesh`, that moves by what is
    // added. On another mesh all stays as it is.
    static bool map(std::vector<PurgeMount::Vertex>& mesh,unsigned& shell){
        if(mesh.size()<PurgeMount::stockVertices || shell<PurgeMount::stockVertices || shell>mesh.size()) return false;
        for(unsigned i=first;i<last_;++i){
            const auto& v=mesh[i];
            const Vec d=minus(v.pos,socket);
            if(v.part!=5 || !finite(d) || std::abs(d.x)>.0084f || std::abs(d.y)>.0084f || d.z>.0002f || d.z<-.0126f) return false;
        }
        unsigned ends=0;
        for(unsigned i=slotFirst;i<slotLast;++i) ends+=atSlot(mesh[i]);
        if(ends!=slotEnds) return false;
        for(unsigned i=first;i<last_;++i){
            mesh[i].part=float(part);
            // Longer to both sides: pushed in, its foot is still in its ring.
            mesh[i].pos.z=mesh[i].pos.z<socket.z-.006f?socket.z-high:socket.z+.0015f;
        }
        for(unsigned i=slotFirst;i<slotLast;++i) if(atSlot(mesh[i])) mesh[i].pos.x+=shorter;
        // The front of the plate and its two edges, cut where their paint begins and ends to be drawn out.
        std::vector<PurgeMount::Vertex> more;
        for(const unsigned t:plate){
            std::vector<PurgeMount::Vertex> left(mesh.begin()+3*t,mesh.begin()+3*t+3);
            bool own=true;
            for(const float to:{plain,ends_+shorter,1.f}){
                std::vector<PurgeMount::Vertex> in,rest_;
                for(size_t k=0;k<left.size();++k){
                    const auto &a=left[k],&b=left[(k+1)%left.size()];
                    (a.pos.x<=to?in:rest_).push_back(a);
                    if((a.pos.x<=to)!=(b.pos.x<=to)){
                        const auto v=between(a,b,(to-a.pos.x)/(b.pos.x-a.pos.x));
                        in.push_back(v);rest_.push_back(v);
                    }
                }
                for(auto& v:in) v.u=paint(across(v.pos.x));
                for(size_t k=1;k+1<in.size();++k,own=false) for(int c=0;c<3;++c){
                    const auto& v=in[c?k+size_t(c)-1:0];
                    if(own) mesh[3*t+unsigned(c)]=v;else more.push_back(v);
                }
                left=std::move(rest_);
            }
        }
        mesh.insert(mesh.begin()+shell,more.begin(),more.end());
        shell+=unsigned(more.size());
        return true;
    }
    static constexpr unsigned plate[]{58776,58777,58790,58791,58792,58793};    // its front, above it, below it
    static constexpr unsigned first=3*61344u,last_=3*61378u;
    static constexpr unsigned slotFirst=3*58768u,slotLast=3*58918u;
    static constexpr unsigned slotEnds=166;
    static bool atSlot(const PurgeMount::Vertex& v){
        return v.part==5 && v.pos.x>-.165f && v.pos.x<-.137f && v.pos.y>.460f && v.pos.y<.5006f && v.pos.z>.478f && v.pos.z<.670f;
    }
private:
    static PurgeMount::Vertex between(const PurgeMount::Vertex& a,const PurgeMount::Vertex& b,float f){
        const auto mix=[&](float x,float y){return x+f*(y-x);};
        auto v=a;
        v.pos=plus(a.pos,scale(minus(b.pos,a.pos),f));v.normal=plus(a.normal,scale(minus(b.normal,a.normal),f));
        v.u=mix(a.u,b.u);v.v=mix(a.v,b.v);
        return v;
    }
    std::array<PushFinger,4> fingers{};     // both index fingers, both thumbs
    std::array<bool,4> under{};             // it has pushed it, and is not out in front of it again
    CapStay stay;
    float travel{},shown=high,lets=high;    // lets: so far out it can come under that finger
    bool seen{},found{};
    int asked=-1;
};

// How much of the outside shows through: 0 the display as ever, 1 all that the switch gives. Once per stereo pair.
struct DisplayGlass {
    float amount{};
    // `on`: the switch stands so, and the display shows its instruments: not before the start, not while the AC is down.
    void step(bool on,float dt){
        if(!(dt>0)) return;
        const float way=std::min(dt,.1f)/.22f;
        amount=std::clamp(amount+(on?way:-way),0.f,1.f);
    }
    // Where the display is in the picture of this eye, in pixels: left, top, right, bottom. All of it where a corner is beside or behind the eye.
    static std::array<long,4> place(std::span<const Vec> corners,Vec eye,Vec right,Vec up,Vec forward,const float (&lens)[4],long wide,long high){
        float box[4]{1e9f,1e9f,-1e9f,-1e9f};
        for(const Vec& p:corners){
            const Vec d=minus(p,eye);
            const float z=dot(d,forward);
            if(!(z>.02f)) return {0,0,wide,high};
            const float x=(dot(d,right)/z-lens[0])/(lens[1]-lens[0])*float(wide),y=(lens[2]-dot(d,up)/z)/(lens[2]-lens[3])*float(high);
            box[0]=std::min(box[0],x);box[1]=std::min(box[1],y);box[2]=std::max(box[2],x);box[3]=std::max(box[3],y);
        }
        if(corners.empty() || !(std::abs(box[0])<1e6f && std::abs(box[1])<1e6f && std::abs(box[2])<1e6f && std::abs(box[3])<1e6f)) return {0,0,wide,high};
        const auto to=[](float v,long most){return std::clamp(long(v),0l,most);};
        return {to(std::floor(box[0])-2,wide),to(std::floor(box[1])-2,high),to(std::ceil(box[2])+2,wide),to(std::ceil(box[3])+2,high)};
    }
};
}  // namespace ac6
