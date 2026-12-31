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
// The stages of the left stick (BACKLOG 246), and the angle at which the AC starts, and inside which it stops.
struct At {int stage;float hz;XrVector2f way;float edge;Hand hand() const {Hand h(hz);h.levers.side[0].stage=h.levers.side[0].acts=leverfeel::stage(0,stage);return h;}};
float edgeOf(int stage,XrVector2f way){return 1+leverfeel::stage(0,stage).edge*(1/std::hypot(way.x/Handle::sideFull,way.y/Handle::end(way.y))/degree-1);}
template<class What> bool each(What&& what){
    for(int stage=0;stage<4;++stage) for(float hz:rates) for(auto way:ways) if(!what(At{stage,hz,way,edgeOf(stage,way)})) return false;
    return true;
}
// Inside its edge nothing, just past it the AC goes, whatever the way; and what goes to the game is one or the other, never what it takes for nothing.
bool starts(){
    return each([](const At& a){
        for(float d:{.5f,1.f,a.edge-.3f}){auto h=a.hand();h.go(by(a.way,d),.1f);REQUIRE(h.says()==0);}
        for(float d:{a.edge+.3f,a.edge+2,a.edge+5,50.f}){auto h=a.hand();h.go(by(a.way,d),.1f);REQUIRE(h.says()>goesAt);}
        auto h=a.hand();float was=0;
        for(int k=0;k<450;++k){h.tilt=by(a.way,k*.1f);const float s=h.step();REQUIRE((s==0 || s>goesAt) && s<=1.0001f && s>=was-1e-4f);was=s;}
        REQUIRE(was>.999f);
        const auto s=h.levers.says(0),due=Handle::straight({a.way.x/Handle::sideFull,a.way.y/Handle::end(a.way.y)});       // the way of the stick itself (lever_angle)
        REQUIRE(std::abs(s.x*due.y-s.y*due.x)<2e-3f*std::hypot(due.x,due.y) && s.x*due.x+s.y*due.y>0);
        return true;
    });
}
// Once it goes it goes on, with any lean outside its edge and however long that is held: the middle does not creep up to it.
bool goes(){
    return each([](const At& a){
        for(float d:{a.edge+.2f,a.edge+2,a.edge+5,25.f}){
            auto h=a.hand();
            h.go(by(a.way,22),.15f);REQUIRE(h.go(by(a.way,d),.15f)>goesAt);
            const float first=h.says();
            REQUIRE(h.rest(20)>goesAt && std::abs(h.says()-first)<1e-3f);
        }
        return true;
    });
}
// From one way to another right through the middle, as a pilot dodges: no picture in between says nothing, as long as the hand is not in there for .3 s.
bool turns(){
    return each([](const At& a){
        for(auto b:ways) for(float seconds:{.08f,.15f,.3f}){
            auto h=a.hand();h.go(by(a.way,15),.1f);
            const float least=h.go(by(b,15),seconds);
            REQUIRE(least>goesAt);
            const auto s=h.levers.says(0);REQUIRE(s.x*b.x+s.y*b.y>goesAt);
        }
        return true;
    });
}
// It stops when the hand has been inside the edge for .3 s, wherever in there and whatever it does there; till then it goes on. Once outside, that time begins anew.
bool stops(){
    float latest=0,soonest=1;
    const bool ok=each([&](const At& a){
        for(auto off:ways) for(float part:{0.f,.3f,.6f,.85f}){
            const float there=part*edgeOf(a.stage,off);
            auto h=a.hand();h.go(by(a.way,20),.15f);h.rest(.5f);h.tilt=by(off,there);
            int n=0;while(h.step()>0 && n<int(a.hz)) ++n;
            latest=std::max(latest,(n+1)/a.hz);soonest=std::min(soonest,(n+1)/a.hz);
            REQUIRE(h.rest(3)==0 && h.says()==0);
            h.go(by(a.way,a.edge+.3f),.02f);REQUIRE(h.says()>goesAt);
        }
        // It moves about in there all the time.
        auto h=a.hand();h.go(by(a.way,15),.1f);
        float inside=0;
        for(int k=0;k<int(a.hz) && (k==0 || h.says()>0);++k){const float t=k/a.hz;h.tilt=by(a.way,a.edge*.8f*std::sin(25*t));h.step();inside=(k+1)/a.hz;}
        REQUIRE(h.says()==0 && inside<.34f);
        // Never there for so long at a time: it never stops. In and out for 10 s.
        auto k=a.hand();k.go(by(a.way,15),.1f);
        for(int j=0;j<20;++j){REQUIRE(k.go({},.02f)>goesAt && k.rest(.22f)>goesAt && k.go(by(a.way,a.edge+1),.02f)>goesAt && k.rest(.03f)>goesAt);}
        return true;
    });
    if(!ok) return false;
    REQUIRE(soonest>.29f && latest<.33f);
    Hand h;h.go({0,15},.1f);h.raw[0].pressure=0;h.step();
    const auto pad=typeA(h.levers,{});REQUIRE(!h.levers.side[0].latched && !pad.sThumbLX && !pad.sThumbLY);                 // an open hand stops at once
    h.raw[0].pressure=1;h.step();REQUIRE(h.levers.side[0].latched && h.says()==0);            // the next grip begins anew
    std::printf("  it stops %.2f to %.2f s after the hand has come back in\n",double(soonest),double(latest));
    return true;
}
// A hand that rests on the stick trembles, slides and presses buttons: the AC stands. In 624 s of a session a finger that pulled the trigger had turned
// it by 2 to 3 degrees.
bool stands(){
    for(float hz:rates) for(auto way:ways) for(float turned:{2.f,2.8f}){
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
bool counts(){
    using leverfeel::stage;
    for(int s=0;s<4;++s) for(float hz:rates){
        const auto& at=stage(0,s);
        for(float nearer:{1.f,.6f}){
            Walk w{};
            const float in=at.edge*nearer*.6f,out=at.edge*nearer*1.01f;
            const auto test=[&](float way,bool seen,float dt){w.step({0,way},seen,dt,at,nearer);return w.says({0,way},at,nearer).y;};
            REQUIRE(test(in,true,1/hz)==0 && test(std::nextafter(at.edge*nearer,1.f),true,1/hz)>goesAt);
            for(int k=0;k<int(.25f*hz);++k) REQUIRE(test(in,true,1/hz)>goesAt);
            // Nobody sees the hand, or a picture took long: that is no time in there. It does not begin anew either.
            for(int k=0;k<int(hz);++k) REQUIRE(test(in,false,1/hz)>goesAt);
            for(int k=0;k<9;++k) REQUIRE(test(in,true,.12f)>goesAt);
            int n=0;while(test(in,true,1/hz)>0 && n<200) ++n;
            REQUIRE((n+1)/hz<.09f);
            // Out for one picture: from the beginning.
            REQUIRE(test(out,true,1/hz)>goesAt);
            for(int k=0;k<int(.27f*hz);++k) REQUIRE(test(in,true,1/hz)>goesAt);
            REQUIRE(test(out,true,1/hz)>goesAt);
            for(int k=0;k<int(.27f*hz);++k) REQUIRE(test(in,true,1/hz)>goesAt);
            // Right through the middle: it has the way that it had.
            Walk m{};
            m.step({0,.5f},true,1/hz,at,nearer);m.step({0,.004f*nearer},true,1/hz,at,nearer);
            REQUIRE(m.says({0,.004f*nearer},at,nearer).y>goesAt);
            m.step({0,-.05f*nearer},true,1/hz,at,nearer);REQUIRE(m.says({0,-.05f*nearer},at,nearer).y<-goesAt);
            // Back there by itself, for nobody sees the hand any more.
            for(int k=0;k<int(.13f*hz)+1;++k) m.step({},false,1/hz,at,nearer);
            REQUIRE(m.says({},at,nearer).y==0);
        }
    }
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
    run("starts",starts);run("goes",goes);run("turns",turns);run("stops",stops);run("stands",stands);run("wakes",wakes);run("others",others);run("right",right);run("counts",counts);
    std::printf(ok?"lever walk OK\n":"lever walk FAILED\n");
    return ok?0:1;
}
