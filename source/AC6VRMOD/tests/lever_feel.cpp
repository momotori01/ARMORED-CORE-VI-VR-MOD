// The middle of a stick is where the hand took hold, for as long as it holds (BACKLOG 221): nothing moves it. A hand that comes back a little beside
// it says nothing (150, lever_feel.hpp).
// The left one walks and has a rest of its own (lever_walk.cpp): what is told here of rest and middle is the right one's.
// And what is meant comes through: a stroke as soon as before, a small lean that stays, all the way over. CPU only.
// With a path: a real hands.tsv, and how long its sticks would creep today.
#include "hand_replay.hpp"
#include "pad.hpp"
#include "arm_trace_controls.hpp"
#include "lever_detach.hpp"
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

namespace {
using namespace ac6;
#define REQUIRE(x) do { if(!(x)){std::fprintf(stderr,"lever_feel:%d %s\n",__LINE__,#x);return false;} }while(0)
constexpr float degree=.0174532925f;
constexpr float rates[]={45,72,90,120,144};
Rot spin(Vec axis,float angle){
    const float s=-std::sin(angle/2);
    return {axis.x*s,axis.y*s,-axis.z*s,std::cos(angle/2)};
}
Rot times(Rot a,Rot b){
    const Vec u{a.x,a.y,a.z},v{b.x,b.y,b.z},w=plus(cross(u,v),plus(scale(v,a.w),scale(u,b.w)));
    return {w.x,w.y,w.z,a.w*b.w-dot(u,v)};
}
float bend(float u){u=std::clamp(u,0.f,1.f);return u*u*u*(10-15*u+6*u*u);}

// A hand on a stick. Where it is: metres to the right and ahead, and how far it is turned over, degrees the same ways (twist: about the upright).
struct Hand {
    Pair pair{};
    Levers levers{};
    HandInput raw[2]{};
    int i;
    float hz;
    XrVector2f way{},tilt{};
    float time{},tremble{};        // metres
    Hand(int side,float rate,bool twist=false):i(side),hz(rate){
        pair.panel.orientation.w=1;
        if(twist) levers.select(false,true);
        for(auto& h:raw){h.tracked=h.oriented=h.force=true;}
        step();step();
        for(auto& h:raw) h.pressure=1;
        step();
    }
    XrVector2f step(){
        const float dt=1/hz;
        time+=dt;
        const auto anchor=pair.anchor();
        const float t=time*60;
        const Vec shake{tremble*std::sin(t),tremble*std::sin(.83f*t),tremble*std::sin(1.13f*t)};
        for(int k=0;k<2;++k){
            const Vec at=plus(grips[k],k==i?plus(shake,Vec{way.x,0,way.y}):Vec{}),seen=minus(at,eyePoint);
            raw[k].position=plus(anchor.position,rotate(anchor.orientation,{seen.x,seen.y,2-seen.z}));
            const XrVector2f over{tilt.x+tremble*250*std::sin(t),tilt.y+tremble*250*std::sin(1.13f*t)};     // a hand that trembles turns, too
            const float angle=std::hypot(over.x,over.y)*degree;
            const Vec axis=levers.side[k].twist?Vec{0,1,0}:angle>0?scale({over.y,0,-over.x},degree/angle):Vec{1,0,0};
            raw[k].rotation=times(anchor.orientation,k==i?spin(axis,levers.side[k].twist?over.x*degree:angle):Rot{0,0,0,1});
        }
        levers.update(raw,pair);
        levers.early(false);
        levers.ease(dt);
        return levers.says(i);
    }
    // There in so many seconds, as an arm goes. Tells how large it gets.
    float go(XrVector2f to,XrVector2f turned,float seconds){
        const XrVector2f a=way,b=tilt;
        const int n=std::max(1,int(std::lround(seconds*hz)));
        float most=0;
        for(int k=1;k<=n;++k){
            const float u=bend(float(k)/n);
            way={a.x+(to.x-a.x)*u,a.y+(to.y-a.y)*u};tilt={b.x+(turned.x-b.x)*u,b.y+(turned.y-b.y)*u};
            const auto s=step();
            most=std::max(most,std::hypot(s.x,s.y));
        }
        return most;
    }
    float rest(float seconds){return go(way,tilt,seconds);}
    float says() const {const auto s=levers.says(i);return std::hypot(s.x,s.y);}
};

// So far over, degrees, that the stick leans by that part of its way.
XrVector2f lean(float part,float a){const auto by=Handle::leanBy({part*std::sin(a),part*std::cos(a)});const float more=std::max(1.f,part)/degree;return {by.x*more,by.y*more};}
// The curve: nothing in the rest, no edge anywhere, never less for more, the way kept, all of it at the end.
bool curve(){
    for(const auto& s:leverfeel::steps) for(bool twist:{false,true}) for(int to=0;to<16;++to){
        const float x=std::sin(to*.3926991f),y=std::cos(to*.3926991f);
        float was=0;
        for(int k=0;k<=1000;++k){
            const float n=k*.001f;
            const auto v=leverfeel::says({x*n,y*n},twist,s);
            const float got=v.x*x+v.y*y;
            REQUIRE(std::abs(v.x*y-v.y*x)<1e-5f && got>=was-1e-6f && got-was<.0016f && got<=n+1e-6f);
            REQUIRE(twist || n>s.rest-1e-4f || got==0);
            was=got;
        }
        REQUIRE(std::abs(was-1)<1e-5f);
        const auto over=leverfeel::says({x*1.3f,y*1.3f},twist,s);
        REQUIRE(over.x==x*1.3f && over.y==y*1.3f);
    }
    for(int k=0;k<=100;++k) REQUIRE(std::abs(leverfeel::says({0,k*.01f},false,leverfeel::steps[0]).y-k*.01f)<1e-6f);        // as before
    return true;
}
// Out and back again, but not quite: some millimetres and degrees are left. A second later the right stick says nothing, and stays so.
bool back(){
    std::mt19937 dice{3};
    std::uniform_real_distribution<float> some(-1,1);
    int all=0;
    float longest=0;
    for(float hz:rates) for(bool twist:{false,true}) for(int k=0;k<48;++k){
        Hand h(1,hz,twist);
        h.tremble=.0006f;
        h.rest(.4f);
        const float a=3.1416f*some(dice);
        h.go({.065f*std::sin(a),.065f*std::cos(a)},{24*std::sin(a),(twist?0:20)*std::cos(a)},.18f+.1f*std::abs(some(dice)));
        const float out=h.says();
        h.rest(.3f);
        REQUIRE(out>.6f || twist);
        // Up to 18 mm and 4.5 degrees are left, back 3.4, each its own way. Who stops further out than that means it (meant).
        const float b=3.1416f*some(dice),c=3.1416f*some(dice),far_=.018f*std::abs(some(dice)),over=4.5f*std::abs(some(dice));
        h.go({far_*std::sin(b),far_*std::cos(b)},{over*std::sin(c),twist?0:over*std::cos(c)*(std::cos(c)<0?.75f:1)},.25f);
        float gone=0;
        for(int n=0;n<int(3*hz);++n){h.step();if(h.says()>.02f) gone=float(n+1)/hz;}
        longest=std::max(longest,gone);++all;
        REQUIRE(h.says()<.005f && gone<1.2f);
        REQUIRE(h.rest(20)<.02f);
    }
    std::printf("  %d strokes and back, not quite: nothing any more after %.2f s at the latest\n",all,double(longest));
    return true;
}
// Two minutes of strokes that end a little short of the middle, always on the same side, and a hand that sinks: the middle is where it was, on both
// sticks. Back at the angle of the grip neither says anything, not of that way nor of the other.
bool slides(){
    for(float hz:rates) for(int side:{0,1}) for(int k=0;k<8;++k){
        const float a=k*.7853982f,x=std::sin(a),y=std::cos(a);
        Hand h(side,hz);
        h.tremble=.0006f;
        h.rest(.5f);
        h.go({},{14*x,12*y},45);
        REQUIRE(h.says()>.2f);
        for(int n=0;n<24;++n){
            h.go({},{16*x,14*y},.2f);h.rest(.6f);
            h.go({},{(1+n%4)*x,(1+n%4)*y},.2f);h.rest(4);
            if(n%6!=5) continue;
            h.go({},{},.2f);h.rest(.3f);
            REQUIRE(h.rest(1)<.005f);
            h.tremble=0;h.step();                       // the hand itself trembles by .2 degrees
            const auto& s=h.levers.side[side];
            REQUIRE(std::hypot(s.leans.x,s.leans.y)<.05f*degree);
            h.tremble=.0006f;
        }
    }
    return true;
}
// Who leans a third of the way or more on purpose, and holds it, goes on for good.
bool meant(){
    float two=1,five=1;
    for(float hz:rates) for(int k=0;k<8;++k) for(float n:{.36f,.45f,.52f,.58f}){
        const float a=k*.7853982f;
        Hand h(1,hz);
        h.tremble=.0006f;
        h.rest(1);
        h.go({},lean(n,a),.2f);
        h.rest(.1f);
        const float first=h.says();
        REQUIRE(first>(n>.5f?.2f:.05f));
        h.rest(2);two=std::min(two,h.says()/first);
        h.rest(3);five=std::min(five,h.says()/first);
    }
    std::printf("  a third of the way and more, held: %.0f %% of it after 2 s, %.0f %% after 5 s\n",double(100*two),double(100*five));
    REQUIRE(two>.8f && five>.8f);        // the rest is the trembling
    // All the way over, and then let back to a small lean that is held: it stays as well, and there is no moment at which it drops.
    two=five=1;
    float drop=0;
    for(float hz:rates) for(int k=0;k<8;++k) for(float n:{.46f,.48f}){
        const float a=k*.7853982f;
        Hand h(1,hz);
        h.tremble=.0006f;
        h.rest(1);
        h.go({},lean(1.08f,a),.2f);
        h.rest(.4f);
        h.go({},lean(n,a),.25f);
        h.rest(.1f);
        const float first=h.says();
        float was=first;
        REQUIRE(first>.17f);
        for(int m=0;m<int(5*hz);++m){
            h.step();
            drop=std::max(drop,(was-h.says())*hz);was=h.says();
            if(m==int(2*hz)) two=std::min(two,h.says()/first);
        }
        five=std::min(five,h.says()/first);
        // And from there to the middle, but not quite: over in a moment, as after any stroke.
        h.go({},lean(.15f,a),.2f);
        h.rest(1.2f);
        REQUIRE(h.says()<.02f);
    }
    std::printf("  let back to a small lean: %.0f %% of it after 2 s, %.0f %% after 5 s, at most %.2f a second less\n",double(100*two),double(100*five),double(drop));
    REQUIRE(two>.8f && five>.8f);
    return true;
}
// All the way over stays all the way over, for a minute, and comes back to nothing where the hand began.
bool full(){
    for(float hz:rates) for(int side:{0,1}) for(int k=0;k<8;++k){
        const float a=k*.7853982f;
        Hand h(side,hz);
        h.tremble=.0006f;
        h.rest(.5f);
        h.go({},lean(1.05f,a),.2f);
        for(int n=0;n<int(60*hz);++n){h.step();REQUIRE(h.says()>.999f);}
        h.go({},{},.2f);h.rest(side?.2f:.35f);        // the left one goes on for .3 s (leverfeel::Walk::hold)
        REQUIRE(h.says()==0);
    }
    return true;
}
// A stroke, from rest to all the way over: when it has got to a tenth, and to four tenths, against how it was.
bool stroke(){
    float worst=0,first=0;
    for(float hz:{90.f,144.f}) for(int side:{0,1}) for(float seconds:{.10f,.15f,.20f,.30f,.40f}) for(float all:{26.f,-22.f}){
        float at[2][2]{};
        for(int feel:{0,1}){
            leverfeel::chosen=feel;
            Hand h(side,hz);
            h.rest(1);
            const XrVector2f to{},over{0,all};
            const int n=int(std::lround(seconds*hz*8));
            Hand fine=h;
            float t=0;
            for(int k=1;k<=n;++k){          // eight times as fine as the pictures: the time by itself
                const float u=bend(float(k)/n);
                fine.way={to.x*u,to.y*u};fine.tilt={over.x*u,over.y*u};
                fine.hz=hz*8;fine.step();t+=1/fine.hz;
                if(!at[feel][0] && fine.says()>=.1f) at[feel][0]=t;
                if(!at[feel][1] && fine.says()>=.4f) at[feel][1]=t;
            }
            REQUIRE(at[feel][0]>0 && at[feel][1]>0 && fine.says()>.9999f);
        }
        const float late=at[1][1]-at[0][1];
        if(seconds<=.3f) worst=std::max(worst,late);
        first=std::max(first,(at[1][0]-at[0][0])/seconds);
        REQUIRE(late>=0 && late<.09f*seconds);
    }
    leverfeel::chosen=1;
    std::printf("  strokes of .1 to .3 s: four tenths come %.0f ms later at most, a tenth by %.0f %% of the time of the stroke\n",double(1000*worst),double(100*first));
    REQUIRE(worst<.030f);
    return true;
}
// Thumbs that fly, a stick before the start, one that nobody holds: none of it touches them. And the pad has what the stick says.
bool others(){
    Hand h(1,90);
    // Thumbsticks that fly under ARM TRACE have no rest of a lever: as before it, to the last bit.
    for(int n=-20;n<=20;++n) for(int m=-20;m<=20;m+=4){
        Buttons b[2]{};
        b[0].stick={n*.05f*.7f,m*.05f*.7f};b[1].stick={m*.05f*.7f,n*.05f*.7f};
        const auto traced=armtrace::pad(armtrace::both,h.levers,b);
        leverfeel::chosen=0;
        const auto before=armtrace::pad(armtrace::both,h.levers,b);
        leverfeel::chosen=1;
        REQUIRE(!std::memcmp(&traced,&before,sizeof(traced)));
        REQUIRE(traced.sThumbLX==SHORT(std::lround(b[0].stick.x*32767)));
    }
    // Nor have those of a hand that has its stick on the glove (LEVER DETACH), be it one or both; nor a thumbstick by itself.
    for(unsigned out:{1u,2u,3u}) for(int n=-20;n<=20;++n) for(int m=-20;m<=20;m+=4){
        Buttons b[2]{};
        b[0].stick={n*.05f*.7f,m*.05f*.7f};b[1].stick={m*.05f*.7f,n*.05f*.7f};
        LeverDetach d;
        for(int k=0;k<2;++k) d.side[k].out=(out>>k&1)!=0;
        Levers levers=h.levers;
        d.apart(levers);
        const auto now=d.pad(0,levers,levers,b,b);
        leverfeel::chosen=0;
        const auto old=d.pad(0,levers,levers,b,b);
        leverfeel::chosen=1;
        if(out&1) REQUIRE(now.sThumbLX==old.sThumbLX && now.sThumbLY==old.sThumbLY && now.sThumbLX==SHORT(std::lround(b[0].stick.x*32767)));
        if(out&2) REQUIRE(now.sThumbRX==old.sThumbRX && now.sThumbRY==old.sThumbRY && (m!=20 && m!=-20 || std::abs(int(now.sThumbRX))>15000));
        Levers thumbs{};
        for(int k=0;k<2;++k){thumbs.side[k].thumb=true;thumbs.side[k].axis=b[k].stick;REQUIRE(thumbs.says(k).x==b[k].stick.x && thumbs.says(k).y==b[k].stick.y);}
    }
    h.rest(6);
    REQUIRE(h.says()<.01f);
    Hand s(0,90);
    s.go({},{20,0},.2f);
    const auto p=typeA(s.levers,{});
    REQUIRE(p.sThumbLX==SHORT(std::lround(s.levers.says(0).x*32767)) && p.sThumbLX>20000 && !p.sThumbLY);
    s.levers.early(true);
    REQUIRE(!s.levers.says(0).x && !typeA(s.levers,{}).sThumbLX);
    Levers none{};
    none.ease(.011f);
    REQUIRE(!none.says(0).x && !none.says(1).y);
    // The hand is not seen for a moment: the stick stands as it stood.
    Hand u(1,90);
    u.go({},{0,16},.2f);u.rest(.3f);
    const float stood=u.says();
    for(int k=1;k<=20;++k){
        for(auto& r:u.raw){r.tracked=false;r.unseen=k/90.f;}
        u.levers.update(u.raw,u.pair);u.levers.ease(1/90.f);
        REQUIRE(std::abs(u.says()-stood)<1e-4f);
    }
    return true;
}
// The hands of a session: how long a stick says a little while the hand on it stands still, and what comes of it, with each of the steps.
int real(const char* path){
    const auto frames=handreplay::read(path);
    if(frames.size()<100) return 1;
    for(int feel=0;feel<int(std::size(leverfeel::steps));++feel){
        leverfeel::chosen=feel;
        Levers levers{};
        double creeps[2]{},sum[2]{},held[2]{};
        struct Seen {double t;XrVector2f way,tilt;float says,before;bool on;};
        std::vector<Seen> kept[2];
        auto last=frames.front().time;
        Levers plain{};
        for(const auto& f:frames){
            const float dt=float(double(f.time-last)*1e-9);last=f.time;
            for(auto* l:{&levers,&plain}){l->toggle=f.toggle;l->update(f.hands,f.pair());}
            levers.ease(dt);
            const auto anchor=f.pair().anchor();
            for(int i=0;i<2;++i){
                const auto& h=plain.side[i];
                const auto s=levers.says(i);
                kept[i].push_back({double(f.time)*1e-9,{h.went.x,h.went.z},h.leans,std::hypot(s.x,s.y),std::hypot(h.axis.x,h.axis.y),h.latched && f.hands[i].tracked && f.held[i]});
            }
        }
        for(int i=0;i<2;++i) for(size_t k=1,a=0,b=0;k<kept[i].size();++k){
            const auto& v=kept[i];
            while(v[a].t<v[k].t-.2) ++a;
            while(b+1<v.size() && v[b].t<v[k].t+.2) ++b;
            if(!v[k].on) continue;
            const double dt=std::min(.1,v[k].t-v[k-1].t);
            held[i]+=dt;
            if(v[k].before>=.35f || !v[a].on || !v[b].on || std::hypot(v[b].way.x-v[a].way.x,v[b].way.y-v[a].way.y)>=.004f ||
               std::hypot(v[b].tilt.x-v[a].tilt.x,v[b].tilt.y-v[a].tilt.y)>=1.5f*degree) continue;
            if(v[k].says>.004f) creeps[i]+=dt;
            sum[i]+=dt*v[k].says;
        }
        std::printf("%-10s left held %.0f s, creeps %.1f s (sum %.1f); right held %.0f s, creeps %.1f s (sum %.1f)\n",leverfeel::now().name,held[0],creeps[0],sum[0],held[1],creeps[1],sum[1]);
    }
    return 0;
}
}
int main(int argc,char** argv){
    if(argc>1 && std::string_view(argv[1]).ends_with(".tsv")) return real(argv[1]);
    bool ok=leverfeel::chosen==1 && !std::strcmp(leverfeel::now().name,"strong");      // what the pilot chose is what everybody gets
    const auto run=[&](const char* name,bool (*test)()){const bool good=test();std::printf("%-8s %s\n",name,good?"ok":"FAILED");ok=ok && good;};
    run("curve",curve);run("back",back);run("slides",slides);run("meant",meant);run("full",full);run("stroke",stroke);run("others",others);
    std::printf(ok?"lever feel OK\n":"lever feel FAILED\n");
    return ok?0:1;
}
