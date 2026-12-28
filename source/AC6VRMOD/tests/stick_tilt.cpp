// A stick is tilted as a real one is: by turning the controller, about its foot, which stands on the armrest (BACKLOG 133), or anyhow. Moving the
// whole hand is nothing (221). With hands as people have them: any grip, a foot that is not straight below, tremor, a thumb that presses, a
// wrist that gives way while the arm pushes. CPU only.
#include "controls.hpp"
#include <cstdio>
#include <random>

namespace {
using namespace ac6;
#define REQUIRE(x) do { if(!(x)){std::fprintf(stderr,"stick_tilt:%d %s\n",__LINE__,#x);return false;} }while(0)
constexpr float degree=.0174532925f;
Rot times(Rot a,Rot b){
    const Vec u{a.x,a.y,a.z},v{b.x,b.y,b.z},w=plus(cross(u,v),plus(scale(v,a.w),scale(u,b.w)));
    return {w.x,w.y,w.z,a.w*b.w-dot(u,v)};
}
float length(Vec v){return std::sqrt(dot(v,v));}
// About an axis of the cabin (left-handed), in the axes of the headset.
Rot spin(Vec axis,float angle){
    axis=scale(axis,1/length(axis));
    const float s=-std::sin(angle/2);
    return {axis.x*s,axis.y*s,-axis.z*s,std::cos(angle/2)};
}
// The turn that leans something upright over to the right (x) and ahead (z).
struct Lean {Vec axis;float angle;};
Lean over(float x,float z,float angle){return {cross({0,1,0},{x,0,z}),angle};}

struct Hand {
    Pair pair{};
    Levers levers{};
    HandInput raw[2]{};
    Rot hold[2]{{0,0,0,1},{0,0,0,1}};
    Vec at[2]{grips[0],grips[1]};      // where it takes hold
    int i;
    Hand(int side,bool force,Rot seat,Rot how,Vec off={}):i(side){
        pair.panel={seat,{.3f,1.2f,-1.7f}};
        hold[i]=how;
        at[i]=plus(grips[i],off);
        for(auto& h:raw){h.tracked=h.oriented=true;h.force=force;}
        put({},{{0,1,0},0});
        levers.update(raw,pair);
        raw[i].pressure=1;
        levers.update(raw,pair);
    }
    // The foot of the controller from its grip, in the cabin: along the +Z of the grip pose.
    Vec foot(float down) const {return Camera{}.fromXR(rotate(hold[i],{0,0,down}));}
    // The hand turned about a place that is `centre` from the grip, and moved by `by`.
    void put(Vec by,Lean l,Vec centre={}){
        const auto anchor=pair.anchor();
        for(int k=0;k<2;++k){
            const bool own=k==i;
            const Vec seen=minus(plus(at[k],own?plus(by,l.angle!=0?minus(centre,turned(centre,scale(l.axis,1/length(l.axis)),l.angle)):Vec{}):Vec{}),eyePoint);
            raw[k].position=plus(anchor.position,rotate(anchor.orientation,{seen.x,seen.y,2-seen.z}));
            raw[k].rotation=times(anchor.orientation,own && l.angle!=0?times(spin(l.axis,l.angle),hold[k]):hold[k]);
        }
    }
    XrVector2f step(){levers.update(raw,pair);return levers.side[i].axis;}
    XrVector2f tilt(float x,float z,float angle,float down,Vec by={}){put(by,over(x,z,angle),foot(down));return step();}
};
constexpr float feet[]={.05f,.08f,.10f,.13f};       // from the middle of the grip to the end of a Touch and of an Index

// The foot stays on the armrest, the hand turns: nothing within 1 degree, all of it at the end of that way, in the way that it is turned.
bool foot(){
    std::mt19937 dice{5};
    std::uniform_real_distribution<float> some(-1,1);
    int seen=0;
    for(int side:{0,1}) for(bool force:{true,false}) for(int grip=0;grip<12;++grip){
        // Upright within 45 degrees as a hand holds it on an armrest, turned anyhow about that. An OpenXR grip has its -Z up.
        const Rot how=times(times(spin({0,1,0},3.1f*some(dice)),spin({1,0,0},.55f*some(dice))),times(spin({0,0,1},.45f*some(dice)),spin({1,0,0},-90*degree)));
        const Rot seat=spin({.1f*some(dice),1,.1f*some(dice)},3*some(dice));
        for(float down:feet){
            Hand h(side,force,seat,how,{.05f*some(dice),.05f*some(dice),.05f*some(dice)});
            REQUIRE(h.levers.side[side].latched && h.foot(down).y<-.6f*down);
            for(int to=0;to<16;++to){
                const float x=std::sin(to*.3926991f),z=std::cos(to*.3926991f);
                const auto toward=[&](XrVector2f a){return a.x*x+a.y*z;};
                float last=0;
                for(float d=0;d<=40;d+=.5f){
                    const auto a=h.tilt(x,z,d*degree,down);
                    const float n=std::hypot(a.x,a.y);
                    const float full=1/std::hypot(x*degree/Handle::sideFull,z*degree/Handle::end(z));
                    if(d<=.9f) REQUIRE(n<1e-3f);
                    if(d>=3.5f) REQUIRE(n>0 && toward(a)>.92f*n);
                    if(d>=full+.1f) REQUIRE(n>.999f);
                    if(std::abs(d-full/2)<.3f) REQUIRE(n>.42f && n<.52f);        // half of it at half the way
                    REQUIRE(n>=last-1e-4f && n<=1.0001f);
                    last=n;
                }
                const auto back=h.tilt(x,z,0,down);
                REQUIRE(std::hypot(back.x,back.y)<1e-3f);
                ++seen;
            }
            // Turned about the upright on that foot, as one looks for a better grip: nothing.
            for(float d:{-20.f,-10.f,10.f,20.f}){
                h.put({},{{0,1,0},d*degree},h.foot(down));
                const auto a=h.step();
                REQUIRE(std::hypot(a.x,a.y)<1e-3f);
            }
        }
    }
    std::printf("foot on the armrest: %d ways\n",seen);
    return true;
}
// The whole hand goes anywhere: that says nothing, and takes nothing from what the lean says (BACKLOG 221).
bool carried(){
    std::mt19937 dice{6};
    std::uniform_real_distribution<float> some(-1,1);
    for(int side:{0,1}) for(int n=0;n<400;++n){
        Hand h(side,n&1,spin({0,1,0},3*some(dice)),times(spin({0,1,0},some(dice)),spin({1,0,0},some(dice))));
        const float a=3.1415927f*some(dice),x=std::sin(a),z=std::cos(a);
        for(float far_:{.005f,.03f,.06f,.12f,.25f}){
            h.put({x*far_,.3f*far_*some(dice),z*far_},{{0,1,0},0});
            const auto none=h.step();
            REQUIRE(std::hypot(none.x,none.y)<1e-3f);
            for(float turn:{4.f,10.f,30.f}){
                const Lean l=over(some(dice)+.01f,some(dice),turn*degree);
                h.put({},l);const auto still=h.step();
                h.put({x*far_,.3f*far_*some(dice),z*far_},l);const auto gone=h.step();
                REQUIRE(std::abs(still.x-gone.x)<1e-3f && std::abs(still.y-gone.y)<1e-3f && std::hypot(still.x,still.y)>.05f);
            }
        }
    }
    // Nor does an arm that swings about its elbow with a wrist that does not lean.
    for(int side:{0,1}) for(float to:{-12.f,12.f}){
        Hand h(side,true,{0,0,0,1},{0,0,0,1});
        h.put({},{{0,1,0},to*degree},{0,0,-.32f});
        const auto a=h.step();
        REQUIRE(std::hypot(a.x,a.y)<1e-3f);
    }
    return true;
}
// What no pilot means: a hand that rests, a thumb that presses, a trigger that is pulled.
bool still(){
    for(int side:{0,1}) for(bool force:{true,false}) for(float hz:{8.f,10.f,12.f}) for(float down:feet){
        Hand h(side,force,{0,0,0,1},spin({1,0,0},-80*degree));
        const auto shaking=[&](float t,float x,float z,float angle){
            // 1 to 3 mm of tremor, and 1 degree of it.
            const float s=std::sin(6.2831853f*hz*t),c=std::cos(6.2831853f*hz*.9f*t);
            const Lean l=over(x+.0001f,z,angle*degree),r=over(s+.0001f,c,1*degree);
            h.put({.0025f*s,.0015f*c,.0015f*c},l,h.foot(down));
            h.raw[side].rotation=times(h.pair.anchor().orientation,times(spin(r.axis,r.angle),times(spin(l.axis,l.angle),h.hold[side])));
            return h.step();
        };
        for(int n=0;n<180;++n){
            shaking(n/90.f,0,1,.8f);
            const auto a=h.levers.says(side);
            REQUIRE(a.x==0 && a.y==0);
        }
        // Held half over it says half, and stays there.
        float least=1,most=0;
        for(int n=0;n<180;++n){
            const auto a=shaking(n/90.f,0,1,10);
            least=std::min(least,a.y);most=std::max(most,a.y);
            REQUIRE(std::abs(a.x)<.08f);
        }
        REQUIRE(least>.36f && most<.58f);
    }
    return true;
}
// No jump anywhere: a pose that is hardly another one never gives another answer, whatever way and turn come together. Looked at
// ten times as closely, every step is a tenth.
bool smooth(){
    std::mt19937 dice{9};
    std::uniform_real_distribution<float> some(-1,1);
    float worst=0;
    for(int fine:{1,10}) for(int side:{0,1}) for(int run=0;run<(fine>1?60:300);++run){
        Hand h(side,true,{0,0,0,1},spin({1,0,0},-90*degree*std::abs(some(dice))));
        const float p[6]{some(dice),some(dice),some(dice),some(dice),some(dice),some(dice)};
        XrVector2f last{};
        for(int n=0;n<=600*fine;++n){
            const float t=n*.01f/fine;  // slowly: at most 2 mm and .7 degrees from one to the next
            h.put({.08f*std::sin(t*(1+p[0]))*p[1],0,.08f*std::sin(t*(1+p[2]))},over(std::sin(3*std::sin(.4f*t*p[3])+p[4]),std::cos(3*std::sin(.4f*t*p[3])+p[4]),25*degree*std::sin(t*(.7f+.3f*p[5]))));
            const auto a=h.step();
            const float d=std::hypot(a.x-last.x,a.y-last.y);
            worst=std::max(worst,d*fine);
            REQUIRE(d*fine<.16f && std::hypot(a.x,a.y)<1.0001f);
            last=a;
        }
    }
    std::printf("largest step on a slow way: %.3f\n",worst);
    return true;
}
// The stick in the picture goes with it: at the end of its way it leans as far as it did.
bool drawn(){
    for(int side:{0,1}){
        Hand h(side,true,{0,0,0,1},spin({1,0,0},-90*degree));
        for(float d:{0.f,10.f,25.f}){
            const auto a=h.tilt(0,1,d*degree,.10f);
            const auto s=leverSlope(h.levers.side[side].lean());
            REQUIRE(std::abs(s.x)<1e-4f && (d==0?std::abs(s.y-restSin/restCos)<1e-5f:s.y>restSin/restCos+.45f*a.y));
        }
        REQUIRE(std::abs(std::atan(leverSlope(h.levers.side[side].lean()).y)/degree-6-24.7f)<.3f);
    }
    return true;
}
// Twisted, the right stick asks how the hand leans ahead and back, and not how it does to the sides.
bool twisted(){
    Hand h(1,true,{0,0,0,1},{0,0,0,1});
    h.levers.select(false,true);
    h.raw[1].pressure=0;h.levers.update(h.raw,h.pair);h.raw[1].pressure=1;h.levers.update(h.raw,h.pair);
    REQUIRE(h.levers.side[1].latched && h.levers.side[1].twist);
    for(int to=0;to<8;++to){
        h.put({},over(std::sin(to*.785f)+1e-4f,std::cos(to*.785f),20*degree));
        const auto a=h.step();
        const float z=std::cos(to*.785f);
        REQUIRE(std::abs(a.x)<1e-3f && (std::abs(z)<.1f?a.y==0:a.y*z>.4f));
    }
    h.put({0,0,.048f},{{0,1,0},0});REQUIRE(h.step().y==0);
    return true;
}
}
int main(){
    if(!foot() || !carried() || !still() || !smooth() || !drawn() || !twisted()) return 1;
    std::puts("PASS stick tilt: about the foot, the whole hand, tremor, no jumps, drawn, twisted");
}
