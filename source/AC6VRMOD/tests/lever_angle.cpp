// A stick goes by how far the hand has turned since it took hold, and by nothing else (BACKLOG 221).
#include "controls.hpp"
#include <cstdio>
#include <initializer_list>
using namespace ac6;
namespace {
#define REQUIRE(x) do { if(!(x)){std::fprintf(stderr,"lever_angle:%d %s\n",__LINE__,#x);return false;} }while(0)
constexpr float degree=.0174532925f;
Rot about(Vec axis,float degrees){const float s=std::sin(degrees*degree/2);return {axis.x*s,axis.y*s,axis.z*s,std::cos(degrees*degree/2)};}
struct Hand {
    Pair pair{};
    Levers levers{};
    HandInput raw[2]{};
    int i;
    Vec by{};               // how far the whole hand has gone, metres to the right, up and ahead
    Rot turn{0,0,0,1};      // and how it has turned, in the axes of the seat
    Rot first{0,0,0,1};     // as it was when it took hold
    explicit Hand(int side,bool twist=false,Rot held={0,0,0,1}):i(side),first(held){
        // The room lies any way round.
        pair.panel.orientation=about({0,1,0},37);
        if(twist) levers.select(false,true);
        for(auto& h:raw){h.tracked=h.oriented=h.force=true;}
        step();step();
        for(auto& h:raw) h.pressure=1;
        step();
    }
    XrVector2f step(float dt=1/90.f){
        const auto anchor=pair.anchor();
        for(int k=0;k<2;++k){
            const Vec at=plus(grips[k],k==i?by:Vec{}),seen=minus(at,eyePoint);
            raw[k].position=plus(anchor.position,rotate(anchor.orientation,{seen.x,seen.y,2-seen.z}));
            raw[k].rotation=Handle::times(anchor.orientation,k==i?Handle::times(turn,first):first);
        }
        levers.update(raw,pair);
        levers.early(false);
        levers.ease(dt);
        return levers.side[i].axis;
    }
    // Leant so many degrees to the right and ahead, turned so many to the right.
    XrVector2f lean(float right,float ahead,float round=0){
        const float angle=std::hypot(right,ahead);
        const Rot over=angle>0?about({-ahead/angle,0,-right/angle},angle):Rot{0,0,0,1};
        turn=Handle::times(over,about({0,1,0},-round));
        return step();
    }
};
// However the hand slides: nothing, from either stick, at once or after a while, with the wrist as it was.
bool slides(){
    for(int side=0;side<2;++side) for(bool twist:{false,true}) for(bool toggle:{false,true}) for(float far:{.05f,.10f,.14f}) for(int way=0;way<8;++way){
        Hand h(side,twist && side,about({.6f,.64f,.48f},70));
        h.levers.toggle=toggle;
        const float a=way*.7853982f;
        for(int k=1;k<=180;++k){
            const float part=std::min(1.f,k/20.f)*far;
            h.by={part*std::cos(a),part*.3f,part*std::sin(a)};
            const auto axis=h.step();
            const auto says=h.levers.says(side);
            REQUIRE(h.levers.side[side].latched);
            REQUIRE(std::abs(axis.x)<1e-3f && std::abs(axis.y)<1e-3f && !says.x && !says.y);
        }
        // And it leans from there as from anywhere.
        const auto axis=h.lean(0,Handle::aheadFull/degree+1);
        REQUIRE(axis.y>.99f && std::abs(axis.x)<.02f);
    }
    return true;
}
// Each way has its own end, the way itself is kept, and more is never less.
bool ends(){
    const float ahead=Handle::aheadFull/degree,back=Handle::backFull/degree,to=Handle::sideFull/degree;
    for(int side=0;side<2;++side){
        const auto at=[&](float right,float forward){Hand h(side);return h.lean(right,forward);};
        REQUIRE(at(0,ahead+.1f).y>.999f && at(0,-back-.1f).y<-.999f && at(to+.1f,0).x>.999f && at(-to-.1f,0).x<-.999f);
        REQUIRE(at(0,ahead*.9f).y<.95f && at(0,-back*.9f).y>-.95f && at(to*.9f,0).x<.95f);
        REQUIRE(at(0,-back*.5f).y<-.4f && at(0,ahead*.5f).y>.4f);
        for(int k=0;k<16;++k){
            const float a=k*.3926991f;
            float was=0;
            for(float deg=.25f;deg<32;deg+=.25f){
                const auto v=at(deg*std::cos(a),deg*std::sin(a));
                const float n=std::hypot(v.x,v.y);
                REQUIRE(n>=was-1e-4f && n<=1.0001f && n-was<.12f);
                REQUIRE(std::isfinite(n) && (deg>.9f || n==0));
                if(n>.05f){
                    const float full=a>3.1415f && a<6.2831f?back:ahead;
                    const auto due=Handle::straight({std::cos(a)/to,std::sin(a)/full});
                    REQUIRE(std::abs(v.x*due.y-v.y*due.x)<2e-3f*n*std::hypot(due.x,due.y));
                }
                was=n;
            }
            REQUIRE(was>.999f);
        }
    }
    return true;
}
// A lean to one side that strays a little ahead or back is one to that side; one between two sides is between them.
bool strays(){
    for(int side=0;side<2;++side) for(float part:{.5f,1.f}) for(float way:{-1.f,1.f}) for(float off:{-.2f,-.1f,.1f,.2f}){
        const auto at=[&](XrVector2f to){Hand h(side);const auto v=h.lean(to.x*Handle::sideFull/degree,to.y*(to.y<0?Handle::backFull:Handle::aheadFull)/degree);return v;};
        const auto a=at({way*part,way*part*off}),b=at({way*part*off,way*part});
        REQUIRE(!a.y && !b.x && std::abs(a.x)>part*.85f && std::abs(b.y)>part*.85f);
        const auto c=at({way*part*.7f,-way*part*.7f});
        REQUIRE(std::abs(c.x+c.y)<1e-3f && std::abs(c.x)>.3f*part);
    }
    return true;
}
// A made-up hand gets out of a stick what it asks for.
bool made(){
    for(bool twist:{false,true}) for(int x=-10;x<=10;++x) for(int y=-10;y<=10;++y){
        XrVector2f to{x*.1f,y*.1f};
        if(!twist && std::hypot(to.x,to.y)>1) continue;
        Hand h(1,twist,about({0,1,0},20));
        h.turn=Handle::turnFor(to,twist);
        const auto got=h.step();
        if(std::abs(got.x-to.x)>.012f || std::abs(got.y-to.y)>.012f){std::printf("asked %.2f %.2f, got %.3f %.3f, twisted %d\n",to.x,to.y,got.x,got.y,twist);return false;}
    }
    return true;
}
// An angle that is kept is kept for good; a hand that has come back almost to the middle is there soon.
bool keeps(){
    for(int side=0;side<2;++side) for(bool twist:{false,true}) for(auto [right,ahead]:{XrVector2f{0,9},{0,-8},{10,0},{-9,7},{0,20},{0,-7.5f}}){
        if(twist && (!side || right)) continue;
        Hand h(side,twist);
        for(int k=0;k<40;++k) h.step();
        for(int k=1;k<=20;++k) h.lean(right*k/20,ahead*k/20);
        const auto first=h.levers.says(side);
        const float size=std::hypot(first.x,first.y);
        if(!(size>.02f)){std::printf("side %d %.0f %.0f says %.3f\n",side,right,ahead,size);return false;}
        for(int k=0;k<30*90;++k){
            // The body slides about meanwhile.
            h.by={.05f*std::sin(k*.01f),.02f*std::sin(k*.013f),.05f*std::sin(k*.007f)};
            h.step();
        }
        const auto then=h.levers.says(side);
        if(std::hypot(then.x-first.x,then.y-first.y)>.02f){std::printf("side %d %.0f %.0f: %.3f %.3f became %.3f %.3f\n",side,right,ahead,first.x,first.y,then.x,then.y);return false;}
    }
    return true;
}
// The twisted stick: its turn and its lean do not get into each other, and neither jumps.
bool turns(){
    for(int way:{-1,1}){
        Hand h(1,true);
        XrVector2f was{};
        for(int k=0;k<=250;++k){            // to the end of the turn, with the little nod that comes with it
            const auto v=h.lean(0,-way*k*.02f,way*k*.1f);
            REQUIRE(!v.y && std::abs(v.x-was.x)<.03f);
            was=v;
        }
        REQUIRE(was.x*way>.99f);
        for(int k=0;k<=400;++k){            // then leant ahead and back
            const auto v=h.lean(0,-way*5.f+22*std::sin(k*.0157f),way*25.f);
            REQUIRE(std::abs(v.x-was.x)<.06f && std::abs(v.y-was.y)<.06f && v.x*way>.98f);
            was=v;
        }
        Hand only(1,true);
        float most=0;
        for(int k=0;k<=205;++k){const auto v=only.lean(way*3.f,k*.1f);REQUIRE(!v.x);most=v.y;}
        REQUIRE(most>.99f);
    }
    return true;
}
}
int main(){
    bool ok=true;
    const auto run=[&](const char* name,bool (*test)()){const bool good=test();std::printf("%-8s %s\n",name,good?"ok":"FAILED");ok=ok && good;};
    run("slides",slides);run("ends",ends);run("strays",strays);run("made",made);run("keeps",keeps);run("turns",turns);
    std::printf(ok?"lever angle OK\n":"lever angle FAILED\n");
    return ok?0:1;
}
