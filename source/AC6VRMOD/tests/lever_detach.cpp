// The sticks on the gloves (lever_detach.hpp, BACKLOG 160): how each hand goes from its mount and back, everything the hands do in between,
// and above all that no GRIP fires which was not meant to. From the poses of the hands to the pad, in the order of Display. CPU only.
#include "aim_level.hpp"
#include "choice_pad.hpp"
#include "lever_detach.hpp"
#include <cstdio>
#include <cstring>
#include <random>

namespace {
using namespace ac6;
#define REQUIRE(x) do { if(!(x)){std::fprintf(stderr,"lever_detach:%d %s\n",__LINE__,#x);return false;} }while(0)
using Say=LeverDetach::Say;
using Lamp=LeverDetach::Lamp;
constexpr WORD A=XINPUT_GAMEPAD_A,B=XINPUT_GAMEPAD_B,X=XINPUT_GAMEPAD_X,Y=XINPUT_GAMEPAD_Y,LB=XINPUT_GAMEPAD_LEFT_SHOULDER,RB=XINPUT_GAMEPAD_RIGHT_SHOULDER,
               LS=XINPUT_GAMEPAD_LEFT_THUMB,RS=XINPUT_GAMEPAD_RIGHT_THUMB,up=XINPUT_GAMEPAD_DPAD_UP,down=XINPUT_GAMEPAD_DPAD_DOWN,
               left=XINPUT_GAMEPAD_DPAD_LEFT,right=XINPUT_GAMEPAD_DPAD_RIGHT;
Rot times(Rot a,Rot b){
    const Vec u{a.x,a.y,a.z},v{b.x,b.y,b.z},w=plus(cross(u,v),plus(scale(v,a.w),scale(u,b.w)));
    return {w.x,w.y,w.z,a.w*b.w-dot(u,v)};
}

struct Hand {
    Vec at{};               // beside its place on the mount, metres in the cabin
    float over{};           // turned about the way ahead, radians
    float ahead{};          // and leant ahead
    float grip{},trigger{};
    XrVector2f thumb{};
    bool click{},lower{},upper{},gone{},unseen{},zone{},menu{},force=true;
};
struct Cabin {
    Hand hand[2];
    bool want{},power=true,trace{},question{},pausing{},hold{},menu{};
    bool flat{},drop{};     // a menu on the flat panel; a sample whose pictures never came: neither has a Display::copy
    bool live{};            // Display::detachLive: of the last pictures
    HandHold holds[2]{};
    float dt=1/90.f,decks[2]{};
    AuxSwitches::Slot event=AuxSwitches::None;
    Pair pair{};
    Levers levers{};
    HandInput raw[2]{};
    armtrace::HandGate gate[2];
    LeverDetach d;
    choice::Gate chooser;
    XINPUT_GAMEPAD pad{},before{};
    bool isolated{};
    int came[2]{},went[2]{},pressed[16]{},levels{},views{};
    aimlevel::Side toLeft{aimlevel::kLeft},toRight{aimlevel::kRight};
    Cabin(){
        pair.panel={{0,0,0,1},{.3f,1.2f,-1.7f}};
        pair.time=1'000'000'000;
        run(.1f);
    }
    void step(){
        pair.time+=XrTime(double(dt)*1e9);
        const auto anchor=pair.anchor();
        Buttons b[2]{};
        for(int i=0;i<2;++i){
            const auto& f=hand[i];
            auto& h=raw[i];
            h={};
            if(f.gone) continue;
            h.hold=holds[i];
            h.tracked=h.oriented=!f.unseen;
            h.unseen=f.unseen?.1f:0;
            const Vec seen=minus(plus(plus(grips[i],{decks[i],0,0}),f.at),eyePoint);
            h.position=f.unseen?Vec{}:plus(anchor.position,rotate(anchor.orientation,{seen.x,seen.y,2-seen.z}));
            h.rotation=times(anchor.orientation,times({-std::sin(f.ahead/2),0,0,std::cos(f.ahead/2)},{0,0,std::sin(f.over/2),std::cos(f.over/2)}));
            h.pressure=f.grip;h.force=f.force;
            b[i].stick=h.stick=f.thumb;
            b[i].trigger=h.trigger=f.trigger;
            b[i].click=h.click=f.click;b[i].primary=h.primary=f.lower;b[i].secondary=h.secondary=f.upper;
        }
        d.want=want;
        const bool zone[2]{hand[0].zone,hand[1].zone},shift[2]{hand[0].menu,hand[1].menu};
        d.feel(raw,zone,shift,anchor,decks,!menu && !flat,live && !trace,pair.time);
        if(flat || drop){before=pad;if(flat) pad={};return;}
        // Display::sampleChoice.
        choice::Thumb thumbs[2];
        for(int i=0;i<2;++i) thumbs[i]={hand[i].thumb,true};
        if(question || !chooser.idle()) chooser.step(question,thumbs,trace || d.any(),uint64_t(pair.time/1'000'000));
        // Cockpit::track.
        HandInput deck[2]{raw[0],raw[1]};
        for(int i=0;i<2;++i) deck[i].position=plus(deck[i].position,rotate(anchor.orientation,{-decks[i],0,0}));
        d.apart(levers);
        if(trace) levers.clear(); else levers.update(deck,pair);
        d.mount(levers,raw,anchor,decks,power,!menu,pair.time);
        for(int i=0;i<2;++i){came[i]+=d.side[i].came;went[i]+=d.side[i].went;}
        // Display::copy.
        isolated=event>=AuxSwitches::LeftArm || pausing;
        for(int i=0;i<2;++i) if(d.side[i].came || d.side[i].went) for(int k=0;k<2;++k) gate[k].buttonsRest(k==i);
        for(int i=0;i<2;++i){
            const bool out=d.out(i);
            if(d.turned(i) || d.side[i].came || d.side[i].went) gate[i].stickRests();
            gate[i].filter(b[i],raw[i],power && !menu && (levers.side[i].latched || out),trace && !out,isolated,chooser.quiet(),out && d.flies(i));
        }
        Buttons flown[2]{b[0],b[1]},keys[2]{b[0],b[1]};
        chooser.mask(flown,true);chooser.mask(keys,false);
        for(int i=0;i<2;++i) b[i]=(d.out(i)?d.flies(i):trace)?flown[i]:keys[i];
        live=power && !menu && !trace && !isolated && !chooser.quiet();
        // Display::pad and levelHand.
        before=pad;pad={};
        if(power && !menu){
            const unsigned mask=trace?3u:0u;
            pad=d.any()?d.pad(mask,levers,levers,b,b,chooser.allowed(event),pausing):armtrace::pad(mask,levers,b,chooser.allowed(event),pausing);
            chooser.put(pad);
            const bool free=levers.side[1].latched && !d.any() && !trace && !question && !chooser.asking();        // Display::sticksOff (233)
            const auto v=b[1].stick;
            levels+=toLeft.step(free,v.x,v.y);
            views+=toRight.step(free,v.x,v.y);
        }
        for(int k=0;k<16;++k) pressed[k]+=(pad.wButtons>>k&1) && !(before.wButtons>>k&1);
    }
    void run(float seconds){for(float t=0;t<seconds-dt/2;t+=dt) step();}
    void clear(){std::memset(pressed,0,sizeof pressed);came[0]=came[1]=went[0]=went[1]=levels=views=0;}
    int presses(WORD bit) const {int n=0;for(int k=0;k<16;++k) if(bit>>k&1) n+=pressed[k];return n;}
    int shots() const {return presses(LB|RB);}
    float lx() const {return pad.sThumbLX/32767.f;}
    float ly() const {return pad.sThumbLY/32767.f;}
    float rx() const {return pad.sThumbRX/32767.f;}
    float ry() const {return pad.sThumbRY/32767.f;}
    bool still() const {return !pad.sThumbLX && !pad.sThumbLY && !pad.sThumbRX && !pad.sThumbRY;}
    // The force of the fingers goes to `to` in so many seconds.
    void squeeze(int i,float to,float seconds=.08f){
        const float from=hand[i].grip;
        const int n=std::max(1,int(std::lround(seconds/dt)));
        for(int k=1;k<=n;++k){hand[i].grip=from+(to-from)*float(k)/n;step();}
    }
    // Both sticks on the gloves, away from the mounts, the fingers at rest.
    void fly(unsigned which=3){
        want=true;run(.05f);        // the mode first: a hand that is closed when it comes on has not taken anything (journey)
        for(int i=0;i<2;++i) if(which>>i&1) hand[i].grip=.5f;
        run(.3f);
        for(int i=0;i<2;++i) if(which>>i&1) hand[i].grip=.15f;
        run(.3f);
        for(int i=0;i<2;++i) if(which>>i&1) hand[i].at={i?.05f:-.05f,.12f,-.15f};
        run(.5f);
        clear();
    }
};

// From the mount and back, each hand by itself.
bool journey(){
    Cabin c;
    REQUIRE(!c.d.any() && c.d.say()==Say::None && c.d.lamp(0)==Lamp::Locked && !c.d.missing());
    c.hand[0].grip=.5f;c.run(.3f);
    REQUIRE(c.levers.side[0].latched && !c.d.any());
    // The mode comes on: the hand that holds its stick goes on as it did, and has to take hold anew.
    c.want=true;c.run(1);
    REQUIRE(c.levers.side[0].latched && !c.d.any() && c.d.say()==Say::Take && c.d.missing()==3 && c.d.lamp(0)==Lamp::Ready);
    // Closed in the very picture in which it comes on: the same, nothing half taken, and the next grip is one.
    {Cabin e;e.want=true;e.hand[1].grip=.5f;e.run(.5f);REQUIRE(e.levers.side[1].latched && !e.d.any() && !e.came[1]);e.hand[1].grip=0;e.run(.1f);e.hand[1].grip=.5f;e.run(.1f);REQUIRE(e.d.out(1) && e.came[1]==1);}
    c.hand[0].ahead=.25f;c.run(.2f);
    REQUIRE(c.ly()>.3f);
    c.hand[0].ahead=0;c.run(.1f);
    c.hand[0].grip=0;c.run(.2f);
    REQUIRE(!c.levers.side[0].latched && !c.came[0]);
    c.run(20);
    REQUIRE(c.d.say()==Say::Take);           // for as long as it takes
    c.hand[0].grip=.5f;c.step();
    REQUIRE(c.d.out(0) && !c.d.out(1) && c.came[0]==1 && !c.levers.side[0].latched && c.d.missing()==2 && c.d.lamp(0)==Lamp::Away && c.d.lamp(1)==Lamp::Ready);
    c.run(.05f);REQUIRE(c.d.side[0].drawn>0 && c.d.side[0].drawn<1 && c.d.side[0].jaws>0 && c.d.side[0].jaws<1);
    c.run(.2f);REQUIRE(c.d.side[0].drawn==1 && c.d.side[0].jaws==1 && !c.d.side[1].jaws && !c.d.side[1].drawn);
    // It stays, open and closed, near and far, also on its mount.
    c.hand[0].grip=0;c.run(1);REQUIRE(c.d.out(0));
    c.hand[0].at={-.2f,.3f,.2f};c.run(1);c.hand[0].at={};c.run(1);REQUIRE(c.d.out(0) && c.came[0]==1 && !c.went[0] && !c.levers.side[0].latched);
    REQUIRE(c.d.say()==Say::Take);
    c.hand[1].grip=.5f;c.step();
    REQUIRE(c.d.out(1) && c.d.say()==Say::Taken && !c.d.missing());
    c.run(2.9f);REQUIRE(c.d.say()==Say::Taken);
    c.run(.2f);REQUIRE(c.d.say()==Say::None);
    c.hand[1].grip=0;
    for(auto& h:c.hand) h.at={0,.2f,-.1f};
    c.run(.5f);
    // Off: it stays on the hand until that brings it back.
    c.want=false;c.run(1);
    REQUIRE(c.d.out(0) && c.d.out(1) && c.d.say()==Say::Return && c.d.missing()==3 && c.d.lamp(0)==Lamp::Waits);
    c.hand[0].thumb={0,1};c.run(.1f);REQUIRE(c.ly()>.9f);c.hand[0].thumb={};
    c.hand[0].at={0,.16f,0};c.run(.5f);REQUIRE(c.d.out(0));
    c.hand[0].at={0,.05f,0};c.hand[0].over=1.2f;c.run(.5f);REQUIRE(c.d.out(0));    // on its side: not that way
    c.hand[0].over=.4f;c.step();
    REQUIRE(!c.d.out(0) && c.went[0]==1 && c.d.missing()==2 && c.d.lamp(0)==Lamp::Locked && !c.levers.side[0].latched);
    // With a closed hand it is a grip at once, in the middle where the hand is.
    c.hand[1].grip=.5f;c.run(.2f);c.clear();
    c.hand[1].at={.03f,.02f,-.05f};c.run(.1f);
    REQUIRE(!c.d.out(1) && c.went[1]==1 && c.levers.side[1].latched && c.d.say()==Say::Locked && c.still() && !c.pad.wButtons);
    c.hand[1].over=-.3f;c.run(.1f);REQUIRE(c.rx()>.3f);
    c.run(3);REQUIRE(c.d.say()==Say::None && !c.d.side[0].jaws && !c.d.side[0].drawn);
    // On and off with nothing taken: a word, and that is all.
    c.hand[1].grip=0;c.want=true;c.run(.5f);c.want=false;c.run(.1f);REQUIRE(c.d.say()==Say::Off && !c.d.any());c.run(3.1f);REQUIRE(c.d.say()==Say::None);
    // Both ways at once with a stick on the glove.
    c.want=true;c.hand[0].at={};c.hand[0].over=0;c.run(.1f);c.hand[0].grip=.5f;c.run(.2f);c.hand[0].at={0,.3f,0};c.run(.2f);REQUIRE(c.d.out(0));
    c.want=false;c.run(.2f);c.want=true;c.run(.2f);REQUIRE(c.d.say()==Say::Take && c.d.missing()==2 && c.d.out(0));
    return true;
}
// A sortie with the mode on, the power, controllers that vanish.
bool power(){
    Cabin c;
    c.d.begin(true);c.want=true;c.power=false;
    c.run(1);REQUIRE(c.d.say()==Say::None && c.d.lamp(1)==Lamp::Dark);
    c.hand[1].grip=.5f;c.run(2);REQUIRE(c.levers.side[1].latched && !c.d.any());        // the lock has no power
    c.power=true;c.step();REQUIRE(c.d.out(1) && c.came[1]==1);
    c.hand[0].grip=.5f;c.run(.1f);REQUIRE(c.d.out(0) && c.d.say()==Say::None);
    for(auto& h:c.hand){h.grip=.1f;h.at={0,.2f,0};}
    c.run(.3f);c.clear();
    // Down and up again: they stay where they are, and nothing fires.
    c.power=false;c.hand[0].grip=.9f;c.run(5);REQUIRE(c.d.out(0) && c.d.out(1) && !c.pad.wButtons && c.still());
    c.want=false;c.hand[1].at={};c.run(1);REQUIRE(c.d.out(1));             // nor do the locks work then
    c.power=true;c.run(.1f);REQUIRE(!c.d.out(1) && c.d.out(0) && !c.shots());
    c.want=true;c.run(1);REQUIRE(!c.shots());
    // Out of sight for as long as you like; a controller that sleeps gives its stick back after a second.
    c.hand[0].unseen=true;c.run(30);REQUIRE(c.d.out(0));
    c.hand[0].unseen=false;c.hand[0].gone=true;c.run(.9f);REQUIRE(c.d.out(0));
    c.hand[0].gone=false;c.run(.1f);c.hand[0].gone=true;c.run(.9f);REQUIRE(c.d.out(0));
    c.run(.2f);REQUIRE(!c.d.out(0) && !c.went[0]);
    c.hand[0].gone=false;c.hand[0].grip=.15f;c.hand[0].at={0,.4f,0};c.run(1);REQUIRE(!c.d.out(0) && !c.shots());
    // A menu: no lock moves, and what was closed behind it is no shot. The lamps go on.
    c.hand[1].grip=.15f;c.hand[1].at={0,.3f,0};c.hand[0].grip=0;c.hand[0].at={};c.run(.2f);c.hand[0].grip=.5f;c.run(.2f);REQUIRE(c.d.out(0));c.hand[0].grip=0;c.hand[0].at={0,.3f,0};c.run(.2f);
    c.menu=true;c.want=false;c.hand[0].at={};c.squeeze(1,.9f);c.run(1);REQUIRE(c.d.out(0) && c.d.lamp(0)==Lamp::Waits && c.d.lamp(1)==Lamp::Locked);
    c.menu=false;c.run(.1f);REQUIRE(!c.d.out(0) && !c.shots());c.hand[1].grip=0;c.run(.1f);
    // Another sortie.
    c.hand[1].grip=0;c.hand[0].grip=0;c.run(.1f);c.d.begin(true);c.want=true;c.run(.1f);REQUIRE(!c.d.any() && c.d.say()==Say::None);
    // The mounts have been moved apart: there is where they are.
    Cabin e;
    e.decks[0]=-.05f;e.decks[1]=.05f;e.fly();
    REQUIRE(e.d.out(0) && e.d.out(1));
    e.want=false;e.run(.2f);
    e.hand[0].at={.17f,0,0};e.hand[1].at={};e.run(.2f);REQUIRE(e.d.out(0) && !e.d.out(1));
    e.hand[0].at={.05f,0,0};e.run(.1f);REQUIRE(!e.d.out(0));
    // Every controller, as it lies in the hand: also one that is held as straight as the head.
    for(const char* what:{"index","oculus","vive"}) for(int i:{0,1}){
        Cabin f;
        for(int k=0;k<2;++k) f.holds[k]=handhold::of(what,k);
        f.fly();f.want=false;f.hand[i].at={i?-.08f:.08f,.05f,-.07f};f.run(.1f);REQUIRE(!f.d.out(i) && f.d.out(1-i));        // where the hands took them on 12-25
    }
    return true;
}
struct Out {WORD keys;int lx,ly,rx,ry,lt,rt;};
bool is(const Cabin& c,const Out& o){
    const auto near_=[](float a,int b){return std::abs(a-float(b))<.02f;};
    const bool ok=c.pad.wButtons==o.keys && near_(c.lx(),o.lx) && near_(c.ly(),o.ly) && near_(c.rx(),o.rx) && near_(c.ry(),o.ry) &&
                  c.pad.bLeftTrigger==(o.lt?255:0) && c.pad.bRightTrigger==(o.rt?255:0);
    if(!ok) std::fprintf(stderr,"  keys %04x for %04x, sticks %.2f %.2f %.2f %.2f, triggers %d %d\n",c.pad.wButtons,o.keys,double(c.lx()),double(c.ly()),double(c.rx()),double(c.ry()),c.pad.bLeftTrigger,c.pad.bRightTrigger);
    return ok;
}
// Everything a hand can do, with both sticks on the gloves, with one, and on the mounts.
bool table(){
    struct Act {const char* name;void (*set)(Cabin&);Out both,leftOnly,rightOnly,trace;};
    // With one stick on its mount that hand holds it: its thumb and its buttons are what they always were.
    static const Act all[]{
        {"left thumb ahead",[](Cabin& c){c.hand[0].thumb={0,1};},      {0,0,1,0,0},{0,0,1,0,0},{down},{0,0,1,0,0}},     // on its mount: the scan (BACKLOG 182)
        {"left thumb right",[](Cabin& c){c.hand[0].thumb={1,0};},      {0,1,0,0,0},{0,1,0,0,0},{right},{0,1,0,0,0}},
        {"right thumb up",[](Cabin& c){c.hand[1].thumb={0,1};},        {0,0,0,0,1},{B},{0,0,0,0,1},{0,0,0,0,1}},
        {"right thumb down",[](Cabin& c){c.hand[1].thumb={0,-1};},     {0,0,0,0,-1},{Y},{0,0,0,0,-1},{0,0,0,0,-1}},
        {"right thumb right",[](Cabin& c){c.hand[1].thumb={1,0};},     {0,0,0,1,0},{0},{0,0,0,1,0},{0,0,0,1,0}},
        {"left thumb in",[](Cabin& c){c.hand[0].click=true;},          {LS},{LS},{LS},{LS}},
        {"right thumb in",[](Cabin& c){c.hand[1].click=true;},         {RS},{RS},{RS},{RS}},
        {"both thumbs in",[](Cabin& c){c.hand[0].click=c.hand[1].click=true;},{LS|RS|Y},{LS|RS|Y},{LS|RS|Y},{LS|RS|Y}},
        {"left trigger",[](Cabin& c){c.hand[0].trigger=1;},            {0,0,0,0,0,1,0},{0,0,0,0,0,1,0},{0,0,0,0,0,1,0},{0}},
        {"right trigger",[](Cabin& c){c.hand[1].trigger=1;},           {0,0,0,0,0,0,1},{0,0,0,0,0,0,1},{0,0,0,0,0,0,1},{0}},
        {"left GRIP",[](Cabin& c){c.squeeze(0,.9f);},                  {LB},{LB},{0},{0}},
        {"right GRIP",[](Cabin& c){c.squeeze(1,.9f);},                 {RB},{0},{RB},{0}},
        {"both GRIPs",[](Cabin& c){for(int k=1;k<=8;++k){c.hand[0].grip=c.hand[1].grip=.15f+.09f*k;c.step();}},{LB|RB},{LB},{RB},{0}},
        {"left A",[](Cabin& c){c.hand[0].lower=true;},                 {B},{X},{X},{B}},
        {"left B",[](Cabin& c){c.hand[0].upper=true;},                 {0},{0},{LB},{0}},
        {"left B for a moment",[](Cabin& c){c.hand[0].upper=true;c.run(.15f);c.hand[0].upper=false;c.run(.05f);c.hold=true;},{down},{down},{0},{down}},
        {"right A",[](Cabin& c){c.hand[1].lower=true;},                {A},{A},{A},{A}},
        {"right B",[](Cabin& c){c.hand[1].upper=true;},                {X},{RB},{X},{X}},
        {"left B, left thumb ahead",[](Cabin& c){c.hand[0].upper=true;c.run(.1f);c.hand[0].thumb={0,1};},{0,0,1,0,0},{0,0,1,0,0},{LB|down},{0,0,1,0,0}},
        {"left B, left thumb left",[](Cabin& c){c.hand[0].upper=true;c.run(.1f);c.hand[0].thumb={-1,0};},{0,-1,0,0,0},{0,-1,0,0,0},{LB},{0,-1,0,0,0}},
        {"left B, right thumb up",[](Cabin& c){c.hand[0].upper=true;c.run(.1f);c.hand[1].thumb={0,1};},{up},{up},{LB,0,0,0,1},{up}},
        {"left B, right thumb down",[](Cabin& c){c.hand[0].upper=true;c.run(.1f);c.hand[1].thumb={0,-1};},{Y},{Y},{LB,0,0,0,-1},{Y}},
        {"left B, right thumb left",[](Cabin& c){c.hand[0].upper=true;c.run(.1f);c.hand[1].thumb={-1,0};},{0},{0},{LB,0,0,-1,0},{0}},
        {"both hands at once",[](Cabin& c){c.hand[0].thumb={0,1};c.hand[1].thumb={1,0};c.hand[0].trigger=c.hand[1].trigger=1;c.hand[1].upper=true;c.run(.3f);c.squeeze(0,.9f);},
            {LB|X,0,1,1,0,1,1},{LB|RB,0,1,0,0,1,1},{X|down,0,0,1,0,1,1},{X,0,1,1,0}},
    };
    for(const auto& a:all) for(int how=0;how<4;++how){
        Cabin c;
        c.fly(how==1?1:how==2?2:3);
        if(how==1) c.hand[1].grip=.5f;
        if(how==2) c.hand[0].grip=.5f;
        if(how==1 || how==2){           // the mode is there, that hand has never let go of its stick
            c.want=false;c.run(.1f);c.want=true;
        }
        c.trace=how==3;
        c.run(.4f);c.clear();
        REQUIRE(c.d.out(0)==(how!=2) && c.d.out(1)==(how!=1));
        if(how==1 || how==2){           // it has just come off by that grip: put it back on, and hold it
            REQUIRE(c.levers.side[how==1?1:0].latched);
        }
        a.set(c);
        if(!c.hold) c.run(.4f);         // what lasts only for a moment is looked at in it
        const Out& o=how==0?a.both:how==1?a.leftOnly:how==2?a.rightOnly:a.trace;
        const char* hows[]{"both on the gloves","the left one","the right one","both, ARM TRACE"};
        if(!is(c,o)){std::fprintf(stderr,"  %s, %s\n",a.name,hows[how]);return false;}
        std::printf("  %-26s %-20s keys %04x  sticks %5.2f %5.2f %5.2f %5.2f  triggers %d %d\n",a.name,hows[how],c.pad.wButtons,double(c.lx()),double(c.ly()),double(c.rx()),double(c.ry()),
                    c.pad.bLeftTrigger!=0,c.pad.bRightTrigger!=0);
    }
    // The place and the lean of the hands say nothing.
    Cabin e;
    e.fly();
    for(int k=0;k<200;++k){
        for(int i=0;i<2;++i){e.hand[i].at={.3f*std::sin(k*.07f+i),.2f+.2f*std::cos(k*.05f),.3f*std::sin(k*.03f)};e.hand[i].over=std::sin(k*.04f);}
        e.step();
        REQUIRE(e.still() && !e.pad.wButtons && !e.pad.bLeftTrigger && !e.pad.bRightTrigger);
    }
    return true;
}
// The thumbs fly along a line of their own: the left one as it is pushed, the right one without the first .12 of its way, up looks up and INV turns that round, with every choice for the stick and the game's own option.
bool curve(){
    std::mt19937 r{7};
    std::uniform_real_distribution<float> u{-1,1};
    for(int up_=0;up_<2;++up_) for(int turn=0;turn<2;++turn) for(int game=0;game<2;++game){
        Cabin a;
        a.levers.select(up_!=0,turn!=0);a.levers.lookReversed=game!=0;a.run(.05f);      // after such a choice a hand has to be open once
        a.fly();
        REQUIRE(a.d.any());
        for(int k=0;k<300;++k){
            XrVector2f v[2]{{u(r),u(r)},{u(r),u(r)}};
            if(k%10==0) v[1]={0,k%20?.1f:-1.f};
            for(int i=0;i<2;++i) a.hand[i].thumb=v[i];
            a.step();
            Levers fly;
            fly.pushUp=up_==0;fly.lookReversed=game!=0;
            for(int i=0;i<2;++i){fly.side[i].latched=fly.side[i].thumb=true;fly.side[i].axis=v[i];}
            const float n=std::hypot(v[1].x,v[1].y),part=n>.12f?std::min(1.f,(n-.12f)/.88f)/n:0.f;
            fly.side[1].axis={v[1].x*part,v[1].y*part};
            const auto says=typeA(fly,{});
            REQUIRE(a.pad.sThumbLX==says.sThumbLX && a.pad.sThumbLY==says.sThumbLY && a.pad.sThumbRX==says.sThumbRX && a.pad.sThumbRY==says.sThumbRY);
        }
    }
    return true;
}
// With no stick on a glove the pad is what it was before this part came.
bool same(){
    std::mt19937 r{11};
    std::uniform_real_distribution<float> u{-1,1};
    LeverDetach d;
    for(int k=0;k<20000;++k){
        Levers l;
        Buttons b[2]{};
        l.pushUp=r()&1;l.twist=r()&1;l.lookReversed=r()&1;
        for(int i=0;i<2;++i){
            l.side[i].latched=r()&3;l.side[i].axis={u(r),u(r)};l.side[i].early=!(r()&7);
            b[i].stick={u(r),u(r)};b[i].trigger=std::max(0.f,u(r));b[i].primary=r()&1;b[i].secondary=r()&1;b[i].click=r()&1;
        }
        const auto event=AuxSwitches::Slot(int(AuxSwitches::None)+int(r()%6));
        const bool pause=!(r()&15);
        const unsigned trace=r()&3;
        const auto x=armtrace::pad(trace,l,b,event,pause),y=d.pad(trace,l,l,b,b,event,pause);
        REQUIRE(!std::memcmp(&x,&y,sizeof x));
    }
    return true;
}
// The left upper button: the left thumb walks on. When it begins and ends the right stick has to come back first. Its tap comes once, and only of a press
// that was for nothing else.
bool layer(){
    Cabin c;
    c.fly();
    c.hand[0].thumb={0,1};c.hand[1].thumb={1,0};c.run(.2f);REQUIRE(is(c,{0,0,1,1,0}));
    c.hand[1].thumb={0,1};c.run(.1f);
    c.hand[0].upper=true;c.run(.5f);REQUIRE(is(c,{0,0,1,0,0}) && !c.presses(up|down));      // it looked up: no repair kit
    c.hand[0].thumb=c.hand[1].thumb={};c.run(.1f);
    c.hand[1].thumb={-1,0};c.run(.2f);REQUIRE(!c.levels && !c.views && is(c,{0}));c.hand[1].thumb={};c.run(.1f);         // to the sides it is nothing (233)
    c.hand[1].thumb={1,0};c.run(.2f);REQUIRE(!c.levels && !c.views && is(c,{0}));
    c.hand[0].upper=false;c.run(.5f);REQUIRE(is(c,{0}) && !c.levels && !c.views && !c.presses(down));  // nor does it turn the AC
    c.hand[1].thumb={};c.run(.1f);c.hand[1].thumb={1,0};c.run(.1f);REQUIRE(is(c,{0,0,0,1,0}) && !c.views);
    c.hand[1].thumb={};
    // Up and to the side: the kit, and nothing of what the stick is without the button.
    c.clear();c.hand[0].upper=true;c.run(.1f);c.hand[1].thumb={.62f,.75f};c.run(.1f);REQUIRE(is(c,{up}));c.hand[1].thumb={};c.run(.05f);c.hand[0].upper=false;c.run(.1f);
    // A moment alone: one scan, when it is let go, while the thumb walks before and after.
    for(int again=0;again<3;++again){
        c.clear();c.hand[0].thumb={0,again?1.f:0.f};c.run(.1f);
        c.hand[0].upper=true;c.run(.15f);REQUIRE(!c.presses(0xffff));
        c.hand[0].upper=false;c.step();REQUIRE(is(c,{down,0,again?1:0,0,0}));c.run(1);REQUIRE(c.presses(down)==1 && c.presses(0xffff)==1);
    }
    c.hand[0].thumb={};
    // Held for longer, or used by the right thumb: that was all.
    for(int how=0;how<3;++how){
        c.clear();c.hand[0].upper=true;c.run(how?.1f:.5f);
        if(how){c.hand[1].thumb=how==1?XrVector2f{-1,0}:XrVector2f{0,1};c.run(.1f);c.hand[1].thumb={};c.run(.05f);}
        c.hand[0].upper=false;c.run(.5f);REQUIRE(!c.presses(down) && c.presses(up)==(how==2) && !c.levels);
    }
    // Held when the stick came off: that was the shoulder weapon of a hand on its mount.
    {
        Cabin e;
        e.want=true;e.hand[0].upper=true;e.run(.1f);e.hand[0].grip=.5f;e.run(.1f);REQUIRE(e.d.out(0));e.clear();
        e.hand[0].upper=false;e.run(.3f);REQUIRE(!e.presses(down) && !e.shots());
        e.hand[0].upper=true;e.run(.1f);e.hand[0].upper=false;e.run(.3f);REQUIRE(e.presses(down)==1);
        e.power=false;e.hand[0].upper=true;e.run(.1f);e.power=true;e.clear();e.run(.1f);e.hand[0].upper=false;e.run(.3f);REQUIRE(!e.presses(down));
    }
    // A wand: the menu button of each hand, for that hand.
    c.clear();c.hand[1].menu=true;c.run(.1f);c.hand[1].thumb={0,1};c.hand[0].thumb={0,1};c.run(.1f);REQUIRE(is(c,{B,0,1,0,0}));
    c.hand[1].menu=false;c.hand[0].thumb=c.hand[1].thumb={};c.run(.1f);c.hand[0].menu=true;c.run(.1f);c.hand[0].thumb={0,1};c.run(.1f);REQUIRE(is(c,{down}));
    // A weapon beside a choice is no purge.
    Cabin e;
    e.fly();e.hand[0].menu=true;e.run(.4f);e.squeeze(1,.9f);e.run(.2f);e.hand[0].thumb={-1,0};e.run(.1f);REQUIRE(is(e,{RB}));
    return true;
}
// One squeeze that is meant, from rest: how long until the weapon goes, or -1.
float shot(Cabin& c,int i,float to,float seconds,float most=1){
    const WORD bit=i?RB:LB;
    const float from=c.hand[i].grip;
    for(float t=c.dt;t<most;t+=c.dt){
        c.hand[i].grip=from+(to-from)*std::min(1.f,t/seconds);
        c.step();
        if(c.pad.wButtons&bit) return t;
    }
    return -1;
}
bool soon(float t,float most){return t>0 && t<most;}
bool grip(){
    for(float hz:{72.f,90.f,120.f,144.f}) for(int i:{0,1}){
        Cabin c;
        c.dt=1/hz;c.fly();
        const WORD bit=i?RB:LB;
        for(const auto [to,seconds]:{std::pair{.66f,.08f},{.75f,.12f},{.9f,.15f},{1.f,.06f},{1.f,.5f},{.92f,.6f}}){
            const float t=shot(c,i,to,seconds);
            REQUIRE(t>0 && t<seconds+.08f);
            c.run(3);REQUIRE(c.pad.wButtons==bit);              // held: a charge
            const float full=c.hand[i].grip;
            c.hand[i].grip=.45f;c.run(.03f);c.hand[i].grip=full;c.run(.2f);REQUIRE(c.pad.wButtons==bit);       // a jerk
            c.squeeze(i,.45f,1.2f);c.run(.5f);REQUIRE(c.pad.wButtons==bit);  // the fingers tire
            c.squeeze(i,.1f);REQUIRE(!c.pad.wButtons);c.run(.3f);
            // It lets go, but never opens: over at once, and not again by itself. The next one goes from there.
            if(to<.75f) continue;
            REQUIRE(shot(c,i,to,seconds)>0);c.run(.5f);c.clear();
            c.squeeze(i,.42f,.10f);c.run(.06f);REQUIRE(!c.pad.wButtons);c.run(1);REQUIRE(!c.shots());
            REQUIRE(shot(c,i,.95f,.08f)>0);c.squeeze(i,.1f);c.run(.3f);
        }
        // The grip that takes the stick from its mount, at any speed and however hard: no shot. Nor is it one afterwards; the next squeeze is.
        for(float to:{.13f,.5f,.8f,1.f}) for(float seconds:{.02f,.05f,.1f,.2f,.4f,.8f,1.2f}){
            Cabin e;
            e.dt=1/hz;e.want=true;e.run(.1f);e.squeeze(i,to,seconds);e.run(1);
            if(!(e.d.out(i) && !e.shots())){std::fprintf(stderr,"  %.0f Hz hand %d takes it with %.2f in %.2f s\n",double(hz),i,double(to),double(seconds));return false;}
            if(to>.2f) e.squeeze(i,.15f);
            e.run(.2f);REQUIRE(!e.shots() && shot(e,i,.9f,.08f)>0);
        }
        // Again and again.
        c.clear();
        for(int k=0;k<10;++k){c.squeeze(i,.8f,.06f);c.run(.08f);c.squeeze(i,.2f,.06f);c.run(.05f);}
        REQUIRE(c.presses(bit)==10 && c.shots()==10);
        // Not: hands that lie there, that creep, that jerk with the trigger or the thumb as they did in the headset.
        c.clear();
        c.squeeze(i,.75f,1.5f);c.run(4);c.squeeze(i,.15f,.5f);
        REQUIRE(!c.shots());
        for(float rest:{.05f,.15f,.3f,.45f}) for(int thumb=0;thumb<4;++thumb) for(float ahead:{-.05f,0.f,.05f,.10f}) for(float lasts:{.09f,.17f,.24f,.6f,1.5f}){
            auto& h=c.hand[i];
            h.grip=rest;c.run(.6f);
            const float top=thumb?.82f:.78f;
            const bool stays=lasts>.3f;         // a jump or a charge: the fingers stay as tight as they ever did beside one
            for(float t=-.1f;t<lasts+.5f;t+=c.dt){
                const bool on=t>=0 && t<lasts;
                h.trigger=!thumb && on?1.f:0.f;h.click=thumb==1 && on;h.lower=thumb==2 && on;h.upper=thumb==3 && on;
                const float s=std::clamp((t-ahead)/.06f,0.f,1.f)*std::clamp((ahead+lasts+(thumb?.08f:.0f)-t)/.08f+1,0.f,1.f);
                h.grip=rest+(top-rest)*std::min(1.f,s);
                // The trigger that is pulled home and stays there leaves the fingers where they were, a moment later.
                if((!thumb || stays) && t>ahead+.14f) h.grip=std::min(h.grip,stays?.74f:rest+.1f);
                c.step();
            }
            h.trigger=0;h.click=h.lower=h.upper=false;h.grip=rest;c.run(.2f);
            if(c.shots()){std::fprintf(stderr,"  %.0f Hz hand %d rest %.2f thumb %d ahead %.2f lasts %.2f\n",double(hz),i,double(rest),thumb,double(ahead),double(lasts));return false;}
        }
        // But with the thumb and the trigger busy a shot that is meant still goes.
        auto& h=c.hand[i];
        h.grip=.15f;c.run(.3f);h.lower=true;c.run(.4f);REQUIRE(soon(shot(c,i,.9f,.1f),.2f));h.lower=false;c.squeeze(i,.1f);c.run(.2f);
        h.trigger=1;c.run(.4f);REQUIRE(soon(shot(c,i,.9f,.1f),.2f));h.trigger=0;c.squeeze(i,.1f);c.run(.2f);
        h.lower=true;REQUIRE(soon(shot(c,i,.95f,.1f),.66f));h.lower=false;c.squeeze(i,.1f);c.run(.3f);        // with a button, and that one held
        h.trigger=1;REQUIRE(soon(shot(c,i,.95f,.1f),.2f));h.trigger=0;c.squeeze(i,.1f);c.run(.3f);          // with the trigger: as hard as no trigger closes a hand
        h.lower=true;c.squeeze(i,.95f,.1f);h.lower=false;c.clear();c.run(.24f);REQUIRE(c.shots()==1);c.squeeze(i,.1f);c.run(.3f);     // and one only touched
        // Right after quick boost, as in the headset (12-25 19:00:19): let go, 40 ms later the fingers close, for 150 ms. A hand that only jerks there goes no further than .82.
        h.upper=true;c.run(.4f);h.upper=false;c.run(.04f);c.clear();c.squeeze(i,.89f,.07f);c.run(.06f);REQUIRE(c.shots()==1);c.squeeze(i,.02f,.09f);c.run(.3f);REQUIRE(c.shots()==1);
        h.upper=true;c.run(.4f);h.upper=false;c.run(.04f);c.clear();c.squeeze(i,.82f,.07f);c.run(.06f);c.squeeze(i,.02f,.09f);c.run(.3f);REQUIRE(!c.shots());
        // The thumb steers, as in the headset (12-25 22:24:33): the squeeze pulls the stick along and comes to .83, for 110 ms. From its middle the same is a jerk.
        const auto pulls=[&](XrVector2f from,float to){
            h.thumb=from;c.run(.7f);c.clear();
            for(float s=0;s<.09f;s+=c.dt){const float a=std::min(1.f,s/.08f);h.thumb={from.x+(-.99f-from.x)*a,from.y+(-.12f-from.y)*a};h.grip=.02f+(to-.02f)*a;c.step();}
            h.grip=to;c.run(.065f);const int shots=c.shots();
            c.squeeze(i,.02f,.09f);c.run(.3f);h.thumb={};c.run(.3f);
            return shots==c.shots()?shots:-1;
        };
        REQUIRE(pulls({-.55f,-.72f},.83f)==1 && pulls({-.5f,.1f},.83f)==1);
        REQUIRE(pulls({0,0},.83f)==0 && pulls({.2f,-.1f},.83f)==0 && pulls({0,0},.92f)==1);
        // Nor does the trigger go for less because of it, however long the hand stays like that.
        h.thumb={-.6f,-.7f};c.run(.7f);c.clear();h.trigger=1;c.squeeze(i,.83f,.06f);c.run(.4f);c.squeeze(i,.02f,.09f);h.trigger=0;h.thumb={};c.run(.4f);REQUIRE(!c.shots());
        float t=0;                                                    // jumps all the time
        for(;t<1 && !(c.pad.wButtons&bit);t+=c.dt){h.grip=std::min(.9f,.15f+t*8);h.lower=std::fmod(t,.3f)<.14f;c.step();}
        REQUIRE(t<.70f);
        h.lower=false;c.squeeze(i,.1f);c.run(.2f);
    }
    // Fingers that only have a way: at the end of it, at once, whatever the thumb does.
    for(int i:{0,1}){
        Cabin c;
        for(auto& h:c.hand) h.force=false;
        c.want=true;c.run(.05f);c.hand[0].grip=c.hand[1].grip=1;c.run(.2f);REQUIRE(c.d.out(0) && c.d.out(1) && !c.shots());
        c.run(1);REQUIRE(!c.shots());
        c.hand[0].grip=c.hand[1].grip=.3f;c.run(.2f);
        c.hand[i].lower=true;c.hand[i].grip=.7f;c.run(.3f);REQUIRE(!c.shots());
        c.hand[i].grip=.8f;c.step();REQUIRE(c.shots()==1);
        c.hand[i].grip=.5f;c.run(.3f);REQUIRE(c.pad.wButtons&(i?RB:LB));
        c.hand[i].grip=.4f;c.step();REQUIRE(!(c.pad.wButtons&(LB|RB)));
        c.hand[i].zone=true;c.hand[i].grip=1;c.run(.2f);REQUIRE(c.shots()==1 && c.d.side[i].grip.takes);
        c.hand[i].zone=false;c.run(.5f);REQUIRE(c.shots()==1 && c.d.side[i].grip.takes);
        c.hand[i].grip=0;c.step();REQUIRE(!c.d.side[i].grip.takes);
    }
    return true;
}
// What is gripped in the cabin comes first.
// With a straight forefinger just the same: that is no way round it.
bool zone(){
    for(const bool points:{false,true}) for(int i:{0,1}){
        const WORD bit=i?RB:LB;
        Cabin c;
        c.fly();
        c.d.side[i].points=points;
        auto& h=c.hand[i];
        const auto& g=c.d.side[i].grip;
        const auto taking=[&]{return c.d.taking(c.raw[i],i).pressure==1;};
        REQUIRE(!taking() && c.d.taking(c.raw[i],i).fingers<0);
        for(float rest:{.05f,.2f,.35f,.5f}) for(float to:{.45f,.65f,.9f}) for(float seconds:{.05f,.12f}){
            if(to-rest<.25f) continue;
            h.grip=rest;c.run(.5f);h.zone=true;c.run(.3f);
            const bool heavy=rest>=.45f;        // it held on to that already where it came from
            if(!heavy) REQUIRE(!taking());
            c.clear();c.squeeze(i,to,seconds);c.run(.1f);REQUIRE(taking() && !c.shots());
            h.zone=false;c.run(1);REQUIRE(taking() && !c.shots());         // with the lever in the hand, away from where that was
            c.squeeze(i,1,.05f);c.run(.3f);REQUIRE(taking() && !c.shots());
            c.squeeze(i,.05f);REQUIRE(!taking());c.run(.2f);
            REQUIRE(shot(c,i,.9f,.08f)>0 && !taking());c.squeeze(i,.05f);c.run(.2f);
        }
        // Begun outside: the weapon, and no lever is taken on the way through.
        REQUIRE(shot(c,i,.9f,.08f)>0);h.zone=true;c.run(1);REQUIRE(c.pad.wButtons==bit && !taking());
        c.squeeze(i,1,.05f);REQUIRE(!taking());c.squeeze(i,.05f);REQUIRE(!c.pad.wButtons && !taking());c.run(.3f);
        // A thumb at the lever closes no hand round it.
        c.clear();h.grip=.2f;c.run(.3f);h.lower=true;c.squeeze(i,.6f,.06f);c.run(.05f);c.squeeze(i,.2f,.06f);h.lower=false;c.run(.5f);REQUIRE(!taking() && !c.shots());
        // Nor the forefinger, and a light hand that has taken something all the same does not keep it for good.
        c.clear();h.trigger=1;c.squeeze(i,.7f,.06f);c.run(.08f);c.squeeze(i,.3f,.06f);c.run(.5f);REQUIRE(!taking() && !c.shots());h.trigger=0;c.run(.3f);
        c.squeeze(i,.05f);c.run(.3f);c.squeeze(i,.45f,.06f);c.run(.1f);REQUIRE(taking());c.squeeze(i,.3f);REQUIRE(taking());h.zone=false;c.step();REQUIRE(!taking());
        c.squeeze(i,.05f);c.run(.3f);REQUIRE(shot(c,i,.9f,.08f)>0);c.squeeze(i,.05f);c.run(.2f);
        h.zone=false;h.grip=.05f;c.run(.3f);
        // On its way back to the mount no hand fires.
        c.want=false;h.at={0,.17f,0};c.run(.2f);c.clear();c.squeeze(i,.95f,.08f);c.run(.3f);REQUIRE(c.d.out(i) && !c.shots());
        h.at={0,.02f,0};c.run(.2f);REQUIRE(!c.d.out(i) && c.levers.side[i].latched && !c.shots());
        c.run(1);REQUIRE(!c.shots() && !(c.pad.wButtons));
        // And the grip that takes it off is none either, however hard and long.
        c.want=true;h.grip=0;c.run(.3f);h.at={};c.squeeze(i,1,.05f);c.run(2);REQUIRE(c.d.out(i) && !c.shots());
        c.squeeze(i,.6f);c.squeeze(i,1,.05f);c.run(.5f);REQUIRE(!c.shots());        // nor before it has let go
        c.squeeze(i,.2f);REQUIRE(shot(c,i,1,.05f)>0);
        // A hand that is never quite open: a good deal looser is let go, too.
        c.squeeze(i,.1f);c.run(.2f);c.want=false;h.at={};c.squeeze(i,.8f);c.run(.2f);REQUIRE(!c.d.out(i));c.squeeze(i,0);c.run(.2f);
        c.want=true;c.run(.05f);c.clear();c.squeeze(i,.8f,.05f);c.run(.3f);REQUIRE(c.d.out(i) && !c.shots());c.squeeze(i,.45f,.2f);c.run(.3f);REQUIRE(!c.shots() && shot(c,i,.95f,.08f)>0);
    }
    return true;
}
// What has the pad before the hands.
bool first(){
    Cabin c;
    c.fly();
    // A command of the cabin: the purge of a switch goes out alone, and a weapon that was held is spent.
    REQUIRE(shot(c,1,.9f,.08f)>0);
    c.event=AuxSwitches::LeftArm;c.hand[0].thumb={0,1};c.run(.2f);REQUIRE(is(c,{left,0,0,0,0,1,0}));
    c.event=AuxSwitches::None;c.run(.5f);REQUIRE(c.ly()>.9f && !(c.pad.wButtons&RB));c.hand[0].thumb={};
    c.squeeze(1,.1f);c.run(.2f);REQUIRE(shot(c,1,.9f,.08f)>0);c.squeeze(1,.1f);
    c.pausing=true;c.hand[1].grip=.9f;c.run(.3f);REQUIRE(is(c,{XINPUT_GAMEPAD_START}));c.pausing=false;c.run(.5f);REQUIRE(is(c,{0}));
    c.squeeze(1,.1f);c.run(.2f);
    // ARM TRACE: no weapon, and none afterwards that was closed meanwhile.
    c.trace=true;c.run(.2f);c.clear();c.squeeze(0,.95f,.08f);c.hand[0].trigger=1;c.run(1);REQUIRE(is(c,{0}));
    c.trace=false;c.run(1);REQUIRE(!c.shots());
    c.squeeze(0,.1f);c.hand[0].trigger=0;c.run(.2f);REQUIRE(shot(c,0,.9f,.08f)>0);c.squeeze(0,.1f);c.run(.2f);
    // The forefinger on a button of the cabin, and the trigger under it when it comes back.
    c.clear();c.d.side[1].points=true;c.hand[1].trigger=1;c.run(.3f);REQUIRE(is(c,{0}));
    c.d.side[1].points=false;c.run(.3f);REQUIRE(is(c,{0}));
    c.hand[1].trigger=0;c.run(.05f);c.hand[1].trigger=1;c.run(.05f);REQUIRE(is(c,{0,0,0,0,0,0,1}));c.hand[1].trigger=0;c.run(.1f);
    // A hand that points: how hard it closes with that is no shot, nor when the finger goes back to the trigger. Where the fingers only have a way that is all of it,
    // where they have a force up to .85; more than that is meant, and the finger stays as it is. One that has begun before goes on.
    for(const bool force:{true,false}) for(int i:{0,1}){
        Cabin e;
        e.hand[i].force=force;e.want=true;e.run(.1f);
        e.hand[0].grip=e.hand[1].grip=1;e.run(.3f);REQUIRE(e.d.out(0) && e.d.out(1));
        e.hand[0].grip=e.hand[1].grip=.1f;e.run(.3f);e.clear();
        REQUIRE(!e.d.shoots(e.raw[i],i));
        for(float to:{.65f,.75f,.80f,.84f,1.f}) for(float seconds:{.05f,.08f,.2f,.6f}){
            if(force && to==1) continue;
            e.d.side[i].points=true;e.squeeze(i,to,seconds);e.run(.7f);REQUIRE(!e.shots() && !e.d.shoots(e.raw[i],i));
            e.d.side[i].points=false;e.run(.5f);REQUIRE(!e.shots() && is(e,{0}));
            e.squeeze(i,.1f);e.run(.2f);
        }
        if(force) for(float to:{.89f,.93f,1.f}){         // as they were at 18:59:34 and :35
            e.clear();e.d.side[i].points=true;REQUIRE(soon(shot(e,i,to,.08f),.2f) && !e.d.shoots(e.raw[i],i));
            e.squeeze(i,.02f,.09f);e.run(.2f);e.d.side[i].points=false;e.run(.2f);REQUIRE(e.shots()==1 && is(e,{0}));
        }
        e.clear();
        e.squeeze(i,.1f);e.run(.2f);REQUIRE(shot(e,i,1,.08f)>0 && e.d.shoots(e.raw[i],i));
        e.d.side[i].points=true;e.run(.5f);REQUIRE(e.pad.wButtons==(i?RB:LB));
        e.squeeze(i,.1f);e.run(.1f);REQUIRE(is(e,{0}));e.d.side[i].points=false;
        e.hand[i].trigger=1;e.run(.05f);REQUIRE(e.d.shoots(e.raw[i],i) && !e.d.shoots(e.raw[1-i],1-i));
    }
    // The question of a mission: a side is an answer, with either thumb, and goes to nothing else; the weapons wait.
    for(int i:{0,1}) for(float x:{-1.f,1.f}){
        Cabin e;
        e.fly();e.question=true;e.run(.7f);e.clear();
        e.hand[i].thumb={x,0};e.run(1.2f);
        REQUIRE(e.presses(x<0?left:right)==1 && !e.shots() && !e.levels && !e.views && !e.presses(up|down|A|B|X|Y));
        e.hand[i].thumb={};e.run(.2f);e.question=false;e.run(.5f);e.clear();
        e.hand[i].thumb={0,1};e.run(.2f);REQUIRE((i?e.ry():e.ly())>.9f && !e.pad.wButtons);
    }
    return true;
}
// What a button means changes with the stick: held through that, it says nothing before it has been let go.
bool held(){
    {
        // The upper right one: the shoulder weapon on the mount, quick boost on the glove, and the shoulder weapon again.
        Cabin c;
        c.hand[1].grip=.5f;c.run(.3f);c.want=true;c.run(.1f);c.hand[1].upper=true;c.run(.2f);REQUIRE(is(c,{RB}));
        c.hand[1].grip=0;c.run(.1f);c.hand[1].grip=.5f;c.clear();c.run(.5f);REQUIRE(c.d.out(1) && is(c,{0}) && !c.presses(X|RB));
        c.hand[1].upper=false;c.run(.05f);c.hand[1].upper=true;c.run(.05f);REQUIRE(is(c,{X}));
        c.hand[1].at={0,.3f,0};c.run(.1f);c.want=false;c.run(.1f);c.clear();
        c.hand[1].at={};c.run(.5f);REQUIRE(!c.d.out(1) && c.levers.side[1].latched && is(c,{0}) && !c.shots());
        c.hand[1].upper=false;c.run(.05f);c.hand[1].upper=true;c.run(.05f);REQUIRE(is(c,{RB}));
    }
    // The lower left one: quick boost until the right stick is off as well, then boost.
    Cabin c;
    c.fly(1);c.hand[0].lower=true;c.run(.1f);REQUIRE(is(c,{X}));
    c.clear();c.hand[1].at={};c.hand[1].grip=.5f;c.run(.3f);REQUIRE(c.d.out(1) && is(c,{0}) && !c.presses(B|X));
    c.hand[0].lower=false;c.run(.05f);c.hand[0].lower=true;c.run(.05f);REQUIRE(is(c,{B}));
    // A shoulder weapon that the other hand holds on its mount goes on.
    Cabin e;
    e.hand[0].grip=.5f;e.run(.2f);REQUIRE(e.levers.side[0].latched && !e.d.any());
    e.want=true;e.run(.1f);e.hand[0].upper=true;e.run(.1f);REQUIRE(is(e,{LB}));
    e.clear();e.hand[1].grip=.5f;e.run(.3f);REQUIRE(e.d.out(1) && !e.d.out(0) && is(e,{LB}) && !e.presses(LB));
    return true;
}
// Without pictures there is no Display::copy: a flat menu, a pair that was dropped.
bool unseen_(){
    for(int i:{0,1}){
        Cabin c;
        c.fly();c.flat=true;c.run(.5f);c.squeeze(i,.95f,.08f);c.run(1);c.hand[0].upper=true;c.run(.1f);c.hand[0].upper=false;c.step();
        c.flat=false;c.run(1);REQUIRE(!c.shots() && !c.presses(0xffff));
        c.squeeze(i,.1f);c.run(.2f);REQUIRE(shot(c,i,.9f,.08f)>0);
    }
    for(XrVector2f v:{XrVector2f{0,1},{0,-1},{1,0},{-1,0}}){
        Cabin c;
        c.fly();c.hand[1].thumb=v;c.run(.3f);c.clear();
        c.drop=true;c.hand[0].upper=true;c.step();c.step();c.drop=false;c.run(.5f);REQUIRE(is(c,{0}) && !c.presses(0xffff) && !c.levels && !c.views);
        c.drop=true;c.hand[0].upper=false;c.step();c.drop=false;c.run(.2f);REQUIRE(is(c,{0}));
        c.hand[1].thumb={};c.run(.1f);c.hand[1].thumb=v;c.run(.1f);REQUIRE(std::abs(c.rx()-v.x)<.02f && std::abs(c.ry()-v.y)<.02f);
    }
    return true;
}
// The question of a mission (choice_pad.hpp). The thumbs fly all the while, so it is as strict as under ARM TRACE: still for half a second, then one stroke.
bool window(){
    constexpr WORD sides=left|right;
    int swept=0;
    for(unsigned seed=1;seed<=6;++seed) for(unsigned which:{3u,1u,2u}){
        // Walking and aiming on while it comes and stands there: every way a thumb goes, to the sides as well, and pauses that are too short.
        std::mt19937 r{seed};
        const auto u=[&](float a,float b){return std::uniform_real_distribution<float>{a,b}(r);};
        Cabin c;
        c.fly(which);
        XrVector2f to[2]{};
        float next[2]{},pause=2,over=0,window_=u(.5f,2);
        for(float t=0;t<60;t+=c.dt){
            if(t>window_){c.question=!c.question;window_=t+(c.question?u(4,12):u(.3f,1));}
            if(t>pause){over=t+u(.1f,.40f);pause=over+u(.6f,3);next[0]=next[1]=over;}
            for(int i=0;i<2;++i){
                if(t>next[i]){
                    next[i]=t+u(.1f,.8f);
                    const float a=u(0,6.283f),n=i || u(0,1)<.7f?1.f:.6f;
                    to[i]=u(0,1)<.4f?XrVector2f{u(0,1)<.5f?-1.f:1.f,0}:XrVector2f{n*std::cos(a),n*std::sin(a)};
                    if(i && which==3 && u(0,1)<.3f) to[i]={};      // alone it would be a stop, and the stroke after that an answer
                }
                const auto goal=t<over?XrVector2f{}:to[i];
                auto& v=c.hand[i].thumb;
                const float most=c.dt/.06f,dx=goal.x-v.x,dy=goal.y-v.y,n=std::hypot(dx,dy);
                if(n<=most) v=goal;else v={v.x+dx/n*most,v.y+dy/n*most};
                // The hand whose stick is on its mount does nothing.
                if(!(which>>i&1)) v={};
            }
            c.step();
            swept+=std::abs(c.hand[0].thumb.x)>.9f || std::abs(c.hand[1].thumb.x)>.9f;
            REQUIRE(!(c.pad.wButtons&sides));
        }
    }
    REQUIRE(swept>20000);
    for(unsigned which:{3u,1u,2u}) for(int i:{0,1}) for(float x:{-1.f,1.f}){
        Cabin c;
        c.fly(which);
        const WORD says=x<0?left:right;
        auto& thumb=c.hand[i].thumb;
        // Held to that side since before it came; let go for less than half a second; slowly.
        thumb={x,0};c.run(.5f);c.question=true;c.clear();c.run(2);REQUIRE(!c.presses(sides));
        thumb={};c.run(.35f);thumb={x,0};c.run(1);REQUIRE(!c.presses(sides));
        thumb={};c.run(.7f);for(float t=0;t<1.4f;t+=c.dt){thumb={x*std::min(1.f,t/1.2f),0};c.step();}       // .4 s from the edge of the middle (.35) to where it would count (.7): .3 is the most
        REQUIRE(!c.presses(sides));
        // The other thumb walks or aims on: nor then.
        thumb={};c.hand[1-i].thumb={0,1};c.run(.8f);thumb={x,0};c.run(.5f);REQUIRE(!c.presses(sides));
        // Stopped, and one stroke: that is the answer, once, with nothing beside it, even with a trigger pulled and a GRIP closed.
        thumb=c.hand[1-i].thumb={};c.run(.1f);c.hand[1-i].trigger=1;
        if(which>>(1-i)&1) c.squeeze(1-i,.9f);
        c.run(.7f);c.clear();
        bool alone=true;
        for(float t=0;t<1.2f;t+=c.dt){thumb={x*std::min(1.f,t/.06f),0};c.step();alone=alone && (!(c.pad.wButtons&sides) || (c.pad.wButtons==says && !c.pad.bLeftTrigger && !c.pad.bRightTrigger));}
        REQUIRE(alone && c.presses(sides)==1 && c.presses(says)==1 && !c.levels && !c.views);
        // Gone: that thumb does nothing until it has been back, and then it flies.
        c.hand[1-i].trigger=0;if(which>>(1-i)&1) c.squeeze(1-i,.1f);c.question=false;c.clear();c.run(.3f);REQUIRE(!c.presses(sides));
    }
    // Without a window no thumb of such a hand is that key, not with the left upper button and not with the menu button of a wand.
    for(int how=0;how<3;++how) for(float x:{-1.f,1.f}){
        Cabin c;
        c.fly();c.hand[0].upper=how==1;c.hand[0].menu=c.hand[1].menu=how==2;c.run(.4f);c.squeeze(1,.9f);c.run(.2f);c.clear();
        c.hand[0].thumb={x,0};c.run(.4f);c.hand[0].thumb={};c.run(.1f);c.hand[0].thumb={x,.5f};c.run(.4f);REQUIRE(!c.presses(sides) && (c.pad.wButtons&RB));
    }
    std::printf("  the question of a mission: %d pictures with a thumb far to a side while flying, no answer; 12 strokes after a stop, 12 answers\n",swept);
    return true;
}
// Ten minutes of two busy hands: every squeeze that is meant goes where it began, and nothing else goes anywhere.
bool long_(){
    int meant=0,fired=0,wrong=0,lost=0,taken=0,meantTake=0,mixed=0;
    for(unsigned seed=1;seed<=4;++seed){
        std::mt19937 r{seed};
        const auto u=[&](float a,float b){return std::uniform_real_distribution<float>{a,b}(r);};
        Cabin c;
        c.fly();
        struct Busy {float rest=.15f,noise{},next=1,at=-1,to{},rise{},hold{},press=-1,pull=-1,jerk{},far_=2;bool zone{},began{};int shots{},takes{};} b[2];
        bool was[2]{},took[2]{};
        for(float t=0;t<150;t+=c.dt){
            for(int i=0;i<2;++i){
                auto& s=b[i];
                auto& h=c.hand[i];
                s.rest+=(u(.05f,.45f)-s.rest)*c.dt*.7f;s.noise+=(u(-.05f,.05f)-s.noise)*.2f;
                if(t>s.far_ && s.at<0){s.zone=!s.zone;s.far_=t+u(.8f,4);s.next=std::max(s.next,t+.4f);}   // to a lever and away
                h.zone=s.zone;
                float x=s.rest+s.noise;
                // The thumb and the trigger, and what they do to the fingers.
                if(s.press<0 && s.pull<0 && s.at<0 && u(0,1)<c.dt*.8f){(u(0,1)<.6f?s.press:s.pull)=t;s.jerk=u(.1f,.45f);}
                if(s.press>=0){
                    const float a=t-s.press;h.lower=a<.17f;x+=s.jerk*std::clamp(a/.05f,0.f,1.f)*std::clamp((.28f-a)/.08f,0.f,1.f);
                    if(a>.6f) s.press=-1;
                }
                if(s.pull>=0){
                    const float a=t-s.pull;h.trigger=a<.5f?std::min(1.f,a/.05f):0;x+=.6f*s.jerk*std::clamp(a/.05f,0.f,1.f)*std::clamp((.16f-a)/.04f,0.f,1.f);
                    if(a>1) s.pull=-1;
                }
                // And a squeeze that is meant.
                if(s.at<0 && t>s.next && s.press<0 && s.pull<0){
                    s.at=t;s.to=u(.8f,1);s.rise=u(.05f,.13f);s.hold=u(.25f,1.5f);s.began=s.zone;s.shots=s.takes=0;++(s.zone?meantTake:meant);
                }
                if(s.at>=0){
                    const float a=t-s.at;
                    x=std::max(x,s.rest+(s.to-s.rest)*std::clamp(a/s.rise,0.f,1.f)*std::clamp((s.rise+s.hold+.1f-a)/.1f,0.f,1.f));
                    if(a>s.rise+s.hold+.1f) x=std::min(x,.12f);
                    if(a>s.rise+s.hold+.3f){
                        if(s.began){taken+=s.takes==1;lost+=s.takes!=1;mixed+=s.shots;}else{fired+=s.shots==1;lost+=s.shots!=1;mixed+=s.takes;}
                        s.at=-1;s.next=t+u(.4f,2);
                    }
                }
                h.grip=std::clamp(x,0.f,1.f);
            }
            c.step();
            for(int i=0;i<2;++i){
                const bool on=(c.pad.wButtons&(i?RB:LB))!=0,takes=c.d.side[i].grip.takes;
                if(on && !was[i]){if(b[i].at<0) ++wrong;else ++b[i].shots;}
                if(takes && !took[i] && b[i].at>=0) ++b[i].takes;
                was[i]=on;took[i]=takes;
            }
        }
    }
    std::printf("  %d shots meant: %d went; %d levers meant: %d taken; not once or twice: %d; one for the other: %d; not meant at all: %d\n",meant,fired,meantTake,taken,lost,mixed,wrong);
    REQUIRE(meant>150 && meantTake>150 && !wrong && !mixed && !lost);
    return true;
}
}
int main(){
    struct {const char* name;bool (*run)();} all[]{{"journey",journey},{"power",power},{"table",table},{"curve",curve},{"same",same},{"layer",layer},
                                                   {"grip",grip},{"zone",zone},{"first",first},{"held",held},{"unseen",unseen_},{"window",window},{"long",long_}};
    bool ok=true;
    for(const auto& t:all){const bool good=t.run();std::printf("%-8s %s\n",t.name,good?"ok":"FAILED");std::fflush(stdout);ok=ok && good;}
    return ok?0:1;
}
