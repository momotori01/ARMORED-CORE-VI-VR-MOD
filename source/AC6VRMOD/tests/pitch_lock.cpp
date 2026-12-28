// PITCH LOCK (pitch_lock.hpp): the seat never tilts, whatever the torso does; it turns with the AC and not with the swings of a hit; the lever goes over
// without a jump at any moment; what hits the AC does not shake the place of the seat; and with the lever up nothing is touched at all.
#include "pitch_lock.hpp"
#include "view_choice.hpp"
#include <algorithm>
#include <cstdio>
#include <initializer_list>
#include <random>
#include <vector>
using namespace ac6;
using pitchlock::Heading;
#define CHECK(c) do{if(!(c)){std::printf("pitch_lock line %d: %s\n",__LINE__,#c);return 1;}}while(0)
namespace {
constexpr float degree=.01745329f,units=Limits{}.unitsPerMetre;
float apart(Vec a,Vec b){const auto d=minus(a,b);return std::sqrt(dot(d,d));}
Camera look(float yaw,float pitch=0,Vec at={3,4,5}){
    yaw*=degree;pitch*=degree;
    const Vec f{std::sin(yaw)*std::cos(pitch),std::sin(pitch),std::cos(yaw)*std::cos(pitch)},r{std::cos(yaw),0,-std::sin(yaw)};
    return {r,cross(f,r),f,at};
}
float from(const Camera& a,const Camera& b){return steady::angleOf(steady::between(a,b))/degree;}
Camera swung(const Camera& c,Vec axis,float angle){return steady::turned(c,steady::turnBy(scale(axis,angle*degree/std::sqrt(dot(axis,axis)))));}
// First to the side, then over: what the bones of a motion do.
Camera posed(const Camera& ground,float side,Vec over,float angle){return swung(swung(ground,{0,1,0},side),over,angle);}
float yawOf(const Camera& c){return std::atan2(c.forward.x,c.forward.z)/degree;}
struct Run {
    pitchlock::Lock lock;XrTime now=1000;XrTime frame=1000000000/90;Camera ground=look(20),last{};float step{};bool first=true,plain=true;
    // `open`: the seat without the lock.
    Camera go(const Camera& torso,const Camera& open,Heading h,bool on){
        now+=frame;
        const auto to=lock.apply(now,ground,torso,open,7,h,on);
        plain=!to;
        const Camera is=to?*to:open;
        step=first?0:from(last,is);first=false;last=is;
        return is;
    }
    Camera go(const Camera& torso,Heading h=Heading::hold,bool on=true){return go(torso,torso,h,on);}
};
}
int main(){
    // The wind-up of an assault boost (136): where the AC pointed, in tenths of a degree, 75 frames a second, in two boosts of the user's run of 2026-12-24.
    // 37 frames of wind-up each, to and fro between the target and the sight, and the take-off.
    float windup[2][4]{};   // rigid and soft: how often it turned about, the largest step, how far it was behind the AC a second later, the largest step of the wind-up itself
    {
        static_assert(pitchlock::windUp(26800) && pitchlock::windUp(126800) && pitchlock::windUp(126801) && !pitchlock::windUp(26820) && !pitchlock::windUp(26830) && !pitchlock::windUp(-1));
        const std::initializer_list<int> runs[]={
            {0,-72,-72,-20,0,0,-72,-82,-82,-1,-1,-1,-73,-19,-19,-1,-73,-73,-19,-1,-1,-73,-82,-82,-1,-1,-1,-82,-19,-19,-1,-73,-73,-19,-1,-1,-73,-82,
             -82,60,73,73,95,105,105,120,127,127,136,140,140,143,143,143,140,136,136,127,121,113,105,95,95,84,60,60,33,20,20,-7,-20,-39,-63,-87,-111},
            {0,-72,-112,-79,0,0,-72,-112,-80,-80,0,-72,-72,-79,-1,-1,-73,-112,-112,-1,-1,-1,-112,-79,-79,-1,-73,-73,-78,-2,-2,-73,-112,-78,-2,-2,-2,-112,
             -78,-78,14,25,25,46,54,62,68,73,73,81,83,84,84,83,83,77,73,73,62,54,45,36,25,14,1,-13,-13,-39,-53,-53,-79,-93,-106,-119,-133}};
        for(int soft=0;soft<2;++soft) for(const auto& run:runs){
            pitchlock::Lock lock;XrTime t=1000;float last=0,way=0;int turns=0,i=0;
            const auto go=[&](float ac,bool winds){
                const auto ground=look(170+ac);   // over 180 degrees as well
                const auto is=lock.apply(t+=13333333,ground,ground,ground,7,Heading::hold,true,winds && soft?pitchlock::kWindUp:0.f);
                const float now=std::remainder(yawOf(*is)-170,360.f),d=now-last;
                if(std::abs(d)>.03f){turns+=way*d<0;way=d;}
                windup[soft][1]=std::max(windup[soft][1],std::abs(d));
                last=now;
            };
            for(int k=0;k<20;++k) go(0,false);
            float ac=0;const float other=std::exchange(windup[soft][1],0.f);
            for(const int v:run){ac=float(v)*.1f;go(ac,i>0 && i<=37);if(++i==38){windup[soft][0]=std::max(windup[soft][0],float(turns));windup[soft][3]=std::max(windup[soft][3],windup[soft][1]);}}
            for(int k=0;k<75;++k) go(ac,false);
            windup[soft][2]=std::max(windup[soft][2],std::abs(last-ac));
            for(int k=0;k<150;++k) go(ac,false);
            CHECK(std::abs(last-ac)<.002f);              // and then it is the AC's own again
            const float most_=std::max(windup[soft][1],other);
            go(ac+1.5f,false);CHECK(std::abs(last-ac-1.5f)<.002f);
            windup[soft][1]=most_;
        }
    }
    CHECK(windup[0][0]>=12 && windup[0][1]>7 && windup[0][2]<.002f);     // the fault, as the user saw it
    CHECK(windup[1][0]<=1 && windup[1][3]<.3f && windup[1][1]<1.5f && windup[1][2]<.1f);   // as it takes off the AC does turn, by up to 2.4 degrees a frame
    // An AC that comes round by 75 degrees in one frame of it, one that goes on turning, a pause, a cutscene: no step, not far behind, nothing kept.
    {
        const auto run=[](Heading h,auto yaw,float calm,int frames,XrTime gapAt=-1){
            struct {float step=0,behind=0,end=0;} r;pitchlock::Lock lock;XrTime t=1000;float last=0;
            for(int i=0;i<frames;++i){
                const float ac=yaw(i);const auto ground=look(ac);
                const auto is=lock.apply(t+=i==gapAt?500000000:11111111,ground,ground,ground,7,h,true,i>=20 && i<65?calm:0.f);
                const float now=yawOf(*is);if(i && i!=gapAt) r.step=std::max(r.step,std::abs(std::remainder(now-last,360.f)));
                r.end=std::abs(std::remainder(now-ac,360.f));r.behind=std::max(r.behind,r.end);last=now;
            }
            return r;
        };
        const auto leap=[](int i){return i<30?0.f:75.f;};
        const auto a=run(Heading::hold,leap,pitchlock::kWindUp,200);CHECK(a.step<3 && a.end<.05f);
        const auto turning=[](int i){return i<20?0.f:float(i-20);};       // 90 degrees a second
        const auto b=run(Heading::hold,turning,pitchlock::kWindUp,200);CHECK(b.step<2 && b.behind<180/pitchlock::kWindUp && b.end<4);   // twice the speed over the spring
        CHECK(run(Heading::hold,leap,pitchlock::kWindUp,46,41).end<.001f);
        const auto halts=[](int i){return 3.f*float(std::min(i,20));};    // 270 degrees a second, and then it stands
        CHECK(run(Heading::hold,halts,pitchlock::kWindUp,60).behind<5);
        const auto c=run(Heading::slow,turning,pitchlock::kWindUp,60);CHECK(c.behind<.01f);
        const auto d=run(Heading::hold,turning,0,200);CHECK(d.behind<.002f && std::abs(d.step-1)<.002f);
    }
    // With the target held (strafe-windup-4, 2026-12-25): the game turns the AC aside at once and it is back on the sight as it takes off. Where the AC pointed and where the
    // game's camera looked, tenths of a degree, 75 frames a second: 6 frames before, 37 and 39 of wind-up, 21 and 2 of waiting (26801), 18 and 35 of the take-off (26820).
    {
        const std::vector<int> ac[2]={
            {-7,-7,-7,-8,-10,-10,-84,-223,-273,-279,-285,-297,-297,-302,-312,-317,-321,-330,-330,-334,-338,-345,-348,-351,-354,-354,-357,-362,-362,-367,-370,-372,-372,-375,-377,-378,-379,-381,-382,
             -382,-382,-383,-383,-383,-383,-383,-383,-383,-383,-383,-383,-383,-383,-383,-383,-383,-383,-383,-383,-383,-383,-383,-383,-383,-383,-383,-383,-307,-258,-211,-176,-175,-177,-177,-177,-177,
             -177,-177,-176,-176,-176,-175},
            {20,20,-2,-22,-32,-41,-60,-129,-129,-254,-308,-312,-316,-318,-321,-321,-323,-324,-324,-324,-324,-324,-324,-324,-324,-324,-324,-324,-324,-324,-324,-324,-324,-324,-324,-324,-324,-324,-324,
             -324,-324,-324,-324,-324,-324,-324,-323,-323,-324,-324,-260,-218,-176,-151,-151,-151,-151,-151,-151,-151,-149,-148,-146,-146,-143,-139,-136,-132,-122,-122,-116,-110,-103,-97,-90,-83,
             -83,-62,-50,-37,-25,-3}};
        const std::vector<int> sight[2]={
            {0,-1,-3,-6,-10,-10,-19,-25,-31,-43,-49,-62,-62,-68,-79,-85,-90,-101,-101,-106,-111,-121,-125,-130,-134,-134,-138,-146,-146,-153,-156,-159,-159,-162,-167,-170,-172,-175,-177,-177,-178,
             -179,-181,-181,-181,-181,-181,-181,-181,-181,-181,-181,-181,-181,-181,-181,-181,-181,-181,-181,-181,-181,-181,-179,-178,-176,-176,-175,-173,-173,-175,-175,-175,-175,-175,-175,-175,-174,
             -174,-173,-173,-173},
            {0,0,-20,-30,-49,-58,-75,-82,-82,-89,-102,-108,-114,-120,-125,-125,-129,-133,-140,-143,-145,-146,-146,-148,-149,-149,-150,-150,-150,-150,-150,-150,-150,-150,-150,-150,-150,-150,-150,-150,
             -150,-150,-150,-150,-150,-150,-150,-150,-150,-150,-150,-150,-150,-150,-150,-150,-150,-149,-148,-146,-144,-141,-138,-138,-134,-130,-126,-121,-109,-109,-103,-96,-89,-82,-73,-62,-62,-37,
             -24,-13,-2,8}};
        const size_t takesOff[2]={64,47};
        const auto wrap=[](float a){return std::remainder(a,360.f);};
        // The eye is a metre before the axis of the AC. `known`: the seat is told where the sight is. The most the seat, and its place, were beside the sight and beyond where the
        // sight went; the largest step against the sight's own; what is left in the end.
        struct Swing {float beside=0,beyond=0,step=0,aside=0,end=0;bool sound=true;};
        const auto swing=[&](int n,bool known,float turned=170){
            Swing r;pitchlock::Lock lock;XrTime t=1000;float last=0;const Vec foot{40,2,-70};
            r.sound=ac[n].size()==82 && sight[n].size()==82;
            const auto go=[&](float yaw,float aim,bool winds){
                const auto ground=look(turned+yaw,0,foot);const Vec eye=plus(foot,plus(scale(ground.forward,1.f),Vec{0,3,0}));
                const auto is=lock.apply(t+=13333333,ground,ground,ground,7,Heading::hold,true,winds?pitchlock::kWindUp:0.f,
                                         known?pitchlock::headingOf(look(turned+aim,20).forward):std::nullopt);
                const Vec to=plus(eye,lock.beside(eye,ground));
                const float now=wrap(yawOf(*is)-turned);
                r.sound=r.sound && std::abs(to.y-eye.y)<1e-5f && std::abs(apart(to,{foot.x,to.y,foot.z})-1)<1e-4f &&     // round the axis, no nearer to it
                    std::abs(wrap(std::atan2(to.x-foot.x,to.z-foot.z)/degree-turned-now))<.02f;                          // and before the AC as the seat sees it
                const float d=wrap(now-last);last=now;return d;
            };
            for(int i=0;i<30;++i) go(ac[n][0]*.1f,sight[n][0]*.1f,false);
            const float least=float(*std::min_element(sight[n].begin(),sight[n].end()))*.1f;
            for(size_t i=0;i<ac[n].size();++i){
                const float aim=sight[n][i]*.1f,d=go(ac[n][i]*.1f,aim,i>=6 && i<takesOff[n]),own=i?wrap(aim-sight[n][i-1]*.1f):0;
                r.beside=std::max(r.beside,std::abs(wrap(last-aim)));r.beyond=std::max(r.beyond,least-last);
                if(i>=6) r.step=std::max(r.step,std::abs(wrap(d-own)));
                r.aside=std::max(r.aside,std::abs(std::sin(wrap(last-aim)*degree)));
            }
            for(int i=0;i<150;++i) go(ac[n].back()*.1f,sight[n].back()*.1f,false);
            r.end=std::abs(wrap(last-ac[n].back()*.1f));
            return r;
        };
        for(int n=0;n<2;++n) for(const float turned:{170.f,-20.f}){
            const auto old=swing(n,false,turned),is=swing(n,true,turned);
            CHECK(old.sound && is.sound && old.beside>13 && old.beyond>14 && old.aside>.22f);              // the fault: the seat swings out with the AC and back
            CHECK(is.beside<6 && is.beyond<.6f && is.step<1.4f && is.aside<.1f);  // the most it is beside the sight is what the AC itself was before
            CHECK(is.end<.02f);                                                   // then it is the AC's own heading again
            if(turned>0) std::printf("wind-up with the target held: the seat goes %.1f degrees beyond the sight, by the sight %.1f; steps %.2f\n",old.beyond,is.beyond,is.step);
        }
        // An AC that stood 100 degrees beside the sight; the sight goes on turning; it is lost halfway; the motion is broken off and begins anew; a pause; the lever goes up.
        const auto run=[&](auto yaw,auto aim,auto winds,int frames,int pauseAt=-1,int leverAt=-1){
            struct {float step=0,end=0,beside=0,fast=0;} r;pitchlock::Lock lock;XrTime t=1000;float last=0,speed=0;
            for(int i=0;i<frames;++i){
                const auto ground=look(yaw(i));const std::optional<float> a=aim(i);
                const auto is=lock.apply(t+=i==pauseAt?500000000:11111111,ground,ground,ground,7,Heading::hold,leverAt<0 || i<leverAt,winds(i)?pitchlock::kWindUp:0.f,
                                         a?std::optional<float>(*a*degree):std::nullopt);
                const float now=is?yawOf(*is):yaw(i),d=i?wrap(now-last):0;
                if(i && i!=pauseAt){r.step=std::max(r.step,std::abs(d));if(i>1 && i!=pauseAt+1) r.fast=std::max(r.fast,std::abs(d-speed));}
                if(a && i>=20 && i<65) r.beside=i>50?std::max(r.beside,std::abs(wrap(now-*a))):0;
                r.end=std::abs(wrap(now-yaw(i)));last=now;speed=d;
            }
            return r;
        };
        using Aim=std::optional<float>;
        const auto winds=[](int i){return i>=20 && i<65;};const auto stands=[](int){return 0.f;};
        const auto wide=run([](int i){return i<60?100.f:0.f;},[](int)->Aim{return 0.f;},winds,220);
        CHECK(wide.step<3 && wide.fast<.8f && wide.beside<42 && wide.end<.02f);
        const auto goes=[](int i){return i<20?0.f:float(i-20)*1.5f;};     // 135 degrees a second: no lag behind it
        const auto with=run(goes,[&](int i)->Aim{return goes(i)+4;},winds,220);CHECK(with.beside<1.8f && with.step<2.2f && with.end<.02f);   // a spring after it is 45 degrees behind
        const auto lost=run(stands,[](int i)->Aim{return i<45?Aim(25.f):Aim();},winds,400);CHECK(lost.step<1.2f && lost.fast<.35f && lost.end<.05f);
        const auto anew=run(stands,[](int)->Aim{return 25.f;},[](int i){return (i>=20 && i<50) || (i>=85 && i<130);},400);CHECK(anew.step<1.9f && anew.fast<.45f && anew.end<.02f);
        const auto late=run(stands,[](int i)->Aim{return i<30?Aim():Aim(25.f);},winds,400);CHECK(late.step<1.9f && late.end<.02f);
        const auto gone=run(stands,[](int i)->Aim{return i<70?Aim(25.f):Aim();},winds,400);CHECK(gone.step<1.9f && gone.fast<.45f && gone.end<.05f);   // lost on the way over to the AC
        CHECK(run([](int){return 7.f;},[](int)->Aim{return 25.f;},winds,42,41).end<.001f);
        CHECK(run([](int){return 7.f;},[](int)->Aim{return 25.f;},winds,75,67).end<.001f);      // nothing of it is left after a pause
        const auto up=run(stands,[](int)->Aim{return 25.f;},winds,120,-1,50);CHECK(up.step<1.6f && up.end==0);
        // Past the target, a third of a second after the take-off (tug-5): the sight goes round by 140 degrees in ten frames, and the AC after it by 16 a frame.
        const auto past=run([](int i){return i<65?13.f:i<72?13-float(i-65)*2:i<105?0.f:std::max(-140.f,-float(i-105)*16);},[](int i)->Aim{return i<95?0.f:std::max(-140.f,-float(i-95)*14);},winds,420);
        CHECK(past.step<4.5f && past.end<.02f);
        CHECK(!pitchlock::headingOf({0,1,0}) && !pitchlock::headingOf({.1f,-1,.1f}) && !pitchlock::headingOf({NAN,0,1}) && !pitchlock::headingOf({}) && pitchlock::headingOf({.5f,.7f,0}));
        // The take-off becomes a kick: the model matrix comes round by 40 degrees in one frame and the torso in ten. The seat goes along with the torso and not the other way.
        for(const bool loses:{false,true}){                                   // or it loses the sight in the frame after that
            pitchlock::Lock lock;XrTime t=1000;float last=0,step=0,least=0;
            for(int i=0;i<300;++i){
                const auto ground=look(i<60?0.f:40.f),torso=look(std::clamp(float(i-60)*4,0.f,40.f));
                const auto is=lock.apply(t+=11111111,ground,torso,torso,7,i<50?Heading::hold:Heading::with,true,winds(i) && i<50?pitchlock::kWindUp:0.f,loses && i>60?std::nullopt:std::optional<float>(0.f));
                const float now=yawOf(*is);step=std::max(step,std::abs(wrap(now-last)));last=now;least=std::min(least,now);
            }
            CHECK(least>-1.5f && step<6 && std::abs(last-40)<.05f);
        }
        pitchlock::Lock open;for(int i=0;i<90;++i) CHECK(!open.apply(1000+i*11111111,look(30),look(30),look(30),7,Heading::hold,false,pitchlock::kWindUp,1.5f) && apart(open.beside({1,2,3},look(30)),{})==0);
        pitchlock::Lock still;CHECK(apart(still.beside({1,2,3},look(30)),{})==0);
        (void)still.apply(1000,look(30),look(30),look(30),7,Heading::hold,true,0,1.f);CHECK(apart(still.beside({1,2,3},look(30)),{})==0);
    }
    std::printf("wind-up of an assault boost: %.0f times to and fro, %.1f degrees a frame; the seat %.0f, %.1f\n",windup[0][0],windup[0][3],windup[1][0],windup[1][3]);
    // On until the lever goes up: the word of the user (2026-12-26, 186). The same for a setting that is broken; one that was kept as off stays off.
    {
        using namespace viewchoice;
        static_assert(kPitchLockMade && kAll[PitchLock].first==1 && kAll[PitchLock].most==1);
        CHECK(get(PitchLock)==1);
        for(const wchar_t* broken:{L"",L"2",L"9",L"-"}) CHECK(parse(PitchLock,broken,broken[0]?1u:0u)==1);
        CHECK(parse(PitchLock,L"0",1)==0 && parse(PitchLock,L"1",1)==1 && parse(PitchLock,L"00",2)==1);
        choose(PitchLock,0);CHECK(get(PitchLock)==0);choose(PitchLock,2);CHECK(get(PitchLock)==0);choose(PitchLock,1);CHECK(get(PitchLock)==1);
    }
    // Level, in every frame, whatever the torso does: any axis, up to standing on its head, at any speed, with every heading; the AC turning.
    float most=0,step=0;
    {
        std::mt19937 dice(114);std::uniform_real_distribution<float> any(-1,1);
        for(const Heading h:{Heading::hold,Heading::slow,Heading::with}) for(int round=0;round<40;++round){
            Run r;const Vec axis{any(dice),.2f*any(dice),any(dice)};const float side=170*any(dice),angle=175*any(dice);
            for(int i=0;i<120;++i){
                r.ground=look(20+1.3f*float(i));
                const float x=std::sin(float(i)*.21f);
                const auto torso=posed(r.ground,side*x,axis,angle*x*x);
                const auto is=r.go(torso,swung(torso,{1,0,0},-40*x),h,true);
                most=std::max(most,pitchlock::lean(is,r.ground)/degree);
                if(h==Heading::hold) step=std::max(step,std::abs(r.step-(i?1.3f:0)));
                CHECK(!r.plain && apart(is.position,torso.position)<1e-5f && is.usable());
            }
        }
    }
    CHECK(most<.01f && step<.06f);
    // Up is up: nothing at all is changed, to the last bit, also in the middle of a motion.
    {
        Run r;
        for(int i=0;i<200;++i){const auto torso=posed(r.ground,float(i%50),{1,0,.3f},float(i%60));(void)r.go(torso,Heading::hold,false);CHECK(r.plain && r.lock.share()==0);}
    }
    // The lever, with the AC on its knees (43 degrees on, 9 to the side) and with the aim 45 degrees up: over in half a second, no jump, and back.
    for(const Vec tilt:{Vec{43,0,9},Vec{-45,0,0},Vec{38,0,0}}) for(const int hertz:{72,90,120,144}){
        Run r;r.frame=1000000000/hertz;const float all=std::sqrt(dot(tilt,tilt));const auto torso=swung(r.ground,tilt,all);float fastest=0;int over=0,back=0;
        for(int i=0;i<hertz;++i) (void)r.go(torso,Heading::hold,false);
        CHECK(std::abs(pitchlock::lean(r.last,r.ground)/degree-all)<.05f);
        for(int i=0;i<hertz;++i){(void)r.go(torso);fastest=std::max(fastest,r.step*float(hertz));if(pitchlock::lean(r.last,r.ground)/degree>.01f) ++over;}
        CHECK(std::abs(float(over)/float(hertz)-.5f)<.03f && fastest<all*3.1f && r.lock.share()==1);
        for(int i=0;i<hertz;++i){(void)r.go(torso,Heading::hold,false);fastest=std::max(fastest,r.step*float(hertz));if(!r.plain) ++back;}
        CHECK(std::abs(float(back)/float(hertz)-.5f)<.03f && fastest<all*3.1f && r.plain && from(r.last,torso)==from(torso,torso));
        // Thrown again half way: from where it is.
        for(int i=0;i<hertz/4;++i) (void)r.go(torso);
        for(int i=0;i<hertz;++i){(void)r.go(torso,Heading::hold,i%9<4);CHECK(r.step*float(hertz)<all*3.1f);}
    }
    // To the sides. A blow turns the torso by 60 degrees at 700 a second: the seat stays with the AC. Without the lock it went with it.
    {
        Run r,without;float off=0,open=0;
        for(int i=0;i<200;++i){
            const float t=float(i)/90,side=i<20?0:60*std::max(0.f,std::min(1.f,(t-.22f)*11.6f)*std::max(0.f,1-(t-.22f)*.8f));
            const auto torso=posed(r.ground,side,{1,0,.4f},side*.7f);
            (void)r.go(torso);(void)without.go(torso,Heading::hold,false);
            off=std::max(off,std::abs(yawOf(r.last)-20));open=std::max(open,without.step*90);
        }
        CHECK(off<.01f && open>500);
    }
    // Shot down: round after the torso, 45 degrees to the left, softly, and all of it; up again: back.
    {
        Run r;float fastest=0,when=0;
        for(int i=0;i<30;++i) (void)r.go(r.ground);
        for(int i=0;i<270;++i){(void)r.go(posed(r.ground,-45*std::min(1.f,float(i)/20),{1,0,.2f},43));fastest=std::max(fastest,r.step*90);}
        CHECK(std::abs(yawOf(r.last)-20)<.01f);                         // struck, not shot down
        for(int i=0;i<270;++i){(void)r.go(posed(r.ground,-45,{1,0,.2f},43),Heading::slow);fastest=std::max(fastest,r.step*90);if(!when && yawOf(r.last)-20<-44) when=float(i)/90;}
        CHECK(std::abs(yawOf(r.last)-20+45)<.2f && fastest<60 && when>1 && when<2.4f);
        for(int i=0;i<270;++i){(void)r.go(r.ground);fastest=std::max(fastest,r.step*90);}
        CHECK(std::abs(yawOf(r.last)-20)<.01f && fastest<105);
    }
    // Shot down and up again (bodycam-lock-1, 2026-12-25): where the torso pointed against the AC, every 150 ms from the fall on, then as it lies, and as it gets up 2.5 s after the
    // restart began. The seat turns only while the screens are dark; it looks along the torso when the emergency camera comes, and along the AC when the picture is back.
    float unseen=0;
    for(const float hertz:{72.f,75.f,90.f,144.f}) for(const float mirror:{1.f,-1.f}) for(const int helped:{0,1}){
        const float fall[]={0,58,69,57,40,24,5,-14,-26,-31,-32,-32,-31,-31,-31,-31,-31,-33,-37,-44,-52,-50,-49,-49,-50,-50,-50};
        const float up[]={-50,-42,-32,-20,-9,-3,0};
        const auto along=[](const float* v,int n,float s){const float x=std::clamp(s/.15f,0.f,float(n-1));const int i=std::min(int(x),n-2);return v[i]+(v[i+1]-v[i])*(x-float(i));};
        const float restart=helped?19.f:10.8f,rises=restart+2.5f;
        Run r;r.frame=XrTime(1e9f/hertz);pitchlock::Fallen fallen;float camera=0,back=0,fastest=0;bool dark=false;
        for(int i=-int(hertz);i<int(26*hertz);++i){
            const float s=float(i)/hertz,side=s<0?0:mirror*(s<rises?along(fall,int(std::size(fall)),s):along(up,int(std::size(up)),s-rises));
            const bool felled=s>=0 && s<rises,piloted=s<.15f || s>=restart;
            const auto h=fallen.apply(r.now+r.frame,felled,piloted);
            if(s>rises+.02f && s<rises+.4f) CHECK(fallen.rises());                    // the arm that lay before the seat is out of the view .3 s after it began (lock-2)
            // The arms: out while it is black (.2 to 1.9 s after the restart began), until half a second after it began to get up; never while the emergency camera shows.
            CHECK(fallen.rises()==(s>=restart+pitchlock::Fallen::kShut && s<rises+pitchlock::Fallen::kStands) || std::abs(s-restart-pitchlock::Fallen::kShut)<.03f || std::abs(s-rises-pitchlock::Fallen::kStands)<.03f);
            CHECK(h.has_value()==felled && (h==Heading::slow)==(felled && s>pitchlock::Fallen::kDark-.02f && s<restart+pitchlock::Fallen::kShut-.001f) || std::abs(s-pitchlock::Fallen::kDark)<.03f || std::abs(s-restart-pitchlock::Fallen::kShut)<.03f);
            (void)r.go(posed(r.ground,side,{1,0,.2f},felled?43.f:0.f),h.value_or(Heading::hold));
            const float seat=std::remainder(yawOf(r.last)-20,360.f);
            CHECK(pitchlock::lean(r.last,r.ground)<1e-3f);
            dark=(s>1.45f && s<10) || (s>restart+.2f && s<restart+1.9f);
            if(!dark && s<1.45f) unseen=std::max(unseen,std::abs(seat));              // until it is black: where it was
            if(s>=10 && s<restart) camera=std::max(camera,std::abs(seat+mirror*50));   // the emergency camera: along the torso
            if(s>restart+1.9f) back=std::max(back,std::abs(seat));                     // the picture is back: along the AC, also while it gets up
            if(!dark) fastest=std::max(fastest,r.step*hertz);
        }
        CHECK(camera<.5f && back<.1f && fastest<3);
    }
    CHECK(unseen<.01f);
    // What is no fall, a fall that is cut short, nobody who knows whether the pilot has it, and the menu that stops the clock in it.
    {
        pitchlock::Fallen f;XrTime t=1000;int slow=0;
        for(int i=0;i<900;++i) slow+=f.apply(t+=11111111,false,i%2==0)==Heading::slow;
        for(int k=0;k<5;++k){for(int i=0;i<120;++i) slow+=f.apply(t+=11111111,true,false)==Heading::slow;(void)f.apply(t+=11111111,false,true);}
        CHECK(slow==0 && !f.rises());         // no fall, or one that is cut short: they stay
        for(int i=0;i<400;++i) slow+=f.apply(t+=11111111,true,true)==Heading::slow;
        CHECK(slow>=20 && slow<=24 && f.rises());
        f.reset();CHECK(!f.rises());for(int i=0;i<300;++i) (void)f.apply(t+=11111111,true,false);
        for(int i=0;i<300;++i) CHECK(f.apply(t,true,false)==Heading::slow);
        CHECK(f.apply(t-=5000000000,true,false)==Heading::slow && !f.apply(t+=11111111,false,true));
        // Hit while it lies there, for up to a second at a time: still down, as it was. Another motion for longer, or the pilot has it back: up.
        f.reset();for(int i=0;i<300;++i) CHECK(!f.apply(t+=11111111,false,i>200));   // a cutscene, the end of a sortie: it does not lie there
        f.reset();int hits=0;
        for(int i=0;i<1800;++i){const bool hit=i>400 && i%130<90;hits+=hit;const auto h=f.apply(t+=11111111,!hit,false);CHECK(h && (*h==Heading::slow)==(i>135) || i==135 || i==136);}
        CHECK(hits>900);
        for(int i=0;i<400;++i){const auto h=f.apply(t+=11111111,false,false);CHECK((i<178)==h.has_value() || (i>=178 && i<=182));}
        CHECK(f.apply(t+=11111111,true,false)==Heading::hold);
        for(int i=0;i<200;++i) (void)f.apply(t+=11111111,true,false);
        CHECK(f.apply(t+=11111111,false,false)==Heading::slow && !f.apply(t+=11111111,false,true) && f.apply(t+=11111111,true,false)==Heading::hold);
    }
    // The model matrix comes round at once and the torso takes its time: 75 degrees in one frame and ten frames; 148 degrees within 216 ms, in steps of 20, and the torso
    // 60 ms behind. The seat never goes faster than the torso does, loses nothing on the way, and does not tilt; also with the AC turning on, a hit and a blade in it, and over 180.
    float jump=0,free_=0;
    for(const int kind:{0,1}) for(const float from_:{20.f,150.f}) for(const float turning:{0.f,40.f}) for(const Heading h:{Heading::hold,Heading::with,Heading::slow}) for(const int sign:{1,-1}){
        Run r;float torsoYaw=from_,worst=0,torsoStep=0;   // long enough for the slow one to get there
        for(int i=0;i<450;++i){
            const float t=float(i-60)/90,more=turning*float(i)/90;
            const float ac=kind?148*std::clamp(std::ceil(t/(1/45.f))*(1/45.f)/.216f,0.f,1.f):i>=60?75.f:0.f;
            const float bones=kind?148*pitchlock::smooth(std::clamp((t-.02f)/.256f,0.f,1.f)):75*std::clamp(float(i-59)/10,0.f,1.f);
            r.ground=look(from_+sign*(ac+more));
            const float is=from_+sign*(bones+more),torsoWas=torsoYaw;torsoYaw=is;
            (void)r.go(swung(look(is),{1,0,0},11),h);
            if(!i) continue;
            torsoStep=std::max(torsoStep,std::abs(is-torsoWas));worst=std::max(worst,r.step);
            CHECK((h!=Heading::hold || r.step<=std::max(std::abs(is-torsoWas),.67f)+.02f) && pitchlock::lean(r.last,r.ground)<1e-3f);
            jump=std::max(jump,r.step);
        }
        CHECK(std::abs(std::remainder(yawOf(r.last)-torsoYaw,360.f))<(h==Heading::slow?.7f:.1f) && worst<=(h==Heading::with?1.1f:1.f)*torsoStep+.02f);
        free_=std::max(free_,torsoStep);
    }
    // A blade that the pilot swings goes through (STB has its say behind this), also all the way round, and the way back is the shorter one.
    {
        Run r;float worst=0;
        for(int i=0;i<200;++i){const float side=200*std::min(1.f,float(i)/90);(void)r.go(posed(r.ground,side,{1,0,0},20),Heading::with,true);worst=std::max(worst,std::abs(std::remainder(yawOf(r.last)-20-side,360.f)));}
        CHECK(worst<12 && std::abs(std::remainder(yawOf(r.last)-220,360.f))<.1f);
        float way=0;for(int i=0;i<200;++i){(void)r.go(r.ground);way+=r.step;}
        CHECK(std::abs(way-160)<1 && std::abs(yawOf(r.last)-20)<.05f);
    }
    // A hitch, a pause, another AC: nothing swings over. What cannot be read: as it is without the lock.
    {
        Run r;const auto torso=posed(r.ground,30,{1,0,0},40);
        (void)r.go(torso);CHECK(!r.plain && pitchlock::lean(r.last,r.ground)<1e-4f);      // from the first frame on
        r.now+=2000000000;(void)r.go(torso,Heading::hold,false);CHECK(r.plain);
        auto broken=r.ground;broken.up.x=std::nanf("");r.ground=broken;(void)r.go(torso);CHECK(r.plain);
        CHECK(!pitchlock::side(look(0),swung(look(0),{1,0,0},180)) && std::abs(*pitchlock::side(look(0),posed(look(0),-50,{1,0,.3f},100))/degree)<90);
    }
    // STB behind it: with the aim 60 degrees up and a camera that a hit rolls, the seat that keeps to the sight is level as well, and half way between when the lever is.
    {
        const auto ground=look(0);const auto aim=swung(look(30,60),{0,0,1},4);
        const auto open=steady::sight(aim,ground),half=steady::sight(aim,ground,.5f),locked=steady::sight(aim,ground,1);
        CHECK(open && half && locked && pitchlock::lean(*locked,ground)<1e-3f && pitchlock::lean(*open,ground)/degree>40);
        CHECK(std::abs(std::asin(half->forward.y)-.5f*std::asin(open->forward.y))<.02f && std::abs(yawOf(*locked)-30)<8);
        const auto same=steady::sight(aim,ground,0);CHECK(from(*same,*open)==from(*open,*open));
        for(const auto amount:{steady::Amount::off,steady::Amount::medium,steady::Amount::high}){
            Run r;steady::Seat seat;float leaned=0,turned=0;
            for(int i=0;i<240;++i){
                const bool blade=i>=30 && i<150;const float x=blade?std::min(1.f,float(i-30)/6):0;
                const auto torso=posed(r.ground,120*x,{1,0,.2f},35*x);auto is=r.go(torso,blade?Heading::with:Heading::hold);
                if(const auto held=seat.apply(r.now,look(20,50*x),r.ground,is,7,amount,blade?steady::Doer::own:steady::Doer::none,true,r.lock.share())) is=*held;
                leaned=std::max(leaned,pitchlock::lean(is,r.ground)/degree);turned=std::max(turned,std::abs(yawOf(is)-20));
            }
            CHECK(leaned<.05f && (amount==steady::Amount::off?turned>110:amount==steady::Amount::medium?turned>15 && turned<25:turned<6));
        }
    }
    for(const int m:{5000,5100,5200,5303,5404,5602,6000,6033,6100,7010,105200,105401}) CHECK(pitchlock::struck(m));
    for(const int m:{-1,0,10,92,4200,8000,10000,20110,22530,22710,25200,26801,26830,30030,40200,122710,126801,200030}) CHECK(!pitchlock::struck(m));
    // The place, while the AC is struck: the torso drops by 2 m within 0.15 s, is thrown about, and is up again after 1.6 s. The AC flies on at 90 m/s and turns.
    float shaken=0,calm=0;
    for(const int hertz:{72,90,144}){
        pitchlock::Sway sway,none;XrTime t=1000;Vec lastEye{},lastSeat{};float worst=0,torsoWorst=0,rest=0,most_=0;
        for(int i=0;i<5*hertz;++i){
            const float s=float(i)/float(hertz),in=std::clamp((s-1)/.15f,0.f,1.f),out=std::clamp((s-2.6f)/.4f,0.f,1.f),x=in*(1-out);
            auto ground=look(40*s,0,{90*s*units,0,0});
            const Vec eye{(.5f*std::sin(9*s)*x)*units,(9.4f-2*x)*units,-1.2f*x*units};
            const Vec at=plus(ground.position,plus(plus(scale(ground.right,eye.x),scale(ground.up,eye.y)),scale(ground.forward,eye.z)));
            const bool struck=s>=1 && s<2.9f;
            const Vec add=sway.apply(t+=1000000000/hertz,at,ground,7,struck?pitchlock::Sway::kStruck:0.f,units),nothing=none.apply(t,at,ground,7,0,units);
            CHECK(nothing.x==0 && nothing.y==0 && nothing.z==0);
            const Vec d=plus(minus(at,ground.position),add),seat{dot(d,ground.right),dot(d,ground.up),dot(d,ground.forward)};
            if(s<1) CHECK(add.x==0 && add.y==0 && add.z==0);
            if(i){worst=std::max(worst,apart(seat,lastSeat)*float(hertz)/units);torsoWorst=std::max(torsoWorst,apart(eye,lastEye)*float(hertz)/units);}
            most_=std::max(most_,apart(add,{})/units);rest=apart(add,{});lastEye=eye;lastSeat=seat;
        }
        CHECK(torsoWorst>14 && worst<3.f && rest==0 && most_<pitchlock::Sway::kMost);
        shaken=torsoWorst;calm=std::max(calm,worst);
    }
    // The blow is known one frame late: the seat does not take over the speed of the throw.
    {
        pitchlock::Sway sway;XrTime t=1000;const auto ground=look(0,0,{});float gone=0;
        for(int i=0;i<60;++i){const float y=9.4f-std::min(2.f,.17f*float(std::max(0,i-20)));const Vec add=sway.apply(t+=11111111,{0,y*units,0},ground,7,i<22?0.f:pitchlock::Sway::kStruck,units);if(i==30) gone=9.23f-(y+add.y/units);}
        CHECK(gone>.05f && gone<.25f);
    }
    // Shot down: it sinks all the way, 4.7 m, and is there within two seconds. Never further than kMost beside the torso.
    {
        pitchlock::Sway sway;XrTime t=1000;const auto ground=look(0,0,{});float there=0,most_=0,fastest=0,last=9.4f;
        for(int i=0;i<360;++i){
            const float s=float(i)/90,y=9.4f-4.7f*std::clamp((s-.5f)/.5f,0.f,1.f);
            const Vec add=sway.apply(t+=11111111,{0,y*units,0},ground,7,s<.5f?0.f:pitchlock::Sway::kDown,units);
            const float is=y+add.y/units;most_=std::max(most_,add.y/units);fastest=std::max(fastest,(last-is)*90);last=is;
            if(!there && is<4.75f) there=s;
        }
        CHECK(there>1 && there<2.6f && most_<=pitchlock::Sway::kMost+1e-3f && fastest<7.5f);
    }
    // A pause, another AC, no number: nothing is kept.
    {
        const auto after=[](XrTime dt,uint64_t source,Vec eye){pitchlock::Sway s;const auto g=look(0,0,{});(void)s.apply(1000,{0,9,0},g,7,1.5f,units);(void)s.apply(1000+11111111,{0,7,0},g,7,1.5f,units);return apart(s.apply(1000+11111111+dt,eye,g,source,1.5f,units),{});};
        CHECK(after(11111111,7,{0,7,0})>1 && after(200000000,7,{0,7,0})==0 && after(11111111,8,{0,7,0})==0 && after(11111111,7,{std::nanf(""),0,0})==0);
    }
    // STB in the AC's own boosts (116): which they are, never the kick, a walk, a jump, a landing, a hit.
    for(const int m:{22700,22710,22713,122710,26800,26801,26820,26841,26850,126801}) CHECK(pitchlock::rush(0,m));
    // The numbers of a jump (171), and what is none: standing, walking, driving, the ends of both, a blade, a hit on the ground.
    for(const int m:{22900,22910,22911,122034,123034,100002,100012,120050,122210,4200,4210,4220,4241,25030,25200,25203}) CHECK(pitchlock::leap(0,m,-1));
    for(const int k:{4,5,6,7,8}) CHECK(pitchlock::leap(k,-1,-1));
    for(const int m:{-1,0,10,92,4199,5200,10000,20013,20110,22210,22800,24010,25011,25100,26800,26820,30030}) for(const int k:{0,1,2,3,9,14}) CHECK(!pitchlock::leap(k,m,m));
    // The crouch: the game's table says nothing of its states, only what plays tells it. Standing, walking, the getting up and lying there, of which the table says nothing either, are none.
    for(const int m:{22900,22901,22910}) CHECK(pitchlock::leap(0,-1,m));
    for(const int m:{-1,0,10,20110,22800,23000,25200,10000,10001}) CHECK(!pitchlock::leap(0,-1,m));
    for(const int k:{9,103,127,130,134,139,140}) CHECK(pitchlock::rush(k,-1) && !pitchlock::rush(k,26830) && !pitchlock::rush(k,126830));
    for(const int m:{-1,0,92,10000,20100,20200,22800,22900,24000,25200,26860,26830,30030,39000,5300}) CHECK(!pitchlock::rush(0,m) && !pitchlock::rush(2,m) && !pitchlock::rush(4,m));
    // STB in what the foe does (143): how softly the place goes, softer with every step, never softer than under the lock.
    {
        using steady::Amount;
        const Amount all[]={Amount::low,Amount::medium,Amount::high};
        for(int i=0;i<3;++i) CHECK(pitchlock::hits(all[i])>=pitchlock::Sway::kStruck && pitchlock::rushes(all[i])>pitchlock::hits(all[i]) && (!i || (pitchlock::hits(all[i])<pitchlock::hits(all[i-1]) && pitchlock::rushes(all[i])<pitchlock::rushes(all[i-1]))));
        CHECK(pitchlock::hits(Amount::off)==0 && pitchlock::rushes(Amount::off)==0 && pitchlock::rushes(Amount::medium)==5 && pitchlock::rushes(Amount::high)==2.5f);
        // Down, until it stands: the motion of getting up counts only right after it has lain there. The same one ends a jump.
        pitchlock::Down d;
        CHECK(!d.apply(false,25200) && !d.apply(false,{}) && d.apply(true,10001) && d.apply(true,{}) && d.apply(false,25200) && d.apply(false,25200) && !d.apply(false,0) && !d.apply(false,25200));
        CHECK(d.apply(true,10000) && !d.apply(false,{}) && !d.apply(false,25200));
        CHECK(d.apply(true,10000));d.reset();CHECK(!d.apply(false,25200));
    }
    // The locked seat is known with the lever up as well, for the seat that lies there under STB: the same, in every frame, whether it is up or down.
    {
        Run on,open;const auto axesOf=[](const Camera& c){return Camera{c.right,c.up,c.forward,{}};};
        CHECK(!open.lock.level(open.ground));
        for(int i=0;i<900;++i){
            const float t=float(i)/90;on.ground=open.ground=look(20+15*std::sin(t),0);
            const auto torso=posed(on.ground,60*std::sin(1.3f*t),{1,0,.3f},40*std::sin(t));
            const auto h=t<3?Heading::hold:t<7?Heading::slow:t<8?Heading::with:Heading::hold;
            const auto locked=on.go(torso,h),is=open.go(torso,torso,h,false);
            CHECK(open.plain && from(is,torso)==0);
            const auto a=on.lock.level(on.ground),b=open.lock.level(open.ground);
            CHECK(a && b && from(*a,axesOf(locked))<.05f && from(*a,*b)<.001f && std::abs(b->right.y)<1e-5f && std::abs(b->forward.y)<1e-5f);
        }
    }
    // A quick boost: 2.2 m on and 1.9 m down within 0.25 s, back within 0.5 s; then an assault boost that stays 2 m on. The seat goes at a part of it, and gets there.
    float quick[3]{};
    for(int at=0;at<3;++at){
        const float omega[]={0,pitchlock::rushes(steady::Amount::medium),pitchlock::rushes(steady::Amount::high)};
        pitchlock::Sway sway;XrTime t=1000;const auto ground=look(0,0,{});float last=0,far_=0,end=0;
        for(int i=0;i<900;++i){
            const float s=float(i)/90-1,x=s<0?0:s<.25f?pitchlock::smooth(s/.25f):s<.75f?1-pitchlock::smooth((s-.25f)/.5f):0,on=s<3?0:pitchlock::smooth(std::min(1.f,(s-3)/.3f));
            const Vec eye{0,(9.4f-1.9f*x)*units,(2.2f*x+2*on)*units};
            const Vec add=sway.apply(t+=11111111,eye,ground,7,(s>=0 && s<.73f) || s>=3?omega[at]:0.f,units);
            const float is=(eye.z+add.z)/units;if(i) quick[at]=std::max(quick[at],std::abs(is-last)*90);last=is;far_=std::max(far_,apart(add,{})/units);end=is;
        }
        CHECK(std::abs(end-2)<.01f && far_<2.8f);
    }
    CHECK(quick[0]>12 && quick[1]<5 && quick[2]<3 && quick[2]<quick[1]);
    // What the head goes by (head_follow.hpp): the place of the seat beside the torso in the next frame, told from this one and from where the torso goes. Within the
    // boost and while the spring grows stiff after it. Without the spring, nothing.
    {
        pitchlock::Sway sway;XrTime t=1000;const auto ground=look(0,0,{});Vec was{},eyeWas{};float told=0,old=0;unsigned idle=0;
        for(int i=0;i<600;++i){
            const float s=float(i)/90-1,x=s<0?0:s<.12f?pitchlock::smooth(s/.12f):s<1.5f?1:s<1.7f?1-pitchlock::smooth((s-1.5f)/.2f):0;
            const Vec eye{0,(9.4f-2*x)*units,2.5f*x*units};
            const auto loose=sway.loose();const Vec guess=plus(was,loose.on(minus(eye,eyeWas),1/90.f));
            const Vec add=sway.apply(t+=11111111,eye,ground,7,s>=-.5f && s<1.8f?pitchlock::rushes(steady::Amount::medium):0.f,units);
            if(loose.stiff>0){told=std::max(told,apart(guess,add)/units);old=std::max(old,apart(was,add)/units);} else{++idle;CHECK(apart(guess,was)==0);}
            was=add;eyeWas=eye;
        }
        CHECK(told<.02f && old>.35f && idle>40);
        std::printf("the seat beside the torso, one frame ahead: %.1f cm off, %.0f cm without the spring\n",told*100,old*100);
    }
    std::printf("quick boost: the torso %.1f m/s, the seat %.1f with STB small and %.1f with large\n",quick[0],quick[1],quick[2]);
    // Shot down with PITCH LOCK on (191): the parts as camera.cpp has them together, in a fall as recorded on 2026-12-26 (seconds; the lean ahead and to the right; the side heading, degrees).
    // The torso takes up to 45 degrees in one frame of it, lies there at 64, and gets up. The cockpit goes along to 20 and no further, the view not at all.
    {
        struct Key{float t,ahead,right,side;};
        static constexpr Key keys[]={{0,-11.9f,12.1f,-27.3f},{.1f,-1.7f,15.8f,28.7f},{.2f,-15.4f,26.5f,58.5f},{.3f,-19.1f,24.9f,59.7f},{.5f,-25.3f,16,46.7f},{.8f,-22.4f,3.2f,18.9f},{1.2f,25.1f,15,-16.9f},
                                     {2,33.4f,19.5f,-24.9f},{3,20.9f,35.1f,-24.2f},{3.98f,53.4f,53.5f,-29.1f},{4,54.8f,54.8f,-29.3f}};
        const auto leaning=[](const Camera& ground,float ahead,float right,float side){
            const Camera c=swung(ground,{0,1,0},side);const Vec to=plus(plus(ground.up,scale(c.forward,std::tan(ahead*degree))),scale(c.right,std::tan(right*degree)));
            const Vec u=scale(to,1/std::sqrt(dot(to,to))),n=cross(ground.up,u);const float k=1/(1+dot(ground.up,u)),d=dot(ground.up,u);
            const auto over=[&](Vec v){return plus(plus(scale(v,d),cross(n,v)),scale(n,dot(n,v)*k));};
            return Camera{over(c.right),over(c.up),over(c.forward),c.position};
        };
        const auto fell=[&](const Camera& ground,float t,float share){
            size_t k=1;while(k+1<std::size(keys) && t>keys[k].t) ++k;
            const Key &a=keys[k-1],&b=keys[k];const float x=std::clamp((t-a.t)/(b.t-a.t),0.f,1.f);
            return leaning(ground,(a.ahead+(b.ahead-a.ahead)*x)*share,(a.right+(b.right-a.right)*x)*share,a.side+(b.side-a.side)*x);
        };
        struct Scene{                                       // seconds since the fall
            float restart=1e9f,stands=1e9f,hit=1e9f,again=1e9f,off=-1,on=-1;bool lock=true;float share=1;     // share: of the lean, for legs that do not go down so far
        };
        struct Got{float lean{},torso{},view{},aside{},heading{};bool plain{},lies{};};
        const auto play=[&](steady::Amount stb,float hertz,const Scene& s,float until,auto each,bool part=true){
            pitchlock::Lock lock;pitchlock::Fallen fallen;pitchlock::Down downs;pitchlock::Wreck wreck;steady::Seat seat;XrTime now=1000;const Camera ground=look(20);
            std::optional<Camera> was;const float dt=1/hertz;
            for(int i=0;;++i){
                const float t=float(i)*dt-1;if(t>until) return;
                now+=XrTime(1e9f*dt);
                const float fall=t>=s.again?t-s.again:t;const bool second=t>=s.again;
                const bool hit=t>=s.hit && t<s.hit+.6f,rises=!second && t>=s.stands && t<s.stands+1.4f;
                const int motion=t<0 || (!second && t>=s.stands+1.4f)?10:hit?5000:rises?25200:fall<4.6f?10000:10001;const bool felled=motion>=10000 && motion<12000;
                Camera torso=t<0 || motion==10?ground:hit?leaning(ground,-20,30,70):fell(ground,rises?4:fall,s.share);
                if(rises){const float x=(t-s.stands)/1.4f;torso=leaning(ground,54.8f*(1-x),54.8f*(1-x),-29.3f*(1-x));}
                const bool level=s.lock && !(t>=s.off && t<s.on),lies=downs.apply(felled,motion),on=stb!=steady::Amount::off;
                wreck.step(now,7,felled,motion,part && level);
                auto doer=felled || motion==5000?steady::Doer::foe:steady::Doer::none;
                if(on){if(lies) doer=steady::Doer::down;else if(motion==5000) doer=steady::Doer::struck;}
                if(wreck.lies()) doer=steady::Doer::down;
                const auto h=fallen.apply(now,felled,t<0 || t>=s.restart);
                (void)lock.apply(now,ground,wreck.seen(torso),torso,7,h?*h:Heading::hold,false);
                const auto held=seat.apply(now,look(35,-10),ground,torso,7,wreck.lies()?steady::Amount::high:stb,doer,true,0,wreck.seat(lock.level(ground),torso,ground),steady::kSwift,steady::upright(torso,ground,0));
                const Camera is=held?*held:torso;
                // What the eyes look along: the seat without its lean (viewlevel::lean), level by itself.
                const auto upright=[&](const Camera& c){const Vec n=cross(c.up,ground.up);const float d=dot(c.up,ground.up);const auto o=[&](Vec v){return plus(plus(scale(v,d),cross(n,v)),scale(n,dot(n,v)/(1+d)));};return Camera{o(c.right),o(c.up),o(c.forward),c.position};};
                const Camera view=level?upright(is):is;
                Got g;g.lean=pitchlock::lean(is,ground)/degree;g.torso=pitchlock::lean(torso,ground)/degree;g.aside=std::acos(std::clamp(dot(is.up,torso.up),-1.f,1.f))/degree;g.view=pitchlock::lean(view,ground)/degree;
                g.heading=std::abs(std::remainder(yawOf(view)-yawOf(*lock.level(ground)),360.f));g.plain=!held;g.lies=wreck.lies();
                if(!each(t,g,is,was?from(*was,is):0.f,view)) return;
                was=is;
            }
        };
        using steady::Amount;const Amount all[]={Amount::off,Amount::low,Amount::medium,Amount::high};
        float quickest=0,turns=0,jerk=0;
        for(const Amount stb:all) for(const float hertz:{72.f,90.f,144.f}) for(const float share:{1.f,.2f}){
            // The whole of a shutdown, with every step of STB the same: the view is level and looks where it did before 191; the cockpit leans the way the torso does, by 20 degrees at most, and
            // where the torso leans less just as that does; at 20 for as long as the AC lies there, the restart (20 s) too, and up again together with it.
            Scene s;s.restart=20;s.stands=21;s.share=share;
            float worst=0,swing=0,before=1e9f,wasStep=0,bends=0;bool ok=true;
            play(stb,hertz,s,25,[&](float t,const Got& g,const Camera&,float step,const Camera& view){
                ok&=g.view<.02f && g.lies==(t>=0 && t<s.stands+1.4f) || std::abs(t-s.stands-1.4f)<.03f;
                if(t>=0) ok&=g.lean<20.6f;
                if(t>1 && t<20) ok&=g.heading<.1f;
                if(t>5 && t<21) ok&=std::abs(g.lean-std::min(g.torso,20.f))<.05f && std::abs(g.aside-std::max(0.f,g.torso-20))<.1f;
                if(t>21.05f && t<22.4f) ok&=g.lean<std::min(20.1f,g.torso+9);
                if(t>24.5f) ok&=g.plain && g.lean<.01f;
                if(t>-.5f){worst=std::max(worst,step*hertz);bends=std::max(bends,std::abs(step*hertz-wasStep));wasStep=step*hertz;}
                const float yaw=yawOf(view);if(before<1e8f && t<20) swing=std::max(swing,std::abs(std::remainder(yaw-before,360.f))*hertz);
                before=yaw;return ok;
            });
            CHECK(ok);quickest=std::max(quickest,worst);turns=std::max(turns,swing);jerk=std::max(jerk,bends*hertz/90);
        }
        std::printf("shot down with PITCH LOCK: the cockpit turns at %.0f deg/s at most (%.0f more or less from one frame to the next), the view to the side at %.0f\n",quickest,jerk,turns);
        CHECK(quickest<140 && turns<60);
        for(const Amount stb:all){
            // Hit as it lies there, before the restart and in it: the pose breaks for .6 s and the torso swings; the cockpit waits. No to and fro.
            bool ok=true;Scene s;s.hit=9;play(stb,90,s,14,[&](float t,const Got& g,const Camera&,float step,const Camera&){if(t>7) ok&=std::abs(g.lean-20)<.05f && step<.05f && g.lies;return ok;});CHECK(ok);
            // Shot down anew as it gets up: it leans again.
            s={};s.restart=19;s.stands=19.5f;s.again=20;play(stb,90,s,30,[&](float t,const Got& g,const Camera&,float step,const Camera&){if(t>5) ok&=step<1.5f && g.lean<20.6f && g.lies;if(t>25) ok&=std::abs(g.lean-20)<.05f;return ok;});CHECK(ok);
            // The lever as it lies there: off, as without all this, and on again.
            s={};s.off=8;s.on=10;play(stb,90,s,13,[&](float t,const Got& g,const Camera&,float step,const Camera&){if(t>7) ok&=step<4;if(t>9.6f && t<10) ok&=stb==Amount::high?g.lean<.05f:stb==Amount::off?g.plain:g.lean>5;if(t>12) ok&=std::abs(g.lean-20)<.3f && g.view<.02f;return ok;});CHECK(ok);
        }
        // Off, nothing is touched, to the last bit.
        for(const Amount stb:all){
            Scene s;s.restart=18;s.stands=19;s.lock=false;std::vector<Camera> plain;size_t k=0;bool same=true;
            play(stb,90,s,22,[&](float,const Got&,const Camera& c,float,const Camera&){plain.push_back(c);return true;},false);
            play(stb,90,s,22,[&](float,const Got& g,const Camera& c,float,const Camera&){same&=k<plain.size() && !std::memcmp(&c,&plain[k],sizeof c) && !g.lies;++k;return same;});
            CHECK(same && k==plain.size());
        }
        // Upside down on the way, an AC on a slope, broken axes, a gap: always a seat, and never one that is no camera.
        {
            pitchlock::Wreck w;XrTime now=1000;Camera last=look(0);float pace=0;
            for(int i=0;i<400;++i){
                w.step(now+=11111111,7,true,10000,true);
                const auto is=w.seat(look(0),swung(look(0),{1,0,0},float(i)),look(0));CHECK(is && is->usable());if(i) pace=std::max(pace,std::abs(pitchlock::lean(*is,look(0))-pitchlock::lean(last,look(0)))/degree);last=*is;CHECK(pitchlock::lean(*is,look(0))/degree<20.6f);
            }
            CHECK(pace<4 && w.lies());
            CHECK(!w.seat({},look(0),look(0)));Camera broken=look(0);broken.up={};CHECK(w.seat(look(0),broken,look(0))->usable());
            w.step(now+=3000000000ll,7,true,10001,true);CHECK(from(*w.seat(look(0),swung(look(0),{1,0,0},60),look(0)),swung(look(0),{1,0,0},20))<.1f);          // back from somewhere else: there at once
            w.step(now+=3000000000ll,7,true,10001,true);CHECK(from(*w.seat(look(0),swung(look(0),{1,0,.3f},12),look(0)),swung(look(0),{1,0,.3f},12))<.1f);
        }
    }
    // For the log.
    {
        pitchlock::Watch w;w.add(.001f,.75f,1.2f,.5f,.1f);w.add(0,.1f,0,.2f,.3f);w.add(std::nanf(""),9,9,9,9);w.add(0,0,0,0,std::nanf(""));
        CHECK(w.frames==2 && std::abs(w.shown-17.19f)<.01f && std::abs(w.torso-42.97f)<.01f && std::abs(w.seat-.0573f)<.001f && w.beside==1.2f && std::abs(w.turn-28.65f)<.01f);
    }
    // How fast the seat is shown to turn: over 180 degrees as well; nothing for a tilt, in the first frame, after a gap, in another scene, for the same moment twice.
    {
        constexpr XrTime step=11111111;
        const auto facing=[](float yaw,float pitch){return look(yaw,pitch,{});};
        pitchlock::Facing f;XrTime t=1000;
        const auto speed=[&](XrTime dt,float yaw,float pitch,uint64_t source=7){return f.apply(t+=dt,facing(yaw,pitch),source)/degree;};
        CHECK(speed(0,40,0)==0 && std::abs(speed(step,41,0)-90)<.1f && std::abs(speed(step,39,0)-180)<.1f && speed(step,39,30)<.1f);
        CHECK(speed(200000000,120,0)==0 && std::abs(speed(step,121,0)-90)<.1f && speed(step,60,0,8)==0 && speed(0,80,0,8)==0);
        CHECK(speed(200000000,179,0,8)==0 && std::abs(speed(step,-179,0,8)-180)<.1f);
    }
    std::printf("the AC comes round at once: the torso takes %.1f degrees a frame, the seat %.1f at most\n",free_,jump);
    std::printf("pitch_lock ok: the seat leans by %.4f degrees at most; struck, the torso goes at %.1f m/s and the seat at %.1f\n",most,shaken,calm);
}
