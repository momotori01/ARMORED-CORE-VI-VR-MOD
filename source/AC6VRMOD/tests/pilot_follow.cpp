// The body under a moving head (spec: soles fixed on the pedals, the closer to
// the head the more it follows, the hips lift by themselves). CPU only.
#include "seat_home.hpp"
#include "pilot.hpp"
#include <cstdio>

using namespace ac6;
#define REQUIRE(condition) do { if(!(condition)){std::fprintf(stderr,"pilot_follow:%d %s at head %.2f %.2f %.2f held %d\n",__LINE__,#condition,at.x,at.y,at.z,held);return 1;} }while(0)

namespace {
constexpr Vec collar{0,.521f,-.021f},chest{0,.42f,.05f},waist{0,.20f,.05f}; // of the bound suit, metres
Pilot pose(Vec head,bool held,Vec home=SeatTravel::rest){
    Pair pair{1};
    pair.home=home;
    for(int i=0;i<2;++i) pair.eye[i].cabin.position=plus(plus(head,home),{i?.032f:-.032f,0,0});
    GlovePose hands[2]{};
    if(held) for(int i=0;i<2;++i){hands[i].visible=true;hands[i].onHandle(i,{});}
    Pilot body;
    body.nativeHands=true;
    body.update(pair,hands);
    return body;
}
float apart(Vec a,Vec b){return Pilot::norm(minus(a,b));}
}

int main(){
    Vec at{};
    int held=0,poses=0;
    float neck=0,low=1,step=0;
    for(held=0;held<2;++held){
        const Pilot rest=pose({},held);
        const float seated=apart(rest.bone[1].at(collar),plus(eyePoint,SeatTravel::rest));
        // The whole head travel of Limits: 28 cm sideways, 24 up and down, 32 ahead, 15 back.
        for(int i=-7;i<=7;++i) for(int j=-6;j<=6;++j) for(int k=-4;k<=8;++k){
            at={i*.04f,j*.04f,k<0?k*.0375f:k*.04f};
            if((at.x*at.x)/(.28f*.28f)+(at.y*at.y)/(.24f*.24f)+(at.z*at.z)/(.32f*.32f)>1.0001f) continue;
            ++poses;
            const Pilot body=pose(at,held);
            for(int foot:{6,11}){
                REQUIRE(apart(body.bone[foot].p,rest.bone[foot].p)<1e-6f);
                const float s=foot==6?-1.f:1.f;
                const Vec sole{s*.169634f,-.888631f,-.082694f};
                REQUIRE(apart(body.bone[foot-1].at(sole),body.bone[foot].at(sole))<.0005f); // the shin still ends at it
            }
            const Vec eye=plus(plus(eyePoint,SeatTravel::rest),at);
            const Vec top=body.bone[1].at(collar);
            const float gap=apart(top,eye);
            neck=std::max(neck,gap-seated);
            low=std::min(low,eye.y-top.y);
            // The neck stretches by 7.5 cm at most. With both hands on the sticks the
            // length of the arms holds the shoulders: 9.5 cm, and 14 leaning far back.
            // (The hips at a flat 46 percent of the head gave 13, 11.6 and 15.9.)
            REQUIRE(gap<seated+(!held?.075f:k<0?.140f:.095f));
            // The head never sinks into the collar.
            REQUIRE(eye.y-top.y>.090f);
            // Straight up, ahead and sideways: hips, waist and chest in this order.
            const bool one=(i!=0)+(j!=0)+(k!=0)==1;
            if(one && k>=0){
                const float hips=apart(body.bone[0].p,rest.bone[0].p);
                const float middle=apart(body.bone[1].at(waist),rest.bone[1].at(waist));
                const float upper=apart(body.bone[1].at(chest),rest.bone[1].at(chest));
                REQUIRE(hips<=middle+1e-4f && middle<=upper+1e-4f && upper<=Pilot::norm(at)+.01f);
            }
            // No jump: 1 mm of the head never moves the chest by more than 2.5.
            for(Vec d:{Vec{.001f,0,0},Vec{0,.001f,0},Vec{0,0,.001f}}){
                const float moved=apart(pose(plus(at,d),held).bone[1].at(chest),body.bone[1].at(chest));
                step=std::max(step,moved);
                REQUIRE(moved<.0025f);
            }
        }
        at={0,.23f,.06f}; // out of the seat: the hips go along
        REQUIRE(pose(at,held).bone[0].p.y-rest.bone[0].p.y>.14f);
        REQUIRE(apart(pose(at,held).bone[1].at(chest),rest.bone[1].at(chest))>
                apart(pose(at,held).bone[0].p,rest.bone[0].p)+.015f); // and the chest clearly more
        at={0,.01f,0}; // a nod does not lift them
        REQUIRE(pose(at,held).bone[0].p.y-rest.bone[0].p.y<.004f);
    }
    std::printf("Pilot follow OK: %d head places, neck +%.1f cm at most, eyes %.1f cm above the collar at least, %.2f mm per mm\n",
                poses,neck*100,low*100,step*1000);
    return 0;
}
