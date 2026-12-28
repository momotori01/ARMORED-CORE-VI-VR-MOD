#pragma once
#include "finger_push.hpp"
#include "start_deck.hpp"

namespace ac6 {
struct Ignition {
    // The stock switches of the interior, left to right: the LEFT, PILOT and
    // RIGHT tabs with the ARM and RDY keys on the left panel, the three BATT
    // toggles on the right deck. The starter is the orange key on the lower
    // right lip of the centre display.
    enum Slot : int { TabLeft, TabPilot, TabRight, Arm, Rdy, BattLeft, BattCentre, BattRight, Starter, Count };
    static constexpr int switches=Starter;   // all of them, in any order, before the starter
    // Supplied interior, in metres; the three toggles where start_deck.hpp puts them.
    static constexpr Vec buttons[Count]={
        {-.469135f,.533239f,.361524f},{-.442055f,.533239f,.361524f},{-.415405f,.533239f,.361524f},
        {-.381991f,.529991f,.372488f},{-.355345f,.529991f,.372488f},
        {StartDeck::at[0],.544226f,StartDeck::pin},{StartDeck::at[1],.544226f,StartDeck::pin},{StartDeck::at[2],.544226f,StartDeck::pin},
        {.262215f,.479688f,.484774f}
    };
    static constexpr Vec push[Count]={
        {0,-.6707f,.74171f},{0,-.6707f,.74171f},{0,-.6707f,.74171f},
        {0,-.6707f,.74171f},{0,-.6707f,.74171f},
        {0,-.999979f,.0065f},{0,-.999979f,.0065f},{0,-.999979f,.0065f},
        {0,0,1}
    };
    // The left keys and starter stand 3.03 and 7.10 mm above their panels.
    // A toggle tip travels along a 34.27 mm radius through 0.23 radians. A tab
    // (BACKLOG 168) stands up by tabAngle about its rod while it is off, and
    // lies flat, as in the stock cabin, once it is on. That is as far up as a
    // finger that goes into the slope still pushes it down, and not further up.
    // It slides along under that finger, which goes in 5 mm.
    static constexpr float capDepth[Count]={.0050f,.0050f,.0050f,.0026f,.0026f,.00091f,.00091f,.00091f,.006f};
    static constexpr float tabRod[2]={.524063f,.371228f},tabAngle=.70f; // y, z of the rod
    static Vec faceMotion(int k,float t){
        Vec shift=scale(push[k],capDepth[k]*t);
        // Chord of the moving pin, within 0.23 mm of the rendered arc.
        if(k>=BattLeft && k<=BattRight) shift=plus(shift,scale({0,.0065f,.999979f},.007811f*t));
        return shift;
    }
    // Where a finger works them. The tabs, the keys and the toggles stand 27, 27 and 32 mm apart. A tab that is off stands 13 mm out of the
    // slope of the panel, and its upper side lies level there: it is pushed down, from above onto that or from the seat into the slope, and
    // nothing else moves it, least of all a finger that comes up under it. A toggle is pushed down, or over ahead, as it goes.
    static constexpr float tabFlat[2]={.5316f,.3665f};  // that upper side, over the rod: y, z. It stays there as the tab goes down
    static constexpr float tabSide=.0099f+PushSpot::seam,keySide=.0097f+PushSpot::seam,pinSide=.0045f+PushSpot::round;
    static constexpr std::array<PushSpot,Count+6> spots{{
        {TabLeft,buttons[TabLeft],push[TabLeft],tabSide,.0135f,.0130f,.0130f},
        {TabPilot,buttons[TabPilot],push[TabPilot],.0135f,.0133f,.0130f,.0130f},
        {TabRight,buttons[TabRight],push[TabRight],.0133f,tabSide,.0130f,.0130f},
        {Arm,buttons[Arm],push[Arm],keySide,.0133f,.015f,.015f},
        {Rdy,buttons[Rdy],push[Rdy],.0133f,keySide,.015f,.015f},
        {BattLeft,buttons[BattLeft],push[BattLeft],pinSide,pinSide,.0110f,.0110f,false,fingerfeel::rise,0,true},
        {BattCentre,buttons[BattCentre],push[BattCentre],pinSide,pinSide,.0110f,.0110f,false,fingerfeel::rise,0,true},
        {BattRight,buttons[BattRight],push[BattRight],pinSide,pinSide,.0110f,.0110f,false,fingerfeel::rise,0,true},
        {Starter,buttons[Starter],push[Starter],.0168f,.0168f,.0172f,.0172f},
        {TabLeft,{buttons[TabLeft].x,tabFlat[0],tabFlat[1]},{0,-1,0},tabSide,.0135f,.0110f,.0050f},
        {TabPilot,{buttons[TabPilot].x,tabFlat[0],tabFlat[1]},{0,-1,0},.0135f,.0133f,.0110f,.0050f},
        {TabRight,{buttons[TabRight].x,tabFlat[0],tabFlat[1]},{0,-1,0},.0133f,tabSide,.0110f,.0050f},
        {BattLeft,{buttons[BattLeft].x,.5340f,StartDeck::pin-.0038f},{0,0,1},pinSide,pinSide,.022f,.016f,true},
        {BattCentre,{buttons[BattCentre].x,.5340f,StartDeck::pin-.0038f},{0,0,1},pinSide,pinSide,.022f,.016f,true},
        {BattRight,{buttons[BattRight].x,.5340f,StartDeck::pin-.0038f},{0,0,1},pinSide,pinSide,.022f,.016f,true}
    }};
    // The monitor comes up in step with the start sound (docs/boot_picture.md), in seconds of `seconds`: the picture stands and the
    // controls are live at pictureAt, then the instruments, and nothing of it is left at endAt.
    static constexpr float pictureAt=3.75f,endAt=6.1f;
    // Before that the current comes up (BACKLOG 159): from the button to the first swell of the sound, where `seconds` is below 0. The lamps
    // of the cabin come on one after another, the centre display goes through its instruments, and each of them has its relay.
    static constexpr float lead=2.75f;
    static constexpr int relays=6;
    static constexpr float relayFirst=.24f,relayEach=.33f;      // from the button: as the rows of bootTest (boot_picture.hpp)
    // After REBOOT and after a recovery the same in two seconds, for there is a fight outside: the sound begins with the first picture of it
    // (BACKLOG 172) and rings on for three seconds more.
    static constexpr float shortPicture=2.f,shortEnd=4.1f;
    float travel[Count]{};
    bool hover[Count]{},powered{},pausePulse{};
    // Shot down: the switches stay as they are (BACKLOG 146), it is their lamps that go out. A finger that is on one has to come again.
    void trip(){mine[0]=mine[1]=false;}
    // The power goes off, by REBOOT. What is up stays up, and the start that follows is the short one.
    void cut(){
        bool keep[switches];
        for(int k=0;k<switches;++k) keep[k]=travel[k]==1;
        reset();
        for(int k=0;k<switches;++k) travel[k]=keep[k]?1.f:0.f;
        brief=true;
    }
    void raise(){for(int k=0;k<switches;++k) travel[k]=1;}
    unsigned asleep{};   // switches without current, a bit each: they give way, but do not stay up
    bool started{}; // for one update: the starter button has just switched the power on
    bool sounds{};  // for one update: now the start sound begins
    int relay=-1;   // for one update: this one has just closed. Else -1
    // The seat ejection handle owns the system menu once it is mapped. Without
    // it the starter keeps the legacy role of a pause key after power-up.
    bool legacyPause=true;
    // Cleared while a restart has not been authorised (REBOOT STANDBY).
    // The switches still latch, only the starter waits.
    bool startEnabled=true;
    // The light in the cabin, the clock of the monitor's picture, and how much of the outside is there: 1 only from pictureAt on.
    float light{},seconds{},reveal{};

    bool ready() const {
        for(int k=0;k<switches;++k) if(travel[k]!=1) return false;
        return true;
    }
    // What each hand has just worked, for one update: a switch that latched or came to its stop, or the starter where it counts. Else -1.
    int worked[2]{-1,-1};
    int pauseHand() const {
        if(!pausePulse) return -1;
        if(pauseOwner>=0) return pauseOwner;
        for(int i=0;i<2;++i)
            if(fingers[i].held && slot(i)==Starter) return i;
        return -1;
    }
    // One update only, from the ejection handle. Cleared by the next update.
    void requestPause(int hand){
        if(hand<0 || hand>1) return;
        pausePulse=true;
        pauseOwner=hand;
    }
    // The starter lamp, 0 (unlit) .. 1. Dark until all the switches latch,
    // then a red blink until power-up. A pressed cap is fully lit.
    static constexpr double blinkSeconds=.70;
    static float blink(double seconds){
        double phase=seconds/blinkSeconds;
        phase-=std::floor(phase);
        // Square wave with a short ramp, so a single dropped frame cannot
        // read as a second flash. Lit for the first half of each period.
        float on=float(std::clamp((.5-std::abs(phase-.25)*2.)*10.,0.,1.));
        return .08f+.92f*on;
    }
    float starterLamp(double at) const {
        if(travel[Starter]>0 && !powered) return 1;
        if(slowly() && seconds<0) return std::min(-seconds/.30f,1.f);      // it has been taken: no blink any more, until the monitor comes
        if(powered || !ready() || !startEnabled) return 0;
        return blink(at);
    }
    void reset(){
        const bool legacy=legacyPause;
        *this=Ignition{};
        legacyPause=legacy;
    }
    // Restart after a confirmed recovery: keep the latched switches, power
    // up immediately and replay the monitor from black, the short way.
    void reboot(){
        cut();
        powered=true;
    }
    void running(){
        reset();
        powered=true;
        for(int k=0;k<switches;++k) travel[k]=1;
        light=reveal=1;
        seconds=endAt;
        elapsed=lead+endAt;
    }
    bool done() const {return seconds>=endAt;}
    // The long power-up, up to its end.
    bool slowly() const {return powered && !brief && !done();}
    void release(){
        for(auto& f:fingers) f.gone();
        for(auto& s:stay) s={};
        mine[0]=mine[1]=false;
        worked[0]=worked[1]=-1;
        pausePulse=started=sounds=false;
        relay=-1;
        pauseOwner=-1;
        for(int k=0;k<Count;++k){
            hover[k]=false;
            if(k==Starter || travel[k]<1) travel[k]=0;
        }
    }

    static Vec fingertip(const GlovePose& glove,int side){
        // Sample the outer index seam of the open glove. Both bend weights at
        // this vertex are 1. Use the same two joints and mirror as cockpit.cpp.
        auto bend=[](XrVector2f p,float a){
            float c=std::cos(a),s=std::sin(a);
            return XrVector2f{p.x*c-p.y*s,p.x*s+p.y*c};
        };
        float curl=glove.index-.55f;
        auto d=bend({451.01f-409,88.23f-28},1.25f*curl);
        d=bend({d.x+54,d.y+24},1.02f*curl);
        auto& b=glove.basis;
        Vec local=plus(scale(b.right,(side?-1.f:1.f)*(d.y-53)),
                       plus(scale(b.up,97-51.5f),scale(b.forward,d.x+12)));
        return plus(b.position,scale(local,.00064f*bodysize::scale()));
    }

    // The end of the index finger of a hand that is free and points. `on`: while it pushes, the finger may close further, as a hand
    // that holds a controller does without meaning it.
    static std::optional<Vec> point(const GlovePose& g,int side,bool on=false){
        if(!g.visible || !g.basis.usable() || g.actuator[3]!=0 || !(g.index>=0 && g.index<=(on?.75f:.45f))) return {};
        return fingertip(g,side);
    }
    // The switch that the finger of this hand is on, or in front of; -1.
    int slot(int hand) const {return fingers[hand].over<0?-1:spots[size_t(fingers[hand].over)].key;}
    bool busy(int hand) const {return fingers[hand].busy();}
    // One of the toggles before the right stick, and it is up already.
    bool toggled(int hand) const {const int k=slot(hand);return k>=BattLeft && k<=BattRight && travel[k]==1;}
    // For the hand that is drawn.
    Vec aside(int hand) const {return fingers[hand].aside;}
    FingerTouch touch(int hand) const {
        const auto& f=fingers[hand];
        if(!f.on) return {};
        const auto& s=spots[size_t(f.over)];
        const bool overRod=f.over>=Count && s.key<=TabRight;
        return {true,overRod?s.face:plus(s.face,faceMotion(s.key,travel[s.key])),s.push,f.depth};
    }

    // Once per stereo pair, after GlovePose::update/onHandle, with the hands as they are: what is done to the drawn ones comes after.
    void update(const GlovePose (&poses)[2],float dtSeconds){
        pausePulse=false;
        started=false;
        pauseOwner=-1;
        worked[0]=worked[1]=-1;
        for(auto& h:hover) h=false;
        for(int i=0;i<Count;++i) if(i==Starter || travel[i]<1) travel[i]=0;
        if(!(dtSeconds>0 && std::isfinite(dtSeconds))){release();return;}
        animate(dtSeconds);
        if(dtSeconds>.2f){
            // A long picture: the hands start again, the current has come all the same.
            const bool sound=sounds;
            const int closed=relay;
            release();
            sounds=sound;
            relay=closed;
            return;
        }
        const bool startAllowed=startEnabled && ready() &&
                                (!powered || (legacyPause && reveal==1));
        unsigned clicked=0;
        for(int i=0;i<2;++i){
            auto& f=fingers[i];
            f.step(point(poses[i],i,f.on),spots,poses[i].sway);
            const int k=slot(i);
            const bool able=k>=0 && (k==Starter?startAllowed && !(fingers[1-i].held && slot(1-i)==Starter):travel[k]!=1);
            if(f.began) mine[i]=able;
            else if(!f.on) mine[i]=false;
            if(k<0 || (f.on?!mine[i]:!able)) continue;
            hover[k]=true;
            if(!f.on) continue;
            const float depth=f.part();
            if(k==Starter){
                travel[k]=std::max(travel[k],depth);
                if(!f.fired) continue;
                clicked|=1u<<k;
                worked[i]=k;
                pausePulse=powered && legacyPause;
                started=!powered;
                powered=true;
                if(started && !brief) seconds=-lead;
            }else if(asleep>>k&1){
                // Without current it does not stay, but it does give way down to its stop.
                if(f.fired){worked[i]=k;clicked|=1u<<k;}
                travel[k]=std::max(travel[k],std::min(depth,.92f));
            }else if(f.held){
                travel[k]=1;
                worked[i]=k;
                mine[i]=false;      // up it is up: the finger only rests there
            }else travel[k]=std::max(travel[k],depth);
        }
        // What springs back is seen at its stop for a moment, however fast the finger was. What stays up is as it is.
        for(int k=0;k<Count;++k){
            const float seen=stay[k].see(0,clicked>>k&1,dtSeconds);
            if(k==Starter) travel[k]=std::max(travel[k],seen);
            else if((asleep>>k&1) && travel[k]<1) travel[k]=std::max(travel[k],std::min(seen,.92f));
        }
    }

    // Power-up only, for a restart while no hand can reach the panel.
    void animate(float dtSeconds){
        sounds=false;
        relay=-1;
        if(!powered || done() || !(dtSeconds>0 && std::isfinite(dtSeconds))) return;
        const double before=elapsed;
        elapsed+=dtSeconds;
        if(!brief){
            sounds=!switchTimeReached(before,lead) && switchTimeReached(elapsed,lead);
            for(int k=0;k<relays;++k){
                const float at=relayFirst+relayEach*float(k);
                if(!switchTimeReached(before,at) && switchTimeReached(elapsed,at)) relay=k;
            }
        }else sounds=!(before>0);
        const bool up=switchTimeReached(elapsed,brief?shortPicture:lead+pictureAt);
        seconds=switchTimeReached(elapsed,brief?shortEnd:lead+endAt)?endAt:brief?hurried(float(elapsed)):switchTimeReached(elapsed,lead)?std::max(0.f,float(elapsed-lead)):float(elapsed-lead);
        seconds=up?std::max(seconds,pictureAt):std::min(seconds,std::nextafter(pictureAt,0.f));
        light=ramp(.25f,2.3f,seconds);
        reveal=up?1.f:.995f*ramp(1.9f,3.5f,seconds);
    }
    // The clock of the picture in the short version: the quiet parts of the sound go first.
    static float hurried(float t){
        constexpr float at[][2]={{0,0},{.30f,.80f},{.55f,1.80f},{1.05f,2.50f},{shortPicture,pictureAt},{2.6f,4.6f},{shortEnd,endAt}};
        for(size_t i=1;i<std::size(at);++i)
            if(t<at[i][0]) return at[i-1][1]+(at[i][1]-at[i-1][1])*(t-at[i-1][0])/(at[i][0]-at[i-1][0]);
        return endAt;
    }

private:
    static constexpr int order[switches]={2,0,5,3,7,1,6,4};
    bool fell[switches]{};
    CapStay stay[Count];
    float fallen=1;
    static float ramp(float a,float b,float x){
        const float t=std::clamp((x-a)/(b-a),0.f,1.f);
        return t*t*(3-2*t);
    }
    bool brief{};
    int pauseOwner=-1;
    PushFinger fingers[2];
    bool mine[2]{};     // what the finger is on could be worked when it came
    double elapsed{};
};
} // namespace ac6
