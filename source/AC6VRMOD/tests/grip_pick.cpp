// The lever PITCH LOCK in the hand: which thing a closing hand takes (grip_pick.hpp), and how the hand of the body lies on the lever
// (pitch_grip.hpp, pitch_hand.hpp). With the lever itself (pitch_lever.hpp). No render device, no game.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "coop_restart_hands.hpp"
#include "grip_pick.hpp"
#include "pilot.hpp"
#include <cstdio>
#include <random>
using namespace ac6;
namespace {
int failed{};
void check(bool ok,const char* what){if(!ok){++failed;std::printf("FAIL %s\n",what);}}
constexpr float deg=57.29578f;
using L=PitchLever;
constexpr const char* devices[]={"/interaction_profiles/valve/index_controller","/interaction_profiles/oculus/touch_controller",
                                 "/interaction_profiles/htc/vive_controller","/interaction_profiles/microsoft/motion_controller"};
constexpr XrPosef panel{{0,0,0,1},{0,0,0}};
float norm(Vec v){return std::sqrt(dot(v,v));}
Vec about(Vec v,Vec k,float a){const float c=std::cos(a),s=std::sin(a);return plus(plus(scale(v,c),scale(cross(k,v),s)),scale(k,dot(k,v)*(1-c)));}
// The controller that shows this glove, with the seat at `home`.
HandInput holding(const Camera& glove,int side,const char* device,float pressure,Vec home={}){
    HandInput h{};
    h.hold=handhold::of(device,side);
    const Camera g=h.hold.grip(glove);
    const Vec x{g.right.x,g.right.y,-g.right.z},y{g.up.x,g.up.y,-g.up.z},z{-g.forward.x,-g.forward.y,g.forward.z};
    // Of the four ways to the quaternion the one with the largest part.
    const float w=1+x.x+y.y+z.z,a=1+x.x-y.y-z.z,b=1-x.x+y.y-z.z,c=1-x.x-y.y+z.z,m=std::max({w,a,b,c}),s=.5f/std::sqrt(m);
    if(m==w) h.rotation={(y.z-z.y)*s,(z.x-x.z)*s,(x.y-y.x)*s,w*s};
    else if(m==a) h.rotation={a*s,(x.y+y.x)*s,(z.x+x.z)*s,(y.z-z.y)*s};
    else if(m==b) h.rotation={(x.y+y.x)*s,b*s,(y.z+z.y)*s,(z.x-x.z)*s};
    else h.rotation={(z.x+x.z)*s,(y.z+z.y)*s,c*s,(x.y-y.x)*s};
    const Vec p=minus(minus(g.position,home),eyePoint);
    h.position={p.x,p.y,2-p.z};
    h.tracked=h.oriented=true;
    h.pressure=pressure;
    return h;
}
// A hand laid on the lever, as the picture has it.
Camera laid(int side,float angle){GlovePose g;g.visible=true;PitchGrip::hold(g,side,angle);return g.basis;}
Camera moved(Camera c,Vec d){c.position=plus(c.position,d);return c;}
Camera rolled(Camera c,Vec k,float a){
    // about the place between thumb and fingers
    GlovePose g;g.basis=c;
    const Vec at=PitchGrip::between(g,1);
    return {about(c.right,k,a),about(c.up,k,a),about(c.forward,k,a),plus(at,about(minus(c.position,at),k,a))};
}
// A hand that points at `at` from the front of the panel, its other fingers closed.
Camera pointing(int side,Vec at,Vec push,float down,float yaw){
    Vec f=about(about(push,{1,0,0},down),{0,1,0},yaw);
    f=scale(f,1/norm(f));
    Vec r=cross(Vec{0,1,0},f);
    r=scale(r,1/norm(r));
    GlovePose g;
    g.index=.15f;
    g.basis={r,cross(f,r),f,{}};
    g.basis.position=minus(at,Ignition::fingertip(g,side));
    return g.basis;
}
// Seat lever, chooser, sticks and lever in the order of the cabin.
struct Rig {
    HandInput hands[2]{};
    SeatHome seat;
    GripPick pick;
    Levers levers;
    L lever;
    bool live=true,locked=true;
    int clicks=0;
    Rig(){pick.live=true;}
    void frame(){
        Pair pair{};
        pair.panel=panel;
        const auto shifted=[&]{return Pair::shifted(panel,seat.position);};
        bool busy[2];
        for(int i=0;i<2;++i) busy[i]=levers.side[i].latched || seat.owner!=i && pick.has(hands[i],i,shifted());
        seat.update(hands,panel,true,busy);
        pair.home=seat.position;
        const auto anchor=pair.anchor();
        for(int i=0;i<2;++i) busy[i]=levers.side[i].latched || seat.owner==i;
        pick.angle=lever.angle();
        pick.update(hands,panel,anchor,busy);
        for(int i=0;i<2;++i) if(!levers.side[i].latched && pick.has(hands[i],i,anchor)) levers.side[i].clear(true);
        levers.update(hands,pair);
        lever.update(pick.pitch,pick.at,1/90.f,live,locked);
        clicks+=lever.by>=0;
        if(const int put=lever.take();put>=0) locked=put==1;
        pick.live=live;
        for(int i=0;i<2;++i) check(int(pick.pitch==i)+int(seat.owner==i)+int(levers.side[i].latched)<2,"a hand has one thing at most");
    }
    void put(int i,const Camera& glove,float pressure,const char* device=devices[0]){hands[i]=holding(glove,i,device,pressure,seat.position);}
    void frames(int n){for(int k=0;k<n;++k) frame();}
};
// What the hand has: 0 nothing, 1 the lever, 2 the stick, 3 the lever of the seat.
int took(const Camera& glove,int side,const char* device,float angle=0){
    Rig r;
    r.locked=angle==0;
    r.put(side,glove,0,device);r.frames(12);
    r.put(side,glove,1,device);r.frame();
    return r.pick.pitch==side?1:r.levers.side[side].latched?2:r.seat.owner==side?3:0;
}

void drawn(){
    // Where the fit has the joints and the tips (clasp.py), millimetres: index, middle, ring, little finger, thumb. Right hand, 170 cm.
    // The index: with Pilot::straightened in it (BACKLOG 189).
    constexpr Vec down[5][3]={{{349.4f,598.3f,331.4f},{372.5f,575.3f,347.8f},{375.1f,556.3f,357.6f}},{{361.9f,589.f,318.f},{377.7f,558.6f,336.5f},{376.1f,536.9f,344.9f}},
        {{366.2f,579.4f,300.7f},{381.3f,557.1f,317.7f},{381.9f,536.7f,325.9f}},{{366.3f,568.7f,281.5f},{372.8f,547.f,288.5f},{357.9f,541.5f,278.7f}},
        {{290.2f,610.5f,285.8f},{307.1f,581.3f,317.1f},{322.6f,561.9f,335.4f}}};
    constexpr Vec up[5]={{375.1f,574.5f,384.3f},{376.1f,560.f,366.2f},{381.9f,565.7f,348.f},{357.9f,584.8f,304.6f},{322.6f,586.6f,364.9f}};
    constexpr Vec pivots[5][3]={
        {{.65071f,.00444f,-.03869f},{.67889f,-.02271f,-.02883f},{.69542f,-.03864f,-.02308f}},
        {{.65514f,.00054f,-.06094f},{.68497f,-.03100f,-.06022f},{.70292f,-.04985f,-.05980f}},
        {{.65059f,.00153f,-.08305f},{.67555f,-.02274f,-.09070f},{.69264f,-.03951f,-.09594f}},
        {{.64090f,.00402f,-.10555f},{.65977f,-.01346f,-.11186f},{.67452f,-.02733f,-.11679f}},
        {{.58969f,.06241f,-.04714f},{.61298f,.03434f,-.01091f},{.63051f,.01298f,.00974f}}};
    const int was=bodysize::step;
    for(int size=0;size<int(bodysize::kCm.size());++size) for(int side=0;side<2;++side) for(int stick=0;stick<2;++stick) for(float angle:{0.f,.1f,.2f,L::over}){
        bodysize::step=size;
        GlovePose poses[2]{};
        poses[side].visible=true;
        PitchGrip::hold(poses[side],side,angle);
        check(poses[side].basis.usable(),"the axes of the hand are square");
        check(norm(minus(PitchGrip::between(poses[side],side),PitchGrip::middle(angle)))<1e-5f,"it holds the grip of the lever");
        Pilot p{};
        p.nativeHands=true;p.newStick=stick!=0;
        Pair pair{};
        pair.home=SeatTravel::rest;
        for(auto& e:pair.eye) e.cabin.position=pair.home;
        p.update(pair,poses);
        const float s=side?1.f:-1.f;
        const auto joint=[&](int d,int k){Vec v=pivots[d][k];v.x*=s;return p.fingers[16*side+1+3*d+k].at(v);};
        Vec wrist{s*.586532f,.065954f,-.074236f};
        check(norm(minus(p.fingers[16*side].at(wrist),Pilot::nativeWrist(poses[side],side,true)))<.002f,"the arm reaches it");
        // On the lever as it stands: to the side of it, along the panel and out of it.
        const auto on=[&](Vec v){
            const Vec d=minus(v,L::hinge);
            const float y=dot(d,L::up),z=dot(d,L::out),c=std::cos(angle),n=std::sin(angle);
            return Vec{d.x*s,y*c-z*n,z*c+y*n};
        };
        for(int d=0;d<4;++d) check(on(joint(d,2)).x>.0110f || d==3,"three fingers on the outer side");
        check(on(joint(4,2)).x<-.0110f,"the thumb on the inner side");
        if(size==bodysize::kFirst) for(int d=0;d<5;++d) for(int k=0;k<3;++k){
            const auto same=[&](Vec want){
                want=scale(want,.001f);
                want.x=L::hinge.x+s*(want.x-L::hinge.x);
                return norm(minus(joint(d,k),want))<.0007f;
            };
            if(angle==0) check(same(down[d][k]),"the joints are where the fit has them, lever down");
            if(angle==L::over && k==2) check(same(up[d]),"and up");
        }
    }
    bodysize::step=was;
    for(int side=0;side<2;++side) for(float a=0;a<=L::over;a+=.02f){
        GlovePose poses[2]{};
        poses[side].visible=true;
        PitchGrip::hold(poses[side],side,a);
        check(!Ignition::point(poses[side],side),"a hand on the lever points at nothing");
        check(RestartHands::voiceClear(poses),"nor is it in the way of the start switches");
    }
}
void takes(){
    // Laid on the lever, a little beside it, turned: it is the lever, on every controller and with either hand.
    for(const char* device:devices) for(int side=0;side<2;++side) for(float angle:{0.f,L::over}){
        const Camera at=laid(side,angle);
        for(float x:{-.025f,0.f,.025f}) for(float y:{-.025f,0.f,.025f}) for(float z:{-.02f,.01f,.04f})
            check(took(moved(at,plus(Vec{x,0,0},plus(scale(L::up,y),scale(L::out,z)))),side,device,angle)==1,"a hand laid on the lever takes it");
        for(const Vec k:{Vec{1,0,0},Vec{0,1,0},Vec{0,0,1}}) for(float a:{-25/deg,25/deg}) check(took(rolled(at,k,a),side,device,angle)==1,"also turned by 25 degrees");
    }
    // Each has its own: a hand that lies on the stick or on the bar of the seat takes that.
    for(const char* device:devices) for(int side=0;side<2;++side) for(float angle:{0.f,L::over}){
        GlovePose g;g.visible=true;
        g.onHandle(side,{});
        const auto hold=handhold::of(device,side);
        // The controller at the grip of the stick, the hand as it lies there.
        Camera c=g.basis;
        c.position=plus(c.position,minus(grips[side],hold.grip(c).position));
        for(float x:{-.04f,0.f,.04f}) for(float y:{-.04f,0.f,.04f}) for(float z:{-.04f,0.f,.04f})
            check(took(moved(c,{x,y,z}),side,device,angle)==2,"a hand on the stick takes the stick");
        if(side) for(float t:{0.f,.5f,1.f}){
            g=GlovePose{};g.visible=true;
            g.basis={{1,0,0},{0,1,0},{0,0,1},{}};
            Vec bar=plus(SeatHome::rear,scale(minus(SeatHome::front,SeatHome::rear),t));
            c=g.basis;
            c.position=minus(bar,minus(hold.grip(c).position,c.position));
            check(took(c,side,device,angle)==3,"a hand on the lever of the seat takes that");
        }
    }
    // Anywhere between them: the nearest, and always the same one from one moment to the next.
    std::mt19937 rng(7);
    std::uniform_real_distribution<float> u(-1,1);
    int seen[4]{};
    for(int n=0;n<60000;++n){
        const int side=n&1;
        const char* device=devices[(n>>1)%4];
        const Camera at=rolled(moved(laid(side,0),{.16f*u(rng),.16f*u(rng),.16f*u(rng)-.04f}),Pilot::unit({u(rng),u(rng),u(rng)},{1,0,0}),.6f*u(rng));
        const auto h=holding(at,side,device,1,SeatTravel::rest);
        const auto anchor=Pair::shifted(panel,SeatTravel::rest);
        GripPick pick;
        pick.live=true;
        const Vec p=h.inSeat(anchor);
        const float lever=pick.away(h,side,anchor),stick=norm(minus(p,grips[side])),seat=norm(minus(p,SeatHome::nearest(p))),button=std::min(GripPick::atSwitch(h,side,anchor,GripPick::first),GripPick::atDesk(h,side,anchor));
        const int what=took(at,side,device);
        ++seen[what];
        if(what==1) check(lever<GripPick::capture && lever<stick && lever<seat && lever<button,"the lever only when it is the nearest");
        else check(!(lever<GripPick::capture && lever<stick && lever<seat && lever<button),"and then always");
        if(what==2) check(stick<.15f,"the stick within its reach");
        if(what==3) check(seat<SeatHome::capture,"the seat within its reach");
        if(what==0) check((stick>.1499f && seat>SeatHome::capture-1e-4f) || (lever<GripPick::capture && lever<stick && lever<seat),"nothing only where there is nothing, or a switch");
    }
    check(seen[1]>2000 && seen[2]>2000 && seen[0]>2000,"all of them came up");
    std::printf("closing hands near the lever: nothing %d, lever %d, stick %d, seat %d\n",seen[0],seen[1],seen[2],seen[3]);
}
void points(){
    // Who points at a switch has the other fingers closed. No switch of the right side gives him the lever.
    int n=0,wrong=0;
    const auto at=[&](Vec face,Vec push){
        for(const char* device:devices) for(int side=0;side<2;++side) for(float down:{-.3f,0.f,.4f,.8f}) for(float yaw:{-.5f,0.f,.5f}) for(float back:{-.002f,.01f,.025f})
            for(const Vec off:{Vec{0,0,0},Vec{.008f,0,0},Vec{-.008f,0,0},scale(L::up,.008f),scale(L::up,-.008f)}) for(float angle:{0.f,L::over}){
                ++n;
                const bool takes=took(pointing(side,plus(plus(face,off),scale(push,-back)),push,down,yaw),side,device,angle)==1;
                if(takes) std::printf("  %s, hand %d, at %.3f %.3f %.3f: took it\n",device,side,double(face.x),double(face.y),double(face.z));
                wrong+=takes;
            }
    };
    for(int k=0;k<OptionPad::Count;++k) at(OptionPad::face(k),OptionPad::push);
    for(int k=0;k<AuxSwitches::Keys;++k) at(AuxSwitches::keyFace[k],AuxSwitches::keyPush[k]);
    for(int k:{int(Ignition::BattLeft),int(Ignition::BattCentre),int(Ignition::BattRight),int(Ignition::Starter)}) at(Ignition::buttons[k],Ignition::push[k]);
    for(unsigned k=0;k<2;++k) at(armtrace::Panel::pivot(k),OptionPad::push);
    at(GripPick::dial,OptionPad::push);
    std::printf("pointing at the switches of the right side: %d hands, %d took the lever\n",n,wrong);
    check(!wrong,"a hand that points at a switch does not take the lever");
}
void moves(){
    for(const char* device:devices) for(int side=0;side<2;++side){
        Rig r;
        const auto hand=[&](Vec d,float pressure,float angle=0){r.put(side,moved(laid(side,angle),d),pressure,device);r.frame();};
        // A finger, or an open hand, does nothing to it, wherever it goes.
        for(int k=0;k<200;++k) hand({.03f*std::sin(k*.31f),.05f*std::sin(k*.17f),.03f*std::cos(k*.23f)},.2f);
        check(r.lever.angle()==0 && r.locked && !r.clicks && r.pick.pitch<0,"touching it does nothing");
        // Closed somewhere else, it takes nothing on the way.
        hand({0,.3f,-.3f},1);
        for(int k=0;k<20;++k) hand({0,.3f*(1-k/19.f),-.3f*(1-k/19.f)},1);
        check(r.pick.pitch<0 && r.lever.angle()==0,"a hand that was closed before takes nothing");
        // Taken and lifted: up, one click, and it stays.
        hand({},0);hand({},1);
        check(r.pick.pitch==side && r.lever.angle()==0,"taken");
        for(int k=1;k<=30;++k) hand({0,.055f*k/30,0},1);
        check(r.lever.angle()==L::over && !r.locked && r.clicks==1 && r.pick.pitch==side,"lifted: free, one click, still in the hand");
        hand({0,.055f,0},0);r.frames(20);
        check(r.pick.pitch<0 && r.lever.angle()==L::over && !r.locked && r.clicks==1,"let go it stays");
        // Down again, but let go too early: back up. Then past the middle: on to the end.
        for(float part:{.3f,.7f}){
            hand({},0,L::over);hand({},1,L::over);
            check(r.pick.pitch==side,"taken where it stands now");
            for(int k=1;k<=20;++k) hand({0,-.042f*part*k/20,0},1,L::over);
            check(r.lever.angle()>.02f && r.lever.angle()<L::over-.02f && !r.locked,"on the way it is neither");
            hand({0,-.042f*part,0},0,L::over);r.frames(20);
            check(r.locked==(part>.5f) && r.lever.angle()==(part>.5f?0.f:L::over),"let go on the way it goes to the nearer end");
        }
        check(r.clicks==3,"a click at each end that it came to");
        // Out of sight, and back still closed: it has to open first.
        hand({},0);hand({},1);
        check(r.pick.pitch==side,"taken once more");
        r.hands[side].tracked=false;r.frame();
        check(r.pick.pitch<0,"a hand that cannot be seen holds nothing");
        hand({},1);hand({},1);
        check(r.pick.pitch<0,"nor when it comes back closed");
        hand({},0);hand({},1);
        check(r.pick.pitch==side,"open and closed: yes");
        // Far away with a closed hand.
        for(int k=1;k<=40;++k) hand({0,.01f*k,-.01f*k},1);
        check(r.pick.pitch<0,"a hand that has gone far from it has let go");
        hand({},0);
        r.live=false;r.frames(2);
        hand({},1);r.frames(3);
        check(r.pick.pitch<0 && !r.levers.side[side].latched,"nobody takes it while it cannot be used");
        r.live=true;r.frames(3);
        check(r.pick.pitch<0,"and a hand closed meanwhile has to open first");
    }
    {   // The right hand has it while the left one moves the seat: the cabin goes, the lever stays as it is.
        Rig r;
        r.put(1,laid(1,0),0);
        const Vec bar=SeatHome::nearest(SeatHome::front);
        Camera level{{1,0,0},{0,1,0},{0,0,1},{}};
        level.position=minus(bar,handhold::of(devices[0],0).grip(level).position);
        r.put(0,level,0);r.frame();
        r.put(1,laid(1,0),1);r.put(0,level,1);r.frame();
        check(r.pick.pitch==1 && r.seat.owner==0,"one hand on the lever, one on the seat");
        const Vec was=r.seat.position;
        for(int k=0;k<40;++k){r.hands[0].position.y-=.002f;r.frame();}
        check(r.seat.position.y>was.y+.05f && r.lever.angle()==0 && r.pick.pitch==1 && r.seat.owner==0,"the seat goes, the lever does not");
    }
    {   // A hand that has the seat keeps it when it comes past the lever, and so does one on the stick.
        Rig r;
        Camera level{{1,0,0},{0,1,0},{0,0,1},{}};
        level.position=minus(SeatHome::front,handhold::of(devices[0],1).grip(level).position);
        r.put(1,level,0);r.frame();r.put(1,level,1);r.frame();
        check(r.seat.owner==1,"the seat");
        for(int k=0;k<60;++k){
            r.hands[1]=holding(moved(laid(1,0),{0,.0005f*k,0}),1,devices[0],1,r.seat.position);
            r.frame();
            check(r.seat.owner==1 && r.pick.pitch<0,"who has the seat keeps it beside the lever");
        }
    }
}
}
int main(){
    drawn();
    takes();
    points();
    moves();
    std::printf(failed?"grip_pick: %d FAILED\n":"grip_pick: ok\n",failed);
    return failed!=0;
}
