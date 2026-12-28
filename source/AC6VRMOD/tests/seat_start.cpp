// The seat while a sortie begins (seat_start.hpp, BACKLOG 222): level from the first picture until five seconds, the opening and the dark are over, whatever the settings are, and
// then so slowly to what they make of it that no eye follows. With what two ACs really do there, as drawn in the game.
#include "seat_start.hpp"
#include <cstdio>
#include <functional>
using namespace ac6;
#define CHECK(c) do{if(!(c)){std::printf("seat_start line %d: %s\n",__LINE__,#c);return 1;}}while(0)
namespace {
constexpr float degree=.01745329f,frame=1/75.f;
struct Row{float pitch,roll,yaw,side,up,ahead;};   // degrees; metres from the AC's own place. Four in a second
constexpr Row kLow[]{
    {-17.3f,-0.1f,-0.0f,-0.02f,8.16f,0.40f},{-17.6f,-0.1f,-0.0f,-0.02f,8.17f,0.42f},{-17.7f,-0.1f,-0.0f,-0.01f,8.17f,0.44f},{-17.7f,-0.1f,-0.0f,-0.01f,8.16f,0.45f},{-17.8f,-0.1f,-0.0f,-0.01f,8.16f,0.46f},
    {-17.8f,-0.1f,-0.0f,-0.01f,8.15f,0.46f},{-17.8f,-0.1f,-0.0f,-0.01f,8.15f,0.47f},{-17.8f,-0.1f,-0.0f,-0.01f,8.15f,0.47f},{-17.8f,-0.1f,-0.0f,-0.01f,8.15f,0.47f},{-17.1f,-0.9f,0.0f,0.00f,8.27f,0.46f},
    {-14.9f,-1.8f,0.2f,0.02f,8.76f,0.41f},{-11.1f,-1.7f,0.2f,0.01f,9.27f,0.29f},{-6.9f,-1.0f,0.0f,-0.00f,9.53f,0.18f},{-3.7f,-0.5f,-0.1f,-0.01f,9.57f,0.11f},{-1.6f,-0.2f,-0.2f,-0.01f,9.59f,0.05f},
    {-0.5f,-0.0f,-0.1f,-0.01f,9.59f,0.01f},{-0.5f,-0.1f,-0.0f,-0.01f,9.55f,-0.01f},{-0.6f,-0.1f,-0.0f,-0.01f,9.51f,-0.02f},{-0.8f,-0.1f,-0.0f,-0.01f,9.45f,-0.02f},{-0.8f,-0.1f,-0.0f,-0.01f,9.39f,-0.02f},
    {-0.8f,-0.1f,-0.0f,-0.01f,9.35f,-0.02f},{-1.0f,-0.1f,-0.0f,-0.01f,9.34f,-0.02f},{-1.0f,-0.1f,-0.0f,-0.01f,9.33f,-0.02f},{-1.0f,-0.1f,-0.0f,-0.01f,9.32f,-0.02f},{-1.0f,-0.1f,-0.0f,-0.01f,9.32f,-0.02f},
    {-1.0f,-0.1f,-0.0f,-0.01f,9.32f,-0.02f},{-1.0f,-0.1f,-0.0f,-0.00f,9.32f,-0.02f}};
constexpr Row kDeep[]{
    {-34.4f,-0.1f,-0.1f,-0.02f,5.22f,0.50f},{-34.6f,-0.1f,-0.1f,-0.02f,5.24f,0.51f},{-34.7f,-0.2f,-0.1f,-0.02f,5.24f,0.52f},{-34.8f,-0.2f,-0.1f,-0.02f,5.23f,0.53f},{-35.1f,-0.2f,-0.1f,-0.02f,5.23f,0.54f},
    {-35.5f,-0.2f,-0.1f,-0.02f,5.24f,0.55f},{-35.8f,-0.2f,-0.1f,-0.02f,5.23f,0.57f},{-35.8f,-0.2f,-0.1f,-0.01f,5.23f,0.57f},{-35.8f,-0.2f,-0.1f,-0.01f,5.22f,0.57f},{-35.4f,-0.6f,-0.1f,-0.01f,5.27f,0.57f},
    {-31.5f,-1.2f,-0.0f,0.00f,5.85f,0.45f},{-25.0f,-1.8f,0.0f,0.02f,6.77f,0.23f},{-18.5f,-2.1f,0.0f,0.02f,7.50f,0.00f},{-12.9f,-2.1f,-0.1f,0.02f,7.85f,-0.17f},{-9.7f,-1.7f,-0.3f,0.02f,8.03f,-0.25f},
    {-6.9f,-1.0f,-0.4f,0.01f,8.09f,-0.30f},{-6.0f,-0.3f,-0.1f,0.00f,8.14f,-0.29f},{-4.9f,-0.1f,-0.0f,-0.00f,8.21f,-0.25f},{-2.9f,-0.1f,-0.0f,-0.01f,8.31f,-0.15f},{-1.4f,-0.1f,-0.0f,-0.01f,8.39f,-0.06f},
    {-0.8f,-0.1f,-0.0f,-0.01f,8.44f,-0.00f},{-1.0f,-0.1f,-0.0f,-0.01f,8.46f,0.01f},{-1.0f,-0.1f,-0.0f,-0.01f,8.47f,0.03f},{-1.0f,-0.1f,-0.0f,-0.01f,8.47f,0.03f},{-1.0f,-0.1f,-0.0f,-0.01f,8.47f,0.04f},
    {-1.0f,-0.1f,-0.0f,-0.01f,8.48f,0.04f},{-1.0f,-0.1f,-0.0f,-0.01f,8.48f,0.04f}};
constexpr Row kStands{-1,-.1f,0,-.01f,9.32f,-.02f};
template<int N> Row at(const Row (&r)[N],float t){
    const float x=std::clamp(t*4,0.f,float(N-1)-.001f);const int i=int(x);const float s=x-i;const Row&a=r[i],&b=r[i+1];const auto m=[&](float p,float q){return p+(q-p)*s;};
    return {m(a.pitch,b.pitch),m(a.roll,b.roll),m(a.yaw,b.yaw),m(a.side,b.side),m(a.up,b.up),m(a.ahead,b.ahead)};
}
Camera axes(float yaw,float pitch,float roll,Vec place){
    yaw*=degree;pitch*=degree;roll*=degree;
    const Vec f{std::sin(yaw)*std::cos(pitch),std::sin(pitch),std::cos(yaw)*std::cos(pitch)},r{std::cos(yaw),0,-std::sin(yaw)},u=cross(f,r);
    return {plus(scale(r,std::cos(roll)),scale(u,std::sin(roll))),minus(scale(u,std::cos(roll)),scale(r,std::sin(roll))),f,place};
}
float apart(Vec a,Vec b){const Vec d=minus(a,b);return std::sqrt(dot(d,d));}
// One sortie, picture by picture. `body`: the AC at a time; `yaw`: its heading then, degrees.
struct Drive{
    seatstart::Seat seat;pitchlock::Lock lock;
    XrTime time=1000000000;
    bool locked{};
    Vec eyes{},eyesWas{};           // from the AC, as shown
    Camera shown{},was{},raw{};     // the seat; the one without all this
    bool given{},first=true;
    float lean{},roll{},fastest{},rises{},bow{};   // degrees, degrees a second, metres a second: the most since clear()
    void clear(){lean=roll=fastest=rises=bow=0;}
    void step(const Row& b,float yaw,seatstart::Now now,bool down=false,bool asked=true,float dt=frame){
        time+=XrTime(double(dt)*1e9);
        const Vec foot{5,17,-3};const Camera ground=axes(yaw,0,0,foot);
        const auto world=[&](Vec v){return plus(foot,plus(plus(scale(ground.right,v.x),scale(ground.up,v.y)),scale(ground.forward,v.z)));};
        raw=axes(yaw+b.yaw,b.pitch,b.roll,world({b.side,b.up,b.ahead}));
        (void)lock.apply(time,ground,raw,raw,1,now.opening?pitchlock::Heading::slow:pitchlock::Heading::hold,locked);
        const auto out=seat.apply(time,now,ground,lock.level(ground),raw,asked,down);
        given=out.has_value();shown=out.value_or(raw);
        const Vec v=minus(shown.position,foot);eyes={dot(v,ground.right),dot(v,ground.up),dot(v,ground.forward)};
        lean=std::max(lean,pitchlock::lean(shown,ground)/degree);bow=std::max(bow,pitchlock::lean(raw,ground)/degree);
        if(!first){
            // As the pilot has it: against the AC, whose turning is his own.
            if(dt>0) fastest=std::max(fastest,std::abs(std::asin(std::clamp(shown.forward.y,-1.f,1.f))-std::asin(std::clamp(was.forward.y,-1.f,1.f)))/degree/dt);
            if(dt>0) rises=std::max(rises,std::abs(eyes.y-eyesWas.y)/dt);
        }
        first=false;was=shown;eyesWas=eyes;
    }
    void run(float seconds,const std::function<Row(float)>& body,seatstart::Now now,float yaw=33){for(float t=0;t<seconds;t+=frame) step(body(t),yaw,now);}
};
Row stands(float){return kStands;}
}
int main(){
    // AC TEST and every cold cabin: the first picture is the first of the opening. Two ACs, with PITCH LOCK's lever and without.
    for(const bool deep:{false,true}) for(const bool locked:{false,true}){
        Drive d;d.locked=locked;const auto body=[&](float t){return deep?at(kDeep,t):at(kLow,t);};
        d.step(body(0),33,{1,true,false,true});
        CHECK(d.given && d.lean<.01f && std::abs(d.eyes.y-body(0).up)<.001f && d.seat.share()==1);
        const auto begun=d.seat.take();CHECK(begun && begun->began && !begun->over && !d.seat.take());
        d.run(5.2f,body,{1,true,false,true});
        CHECK(d.bow>(deep?35:17) && d.lean<.01f && d.fastest<.05f && d.rises<(deep?2.f:.8f));
        const float high=body(9).up;CHECK(d.eyes.y>high-(deep?.95f:.2f) && d.eyes.y<high+.3f);   // softly after it: the deep one takes two seconds more
        // The opening is over, and it is dark until the pilot starts the cabin, half a minute on. Somebody shoots at the AC meanwhile.
        d.clear();
        d.run(30,[&](float t){Row r=body(9);if(t>10 && t<11){r.pitch+=18*std::sin((t-10)*3.14f);r.roll+=9;r.up-=.25f;}return r;},{1,false,true,true});
        CHECK(d.bow>15 && d.lean<.01f && d.fastest<.05f && d.given && d.seat.share()==1);
        // Power. The AC stands, leaning by 1 degree: over to that in four seconds.
        d.clear();d.run(2,[&](float){return body(9);},{1,false,true,false});
        CHECK(d.given && d.lean>.3f && d.lean<.7f && d.fastest<.45f && d.rises<.2f);
        d.run(2.1f,[&](float){return body(9);},{1,false,true,false});
        CHECK(!d.given && d.seat.share()==0 && d.fastest<.45f && d.rises<.2f && apart(d.shown.up,d.raw.up)==0 && apart(d.shown.position,d.raw.position)==0);
        const auto end=d.seat.take();CHECK(end && end->over && end->torso>(deep?.6f:.3f) && end->seat<.0002f && !d.seat.take());
        // And nothing more of it: the seat is the settings' own again.
        d.clear();d.run(3,[&](float t){Row r=body(9);r.pitch=-12*std::sin(t);return r;},{1,false,true,false});
        CHECK(!d.given && d.lean>11);
    }
    // A cabin that runs from the beginning, and every retry: a few pictures of the AC standing, 4.6 s before the opening. Then it bows, and gets up.
    for(int retry=1;retry<3;++retry){
        static Drive d;d.clear();
        d.first=true;       // a new map lies between
        d.run(4.6f,stands,{unsigned(retry),false,true,false});
        d.run(5.8f,[](float t){return at(kLow,t);},{unsigned(retry),true,false,false});
        CHECK(d.bow>17 && d.lean<.01f && d.fastest<.05f && std::abs(d.eyes.y-9.32f)<.001f && d.rises<.001f);
        d.run(1.9f,stands,{unsigned(retry),false,true,false});CHECK(d.given && d.lean<.6f);
        d.run(2.2f,stands,{unsigned(retry),false,true,false});
        CHECK(!d.given && d.fastest<.45f && d.rises<.02f);
    }
    // The pilot turns the AC right away: the seat turns with it, at once and level, and its place goes round with the AC.
    {
        Drive d;for(float t=0;t<5;t+=frame) d.step(at(kLow,t),33+40*t,{1,true,false,false});
        CHECK(d.lean<.01f);
        const float h=std::atan2(d.shown.forward.x,d.shown.forward.z)/degree;CHECK(std::abs(std::remainder(h-(33+40*(5-frame)),360.f))<1.5f);
        CHECK(std::abs(d.eyes.x)<.05f && std::abs(d.eyes.z)<.5f);
    }
    // No opening: five seconds from the first picture that is played, and not for ever where the game never says so.
    {
        Drive d;d.run(3,stands,{1,false,false,false});d.run(4.9f,stands,{1,false,true,false});CHECK(d.seat.share()==1 && d.lean<.01f);
        d.run(.3f,stands,{1,false,true,false});CHECK(d.seat.share()<1);d.run(4,stands,{1,false,true,false});CHECK(!d.given);
        Drive e;e.run(14.8f,stands,{1,false,false,false});CHECK(e.seat.share()==1);e.run(4.4f,stands,{1,false,false,false});CHECK(!e.given);
        // The opening came later than that: level again.
        Drive f;f.run(6,stands,{1,false,true,false});CHECK(f.given && f.seat.share()<1);f.clear();f.first=true;f.run(5,[](float t){return at(kDeep,t);},{1,true,false,false});
        CHECK(f.bow>35 && f.lean<.01f);
        // And after all of it was over.
        Drive g;g.run(12,stands,{1,false,true,false});CHECK(!g.given);g.clear();g.run(5,[](float t){return at(kDeep,t);},{1,true,false,false});CHECK(g.bow>35 && g.lean<.01f);
    }
    // On a monitor the cockpit goes along with the picture. Who comes into the headset later finds the seat of the settings.
    {
        Drive d;for(float t=0;t<4;t+=frame) d.step(at(kLow,t),33,{1,true,false,true},false,false);
        CHECK(!d.given && d.lean>17);d.run(1,stands,{1,false,true,true});CHECK(!d.given);
    }
    // Shot down in it: the fall has the seat within half a second, and what follows, the restart in the dark as well, has nothing of this.
    {
        Drive d;d.run(3,[](float t){return at(kLow,t);},{1,true,false,true});CHECK(d.seat.share()==1);
        for(float t=0;t<.45f;t+=frame) d.step({-20,3,0,0,7,0},33,{1,false,true,true},true);
        CHECK(!d.given && d.seat.share()==0);
        d.run(20,stands,{1,false,true,true});CHECK(!d.given);
        d.step(stands(0),33,{2,false,true,true});CHECK(d.given && d.seat.share()==1);      // the next sortie
    }
    // The game's menu stops the world, and a hitch is no leap.
    {
        Drive d;d.run(4.5f,stands,{1,false,true,false});for(int i=0;i<2000;++i) d.step(stands(0),33,{1,false,true,false},false,true,0);
        CHECK(d.seat.share()==1);d.run(.6f,stands,{1,false,true,false});const float s=d.seat.share();CHECK(s<1 && s>.98f);
        d.step(stands(0),33,{1,false,true,false},false,true,2);CHECK(d.seat.share()>s-.02f);
    }
    // What the frame says of it (scene_step.hpp).
    {
        seatstart::Said said;scene::Step s;said.put(s,true);CHECK(said.now().sortie==0 && said.now().dark && !said.now().opening);
        s.sortie=s.play=true;said.put(s,true);s.sortie=false;said.put(s,false);CHECK(said.now().sortie==1 && said.now().plays && !said.now().dark);
        s.riding=true;said.put(s,false);CHECK(!said.now().opening);s.opening=true;said.put(s,false);CHECK(said.now().opening);
        s.riding=false;said.put(s,false);CHECK(!said.now().opening);
    }
    std::puts("seat_start ok");
    return 0;
}
