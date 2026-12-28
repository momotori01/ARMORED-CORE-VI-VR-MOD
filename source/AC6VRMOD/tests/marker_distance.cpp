// Synthetic AC TEST scale. No recording, runtime, device or game identity required.
#include "marker_frame.hpp"
#include <cstdio>
#include <numbers>

namespace {
using namespace ac6;
// Rounded seat candidate and rigid torso point, in metres. Vehicle faces -Z.
constexpr Camera vehicle{{-1,0,0},{0,1,0},{0,0,-1},{0,7.26f,.33f}};
constexpr Vec torso{0,8.47f,-164.49f};
constexpr float halfIpd=.032f;
constexpr float quarterTurn=std::numbers::pi_v<float>/2;

enum class Coverage { full, rightClipped, leftClipped, absent };

bool independentSight(){
    Pair pair{20};
    for(unsigned i=0;i<2;++i){
        auto& eye=pair.eye[i];
        eye.optical.position.x=i?halfIpd:-halfIpd;
        eye.l=eye.d=-1;eye.r=eye.u=1;
    }
    const VehicleSight own{Camera{},10,{.2f,0},{20,{0,0,.25f,.25f},{true,true}}};
    const WorldMarker ring{MarkerKind::enemyLock,47,{-1,0,5},{20,{.25f,0,.5f,.25f},{true,true}}};
    MarkerFrame frame;
    auto verify=[&](std::span<const WorldMarker> marks,bool showLeft,bool showRight){
        frame.build(pair,marks,own);
        for(unsigned eye=0;eye<2;++eye){
            const auto draws=frame.draws(20,eye);
            const bool visible=eye?showRight:showLeft;
            if(draws.size()!=(visible?2u:1u)) return false;
            const auto& shot=draws.back();
            const float dx=eye?halfIpd:-halfIpd;
            if(shot.kind!=MarkerKind::sight || shot.id!=0 ||
               std::abs(shot.quad.anchor.x-(.5f+.5f*(2-dx)/10))>.00001f) return false;
            if(visible){
                const auto& lock=draws.front();
                if(lock.kind!=MarkerKind::enemyLock || lock.id!=47 ||
                   std::abs(lock.quad.anchor.x-(.5f+.5f*(-1-dx)/5))>.00001f) return false;
            }
        }
        return true;
    };
    std::array duplicate{ring,ring};
    if(!verify(duplicate,true,true)) return false;
    duplicate[1].image.visible={true,false};
    if(!verify(duplicate,true,false)) return false;
    duplicate[1].point.x+=.5f;
    if(!verify(duplicate,false,false)) return false;
    for(unsigned i=0;i<6;++i){
        std::array one{ring};
        if(i==0) one[0].image.time=0;
        if(i==1) one[0].id=0;
        if(i==2) one[0].image.crop=own.image.crop;
        if(i==3) one[0].image.visible={};
        if(i==4) one[0].kind=MarkerKind::sight;
        if(i==5) one[0].image.time=19;
        if(!verify(one,false,false)) return false;
    }
    return true;
}

bool check(Seat& seat,XrTime time,float shift,float yaw,Coverage expected){
    // Rotate the eye baseline with the head. Positive yaw looks right.
    Rot turn{0,-std::sin(yaw/2),0,std::cos(yaw/2)};
    XrView views[2]{};
    for(int i=0;i<2;++i){
        views[i].type=XR_TYPE_VIEW;
        views[i].pose={turn,plus({shift,0,0},rotate(turn,{i?halfIpd:-halfIpd,0,0}))};
        views[i].fov={-quarterTurn/2,quarterTurn/2,quarterTurn/2,-quarterTurn/2};
    }
    auto pair=seat.locate(time,vehicle,views,1.f);
    if(!pair) return false;
    const std::array markers{WorldMarker{MarkerKind::distance,1,torso,{time,{0,0,1,1},{true,true}}}};
    MarkerFrame frame;
    frame.build(*pair,markers);
    auto both=frame.paired(time,[](const MarkerDraw&){return true;});
    for(unsigned i=0;i<2;++i){
        auto raw=frame.draws(time,i);
        if(both.draws(time,i).size()!=(expected==Coverage::full?1u:0u)) return false;
        if(expected==Coverage::absent){
            if(!raw.empty()) return false;
            continue;
        }
        if(raw.size()!=1) return false;
        const auto& q=raw[0].quad;
        // At the boundary only one eye loses part of the distance label.
        // Its partner must also be excluded from the paired submission.
        if((q.sourceUV.left>0)!=(expected==Coverage::rightClipped && i==1) ||
           (q.sourceUV.right<1)!=(expected==Coverage::leftClipped && i==0)) return false;

        // Independent pinhole reference at 1920 square, 90 degree FOV.
        // About 0.373 px disparity and 1.05 px movement for a 0.18 m lean.
        const double z=vehicle.position.z-torso.z;
        const double depth=z*std::cos(double(yaw))-shift*std::sin(double(yaw));
        const double side=-shift*std::cos(double(yaw))-z*std::sin(double(yaw));
        const double x=960+960*(side+(i?-halfIpd:halfIpd))/depth;
        const double y=960-960*(torso.y-vehicle.position.y)/depth;
        if(!(std::abs(1920.*q.anchor.x-x)<.002 && std::abs(1920.*q.anchor.y-y)<.002)) return false;
    }
    return true;
}
} // namespace

int main(){
    if(!independentSight()){
        std::fprintf(stderr,"enemy lock and vehicle sight separation failed\n");
        return 1;
    }
    Seat seat;
    // At this yaw a centred eye would see the distance tile exactly touch the edge.
    const auto edge=std::atan(1.f-distanceLabel.width/2);
    struct Sample {float shift,yaw;Coverage expected;};
    const Sample samples[]{
        {0,0,Coverage::full},{-.18f,0,Coverage::full},{.18f,0,Coverage::full},
        {-.18f,quarterTurn/3,Coverage::full},{.18f,-quarterTurn/3,Coverage::full},
        {0,edge,Coverage::rightClipped},{0,-edge,Coverage::leftClipped},
        {0,1.f,Coverage::absent},{0,2*quarterTurn,Coverage::absent},{0,0,Coverage::full}
    };
    XrTime time=0;
    for(auto s:samples){
        if(!check(seat,++time,s.shift,s.yaw,s.expected)){
            std::fprintf(stderr,"distance marker failed at shift %.3f m, yaw %.6f rad\n",s.shift,s.yaw);
            return 1;
        }
    }
    return 0;
}
