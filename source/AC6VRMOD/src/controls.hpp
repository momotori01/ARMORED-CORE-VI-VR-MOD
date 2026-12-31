#pragma once
#include "hand_hold.hpp"
#include "stereo.hpp"
#include "cabin_sway.hpp"
#include "body_size.hpp"
#include "lever_feel.hpp"
#include <limits>

namespace ac6 {
// Cockpit::track converts each XR nanosecond interval to float seconds.
// Account for rounding once at the deadline, never once per frame.
inline bool switchTimeReached(double seconds,float deadline){
    return seconds>=double(deadline)*(1.-std::numeric_limits<float>::epsilon());
}
constexpr Vec eyePoint{0,1.05f,-.28f};
// Six degrees towards the nose (+Z). Keep both pivots on their fixed bases.
constexpr float restSin=.104528463f,restCos=.994521895f;
constexpr Vec leverPivot(int i){return {i?.369f:-.369f,.499f,.155f};}
constexpr Vec neutralGrip(int i){
    auto p=leverPivot(i);
    return {p.x,p.y+.177f*restCos,p.z+.177f*restSin};
}
constexpr Vec grips[2]={neutralGrip(0),neutralGrip(1)};
inline XrVector2f leverSlope(XrVector2f axis){
    // Rotate the full travel around the rest angle, then encode X/Y and Z/Y
    // for the shared glove and vertex shader basis. Y stays positive at full travel.
    float z=axis.y*.46f,y=restCos-z*restSin;
    return {axis.x*.46f/y,(restSin+z*restCos)/y};
}
// TWIST STICK: the right stick turns about the column its grip is built around, as the wrist does, by up to 25 degrees
// either way. A wrist round an upright stick bends further inwards than outwards; the narrower side sets the travel, so
// that both turn alike. The first 4 degrees are rest, and up to 3 more while the stick is pushed or pulled: a stiff wrist
// turns with the forearm. (Chosen with a simulated arm.) The shader of the cabin has the same column.
constexpr float twistRest=4*.0174532925f,twistMore=3*.0174532925f,twistFull=25*.0174532925f;
constexpr Vec twistFoot(int i){return {i?.361f:-.361f,.515f,.129f};}
constexpr Vec twistColumn{0,.99520647f,.09779630f}; // of the stored stick, before it leans
// About a unit axis in the cabin's frame. Positive about an upright one: to the right.
inline Vec turned(Vec v,Vec axis,float angle){
    const float s=std::sin(angle),c=std::cos(angle);
    return plus(plus(scale(v,c),scale(cross(axis,v),s)),scale(axis,dot(axis,v)*(1-c)));
}
struct HandInput {
    Vec position{};
    float pressure{};
    bool tracked{},force{};
    Rot rotation{0,0,0,1};
    float trigger{};
    bool oriented{};
    XrVector2f stick{};
    bool click{};
    Vec inSeat(const XrPosef& anchor) const {
        Vec delta=rotate(inverse(anchor.orientation),minus(position,anchor.position));
        return plus(eyePoint,Camera{}.fromXR(minus(delta,{0,0,2})));
    }
    bool primary{},secondary{}; // the lower and the upper button: A and B, on the left X and Y (what they do: typeA in pad.hpp)
    // Its controller answers, but nobody sees where it is: for how long, in seconds. What it presses is true, its place is not.
    // Only for a hand on a stick, and under ARM TRACE.
    float unseen{};
    float fingers=-1;      // how far they are closed, where a controller feels that; -1: it does not
    HandHold hold{};       // how the hand lies on this controller (hand_hold.hpp). The place above stays that of the grip pose
    float touch=-1;        // 1 a finger lies on the trigger, 0 none does, where a controller feels that; -1: it does not
    float thumb=-1;        // 0 clear of all four touch surfaces, 1 touching, -1 unknown. Visual only.
};
// Where the cabin is for a hand. `seen`: as it is drawn, for whoever reaches for what he sees. `level`: as it stands under a pilot who sits upright, which nothing
// of the AC moves: what a hand does with something that it holds is measured there, so it is the hand's own and nothing of the cabin's (BACKLOG 177, PITCH LOCK).
// Without a lean the two are the same.
struct Stands {
    XrPosef seen{},level{};
    Stands(const XrPosef& both):seen(both),level(both){}
    Stands(const XrPosef& drawn,const XrPosef& upright):seen(drawn),level(upright){}
    explicit Stands(const Pair& p):seen(p.cabin()),level(p.anchor()){}
    bool leans() const {
        const auto &a=seen.orientation,&b=level.orientation;
        return a.x!=b.x || a.y!=b.y || a.z!=b.z || a.w!=b.w;
    }
    // A stick can be taken where it is seen, and where it is when nothing leans: who knows his way does not look. The hand in the one where it is nearer to the
    // stick of this side, in metres of the cabin. `slide`: how far the deck of that stick stands to the side.
    Vec hand(const HandInput& h,int i,float slide=0) const {
        const Vec at=plus(grips[i],{slide,0,0}),a=h.inSeat(seen),b=h.inSeat(level),d=minus(a,at),e=minus(b,at);
        return dot(e,e)<dot(d,d)?b:a;
    }
};
// A cabin that leans carries what is in it past a hand that keeps still, and that hand means none of it. What is `there` counts when the hand has gone `far_` by its own
// way since it came. In a cabin that does not lean it is always the hand that has come.
struct CameBy {
    static constexpr float far_=.04f;
    bool step(const HandInput& h,bool there,const Stands& at){
        const Vec p=h.inSeat(at.level);
        if(!there || !std::isfinite(dot(p,p))){from=p;came=false;return false;}
        const Vec d=minus(p,from);
        came=came || !at.leans() || !(dot(d,d)<far_*far_);
        return came;
    }
private:
    Vec from{};             // the hand when nothing was there yet
    bool came{};
};
struct GlovePose {
    Camera basis{};
    float index{},grip{};
    bool visible{};
    std::array<float,4> actuator{};
    std::array<float,2> press{}; // of the two buttons of the stick, 0..1: the thumb is on its way
    float closing=-1;            // the fingers as they were shown last; -1: not yet
    // A forefinger that lies on its trigger is seen bent by 30 % (BACKLOG 227). Whoever asks where the finger of a hand would end, before the hand has been posed, asks here:
    // a trigger that is felt has the bent one, any other hand is taken for one that points.
    static constexpr float resting=.15f+.85f*.30f;
    static float pointing(const HandInput& h,float index){return h.touch>0?resting:std::min(index,.35f);}
    bool both{};                 // that finger is bent, and the thumb is no less there than it: both work the cabin. Set by FingerPoint
    float straight{};            // of a hand that has a stick on it: how far the index is off the trigger, for a button (BACKLOG 160)
    CabinSway sway{};            // what of its way since the last picture is the cabin's and not its own (BACKLOG 177). Set by Cockpit::track
    // The fingers of a free hand need a moment to close and to open: the grip of a wand only says open or shut.
    void close(bool held,float dt){
        if(!visible){closing=-1;return;}
        if(!held && closing>=0 && std::isfinite(closing)) grip=closing+(grip-closing)*(1-std::exp(-std::clamp(dt,0.f,.1f)/.03f));
        closing=grip;
    }
    void reach(bool held,bool first,bool second,float dt){
        // One thumb: with both pressed it is on the first.
        const float to[2]{held && first?1.f:0.f,held && second && !first?1.f:0.f};
        const float part=held?1-std::exp(-std::clamp(dt,0.f,.1f)/.028f):1.f;
        for(int k=0;k<2;++k){
            press[k]+=(to[k]-press[k])*part;
            if(std::abs(press[k]-to[k])<.004f) press[k]=to[k];
        }
    }
    void onHandle(int i,XrVector2f axis,bool click=false,float twist=0){
        if(!visible) return;
        // Mirror the mesh and grip. Keep the axes in the pilot's coordinates.
        Vec pivot=leverPivot(i);
        Vec contact=GlovePose::contact(i);
        auto unit=[](Vec v){return scale(v,1.f/std::sqrt(dot(v,v)));};
        auto slope=leverSlope(axis);
        Vec up=unit({slope.x,1,slope.y});
        Vec right=unit(cross(up,{0,0,1}));
        Vec forward=cross(right,up);
        auto lean=[&](Vec v){return plus(scale(right,v.x),plus(scale(up,v.y),scale(forward,v.z)));};
        if(twist!=0){
            // First about the stick's own column, then with it: the hand stays on the grip as it lies there.
            contact=plus(twistFoot(i),turned(minus(contact,twistFoot(i)),twistColumn,twist));
            auto side=[&](Vec v){return lean(turned(v,twistColumn,twist));};
            basis={side({1,0,0}),side({0,1,0}),side({0,0,1}),plus(pivot,lean(minus(contact,pivot)))};
        }else basis={right,up,forward,plus(pivot,lean(minus(contact,pivot)))};
        // Only the index follows the trigger after the fingers have closed.
        index=.691f+.05f*actuator[2];
        grip=1;
        actuator[3]=click?2.f:1.f;
    }
    // The stick is on the glove, wherever that is: the hand lies round it as on the mount. The point of the hand that `basis` tells of is
    // the same in both (`contact`). `points`: FingerPoint::amount. Last, when nothing asks any more whether this hand is free. `further`:
    // what FingerPoint has put on, for its straight finger ends elsewhere than that of a free hand; the hand itself is where it is.
    static constexpr Vec contact(int i){return {i?.385f:-.385f,.661f,.121f};}
    void onGlove(float points,bool click,Vec further={}){
        if(!visible) return;
        basis.position=minus(basis.position,further);
        straight=std::clamp(points,0.f,1.f);
        grip=1;
        actuator[2]*=1-straight;
        actuator[3]=click?2.f:1.f;
    }
    // On the way to where another one is: the stick comes off its mount, or goes back to it, in the hand (LeverDetach::Side::drawn).
    void between(const GlovePose& to,float part){
        if(!visible || !to.visible || !basis.usable() || !to.basis.usable() || !(part>0)) return;
        part=std::min(part,1.f);
        const auto mix=[&](Vec a,Vec b){return plus(scale(a,1-part),scale(b,part));};
        const Vec f=mix(basis.forward,to.basis.forward),u=mix(basis.up,to.basis.up);
        const float long_=std::sqrt(dot(f,f));
        const Vec ahead=scale(f,1/std::max(long_,1e-6f)),side=cross(u,ahead);
        const float wide=std::sqrt(dot(side,side));
        basis.position=mix(basis.position,to.basis.position);
        if(long_<.1f || wide<.1f){if(part>.5f){basis.right=to.basis.right;basis.up=to.basis.up;basis.forward=to.basis.forward;}return;}    // half a turn apart
        basis.forward=ahead;
        basis.right=scale(side,1/wide);
        basis.up=cross(basis.forward,basis.right);
    }
    // Out of sight, but on its stick: onHandle() says where.
    void unseen(const HandInput& h){
        visible=true;
        basis={};
        actuator={0,0,std::clamp(h.trigger,0.f,1.f),0};
    }
    void update(const HandInput& h,const XrPosef& anchor){
        visible=both=false;
        straight=0;
        actuator={};
        if(!h.tracked || !h.oriented || !finite(h.position) || !std::isfinite(h.pressure) ||
           h.pressure<0 || h.pressure>1 || !std::isfinite(h.trigger)) return;
        auto q=h.rotation;
        if(!(std::abs(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w-1)<.001f)) return;
        auto axis=[&](Vec v){return Camera{}.fromXR(rotate(inverse(anchor.orientation),rotate(q,v)));};
        basis=h.hold.lay({axis({1,0,0}),axis({0,1,0}),axis({0,0,-1}),h.inSeat(anchor)});
        auto offset=minus(basis.position,eyePoint);
        visible=basis.usable() && dot(offset,offset)<2.25f;
        if(!visible) return;
        float x=h.stick.x,y=h.stick.y;
        if(!std::isfinite(x) || !std::isfinite(y) || std::abs(x)>1 || std::abs(y)>1) x=y=0;
        float norm=std::sqrt(x*x+y*y);
        float scale=norm>.08f?std::min(1.f,(norm-.08f)/.92f)/norm:0.f;
        actuator={x*scale,y*scale,std::clamp(h.trigger,0.f,1.f),0.f};
        // Match the Enshrouded finger response. Touch squeeze uses travel.
        index=.15f+.85f*std::clamp((h.trigger-.05f)/.76f,0.f,1.f);
        // A force begins only after the fingers have closed, so where they are felt that counts as well.
        grip=.15f+.85f*std::min(1.f,std::max(h.pressure/(h.force?.08f:.8f),h.fingers>0?h.fingers:0.f));
    }
};
// The drawn glove on its way between what the hand holds and the hand itself. As a rule those are a few centimetres apart, and it is there at once. Under a cabin that
// leans (Stands) it is up to half a metre: then the glove goes, and works nothing until it is back at its hand. Once for each pair of pictures, first step(), then show().
struct GloveWay {
    static constexpr float quick=.12f,slow=.25f,close=.15f,speed=2;     // seconds, for `close` metres and at most; and m/s for what is more than that
    float part=1;               // of the way
    // `g`: where the glove belongs now, over a deck that stands `slid` to the side. `has`: what the hand holds, 0 nothing, 5 a stick that is off its mount; from that and
    // back to it the stick has a way of its own (LeverDetach::Side::drawn). `own`: the glove at the hand. True: it is on its way.
    bool step(const GlovePose& g,float slid,int has,const GlovePose& own,bool leans,float dt){
        const int was=std::exchange(had,has);
        const bool sees=own.visible && own.basis.usable(),saw=std::exchange(there,sees);
        const Vec hand=sees?std::exchange(at,own.basis.position):at;
        if(!g.visible || !g.basis.usable() || !last.visible){part=1;leant=leans;last={};return false;}
        const bool holds=has!=0 && has!=5;
        leant=leant || leans;
        if(has!=was && leant && !(has==1 && was==5) && !(has==5 && was==1)){
            follows=holds && part>=1;
            from=last;
            const Vec d=minus(plus(g.basis.position,{slid,0,0}),from.basis.position);
            time=std::clamp(quick+(std::sqrt(dot(d,d))-close)/speed,quick,slow);
            part=0;
        }
        if(part<1){
            part=std::min(1.f,part+std::clamp(dt,0.f,.1f)/time);
            if(follows && sees && saw) from.basis.position=plus(from.basis.position,minus(own.basis.position,hand));     // it has not stood still meanwhile
        }else if(!holds && !leans) leant=false;
        return part<1;
    }
    // The pose that is drawn, when nothing asks any more where the hand is.
    void show(GlovePose& g){
        if(part<1){
            g.between(from,1-part*part*(3-2*part));
            if(!had) g.actuator[3]=0;
        }
        last=g;
    }
private:
    GlovePose from{},last{};
    Vec at{};                   // the glove at the hand, in the picture before,
    bool there{};               // if that was seen
    float time=quick;
    int had{};
    bool leant{},follows{};     // the cabin has leaned since the hand was free, and at its place
};
// A hand that holds a stick. It takes hold with a squeeze. It lets go when it opens, and that is not where the squeeze ends: an Index
// feels the fingers long before they press, and a hand that rests on a stick still holds it. What it says of an open hand is not
// always nothing. The least of the time before the grip counts, and a controller whose fingers have never been felt to open goes by
// the squeeze.
struct Squeeze {
    static constexpr float light=.25f,open=.20f,worn=.50f;
    float bare=1,low=1;     // of an open hand; and since the last grip
    float most=0;           // of the hand that holds
    static constexpr float on(bool force){return force?.10f:.75f;}
    // A tired hand on a Touch grip: a third of its travel still holds.
    static constexpr float off(bool force){return force?.05f:.35f;}
    static bool felt(const HandInput& h){return h.force && h.fingers>=0 && h.fingers<=1;}
    bool touches(const HandInput& h) const {return felt(h) && bare<=worn && h.fingers>std::clamp(bare+open,light,worn);}
    void free(const HandInput& h){if(felt(h)) low=std::min(low,h.fingers);}
    void taken(){if(low<=worn) bare=low;low=1;most=0;}
    void holds(const HandInput& h){if(felt(h)) most=std::max(most,h.fingers);}
    // Most of the hand has come off, though less than `touches` asks for (StickLeave).
    bool fell(const HandInput& h) const {return felt(h) && h.fingers<worn && most-h.fingers>=.6f;}
};
struct Handle {
    bool down{},latched{},blocked{};
    bool twist{};          // sideways is the turn of the wrist, not the tilt
    bool early{};          // taken before the power was on: it says nothing until it is moved on purpose (Levers::early)
    XrVector2f dead{};     // and how it stood when the power came
    bool homes{};          // more than that: only the middle wakes it (Levers::early)
    Vec start{};
    std::optional<Rot> from; // the hand in the seat when it took hold
    XrVector2f axis{};     // sideways to the right, ahead
    XrVector2f leans{};    // how far the hand has leaned over, radians the same ways
    XrVector2f seen{};     // the same when the hand was last seen
    Vec went{};            // how far the hand had come from where it took hold: that says nothing (BACKLOG 221)
    Vec lies{};            // the cabin leaned when the hand took the stick where it was seen: so far that was from where it is upright
    bool relaid{};         // the cabin was laid anew round the hand, which goes on from there (Levers::relay)
    bool kept{};           // held while nobody saw the cabin (Levers::keep)
    float swings{};        // of a stick that twists: how far the hand is turned, radians
    leverfeel::Walk walk;  // of the left one
    leverfeel::Stage stage=leverfeel::stages[0][3];     // how it answers: the pilot's choice (leverfeel::stage). Here the right one as it was before there was any, too
    leverfeel::Stage acts=stage; // and as it is just now: chosen anew while the hand holds the stick, that goes over in a fifth of a second (ease)
    float nearer=1;        // so what was 1 of the way with Stage::reach 1 is this much of it now: every angle at which something begins stays where it is
    bool measuredLean{}; // a fresh, tracked orientation, never a held sample
    bool thumb{};          // no hand moves it: its axis is that of a thumbstick, which goes to the game as it is
    Squeeze feel;
    std::optional<bool> forceSource;
    // How the stick stands: its tilt, and its turn about the column in radians.
    XrVector2f lean() const {return twist?XrVector2f{0,axis.y}:axis;}
    float turn() const {return twist?axis.x*twistFull:0.f;}
    // A stick that is held goes by how far the hand has turned since it took hold, and by nothing else (BACKLOG 221). In a fight the body slides
    // about, and a hand that has gone ten centimetres with it pushes nothing; an angle is easy to keep. Each way has an end of its own, at about
    // half of what the pilot's hands do at most (measured on 2026-12-27, both of them: ahead 34 to 49 degrees, back 28 to 44, to the sides 38 to 66).
    static constexpr float leanRest=1*.0174532925f,aheadFull=20*.0174532925f,backFull=17*.0174532925f,sideFull=24*.0174532925f;
    // A forearm that rolls to the side nods as well, by a seventh of it and more. So much of the greater way is nothing yet of the lesser one; at
    // 45 degrees between the two all is as it is.
    static constexpr float strays=.25f;
    // Stage::sooner, of the way that the stick leans with Stage::reach 1: the same part of it whichever way.
    float sooner() const {return twist?0:acts.sooner/(sideFull-leanRest);}
    static XrVector2f straight(XrVector2f v,bool back=false){       // back: what comes out as `v`
        const float x=std::abs(v.x),y=std::abs(v.y),most=std::max(x,y),least=std::min(x,y);
        if(!(least>0)) return v;
        const float part=least/most,to=back?strays+part*(1-strays):std::max(0.f,(part-strays)/(1-strays)),size=std::hypot(1.f,part)/std::hypot(1.f,to);
        return x>=y?XrVector2f{v.x*size,std::copysign(x*to*size,v.y)}:XrVector2f{std::copysign(y*to*size,v.x),v.y*size};
    }
    // A twisted stick is leant ahead and back alone. A wrist that turns nods a little: the rest grows with the turn.
    static constexpr float pushRest=3*.0174532925f,pushMore=3*.0174532925f;
    static constexpr float end(float ahead){return ahead<0?backFull:aheadFull;}
    // The other way round, for a made-up hand: its lean to the right and ahead, radians, when the stick says `to`,
    static XrVector2f leanBy(XrVector2f to){
        to=straight(to,true);
        const float part=std::hypot(to.x,to.y);
        if(!(part>0)) return {};
        const XrVector2f way{to.x/part*sideFull,to.y/part*end(to.y)};
        const float full=std::hypot(way.x,way.y),by=(leanRest+(full-leanRest)*std::min(1.f,part))/full;
        return {way.x*by,way.y*by};
    }
    // and for a twisted one its turn to the right and its lean ahead.
    static XrVector2f twistedBy(XrVector2f to){
        const float x=std::min(1.f,std::abs(to.x)),y=std::min(1.f,std::abs(to.y)),more=twistMore*y;
        const float turn=x>0?(x*(twistFull-twistRest-more)+twistRest+more)/(1+more*(1-x)/twistFull):0.f,rest=pushRest+pushMore*turn/twistFull;
        return {std::copysign(turn,to.x),y>0?std::copysign(rest+(end(to.y)-rest)*y,to.y):0.f};
    }
    static Rot times(Rot a,Rot b){
        const Vec u{a.x,a.y,a.z},v{b.x,b.y,b.z},w=plus(cross(u,v),plus(scale(v,a.w),scale(u,b.w)));
        return {w.x,w.y,w.z,a.w*b.w-dot(u,v)};
    }
    // That hand has turned so since it took hold, in the axes of the seat.
    static Rot turnFor(XrVector2f to,bool twisted){
        const XrVector2f by=twisted?twistedBy(to):leanBy(to);
        if(twisted) return times({-std::sin(by.y/2),0,0,std::cos(by.y/2)},{0,-std::sin(by.x/2),0,std::cos(by.x/2)});
        const float angle=std::hypot(by.x,by.y),k=angle>0?std::sin(angle/2)/angle:0.f;
        return {-by.y*k,0,-by.x*k,std::cos(angle/2)};
    }
    void clear(bool requireRelease=false){
        down=latched=early=homes=relaid=kept=false;
        blocked=requireRelease;
        axis=seen=leans={};
        measuredLean=false;
        went=lies={};
        from.reset();
        
        walk={};
    }
    // Looking up or back takes the hands out of the sight of a headset's cameras. A stick that was held stays held as long
    // as the hand stays closed: it stands as it was last seen for `keep` seconds, then goes back to the middle. Walking on
    // is what a pilot who looks round wants; a turn that nobody sees end is not. To take hold the hand has to be seen.
    // How far the hand goes does not matter: only a hand that opens lets go (BACKLOG 137).
    static constexpr float walkOn=4,turnOn=.5f,back=.25f;
    // `anchor`: the cabin as it stands upright. Whatever leans, nothing but the hand moves a stick that is held. `shown`: this hand in the cabin as it is drawn, if that leans.
    void update(const HandInput& hand,Vec grip,const XrPosef& anchor,bool toggle,float keep=turnOn,const Vec* shown=nullptr){
        const bool unseen=!hand.tracked && hand.unseen>0 && latched;
        if(!(hand.tracked || unseen) || !finite(hand.position) || !std::isfinite(hand.pressure) ||
            hand.pressure<0 || hand.pressure>1){clear(true);return;}
        Vec p=unseen?grip:hand.inSeat(anchor);
        if(!finite(p)){clear(true);return;}
        // A profile change can switch between Index force and squeeze travel
        // without an untracked frame. The old release and centre no longer apply.
        if(forceSource.has_value() && *forceSource!=hand.force){clear(true);feel={};}
        forceSource=hand.force;
        const float on=Squeeze::on(hand.force),off=Squeeze::off(hand.force);
        if(hand.pressure<=off) blocked=false;
        // On toggle the hand may rest: there it is the squeeze that counts, both times.
        bool pressed=!blocked && (down?hand.pressure>off || (!toggle && latched && feel.touches(hand)):hand.pressure>=on);
        Vec gap=minus(p,grip);
        if(pressed && !down){
            const Vec off=shown?minus(*shown,grip):gap;
            const bool looked=dot(off,off)<dot(gap,gap);        // it is nearer to where the stick is seen
            if(toggle && latched) latched=false;
            else if((looked?dot(off,off):dot(gap,gap))<.15f*.15f){latched=true;start=p;lies=looked?minus(p,*shown):Vec{};from.reset();relaid=false;walk={};acts=stage;feel.taken();}
        }
        down=pressed;
        if(!toggle && !down) latched=false;
        if(!latched) feel.free(hand);
        else if(!unseen) feel.holds(hand);
        axis={};
        measuredLean=false;
        if(!latched) return;
        if(unseen){
            const float left=std::clamp(1-(hand.unseen-keep)/back,0.f,1.f);
            axis={seen.x*left,seen.y*left};
            return;
        }
        if(std::exchange(relaid,false)){start=minus(p,went);if(from) from=again(hand,anchor);}
        went=minus(p,start);
        seen=axis=leaning(hand,anchor);
    }
    // Once per picture. The middle is where the hand took hold, for as long as it holds: nothing moves it (BACKLOG 221).
    void ease(float dt,bool walks){
        // Another stage while the hand leans: neither the view nor the stick in the hand is to go over in one picture.
        const float left=latched?std::exp(-std::max(0.f,dt)/.06f):0.f,apart=std::max(std::abs(acts.reach-stage.reach),std::abs(acts.round-stage.round));
        const leverfeel::Stage was=std::exchange(acts,stage);
        if(left>0 && apart>.005f){
            acts.reach+=(was.reach-stage.reach)*left;
            acts.round+=(was.round-stage.round)*left;
            acts.sooner+=(was.sooner-stage.sooner)*left;
        }
        if(!latched || early) walk={};
        else if(walks) walk.step(axis,measuredLean,dt,acts,nearer);
    }
    void shift(Vec d){if(latched) start=plus(start,d);}
    // The stick is upright where the hand has it now: what it is mounted on has come to the hand.
    void recentre(){if(latched){start=plus(start,went);went={};from.reset();relaid=false;axis=seen=leans={};walk={};}}
    // And bit by bit it is upright where the hand holds it: `part` of the way there, all but that lean.
    void settle(float part,XrVector2f less={}){
        if(!latched || !(part>0 && part<=1)) return;
        start=plus(start,scale(went,part));
        went=scale(went,1-part);
        if(!from) return;
        const Rot q=turnedBy.w<0?Rot{-turnedBy.x,-turnedBy.y,-turnedBy.z,-turnedBy.w}:turnedBy;
        const float s=std::sqrt(q.x*q.x+q.y*q.y+q.z*q.z),angle=s>1e-5f?2*std::atan2(s,q.w)/s:0.f;
        // The turn as one vector in the axes of the headset, where a lean to the right goes about -Z and one ahead about -X.
        const Vec by{(q.x*angle+less.y)*part,q.y*angle*part,(q.z*angle+less.x)*part};
        const float size=std::sqrt(dot(by,by));
        if(!(size>1e-6f)) return;
        const float k=std::sin(size/2)/size;
        const Rot some{by.x*k,by.y*k,by.z*k,std::cos(size/2)};
        from=times(some,*from);
        turnedBy=times(q,inverse(some));
        leans={leans.x+(less.x-leans.x)*part,leans.y+(less.y-leans.y)*part};
    }
private:
    XrVector2f leaning(const HandInput& hand,const XrPosef& anchor){
        leans={};
        swings=0;
        if(!follow(hand,anchor)) return {};
        measuredLean=true;
        leans=tilted();
        if(twist){
            swings=turned();
            // Sooner (Stage) is as if the hand had turned and leant that much further. It is less than either rest.
            const float more=acts.sooner,ahead=more*end(leans.y)/sideFull,swung=std::abs(swings)+more,leant=std::abs(leans.y)+ahead;
            const float part=std::min(1.f,std::abs(swings)/(twistFull-more)),slack=pushRest+pushMore*part;
            const float push=std::clamp((leant-slack)/(end(leans.y)-slack),0.f,1.f),rest=twistRest+twistMore*push*(1-part);
            const float all=twistFull*acts.round+more,round=std::min(1.f,swung/all)*all;
            nearer=(twistFull-twistRest)/(all-twistRest);
            return {std::copysign(std::max(0.f,(round-rest)/(all-rest)),swings),
                    std::copysign(std::clamp((leant-slack)/(end(leans.y)*acts.reach+ahead-slack),0.f,1.f),leans.y)};
        }
        // 0 at the rest, 1 at the end of the way that it leans.
        const float length=std::hypot(leans.x,leans.y);
        if(!(length>leanRest)) return {};
        const XrVector2f n{leans.x/sideFull,leans.y/end(leans.y)};
        const float way=std::hypot(n.x,n.y),full=length/way,all=full*acts.reach,gain=std::min(1.f,(length-leanRest)/(all-leanRest))/way;
        nearer=(full-leanRest)/(all-leanRest);
        return straight({n.x*gain,n.y*gain});
    }
    // How far the hand has leaned over since it took hold, radians to the right and ahead. A turn about the upright is no lean.
    XrVector2f tilted() const {
        const Vec up=rotate(turnedBy,{0,1,0});
        const float level=std::hypot(up.x,up.z);
        if(!(level>1e-5f)) return {};
        const float angle=std::atan2(level,up.y);
        return {up.x/level*angle,-up.z/level*angle};
    }
    // How far it has turned to the right since then. Only the part about the seat's upright counts: a wrist that nods, or rolls about the forearm,
    // does not turn the AC. In the headset's right-handed axes a turn to the right is negative.
    float turned() const {
        const float round=-2*std::atan2(turnedBy.w<0?-turnedBy.y:turnedBy.y,std::abs(turnedBy.w));
        // A hand that let go of a grip on toggle can come round to its back. The way goes back to nothing there instead of
        // jumping from one side to the other.
        return std::abs(round)>1.5707963f?std::copysign(3.1415927f-std::abs(round),round):round;
    }
    Rot turnedBy{0,0,0,1};   // the hand since it took hold, when it was last seen
    bool follow(const HandInput& hand,const XrPosef& anchor){
        const auto q=hand.rotation;
        if(!hand.oriented || !(std::abs(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w-1)<.001f)) return false;
        const Rot now=times(inverse(anchor.orientation),q);
        if(!from) from=now;
        turnedBy=times(now,inverse(*from));
        return true;
    }
    // From where it would have had to take hold, with the cabin as it lies now, to be turned as much as before.
    std::optional<Rot> again(const HandInput& hand,const XrPosef& anchor) const {
        const auto q=hand.rotation;
        if(!hand.oriented || !(std::abs(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w-1)<.001f)) return from;
        return times(inverse(turnedBy),times(inverse(anchor.orientation),q));
    }
};
struct Levers {
    Handle side[2];
    bool toggle{};
    // The right stick: pushing it looks up (else pulling does, as in a fighter), and it is twisted to turn (else tilted).
    // Only select() changes them: the stick then does nothing until it is taken hold of anew.
    bool pushUp{},twist{};
    bool lookReversed{}; // the game's own option turns up and down round: what a stick says here stays true
    void select(bool up,bool turn){
        if(pushUp==up && twist==turn) return;
        pushUp=up;
        twist=turn;
        side[1].twist=turn;
        side[1].clear(true);
    }
    void clear(){for(auto& h:side) h.clear(true);}
    // Before the power is on, and while it comes, the sticks can be held and moved like any other time, for nothing. A hand that
    // is still on one when the AC wakes up keeps it. That stick speaks once it has been back in the middle, or has been moved from
    // where the power found it: nobody walks off because of a hand that has slid on a dead stick, and who pushes it goes.
    // After every update().
    static constexpr float middle=.25f,meant=.25f;
    // `rests`: off and on again in the middle of a fight, by the pilot's own key (Cockpit::handsRest). What leans then has to come back to
    // the middle, however it moves. The dark is long, and a hand sinks: a little beside it, that is where the middle is.
    void early(bool off,bool rests=false,float dt=0){
        for(int i=0;i<2;++i){
            auto& h=side[i];
            const float within=(i?middle-h.sooner():h.acts.edge)*h.nearer;     // the left one says something from there on
            if(!h.latched) h.early=h.homes=false;
            else if(off || rests){
                h.early=true;
                h.homes=rests || h.homes;
                if(rests && dt>0 && dt<.2f && std::hypot(h.axis.x,h.axis.y)<.35f*h.nearer) h.settle(1-std::exp(-dt/3));
                h.dead=h.axis;
            }
            else if(h.homes){
                const float way=std::hypot(h.axis.x,h.axis.y);
                if(way<middle*h.nearer){h.homes=false;h.early=way>=within;h.dead=h.axis;}
            }
            else if(h.early && (std::hypot(h.axis.x,h.axis.y)<within || std::hypot(h.axis.x-h.dead.x,h.axis.y-h.dead.y)>=meant*h.nearer)) h.early=false;
        }
    }
    // Everything is let go but a stick that was held since before the power came, or while nobody saw the cabin.
    void keepEarly(const Levers& held){for(int i=0;i<2;++i) if((held.side[i].early || held.side[i].kept) && held.side[i].twist==side[i].twist) side[i]=held.side[i];}
    // Nobody saw the cabin for a while: that opens no hand. What it says then goes on as the hand holds it.
    void keep(const Levers& held){for(int i=0;i<2;++i) if(held.side[i].latched && held.side[i].twist==side[i].twist){side[i]=held.side[i];side[i].kept=true;}}
    void seen(){for(auto& h:side) h.kept=false;}
    // The same, when the cabin is laid anew round the pilot: each stick stands as it stood.
    void relay(const Levers& held){for(int i=0;i<2;++i) if(held.side[i].latched && held.side[i].twist==side[i].twist){side[i]=held.side[i];side[i].relaid=true;}}
    // `shown`: both hands in the cabin as it is drawn, where they are not simply that (a deck that has been moved).
    void update(const HandInput (&hands)[2],const Pair& pair,const Vec* shown=nullptr){
        const auto anchor=pair.anchor();
        Vec at[2];
        if(!shown && pair.tilted()){for(int i=0;i<2;++i) at[i]=hands[i].inSeat(pair.cabin());shown=at;}
        for(int i=0;i<2;++i) side[i].update(hands[i],grips[i],anchor,toggle,i?Handle::turnOn:Handle::walkOn,shown?shown+i:nullptr);
    }
    // Once per picture, after update() and early().
    void ease(float dt){for(int i=0;i<2;++i) side[i].ease(dt,i==0);}
    // What a stick has to say to the game. Thumbsticks that fly come as they are.
    XrVector2f says(int i) const {
        const auto& h=side[i];
        return h.early?XrVector2f{}:h.thumb?h.axis:i?leverfeel::says(h.axis,h.twist,leverfeel::now(),h.nearer,h.sooner()):h.walk.says(h.axis,h.acts,h.nearer);
    }
    // The seat moved under a hand that holds a stick. Keep the deflection.
    void shift(Vec d){for(auto& h:side) h.shift(d);}
};
}
