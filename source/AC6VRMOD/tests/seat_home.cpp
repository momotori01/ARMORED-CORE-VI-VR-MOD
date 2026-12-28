// Seat home position (AC6仕様.txt "ホームポジションの調整"): the lever, the
// travel limits, the head limits against the cabin, the pilot on the moved
// seat, the ejection ring and the settings file. Pure CPU logic, no D3D.
#include "lean_hand.hpp"
#include "seat_home.hpp"
#include "cabin_eject.hpp"
#include "pilot.hpp"
#include <cstdio>
#include <cstdlib>
#include <limits>

#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"seat_home line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
using namespace ac6;

namespace {
float length(Vec v){return std::sqrt(dot(v,v));}
bool same(Vec a,Vec b,float e=2e-6f){return length(minus(a,b))<e;}
struct Views {XrView eye[2]{{XR_TYPE_VIEW},{XR_TYPE_VIEW}};};
// A head at `head` (tracking space) turned by `yaw`.
Views views(Vec head,float yaw=0){
    Views v;
    for(int i=0;i<2;++i){
        v.eye[i].pose.orientation={0,std::sin(yaw/2),0,std::cos(yaw/2)};
        v.eye[i].pose.position=plus(head,rotate(v.eye[i].pose.orientation,{i?.032f:-.032f,0,0}));
        v.eye[i].fov={-.8f,.8f,.8f,-.8f};
    }
    return v;
}
Vec mid(const Pair& p){return scale(plus(p.eye[0].cabin.position,p.eye[1].cabin.position),.5f);}
// A hand at a point of the recentred seat frame (stock seat metres).
HandInput hand(const XrPosef& panel,Vec p,float pressure,bool force){
    HandInput h{};
    const Vec d=Camera{}.fromXR(minus(p,eyePoint));
    h.position=plus(panel.position,rotate(panel.orientation,plus(d,{0,0,2})));
    h.rotation=panel.orientation;
    h.pressure=pressure;
    h.tracked=h.oriented=true;
    h.force=force;
    return h;
}
const bool freeHands[2]{false,false};
// The lever by itself, from the stock place: what it does is the same from anywhere.
struct Lever:SeatHome {Lever(){place({});}};
const Vec corners[]={{0,SeatTravel::up,SeatTravel::front},{0,SeatTravel::up,SeatTravel::back(SeatTravel::up)},
                     {0,SeatTravel::down,SeatTravel::front},{0,SeatTravel::down,SeatTravel::back(SeatTravel::down)},
                     {0,0,SeatTravel::back(0)},{0,0,SeatTravel::front},{0,.05f,-.02f}};

void travel(){
    // Continuous, idempotent, inside the measured first contacts with a margin.
    Vec last=SeatTravel::clamp({.5f,-.2f,-.2f});
    for(int k=0;k<=4000;++k){
        const float a=k*.01f;
        const Vec at{.3f*std::sin(a),.13f*std::sin(.7f*a),.12f*std::cos(1.3f*a)};
        const Vec p=SeatTravel::clamp(at);
        CHECK(p.x==0 && p.y>=SeatTravel::down && p.y<=SeatTravel::up && p.z<=SeatTravel::front && p.z>=SeatTravel::back(p.y));
        CHECK(same(SeatTravel::clamp(p),p,1e-9f));
        if(k) CHECK(length(minus(p,last))<.0045f);
        last=p;
    }
    // BACKLOG 103: 20 cm to the front and the back of the usual place, 15 up and down, at every height the same.
    constexpr Vec rest=SeatTravel::rest;
    CHECK(same(SeatHome{}.position,rest) && rest.x==0 && rest.y==0);
    for(float y:{-.15f,-.07f,0.f,.11f,.15f}) for(float z:{-.20f,-.1f,0.f,.12f,.20f}) CHECK(same(SeatTravel::clamp(plus(rest,{0,y,z})),plus(rest,{0,y,z})));
    CHECK(same(SeatTravel::clamp({0,-1,1}),plus(rest,{0,-.15f,.20f})) && same(SeatTravel::clamp({0,1,-1}),plus(rest,{0,.15f,-.20f})));
    // Where the pilot of 42l stood at an end stop (8 December): each of them is inside now, with room on every side.
    for(Vec was:{Vec{0,-.036f,.030f},Vec{0,-.036f,.0015f},Vec{0,.0143f,-.0152f},Vec{0,.0796f,.030f}})
        for(Vec more:{Vec{0,.05f,0},Vec{0,-.05f,0},Vec{0,0,.10f},Vec{0,0,-.10f}}) CHECK(same(SeatTravel::clamp(plus(plus(rest,was),more)),plus(plus(rest,was),more)));
    CHECK(same(SeatTravel::clamp({0,std::numeric_limits<float>::quiet_NaN(),0}),rest));
    std::puts("PASS travel: continuous clamp, 20 cm to the front and the back, 15 cm up and down");
}

void lever(){
    for(int side=0;side<2;++side) for(bool force:{false,true}) for(float yaw:{0.f,.9f}){
        Lever s;
        const float on=force?.10f:.75f,hold=force?.06f:.46f,off=force?.05f:.45f;
        Views v=views({.3f,1.2f,-.4f},yaw);
        Seat seat;
        auto rest=seat.locate(1,{},v.eye,1);
        CHECK(rest && same(mid(*rest),{}));
        const auto panel=rest->panel;
        const Vec bar=SeatHome::nearest({.28f,.36f,.08f}),grab=plus(bar,{.01f,.03f,-.02f});
        HandInput h[2]{};
        h[side]=hand(panel,grab,0,force);
        s.update(h,panel,true,freeHands);
        CHECK(s.hover && s.owner<0);
        h[side].pressure=on-.01f;s.update(h,panel,true,freeHands);CHECK(s.owner<0);
        h[side].pressure=on;s.update(h,panel,true,freeHands);
        CHECK(s.owner==side && same(s.position,{}) && !s.moved());
        // Ladder: the hand goes down and back, the head goes up and forward.
        // Sideways motion is ignored. The hand stays put in the cabin.
        Vec before{};
        for(int k=1;k<=60;++k){
            const Vec raw=plus(grab,{.0004f*k,-.001f*k,-.0004f*k});
            h[side]=hand(panel,raw,hold,force);
            s.update(h,panel,true,freeHands);
            CHECK(s.owner==side && same(s.position,{0,.001f*k,.0004f*k}));
            Limits l;l.home=s.position;
            auto p=seat.locate(1+k,{},v.eye,1,l);
            CHECK(p && same(mid(*p),s.position) && same(p->home,s.position));
            const Vec inCabin=h[side].inSeat(p->anchor());
            CHECK(std::abs(inCabin.y-grab.y)<3e-6f && std::abs(inCabin.z-grab.z)<3e-6f);
            CHECK(length(minus(mid(*p),before))<.0013f);
            before=mid(*p);
        }
        // Release: neither the seat nor the view moves, then or later.
        const Vec kept=s.position;
        h[side].pressure=off;s.update(h,panel,true,freeHands);
        CHECK(s.owner<0 && same(s.position,kept,1e-9f) && s.moved() && !s.moved());
        for(int k=0;k<20;++k){
            h[side]=hand(panel,plus(grab,{0,.02f*k,.01f*k}),off,force);
            s.update(h,panel,true,freeHands);
            CHECK(same(s.position,kept,1e-9f) && !s.moved());
        }
        // Lean, turn and recentre: the head returns to the home position.
        Limits l;l.home=s.position;
        v=views({.4f,1.25f,-.45f},yaw+.5f);
        auto leaned=seat.locate(200,{},v.eye,1,l);
        CHECK(leaned && !same(mid(*leaned),kept,.02f));
        seat.recenter();
        auto reset=seat.locate(201,{},v.eye,1,l);
        CHECK(reset && same(mid(*reset),kept));
        CHECK(std::abs(reset->eye[0].cabin.forward.x)<1e-5f && reset->eye[0].cabin.forward.z>.9999f);
    }
    std::puts("PASS lever: both hands, Index force and squeeze, ladder motion, no jump, recentre to home");
}

void stops(){
    const auto panel=XrPosef{{0,0,0,1},{0,0,-2}};
    const Vec grab=SeatHome::nearest({.28f,.36f,.08f});
    // Pull 60 cm in each direction and come back. The seat waits at the stop
    // until the hand is back at the lever, and never steps.
    for(Vec dir:{Vec{0,1,0},Vec{0,-1,0},Vec{0,0,1},Vec{0,0,-1},Vec{0,.7f,.7f},Vec{0,-.7f,.7f},Vec{0,.7f,-.7f}}){
        Lever s;
        HandInput h[2]{{},hand(panel,grab,0,true)};
        s.update(h,panel,true,freeHands);
        h[1].pressure=.5f;s.update(h,panel,true,freeHands);
        CHECK(s.owner==1);
        Vec last=s.position;
        for(int k=1;k<=400;++k){
            const float d=.003f*(k<=200?k:400-k);
            h[1]=hand(panel,plus(grab,scale(dir,d)),.5f,true);
            s.update(h,panel,true,freeHands);
            CHECK(s.owner==1 && same(s.position,SeatTravel::clamp(scale(dir,-d)),1e-6f));
            CHECK(length(minus(s.position,last))<.0035f);
            if(k==200) CHECK(!same(s.position,scale(dir,-d),.2f));
            last=s.position;
            // The rendered glove stays on the bar, also past the stop.
            GlovePose g;
            g.update(h[1],Pair::shifted(panel,s.position));
            CHECK(g.visible);
            s.hold(g);
            CHECK(g.basis.usable() && same(g.basis.position,SeatHome::nearest(g.basis.position),1e-5f) && same(g.basis.position,s.contact));
        }
        CHECK(same(s.position,{},2e-6f));
    }
    std::puts("PASS stops: clamped at every end, no step, back in the hand at the lever");
}

void faults(){
    const auto panel=XrPosef{{0,0,0,1},{0,0,-2}};
    const Vec grab=SeatHome::nearest({.28f,.36f,.08f});
    auto held=[&](SeatHome& s,HandInput (&h)[2]){
        h[0]={};h[1]=hand(panel,grab,0,true);
        s.update(h,panel,true,freeHands);
        h[1].pressure=.5f;s.update(h,panel,true,freeHands);
        h[1]=hand(panel,plus(grab,{0,-.03f,0}),.5f,true);
        s.update(h,panel,true,freeHands);
        CHECK(s.owner==1 && same(s.position,{0,.03f,0}));
    };
    for(int fault=0;fault<7;++fault){
        Lever s;
        HandInput h[2];
        held(s,h);
        const bool stick[2]{false,true};
        const auto good=h[1];
        switch(fault){
        case 0: h[1].tracked=false;s.update(h,panel,true,freeHands);break;
        case 1: h[1].pressure=std::numeric_limits<float>::quiet_NaN();s.update(h,panel,true,freeHands);break;
        case 2: h[1].position.y=std::numeric_limits<float>::infinity();s.update(h,panel,true,freeHands);break;
        case 3: h[1].force=false;h[1].pressure=.9f;s.update(h,panel,true,freeHands);break;
        case 4: s.update(h,panel,false,freeHands);break; // shutdown, cut scene, no hands
        case 5: s.cancel();break;                        // recentre, focus loss
        case 6: s.update(h,panel,true,stick);break;
        }
        CHECK(s.owner<0 && same(s.position,{0,.03f,0}) && s.moved());
        // Still squeezed and far away: no motion, no new grip before a release.
        h[1]=good;
        h[1].position.y+=.05f;
        s.update(h,panel,true,freeHands);
        s.update(h,panel,true,freeHands);
        CHECK(s.owner<0 && same(s.position,{0,.03f,0}) && !s.moved());
    }
    // Nor does one that began while there was nothing to take: the lever and the ring want an open hand first.
    {
        Lever lever;
        EjectHandle ring;
        HandInput l[2]{{},hand(panel,grab,0,true)},r[2]{hand(panel,EjectHandle::grip,0,true),{}};
        const auto step=[&](bool on,float closed){
            l[1].pressure=r[0].pressure=closed;
            lever.update(l,panel,on,freeHands);
            ring.update(r,panel,.01f,on,freeHands);
        };
        step(true,0);step(false,0);step(false,.5f);
        for(int k=0;k<20;++k){step(true,.5f);CHECK(lever.owner<0 && ring.owner<0);}
        step(true,0);step(true,.5f);
        CHECK(lever.owner==1 && ring.owner==0);
        // An open hand loses nothing by a moment without them.
        step(true,0);step(false,0);step(true,0);step(true,.5f);
        CHECK(lever.owner==1 && ring.owner==0);
    }
    // A press that starts away from the lever never takes it.
    Lever s;
    HandInput h[2]{{},hand(panel,plus(grab,{SeatHome::capture+.002f,0,0}),0,true)};
    s.update(h,panel,true,freeHands);CHECK(!s.hover);
    h[1].pressure=.5f;s.update(h,panel,true,freeHands);
    h[1]=hand(panel,grab,.5f,true);s.update(h,panel,true,freeHands);
    CHECK(s.owner<0);
    // Neither stick, nor the ejection ring at any seat position, is in reach.
    for(Vec g:grips) CHECK(length(minus(g,SeatHome::nearest(g)))>SeatHome::capture+.15f);
    for(Vec c:corners){
        for(float size:{bodysize::of(0),bodysize::of(6)}){
        const Vec ring=plus(EjectHandle::grip,Pilot::seated(c,size).seat);
        CHECK(length(minus(ring,SeatHome::nearest(ring)))>SeatHome::capture+EjectHandle::capture);
        }
    }
    std::puts("PASS faults: lost hand, bad value, source change, disabled, cancelled, stick hand, late reach");
}

void tap(){
    const auto panel=XrPosef{{0,0,0,1},{0,0,-2}};
    const Vec grab=SeatHome::nearest({.28f,.36f,.08f});
    constexpr XrTime frame=11'111'111;
    for(bool force:{false,true}) for(int side=0;side<2;++side){
        const float on=force?.10f:.75f,off=force?.05f:.45f;
        // How long it is held, how far the hand goes in between, and whether it comes back.
        struct Case {int frames;Vec way;bool back,tap;};
        for(const auto& c:{Case{1,{},false,true},Case{20,{},false,true},Case{53,{},false,true},Case{55,{},false,false},
                           Case{20,{0,-.014f,0},false,true},Case{20,{.014f,0,0},false,true},Case{20,{0,-.016f,0},false,false},
                           Case{20,{0,.06f,.06f},true,false},Case{20,{.05f,0,0},true,false}}){
            SeatHome s;
            s.place({0,.02f,.01f});
            const Vec was=s.position,raw=minus(grab,was);
            HandInput h[2]{};
            XrTime t=1'000'000'000;
            const auto go=[&](Vec p,float pressure){h[side]=hand(panel,p,pressure,force);s.update(h,panel,true,freeHands,t+=frame);return s.tapped();};
            CHECK(!go(raw,0) && !go(raw,on) && s.owner==side);
            Vec last{};
            for(int k=1;k<=c.frames;++k){
                const float part=c.back?1-std::abs(2.f*k/c.frames-1):float(k)/c.frames;
                last=scale(c.way,part);
                CHECK(!go(plus(raw,last),on) && s.owner==side);
            }
            CHECK(go(plus(raw,last),off)==c.tap && s.owner<0 && !s.tapped());
            if(c.tap) CHECK(same(s.position,was,1e-9f) && !s.moved());      // as if nothing had touched it
            for(int k=0;k<5;++k) CHECK(!go(plus(raw,last),0));
        }
    }
    // Only a hand that opens says it: none that is lost, taken over by a stick, or stopped.
    for(int fault=0;fault<5;++fault){
        Lever s;
        HandInput h[2]{{},hand(panel,grab,0,true)};
        XrTime t=1'000'000'000;
        s.update(h,panel,true,freeHands,t+=frame);
        h[1].pressure=.5f;s.update(h,panel,true,freeHands,t+=frame);
        CHECK(s.owner==1);
        const bool stick[2]{false,true};
        if(fault==0){h[1].tracked=false;s.update(h,panel,true,freeHands,t+=frame);}
        if(fault==1){h[1].force=false;h[1].pressure=0;s.update(h,panel,true,freeHands,t+=frame);}
        if(fault==2) s.update(h,panel,false,freeHands,t+=frame);
        if(fault==3) s.cancel();
        if(fault==4){h[1].pressure=0;s.update(h,panel,true,stick,t+=frame);}
        CHECK(s.owner<0 && !s.tapped());
        h[1]=hand(panel,grab,0,true);
        s.update(h,panel,true,freeHands,t+=frame);
        CHECK(!s.tapped());
    }
    std::puts("PASS tap: half a second without a pull, either hand, Index and squeeze, five ends that are none");
}

void lookUp(){
    constexpr XrTime frame=11'111'111;
    // The pitch and the turn of the head in degrees, over the seconds since the lever was let go.
    const auto when=[&](auto pitch,auto turn,auto place){
        LookUp l;
        XrTime t=5'000'000'000,from=t;
        l.ask(t);
        for(int k=0;k<900;++k,t+=frame){
            const float s=float(double(t-from)*1e-9),p=pitch(s)*.0174533f,y=turn(s)*.0174533f;
            if(l.step(t,place(s),{std::sin(y)*std::cos(p),std::sin(p),-std::cos(y)*std::cos(p)})){CHECK(!l.waits());return s;}
        }
        CHECK(!l.waits());
        return -1.f;
    };
    const auto none=[](float){return 0.f;};
    const auto here=[](float){return Vec{0,1.2f,0};};
    const auto about=[](float a,float b){return std::abs(a-b)<.03f;};
    CHECK(about(when(none,none,here),.26f));                                                        // looks ahead already
    CHECK(about(when([](float s){return std::min(0.f,-50+100*s);},none,here),.75f));               // half a second to look up
    // Up and still turning back from the lever for a whole second: the way at the end of it.
    CHECK(about(when([](float s){return std::min(0.f,-50+200*s);},[](float s){return 40*std::max(0.f,1-s);},here),1.22f));
    // The back comes up from the reach for a whole second, 0.2 m/s. The last 20 mm of it, a tenth of a second, may count as still.
    const float leaned=when(none,none,[](float s){return Vec{.2f*std::max(0.f,1-s),1.2f,0};});
    CHECK(leaned>1.14f && leaned<1.28f);
    CHECK(when([](float){return -30.f;},none,here)<0);                                              // looks down for good
    CHECK(about(when([](float){return -20.f;},none,here),.26f) && about(when([](float){return 40.f;},none,here),.26f)); // sits low, lies back
    CHECK(about(when([](float s){return 1.2f*std::sin(9*s);},[](float s){return 1.2f*std::cos(7*s);},here),.26f));   // nobody is quite still
    LookUp l;
    CHECK(!l.step(1,{},{0,0,-1}));
    l.ask(1);l.cancel();
    CHECK(!l.waits() && !l.step(2,{},{0,0,-1}));
    std::puts("PASS look up: ahead at once, from the lever, turning, leaning, lying back; never while looking down");
}

void headLimits(){
    // The head is the head, wherever the seat stands: the same way from home at every place, until a face is near (tests/head_room.cpp).
    for(Vec home:corners){
        Seat s;
        Limits l;
        l.home=home;
        CHECK(s.locate(1,{},views({}).eye,1,l));
        Vec last=home;
        for(int k=0;k<3000;++k){
            const float t=k*.004f,reach=k%2?.75f:.2f;
            const Vec lean{reach*std::sin(1.1f*t),reach*std::sin(.83f*t),reach*std::sin(.57f*t)};
            const auto q=s.locate(2+k,{},views(lean).eye,1,l);
            CHECK(q);
            const Vec at=mid(*q);
            if(k%2==0) CHECK(same(at,plus(home,{lean.x,lean.y,std::max(-headroom::headrest,-lean.z)}),1e-5f));
            CHECK(at.z>=home.z-headroom::headrest-1e-5f && same(q->home,home,1e-9f));
            // World camera, optical camera and cabin move by the same amount.
            for(int i=0;i<2;++i){
                const auto& e=q->eye[i];
                CHECK(same(e.camera.position,e.optical.position,1e-9f) && same(e.camera.position,e.cabin.position,1e-6f));
            }
            last=at;
        }
    }
    Seat s;
    auto v=views({});
    Limits bad;
    for(Vec h:{Vec{0,std::numeric_limits<float>::quiet_NaN(),0},Vec{0,.5f,0}}){
        bad.home=h; // a picture without the shift instead of no picture
        auto p=s.locate(1,{},v.eye,1,bad);
        CHECK(p && same(mid(*p),{}) && same(p->home,{},1e-9f));
    }
    // Scaled worlds: the shift is in metres of the cabin.
    Limits scaled;scaled.unitsPerMetre=2.5f;scaled.home={0,.05f,.02f};
    Camera base;base.right={0,0,-1};base.forward={1,0,0};base.position={10,20,30};
    auto p=s.locate(1,base,v.eye,1,scaled);
    CHECK(p);
    const Vec m=scale(plus(p->eye[0].camera.position,p->eye[1].camera.position),.5f);
    CHECK(same(m,{10+.05f,20+.125f,30},1e-5f) && same(mid(*p),{0,.05f,.02f}));
    std::puts("PASS head: it is where it is at every place of the seat, same shift for world and cabin");
}

void pilotOnSeat(){
    // Every size of the pilot at every end of the seat: the soles on the pedals, the pedals on their rails, no leg more than 7 %
    // longer than it is, both hands on the sticks.
    float knee=0,slid=0,chest=0;
    Vec calm{};
    const int kept=bodysize::step;
    for(int step=0;step<int(bodysize::kCm.size());++step) for(Vec home:corners) for(bool native:{false,true}) for(int pose=0;pose<3;++pose){
        bodysize::step=step;
        const float size=bodysize::scale();
        CHECK(std::abs(size-bodysize::kCm[size_t(step)]/190.f)<1e-6f);
        Seat s;
        Limits l;l.home=home;
        auto v=views({});
        auto p=s.locate(1,{},v.eye,1,l);
        CHECK(p);
        GlovePose g[2]{};
        for(int i=0;i<2;++i) if(pose){
            g[i].update(hand(p->panel,minus(pose==1?grips[i]:Vec{i?.28f:-.2f,.45f,.08f},home),.5f,true),p->anchor());
            CHECK(g[i].visible);
            if(pose==1) g[i].onHandle(i,{});
        }
        Pilot body{};
        body.nativeHands=native;
        body.update(*p,g);
        // Hands on the sticks do not pull the chest, and the open collar, under eyes that look down (BACKLOG 115).
        const Vec neck=body.bone[1].at({0,.52f,0});
        if(!pose) calm=neck;
        if(pose==1) chest=std::max(chest,length(minus(neck,calm)));
        const auto in=Pilot::seated(home,size);
        const float pedals=in.pedals;
        CHECK(pedals<=0 && pedals>=Pilot::pedalBack);
        slid=std::min(slid,pedals);
        // The hips stand on the cushion that is drawn: this much over it in the suit.
        CHECK(same(body.bone[0].p,plus(in.seat,{0,.285f+.177f*size+in.up,-.210f}),1e-5f) && in.hips.y>.2219f);
        for(int i=0;i<2;++i){
            const float side=i?1.f:-1.f;
            const Vec at=Pilot::ankle(i,pedals,size);
            const Vec foot=body.bone[5+5*i].at({side*.169634f,-.888631f,-.082694f});
            CHECK(same(foot,at,1e-4f)); // still on the pedal
            const Vec root=body.bone[0].at({side*.114288f,-.059385f,0});
            knee=std::max(knee,length(minus(at,root))/size);
            if(pose==1){
                const Vec wrist=body.bone[3+5*i].at({side*.586532f,.065954f,-.074236f});
                const Vec goal=native?Pilot::nativeWrist(g[i],i):Pilot::cuff(g[i],i);
                CHECK(same(wrist,goal,1e-4f)); // both hands still reach the sticks
            }
        }
    }
    // The pedals never step under a seat that slides, nor when it is raised.
    for(int step:{0,3,6}) for(float y:{-.15f,0.f,.15f}){
        auto last=Pilot::seated({0,y,SeatTravel::rear},bodysize::of(step));
        for(float z=SeatTravel::rear;z<=SeatTravel::front;z+=.001f){
            const auto now=Pilot::seated({0,y,z},bodysize::of(step));
            CHECK(now.pedals>=last.pedals-1e-5f && now.pedals-last.pedals<.0012f && now.seat.z>=last.seat.z-1e-5f && now.seat.z-last.seat.z<.0012f);
            last=now;
        }
    }
    CHECK(knee<.926f*Pilot::legGive && slid<-.30f && chest<.01f);
    bodysize::step=kept;
    std::printf("PASS pilot: 150 to 190 cm, hands on the sticks and feet on the pedals at every end, longest leg %.0f of 925 mm, pedals up to %.0f cm back, chest %.0f mm to the sticks\n",1000*knee,-100*slid,1000*chest);
}

void ring(){
    // The ring is grabbed where it is drawn: the seat frame plus the shift.
    for(Vec home:corners){
        Seat s;
        Limits l;l.home=home;
        auto v=views({.1f,1.1f,.2f},.4f);
        auto p=s.locate(1,{},v.eye,1,l);
        CHECK(p);
        const Vec seat=Pilot::seated(home,bodysize::scale()).seat,drawn=plus(EjectHandle::grip,seat);
        EjectHandle e;
        HandInput h[2]{};
        auto at=[&](Vec cabin,float pressure){
            h[0]=hand(p->panel,minus(cabin,home),pressure,true);
            CHECK(same(h[0].inSeat(p->anchor()),cabin,3e-6f));
            e.update(h,Pair::shifted(p->panel,minus(home,seat)),1.f/90,true,freeHands);
        };
        at(plus(drawn,{0,-(EjectHandle::capture-.002f),0}),0);CHECK(e.hover);
        at(plus(drawn,{0,-(EjectHandle::capture+.002f),0}),0);CHECK(!e.hover);
        at(drawn,0);at(drawn,.5f);CHECK(e.owner==0);
        int pulses=0;
        for(int k=0;k<=12;++k){at(plus(drawn,{0,EjectHandle::stroke*k/10.f,0}),.5f);pulses+=e.pulse==0;}
        CHECK(pulses==1 && e.travel==1);
    }
    std::puts("PASS ring: grip sphere and stroke follow the seat");
}

void sticks(){
    // Moving the seat with one hand must not deflect the stick in the other.
    Levers levers;
    Seat s;
    auto v=views({});
    Vec home{};
    auto pair=*s.locate(1,{},v.eye,1);
    HandInput h[2]{hand(pair.panel,grips[0],0,true),{}};
    levers.update(h,pair);
    h[0].pressure=.5f;levers.update(h,pair);
    CHECK(levers.side[0].latched);
    h[0]=hand(pair.panel,plus(grips[0],{.03f,0,.02f}),.5f,true);
    h[0].rotation=Handle::times(h[0].rotation,leansWith({.03f,0,.02f}));
    levers.update(h,pair);
    const auto axis=levers.side[0].axis;
    CHECK(axis.x>.1f && axis.y>.05f);
    for(int k=1;k<=40;++k){
        const Vec next=SeatTravel::clamp({0,.002f*k,.001f*k});
        Limits l;l.home=next;
        pair=*s.locate(1+k,{},v.eye,1,l);
        levers.shift(minus(next,home));
        home=next;
        levers.update(h,pair);
        CHECK(levers.side[0].latched && std::abs(levers.side[0].axis.x-axis.x)<1e-4f && std::abs(levers.side[0].axis.y-axis.y)<1e-4f);
    }
    std::puts("PASS sticks: a held stick keeps its deflection while the seat moves");
}

void file(const std::filesystem::path& dir){
    std::error_code e;
    std::filesystem::create_directories(dir,e);
    const auto path=dir/L"AC6VR.seat.ini";
    std::filesystem::remove(path,e);
    SeatHomeFile f{path};
    CHECK(!f.load() && !SeatHomeFile{}.enabled() && !SeatHomeFile{}.save({}) && !SeatHomeFile{}.load());
    for(Vec c:corners){
        CHECK(f.save(c));
        auto r=SeatHomeFile{path}.load(); // as the next start would
        CHECK(r && same(*r,c,.0001f) && !std::filesystem::exists(path.wstring()+L".new"));
    }
    const std::string good=SeatHomeFile::text({0,.0412f,-.0123f});
    CHECK(good=="[SeatHome]\nHeight=0.0412\nForward=-0.1123\n");       // from the usual place
    auto r=SeatHomeFile::parse("; note\r\n[Other]\r\nHeight=0.5\r\n[SeatHome]\r\nForward=0.0100\r\nHeight=0.0200\r\n");
    CHECK(r && same(*r,plus(SeatTravel::rest,{0,.02f,.01f})));
    r=SeatHomeFile::parse("[SeatHome]\nHeight=0.9\nForward=-0.9\n"); // out of range: the nearest end
    CHECK(r && same(*r,SeatTravel::clamp({0,.9f,-.9f})));
    for(auto bad:{"","[SeatHome]\n","[SeatHome]\nHeight=0.01\n","[SeatHome]\nHeight=x\nForward=0\n","Height=0\nForward=0\n",
                  "[SeatHome]\nHeight=nan\nForward=0\n","[SeatHome]\nHeight=0.01m\nForward=0\n","[SeatHome]\nHeight=12\nForward=0\n"})
        CHECK(!SeatHomeFile::parse(bad));
    // A folder that does not exist: reported, nothing thrown.
    CHECK(!SeatHomeFile{dir/L"missing"/L"AC6VR.seat.ini"}.save({}));
    std::filesystem::remove(path,e);
    std::puts("PASS file: round trip, damaged and out of range content, missing folder");
}
} // namespace

int main(int argc,char** argv){
    travel();
    lever();
    stops();
    faults();tap();lookUp();
    headLimits();
    pilotOnSeat();
    ring();
    sticks();
    file(argc>1?std::filesystem::path(argv[1]):std::filesystem::temp_directory_path()/L"ac6vr-seat-home-test");
    return 0;
}
