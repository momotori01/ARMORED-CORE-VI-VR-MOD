// How the glove lies on a controller. The numbers here are measured on their own: the skeleton that the user's Enshrouded VR
// MOD recorded, the hand as the user set it in the EDF6 VR MOD, SteamVR's own hand poses, and a pilot who holds an Index at ease.
// No render device, no game.
#include "pilot.hpp"
#include <cstdio>
#include <cmath>
using namespace ac6;
namespace {
int failed{};
void check(bool ok,const char* what){if(!ok){++failed;std::printf("FAIL %s\n",what);}}
constexpr float deg=57.29578f;
float angle(Vec a,Vec b){return std::acos(std::clamp(dot(a,b)/std::sqrt(dot(a,a)*dot(b,b)),-1.f,1.f))*deg;}
Rot about(Vec k,float degrees){const float a=degrees/deg/2,s=std::sin(a);return {k.x*s,k.y*s,k.z*s,std::cos(a)};}
Rot times(Rot a,Rot b){
    const Vec u{a.x,a.y,a.z},v{b.x,b.y,b.z},w=plus(cross(u,v),plus(scale(v,a.w),scale(u,b.w)));
    return {w.x,w.y,w.z,a.w*b.w-dot(u,v)};
}
struct Shown {Vec fingers,palm,thumbward,wrist,middle,index,tip,edge;};
// What is drawn: the bones of the pilot's hand for a controller at `at` (metres right, up, ahead of the eyes), turned by q.
Shown shown(int i,Rot q,const HandHold& hold,Vec at={.2f,-.35f,.35f},float trigger=0){
    HandInput h{};
    h.tracked=h.oriented=true;h.rotation=q;h.trigger=trigger;h.hold=hold;
    if(!i) at.x=-at.x;
    XrPosef anchor{{0,0,0,1},{0,0,0}};
    h.position={at.x,at.y,2-at.z};
    GlovePose poses[2]{};
    poses[i].update(h,anchor);
    check(poses[i].visible && poses[i].basis.usable(),"the glove is there, its axes square");
    Pilot p{};p.nativeHands=true;
    Pair pair{};
    p.update(pair,poses);
    const float s=i?1.f:-1.f;
    const auto joint=[&](int k,Vec v){v.x*=s;return p.fingers[16*i+k].at(v);};
    Shown out{};
    out.wrist=joint(0,{.586532f,.065954f,-.074236f});
    out.index=joint(1,{.65071f,.00444f,-.03869f});
    out.middle=joint(4,{.65514f,.00054f,-.06094f});
    const Vec little=joint(10,{.64090f,.00402f,-.10555f});
    out.edge=little;
    out.fingers=Pilot::unit(minus(out.middle,out.wrist),{});
    // A chord across both knuckles tilts as the hand cups. Check the
    // controller alignment in the palm frame, then the real moving edge
    // relative to that frame, at every pilot size and grip orientation.
    const Vec outer=joint(0,{.64090f,.00402f,-.10555f});
    out.thumbward=Pilot::unit(minus(out.index,outer),{});
    const Vec inward=Pilot::unit(p.fingers[16*i].direction({-s*.72194f,-.69196f,0}),{});
    const Vec cupped=minus(little,outer);
    check(Pilot::norm(minus(cupped,scale(inward,.004964f*bodysize::scale())))<.00005f,"little knuckle cups inwards without rotating the wrist");
    out.palm=Pilot::unit(scale(cross(out.thumbward,out.fingers),-s),{}); // left-handed axes: right, up, ahead
    out.tip=Ignition::fingertip(poses[i],i);
    // Into the frame of the grip pose: right, up, along its -Z.
    const Vec zero=h.inSeat(anchor);
    const auto axis=[&](Vec v){return Camera{}.fromXR(rotate(q,v));};
    const Vec x=axis({1,0,0}),y=axis({0,1,0}),z=axis({0,0,-1});
    const auto turn=[&](Vec v){return Vec{dot(v,x),dot(v,y),dot(v,z)};};
    for(Vec* v:{&out.fingers,&out.palm,&out.thumbward}) *v=turn(*v);
    for(Vec* v:{&out.wrist,&out.middle,&out.index,&out.tip,&out.edge}) *v=turn(minus(*v,zero));
    return out;
}
float below(Vec fingers){return std::atan2(-fingers.y,fingers.z)*deg;} // the handle's -Z
}
int main(){
    const struct {const char* name;float fingers,near;Vec palm;} devices[]={
        // right, up, ahead of the grip pose (metres): the middle of wrist and middle knuckle, on a wand as SteamVR has it
        {"/interaction_profiles/valve/index_controller",54.6f,1,{.0496f,.0336f,-.0072f}},
        {"/interaction_profiles/oculus/touch_controller",60.3f,1.1f,{.0468f,.0296f,-.0081f}},
        {"/interaction_profiles/htc/vive_controller",54.6f,1,{.0461f,.0266f,-.0253f}},
        {"/interaction_profiles/microsoft/motion_controller",54.6f,1,{.0461f,.0266f,-.0253f}},
        {"",54.6f,1,{.0496f,.0336f,-.0072f}}};
    const Rot turns[]={{0,0,0,1},about({1,0,0},60),times(about({0,1,0},35),about({1,0,0},-20)),times(about({0,0,1},70),about({1,0,0},15))};
    for(const auto& d:devices) for(int i=0;i<2;++i) for(const Rot q:turns){
        const float s=i?1.f:-1.f;
        const auto v=shown(i,q,handhold::of(d.name,i));
        // Enshrouded, right hand in the raw grip pose: fingers (.051,-.814,.579 ahead), palm (-.998,-.069,-.009).
        check(std::abs(below(v.fingers)-d.fingers)<d.near,"the fingers as far below the handle as in Enshrouded");
        check(angle(v.palm,{-s*.998f,-.069f,-.009f})<3,"the palm to the other hand");
        const Vec palm=scale(plus(v.wrist,v.middle),.5f);
        check(Pilot::norm(minus(palm,{s*d.palm.x,d.palm.y,d.palm.z}))<.003f,"the palm where it is on this controller");
    }
    // A hand that stands on a desk on its edge, the little finger down: that edge was drawn 3 cm too low, on an Index, for a pilot of 170 cm
    // (BACKLOG 132). It is raised by that, and on a Touch by as much as the EDF6 VR MOD has it higher, for each hand and each size of
    // pilot: only the breadth of the hand itself moves its edge.
    const struct {int device;float was,raised;} desks[]={{0,-.0615f,.034f},{1,-.0505f,.017f}};
    const int size=bodysize::step;
    for(const auto& d:desks) for(int i=0;i<2;++i) for(int step=0;step<int(bodysize::kCm.size());++step){
        bodysize::step=step;
        const auto v=shown(i,turns[step%4],handhold::of(devices[d.device].name,i),{.2f,-.40f,.25f}); // near enough for the arm of 150 cm
        const Vec along=v.fingers,up=Pilot::unit(minus(v.thumbward,scale(along,dot(v.thumbward,along))),{});
        const float edge=dot(v.edge,up),wide=.0432f*(bodysize::scale()-.8947f);
        if(step==bodysize::kFirst) std::printf("%s hand %d: the little knuckle %.1f mm up its breadth, %.1f before\n",devices[d.device].name,i,edge*1000,d.was*1000);
        check(std::abs(edge+wide-d.was-d.raised)<.0015f,"a hand that stands on its edge is as high as the real one");
        const Vec palm=scale(plus(v.wrist,v.middle),.5f);
        const float s=i?1.f:-1.f;const Vec at=devices[d.device].palm;
        check(Pilot::norm(minus(palm,{s*at.x,at.y,at.z}))<.003f,"and the palm of every pilot lies where it is on the controller");
    }
    bodysize::step=size;
    {   // The two hands are mirror images.
        const auto r=shown(1,{0,0,0,1},handhold::of(devices[0].name,1)),l=shown(0,{0,0,0,1},handhold::of(devices[0].name,0));
        for(auto [a,b]:{std::pair{r.wrist,l.wrist},{r.middle,l.middle},{r.index,l.index},{r.tip,l.tip}})
            check(Pilot::norm(minus(a,{-b.x,b.y,b.z}))<1e-4f,"left and right are mirror images");
    }
    {   // An Index at ease, as measured in Enshrouded: the handle's -Z up (.96). The hand points ahead, not at the ceiling.
        const Rot ease=about({1,0,0},74);
        const auto v=shown(1,ease,handhold::of(devices[0].name,1));
        const float a=74/deg;
        const Vec ahead{v.fingers.x,v.fingers.y*std::cos(a)+v.fingers.z*std::sin(a),v.fingers.z*std::cos(a)-v.fingers.y*std::sin(a)};
        const float up=std::asin(ahead.y)*deg;
        std::printf("at ease the fingers point %.1f degrees up\n",up);
        check(up>0 && up<25,"at ease the hand points ahead");
        // The trigger of an Index is 50 mm below the grip pose and 35 ahead of it: the straight index ends there, or a little beyond.
        std::printf("fingertip %.0f right %.0f up %.0f ahead of the grip pose, mm\n",v.tip.x*1000,v.tip.y*1000,v.tip.z*1000);
        check(v.tip.y<-.045f && v.tip.y>-.11f && v.tip.z>.02f && v.tip.z<.09f,"the fingertip where that of a real hand is");
    }
    {   // grip() is the way back: what a made-up hand has to send for a glove.
        for(int i=0;i<2;++i){
            const HandHold h=handhold::of(devices[1].name,i);
            const float c=std::cos(.4f),s=std::sin(.4f);
            const Camera glove{{c,0,-s},{0,1,0},{s,0,c},{.1f,.8f,.3f}};
            const auto again=h.lay(h.grip(glove));
            for(auto [a,b]:{std::pair{glove.right,again.right},{glove.up,again.up},{glove.forward,again.forward},{glove.position,again.position}})
                check(Pilot::norm(minus(a,b))<1e-4f,"there and back");
        }
    }
    {   // What decides about a stick does not move: the place of the hand is that of the grip pose.
        HandInput a{};a.tracked=a.oriented=true;a.position={.3f,-.4f,1.7f};
        HandInput b=a;b.hold=handhold::of(devices[0].name,1);
        const XrPosef anchor{{0,0,0,1},{0,0,0}};
        const Vec p=a.inSeat(anchor),q=b.inSeat(anchor);
        check(p.x==q.x && p.y==q.y && p.z==q.z,"the place that takes hold of a stick is the same");
    }
    std::printf(failed?"%d checks failed\n":"hand hold ok\n",failed);
    return failed!=0;
}
