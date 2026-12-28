#pragma once
#include "head_room.hpp"
#include <openxr/openxr.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

namespace ac6 {
using Vec = XrVector3f;
using Rot = XrQuaternionf;
inline Vec plus(Vec a, Vec b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
inline Vec scale(Vec a,float n) { return {a.x*n,a.y*n,a.z*n}; }
inline Vec minus(Vec a,Vec b) { return plus(a,scale(b,-1)); }
inline float dot(Vec a,Vec b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
inline Vec cross(Vec a,Vec b) {
    return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
}
// A headset may give an orientation a little off length 1 (accepted up to 0.0005): 2/|q|^2 turns without stretching.
inline Vec rotate(Rot q,Vec p) {
    Vec v{q.x,q.y,q.z};
    const float n=dot(v,v)+q.w*q.w;
    Vec t=scale(cross(v,p),n>0?2/n:0);
    return plus(p,plus(scale(t,q.w),cross(v,t)));
}
inline Rot inverse(Rot q) { return {-q.x,-q.y,-q.z,q.w}; }
// First b, then a.
inline Rot after(Rot a,Rot b) {
    const Vec u{a.x,a.y,a.z},v{b.x,b.y,b.z},w=plus(cross(u,v),plus(scale(v,a.w),scale(u,b.w)));
    return {w.x,w.y,w.z,a.w*b.w-dot(u,v)};
}
inline bool finite(Vec a) { return std::isfinite(dot(a,a)); }
inline bool valid(XrView v) {
    auto q=v.pose.orientation;
    auto a=v.fov;
    float d=q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w;
    return finite(v.pose.position) && std::abs(d-1)<0.001f &&
        a.angleLeft > -1.57079f && a.angleRight < 1.57079f &&
        a.angleDown > -1.57079f && a.angleUp < 1.57079f &&
        a.angleRight-a.angleLeft>0.01f && a.angleUp-a.angleDown>0.01f;
}

// AC6 camera-to-world rows. Distances in tracking space are metres.
struct Camera {
    Vec right{1,0,0}, up{0,1,0}, forward{0,0,1}, position{};
    Vec fromXR(Vec v) const {
        return plus(plus(scale(right,v.x),scale(up,v.y)),scale(forward,-v.z));
    }
    bool usable() const {
        return finite(position) && std::abs(dot(right,right)-1)<0.002f &&
            std::abs(dot(up,up)-1)<0.002f && std::abs(dot(forward,forward)-1)<0.002f &&
            std::abs(dot(right,up))<0.002f && std::abs(dot(right,forward))<0.002f &&
            std::abs(dot(up,forward))<0.002f && dot(cross(right,up),forward)>0.997f;
    }
};
struct Rect { float left,top,right,bottom; };
struct Eye {
    Camera camera;
    Camera optical;
    Camera cabin;
    XrView view;
    float l,r,u,d; // tangent space
    // Homogeneous mapping from an XR eye pixel to the parallel game render.
    // The three float4s represent the origin, U step and V step in the shader.
    std::array<float,12> warp{};
    XrTime sampledAt{}; // Keep the original timestamp when copying an individual eye.
    float units{1}; // of the world for a metre that this eye moves in the cabin: less than 1 where the world is shown larger (Limits::world)
    // Destination UV in an eye texture, retaining offscreen anchors.
    std::optional<XrVector2f> project(Vec world) const {
        Vec p=minus(world,optical.position);
        float z=dot(p,optical.forward);
        if (!(z>0.0001f) || !finite(p)) return {};
        return XrVector2f{(dot(p,optical.right)/z-l)/(r-l),(u-dot(p,optical.up)/z)/(u-d)};
    }
    // Only for coincident optical and game axes. Otherwise use warp.
    Rect source(float tanX,float tanY) const {
        return {.5f+.5f*l/tanX,.5f-.5f*u/tanY,.5f+.5f*r/tanX,.5f-.5f*d/tanY};
    }
};
struct Lining {
    Vec neck{};               // seat space, metres
    float radius{};
    Vec port{},starboard{};   // socket centres, independent of HMD motion
    bool leftScan{},rightScan{};
    unsigned core{};          // model number, 0 unknown
    // How far the seat is pitched up about the eye against the torso, radians.
    // The three places above are where they are at 0.
    float tilt{};
    // The seat turned in any way against the torso (seat_steady.hpp): from the axes of the seat to those of the AC. Holds instead of `tilt`.
    std::optional<Rot> turn{};
    float sockets{1}; // of the covers over the roots of the arms, how much is left (arm_clear.hpp)
    // The AC's head goes with the seat (head_follow.hpp), and so does the cover
    // of its neck. The arms stay with the torso.
    bool neckOnSeat{};
    // The lid of the legs under the core: the plane of its patch. None at 0,0,0.
    Vec waist{};
    // The ends of the drums the shoulder weapons hang by, left and right (CoreCover::hangRows). None at 0,0,0.
    Vec hangs[2]{};
};
struct Pair {
    XrTime time;
    Eye eye[2];
    float tanX,tanY;
    XrPosef panel;
    float gameFov{},gameAspect{}; // Original framing before the VR projection.
    // A cutscene in the headset (cinema_view.hpp): the angle its opening is seen under, top to bottom, radians, and the part of the picture seen through it. 0 for all others.
    float opening{},sight{};
    Camera gameBase{};
    std::optional<Lining> lining; // one assembly for both eyes
    Vec home{}; // seat shift already in every eye position, cabin metres
    // `panel` stays at the recentred origin, two metres ahead of the head.
    // Hands meet the cabin through this one, which includes the seat shift.
    XrPosef anchor() const {return shifted(panel,home);}
    // PITCH LOCK (view_level.hpp): the cabin is drawn leaning about the resting eyes, under a pilot who sits upright. The turn from his axes, those of `panel`, to
    // those of the cabin as it is seen; as a headset counts them. {0,0,0,1} without it.
    // `panel` and anchor() do not lean. What a hand does that holds something is measured there: then it is its own way and nothing of the cabin's.
    Rot tilt{0,0,0,1};
    static bool leans(Rot q) {return q.x!=0 || q.y!=0 || q.z!=0;}
    bool tilted() const {return leans(tilt);}
    static XrPosef leaned(XrPosef panel,Rot tilt){
        if(!leans(tilt)) return panel;
        const Vec eyes=plus(panel.position,rotate(panel.orientation,{0,0,2}));
        panel.orientation=after(panel.orientation,inverse(tilt));
        panel.position=plus(eyes,rotate(panel.orientation,{0,0,-2}));
        return panel;
    }
    // `panel` and anchor() of the cabin as it is seen: for everything that hangs in it, and for a hand that reaches for what it sees. The same without a lean.
    XrPosef board() const {return leaned(panel,tilt);}
    XrPosef cabin() const {return tilted()?shifted(board(),home):anchor();}
    // eye[i].cabin as it would be without the lean: the head over the seat of somebody who sits upright.
    Camera upright(int i) const {
        Camera c=eye[i].cabin;
        if(!tilted()) return c;
        const auto back=[&](Vec v){const Vec p=rotate(inverse(tilt),{v.x,v.y,-v.z});return Vec{p.x,p.y,-p.z};};
        return {back(c.right),back(c.up),back(c.forward),plus(home,back(minus(c.position,home)))};
    }
    static XrPosef shifted(XrPosef panel,Vec home){
        panel.position=minus(panel.position,rotate(panel.orientation,{home.x,home.y,-home.z}));
        return panel;
    }
    // The camera write this pair is from. Different from `time` only in a pair taken for a later present.
    XrTime written{};
    XrTime ticket() const {return written?written:time;}
    // This pair for the present of frame t, whose picture was drawn with it (picture_pose.hpp).
    Pair shownAt(XrTime t) const {
        Pair p=*this;
        p.written=ticket();
        p.time=p.eye[0].sampledAt=p.eye[1].sampledAt=t;
        return p;
    }
    bool sampledTogether(XrTime t) const {
        return t>0 && time==t && eye[0].sampledAt==t && eye[1].sampledAt==t;
    }
    float verticalFov() const { return 2*std::atan(tanY); }
};

struct Limits {
    float unitsPerMetre=1;
    float world=1; // how many times as large as it is the world is shown about the resting eye (world_scale.hpp)
    unsigned display=0; // which core's display is round the head (headroom::display)
    bool fitProjection=false; // Shared render basis only. XR views and cockpit stay optical.
    Vec home{}; // seat shift in cabin metres (right, up, forward), SeatHome::position
    bool open{}; // no cabin around the head: nothing it could go through
    Rot tilt{0,0,0,1}; // Pair::tilt
};
namespace projection {
// Input warp columns are still unprojected rays in the parallel render basis.
// Replay can translate the second eye, but cannot rotate it independently.
inline void fitParallel(Pair& p,float aspect){
    Vec corners[8];
    int n=0;
    float x0=0,x1=0,y0=0,y1=0;
    for(const auto& e:p.eye){
        const auto& w=e.warp;
        for(float u:{0.f,1.f}) for(float v:{0.f,1.f}){
            auto at=[&](int k){return w[k]+u*w[k+4]+v*w[k+8];};
            Vec a{at(0),at(1),at(2)};
            if(!finite(a) || !(a.z>.02f)) return;
            corners[n++]=a;
            float x=a.x/a.z,y=a.y/a.z;
            x0=std::min(x0,x);x1=std::max(x1,x);
            y0=std::min(y0,y);y1=std::max(y1,y);
        }
    }
    // Bisect the angular span on the limiting axis. If the other axis
    // constrains the rotation, search back toward the original direction.
    bool pitch=std::max(-y0,y1)>=std::max(-x0,x1)/aspect;
    float target=.5f*(std::atan(pitch?y0:x0)+std::atan(pitch?y1:x1));
    if(!std::isfinite(target) || std::abs(target)<.001f) return;
    target=std::clamp(target,-.174533f,.174533f);
    float low=0,high=target,best=p.tanY,c=1,s=0;
    for(int step=0;step<9;++step){
        float angle=step ? .5f*(low+high) : target;
        float co=std::cos(angle),si=std::sin(angle),major=0,minor=0;
        for(auto a:corners){
            float t=pitch?a.y:a.x;
            float z=co*a.z+si*t;
            if(!(z>.02f)){minor=1.e20f;break;}
            major=std::max(major,std::abs(co*t-si*a.z)/(pitch?z:z*aspect));
            minor=std::max(minor,pitch?std::abs(a.x)/(z*aspect):std::abs(a.y)/z);
        }
        float required=std::max(major,minor);
        if(required<best){best=required;c=co;s=si;}
        if(major>=minor){if(!step) break;low=angle;}
        else high=angle;
    }
    // Keep a 0.1% border per edge, and skip marginal changes.
    float padded=best*1.0021f;
    if(!(padded<p.tanY*.995f)) return;
    p.tanY=padded;
    for(auto& e:p.eye){
        auto& axis=pitch?e.camera.up:e.camera.right;
        auto& f=e.camera.forward;
        Vec original=axis;
        axis=minus(scale(original,c),scale(f,s));
        f=plus(scale(f,c),scale(original,s));
        for(int i:{0,4,8}){
            float& t=e.warp[i+(pitch?1:0)];
            float& z=e.warp[i+2];
            float old=t;
            t=c*old-s*z;
            z=c*z+s*old;
        }
    }
}
}
class Seat {
    Vec origin{};
    Rot neutral{0,0,0,1};
    bool centred=false;
public:
    void recenter() { centred=false; }
    // Anchor to the same tracked pair as the fixed panel. A missed camera
    // write must not silently pick a later head position as the seat centre.
    bool recenterAt(XrTime time,const XrView (&eyes)[2],float aspect) {
        Seat next;
        if(!next.locate(time,Camera{},eyes,aspect)) {recenter(); return false;}
        *this=next;
        return true;
    }
    // Without a headset: straight ahead in the seat, and no head that could be anywhere else (desktop_view.hpp).
    void settle() { origin={}; neutral={0,0,0,1}; centred=true; }
    std::optional<Pair> locate(XrTime time,const Camera& base,const XrView (&v)[2],
                               float aspect,Limits limits={}) {
        if (!valid(v[0]) || !valid(v[1]) || !base.usable() ||
            !(limits.world>.1f && limits.world<10.f) ||
            !std::isfinite(aspect) || aspect<=0 || !std::isfinite(limits.unitsPerMetre) ||
            limits.unitsPerMetre<=0) return {};
        // Without a pair the headset shows nothing: a bad shift counts as none.
        if (!finite(limits.home) || dot(limits.home,limits.home)>.4f*.4f) limits.home={};
        auto left=v[0].pose.position,right=v[1].pose.position;
        Vec ipd=minus(right,left);
        if (!(dot(ipd,ipd)>.03f*.03f && dot(ipd,ipd)<.10f*.10f)) return {};
        Vec centre=scale(plus(left,right),.5f);
        if (!centred) {
            // Centre yaw only. Keep head pitch, roll and canted eye orientations.
            Vec f=plus(rotate(v[0].pose.orientation,{0,0,-1}),rotate(v[1].pose.orientation,{0,0,-1}));
            if (f.x*f.x+f.z*f.z<.01f) return {};
            float yaw=.5f*std::atan2(-f.x,-f.z);
            neutral={0,std::sin(yaw),0,std::cos(yaw)};
            origin=centre;
            centred=true;
        }
        auto local=[&](Vec p){return rotate(inverse(neutral),p);};
        Vec travel=local(minus(centre,origin));
        if (!finite(travel)) return {};
        // The head is where it really is. Only a face stops it that it would run into: the display, the console, the walls
        // and the headrest (headroom::keep). Without a cabin round it, three metres are the end.
        const Vec home{limits.home.x,limits.home.y,-limits.home.z};
        travel=plus(travel,home);
        if(limits.open) travel=scale(travel,1/std::max(1.f,std::sqrt(dot(travel,travel))/3));
        else{
            const auto at=headroom::keep({travel.x,1.05f+travel.y,-.28f-travel.z},limits.home.z,limits.display);
            travel={at.x,at.y-1.05f,-.28f-at.z};
        }
        // The cabin leans about the resting eyes. How far the head may go was asked for the cabin as it stands upright: the lean itself never moves the eyes.
        const Rot t=limits.tilt;
        const bool leans=Pair::leans(t) && std::abs(t.x*t.x+t.y*t.y+t.z*t.z+t.w*t.w-1)<.001f;
        if(leans) travel=plus(home,rotate(t,minus(travel,home)));
        auto seen=[&](Vec v){v=local(v);return leans?rotate(t,v):v;};
        Pair p{time};
        if(leans) p.tilt=t;
        p.home=limits.home;
        p.panel={neutral,plus(origin,rotate(neutral,{0,0,-2.f}))};
        auto q=v[0].pose.orientation,bq=v[1].pose.orientation;
        float k=q.x*bq.x+q.y*bq.y+q.z*bq.z+q.w*bq.w;
        if(std::abs(k)<.9f) return {};
        float sign=k<0?-1.f:1.f;
        float inv=1/std::sqrt(2+2*std::abs(k));
        Rot common{(q.x+sign*bq.x)*inv,(q.y+sign*bq.y)*inv,
                   (q.z+sign*bq.z)*inv,(q.w+sign*bq.w)*inv};
        for (int i=0;i<2;++i) {
            Eye& e=p.eye[i];
            e.sampledAt=time;
            e.view=v[i];
            auto axis=[&](Vec axisXR){return base.fromXR(seen(rotate(common,axisXR)));};
            // Never clamp the eyes separately. Both retain their measured offset from the midpoint.
            Vec offset=plus(travel,seen(minus(v[i].pose.position,centre)));
            e.camera={axis({1,0,0}),axis({0,1,0}),axis({0,0,-1}),
                      plus(base.position,scale(base.fromXR(offset),e.units=limits.unitsPerMetre/limits.world))};
            if (!e.camera.usable()) return {};
            auto opticalAxis=[&](Vec a){return base.fromXR(seen(rotate(v[i].pose.orientation,a)));};
            e.optical={opticalAxis({1,0,0}),opticalAxis({0,1,0}),opticalAxis({0,0,-1}),e.camera.position};
            auto cabinAxis=[&](Vec a){return Camera{}.fromXR(seen(rotate(v[i].pose.orientation,a)));};
            e.cabin={cabinAxis({1,0,0}),cabinAxis({0,1,0}),cabinAxis({0,0,-1}),Camera{}.fromXR(offset)};
            auto f=v[i].fov;
            e.l=std::tan(f.angleLeft); e.r=std::tan(f.angleRight);
            e.u=std::tan(f.angleUp); e.d=std::tan(f.angleDown);
            auto ray=[&](float x,float y){
                Vec a=rotate(inverse(common),rotate(v[i].pose.orientation,{x,y,-1}));
                return Vec{a.x,a.y,-a.z};
            };
            for(float x:{e.l,e.r}) for(float y:{e.u,e.d}){
                Vec a=ray(x,y);
                if(!(a.z>.02f)) return {};
                p.tanY=std::max({p.tanY,std::abs(a.x)/(aspect*a.z),std::abs(a.y)/a.z});
            }
            Vec originRay=ray(e.l,e.u);
            int idx=0;
            for(auto a:{originRay,minus(ray(e.r,e.u),originRay),minus(ray(e.l,e.d),originRay)}){
                e.warp[idx++]=a.x;e.warp[idx++]=a.y;e.warp[idx++]=a.z;++idx;
            }
        }
        if(limits.fitProjection) {
            projection::fitParallel(p,aspect);
            if(!p.eye[0].camera.usable() || !p.eye[1].camera.usable()) return {};
        }
        p.tanX=p.tanY*aspect;
        for(auto& e:p.eye) for(int i:{0,4,8}){
            e.warp[i]=.5f*(e.warp[i+2]+e.warp[i]/p.tanX);
            e.warp[i+1]=.5f*(e.warp[i+2]-e.warp[i+1]/p.tanY);
        }
        return p;
    }
};
} // namespace ac6
