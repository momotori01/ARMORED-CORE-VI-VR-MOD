// The seat pitches about the eye, the AC does not (AimFollow, DrawnEase): the covers over the neck and the arm roots stay on the AC.
#include "ac6_body.hpp"
#include <cstdio>
using namespace ac6;
#define CHECK(c) do{if(!(c)){std::printf("core_cover_tilt line %d: %s\n",__LINE__,#c);return 1;}}while(0)
namespace {
float apart(Vec a,Vec b){auto d=minus(a,b);return std::sqrt(dot(d,d));}
// monitorUntilted of monitor.hpp, about the eye point, as monitorPicture uses it.
Vec untilted(Vec p,float sine){
    const Vec v=minus(p,eyePoint);const float k=std::sqrt(1-sine*sine);
    return plus(eyePoint,{v.x,v.y*k+v.z*sine,v.z*k-v.y*sine});
}
Camera turned(float yaw,float pitch,Vec at){
    const Vec f{std::sin(yaw)*std::cos(pitch),std::sin(pitch),std::cos(yaw)*std::cos(pitch)},r{std::cos(yaw),0,-std::sin(yaw)};
    return {r,cross(f,r),f,at};
}
}
int main(){
    constexpr float degree=.01745329f;
    // Neck over and ahead of the eye, shoulders: 8070, 1080, 3010, 2010 (docs/core_seats.md, rounded).
    const struct{unsigned id;float up,ahead,side,armUp,armAhead;} cores[]={
        {8070,.57f,-.04f,1.74f,.38f,-.35f},{1080,1.82f,.61f,1.9f,.9f,.2f},{3010,.65f,.98f,1.6f,.3f,.4f},{2010,1.55f,1.10f,1.7f,.8f,.6f}};
    const float units=Limits{}.unitsPerMetre;
    float most=0,least=9;
    for(const auto& k:cores){
        CoreFit fit;fit.id=k.id;fit.eye={0,1.4f,.6f};fit.spine={0,.2f,.1f};
        fit.neck=plus(fit.eye,{0,k.up,k.ahead});fit.head=plus(fit.neck,{0,.08f,.01f});
        fit.left=plus(fit.eye,{-k.side,k.armUp,k.armAhead});fit.right=plus(fit.eye,{k.side,k.armUp,k.armAhead});
        CHECK(fit.valid());
        for(float yaw:{0.f,2.1f}) for(float lean:{0.f,-.6f}) for(float a=-45;a<=45;a+=15){
            const auto torso=turned(yaw,lean,{120,-8,33});
            BodySample still{1,k.id,torso,fit,units};
            // In two steps, as the camera does it: DrawnEase, then AimFollow.
            const auto first=body::pitched(still,.3f*a*degree,units);CHECK(first);
            const auto seat=body::pitched(*first,.7f*a*degree,units);CHECK(seat);
            const auto at=seat->locate(1,units),before=still.locate(1,units);CHECK(at && before);
            CHECK(apart(at->position,before->position)<.01f*units);
            // A head that goes with the seat turns about the eye with it (head_follow.hpp, Lining::neckOnSeat): seen from the
            // seat its neck stays where it is without a tilt. The camera then gives it no shift.
            {
                const auto kept=seat->lining({},units).neck,plain=still.lining({},units).neck;
                CHECK(apart(kept,plain)<.002f);
                const Vec d=scale(minus(fit.neck,fit.spine),units),up=torso.up,ahead=torso.forward;
                const Vec world=plus(torso.position,plus(scale(torso.right,d.x),plus(scale(up,d.y),scale(ahead,d.z))));
                const Vec from=scale(minus(world,before->position),1/units);
                const float s=std::sin(a*degree),c=std::cos(a*degree),y=dot(from,up),z=dot(from,ahead);
                const Vec turned=plus(scale(torso.right,dot(from,torso.right)),plus(scale(up,y*c+z*s),scale(ahead,z*c-y*s)));
                const Vec seen=plus(eyePoint,{dot(turned,at->right),dot(turned,at->up),dot(turned,at->forward)});
                CHECK(apart(seen,plain)<.002f);
            }
            for(Vec moved:{Vec{},Vec{.05f,-.11f,.08f}}){ // the filtered camera against the measured one, metres
                const Vec eye=plus(at->position,scale(moved,units));
                const auto cover=seat->lining(scale(moved,units),units);
                CHECK(std::abs(cover.tilt-a*degree)<1e-5f && cover.valid());
                const Vec joint[3]={fit.neck,fit.left,fit.right},kept[3]={cover.neck,cover.port,cover.starboard};
                for(int j=0;j<3;++j){
                    const Vec d=scale(minus(joint[j],fit.spine),units);
                    const Vec world=plus(torso.position,plus(scale(torso.right,d.x),plus(scale(torso.up,d.y),scale(torso.forward,d.z))));
                    const Vec q=scale(minus(world,eye),1/units);
                    // Where the player in the tilted seat finds the joint of the AC.
                    const Vec seen=plus(eyePoint,{dot(q,at->right),dot(q,at->up),dot(q,at->forward)});
                    const auto want=untilted(seen,std::sin(cover.tilt));
                    most=std::max(most,apart(want,kept[j]));
                    if(j==0 && std::abs(a)>44) least=std::min(least,apart(seen,want));
                }
            }
        }
    }
    CHECK(most<.002f);
    CHECK(least>.4f); // what the covers were off by without this
    // The seat rides up against the AC in a boost: the covers stay.
    CoreCover low{{{0,eyePoint.y+.57f-.32f,-.3f},.24f,{-1.7f,1.4f,-.5f},{1.7f,1.4f,-.5f},true,true}};
    CHECK(low.valid());
    low.neck.y=eyePoint.y+.1f;CHECK(!low.valid());
    std::printf("core_cover_tilt ok: %.4f m off at the most, %.2f m without the turn\n",most,least);
}
