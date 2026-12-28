#include "cabin_rim.hpp"
#include <cstdio>
#define CHECK(x) do{ if(!(x)){ std::printf("line %d: %s\n",__LINE__,#x); ++failed; } }while(0)
using namespace ac6;
namespace {
int failed=0;
constexpr float deg=3.14159265f/180;
Vec towards(float right,float up){ return {std::sin(right*deg)*std::cos(up*deg),std::sin(up*deg),std::cos(right*deg)*std::cos(up*deg)}; }
// The highest elevation, in degrees, that is hidden that way.
float rim(Vec from,float right){
    for(float up=60;up>-60;up-=.25f) if(cabinrim::hides(from,towards(right,up))) return up;
    return -60;
}
}
int main(){
    // What the mesh gives, seen from the eye point (build/tmp/ws-markers/covered/rim.npz, whole degrees).
    struct { float right,up; } const mesh[]{{0,-15},{6,-16},{15,-19},{27,-23},{36,-31},{57,-35},{75,-32},{96,-24},{111,-14},{123,0},{132,14},{144,29},{156,35},{168,38},{180,38}};
    for(const auto& m:mesh) for(const float side:{1.f,-1.f}){
        const float got=rim(eyePoint,side*m.right);
        if(std::abs(got-m.up)>2.f){ std::printf("%.0f degrees: rim at %.2f, the mesh has %.0f\n",side*m.right,got,m.up); ++failed; }
    }
    // Everything below the rim is hidden and everything above it is not, straight down and straight up too.
    for(float right=-180;right<180;right+=7.5f){
        const float edge=rim(eyePoint,right);
        for(float up=-90;up<=90;up+=2.5f) if(std::abs(up-edge)>.5f && cabinrim::hides(eyePoint,towards(right,up))!=(up<edge)){ std::printf("%.1f %.1f\n",right,up); ++failed; }
    }
    // The pilot rises and leans forward: more of the ground comes over the panel. The seat goes down: less.
    CHECK(rim(plus(eyePoint,{0,.1f,.1f}),0)<rim(eyePoint,0)-5);
    CHECK(rim(plus(eyePoint,{0,-.036f,0}),0)>rim(eyePoint,0)+1);
    // Some play below the rim.
    const float edge=rim(eyePoint,0);
    CHECK(cabinrim::hides(eyePoint,towards(0,edge-.5f)) && !cabinrim::hides(eyePoint,towards(0,edge-.5f),.02f) && cabinrim::hides(eyePoint,towards(0,edge-2.f),.02f));
    // Nothing to say.
    CHECK(!cabinrim::hides(eyePoint,Vec{}) && !cabinrim::hides(Vec{NAN,0,0},Vec{0,-1,1}) && !cabinrim::hides(eyePoint,Vec{0,NAN,1}));
    // An eye of a pair: what counts is where the point is for the head in the cabin, whichever way the AC and the head look.
    {
        Eye eye;                                        // the head level, the AC looking along +x of the world and standing at 100,50,100
        eye.optical={{0,0,-1},{0,1,0},{1,0,0},{100,50,100}};
        CHECK(!cabinrim::hides(eye,{600,40,100}) && cabinrim::hides(eye,{600,-150,100}));       // 1 and 22 degrees below
        const float s=std::sin(40*deg),c=std::cos(40*deg);
        eye.optical.forward={c,-s,0};eye.optical.up={s,c,0};                                    // the head looks down at the panel
        eye.cabin.forward={0,-s,c};eye.cabin.up={0,c,s};
        CHECK(!cabinrim::hides(eye,{600,40,100}) && cabinrim::hides(eye,{600,-150,100}));       // which hides the same
        eye.optical.forward={c,0,s};eye.optical.up={0,1,0};eye.optical.right={s,0,-c};          // the head turned 40 degrees to the left
        eye.cabin.forward={-s,0,c};eye.cabin.up={0,1,0};eye.cabin.right={c,0,s};
        CHECK(!cabinrim::hides(eye,{600,40,100}) && cabinrim::hides(eye,{600,-150,100}));
    }
    if(!failed) std::puts("cabin rim: ok");
    return failed?1:0;
}
