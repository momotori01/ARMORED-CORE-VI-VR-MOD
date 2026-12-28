// The left stick walks the AC (leverfeel::Walk, BACKLOG 221): it starts early and stops late, the game never gets a value that it takes for nothing,
// and the right stick knows nothing of it. CPU only.
#include "pad.hpp"
#include "lean_hand.hpp"
#include <cstdio>
#include <cstring>

namespace {
using namespace ac6;
using leverfeel::Walk;
#define REQUIRE(x) do { if(!(x)){std::fprintf(stderr,"lever_walk:%d %s\n",__LINE__,#x);return false;} }while(0)
constexpr float degree=.0174532925f,standsAt=.29f,goesAt=.52f;     // what the game was seen to do with its own left stick, 2026-12-26 and 27
constexpr float rates[]={45,72,90,120,144};
constexpr XrVector2f ways[]={{0,1},{1,0},{0,-1},{-1,0},{.7071f,.7071f},{.7071f,-.7071f},{-.7071f,-.7071f},{-.7071f,.7071f}};
struct Hand {
    Pair pair{};
    Levers levers{};
    HandInput raw[2]{};
    float hz;
    int i;
    XrVector2f tilt{};      // degrees to the right and ahead
    bool dark{},rests{};
    Hand(float rate=90,int side=0):hz(rate),i(side){
        pair.panel.orientation.w=1;
        for(auto& h:raw){h.tracked=h.oriented=h.force=true;}
        step();
        for(auto& h:raw) h.pressure=1;
        step();
    }
    float step(){
        for(int k=0;k<2;++k){
            const Vec seen=minus(grips[k],eyePoint);
            raw[k].position={seen.x,seen.y,2-seen.z};
            const float angle=k==i?std::hypot(tilt.x,tilt.y)*degree:0.f,part=angle>0?std::sin(angle/2)*degree/angle:0.f;
            raw[k].rotation={-tilt.y*part,0,-tilt.x*part,std::cos(angle/2)};
        }
        levers.update(raw,pair);levers.early(dark,rests,1/hz);levers.ease(1/hz);
        return says();
    }
    float says() const {const auto s=levers.says(i);return std::hypot(s.x,s.y);}
    // There in so many seconds. The least that it says on the way.
    float go(XrVector2f to,float seconds){
        const auto from=tilt;const int n=std::max(1,int(std::lround(seconds*hz)));float least=1;
        for(int k=1;k<=n;++k){const float u=float(k)/n;tilt={from.x+(to.x-from.x)*u,from.y+(to.y-from.y)*u};least=std::min(least,step());}
        return least;
    }
    float rest(float seconds){return go(tilt,seconds);}
};
XrVector2f by(XrVector2f way,float degrees){return {way.x*degrees,way.y*degrees};}
// Up to 3 degrees nothing, from 4.2 on it goes, whatever the way; and what goes to the game is one or the other, never what it takes for nothing.
bool starts(){
    for(float hz:rates) for(auto way:ways){
        for(float d:{.5f,1.f,2.f,3.f}){Hand h(hz);h.go(by(way,d),.1f);REQUIRE(h.says()==0);}
        for(float d:{4.2f,6.f,9.f,30.f}){Hand h(hz);h.go(by(way,d),.1f);REQUIRE(h.says()>goesAt);}
        Hand h(hz);float was=0;
        for(int k=0;k<300;++k){h.tilt=by(way,k*.1f);const float s=h.step();REQUIRE((s==0 || s>goesAt) && s<=1.0001f && s>=was-1e-4f);was=s;}
        REQUIRE(was>.999f);
        const auto s=h.levers.says(0),due=Handle::straight({way.x/Handle::sideFull,way.y/Handle::end(way.y)});        // the way of the stick itself (lever_angle)
        REQUIRE(std::abs(s.x*due.y-s.y*due.x)<2e-3f*std::hypot(due.x,due.y) && s.x*due.x+s.y*due.y>0);
    }
    return true;
}
// Once it goes it goes on, with any lean over the last degree or so and however long that is held: the middle does not creep up to it.
bool goes(){
    for(float hz:rates) for(auto way:ways) for(float d:{4.f,6.f,9.f,13.f,25.f}){
        Hand h(hz);
        h.go(by(way,22),.15f);REQUIRE(h.go(by(way,d),.15f)>goesAt);
        const float first=h.says();
        REQUIRE(h.rest(60)>goesAt && std::abs(h.says()-first)<1e-3f);
        for(float less:{3.f,1.7f}){Hand k(hz);k.go(by(way,22),.15f);REQUIRE(k.go(by(way,less),.1f)>goesAt && k.rest(.08f)>goesAt);}
    }
    return true;
}
// From one way to another right through the middle, as a pilot dodges: no picture in between says nothing.
bool turns(){
    for(float hz:rates) for(auto a:ways) for(auto b:ways) for(float seconds:{.08f,.15f,.3f,.45f}){
        Hand h(hz);h.go(by(a,15),.1f);
        const float least=h.go(by(b,15),seconds);
        REQUIRE(least>goesAt);
        const auto s=h.levers.says(0);REQUIRE(s.x*b.x+s.y*b.y>goesAt);
    }
    return true;
}
// The original centre crossing and open hand still stop as before.
// Inside the start threshold a stationary residual lean now stops too.
bool stops(){
    float latest=0;
    for(float hz:rates) for(auto way:ways) for(auto off:ways) for(float left:{0.f,1.f,1.5f,2.f,3.f}){
        Hand h(hz);h.go(by(way,20),.15f);h.rest(.5f);h.go(by(off,left),.15f);
        if(left>1){
            REQUIRE(h.rest(.24f)>goesAt);
            int frames=0;
            while(h.step()>0 && frames<int(hz)) ++frames;
            REQUIRE(frames/hz<.12f && h.says()==0 && h.rest(.35f)==0);
            h.go(by(off,4.3f),.08f);REQUIRE(h.says()>goesAt);
            h.raw[0].pressure=0;REQUIRE(h.step()==0);
            continue;
        }
        int n=0;while(h.step()>0 && n<int(hz)) ++n;
        latest=std::max(latest,n/hz);
        REQUIRE(n/hz<.15f && h.rest(5)==0 && h.says()==0);
        h.go(by(way,4.3f),.08f);REQUIRE(h.says()>goesAt);
    }
    Hand h;h.go({0,15},.1f);h.raw[0].pressure=0;h.step();
    const auto pad=typeA(h.levers,{});REQUIRE(!h.levers.side[0].latched && !pad.sThumbLX && !pad.sThumbLY);
    h.raw[0].pressure=1;h.step();REQUIRE(h.levers.side[0].latched && h.says()==0);            // the next grip begins anew
    std::printf("  it stops %.2f s after the hand is back at the latest\n",double(latest));
    return true;
}
// A hand that rests on the stick trembles, slides and presses buttons: the AC stands. In 624 s of a session a finger that pulled the trigger had turned
// it by 2 to 3 degrees.
bool stands(){
    for(float hz:rates) for(auto way:ways) for(float turned:{2.f,3.f}){
        Hand h(hz);float most=0;
        const auto step=[&](XrVector2f to,float seconds){h.go(to,seconds);most=std::max(most,h.says());};
        h.rest(.5f);
        for(int k=0;k<12;++k){step(by(way,turned),.06f);step(by(way,turned),.1f);step({},.08f);step({},.3f);}
        REQUIRE(most==0);
    }
    for(float hz:rates) for(auto way:ways){
        Hand h(hz);
        for(int k=0;k<int(40*hz);++k){          // 2.8 degrees in 40 s, and a tremor
            const float t=k/hz;
            h.tilt={way.x*t*.07f+.15f*std::sin(60*t),way.y*t*.07f+.15f*std::cos(50*t)};
            REQUIRE(h.step()==0);
        }
    }
    return true;
}
// The power comes, with a hand that has slid on the dead stick: nobody walks off. It speaks once it is back in the middle, or pushed on.
bool wakes(){
    for(float hz:rates) for(auto way:ways) for(bool rests:{false,true}) for(float slid:{2.f,4.5f,5.5f,9.f,16.f}){
        Hand h(hz);
        h.dark=true;h.rests=rests;h.go(by(way,slid),.5f);
        // While it is dark for a moment only: the longer it is, the nearer comes the middle.
        h.dark=h.rests=false;
        for(int k=0;k<int(3*hz);++k) REQUIRE(h.step()==0);
        Hand back=h;back.go({},.2f);REQUIRE(back.rest(.5f)==0);back.go(by(way,-9),.1f);REQUIRE(back.says()>goesAt);
        if(slid<(rests?5:10)){h.go(by(way,slid+9),.15f);REQUIRE(h.says()>goesAt);}
    }
    return true;
}
// Dark, unseen, thumbs, and the pad: what says nothing says nothing, and a full lean is a full stick.
bool stillStop(){
    int trials=0;
    for(float hz:rates)for(auto dir:ways){
        Hand h(hz);
        h.go(by(dir,12),.12f);
        REQUIRE(h.go(by(dir,1.6f),.15f)>goesAt);
        // 0.2 degrees/s. No picture of a slow drift or a circular strafe may go idle.
        REQUIRE(h.go(by(dir,2.8f),6.f)>goesAt);
        for(int j=0;j<int(3*hz);++j){
            float a=j*.32f/hz;
            h.tilt={2.4f*std::cos(a),2.4f*std::sin(a)};
            REQUIRE(h.step()>goesAt);
        }
        for(int j=0;j<4;++j){
            h.go(by(dir,2.2f),.06f);REQUIRE(h.rest(.20f)>goesAt);
            REQUIRE(h.go(by(dir,2.65f),.03f)>goesAt);
            REQUIRE(h.rest(.20f)>goesAt);
        }
        // Measured and contiguous, strictly inside. The exact threshold
        // and the smallest representable step above it both keep walking.
        Walk w{};
        const XrVector2f inner{0,Walk::start-.0001f},lean{0,.041f};
        auto test=[&](float way,bool seen,float dt){w.step({0,way},lean,seen,dt);return w.says({0,way}).y;};
        for(float way:{Walk::start,std::nextafter(Walk::start,1.f),.5f}){
            for(int j=0;j<int(hz*3);++j)REQUIRE(test(way,true,1/hz)>goesAt);
            for(int j=0;j<int(.23f*hz);++j)REQUIRE(test(inner.y,true,1/hz)>goesAt);
        }
        for(int j=0;j<int(hz);++j) REQUIRE(test(inner.y,false,1/hz)>goesAt);
        for(int j=0;j<int(.24f*hz);++j)REQUIRE(test(inner.y,true,1/hz)>goesAt);
        REQUIRE(test(inner.y,true,.12f)>goesAt);
        const int n=int(std::ceil(hz*.30f-1.e-5f));
        for(int j=0;j<n;++j)REQUIRE(test(inner.y,true,1/hz)>goesAt);
        REQUIRE(test(inner.y,true,1/hz)==0);
        REQUIRE(test(inner.y,true,1/hz)==0 && test(Walk::start,true,1/hz)>goesAt);
        Hand noise(hz);
        noise.go(by(dir,15),.1f);noise.go(by(dir,2.4f),.1f);
        for(int j=0;j<int(.75f*hz);++j){
            const float t=j/hz;
            noise.tilt=by(dir,2.4f+.036f*std::sin(62.83f*t));
            if(j<.25f*hz) REQUIRE(noise.step()>goesAt);
            else noise.step();
        }
        REQUIRE(noise.says()==0);
        ++trials;
    }
    std::printf("  %d direction/rate cases, motion, threshold, tracking loss, 300 ms and restart OK\n",trials);
    return true;
}
bool others(){
    Hand h;h.go({0,15},.1f);h.levers.early(true);REQUIRE(h.says()==0);h.levers.ease(.01f);REQUIRE(h.says()==0);
    Hand u;u.go({0,15},.1f);const float stood=u.says();
    for(int k=1;k<=int(90*(Handle::walkOn+Handle::back+.3f));++k){
        for(auto& r:u.raw){r.tracked=false;r.unseen=k/90.f;}
        u.levers.update(u.raw,u.pair);u.levers.ease(1/90.f);
        if(k<int(90*Handle::walkOn)) REQUIRE(std::abs(u.says()-stood)<1e-4f);
    }
    REQUIRE(u.levers.side[0].latched && u.says()==0);
    Hand p;p.go({0,40},.1f);
    auto out=typeA(p.levers,{});REQUIRE(out.sThumbLY==32767 && !out.sThumbLX);
    out=pastRest(out,gameRest);REQUIRE(out.sThumbLY==32767);
    Hand s;s.go({0,4},.1f);out=pastRest(typeA(s.levers,{}),gameRest);REQUIRE(out.sThumbLY>goesAt*32767 && out.sThumbLY<.65f*32767);
    Levers thumb{};thumb.side[0].thumb=true;thumb.side[0].axis={.02f,.1f};REQUIRE(thumb.says(0).x==.02f && thumb.says(0).y==.1f);
    Hand slow;slow.go({0,15},.1f);for(int k=0;k<5;++k){slow.levers.ease(.5f);slow.levers.ease(0);slow.levers.ease(-1);}REQUIRE(slow.step()>goesAt);
    return true;
}
// The right one: its rest, and what it says to the same hand, as before.
bool right(){
    for(auto way:ways){
        Hand h(90,1);h.go(by(way,3.5f),.1f);REQUIRE(h.says()==0);
        h.go(by(way,12),.1f);const auto& a=h.levers.side[1].axis;const auto due=leverfeel::says(a,false),got=h.levers.says(1);
        REQUIRE(!std::memcmp(&due,&got,sizeof(due)) && h.says()>.1f && h.says()<.8f);
        h.go({},.1f);REQUIRE(h.says()==0);
    }
    return true;
}
}
int main(){
    bool ok=true;
    const auto run=[&](const char* name,bool (*test)()){const bool good=test();std::printf("%-8s %s\n",name,good?"ok":"FAILED");ok=ok && good;};
    run("starts",starts);run("goes",goes);run("turns",turns);run("stops",stops);run("stands",stands);run("wakes",wakes);run("others",others);run("right",right);run("still",stillStop);
    std::printf(ok?"lever walk OK\n":"lever walk FAILED\n");
    return ok?0:1;
}
