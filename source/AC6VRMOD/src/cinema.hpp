#pragma once
#include "stereo.hpp"

namespace ac6 {
struct CinemaMask {
    // Same float4 packing as Eye::warp. Use destination UV before texture warp.
    // float3 h = (mask[0] + uv.x*mask[1] + uv.y*mask[2]).xyz;
    // if (!(h.z > 0 && all(abs(h.xy) <= h.z))) return float4(0,0,0,1);
    std::array<float,12> warp{};
    bool contains(float u,float v) const {
        auto h=[&](int k){return warp[k]+u*warp[4+k]+v*warp[8+k];};
        float z=h(2);
        return z>0 && std::abs(h(0))<=z && std::abs(h(1))<=z;
    }
};
struct CinemaFrame { CinemaMask eye[2]; };

// Use the game camera passed to Seat::locate and its original vertical FOV
// (radians), before any XR override. Recompute for each pair, including after
// Seat::recenter or a camera cut. No head pose or previous frame is retained.
inline std::optional<CinemaFrame> projectCinema(const Pair& pair,const Camera& base,
    float verticalFov,float aspect,float unitsPerMetre=1.f,float distanceMetres=2.f) {
    float distance=unitsPerMetre*distanceMetres;
    if(!base.usable() || !(verticalFov>0 && verticalFov<3.14159265f && aspect>0 &&
       unitsPerMetre>0 && distanceMetres>0 && distance>0 && std::isfinite(distance))) return {};
    float halfY=std::tan(.5f*verticalFov),halfX=aspect*halfY;
    if(!(halfX>0 && halfY>0 && std::isfinite(halfX) && std::isfinite(halfY))) return {};

    // Recovering a millimetre-scale eye offset by subtracting two large
    // world positions can move the mask between eyes on a cut. Seat already
    // stores that offset in metres. Use it only if both lenses were placed
    // from this exact base, preserving world-space projection for other rigs.
    bool useCabin=true;
    for(const Eye& e:pair.eye) {
        Vec v=e.cabin.position;
        Vec placed=plus(base.position,scale(base.fromXR({v.x,v.y,-v.z}),unitsPerMetre));
        Vec actual=e.optical.position;
        if(!finite(v) || placed.x!=actual.x || placed.y!=actual.y || placed.z!=actual.z)
            useCabin=false;
    }
    CinemaFrame result{};
    for(int i=0;i<2;++i) {
        const Eye& e=pair.eye[i];
        const Camera& lens=e.optical;
        if(!lens.usable() || !(e.r>e.l && e.u>e.d)) return {};
        // In camera coordinates divided by distance, the opening is at z=1.
        // Keep the plane fixed to the untracked game camera as either eye moves.
        auto local=[&](Vec p){return Vec{dot(p,base.right),dot(p,base.up),dot(p,base.forward)};};
        Vec origin=useCabin ? scale(e.cabin.position,1.f/distanceMetres)
                             : scale(local(minus(lens.position,base.position)),1.f/distance);
        if(!finite(origin) || origin.z>=1) return {};
        auto column=[&](int offset,Vec world) {
            // Ray-plane intersection times ray.z stays linear in eye UV, even
            // when the head turns enough to put a corner behind the eye.
            Vec ray=local(world);
            Vec h{(origin.x*ray.z+(1-origin.z)*ray.x)/halfX,
                  (origin.y*ray.z+(1-origin.z)*ray.y)/halfY,ray.z};
            if(!finite(h)) return false;
            auto& w=result.eye[i].warp;
            w[offset]=h.x; w[offset+1]=h.y; w[offset+2]=h.z;
            return true;
        };
        if(!column(0,plus(lens.forward,plus(scale(lens.right,e.l),scale(lens.up,e.u)))) ||
           !column(4,scale(lens.right,e.r-e.l)) ||
           !column(8,scale(lens.up,e.d-e.u))) return {};
    }
    return result;
}
} // namespace ac6
