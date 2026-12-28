#pragma once
#include "stereo.hpp"

namespace ac6 {
struct MarkerStyle {
    float width,height; // Full spans in eye tangent space, independent of pixel resolution.
    XrVector2f pivot{.5f,.5f}; // Image UV at the world point.
    float tallest=.06f; // Cap of the height, tangent space.
};
inline constexpr MarkerStyle enemyHp{.12f,.012f,{.5f,1.f}};
inline constexpr MarkerStyle destination{.036f,.036f};
inline constexpr MarkerStyle reticle{.055f,.055f};

struct MarkerQuad {
    XrVector2f anchor; // Unclipped UV in the final eye image.
    Rect destinationUV,sourceUV;
};
using MarkerPair=std::array<std::optional<MarkerQuad>,2>;

inline MarkerPair projectMarker(const Pair& pair,Vec world,MarkerStyle style){
    MarkerPair out{};
    auto pivot=style.pivot;
    if(!(style.width>0 && style.height>0 && std::isfinite(style.width) && std::isfinite(style.height) &&
         pivot.x>=0 && pivot.x<=1 && pivot.y>=0 && pivot.y<=1)) return out;

    // One scale for both eyes, even when the optical FOVs differ. At the optical
    // axis the provisional caps are about 8 by 3.4 degrees, less for narrow views.
    float maxWidth=.14f,maxHeight=style.tallest;
    for(const auto& e:pair.eye){
        float x=e.r-e.l,y=e.u-e.d;
        if(!(x>0 && y>0 && std::isfinite(x) && std::isfinite(y))) return out;
        maxWidth=std::min(maxWidth,.12f*x);
        maxHeight=std::min(maxHeight,.06f*y);
    }
    float factor=std::min({1.f,maxWidth/style.width,maxHeight/style.height});
    for(int i=0;i<2;++i){
        const auto& e=pair.eye[i];
        auto uv=e.project(world);
        if(!uv || !std::isfinite(uv->x) || !std::isfinite(uv->y)) continue;
        float w=style.width*factor/(e.r-e.l),h=style.height*factor/(e.u-e.d);
        float x=uv->x-pivot.x*w,y=uv->y-pivot.y*h;
        Rect dst{std::max(0.f,x),std::max(0.f,y),std::min(1.f,x+w),std::min(1.f,y+h)};
        if(!(dst.left<dst.right && dst.top<dst.bottom)) continue;
        // Trim the same edges from the source. Never recenter a partially visible marker.
        Rect src{x<0 ? -x/w : 0.f, y<0 ? -y/h : 0.f,
                 x+w>1 ? (1-x)/w : 1.f, y+h>1 ? (1-y)/h : 1.f};
        out[i]=MarkerQuad{*uv,dst,src};
    }
    return out;
}

// Take the vehicle basis before Seat::locate applies head tracking. Aim slopes
// are right/up per unit of forward depth, supplied only by the game or levers.
inline std::optional<Vec> fcsPoint(const Camera& vehicle,float depth,XrVector2f aim={}){
    if(!vehicle.usable() || !(depth>0) || !std::isfinite(depth)) return {};
    Vec point=plus(vehicle.position,scale(vehicle.fromXR({aim.x,aim.y,-1}),depth));
    if(!finite(point)) return {};
    return point;
}
} // namespace ac6
