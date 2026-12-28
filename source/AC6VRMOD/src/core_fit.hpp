#pragma once
#include "core_cover.hpp"
#include <istream>

namespace ac6 {
struct CoreFit {
    unsigned id{};
    Vec eye{},spine{},neck{},head{},left{},right{};
    static bool known(unsigned model){
        switch(model){
#define AC6_CORE(number,name) case number:
#define AC6_VARIANT(number) case number:
#include "stock_cores.inc"
#undef AC6_VARIANT
#undef AC6_CORE
            return true;
        default:return false;
        }
    }
    // Any model number the game can write into a part name. Which cores were
    // measured is a question for rig::place and known(), not for the geometry.
    bool valid() const {
        if(!id || id>9999) return false;
        for(Vec p:{eye,spine,neck,head,left,right}){
            if(!finite(p) || dot(p,p)>400) return false;
            Vec d=minus(p,eye);
            if(dot(d,d)>36.f) return false;
        }
        return std::abs(eye.x)<.1f && neck.y>eye.y+.49f && head.y>neck.y-.05f &&
               left.x<-.65f && right.x>.65f;
    }
    Vec inCabin(Vec p)const{return plus(eyePoint,minus(p,eye));}
    CoreCover cover()const{
        auto c=CoreCover::fromJoints(inCabin(neck),inCabin(head),inCabin(left),inCabin(right));
        c.core=id;
        if(const float drop=CoreCover::waistDrop(id);drop>0){
            const auto& lid=CoreCover::lid(CoreCover::legs.load(std::memory_order_relaxed));
            c.waist=inCabin({spine.x,spine.y-drop+lid.above,spine.z+lid.ahead});
        }
        if(const auto* h=CoreCover::hang(id)) for(int k=0;k<2;++k)
            c.hangs[k]=inCabin({spine.x+(k?h->out:-h->out),spine.y+h->up,spine.z+h->ahead});
        return c;
    }
    // torso axes are bind-relative, converted to the same right/up/forward
    // convention as the renderer. The game camera is not a torso transform.
    std::optional<Camera> mounted(unsigned model,Camera torso,float unitsPerMetre)const{
        if(model!=id || !valid() || !torso.usable() ||
           !(unitsPerMetre>0 && std::isfinite(unitsPerMetre))) return {};
        Vec d=scale(minus(eye,spine),unitsPerMetre);
        auto delta=plus(scale(torso.right,d.x),plus(scale(torso.up,d.y),scale(torso.forward,d.z)));
        torso.position=plus(torso.position,delta);
        if(!torso.usable()) return {};
        return torso;
    }
    static std::optional<CoreFit> read(std::istream& in){
        CoreFit m;
        if(!(in>>m.id)) return {};
        for(Vec* p:{&m.eye,&m.spine,&m.neck,&m.head,&m.left,&m.right})
            if(!(in>>p->x>>p->y>>p->z)) return {};
        if(!known(m.id) || !m.valid()) return {};
        return m;
    }
};

struct BodySample {
    XrTime time{};
    unsigned model{};
    Camera torso{};
    CoreFit profile{};
    // The renderer may supply a bind-to-world transform instead of a matrix
    // centred on Spine1. These two origins must not be interchanged. In this
    // path the reference point cancels even for estimated garage profiles.
    static std::optional<BodySample> bindPose(XrTime stamp,unsigned id,Camera bind,
                                              const CoreFit& fit,float units){
        if(!stamp || !id || id!=fit.id || !fit.valid() || !bind.usable() ||
           !std::isfinite(units) || units<=0) return {};
        Vec anchor=scale(fit.spine,units);
        bind.position=plus(bind.position,bind.fromXR({anchor.x,anchor.y,-anchor.z}));
        if(!bind.usable()) return {};
        return BodySample{stamp,id,bind,fit,units};
    }
    float bindScale{};
    // Lock the material choice to the bind pose while sockets move.
    std::optional<unsigned> armModes{};
    float tilt{}; // of the basis of `torso` about the eye, up positive: body::pitched
    std::optional<Rot> turn{}; // the whole of it, from the seat's axes to the AC's, once it is more than a tilt: steady::seated
    float sockets{1};          // how much is left of the covers over the roots of the arms: arm_clear.hpp
    CoreCover lining(Vec worldCorrection={},float units=1)const{
        auto c=profile.cover();
        if(armModes){
            c.leftScan=(*armModes&1)!=0;
            c.rightScan=(*armModes&2)!=0;
        }
        Vec d=scale(worldCorrection,1/units);
        const float up=dot(d,torso.up),ahead=dot(d,torso.forward),s=std::sin(tilt),k=std::cos(tilt);
        Vec shift{dot(d,torso.right),up*k+ahead*s,ahead*k-up*s};
        if(turn) shift=rotate(*turn,{dot(d,torso.right),up,ahead});
        c.tilt=tilt;
        c.turn=turn;
        c.sockets=sockets;
        c.neck=minus(c.neck,shift);
        c.port=minus(c.port,shift);
        c.starboard=minus(c.starboard,shift);
        if(dot(c.waist,c.waist)>0) c.waist=minus(c.waist,shift);
        for(Vec& h:c.hangs) if(dot(h,h)>0) h=minus(h,shift);
        return c;
    }
    std::optional<Camera> locate(XrTime frame,float scale)const{
        if(!time || frame!=time || (bindScale && bindScale!=scale)) return {};
        return profile.mounted(model,torso,scale);
    }
};
} // namespace ac6
