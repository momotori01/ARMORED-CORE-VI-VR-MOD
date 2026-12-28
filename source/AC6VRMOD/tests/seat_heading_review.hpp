#pragma once
#include "stereo.hpp"

// Offline diagnostics only. No input, actor ownership, live camera or XR ticket.
namespace ac6::seat_heading_review {
struct Frame {
    uint64_t frame{},source{},qpc{},sourceQpc{},writeQpc{},readQpc{};
    Camera body{},original{},readback{};
    float vertical{};
};
struct Review {
    Camera recorded{},nativeAxes{},headingOnly{};
    float halfWidth{};
};
inline float error(Vec a,Vec b){
    auto d=minus(a,b);
    return std::sqrt(dot(d,d));
}
// Rotate all three basis vectors about world up by a common angle. This
// preserves pitch/roll, including upside-down cases, without Euler addition.
inline std::optional<Camera> align(Camera basis,Vec direction){
    if(!basis.usable() || !finite(direction))return {};
    auto f=basis.forward;
    const float a=std::hypot(f.x,f.z),b=std::hypot(direction.x,direction.z);
    if(!(a>.01f && b>.01f))return {}; // no reliable yaw at a pole
    float c=(f.x*direction.x+f.z*direction.z)/(a*b);
    float s=(f.z*direction.x-f.x*direction.z)/(a*b);
    auto rotateY=[&](Vec v){return Vec{c*v.x+s*v.z,v.y,c*v.z-s*v.x};};
    basis.right=rotateY(basis.right);
    basis.up=rotateY(basis.up);
    basis.forward=rotateY(basis.forward);
    if(!basis.usable())return {};
    return basis;
}
// Body belongs to the command's source frame. The original camera is the
// current sample immediately before the calibration write, never readback.
inline std::optional<Review> compare(const Frame& r,float aspect){
    if(!r.frame || !r.source || r.source!=r.frame-1 || !r.sourceQpc ||
       !(r.sourceQpc<r.writeQpc && r.writeQpc<=r.readQpc && r.readQpc<r.qpc) ||
       !(r.vertical>.1f && r.vertical<3.14f && aspect>0 && std::isfinite(aspect)) ||
       !r.original.usable() || !r.readback.usable() || !r.body.usable())return {};
    auto& b=r.body;auto& h=r.readback;
    if(error(b.position,h.position)>.0001f || error(b.right,h.right)>.0001f ||
       error(b.up,h.up)>.0001f || error(b.forward,h.forward)>.0001f)return {};
    auto heading=align(b,r.original.forward);
    if(!heading)return {};
    Camera native=r.original;
    native.position=b.position;
    return Review{h,native,*heading,std::atan(std::tan(r.vertical*.5f)*aspect)};
}
inline std::optional<XrVector2f> project(const Camera& view,Vec world,float vertical,float aspect){
    Vec p=minus(world,view.position);
    float z=dot(p,view.forward),t=std::tan(vertical*.5f);
    if(!view.usable() || !finite(p) || !(z>.0001f && vertical>.1f && vertical<3.14f &&
       aspect>0 && std::isfinite(aspect)))return {};
    return XrVector2f{.5f+.5f*dot(p,view.right)/(z*t*aspect),.5f-.5f*dot(p,view.up)/(z*t)};
}
inline bool inside(std::optional<XrVector2f> p){
    return p && p->x>=0 && p->x<=1 && p->y>=0 && p->y<=1;
}
}
