#include "locomotion.hpp"
#include "switch_pulse.hpp"
#include "locomotion_steam.hpp"
#include "locomotion_heading.hpp"
#include "locomotion_unlocked.hpp"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <numbers>
#include <limits>
using namespace ac6::locomotion;
#define CHECK(x) do{if(!(x)){std::printf("FAIL %d %s\n",__LINE__,#x);return 1;}}while(false)
namespace {
constexpr Step step{5,88,13};
constexpr Local player{step,1,Mode::walking,true,true};
constexpr Aim straight{step,0,1};
constexpr Movement left{step,-1,0};
constexpr Command original{step,{-1,0},{-1,0},Facing::native};
float dot(Plane a,Plane b){return a.x*b.x+a.z*b.z;}
bool approximately(float a,float b){return std::abs(a-b)<1.e-5f;}
bool same(Plane a,Plane b){return approximately(a.x,b.x)&&approximately(a.z,b.z);}
Plane fromAngle(float a){return {std::sin(a),std::cos(a)};}
struct FakeMotor {
    Plane position{},heading{0,1};
    void apply(Command c,float dt){
        // Typical unassisted fallback turns into travel. The independent
        // command instead supplies a separate heading to this mock motor.
        if(c.facing==Facing::independent) heading=c.front;
        else if(dot(c.travel,c.travel)>0) heading=c.travel;
        position.x+=dt*c.travel.x;
        position.z+=dt*c.travel.z;
    }
};
}
#include "locomotion_heading_cases.hpp"
#include "locomotion_unlocked_cases.hpp"
#include "locomotion_turn_cases.hpp"
int main(int argc,char** argv){
    CHECK(headingCases());
    CHECK(unlockedCases());
    CHECK(turn_test::cases());
    CHECK(argc<=2);
    ResolveV1 resolver=resolve;
    Command cmd=original;
    CHECK(resolver(nullptr,&left,&straight,&cmd)==Result::inactive && cmd==original);
    CHECK(resolver(&player,nullptr,&straight,&cmd)==Result::inactive && cmd==original);
    CHECK(resolver(&player,&left,nullptr,&cmd)==Result::inactive && cmd==original);
    CHECK(resolver(&player,&left,&straight,nullptr)==Result::inactive);
    FakeMotor native{},controlled{};
    native.apply(cmd,1.f);
    CHECK(separate(player,left,straight,cmd)==Result::applied);
    controlled.apply(cmd,1.f);
    CHECK(same(native.position,controlled.position) && same(controlled.position,{-1,0}));
    CHECK(same(native.heading,{-1,0}) && same(controlled.heading,{0,1}));
    CHECK(separate(player,left,straight,cmd)==Result::alreadyApplied);
    unsigned solved=0;
    for(auto mode:{Mode::walking,Mode::boosting,Mode::airborne}){
        auto owner=player;owner.mode=mode;
        for(int deg=-180;deg<=180;++deg){
            const auto f=fromAngle(float(deg)*std::numbers::pi_v<float>/180.f);
            const Plane r{f.z,-f.x};
            for(float x:{-1.f,-.6f,0.f,.6f,1.f}) for(float y:{-1.f,-.4f,0.f,.4f,1.f}){
                auto c=original;
                CHECK(separate(owner,{step,x,y},{step,f.x*.5f,f.z*.5f},c)==Result::applied);
                const auto m=std::max(1.f,std::hypot(x,y));
                CHECK(approximately(dot(c.travel,f),y/m) && approximately(dot(c.travel,r),x/m));
                CHECK(dot(c.travel,c.travel)<1.00001f && same(c.front,f));
                ++solved;
            }
        }
    }
    std::printf("PASS %u combinations of heading, move direction, throttle, gait\n",solved);
    for(unsigned hz:{30u,60u,90u,120u,240u}){
        FakeMotor motion{};
        for(unsigned i=0;i<4*hz;++i){
            // The game's aim solver can switch sources while moving. No lock
            // flag or camera value is available to separate().
            const auto f=fromAngle(3.f+float(i)*.6f/float(hz));
            Step stamp{7,i+1,88};
            const float x=i<hz?-1.f:i<2*hz?0.f:1.f;
            Command c{stamp};
            CHECK(separate({stamp,1,Mode::boosting,true,true},{stamp,x,0},{stamp,f.x,f.z},c)==Result::applied);
            auto prev=motion.position;
            motion.apply(c,1.f/float(hz));
            Plane delta{motion.position.x-prev.x,motion.position.z-prev.z};
            CHECK(same(motion.heading,f) && approximately(dot(delta,f),0));
        }
    }
    std::puts("PASS simultaneous steering + strafe, neutral and yaw wrap across five frame rates");
    for(int i=0;i<23;++i){
        auto l=player;auto m=left;auto a=straight;auto c=original;
        switch(i){
        case 0:l.enabled=false;break;
        case 1:l.playerAuthority=false;break;
        case 2:l.owners=0;break;
        case 3:l.owners=2;break;
        case 4:l.mode=Mode::menu;break;
        case 5:l.mode=Mode::paused;break;
        case 6:l.mode=Mode::cinema;break;
        case 7:l.mode=Mode::scripted;break;
        case 8:l.mode=Mode::staggered;break;
        case 9:l.mode=Mode::dead;break;
        case 10:l.mode=Mode::unknown;break;
        case 11:m.stamp.actor++;break;
        case 12:a.stamp.generation++;break;
        case 13:c.stamp.update++;break;
        case 14:l.stamp.actor=0;break;
        case 15:m.right=NAN;break;
        case 16:m.forward=INFINITY;break;
        case 17:m.forward=-1.01f;break;
        case 18:a.z=0;break;
        case 19:a.x=NAN;break;
        case 20:a.z=INFINITY;break;
        case 21:l.enabled=2;break;
        case 22:l.playerAuthority=2;break;
        }
        const auto before=c;
        CHECK(separate(l,m,a,c)!=Result::applied && before==c);
    }
    std::puts("PASS 23 non-player, stale, non-gameplay, invalid-input denials without mutation");
    ac6::Levers levers{};
    levers.side[0].latched=levers.side[1].latched=true;
    levers.side[0].axis={-1,0};levers.side[1].axis={.25f,0};
    ac6::leverfeel::chosen=0;       // the pad by itself: how a stick answers near its middle is for lever_feel
    ac6::Buttons buttons[2]{};
    const auto vr=ac6::typeA(levers,buttons);
    CHECK(vr.sThumbLX==-32767 && vr.sThumbRX==8192 && !vr.wButtons);
    ac6::SwitchPulse overlay;
    overlay.publish(&vr,1,true);
    XINPUT_STATE sample{};
    CHECK(overlay.read(sample,2,true) && sample.Gamepad.sThumbRX==8192);
    for(bool physical:{false,true}){
        if(physical){
            sample.Gamepad={};
            sample.Gamepad.sThumbLX=32767;
            sample.Gamepad.wButtons=XINPUT_GAMEPAD_RIGHT_THUMB|XINPUT_GAMEPAD_LEFT_SHOULDER;
            overlay.publish(nullptr,3,true); // no hands
            CHECK(!ac6::SwitchPulse{}.read(sample,4,true));
        }
        auto input=sample;
        auto c=original;
        const auto move=ac6::padMovement(step,sample.Gamepad,.2f);
        CHECK(move && resolver(&player,&*move,&straight,&c)==Result::applied);
        CHECK(!std::memcmp(&sample,&input,sizeof(sample)));
        CHECK(same(c.front,{0,1}) && same(c.travel,{physical?1.f:-1.f,0}));
    }
    XINPUT_GAMEPAD pad{};
    pad.sThumbLX=-32768;
    auto axis=ac6::padMovement(step,pad,0);
    CHECK(axis && axis->right==-1 && axis->forward==0);
    pad.sThumbLY=32767;
    axis=ac6::padMovement(step,pad,.2f);
    CHECK(axis && approximately(std::hypot(axis->right,axis->forward),1));
    pad.sThumbLX=500;pad.sThumbLY=-500;
    axis=ac6::padMovement(step,pad,.2f);
    CHECK(axis && axis->right==0 && axis->forward==0);
    CHECK(!ac6::padMovement({},pad,0) && !ac6::padMovement(step,pad,NAN));
    CHECK(!ac6::padMovement(step,pad,1) && !ac6::padMovement(step,pad,-.01f));
    CHECK(!ac6::padMovement(step,ac6::switchPad({},ac6::AuxSwitches::None,true),0));
    std::puts("PASS typeA and SwitchPulse, takeover, deadzone and limits, no right-axis or button writes");
    // The game's rest at the start of a stick's travel: a lever's value starts behind it.
    for(float rest:{.25f,.5f}) for(int deg=0;deg<360;deg+=15) for(float tilt:{.001f,.1f,.5f,.99f,1.f}){
        const float a=deg*std::numbers::pi_v<float>/180;
        XINPUT_GAMEPAD p{};
        p.wButtons=XINPUT_GAMEPAD_A;p.bLeftTrigger=9;
        p.sThumbRX=SHORT(std::lround(std::sin(a)*tilt*32767));p.sThumbRY=SHORT(std::lround(std::cos(a)*tilt*32767));
        p.sThumbLX=p.sThumbRY;p.sThumbLY=p.sThumbRX;
        const auto q=ac6::pastRest(p,{rest,rest});
        const float was=std::hypot(float(p.sThumbRX),float(p.sThumbRY))/32767;
        const float is=std::hypot(float(q.sThumbRX),float(q.sThumbRY))/32767;
        CHECK(std::abs(is-(rest+(1-rest)*was))<.0001f && is<1.0001f);
        CHECK(std::abs(float(p.sThumbRX)*q.sThumbRY-float(p.sThumbRY)*q.sThumbRX)<=2*32767.f); // the same direction
        CHECK(q.sThumbLX==q.sThumbRY && q.sThumbLY==q.sThumbRX && q.wButtons==p.wButtons && q.bLeftTrigger==9);
        const auto off=ac6::pastRest(p,{});
        CHECK(!std::memcmp(&off,&p,sizeof(p)));
    }
    {
        XINPUT_GAMEPAD p{};
        auto q=ac6::pastRest(p,{.3f,.5f});
        CHECK(!q.sThumbLX && !q.sThumbLY && !q.sThumbRX && !q.sThumbRY);
        p.sThumbRX=-32768;p.sThumbLX=32767;p.sThumbLY=-32768;
        q=ac6::pastRest(p,{.3f,.5f});
        CHECK(!std::memcmp(&q,&p,sizeof(p)));
        q=ac6::pastRest(p,{NAN,1});
        CHECK(!std::memcmp(&q,&p,sizeof(p)));
    }
    // Through the game's own rest: it turns as far as the lever is tilted, from the first bit on.
    for(int percent=1;percent<=100;++percent){
        XINPUT_GAMEPAD p{};
        p.sThumbRX=SHORT(percent*32767/100);
        const float game=(ac6::pastRest(p,ac6::gameRest).sThumbRX/32767.f-.5f)/.5f;
        CHECK(std::abs(game-percent/100.f)<.0002f);
    }
    std::puts("PASS lever values start behind the game's rest, same direction, full stays full");
    namespace steam=ac6::menu::steam;
    steam::Sample input{};
    CHECK(!steamMovement(step,steam::Ok,input,0));
    input.sticks[0]={5,.7f,0,1};
    CHECK(!steamMovement(step,steam::Ok,input,0));
    input.sticks[0]={6,.7f,0,1};
    CHECK(!steamMovement(step,steam::NoSet,input,0));
    CHECK(!steamMovement(step,steam::Partial,input,0));
    CHECK(steamMovement(step,steam::Ok,input,0));
    std::puts("PASS Steam Input inactive, non-stick, missing and partial rejection");
    if(argc==1) return 0; // No local recordings required for the portable CPU test.
    std::ifstream in(argv[1]);
    unsigned k=0,rows=0,clicks=0;
    float lx,ly,rx,ry;
    int r3=0,prior=0;
    while(in>>k>>lx>>ly>>rx>>ry>>r3){
        if(!prior && r3) ++clicks;
        prior=r3;
        Step t{1,k,17};
        Local owner{t,1,Mode::airborne,true,true};
        Plane f=fromAngle(float(rows)*.002f);
        Command free{t,{lx,ly},{lx,ly}},locked{t,{lx,ly},f};
        input.sticks[0]={6,lx,ly,1};input.sticks[1]={6,rx,ry,1};
        input.buttons[0]={static_cast<std::uint8_t>(r3),1};
        const auto move=steamMovement(t,steam::Ok,input,0);
        const Aim aim{t,f.x,f.z};
        CHECK(move && resolver(&owner,&*move,&aim,&free)==Result::applied);
        CHECK(resolver(&owner,&*move,&aim,&locked)==Result::applied);
        CHECK(input.buttons[0].state==r3 && input.sticks[1].x==rx && input.sticks[1].y==ry);
        CHECK(free==locked && same(free.front,f));
        CHECK(approximately(dot(free.travel,f),ly/std::max(1.f,std::hypot(lx,ly))));
        ++rows;
    }
    CHECK(in.eof() && rows==5008 && clicks==4);
    std::printf("PASS %u recorded left-axis samples, %u R3 edges untouched, synthetic aim, both native policies\n",rows,clicks);
}
