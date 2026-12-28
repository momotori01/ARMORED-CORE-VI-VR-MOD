#pragma once
// BACKLOG 160, LEVER DETACH. The sticks come off their mounts and go with the gloves: the thumbsticks fly the AC, the GRIP of a hand is the
// shoulder weapon of its side, the right hand has jump and quick boost. Off unless the pilot has asked for it.
//
// Here: where each stick is, what its hand says to the game, and when a GRIP is a shot. Each hand goes its way by itself. What is drawn,
// the lock on the mount, the key, the words and the sounds are made elsewhere, out of `side`, `say` and `lamp` below.
//
// In Display and Cockpit, once for each pair of pictures, in this order:
//   want=...                       the setting. begin() with a new sortie: the sticks are on their mounts and nothing is said
//   feel(hands,zone,shift,...)     before anything that can be gripped looks at the hands
//   taking(hands[i],i)             the hand for all of those (PITCH LOCK, the seat, the ring, the decks): its GRIP as they know it
//   apart(levers)                  before Levers::update
//   mount(levers,hands,...)          after it: comes off, goes back
//   pad(...)                         what the game gets, as soon as a hand has its stick (any())
#include "arm_trace_controls.hpp"
#include "pad.hpp"
#include <array>
#include <utility>

namespace ac6 {
// The GRIP of a hand whose stick is on the glove. That hand need not hold anything, but it does: an Index feels how hard. In 31 minutes in
// a headset (12-25, 42n, build/tmp/ws-strafe/detach160) fingers that only held a stick pressed with .15, one time in a hundred with .60;
// a trigger pulled home took them to .78, a thumb on a button to .82. No single line parts that from a shot. What does:
// - A shot is quick: `rise` within `within`, and then `quick` is enough. Who creeps there needs `slow`.
// - It lasts for a moment (`settles`), and longer than the thumb or the trigger that has just closed the fingers with it. A squeeze that has
//   come with one of them stays one of theirs: it needs `slow`, and while the thumb is still down it waits, or for `sure`.
// - Nor is it more than that with a forefinger that is straight, for a key: at 278 pushes of two sessions such a hand came to .79. In the first
//   session with the mode (12-25, 42o) three of thirteen shots that were meant were lost to a straight finger and to a thumb just let go: all over .85.
// - A jerk of the thumbstick is such a thing too, but not one that is steered with: in the second session (42p) a shot was lost to that, at .83.
// Of those 31 minutes nothing is left that way, nor with any one of the numbers a tenth to either side, but for `slow`: at .77 one shot comes
// that nobody meant, so it must not go down (rule4-more.txt). A squeeze that is meant is a shot
// after .14 to .20 s, most of it the way of the fingers.
// - It is over below `ends`, or as soon as the hand is a good deal looser than a moment ago and stays so: who holds a controller may never come
//   below `ends`. Fingers that tire on a charge get looser as well, but slowly, and that goes on.
// Where the fingers only have a way (Touch and others) none of that happens: there it is the end of the way, at once.
class Clench {
public:
    static constexpr float quick=.62f,slow=.85f,rise=.32f,ends=.35f;
    static constexpr float looser=.50f,lets=.25f;
    static constexpr float within=.15f,settles=.05f,pressing=.25f,letting=.20f,kicking=.20f,sure=.50f;     // seconds
    static constexpr float wayOn=.75f,wayOff=.45f;
    // The hand takes the stick from its mount with .10 already, on its way to a good deal more. That it is below `ends` then does not say that it
    // has let go: only when it has not come up by so much within the last moment.
    static constexpr float calm=.05f;
    // To take hold of something in the cabin costs little when it was not meant: a lighter hand is enough, by itself or from where it rested.
    static constexpr float closes=.40f,closesBy=.20f,closed=.50f,opened=.25f,keeps=.40f;
    bool fires{};       // the shoulder weapon, for as long as it is held
    bool takes{};       // it holds something of the cabin, or would if there were something
    // Whatever it is closed for now, the weapon waits for the next time.
    void spend(){fires=takes=false;spent=true;top=0;since=0;quickly=waits=byThumb=byTrigger=false;slack=0;}
    // The hand has no stick on its glove: nothing works, but what it does is known when it gets one.
    void idle(const HandInput& h,XrTime now){step(h,false,false,false,now);spend();}
    // `zone`: the hand is where it would grip something. `live`: the weapons are the hands' own. `points`: its forefinger is straight. What stands in `h` is as the controller
    // says it, not as the gates of the pad let it through.
    void step(const HandInput& h,bool zone,bool live,bool points,XrTime now){
        const float x=h.pressure;
        const bool readable=(h.tracked || h.unseen>0) && x>=0 && x<=1;
        if(!readable || (force && *force!=h.force)){
            spend();
            shut=rose=false;
            count=0;
            thumb=0;
            force.reset();
            if(!readable) return;
        }
        force=h.force;
        if(h.tracked) there=zone;       // nobody sees where it is: as it was
        // The thumb and the trigger.
        const unsigned t=(h.click?1u:0u)|(h.primary?2u:0u)|(h.secondary?4u:0u);
        if(t&~thumb) pressed=now;
        if(thumb&~t) let=now;
        thumb=t;
        const std::array<float,3> v{clean(h.trigger),clean(h.stick.x),clean(h.stick.y)};
        if(std::abs(v[0]-was[0])>.3f) pulled=now;
        // A thumbstick that is held over is steered with, and a squeeze pulls it along: jerked is one that was near its middle a moment ago.
        if(std::max(std::abs(v[1]),std::abs(v[2]))<=.3f) rested=now;
        const auto moved=[&](size_t k){return std::abs(v[k]-was[k])>.3f;};
        if(moved(0) || moved(1) || moved(2)){
            if(moved(0) || ago(rested,now)<kicking) kicked=now;
            was=v;
        }
        const float rises=x-lowest(x,now);
        // What such a one closes with while its forefinger is on a button is no shot at all: a hand on a Touch or a wand points with its GRIP pressed.
        if(!h.force){way(x,live && (!points || fires));return;}
        // Something of the cabin.
        const bool goes=x>=closes && rises>=closesBy,shuts=(goes && !rose) || (x>=closed && !shut);
        rose=goes;
        shut=x>=closed || (shut && x>=opened);
        const bool thumbs=ago(pressed,now)<pressing || ago(let,now)<letting;
        if(x<closes) byThumb=byTrigger=byFinger=false;
        else if(!fires){
            byFinger=byFinger || points;
            byThumb=byThumb || thumbs;
            byTrigger=byTrigger || ago(pulled,now)<kicking;
        }
        const bool theirs=byThumb || byTrigger;
        if(takes){
            most=std::max(most,x);
            if(x<std::max(opened,keeps*most) || (!there && x<closes)) takes=false;
        }else if(!fires && there){
            waits=(waits || shuts) && x>=closes;
            if(waits && !thumbs && !(ago(pulled,now)<kicking) && (!theirs || x>=quick)){takes=true;waits=false;most=x;}
        }else waits=false;
        // The weapon.
        if(x<ends){fires=quickly=false;since=0;if(rises<calm) spent=false;}
        // A hand that never opens that far has let go when it is a good deal looser than it was.
        if(spent){top=std::max(top,x);if(x<looser && x<=top-lets) spent=false;}
        if(fires){
            if(x>=looser) slack=0;
            else if(!slack && peak-x>=lets) slack=now;
            if(slack && ago(slack,now)>=settles){fires=quickly=false;since=slack=0;}
        }
        if(!live || takes || (there && !fires)){
            fires=quickly=false;since=0;
            if(!spent && x>=ends){spent=true;top=x;}
            return;
        }
        if(fires || spent) return;
        if(x<quick){since=0;quickly=false;return;}
        quickly=quickly || rises>=rise;
        if(!quickly && x<slow){since=0;return;}
        if(!since) since=now;
        const float held=ago(since,now);
        if(held<settles || (held<sure && (ago(pressed,now)<pressing || (byThumb && thumb)))) return;
        if(x<slow && (theirs || byFinger || ago(kicked,now)<kicking)) return;
        fires=true;slack=0;
    }
    // It is fired, and this sample still holds it.
    bool holds(const HandInput& h) const {return fires && h.pressure<=1 && h.pressure>=(h.force?ends:wayOff);}
private:
    static float clean(float v){return std::isfinite(v)?v:0.f;}
    static float ago(XrTime then,XrTime now){return then?float(double(now-then)*1e-9):1e9f;}
    // The least of the last moment, this one with it; `peak`: and the most.
    float lowest(float x,XrTime now){
        size_t kept=0;
        float low=x;
        peak=x;
        for(size_t k=0;k<count;++k) if(now>=last[k].at && ago(last[k].at,now)<=within){last[kept++]=last[k];low=std::min(low,last[k].x);peak=std::max(peak,last[k].x);}
        if(kept==last.size()){std::move(last.begin()+1,last.end(),last.begin());--kept;}
        last[kept++]={now,x};
        count=kept;
        return low;
    }
    void way(float x,bool live){
        const bool presses=shut?x>wayOff:x>=wayOn;
        const bool begins=presses && !shut;
        shut=presses;
        if(!presses){fires=takes=spent=false;return;}
        if(begins && there) takes=true;
        if(!live || takes){fires=false;spent=true;return;}
        if(begins && !spent) fires=true;
    }
    struct Sample {XrTime at;float x;};
    std::array<Sample,48> last{};
    size_t count{};
    std::array<float,3> was{};
    std::optional<bool> force;
    unsigned thumb{};
    XrTime pressed{},let{},kicked{},rested{},pulled{},since{},slack{};
    float most{},top{},peak{};
    bool there{},shut{},rose{},waits{},quickly{},byThumb{},byTrigger{},byFinger{},spent=true;
};

class LeverDetach {
public:
    // Back on the mount: from as far as a hand takes a stick there (Handle::update). In that session hands closed on the left one at 6 to 15 cm from its
    // place, on the right one at 3 to 18, turned by up to 51 degrees against its handle. And no hand fires that brings it back.
    static constexpr float reach=.15f,nears=.20f;       // metres
    static constexpr float upright=.40f,ahead=.40f;     // cosines
    static constexpr float gone=1;                      // seconds without a controller: the stick is back on its mount
    static constexpr float travels=.12f,opens=.16f;     // seconds: the stick from the mount to the hand, the lock
    static constexpr float told=3;                      // seconds, the last words
    struct Side {
        bool out{};             // the stick is on the glove
        bool came{},went{};     // it has just come off, it has just locked in. For one update: a sound and a tick
        float drawn{};          // 0 on the mount, 1 on the glove: for what is drawn on its way
        float jaws{};           // of the lock, 0 shut, 1 open
        Clench grip;
        bool points{};          // set from outside: its forefinger is straight, for a button. The trigger is none then, nor when it comes back to it pulled
    private:
        friend class LeverDetach;
        bool hush=true;         // the trigger says nothing before it has been let go
        bool fresh=true;        // a hand that held the stick when the mode came on has to take hold anew
        float missing{};
    } side[2];
    bool want{};                // the setting

    // What the panel says, until it says something else. `missing()`: for Take and Return, which sides are still to be done, 1 left, 2 right.
    enum class Say : uint8_t {None,Take,Taken,Return,Locked,Off};
    Say say() const {return words;}
    unsigned missing() const {
        unsigned m=0;
        for(int i=0;i<2;++i) if(words==Say::Take?!side[i].out:words==Say::Return && side[i].out) m|=1u<<i;
        return m;
    }
    // The lamp on the mount. Ready: the stick comes off with the next grip. Away: it is on the glove. Waits: it is to come back.
    enum class Lamp : uint8_t {Dark,Locked,Ready,Away,Waits};
    Lamp lamp(int i) const {
        if(!powered) return Lamp::Dark;
        return side[i].out?want?Lamp::Away:Lamp::Waits:want?Lamp::Ready:Lamp::Locked;
    }
    bool any() const {return side[0].out || side[1].out;}
    bool out(int i) const {return side[i].out;}
    // The left upper button, all in one place. The thumb that holds it cannot push its own stick: that one always walks. Held, it makes keys
    // of the right thumbstick: these two, and to the sides the level and the view as ever (aim_level.hpp). Pressed for a moment, and nothing
    // done with it, it is `tap` when it is let go. `brief`: that moment, `shown`: how long the game sees the tap. Seconds.
    struct Upper {WORD tap,ahead,back;float brief,shown;};
    static constexpr Upper upper{XINPUT_GAMEPAD_DPAD_DOWN,XINPUT_GAMEPAD_DPAD_UP,XINPUT_GAMEPAD_Y,.35f,.10f};      // scan; repair kit, shift and access
    // A wand has no stick beside its buttons: there the menu button of each hand makes keys of its own thumb (controllers::face), as ever.
    bool layer(int i) const {return layered[i];}
    // This thumbstick flies the AC.
    bool flies(int i) const {return side[i].out && !layered[i];}
    // It means something else since the last update: it has to come back to the middle first (HandGate::stickRests).
    // Asked once for each pair of pictures: it stays until somebody has asked.
    bool turned(int i){return std::exchange(other[i],false) && side[i].out;}

    // A new sortie, or the cabin anew.
    void begin(bool on){*this={};want=wanted=on;}

    // For a lever that the leaning cabin carries past a hand no shot is lost (CameBy). `there`: something to be gripped is at this hand, where it is seen. Once for each
    // pair of pictures, before feel().
    bool reaches(int i,const HandInput& h,bool there,const Stands& at){return lever[i].step(h,there,at);}
    // `zone`: this hand is at something that is gripped. `shift`: a wand asks for the keys of this hand. `own`: no menu and nothing else has the
    // hands. `live`: and neither has it the weapons.
    void feel(const HandInput (&hands)[2],const bool (&zone)[2],const bool (&shift)[2],const Stands& at_,const float (&decks)[2],
              bool own,bool live,XrTime now){
        layers(hands,shift,own,now);
        for(int i=0;i<2;++i){
            const bool comesBack=back[i].step(hands[i],hands[i].tracked && away(hands[i],i,at_.seen,decks[i])<nears,at_);
            if(!side[i].out){side[i].grip.idle(hands[i],now);side[i].hush=false;continue;}
            // The gates have kept the trigger still on its way through a grip and a command of the cabin; this is only for the finger.
            side[i].hush=side[i].points || (side[i].hush && hands[i].trigger>.12f);
            const bool home=!want && hands[i].tracked && (away(hands[i],i,at_.level,decks[i])<nears || comesBack);
            side[i].grip.step(hands[i],zone[i] || home,own && live,side[i].points,now);
        }
    }
    // Its weapons are at work: the forefinger stays on the trigger, also with a switch before it (FingerPoint). One that is straight already stays so.
    bool shoots(const HandInput& h,int i) const {return side[i].out && !side[i].points && (h.trigger>.12f || side[i].grip.fires);}
    // For everything that is gripped, the hand as if it held no stick: it is closed when it closes on purpose.
    HandInput taking(HandInput h,int i) const {
        if(side[i].out){
            h.pressure=side[i].grip.takes?1.f:0.f;
            h.fingers=-1;
        }
        return h;
    }
    // A hand that has its stick takes none.
    void apart(Levers& levers) const {for(int i=0;i<2;++i) if(side[i].out) levers.side[i].clear(true);}
    // For the pad between two pictures, where the next sample takes away what is no longer held (SwitchPulse::observe): 1 and 2, the stick of
    // that hand is on the glove, so no lever answers for its weapons; 4 and 8, its GRIP still has the shoulder weapon.
    unsigned gloves(const HandInput (&hands)[2]) const {
        unsigned m=0;
        for(int i=0;i<2;++i) if(side[i].out) m|=1u<<i|(side[i].grip.holds(hands[i])?4u<<i:0u);
        return m;
    }
    // `power`: the AC is up, or no lock works. `may`: and the pilot's hands are what flies it, no menu and nothing else has them.
    // `decks`: how far the mounts stand to the side.
    // The stick goes back where the mount is seen, and where it is when nothing leans.
    void mount(Levers& levers,const HandInput (&hands)[2],const Stands& at_,const float (&decks)[2],bool power,bool may,XrTime now){
        const float passed=at && now>at?float(double(now-at)*1e-9):0.f,dt=std::min(passed,.1f);
        at=now;
        powered=power;
        able=power=power && may;
        if(want!=wanted){
            wanted=want;
            for(int i=0;i<2;++i) side[i].fresh=!levers.side[i].latched;
            tell(want?side[0].out && side[1].out?Say::Taken:Say::Take:any()?Say::Return:Say::Off);
        }
        for(int i=0;i<2;++i){
            auto& s=side[i];
            auto& h=levers.side[i];
            const auto& in=hands[i];
            s.came=s.went=false;
            s.missing=in.tracked || in.unseen>0?0.f:s.missing+dt;
            if(!s.out){
                if(!h.latched) s.fresh=true;
                if(want && power && h.latched && s.fresh && in.tracked){
                    s.out=s.came=true;
                    s.grip.spend();             // the grip that has taken it is no shot
                    h.clear(true);
                }
            }else if(s.missing>=gone){
                s.out=false;
                h.clear(true);
            }else if(!want && power && in.tracked && fits(in,i,at_,decks[i])){
                s.out=false;
                s.went=true;
                put(h,in,i,at_,decks[i]);
            }
            const auto to=[&](float& v,float end,float time){v=v<end?std::min(end,v+dt/time):std::max(end,v-dt/time);};
            to(s.drawn,s.out?1.f:0.f,travels);
            to(s.jaws,s.out?1.f:0.f,opens);
        }
        if(words==Say::Take && side[0].out && side[1].out) tell(Say::Taken);
        else if(words==Say::Return && !any()) tell(Say::Locked);
        else if(words==Say::Taken || words==Say::Locked || words==Say::Off){if((spoken+=passed)>=told) words=Say::None;}
    }

    // The hands' own words for the buttons, one place to change them.
    //                left lower                                         left upper        right lower   right upper
    // on the glove   boost on and off; quick boost as long as the       `upper`           jump          quick boost
    //                right hand still has its stick on the mount
    // GRIP: the shoulder weapon of that side. Triggers and the press of a thumbstick: as ever.
    static constexpr WORD boost=XINPUT_GAMEPAD_B,quickBoost=XINPUT_GAMEPAD_X;
    // The way of a thumbstick. The game's own rest is lifted off the right stick (gameRest), and with it the noise of a thumb's: this much of its
    // way is none.
    static constexpr float rest=.12f;
    static XrVector2f way(XrVector2f v,int i){
        if(!(std::abs(v.x)<=1 && std::abs(v.y)<=1)) return {};
        if(!i) return v;
        const float n=std::hypot(v.x,v.y),part=n>rest?std::min(1.f,(n-rest)/(1-rest))/n:0.f;
        return {v.x*part,v.y*part};
    }
    // `levers`: as the cabin has them. `flying`, `keys`: what flies the AC and what the thumbs say for a hand that has its stick on the mount
    // `b`: the hands after their gates. `trace`: ARM TRACE; there the other hand flies by its thumb as well, and no
    // weapon works.
    XINPUT_GAMEPAD pad(unsigned trace,const Levers& levers,const Levers& flying,const Buttons (&keys)[2],const Buttons (&b)[2],
                       AuxSwitches::Slot event=AuxSwitches::None,bool pause=false) const {
        const bool traced=(trace&armtrace::both)!=0;
        Levers l=flying;
        Buttons s[2]{keys[0],keys[1]};
        for(int i=0;i<2;++i){
            auto& h=l.side[i];
            if(side[i].out){
                h=thumbed();
                h.axis=layered[i]?XrVector2f{}:way(b[i].stick,i);
                s[i]=b[i];
                // The keys of a wand's thumb, but not the sides of the D-pad: with a weapon the left one is a purge, and the question of a
                // mission takes the thumbs by itself (choice::Gate).
                if(!layered[i] || (!i && std::abs(b[i].stick.x)>=std::abs(b[i].stick.y))) s[i].stick={};
                if(!i) s[i].primary=b[i].primary && !side[1].out;
                s[i].secondary=side[i].grip.fires && !traced;
                if(traced || side[i].hush) s[i].trigger=0;
                if(i){l.pushUp=!levers.pushUp;l.twist=false;l.lookReversed=levers.lookReversed;}
            }else if(traced){                       // as armtrace::pad has it
                const auto v=b[i].stick;
                h=thumbed();
                if(std::abs(v.x)<=1 && std::abs(v.y)<=1) h.axis=v;
                s[i]=Buttons{};
                s[i].primary=b[i].primary;
                s[i].click=b[i].click;
                if(i){l.pushUp=true;l.twist=l.lookReversed=false;}
            }
        }
        // The right thumb, while the left hand holds its upper button: also with the right stick still on its mount.
        WORD more=until?upper.tap:WORD(0);
        if(held && l.side[1].latched){
            const auto v=std::exchange(s[1].stick,{});
            if(std::abs(v.y)>.7f && std::abs(v.y)<=1 && std::abs(v.y)>=std::abs(v.x)) more|=v.y>0?upper.ahead:upper.back;
        }
        auto p=typeA(l,s);
        p.wButtons|=more;
        if(side[1].out && b[1].secondary) p.wButtons|=quickBoost;
        if(side[0].out && side[1].out && b[0].primary) p.wButtons|=boost;
        return switchPad(p,traced && event!=AuxSwitches::Scan?AuxSwitches::None:event,pause);
    }
private:
    // What a thumb says, in the place of a stick: without the play that a stick of the cabin has (Handle::thumb, BACKLOG 150).
    static Handle thumbed(){
        Handle h{};
        h.latched=true;
        [](auto& x){if constexpr(requires{x.thumb;}) x.thumb=true;}(h);
        return h;
    }
    void layers(const HandInput (&hands)[2],const bool (&shift)[2],bool own,XrTime now){
        const bool lives=able && own;
        const bool was[2]{layered[0],layered[1]};
        const bool thumb=(hands[0].tracked || hands[0].unseen>0) && hands[0].secondary,down=side[0].out && thumb;
        if(down && !held) since=now;
        if(!side[0].out || !lives) spoilt=thumb;      // held already when it came off, or in a cabin that is off: that is no press
        else if(down) spoilt=spoilt || std::hypot(hands[1].stick.x,hands[1].stick.y)>.35f;
        else{
            if(held && !spoilt && float(double(now-since)*1e-9)<=upper.brief) until=now+XrTime(double(upper.shown)*1e9);
            spoilt=false;
        }
        held=down;
        if(until && (now>=until || !side[0].out || !lives)) until=0;
        layered[0]=side[0].out && shift[0];
        layered[1]=side[1].out && (held || shift[1]);
        for(int i=0;i<2;++i) other[i]=other[i] || layered[i]!=was[i];
    }
    // The hand to its place on the stick, with that upright on the mount.
    static float away(const HandInput& h,int i,const XrPosef& anchor,float deck){
        const Vec d=minus(h.inSeat(anchor),plus(grips[i],{deck,0,0}));
        return finite(d)?std::sqrt(dot(d,d)):1e3f;
    }
    // By the mount as it is seen or as it stands when nothing leans, and as upright as either: nobody has to turn his wrist by as much as the cabin leans.
    static bool fits(const HandInput& h,int i,const Stands& at,float deck){
        return (away(h,i,at.seen,deck)<reach || away(h,i,at.level,deck)<reach) && (stands(h,i,at.seen) || stands(h,i,at.level));
    }
    static bool stands(const HandInput& h,int i,const XrPosef& anchor){
        GlovePose has,wants;
        has.update(h,anchor);
        if(!has.visible) return false;
        wants=has;
        wants.onHandle(i,{});
        return dot(has.basis.up,wants.basis.up)>upright && dot(has.basis.forward,wants.basis.forward)>ahead;
    }
    // Back on the mount. A hand that is still closed has it as if it had just taken hold of it, upright where the hand is.
    static void put(Handle& h,const HandInput& in,int i,const Stands& at,float deck){
        h.clear();
        if(!(in.pressure>Squeeze::off(in.force))) return;
        h.latched=h.down=true;
        h.start=minus(in.inSeat(at.level),{deck,0,0});    // Levers::update has the hands on the stock cabin
        if(away(in,i,at.seen,deck)<away(in,i,at.level,deck)) h.lies=minus(in.inSeat(at.level),in.inSeat(at.seen));
        h.from.reset();
        h.relaid=false;
        h.feel.taken();
    }
    void tell(Say w){words=w;spoken=0;}
    CameBy lever[2],back[2];
    Say words{};
    float spoken{};
    bool wanted{},powered{},able{},layered[2]{},other[2]{};
    bool held{},spoilt{};               // the left upper button, and it has been used for something
    XrTime at{},since{},until{};        // ... down since, and its tap is seen until
};
} // namespace ac6
