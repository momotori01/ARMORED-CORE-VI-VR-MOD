#include "arm_trace_controls.hpp"
#include "arm_trace_wire.hpp"
#include "switch_pulse.hpp"
#include "ac6_arms.hpp"
#include <cstdio>
#include <cstdlib>
#include <random>

namespace {
using namespace ac6;
namespace at=ac6::armtrace;
using at::Time;
using at::Angles;
using at::Frame;
using at::Trace;
using at::Link;
constexpr Time ms=1'000'000,base=50'000'000'000'000;
// Test fixtures, not a claim about the limits of any stock AC arm.
constexpr at::Rigs rigs{{
    {1,{-.45f,-1.f,-1.f,0},{.8f,.6f,.9f,1.5f},{}},
    {2,{-.85f,-.7f,-.6f,0},{.55f,1.f,.7f,1.f},{}}
}};
#define CHECK(expr) do {if(!(expr)){std::fprintf(stderr,"arm_trace:%d %s\n",__LINE__,#expr);std::exit(1);}} while(false)
float travel(Angles a,Angles b){
    float sum=0;
    for(unsigned i=0;i<4;++i) sum+=std::abs(a[i]-b[i]);
    return sum;
}
void motion(){
    for(int hz:{30,60,72,90,120,144,240,360}){
        Trace trace;
        Frame last{};
        Time previous=base;
        Trace::Targets goals{Angles{2,-2,2,2},Angles{-2,2,-2,2}};
        for(int i=0;i<=hz*6;++i){
            Time now=base+Time(i)*1'000'000'000/hz;
            auto f=trace.update(now,now<base+200*ms?at::left:at::both,rigs,goals);
            CHECK(f.noncombat());
            CHECK(bool(f.driven&1)==(now>=base+at::delay));
            Time startRight=base+Time((hz+4)/5)*1'000'000'000/hz;
            CHECK(bool(f.driven&2)==(now>=startRight+at::delay));
            for(unsigned k=0;k<2;++k){
                CHECK(travel(f.arm[k],last.arm[k])<=at::speed*float(now-previous)*1.e-9f+.000001f);
                for(unsigned j=0;j<4;++j)
                    CHECK(f.arm[k][j]>=rigs[k].low[j] && f.arm[k][j]<=rigs[k].high[j]);
            }
            CHECK(trace.update(now,f.enabled,rigs,goals).arm==f.arm);
            previous=now;
            last=f;
        }
        CHECK(travel(last.arm[0],{.8f,-1,.9f,1.5f})<.025f);
        CHECK(travel(last.arm[1],{-.85f,1,-.6f,1})<.025f);
    }
    // A hand in even motion: the arm is 0.3 s behind it in all, with the frame or so the game needs to draw it.
    for(int hz:{60,72,90,120}){
        Trace even;
        constexpr float rate=.5f;
        float behind=0;
        for(int i=0;i<=hz*2;++i){
            const float hand=-.4f+rate*float(i)/float(hz);
            const Trace::Targets goal{Angles{hand,0,0,0},{}};
            const auto f=even.update(base+Time(i)*1'000'000'000/hz,at::left,rigs,goal);
            if(i==hz*2) behind=(hand-f.arm[0][0])/rate;
        }
        std::printf("%d Hz: %.3f s behind\n",hz,behind);
        CHECK(behind>.26f && behind+1.f/float(hz)<.315f);
    }
    Trace trace;
    Trace::Targets goal{Angles{},Angles{}};
    Frame f;
    for(int i=0;i<160;++i){
        constexpr int moves=90-int(at::delay/(10*ms));
        (*goal[0])[0]=i<moves?(i%2?.003f:-.003f):.07f;
        f=trace.update(base+i*10*ms,3,rigs,goal);
        if(i<90) CHECK(f.arm[0][0]==0);
        if(i==90) CHECK(f.arm[0][0]>0 && f.arm[0][0]<.012f);
        CHECK(f.arm[1][0]==0);
    }
    CHECK(f.arm[0][0]>.06f);
    CHECK(trace.update(base+1600*ms,2,rigs,goal).driven==2);
    CHECK(trace.update(base+1610*ms,3,rigs,goal).driven==2);
    goal[1].reset();
    f=trace.update(base+1620*ms,3,rigs,goal);
    CHECK(!f.driven && f.noncombat());
    goal[1]=Angles{};
    for(int i=163;i<200;++i) f=trace.update(base+i*10*ms,3,rigs,goal);
    CHECK(f.driven==3);
    auto changed=rigs;
    ++changed[0].binding;
    CHECK(trace.update(base+2000*ms,3,changed,goal).driven==2);
    changed[1].low[1]=2;
    CHECK(!trace.update(base+2010*ms,3,changed,goal).driven);
    CHECK(!trace.update(base+2300*ms,3,rigs,goal).driven);
    CHECK(!trace.update(base+2200*ms,3,rigs,goal).driven);
    (*goal[1])[2]=NAN;
    for(int i=221;i<=265;++i) f=trace.update(base+i*10*ms,3,rigs,goal);
    CHECK(f.driven==1 && !trace.update(base+2660*ms,0,rigs,goal).noncombat());
}

// 118: the AC's arm keeps up with a pilot's, with weight, and without trembling. The limits are those of a real AC's arm.
void hands(){
    const auto degrees=[](float v){return v*at::pi/180;};
    const at::Rig ac{7,ac6::arms::kLow,ac6::arms::kHigh,ac6::arms::degrees(10,-10,0,25),&ac6::arms::stockLike};
    const Angles down=ac.current,up=ac6::arms::degrees(20,90,-30,75);
    const float way=travel(down,up);
    // Raised within `seconds`: how long after the hand the arm starts (10 %) and arrives (95 %).
    struct Late {float start,end,past,jerk,fastest,own;};
    const auto raise=[&](float seconds,int hz){
        Trace trace;
        float hand10=0,hand95=0,arm10=0,arm95=0;
        Late late{};
        Angles was=down,wasRate{},handWas=down,handRate{};
        for(int i=0;i<hz*5;++i){
            const float t=float(i)/float(hz),u=std::clamp((t-1)/seconds,0.f,1.f),s=u*u*u*(10-15*u+6*u*u);
            Angles hand{};
            for(unsigned j=0;j<4;++j) hand[j]=down[j]+(up[j]-down[j])*s;
            Angles go{};
            for(unsigned j=0;j<4;++j) go[j]=(hand[j]-handWas[j])*float(hz);
            late.own=std::max(late.own,travel(go,handRate)*float(hz));
            handWas=hand;handRate=go;
            const auto f=trace.update(base+Time(i)*1'000'000'000/hz,at::left,{ac,{}},{hand,{}});
            if(!f.driven) continue;
            const float done=travel(f.arm[0],down)/way;
            if(!hand10 && s>=.1f) hand10=t;
            if(!hand95 && s>=.95f) hand95=t;
            if(!arm10 && done>=.1f) arm10=t;
            if(!arm95 && done>=.95f) arm95=t;
            Angles rate{};
            for(unsigned j=0;j<4;++j) rate[j]=(f.arm[0][j]-was[j])*float(hz);
            late.fastest=std::max(late.fastest,travel(rate,{}));
            late.jerk=std::max(late.jerk,travel(rate,wasRate)*float(hz));
            for(unsigned j=0;j<4;++j) late.past=std::max(late.past,(f.arm[0][j]-up[j])*(up[j]>down[j]?1.f:-1.f));
            was=f.arm[0];wasRate=rate;
        }
        late.start=arm10-hand10;late.end=arm95-hand95;
        return late;
    };
    for(int hz:{72,90,120,144}) for(float seconds:{.3f,.5f,.8f,1.2f,2.f}){
        const auto l=raise(seconds,hz);
        if(hz==90) std::printf("hand %.0f deg in %.1f s: the arm starts %.2f s and arrives %.2f s behind it, up to %.0f deg/s, %.0f deg/s in a frame (the hand %.0f)\n",
                               way*180/at::pi,seconds,l.start,l.end,l.fastest*180/at::pi,l.jerk/hz*180/at::pi,l.own/hz*180/at::pi);
        CHECK(l.start>.2f && l.start<.32f);
        CHECK(l.end>.2f && l.end<(seconds<.4f?.6f:seconds<.7f?.48f:.35f));
        CHECK(l.past<degrees(.05f));                      // never past the hand's end
        CHECK(l.fastest<=at::speed*1.001f);
        CHECK(l.jerk<at::speed/.05f);                      // weight: from rest to its full speed it takes 0.05 s at least
    }
    // Only the sudden swing is held back.
    CHECK(raise(.3f,90).fastest>at::speed*.9f);
    // A still hand as the tracking sees it, 0.5 degrees of noise on every joint: the arm all but rests.
    std::mt19937 chance(118);
    std::normal_distribution<float> noise(0,degrees(.5f));
    for(int hz:{72,90,144}){
        Trace trace;
        Angles was{},mean{};
        float moves=0;
        int count=0;
        for(int i=0;i<hz*20;++i){
            Angles hand=ac6::arms::degrees(20,40,-10,60);
            for(float& v:hand) v+=noise(chance);
            const auto f=trace.update(base+Time(i)*1'000'000'000/hz,at::left,{ac,{}},{hand,{}});
            if(i>hz*2){
                for(unsigned j=0;j<4;++j){const float d=f.arm[0][j]-was[j];moves+=d*d;}
                ++count;
            }
            was=f.arm[0];
        }
        const float trembling=std::sqrt(moves/float(count*4))*float(hz)*180/at::pi;
        std::printf("%d Hz: a still hand moves the arm by %.1f deg/s\n",hz,trembling);
        CHECK(trembling>.1f && trembling<4.5f);
    }
    // Hands anywhere, also where no AC's arm goes: every pose on the way is inside the limits, and as good as inside what the
    // four joints allow each other (the armour of the shoulder).
    std::uniform_real_distribution<float> any(-1,1);
    Trace trace;
    float outside=0,fastest=0,jerk=0;
    Angles was=down,wasRate{};
    Angles hand=down,to=down,from=down;
    for(int i=0;i<90*600;++i){
        const int step=i%36;                              // a new place every 0.4 s
        if(!step){from=to;to={any(chance)*1.6f,any(chance)*2.4f,any(chance)*1.4f,1.4f+any(chance)*1.4f};}
        const float u=float(step+1)/36,s=u*u*u*(10-15*u+6*u*u);
        for(unsigned j=0;j<4;++j) hand[j]=from[j]+(to[j]-from[j])*s;
        const auto f=trace.update(base+Time(i)*1'000'000'000/90,at::left,{ac,{}},{hand,{}});
        if(!f.driven) continue;
        for(unsigned j=0;j<4;++j) CHECK(f.arm[0][j]>=ac.low[j] && f.arm[0][j]<=ac.high[j]);
        const auto good=ac6::arms::stockLike(f.arm[0]);
        for(unsigned j=0;j<4;++j) outside=std::max(outside,std::abs(good[j]-f.arm[0][j]));
        Angles rate{};
        for(unsigned j=0;j<4;++j) rate[j]=(f.arm[0][j]-was[j])*90;
        if(i>90){fastest=std::max(fastest,travel(rate,{}));jerk=std::max(jerk,travel(rate,wasRate));}
        was=f.arm[0];wasRate=rate;
    }
    std::printf("wild hands: at most %.1f deg outside of what the stock poses allow, %.0f deg/s, %.0f deg/s in a frame\n",outside*180/at::pi,
                fastest*180/at::pi,jerk*180/at::pi);
    CHECK(fastest<=at::speed*1.001f);
    CHECK(outside<degrees(12.f));
}

void pilotMotion(){
    Pair pair{};
    Pilot pilot{};
    GlovePose gloves[2]{};
    Trace trace;
    for(int i=0;i<2;++i){
        gloves[i].visible=true;
        gloves[i].basis.position={i?.35f:-.35f,.74f,.17f};
    }
    pilot.update(pair,gloves);
    auto l=at::pilotAngles(pilot,0,{}),r=at::pilotAngles(pilot,1,{});
    CHECK(l && r && travel(*l,*r)<.001f);
    gloves[0].basis.position.y+=.38f;
    pilot.update(pair,gloves);
    auto raised=at::pilotAngles(pilot,0,{});
    CHECK(raised && travel(*raised,*l)>.3f);
    // The AC's arm points where the pilot's does, whatever the pilot's chest does under it: at rest, looking aside, leaning.
    {
        const Pair still=pair;
        for(int pose=0;pose<3;++pose){
            pair=still;
            for(auto& eye:pair.eye){
                if(pose==1){eye.cabin.right={std::cos(1.f),0,-std::sin(1.f)};eye.cabin.forward={std::sin(1.f),0,std::cos(1.f)};} // 57 degrees
                if(pose==2) eye.cabin.position.z+=.12f;
            }
            pilot.update(pair,gloves);
            for(unsigned side=0;side<2;++side){
                const float sign=side?1.f:-1.f;
                const unsigned j=2+side*5;
                const Vec elbow=pilot.bone[j].at({sign*.378035f,.283092f,-.084452f});
                const Vec fore=Pilot::unit(minus(pilot.bone[j+1].at({sign*.586532f,.065954f,-.074236f}),elbow),{});
                const auto a=at::pilotAngles(pilot,side,{});
                CHECK(a);
                const Vec off=minus(at::directions(*a).fore,{sign*fore.x,fore.y,fore.z});
                CHECK(dot(off,off)<4.e-6f);
            }
        }
        pair=still;
        pilot.update(pair,gloves);
    }
    // Near the panels the trunk leans towards the hand and its axes are not square: the arms go on all the same.
    {
        GlovePose near_[2]{};
        for(auto& g:near_) g.visible=true;
        unsigned leaning=0;
        for(float y=.55f;y<1.5f;y+=.05f) for(float z=.10f;z<.45f;z+=.05f) for(float x=.10f;x<.60f;x+=.05f){
            near_[0].basis.position={-x,y,z};
            near_[1].basis.position={.34f,1.45f,.10f};
            pilot.update(pair,near_);
            const auto& chest=pilot.bone[1];
            leaning+=std::abs(dot(Pilot::unit(chest.y,{}),Pilot::unit(chest.z,{})))>.002f;
            CHECK(at::pilotAngles(pilot,0,{}) && at::pilotAngles(pilot,1,{}));
        }
        CHECK(leaning>10);
        // Going past the panel and resting there, one hand or the other: neither arm of the AC falls back to the game's pose.
        for(unsigned by=0;by<2;++by){
            const at::Rigs wide{{{7,{-3,-3,-3,0},{3,3,3,3},{0,-.2f,0,1.1f}},{8,{-3,-3,-3,0},{3,3,3,3},{0,-.2f,0,1.1f}}}};
            Trace both;
            std::array<Angles,2> last{};
            float settled=0;
            for(int i=0;i<90*8;++i){
                const float way=i<90*5?.5f-.5f*std::cos(float(i)*.0698f):1.f; // up and down in 1 s, then at the panel
                const float side=by?1.f:-1.f;
                near_[by].basis.position={side*.30f,1.45f-.71f*way,.10f+.26f*way};
                near_[1-by].basis.position={-side*.34f,1.10f,.34f};
                pilot.update(pair,near_);
                const auto f=both.track(base+Time(i)*1'000'000'000/90,3,wide,pilot,near_);
                const bool on=Time(i)*1'000'000'000/90>=at::delay;
                CHECK(f.driven==(on?3u:0u));
                last=f.arm;
                // The other hand rests: its arm stays with it, whatever this one does.
                const float off=travel(f.arm[1-by],wide[1-by].current);
                if(i==90*2) settled=off;
                if(i>90*2) CHECK(off>.6f*settled);
            }
            CHECK(settled>.8f && travel(last[by],wide[by].current)>.4f);
        }
        pilot.bone[1].p.y=NAN;
        CHECK(!at::pilotAngles(pilot,0,{}));
        pilot.update(pair,gloves);
    }
    // The seat pitched up against the torso: the AC's arm points where the hand does in the view.
    for(float tilt:{-.785f,-.2f,.2f,.785f}) for(unsigned side=0;side<2;++side){
        const auto flat=at::pilotAngles(pilot,side,{}),up=at::pilotAngles(pilot,side,{},tilt);
        CHECK(flat && up);
        const auto a=at::directions(*flat),b=at::directions(*up);
        const float c=std::cos(tilt),s=std::sin(tilt);
        for(auto [seat,torso]:{std::pair{a.upper,b.upper},std::pair{a.fore,b.fore}}){
            const Vec want{seat.x,seat.y*c+seat.z*s,seat.z*c-seat.y*s};
            const Vec off=minus(want,torso);
            CHECK(dot(off,off)<4.e-6f);
        }
    }
    CHECK(travel(*at::pilotAngles(pilot,0,{},NAN),*at::pilotAngles(pilot,0,{}))<.001f);
    Frame f;
    for(int i=0;i<=70;++i) f=trace.track(base+i*10*ms,3,rigs,pilot,gloves);
    CHECK(f.driven==3 && travel(f.arm[0],{})>.1f);
    gloves[0].visible=false;
    CHECK(trace.track(base+710*ms,3,rigs,pilot,gloves).driven==2);
    pilot.bone[8].p.x=NAN;
    CHECK(!trace.track(base+720*ms,3,rigs,pilot,gloves).driven);
}

// The rest pose of a pilot and of an AC is a hanging arm. Swinging through
// straight down, or bending the elbow from straight, must not jump.
void hanging(){
    auto unit=[](Vec v){return scale(v,1/std::sqrt(dot(v,v)));};
    Angles last{};
    for(int i=-100;i<=100;++i){
        const float x=i*.004f;
        const at::Directions arm{unit({.3f*x,-1,x}),unit({.1f,.2f,1})};
        const auto a=at::anglesOf(arm,last);
        CHECK(a);
        if(i>-100) CHECK(travel(*a,last)<.03f);
        const auto again=at::directions(*a);
        CHECK(dot(again.upper,arm.upper)>.9999f && dot(again.fore,arm.fore)>.9999f);
        last=*a;
    }
    // Outward, forward, forearm turned inward, elbow bent: the signs of the four.
    CHECK(at::directions({1,0,0,0}).upper.x>.8f && at::directions({0,1,0,0}).upper.z>.8f);
    CHECK(at::directions({0,0,1,1.5f}).fore.x<-.8f && at::directions({0,0,0,1.5f}).fore.z>.99f);
    // A straight arm has no twist of its own: the last one stays.
    const auto straight=at::anglesOf({{0,-1,0},{0,-1,0}},{0,0,.4f,1});
    CHECK(straight && (*straight)[2]==.4f && (*straight)[3]<.01f);
    CHECK(!at::anglesOf({{0,-2,0},{0,-1,0}},{}) && !at::anglesOf({{NAN,-1,0},{0,-1,0}},{}));
}

void panelAndPad(){
    at::Panel panel;
    GlovePose poses[2]{};
    auto press=[&](unsigned k,float depth,bool live=true){
        auto& g=poses[1];
        g.visible=true;
        g.index=.15f;
        g.basis.position={};
        g.basis.position=minus(plus(panel.tip(k),scale(VoicePanel::out,depth)),Ignition::fingertip(g,1));
        panel.update(poses,.01f,live);
    };
    press(0,.003f);press(0,-.010f);
    CHECK(!panel.mask());
    for(unsigned k:{0u,1u,0u,1u}){
        auto prior=panel.mask();
        press(k,.05f);press(k,.005f);press(k,-.007f,false);press(k,-.010f);
        CHECK(panel.mask()==prior);
        press(k,.05f);press(k,.005f);press(k,-.007f);
        CHECK(panel.mask()==(prior^(1u<<k)));
        CHECK(panel.red(k)==bool(panel.mask()&(1u<<k)));
        for(int i=0;i<30;++i) panel.update(poses,.01f,true);
        CHECK(panel.mask()==(prior^(1u<<k)));
    }
    CHECK(!panel.mask());
    // A quick stab counts once, wherever the pictures catch the finger, up to 2 m/s, and also when it goes far past the face.
    for(float rate:{72.f,90.f}) for(float end:{-.012f,-.030f,-.045f}) for(float speed=.2f;speed<=2.01f;speed+=.1f) for(int phase=0;phase<8;++phase){
        const auto prior=panel.mask();
        const Vec from=panel.tip(1);      // the finger does not follow the rocker as it tips over
        const auto at_=[&](float z){
            auto& g=poses[1];
            g.basis.position={};
            g.basis.position=minus(plus(from,scale(VoicePanel::out,z)),Ignition::fingertip(g,1));
            panel.update(poses,1/rate,true);
        };
        at_(.12f);
        for(float z=.10f-speed/rate*float(phase)/8;z>end;z-=speed/rate) at_(z);
        at_(end);at_(end);
        for(float z=end;z<.10f;z+=speed/rate) at_(z);
        CHECK(panel.mask()==(prior^2u));
    }
    // From behind, and from the side at the depth of a push: nothing.
    {
        const auto prior=panel.mask();
        press(0,.12f);press(1,.12f);
        for(float z=-.05f;z<.05f;z+=.012f) press(0,z);
        press(0,.12f);
        for(float x=.05f;x>-.05f;x-=.006f){
            auto& g=poses[1];
            g.basis.position={};
            g.basis.position=minus(plus(plus(panel.tip(0),scale(VoicePanel::out,-.012f)),{x,0,0}),Ignition::fingertip(g,1));
            panel.update(poses,.01f,true);
        }
        CHECK(panel.mask()==prior);
        panel.reset();
        CHECK(!panel.mask());
    }
    Levers levers{};
    Buttons b[2]={{{.5f,-1.f},1,true,true,true},{{-.25f,1.f},1,true,true,true}};
    constexpr WORD keep=XINPUT_GAMEPAD_X|XINPUT_GAMEPAD_A|XINPUT_GAMEPAD_LEFT_THUMB|XINPUT_GAMEPAD_RIGHT_THUMB|XINPUT_GAMEPAD_Y; // Y: both sticks pressed
    constexpr WORD fire=XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_RIGHT_SHOULDER;
    CHECK(!at::pad(0,levers,b).wButtons);
    for(unsigned mode:{1u,2u,3u}){
        for(bool held:{false,true}){
            for(auto& side:levers.side){side.latched=held;side.axis={.7f,.2f};}
            auto p=at::pad(mode,levers,b);
            CHECK(p.wButtons==keep && !p.bLeftTrigger && !p.bRightTrigger);
            CHECK(p.sThumbLX==16384 && p.sThumbLY==-32767 && p.sThumbRX==-8192 && p.sThumbRY==32767);
            CHECK(at::pad(mode,levers,b,AuxSwitches::Scan).wButtons==XINPUT_GAMEPAD_DPAD_DOWN);
            CHECK(at::pad(mode,levers,b,AuxSwitches::LeftArm).wButtons==keep);
            CHECK(at::pad(mode,levers,b,AuxSwitches::None,true).wButtons==XINPUT_GAMEPAD_START);
        }
        at::WeaponGate guard;
        SwitchPulse overlay;
        XINPUT_STATE physical{};
        auto vr=at::pad(mode,levers,b);
        overlay.publish(&vr,1,true);
        auto raw=typeA(levers,b);
        CHECK((raw.wButtons&fire)==fire && raw.bLeftTrigger && raw.bRightTrigger);
        // A gamepad with every weapon held, beside hands that move: theirs, without a weapon.
        physical.Gamepad=raw;
        CHECK(overlay.read(physical,2,true) && !std::memcmp(&physical.Gamepad,&vr,sizeof(vr)));
        physical.Gamepad=raw;
        CHECK(guard.filter(mode,physical.Gamepad));
        CHECK((physical.Gamepad.wButtons&fire)==0 && (physical.Gamepad.wButtons&keep)==keep);
        CHECK(!physical.Gamepad.bLeftTrigger && !physical.Gamepad.bRightTrigger);
        auto held=raw;
        CHECK(guard.filter(0,held) && !held.bRightTrigger && !(held.wButtons&fire));
        XINPUT_GAMEPAD neutral{};
        CHECK(!guard.filter(0,neutral));
        CHECK(!guard.filter(0,raw) && raw.bRightTrigger && (raw.wButtons&fire)==fire);
    }
    b[0].stick.x=NAN;
    CHECK(!at::pad(1,levers,b).sThumbLY);
}

void wire(){
    CoopLobby::Roster roster{0x200000003ULL,0x300000002ULL,{101,202,303,404},4};
    Link a,b;
    CHECK(a.bind(roster,101) && b.bind(roster,202));
    Frame frame{3,1,{{{2,-2,.8f,.3f},{}}}};
    auto first=a.encode(frame);
    CHECK(first);
    CHECK(!b.receive(101,*first,0) && !b.receive(202,*first,base));
    CHECK(!b.receive(303,*first,base) && !b.receive(505,*first,base));
    for(unsigned i=0;i<first->size();++i) CHECK(!b.receive(101,Link::Input(*first).first(i),base));
    for(unsigned i:{0u,1u,2u,3u,4u,5u,6u,7u,8u,16u,24u,48u}){
        auto bad=*first;
        bad[i]^=128;
        CHECK(!b.receive(101,bad,base));
    }
    auto bad=*first;
    bad[40]=bad[41]=0;
    CHECK(!b.receive(101,bad,base));
    CHECK(b.receive(101,*first,base) && !b.receive(101,*first,base));
    CHECK(!b.sample(303,base,rigs).enabled);
    Frame prior=b.sample(101,base,rigs);
    CHECK(prior.enabled==3 && prior.driven==1);
    for(int i=1;i<=200;++i){
        Time now=base+i*10*ms;
        if(i%4==0){
            auto message=a.encode(frame);
            CHECK(message && b.receive(101,*message,now));
        }
        auto current=b.sample(101,now,rigs);
        CHECK(current.driven==1 && travel(prior.arm[0],current.arm[0])<=at::speed*.01f+.000001f);
        if(i==1) CHECK(travel(current.arm[0],{})>0); // no second wait
        prior=current;
    }
    CHECK(travel(prior.arm[0],{.8f,-1,.8f,.3f})<.0002f);
    auto stale=a.encode(frame),off=a.encode({});
    CHECK(stale && off && b.receive(101,*off,base+2100*ms) && !b.receive(101,*stale,base+2110*ms));
    CHECK(!b.sample(101,base+2110*ms,rigs).enabled);
    auto again=a.encode(frame);
    CHECK(again && b.receive(101,*again,base+2200*ms));
    CHECK(!b.sample(101,base+2200*ms+Link::expiry,rigs).enabled);
    CHECK(!b.bind({},202) && !b.receive(101,*again,base+2500*ms));
    CHECK(b.bind(roster,202) && !b.receive(101,*again,base+2600*ms));
    ++roster.sessionId;
    CHECK(b.bind(roster,202) && !b.receive(101,*again,base+2700*ms));
    roster.members[3]=202;
    CHECK(!b.bind(roster,202));
    frame.arm[0][0]=NAN;
    CHECK(!a.encode(frame));
}
}
int main(){
    motion();hands();pilotMotion();hanging();panelAndPad();wire();
    std::puts("arm_trace OK: 8 rates, 0.3 s behind in all, limits, IK, panel, VR/physical pad, roster and wire");
}
