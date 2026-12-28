#pragma once
// The ribbed wheel beside the two rockers of ARM TRACE (docs/cabin_functions.md, BACKLOG 121). A fingertip laid on it and drawn down
// puts both rockers down, drawn up both up. It lines them up, whatever they were; it never swaps them. Here the wheel and the finger;
// the rockers are armtrace::Panel's. Nothing holds up a real hand, so what counts is the way of the fingertip between two pictures,
// as in finger_push.hpp: it may go in deeper than the wheel, and it is still that stroke.
#include "voice_panel.hpp"

namespace ac6::armtrace {
class TraceDial {
public:
    // Of CAB03, seat metres: what stands out of the panel is the upper third of a wheel of 32 ribs.
    static constexpr Vec axis{.41895f,.530179f,.392347f};
    static constexpr float radius=.0306f,half=.0077f,rib=.1963495f;     // metres, metres, radians
    static constexpr float stroke=.010f;        // so far along it, and it has done its work
    static constexpr float wide[2]={.0180f,.0124f};     // beside its middle a finger still means it: on the right begin the rockers
    static constexpr float drift=.0100f;        // on it, so much further
    static constexpr float touches=.0030f,leaves=.0100f;    // in front of its face: between two pictures a quick finger was nearer
    static constexpr float rise=.0050f;         // so far in front of its top the finger has to be before it can lay itself on it
    static constexpr float notch=.5f*rib*radius;            // a rib, or a gap, has gone by under the finger: 3 mm

    bool rattled[2]{};  // that, in this update
    // The wheel as it is drawn, in radians, up is more. All ribs are alike: never more than half a rib.
    float angle() const {return turned;}
    bool on(int hand) const {return fingers[hand].on;}
    static Vec top(){return plus(axis,scale(VoicePanel::out,radius));}
    void release(){for(auto& f:fingers) f={};rattled[0]=rattled[1]=false;}

    // Once per stereo pair with the real fingertip; none = no finger that points, or one that has something else.
    // 1 = drawn up, -1 = drawn down, 0 = nothing yet. One touch does it once.
    int step(int hand,const std::optional<Vec>& tip,const CabinSway& sway={}){
        auto& f=fingers[hand];
        rattled[hand]=false;
        if(!tip || !finite(*tip)){f={};return 0;}
        const Vec d=minus(*tip,axis);
        const Vec p{d.x,dot(d,VoicePanel::up),dot(d,VoicePanel::out)};
        if(const Vec v=sway.at(*tip);f.seen && dot(v,v)>0){
            // The wheel that goes by under a finger with its panel is not drawn along by that.
            const Vec by{v.x,dot(v,VoicePanel::up),dot(v,VoicePanel::out)};
            f.last=plus(f.last,by);f.landed=plus(f.landed,by);
            f.at+=by.y;f.high+=by.y;f.low+=by.y;
        }
        const Vec way=minus(p,f.last);
        const float length=std::sqrt(dot(way,way));
        if(!f.seen || length>=PushFinger::jump){f={};f.seen=true;f.last=p;place(f,p,false);return 0;}
        // Millimetre by millimetre: a fast finger lands, draws and leaves within two pictures.
        const Vec from=f.last;
        const int steps=std::max(1,int(std::ceil(length*1000)));
        int done=0;
        for(int k=1;k<=steps;++k) if(const int now=place(f,plus(from,scale(way,float(k)/float(steps))),fingers[!hand].on,&rattled[hand])) done=now;
        f.last=p;
        return done;
    }
private:
    struct Finger {
        Vec last{},landed{};        // from the axis: across, up the panel, out of it
        float at{},high{},low{},deep{},rubbed{};
        bool seen{},clear{},on{},done{};
    } fingers[2];
    float turned{};

    int place(Finger& f,Vec p,bool other,bool* rattle=nullptr){
        const float r=std::sqrt(p.y*p.y+p.z*p.z);
        if(f.on){
            if(r>radius+leaves || p.x<-wide[0]-drift || p.x>wide[1]+drift || std::abs(p.y)>.034f || p.z<-.060f){f.on=f.clear=false;return 0;}
            const float by=p.y-f.at;
            f.at=p.y;
            turned=std::remainder(turned+by/radius,rib);
            f.rubbed+=by;
            if(std::abs(f.rubbed)>=notch){
                f.rubbed-=std::copysign(notch,f.rubbed);
                if(rattle) *rattle=true;
            }
            f.high=std::max(f.high,p.y);
            f.low=std::min(f.low,p.y);
            f.deep=std::max(f.deep,f.landed.z-p.z);
            if(f.done) return 0;
            // Along the wheel, more than across it, and more than a finger does that is only poked at it, goes on behind the panel and comes back.
            const float need=std::max({stroke,std::abs(p.x-f.landed.x),std::min(.020f,.7f*f.deep)});
            const int to=f.high-p.y>=need?-1:p.y-f.low>=need?1:0;
            f.done=to!=0;
            return to;
        }
        // From in front of it only. A hand that goes along the panel crosses it, one that has gone in beside it comes at its flank.
        const bool near_=std::abs(p.x)<=.032f && std::abs(p.y)<=.045f;
        if(p.z>=radius+rise || !near_) f.clear=near_;
        else if(r<=radius+touches){
            f.on=f.clear && !other && p.x>=-wide[0] && p.x<=wide[1] && std::abs(p.y)<=.026f && p.z>0;
            f.clear=false;
            f.done=false;
            f.landed=p;
            f.high=f.low=f.at=p.y;
            f.deep=f.rubbed=0;
        }
        return 0;
    }
};
} // namespace ac6::armtrace
