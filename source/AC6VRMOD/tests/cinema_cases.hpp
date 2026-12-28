#pragma once
#include "cinema.hpp"
#include <limits>

inline bool cinemaCases() {
    using namespace ac6;
    const float fov=2*std::atan(.375f),aspect=16.f/9.f;
    const float y=std::tan(.5f*fov),x=y*aspect;
    Pair flat{};
    for(auto& e:flat.eye) {
        e.l=-2*x; e.r=2*x;
        e.u=2*y; e.d=-2*y;
    }
    auto frame=projectCinema(flat,{},fov,aspect);
    if(!frame) return false;
    for(auto& m:frame->eye) {
        for(float a:{.25f,.75f}) for(float b:{.25f,.75f})
            if(!m.contains(a,b)) return false;
        for(float a:{.249f,.751f})
            if(m.contains(a,.5f) || m.contains(.5f,a)) return false;
    }

    // Offset, rotated game camera. Use unequal eye tangents and scale so
    // the mask cannot silently use a centred frustum or tracking metres.
    Camera base{{0,0,-1},{0,1,0},{1,0,0},{12,-3,5}};
    Limits limits;
    limits.unitsPerMetre=3;
    Seat seat;
    XrView views[2]{};
    for(int i=0;i<2;++i) {
        views[i].type=XR_TYPE_VIEW;
        views[i].pose={{0,0,0,1},{i ? .032f : -.032f,0,0}};
        views[i].fov=i ? XrFovf{-.78f,.91f,.86f,-.8f} : XrFovf{-.95f,.76f,.81f,-.89f};
    }
    // The same forward-relative ray just outside the frame enters it when
    // leaning forward. Resetting at that position restores the original crop.
    for(int step=0;step<3;++step) {
        if(step==1) for(auto& v:views) v.pose.position.z=-.24f;
        if(step==2) seat.recenter();
        auto pair=seat.locate(step+1,base,views,aspect,limits);
        if(!pair) return false;
        frame=projectCinema(*pair,base,fov,aspect,limits.unitsPerMetre);
        if(!frame) return false;
        for(int i=0;i<2;++i) {
            auto& e=pair->eye[i];
            float v=e.u/(e.u-e.d);
            float u=(1.05f*x-e.l)/(e.r-e.l);
            if(frame->eye[i].contains(u,v)!=(step==1)) return false;
            if(step==0 && frame->eye[i].contains((x-e.l)/(e.r-e.l),v)!=(i==0)) return false;
        }
    }

    // Independent oracle: project points on the fixed plane under a lateral
    // lean, head roll and opposite optical yaw offsets for the two lenses.
    for(int i=0;i<2;++i) {
        float a=i ? .035f : -.035f;
        float s=std::sin(a),c=std::cos(a),r=std::sin(.16f),w=std::cos(.16f);
        views[i].pose.orientation={-r*s,w*s,r*c,w*c};
        views[i].pose.position.x+=.12f;
        views[i].pose.position.y+=.06f;
    }
    auto pair=seat.locate(4,base,views,aspect,limits);
    if(!pair) return false;
    frame=projectCinema(*pair,base,fov,aspect,limits.unitsPerMetre);
    if(!frame) return false;
    // A world-origin shift must not change mask coefficients in either eye.
    Camera farBase=base;
    farBase.position={8192,-4096,16384};
    auto farPair=seat.locate(5,farBase,views,aspect,limits);
    if(!farPair) return false;
    auto farFrame=projectCinema(*farPair,farBase,fov,aspect,limits.unitsPerMetre);
    if(!farFrame) return false;
    for(int i=0;i<2;++i)
        if(frame->eye[i].warp!=farFrame->eye[i].warp) return false;
    for(int i=0;i<2;++i) for(float a:{-.5f,-1.01f,-.99f,.99f,1.01f})
        for(float b:{-.99f,-1.01f,.5f,.99f,1.01f}) {
            Vec point=plus(base.position,scale(base.fromXR({a*x,b*y,-1}),6.f));
            auto uv=pair->eye[i].project(point);
            if(!uv || frame->eye[i].contains(uv->x,uv->y)!=(std::abs(a)<1 && std::abs(b)<1))
                return false;
        }

    float nan=std::numeric_limits<float>::quiet_NaN();
    if(projectCinema(flat,{},0,aspect) || projectCinema(flat,{},3.15f,aspect) ||
       projectCinema(flat,{},nan,aspect) || projectCinema(flat,{},fov,0) ||
       projectCinema(flat,{},fov,nan) || projectCinema(flat,{},fov,aspect,-1) ||
       projectCinema(flat,{},fov,aspect,1,0)) return false;
    auto& eye=flat.eye[1];
    eye.optical={{-1,0,0},{0,1,0},{0,0,-1},{}};
    frame=projectCinema(flat,{},fov,aspect);
    if(!frame || frame->eye[1].contains(.5f,.5f)) return false;
    eye.optical.position.z=2;
    if(projectCinema(flat,{},fov,aspect)) return false;
    eye.optical={};
    eye.optical.up.y=0;
    if(projectCinema(flat,{},fov,aspect)) return false;
    eye.optical={};
    eye.r=eye.l;
    if(projectCinema(flat,{},fov,aspect)) return false;
    eye.r=nan;
    return !projectCinema(flat,{},fov,aspect);
}
