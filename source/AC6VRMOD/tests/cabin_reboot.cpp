// Cockpit functions of 2026-12-22 (AC6仕様.txt "変更と追加"): the ejection
// ring (system menu), the starter lamp, the emergency camera timeline and
// REBOOT STANDBY. Pure CPU logic, no D3D.
#include "cabin_eject.hpp"
#include "cabin_emergency.hpp"
#include "coop_reboot.hpp"
#include "ignition.hpp"
#include "seat_home.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <vector>

#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"cabin_reboot line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)

using namespace ac6;

namespace {
// Identity anchor at the tracking origin: seat point -> XR hand position.
XrPosef anchor(){XrPosef p{};p.orientation.w=1;return p;}
Vec xrFor(Vec seat){return {seat.x,seat.y-eyePoint.y,2+eyePoint.z-seat.z};}
HandInput hand(Vec seat,float pressure,bool force=true){
    HandInput h{};
    h.position=xrFor(seat);
    h.pressure=pressure;
    h.tracked=true;
    h.force=force;
    return h;
}

void eject(){
    const auto panel=anchor();
    const bool free[2]{false,false};
    const float dt=1.f/90;
    // The conversion used by the seat.
    {
        auto h=hand(EjectHandle::grip,0);
        auto p=h.inSeat(panel);
        CHECK(std::abs(p.x-EjectHandle::grip.x)<1e-5f && std::abs(p.y-EjectHandle::grip.y)<1e-5f &&
              std::abs(p.z-EjectHandle::grip.z)<1e-5f);
    }
    auto pull=[&](EjectHandle& e,int side,bool force,float on,float hold,unsigned& pulses){
        HandInput hs[2]{};
        hs[1-side]=hand({.4f,.6f,.2f},0,force);
        hs[side]=hand(EjectHandle::grip,0,force);
        e.update(hs,panel,dt,true,free);
        CHECK(e.hover && e.owner<0 && e.pulse<0);
        hs[side].pressure=on;
        e.update(hs,panel,dt,true,free);
        CHECK(e.owner==side && e.travel==0);
        pulses=0;
        for(int k=1;k<=30;++k){
            hs[side]=hand(plus(EjectHandle::grip,{0,.0025f*k,0}),hold,force);
            e.update(hs,panel,dt,true,free);
            CHECK(e.owner==side);
            if(e.pulse>=0){CHECK(e.pulse==side && e.travel==1);++pulses;}
            CHECK(std::abs(e.travel-std::min(1.f,.0025f*k/EjectHandle::stroke))<1e-4f);
        }
        return hs[side];
    };
    // Index force: 10% grabs, a hold at 6% keeps it (off at 5%).
    {
        EjectHandle e;
        unsigned pulses=0;
        auto last=pull(e,0,true,.10f,.06f,pulses);
        CHECK(pulses==1);
        CHECK(std::abs(e.offset().y-EjectHandle::stroke)<1e-6f);
        HandInput hs[2]{last,{}};
        hs[0].pressure=.05f;
        e.update(hs,panel,dt,true,free);
        CHECK(e.owner<0 && e.travel==0 && e.pulse<0);
        // 9.9% does not grab.
        hs[0]=hand(EjectHandle::grip,.099f);
        e.update(hs,panel,dt,true,free);
        CHECK(e.owner<0);
    }
    // Squeeze controllers: 75% on, 45% off. The other hand works the same.
    {
        EjectHandle e;
        HandInput hs[2]{};
        hs[1]=hand(EjectHandle::grip,.74f,false);
        e.update(hs,panel,dt,true,free);
        CHECK(e.owner<0 && e.hover);
        unsigned pulses=0;
        pull(e,1,false,.75f,.46f,pulses);
        CHECK(pulses==1);
    }
    // A hand on a lever never takes the ring; outside the sphere nothing happens.
    {
        EjectHandle e;
        HandInput hs[2]{hand(EjectHandle::grip,.5f),{}};
        const bool lever[2]{true,false};
        e.update(hs,panel,dt,true,lever);
        CHECK(e.owner<0 && !e.hover);
        hs[0]=hand(plus(EjectHandle::grip,{0,0,EjectHandle::capture+.001f}),0);
        e.update(hs,panel,dt,true,free);
        hs[0].pressure=.5f;
        e.update(hs,panel,dt,true,free);
        CHECK(e.owner<0 && !e.hover);
    }
    // Disabled (startup, pause, lost seat), a bad frame time, a sideways
    // drift or a push down all drop the grip. A grip held through a
    // disabled frame has to open before it grabs again.
    for(int fault=0;fault<5;++fault){
        EjectHandle e;
        HandInput hs[2]{hand(EjectHandle::grip,0),{}};
        e.update(hs,panel,dt,true,free);
        hs[0].pressure=.3f;
        e.update(hs,panel,dt,true,free);
        CHECK(e.owner==0);
        hs[0]=hand(plus(EjectHandle::grip,{0,.02f,0}),.3f);
        e.update(hs,panel,dt,true,free);
        CHECK(e.travel>.3f);
        switch(fault){
        case 0: e.update(hs,panel,dt,false,free);break;
        case 1: e.update(hs,panel,.25f,true,free);break;
        case 2: hs[0]=hand(plus(EjectHandle::grip,{EjectHandle::lateral+.001f,.02f,0}),.3f);e.update(hs,panel,dt,true,free);break;
        case 3: hs[0]=hand(plus(EjectHandle::grip,{0,-.065f,0}),.3f);e.update(hs,panel,dt,true,free);break;
        case 4: e.cancel();break;
        }
        CHECK(e.owner<0 && e.travel==0 && e.pulse<0);
        hs[0]=hand(EjectHandle::grip,.3f);
        e.update(hs,panel,dt,true,free);
        if(fault==0 || fault==1 || fault==4) CHECK(e.owner<0); // must open first
        hs[0].pressure=0;
        e.update(hs,panel,dt,true,free);
        hs[0].pressure=.3f;
        e.update(hs,panel,dt,true,free);
        CHECK(e.owner==0);
    }
    // Untracked or non-finite input never grabs.
    {
        EjectHandle e;
        HandInput hs[2]{hand(EjectHandle::grip,.5f),{}};
        hs[0].tracked=false;
        e.update(hs,panel,dt,true,free);
        CHECK(e.owner<0);
        hs[0]=hand(EjectHandle::grip,std::numeric_limits<float>::quiet_NaN());
        e.update(hs,panel,dt,true,free);
        CHECK(e.owner<0);
    }
    std::puts("PASS ejection ring: force 10/5 %, squeeze 75/45 %, one pulse per stroke, lever hands, faults");
}

// The ring lies between the thighs of the pilot. Hands off the levers rest on
// the legs, squeeze by habit and go back to work: the menu must never open.
void rest(){
    const auto panel=anchor();
    const bool free[2]{false,false};
    const float dt=1.f/90;
    // Upper surface of the legs and lap of the rendered pilot at the stock
    // seat, x to either side (measured on PLT02 posed by ac6::Pilot).
    struct Leg {float z,x[5],y[5];};
    constexpr Leg legs[]={
        {-.05f,{.03f,.06f,.09f,.12f,.15f},{.568f,.491f,.567f,.564f,.519f}},
        { .00f,{.03f,.06f,.09f,.15f,.18f},{.453f,.461f,.500f,.506f,.494f}},
        { .05f,{.03f,.06f,.09f,.12f,.15f},{.391f,.453f,.477f,.504f,.500f}},
        { .10f,{.06f,.09f,.12f,.15f,.18f},{.452f,.485f,.500f,.501f,.497f}},
        { .15f,{.06f,.09f,.12f,.15f,.18f},{.376f,.361f,.530f,.536f,.528f}},
        { .20f,{.09f,.10f,.12f,.15f,.18f},{.391f,.450f,.518f,.516f,.528f}},
        { .25f,{.12f,.13f,.15f,.18f,.19f},{.396f,.450f,.509f,.515f,.500f}},
        { .30f,{.12f,.13f,.15f,.18f,.24f},{.400f,.450f,.494f,.494f,.490f}},
        { .35f,{.12f,.15f,.18f,.21f,.24f},{.471f,.483f,.473f,.483f,.491f}},
    };
    std::vector<Vec> palms;
    float nearest=1;
    for(const auto& l:legs) for(int k=0;k<5;++k) for(float s:{-1.f,1.f}){
        // Grip pose origin: a palm 30 mm over the surface.
        palms.push_back({s*l.x[k],l.y[k]+.030f,l.z});
        const Vec d=minus(palms.back(),EjectHandle::grip);
        nearest=std::min(nearest,std::sqrt(dot(d,d)));
    }
    CHECK(nearest>EjectHandle::capture+.03f);
    // The same hands on the legs of every size of the pilot: these stand on hips that sit deeper or higher (Pilot::seated).
    for(const int cm:bodysize::kCm){
        const float size=float(cm)/190,full=.285f+.177f,hips=.285f+.177f*size;
        float least=1;
        for(const Vec p:palms){
            const Vec d=minus({p.x*size,hips+(p.y-full)*size,-.210f+(p.z+.210f)*size},EjectHandle::grip);
            least=std::min(least,std::sqrt(dot(d,d)));
        }
        std::printf("  %d cm: a palm on the legs is %.0f mm or more from the ring\n",cm,double(least*1000));
        CHECK(least>EjectHandle::capture+.03f);
    }
    const std::vector<Vec> work{grips[0],grips[1],SeatHome::nearest({.28f,.39f,.08f}),
        Ignition::buttons[Ignition::Arm],Ignition::buttons[Ignition::BattCentre],Ignition::buttons[Ignition::Starter]};
    unsigned moves=0;
    int side=0;
    EjectHandle e;
    HandInput hs[2]{};
    auto step=[&](Vec p,float pressure){
        hs[side]=hand(p,pressure);
        hs[1-side]=hand({side?-.4f:.4f,.6f,.2f},0);
        e.update(hs,panel,dt,true,free);
        CHECK(e.pulse<0);
    };
    auto length=[](Vec d){return std::sqrt(dot(d,d));};
    // Squeeze at rest: out of reach, no tick. Then to a control and back in
    // 10 mm steps, holding the squeeze, or squeezing anew on every step.
    for(side=0;side<2;++side) for(Vec palm:palms) for(Vec to:work) for(int habit=0;habit<2;++habit){
        e.reset();
        step(palm,0);step(palm,.6f);
        CHECK(!e.hover && e.owner<0 && e.entered<0);
        const Vec d=minus(to,palm);
        const int n=int(length(d)/.010f)+1;
        for(int k=0;k<=2*n;++k){
            const Vec p=plus(palm,scale(d,k<=n?float(k)/n:2-float(k)/n));
            if(habit) step(p,0);
            step(p,.6f);
        }
        ++moves;
    }
    // From leg to leg, straight through the ring, with the hand closed: it
    // was squeezed outside, so it takes nothing.
    side=0;
    for(Vec a:palms) for(Vec b:palms){
        e.reset();
        for(int k=0;k<=30;++k){
            // Sag down to the grip in the middle of the way.
            const float t=k/30.f,sag=4*t*(1-t);
            Vec p=plus(scale(a,1-t),scale(b,t));
            p=plus(scale(p,1-sag),scale(EjectHandle::grip,sag));
            step(p,.6f);
            CHECK(e.owner<0);
        }
    }
    // Squeezed on the ring by accident: only a pull of the full stroke counts.
    // Sideways, forward, back, down, a shake and an early release do not.
    for(Vec dir:{Vec{1,0,0},Vec{-1,0,0},Vec{0,0,1},Vec{0,0,-1},Vec{0,-1,0},Vec{.8f,.6f,0},Vec{-.8f,.6f,0}}){
        e.reset();
        step(EjectHandle::grip,0);step(EjectHandle::grip,.6f);
        CHECK(e.owner==0);
        for(int k=1;k<=60;++k) step(plus(EjectHandle::grip,scale(dir,.005f*k)),.6f);
        CHECK(e.owner<0 && e.travel==0);
    }
    e.reset();
    step(EjectHandle::grip,0);step(EjectHandle::grip,.6f);
    for(int k=0;k<400;++k) step(plus(EjectHandle::grip,{.02f*std::sin(k*.9f),.0265f*(1+std::sin(k*.7f)),.02f*std::cos(k*.5f)}),.6f);
    step(plus(EjectHandle::grip,{0,.054f,0}),.6f);
    CHECK(e.owner==0 && e.travel<1);
    step(plus(EjectHandle::grip,{0,.054f,0}),0);
    step(plus(EjectHandle::grip,{0,.10f,0}),0);
    CHECK(e.owner<0);
    // In combat both hands are latched on the sticks. Whatever they do, the
    // ring is out of the game.
    e.reset();
    const bool sticks[2]{true,true};
    for(int k=0;k<4000;++k){
        const float a=k*.37f;
        for(int i=0;i<2;++i)
            hs[i]=hand(plus(k%3?grips[i]:EjectHandle::grip,{.12f*std::sin(a),.12f*std::cos(1.7f*a),.12f*std::sin(2.3f*a)}),k%5?.9f:0.f);
        e.update(hs,panel,dt,true,sticks);
        CHECK(e.pulse<0 && e.owner<0 && !e.hover && e.entered<0 && e.grabbed<0);
    }
    std::printf("PASS ring at rest: palms on the legs %.0f mm or more away (reach %.0f), %u moves to the controls and back\n",
                nearest*1000,EjectHandle::capture*1000,moves);
}

// Events for the controller vibration.
void touch(){
    const auto panel=anchor();
    const bool free[2]{false,false},lever[2]{true,false};
    const float dt=1.f/90;
    EjectHandle e;
    HandInput hs[2]{};
    int in=0,held=0;
    auto at=[&](float out,float pressure,const bool (&busy)[2],bool tracked=true){
        hs[0]=hand(plus(EjectHandle::grip,{out,0,0}),pressure);
        hs[0].tracked=tracked;
        hs[1]=hand({.4f,.6f,.2f},0);
        e.update(hs,panel,dt,true,busy);
        CHECK((e.entered<0 || e.entered==0) && (e.grabbed<0 || e.grabbed==0));
        in+=e.entered==0;held+=e.grabbed==0;
    };
    at(-.20f,0,free);CHECK(!in);
    // One tick, however much the hand trembles at the edge or drops out.
    for(int k=0;k<90;++k) at(-EjectHandle::capture+(k&1?.004f:-.004f),0,free,k%7!=6);
    CHECK(in==1 && !held);
    at(-.05f,0,free);at(0,0,free);
    CHECK(in==1 && !held);
    // One on the grab, none while holding or letting go.
    for(int k=0;k<20;++k) at(0,.6f,free);
    at(0,0,free);
    CHECK(in==1 && held==1);
    // Again after the hand was well away, and on every new grab.
    at(-EjectHandle::rearm-.005f,0,free);at(-.05f,0,free);at(0,.6f,free);
    CHECK(in==2 && held==2);
    // A hand on a lever feels nothing.
    e.reset();in=held=0;
    at(-.20f,0,lever);for(int k=0;k<20;++k) at(-.20f+.01f*k,k&1?.6f:0,lever);
    CHECK(!in && !held);
    std::puts("PASS ring ticks: one within reach, one per grab, none at a trembling edge or for a lever hand");
}

void starter(){
    // Blink: 0.70 s period, lit in the first half (with short ramps), dim
    // but visible in the other half.
    CHECK(Ignition::blink(.175)>.99f && Ignition::blink(.36)<.1f && Ignition::blink(.36)>0 &&
          Ignition::blink(.875)>.99f && Ignition::blink(0)<.1f);
    Ignition g;
    CHECK(g.starterLamp(0)==0); // switches down: unlit
    // Dark until the very last switch, whichever that is.
    for(int last=0;last<Ignition::switches;++last){
        for(int k=0;k<Ignition::switches;++k) g.travel[k]=k!=last;
        CHECK(!g.ready() && g.starterLamp(.175)==0);
        g.travel[last]=.99f;
        CHECK(!g.ready() && g.starterLamp(.175)==0);
        g.travel[last]=1;
        CHECK(g.ready());
    }
    CHECK(g.ready() && g.starterLamp(.175)>.9f && g.starterLamp(.36)<.1f);
    g.startEnabled=false;
    CHECK(g.starterLamp(.175)==0); // REBOOT STANDBY
    g.startEnabled=true;
    g.travel[Ignition::Starter]=.5f;
    CHECK(g.starterLamp(.36)==1); // a pressed cap is lit
    g.travel[Ignition::Starter]=0;
    // The ejection ring requests the pause with its own hand.
    g.legacyPause=false;
    CHECK(g.pauseHand()<0);
    g.requestPause(1);
    CHECK(g.pausePulse && g.pauseHand()==1);
    g.reset();
    CHECK(!g.legacyPause && !g.pausePulse && g.pauseHand()<0 && !g.ready());
    // Restart: the switches stay up, the machine powers up again.
    for(int k=0;k<Ignition::switches;++k) g.travel[k]=1;
    g.reboot();
    CHECK(g.powered && g.ready() && g.travel[Ignition::Starter]==0 && !g.legacyPause && g.starterLamp(0)==0);
    std::puts("PASS starter lamp: dark until all switches up, then red blink; eject pause hand; reboot");
}

void emergency(){
    using E=EmergencyCamera;
    constexpr E::Time s=E::second,t0=5*s;
    E e;
    e.step(t0,false);
    CHECK(e.phase==E::Phase::Normal && !e.dark() && e.intensity(t0)==0);
    e.step(t0+1,true);
    // The panels go out one after another within the first second; the supply is gone.
    CHECK(e.phase==E::Phase::Blackout && e.dark() && e.intensity(t0+1)>.95f && e.intensity(t0+s)==0 && e.supply(t0+1)==0 && e.supply(t0+9*s)==0);
    CHECK(e.pictured(t0+s/2) && !e.pictured(t0+2*s) && std::abs(e.running(t0+1+4*s)-4)<1e-4f);
    e.step(t0+1+E::delay-1,true);
    CHECK(e.phase==E::Phase::Blackout);
    const auto on=t0+1+E::delay;
    e.step(on,true);
    CHECK(e.phase==E::Phase::Camera && e.intensity(on)==0 && e.seconds(on)==0);
    // The supply swells weakly, fails, and holds. The panels follow: the front one, then the rest.
    CHECK(e.supply(on+s*24/100)>.5f && e.supply(on+s*24/100)<.7f && e.supply(on+s*6/10)<.01f && e.supply(on+3*s)==1);
    CHECK(e.intensity(on+s)==0 && !e.pictured(on+s) && e.pictured(on+s*12/10));
    CHECK(std::abs(e.intensity(on+s*19/10)-.5f*E::spare)<1e-4f && std::abs(e.intensity(on+4*s)-E::spare)<1e-4f && e.intensity(on+60*s)==e.intensity(on+4*s));
    {
        // Never more than three times a second up and down again: the light on the whole cabin.
        int ups=0;
        bool up=false;
        for(int i=0;i<400;++i){
            const float v=e.supply(on+i*s/100);
            if(!up && v>.35f){up=true;++ups;} else if(up && v<.15f) up=false;
        }
        CHECK(ups==2);
    }
    CHECK(std::abs(e.running(on+s)-11)<1e-3f);
    CHECK(std::abs(e.seconds(on+2*s)-2)<1e-4f);
    // Restart: black first, then one ordinary power-up edge.
    const auto up=on+30*s;
    e.step(up,false);
    CHECK(e.phase==E::Phase::Reboot && e.dark() && !e.restartEdge && std::abs(e.cameraRan-30)<1e-3f);
    CHECK(e.intensity(up)<=E::spare && e.intensity(up+s*3/10)==0 && e.supply(up+s)<.01f && e.pictured(up+s/5) && !e.pictured(up+s/2));
    e.step(up+E::rebootBlack-1,false);
    CHECK(e.phase==E::Phase::Reboot && !e.restartEdge);
    e.step(up+E::rebootBlack,false);
    CHECK(e.phase==E::Phase::Normal && e.restartEdge && !e.dark());
    e.step(up+E::rebootBlack+1,false);
    CHECK(!e.restartEdge);
    // A restart before the camera came on also goes through Reboot.
    e.step(up+2*s,true);
    e.step(up+3*s,false);
    CHECK(e.phase==E::Phase::Reboot && e.cameraRan==0 && e.intensity(up+3*s)==0 && e.supply(up+3*s)==0 && !e.pictured(up+3*s));
    // Down again during the black: back to the blackout, timer restarts.
    e.step(up+3*s+s/2,true);
    CHECK(e.phase==E::Phase::Blackout && e.since==up+3*s+s/2);
    // Alone: no camera and no switches, however long. After three seconds the lamp, which goes with the shutdown.
    {
        E solo;
        solo.step(t0,true,true);
        int ups=0;
        bool lit=false;
        for(int i=1;i<=6000;++i){
            const auto now=t0+i*s/100;
            solo.step(now,true,true);
            const float v=solo.supply(now);
            CHECK(solo.phase==E::Phase::Blackout && solo.lampOf(i%LampsBack::lamps,now,true)==0 && (i<=300?v==0:i<450 || v>.999f));
            CHECK(i<=105 || (solo.intensity(now)==0 && !solo.pictured(now)));
            CHECK(solo.settled()==(i>=200));
            if(!lit && v>.35f){lit=true;++ups;} else if(lit && v<.15f) lit=false;
        }
        CHECK(ups==2);
        const auto back=t0+61*s;
        solo.step(back,false,true);
        CHECK(solo.phase==E::Phase::Reboot && !solo.settled() && solo.supply(back)==1 && solo.supply(back+s)<.01f && solo.intensity(back)==0 && !solo.pictured(back+s/5));
        solo.step(back+E::rebootBlack,false,true);
        CHECK(solo.phase==E::Phase::Normal && solo.restartEdge);
        // Down with a squad: as before, also when it has only just been left.
        E squad;
        squad.step(t0,true);squad.step(t0+E::delay,true);
        CHECK(squad.phase==E::Phase::Camera);
        squad.step(t0+E::delay+s,true,true);
        CHECK(squad.phase==E::Phase::Camera && squad.settled());
    }
    // Time going backwards resets.
    e.step(up,true);
    CHECK(e.phase==E::Phase::Normal);
    std::puts("PASS emergency camera: 10 s blackout, the supply comes on in two steps, 1.2 s black on restart");
}

void standby(){
    using R=RebootStandby;
    constexpr R::Time ms=1'000'000;
    R r;
    CHECK(!r.step(ms,0,R::Ally{7,1}).active);
    auto at=[&](R::Time t,float d,R::Id who=7){return r.step(t,1,R::Ally{who,d});};
    auto v=at(1000*ms,5);
    CHECK(v.active && v.inRange && !v.ready && v.progress==0);
    for(R::Time t=1100;t<=3500;t+=100) v=at(t*ms,5);
    CHECK(!v.ready && std::abs(v.progress-.5f)<1e-5f && v.percent()==50);
    // Out of range drains at the same rate, without clearing.
    for(R::Time t=3600;t<=4500;t+=100) v=at(t*ms,13);
    CHECK(!v.inRange && std::abs(v.progress-.3f)<1e-5f);
    // An AC that sways about one edge: the meter goes one way only.
    {
        R w;
        float before=0;
        for(int k=0;k<40;++k){
            const auto x=w.step((1000+100*k)*ms,1,R::Ally{7,k%2?9.7f:11.8f});
            CHECK(x.inRange==(k>0) && x.progress>=before && !x.ready);
            before=x.progress;
        }
        for(int k=0;k<40;++k){
            const auto x=w.step((5000+100*k)*ms,1,R::Ally{7,k%2?10.2f:12.3f});
            CHECK(!x.inRange && x.progress<=before);
            before=x.progress;
        }
    }
    // A pause in the updates counts at most 200 ms.
    v=at(18000*ms,5);
    CHECK(std::abs(v.progress-.34f)<1e-5f);
    for(R::Time t=18100;v.progress<1;t+=100) v=at(t*ms,4,9);
    CHECK(v.ready && v.percent()==100 && v.rescuer==9);
    // READY latches: the helper may leave.
    v=r.step(40000*ms,1,std::nullopt);
    CHECK(v.ready && !v.inRange && v.rescuer==9);
    // A new shutdown starts from zero.
    v=r.step(40100*ms,2,R::Ally{9,3});
    CHECK(v.active && !v.ready && v.progress==0);
    // The radius boundary and bad distances.
    R b;
    CHECK(b.step(ms,1,R::Ally{3,R::radius}).inRange);
    // In at 10 m, out at 12 m, and in between as it was.
    CHECK(b.step(2*ms,1,R::Ally{3,R::radius+.01f}).inRange && b.step(2*ms,1,R::Ally{3,R::leave}).inRange);
    CHECK(!b.step(2*ms,1,R::Ally{3,R::leave+.01f}).inRange && !b.step(2*ms,1,R::Ally{3,R::radius+.01f}).inRange);
    CHECK(b.step(2*ms,1,R::Ally{3,R::radius}).inRange && !b.step(2*ms,1,std::nullopt).inRange);
    CHECK(!b.step(2*ms,1,R::Ally{3,R::leave}).inRange && b.step(2*ms,1,R::Ally{3,1}).inRange);
    CHECK(!b.step(2*ms,2,R::Ally{3,R::leave}).inRange && b.step(2*ms,1,R::Ally{3,1}).inRange); // another shutdown
    CHECK(!b.step(3*ms,1,R::Ally{3,-1}).inRange);
    CHECK(!b.step(4*ms,1,R::Ally{3,std::numeric_limits<float>::quiet_NaN()}).inRange);
    CHECK(!b.step(5*ms,1,R::Ally{0,1}).inRange);
    CHECK(!b.step(6*ms,0,R::Ally{3,1}).active && !b.step(7*ms,1,std::nullopt).ready);
    // The numbers themselves. Two bodies keep each other 7.8 m apart, and one may stand higher than the other: a friend who is
    // stopped by the wreck fills the meter all the same, on level ground and with 6 m between their feet. One who stands off does
    // not, however long he stays.
    for(const float at_:{7.8f,std::hypot(7.8f,6.f),10.f,10.1f,12.f}){
        R c;R::View x;
        for(int k=0;k<=50;++k){x=c.step((1000+100*k)*ms,1,R::Ally{7,at_});CHECK(k==50 || !x.ready);}
        CHECK(at_<=10.f?x.ready && x.rescuer==7:!x.ready && !x.inRange && x.progress==0);
    }
    for(const float away:{12.f,12.1f}){R c;CHECK(c.step(1000*ms,1,R::Ally{7,9.f}).inRange);CHECK(c.step(1100*ms,1,R::Ally{7,away}).inRange==(away<=12.f));}
    std::puts("PASS reboot standby: in at 10 m, out at 12 m, 5 s, drain, 200 ms gap cap, latch, new shutdown, bad distances");
}
} // namespace

int main(){
    eject();
    rest();
    touch();
    starter();
    emergency();
    standby();
}
