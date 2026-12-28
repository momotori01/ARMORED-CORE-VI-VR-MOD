// The knob VOL (BACKLOG 152): a fingertip that draws small circles turns it as far as it goes round, wherever the circle lies and however
// the hand trembles. A finger that only passes turns nothing.
#include "voice_panel.hpp"
#include "switch_feel.hpp"
#include <cstdio>
#include <functional>
#include <random>
#include <vector>
using namespace ac6;
using V=VoicePanel;
#define CHECK(c) do{if(!(c)){std::printf("circle_turn line %d: %s\n",__LINE__,#c);return 1;}}while(0)
namespace {
constexpr float turn=6.2831853f;
struct Dice {
    std::mt19937 g{152};
    float in(float a,float b){return std::uniform_real_distribution<float>(a,b)(g);}
    int of(int n){return std::uniform_int_distribution<int>(0,n-1)(g);}
} dice;
// A hand whose index finger points, or whose thumb works the panel; the digit is where it is wanted, millimetres on the knob: right, up, out.
struct Rig {
    V v;
    GlovePose g[2]{};
    int digit;
    Vec local;
    float dt;
    explicit Rig(int d=0,float rate=75):digit(d),dt(1/rate){
        auto& h=g[d%2];
        h.visible=true;h.grip=.15f;h.index=d<2?.15f:.9f;
        local=d<2?Ignition::fingertip(h,d%2):AuxSwitches::thumbtip(h,d%2);
        v.volume=.5f;
    }
    void at(Vec mm,bool live=true){
        g[digit%2].basis.position=minus(plus(V::knob,plus(Vec{mm.x*.001f,0,0},plus(scale(V::up,mm.y*.001f),scale(V::out,mm.z*.001f)))),local);
        v.update(g,dt,live);
    }
    void away(){at({0,-10,120});}
};
struct Hand {float r=10,x{},y{},egg=1,tilt{},rev=1,from{},mm=.5f,hz=10,z=2;};
// The place on that circle after so many turns, clockwise more than 0, with the tremble of the hand.
Vec on(const Hand& h,float turns,float t){
    const float a=h.from+turn*turns,u=h.r*std::sin(a),w=h.r*h.egg*std::cos(a),c=std::cos(h.tilt),s=std::sin(h.tilt),b=turn*h.hz*t;
    return {h.x+u*c-w*s+h.mm*std::sin(b),h.y+u*s+w*c+h.mm*std::sin(1.17f*b+1),h.z+.5f*h.mm*std::sin(.83f*b+2)};
}
// Comes down on it, draws `turns`, and lifts. How far the knob has gone, in turns.
float draw(Rig& r,const Hand& h,float turns){
    const float before=r.v.volume;
    float t=0;
    for(float z=60;z>h.z;z-=600*r.dt){Vec p=on(h,0,t);p.z+=z-h.z;r.at(p);t+=r.dt;}
    const float took=std::abs(turns)/h.rev;
    for(float s=0;s<took;s+=r.dt){r.at(on(h,turns*s/took,t));t+=r.dt;}
    for(int k=0;k<6;++k){r.at(on(h,turns,t));t+=r.dt;}
    for(float z=h.z;z<60;z+=600*r.dt){Vec p=on(h,turns,t);p.z=z;r.at(p);t+=r.dt;}
    r.away();
    return (r.v.volume-before)*V::sweep/turn;
}
}
int main(){
{   // Either finger and either hand, clockwise and anticlockwise.
        int trials=0;
        for(float hz:{45.f,72.f,90.f,120.f,144.f}) for(int i=0;i<4;++i) for(float sign:{-1.f,1.f}){
            Rig r(i,hz);
            auto twist=[&](float degrees,float x=4.f,float z=3.f){
                auto& hand=r.g[i%2];
                const auto spin=[&](Vec v){return turned(v,V::out,sign*degrees*.01745329252f);};
                hand.basis={spin({1,0,0}),spin({0,1,0}),spin({0,0,1}),{}};
                r.local=i<2?Ignition::fingertip(hand,i%2):AuxSwitches::thumbtip(hand,i%2);
                r.at({x,5,z});
            };
            for(int k=0;k<40;++k)twist(.5f*std::sin(float(k)));
            CHECK(r.v.volume==.5f && !r.v.adjusting());
            for(int k=0;k<=18;++k)twist(float(k));
            CHECK(r.v.adjusting() && r.v.digit()==i);
            float delta=(r.v.volume-.5f)*sign;
            CHECK(delta>.095f && delta<.11f);
            for(int k=18;k>=10;--k)twist(float(k),25,19);
            CHECK((r.v.volume-.5f)*sign<.06f && !r.v.enabled);
            const float was=r.v.volume;
            twist(11,25,34);
            CHECK(!r.v.adjusting() && r.v.volume==was);
            twist(70);CHECK(r.v.volume==was);
            ++trials;
        }
        std::printf("%d wrist turns: either digit, no jitter, 18 degrees about 10 percent, reversal and lift OK\n",trials);
    }
{
        // Short centred arc, no need to draw most of a turn. A stationary hand
        // in a rolling cabin and a pure bend about the wrong axis never turn VOL.
        for(int d=0;d<4;++d)for(float hz:{60.f,90.f,120.f}){
            Rig r(d,hz);
            Hand h{10};h.mm=0;h.z=12;
            r.at(on(h,0,0));
            for(int k=0;k<8;++k) r.at(on(h,0,0));
            float t=0;
            for(;t<.28f;t+=r.dt)r.at(on(h,.17f*t/.28f,t));
            for(int k=0;k<8;++k)r.at(on(h,.17f,t));
            CHECK(r.v.adjusting() && r.v.volume>.59f && r.v.volume<.79f);
            r.away();
            for(int mode=0;mode<2;++mode){
                Rig s(d,hz);
                auto& g=s.g[d%2];
                for(int k=0;k<90;++k){
                    const float a=.15f*std::sin(k*.2f);
                    const Vec axis=mode?Vec{1,0,0}:V::out;
                    const auto b=[&](Vec v){return turned(v,axis,a);};
                    g.basis={b({1,0,0}),b({0,1,0}),b({0,0,1}),{}};
                    if(!mode && k){
                        const float half=(.15f*std::sin((k-1)*.2f)-a)/2;
                        g.sway.moves=true;
                        g.sway.back={0,-axis.y*std::sin(half),axis.z*std::sin(half),std::cos(half)};
                        g.sway.eyes=V::knob;
                    }
                    s.local=d<2?Ignition::fingertip(g,d%2):AuxSwitches::thumbtip(g,d%2);
                    s.at({});
                    CHECK(!s.v.adjusting() && s.v.volume==.5f);
                }
            }
        }
    }
    {   // As far as the finger goes round, and the same way: clockwise is louder. Every size and place of the circle that people draw.
        std::vector<float> off;
        int wrongWay=0;
        for(int n=0;n<20000;++n){
            Rig r(dice.of(4),float(std::array{72,75,90,120}[size_t(dice.of(4))]));
            const float a=dice.in(0,turn),away=dice.in(0,10);
            Hand h{dice.in(5,15),away*std::cos(a),away*std::sin(a),dice.in(.7f,1.f),dice.in(0,3.14f),dice.in(.4f,2.f),dice.in(0,turn),dice.in(.1f,.8f),dice.in(8,12),dice.in(-4,6)};
            const float want=dice.in(.35f,.75f)*(dice.of(2)?1.f:-1.f);
            r.v.volume=want>0?.02f:.98f;
            const float got=draw(r,h,want);
            CHECK(r.v.digit()<0 && !r.v.enabled);
            wrongWay+=got*want<=0;
            off.push_back(std::abs(got-want)*360);
        }
        std::sort(off.begin(),off.end());
        const auto at=[&](float p){return off[std::min(off.size()-1,size_t(p*float(off.size())))];};
        std::printf("circles of 5 to 15 mm, up to 10 mm beside the middle, a trembling hand, 1/3 to 3/4 of a turn: %zu, the other way or not at all %d; beside what was drawn, degrees: middle %.0f, 90%% %.0f, 99%% %.0f\n",
            off.size(),wrongWay,double(at(.5f)),double(at(.9f)),double(at(.99f)));
        CHECK(wrongWay<=20 && at(.5f)<=15 && at(.9f)<=35 && at(.99f)<=70);
    }
    {   // On and on: it stops at the end of the scale, and turned back it comes at once.
        for(int digit=0;digit<4;++digit){
            Rig r(digit);
            Hand h{10};
            float t=0;
            for(float s=0;s<3;s+=.01f,t+=r.dt) r.at(on(h,s,t));
            CHECK(r.v.volume==1 && r.v.digit()==digit && r.v.adjusting());
            for(float s=3;s>2.75f;s-=.01f,t+=r.dt) r.at(on(h,s,t));
            const float back=(1-r.v.volume)*V::sweep/turn;
            std::printf("digit %d: a quarter of a turn back from the end is %.2f of one\n",digit,double(back));
            CHECK(back>.13f && back<.30f);
            for(float s=2.75f;s>0;s-=.01f,t+=r.dt) r.at(on(h,s,t));
            CHECK(r.v.volume==0);
            r.away();
            CHECK(!r.v.adjusting());
        }
    }
    {   // Only passing: straight across at any speed and depth, tapped, to and fro, along a wide bend, resting on it.
        int n=0,turned=0;
        const auto still=[&](Rig& r){++n;turned+=r.v.volume!=.5f;r.away();};
        for(int k=0;k<20000;++k){
            Rig r(dice.of(4));
            const float a=dice.in(0,turn),v=dice.in(40,1500),b=dice.in(-12,12),z=dice.in(-4,10),mm=dice.in(0,.8f);
            float t=0;
            for(float s=-80;s<80;s+=v*r.dt,t+=r.dt) r.at({s*std::cos(a)-b*std::sin(a)+mm*std::sin(63*t),s*std::sin(a)+b*std::cos(a)+mm*std::sin(71*t),z+dice.in(-.3f,.3f)});
            still(r);
        }
        for(int k=0;k<4000;++k){
            Rig r(dice.of(4));
            const Hand h{0,dice.in(-12,12),dice.in(-12,12),1,0,1,0,dice.in(.1f,.8f),dice.in(8,12)};
            float t=0;
            if(k%2){for(float z=60;z>-6;z-=400*r.dt,t+=r.dt){Vec p=on(h,0,t);p.z=z;r.at(p);}for(float z=-6;z<60;z+=400*r.dt,t+=r.dt){Vec p=on(h,0,t);p.z=z;r.at(p);}}
            else for(int j=0;j<300;++j,t+=r.dt) r.at(on(h,0,t));
            still(r);
        }
        for(int k=0;k<4000;++k){
            Rig r(dice.of(4));
            const float a=dice.in(0,turn),half=dice.in(4,15),hz=dice.in(.5f,3),mm=dice.in(0,.5f);
            float t=0;
            for(int j=0;j<300;++j,t+=r.dt){const float s=half*std::sin(turn*hz*t);r.at({s*std::cos(a)+mm*std::sin(63*t),s*std::sin(a)+mm*std::sin(71*t),2});}
            still(r);
        }
        std::printf("passing, tapping, resting, to and fro: %d hands, %d of them turned it\n",n,turned);
        CHECK(turned==0);
        // From one of its neighbours to another, as the hand swings: never a circle.
        const Vec places[]{{-12.4f,-52.6f,34},{24,-52.6f,34},{45,28,8},{0,64,40},{60,0,60},{-60,0,60},{0,-90,60},{0,90,60}};
        int bends=0,bent=0;
        for(int k=0;k<20000;++k){
            Rig r(dice.of(4));
            const Vec from=places[dice.of(8)],to=places[dice.of(8)];
            if(from.x==to.x && from.y==to.y) continue;
            const Vec by{dice.in(-30,30),dice.in(-30,30),dice.in(-20,10)};
            const float took=dice.in(.12f,.8f);
            for(float s=0;s<1;s+=r.dt/took) r.at(plus(plus(scale(from,(1-s)*(1-s)),scale(plus(scale(plus(from,to),.5f),by),2*s*(1-s))),scale(to,s*s)));
            ++bends;bent+=r.v.volume!=.5f;
        }
        std::printf("from one neighbour to another: %d hands, %d of them turned it\n",bends,bent);
        CHECK(bent==0);
    }
    {   // COM is not thrown by the finger that turns, and a finger that throws COM turns nothing.
        for(int digit=0;digit<4;++digit){
            Rig r(digit);
            Hand h{16,0,-14};
            float t=0;
            for(float s=0;s<.9f;s+=.008f,t+=r.dt) r.at(on(h,s-.4f,t));
            CHECK(r.v.adjusting() && !r.v.enabled);
            r.away();
            const float was=r.v.volume;
            for(float z=60;z>=34;z-=3) r.at({-12.4f,-63.f,z});
            for(float y=-63;y<-35;y+=1.5f) r.at({-12.4f,y,34});
            CHECK(r.v.enabled && r.v.volume==was);
        }
    }
    {   // Not while it is dead, not for a hand that holds something or cannot be seen, and not over a gap in the pictures.
        for(int how=0;how<3;++how){
            Rig r;
            if(how==1) r.g[0].actuator[3]=1;
            if(how==2) r.g[0].visible=false;
            for(float s=0,t=0;s<2;s+=.01f,t+=r.dt) r.at(on({10},s,t),how!=0);
            CHECK(r.v.volume==.5f && !r.v.adjusting());
        }
        Rig r;
        for(float s=0,t=0;s<.5f;s+=.01f,t+=r.dt) r.at(on({10},s,t));
        CHECK(r.v.adjusting());
        r.dt=.5f;r.at(on({10},.6f,0));
        CHECK(!r.v.adjusting());
    }
    {   // A tick and a quiet click at every line of the scale, in the update in which the knob passes it. Only at the very start, when it comes after
        // what the finger has drawn until it was clear that this is a circle, two or three lines go by within the gap between two ticks.
        SwitchFeel f;
        Rig r;
        r.v.volume=0;
        const unsigned heard=f.click[0].serial;
        unsigned ticks=0,lines=0,after=0;
        float turned=0,was=0;
        std::int64_t now=1'000'000'000,last=0;
        for(float s=0,t=0;s<.9f;s+=.6f*r.dt,t+=r.dt){
            f.begin(now+=std::int64_t(r.dt*1e9f));
            r.at(on({10},s,t));
            f.knob(r.v.adjusting()?r.v.digit()%2:-1,r.v.volume,V::knob);
            const bool passes=std::floor(r.v.volume*10)>std::floor(was*10),tick=f.out[0].ms>0;
            was=r.v.volume;
            lines+=passes;
            ticks+=tick;
            if(tick){CHECK(!last || now-last>=SwitchFeel::gap);last=now;CHECK(f.click[0].faint);}
            if(r.v.adjusting()) turned+=r.dt;
            if(turned>.15f){CHECK(tick==passes);after+=tick;}
        }
        std::printf("over the whole scale at 0.6 turns a second: %u ticks, %u clicks, %u of them after the first 0.15 s\n",ticks,f.click[0].serial-heard,after);
        CHECK(r.v.volume==1 && f.click[0].serial-heard==ticks && ticks>=9 && after>=7);
    }
    std::puts("circle_turn OK");
    return 0;
}
