#pragma once
#include "camera_filter.hpp"
#include <limits>

// In stereo.cpp: #include "camera_filter_cases.hpp" and CHECK(cameraFilterCases());
inline bool cameraFilterCases() {
    using namespace ac6;
    auto same=[](Vec a,Vec b){return a.x==b.x && a.y==b.y && a.z==b.z;};
    auto nearVec=[](Vec a,Vec b){Vec d=minus(a,b);return dot(d,d)<1e-10f;};
    constexpr XrTime tick=10000000;
    CameraFilter filter;
    Camera raw;
    auto prime=[&] {
        filter.reset();
        raw={};
        filter.apply(tick,raw,true);
        raw.position.y=.008f;
        auto out=filter.apply(2*tick,raw,true);
        return out.position.y>0 && out.position.y<.004f &&
               same(filter.apply(2*tick,raw,true).position,out.position);
    };
    if(!prime() || !same(filter.apply(3*tick,raw).position,raw.position)) return false;
    raw.position.y=0;
    if(!same(filter.apply(4*tick,raw,true).position,raw.position)) return false;
    if(!prime()) return false;
    filter.reset();
    if(!same(filter.apply(3*tick,raw,true).position,raw.position)) return false;
    for(XrTime time:{tick,20*tick}) {
        if(!prime() || !same(filter.apply(time,raw,true).position,raw.position)) return false;
    }
    if(!prime() || !same(filter.apply(3*tick,raw,true,2.f).position,raw.position)) return false;
    // One missing sample at stable cadence must not carry the old correction
    // into recovery. A small amount of jitter should still allow smoothing.
    if(!prime()) return false;
    auto jitter=filter.apply(3*tick+tick/8,raw,true);
    if(!(jitter.position.y>0 && jitter.position.y<raw.position.y)) return false;
    for(int i=5;i<=8;++i)
        if(!same(filter.apply(i*tick,raw,true).position,raw.position)) return false;
    // A short slowdown followed by a faster sample, then a lost request.
    // Keep moving on recovery so this also tests the non-stationary path.
    for(int slow:{24,30,60,90}){
        filter.reset();
        XrTime time=tick;
        raw={};
        for(int i=0;i<6;++i){
            raw.position.y=.003f*(i%2);
            filter.apply(time,raw,true);
            if(i<5) time+=1000000000/slow;
        }
        constexpr XrTime fast=1000000000/120;
        raw.position.y=.008f;
        auto moving=filter.apply(time+fast,raw,true);
        if(same(moving.position,raw.position)) return false;
        raw.position.y=.006f;
        if(!same(filter.apply(time+3*fast,raw,true).position,raw.position)) return false;
        raw.position.y=.009f;
        if(same(filter.apply(time+4*fast,raw,true).position,raw.position)) return false;
    }
    if(!prime()) return false;
    raw.position.x=.08f;
    if(!same(filter.apply(3*tick,raw,true).position,raw.position)) return false;
    if(!prime()) return false;
    raw.position.z=30;
    if(!same(filter.apply(3*tick,raw,true).position,raw.position)) return false;
    raw.position.y+=.006f;
    if(filter.apply(4*tick,raw,true).position.y>=raw.position.y) return false;
    if(!prime()) return false;
    raw.right={0,1,0};
    raw.up={-1,0,0};
    if(!same(filter.apply(3*tick,raw,true).position,raw.position)) return false;
    if(!prime()) return false;
    raw.position.x=std::numeric_limits<float>::quiet_NaN();
    if(filter.apply(3*tick,raw,true).usable()) return false;
    raw.position.x=0;
    if(!same(filter.apply(4*tick,raw,true).position,raw.position)) return false;

    // An 8 Hz bob superimposed on 24 m/s travel. Check steady-state energy,
    // forward lag and scale conversion independently of the frame interval.
    for(int hz:{60,90,120}) {
        filter.reset();
        float input=0,output=0;
        for(int i=0;i<2*hz;++i) {
            float t=float(i)/float(hz);
            Camera moving;
            moving.position={0,.012f*std::sin(50.265482f*t),48*t};
            auto out=filter.apply(XrTime(i)*1000000000/hz,moving,true,2.f);
            if(!out.usable() || std::abs(out.position.z-moving.position.z)>.0001f) return false;
            if(i>=hz) {
                input+=moving.position.y*moving.position.y;
                output+=out.position.y*out.position.y;
            }
        }
        if(!(output<input*.36f)) return false;
    }

    // A larger shake, 10 to 15 mm at 8 and 12 Hz, gets smaller too: until 42c it came out up to 1.7 times as large.
    for(float metres:{.010f,.012f,.015f}) for(float turns:{50.265482f,75.398224f}) {
        filter.reset();
        float input=0,output=0;
        for(int i=0;i<270;++i) {
            const float t=float(i)/90.f;
            Camera moving;
            moving.position={0,2*metres*std::sin(turns*t+.3f),48*t};
            const auto out=filter.apply(XrTime(i)*1000000000/90,moving,true,2.f);
            if(i>=90) {
                input+=moving.position.y*moving.position.y;
                output+=out.position.y*out.position.y;
            }
        }
        if(!(output<input*.6f)) return false;
    }
    // From a correction to none there is no hop: the error grows by 1 mm a frame, what is taken off changes by 2 mm at most.
    {
        float before=0;
        for(int i=0;i<=40;++i) {
            filter.reset();
            raw={};
            filter.apply(tick,raw,true);
            raw.position.y=.001f*i;
            const float off=raw.position.y-filter.apply(2*tick,raw,true).position.y;
            if(!(std::abs(off-before)<.002f && off>=0 && off<=.0081f) || (i>=30 && off!=0)) return false;
            before=off;
        }
    }

    // Usage: reset alongside Seat::recenter, then apply only to the base.
    Seat seat;
    Limits limits;
    limits.unitsPerMetre=2;
    XrView eyes[2]{};
    for(int i=0;i<2;++i) {
        eyes[i].type=XR_TYPE_VIEW;
        eyes[i].pose={{0,0,0,1},{i ? .032f : -.032f,0,0}};
        eyes[i].fov={-.8f,.8f,.8f,-.8f};
    }
    filter.reset();
    seat.recenter();
    raw={};
    auto initial=filter.apply(tick,raw,true,limits.unitsPerMetre);
    if(!seat.locate(tick,initial,eyes,1.f,limits)) return false;
    raw.position={.008f,.024f,-.006f};
    raw.up={0,std::cos(.04f),std::sin(.04f)};
    raw.forward=cross(raw.right,raw.up);
    auto base=filter.apply(2*tick,raw,true,limits.unitsPerMetre);
    if(!same(base.right,raw.right) || !same(base.up,raw.up) || !same(base.forward,raw.forward) ||
       !(base.position.y>0 && base.position.y<.012f)) return false;
    Rot head{0,std::sin(.15f),0,std::cos(.15f)};
    for(auto& eye:eyes)
        eye.pose={head,plus({.07f,.05f,-.03f},rotate(head,eye.pose.position))};
    auto pair=seat.locate(2*tick,base,eyes,1.f,limits);
    if(!pair) return false;
    for(int i=0;i<2;++i) {
        auto& camera=pair->eye[i].camera;
        Vec offset=scale(raw.fromXR(eyes[i].pose.position),limits.unitsPerMetre);
        if(!nearVec(camera.position,plus(base.position,offset)) ||
           !nearVec(camera.forward,raw.fromXR(rotate(head,{0,0,-1})))) return false;
    }
    return true;
}
