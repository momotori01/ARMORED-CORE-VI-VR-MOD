#pragma once
#include "body_feed.hpp"

namespace ac6::mockbody {
inline Vec world(const Camera& frame,Vec v){
    return plus(frame.position,plus(plus(scale(frame.right,v.x),scale(frame.up,v.y)),scale(frame.forward,v.z)));
}
// Simulate independent world-space socket samplers. Keep the preview
// camera aimed at the REST directions, not the animated targets.
inline std::optional<BodySample> motion(const CoreFit& rest,XrTime stamp,float t){
    float c=std::cos(t),s=std::sin(t);
    Camera spine{{c,0,-s},{-.6f*s,.8f,-.6f*c},{.8f*s,.6f,.8f*c},{4*t,8-t,7+3*t}};
    auto toWorld=[&](Vec p,Vec delta){
        return world(spine,plus(minus(p,rest.spine),delta));
    };
    TorsoFrame packet{uint64_t(stamp),33,33,rest.id,1,spine,
        toWorld(rest.neck,{.115f*t,0,.052f*t}),toWorld(rest.head,{.145f*t,0,.052f*t}),
        toWorld(rest.left,{0,.12f*t,.25f*t}),toWorld(rest.right,{0,-.095f*t,-.19f*t})};
    BodyFeed link;
    link.open(stamp);
    auto other=packet;
    other.actor=91;
    if(link.submit(other,rest) || !link.submit(packet,rest)) return {};
    auto frame=link.seal();
    if(!frame || link.ticket() || link.submit(packet,rest)) return {};
    auto eye=frame->locate(stamp,1);
    if(!eye || frame->locate(stamp+1,1)) return {};
    auto close=[](Vec p,Vec q){auto d=minus(p,q);return dot(d,d)<1e-9f;};
    if(!close(eye->position,toWorld(rest.eye,{}))) return {};
    auto lining=frame->lining();
    if(!close(world(*eye,minus(lining.neck,eyePoint)),packet.neck) ||
       !close(world(*eye,minus(lining.port,eyePoint)),packet.left) ||
       !close(world(*eye,minus(lining.starboard,eyePoint)),packet.right) ||
       lining.leftScan!=rest.cover().leftScan || lining.rightScan!=rest.cover().rightScan) return {};
    Vec correction{.012f,-.024f,.005f};
    eye->position=plus(eye->position,correction);
    auto filtered=frame->lining(correction,1);
    if(!close(world(*eye,minus(filtered.neck,eyePoint)),packet.neck)) return {};
    link.open(stamp+1);
    if(link.submit(packet,rest) || link.seal()) return {};
    link.open(stamp);
    if(!link.submit(packet,rest) || link.submit(packet,rest) || link.seal()) return {};
    link.open(stamp);
    std::swap(packet.left,packet.right);
    if(link.submit(packet,rest) || link.seal()) return {};
    return frame;
}
} // namespace ac6::mockbody
