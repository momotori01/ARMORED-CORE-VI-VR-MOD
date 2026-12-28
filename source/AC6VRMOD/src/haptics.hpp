#pragma once
// What the hands feel: the game's own rumble and the light ticks of the cabin, mixed to one vibration a hand. No OpenXR
// here: xr.cpp sends the orders. Every vibration goes through here, for a new one ends the one before it.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>

namespace ac6::haptics {
using Nanos=int64_t;
inline constexpr Nanos ms=1'000'000;
inline Nanos clock(){
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// The two motors of a gamepad, 0..1: the heavy one is the left, the light one the right.
struct Motors { float heavy{},light{}; };

// The rumble the game asks for, from the thread of its input to the one that draws. The game asks every frame, for nothing
// as well (armoredcore6.exe 1.09, 0x143233600), and for the light motor never more than half. So a request that is not
// repeated is over: a game that hangs, loads or closes leaves no hand shaking.
class Wish {
    std::atomic<uint32_t> last{},peak{};
    std::atomic<Nanos> asked{},pad{},hands{};
    static uint32_t most(uint32_t a,uint32_t b){return std::max(a>>16,b>>16)<<16|std::max(a&0xffff,b&0xffff);}
public:
    static constexpr Nanos fresh=120*ms;
    void ask(uint16_t heavy,uint16_t light,Nanos now){
        const uint32_t both=uint32_t(heavy)<<16|light;
        last.store(both,std::memory_order_relaxed);
        for(auto old=peak.load(std::memory_order_relaxed);!peak.compare_exchange_weak(old,most(old,both),std::memory_order_relaxed););
        asked.store(now,std::memory_order_release);
    }
    // Something of the player's own gamepad is pressed, or of the controllers in the hands. The hands feel nothing while
    // the gamepad is the one in use: the controllers lie on the table then.
    void padUsed(Nanos now){pad.store(now,std::memory_order_relaxed);}
    void handsUsed(Nanos now){hands.store(now,std::memory_order_relaxed);}
    bool forHands() const {return pad.load(std::memory_order_relaxed)<=hands.load(std::memory_order_relaxed);}
    // The strongest since the last call: a knock of one frame must not fall between two pictures.
    Motors take(Nanos now){
        const auto at=asked.load(std::memory_order_acquire);
        const auto high=peak.exchange(0,std::memory_order_relaxed);
        if(!at || now-at>=fresh || !forHands()) return {};
        const auto v=most(high,last.load(std::memory_order_relaxed));
        return {float(v>>16)/65535.f,float(v&0xffff)/65535.f};
    }
};
inline Wish wish;

// What to tell the runtime about one hand. `light`: the finer of the two feelings.
struct Order {
    enum Kind : uint8_t {None,Play,Stop} kind{None};
    float strength{};
    bool light{};
    Nanos length{};
    bool tick{};                // nothing but a tick
    bool recenter{};            // right-hand hold, use the controller profile
};
class Hand {
    float tick_{},sent{};
    bool holding{},sentHold{};
    Nanos tickEnd{},until{};
    bool sentLight{},playing{};     // playing: until a stop is sent, for its length alone ends it not on every runtime
public:
    // The game does not say how long: a short piece is played and put on again before it is over.
    static constexpr Nanos piece=100*ms,renew=40*ms;
    // Keep the motor on between XR samples. A valid hold can have a
    // 120 ms frame, even just before the next renewal. Never latch it on.
    static constexpr Nanos holdPiece=150*ms, holdRepeat=25*ms;
    static constexpr float holdStrength=.32f;
    void hold(bool on){holding=on;}
    bool held() const {return holding;}
    static float strength(Motors m){
        const auto part=[](float v){return v>0?std::min(v,1.f):0.f;};
        const float h=part(m.heavy),l=part(m.light);
        return h+l*(1-h);
    }
    // A tick has to be felt over a rumble too: more on top, or a gap in one that is strong already.
    static float mix(float rumble,float tick){
        return rumble+tick<=1 || tick>=rumble?std::min(1.f,rumble+tick):rumble-tick;
    }
    void tick(float strength,Nanos length,Nanos now){
        if(!(strength>0) || length<=0 || (now<tickEnd && tick_>strength)) return;
        tick_=std::min(strength,1.f);
        tickEnd=now+length;
    }
    bool active() const {return playing;}
    float level() const {return playing?sent:0;}
    void hush(){sent=0;until=0;sentLight=playing=sentHold=holding=false;}
    void forget(){*this=Hand{};}
    Order step(Motors m,Nanos now,bool frame=true){
        // Reserve just the right motor for a steady cue during the three
        // seconds. Neither combat rumble nor a switch tick masks it. Only
        // the XR frame renews it, never the timer for a pending tick.
        if(holding){
            if(!frame || (sentHold && now<until-holdPiece+holdRepeat)) return {};
            sent=holdStrength;sentLight=false;sentHold=playing=true;until=now+holdPiece;
            return {Order::Play,sent,false,holdPiece,false,true};
        }
        if(sentHold){until=0;sentHold=false;} // restore the game's tone even at the same amplitude
        const bool ticking=now<tickEnd;
        const float rumble=strength(m),want=mix(rumble,ticking?tick_:0);
        if(!(want>.004f)){          // 1 of 255
            const bool on=playing;
            hush();
            return on?Order{Order::Stop}:Order{};
        }
        const bool asked=rumble>.004f;
        const float edge=sentLight?.8f:1.25f;     // no change to and fro between two motors of the same strength
        const bool light=asked && m.light>m.heavy*edge;
        const Nanos needed=asked?now+renew:tickEnd;
        if(now<until && until>=needed && light==sentLight && std::abs(want-sent)<=.02f) return {};
        const Nanos length=asked?piece:tickEnd-now;
        sent=want;sentLight=light;playing=true;until=now+length;
        return {Order::Play,want,light,length,!asked};
    }
};

// Both hands, and the way out. The display's thread calls it. When that one is held up, by a load for instance, the guard
// ends what still plays: Virtual Desktop's runtime ends a vibration only in the next xrSyncActions, whatever its length.
class Output {
public:
    // The guard calls it from a thread of its own, at worst after the display has let go of its session: it holds copies.
    using Send=std::function<void(int hand,const Order&)>;
    static constexpr Nanos waits=250*ms;    // longer than any picture of a game that runs
private:
    struct Body {
        std::mutex gate;                    // the guard never holds it while the runtime has the word
        Hand hands[2];
        std::array<Motors,2> rumble{};
        Send send;
        PTP_TIMER timer{};
        Nanos due{};
        bool guarded{},left{};
        struct Later { float strength{};Nanos length{},at{}; };
        std::array<Later,4> later[2]{};     // ticks that wait for their picture; no strength: free
        HANDLE fine{},rings{};              // rings when the next of them is due
        bool defers{};
        std::atomic<Nanos> behind{};        // so much too late the last one of them went out
        std::atomic<int> busy{},striking{}; // calls of the guard, and of the timer of the ticks, that have not come back
        unsigned ended{};
    };
    std::unique_ptr<Body> body=std::make_unique<Body>();
    static void arm(Body& b,Nanos in){
        b.due=clock()+in;
        ULARGE_INTEGER due{};
        due.QuadPart=ULONGLONG(-(in/100));
        FILETIME at{due.LowPart,due.HighPart};
        SetThreadpoolTimer(b.timer,&at,0,0);
    }
    static void CALLBACK late(PTP_CALLBACK_INSTANCE,void* self,PTP_TIMER){
        auto& b=*static_cast<Body*>(self);
        const bool held=b.busy++>0;         // the one before is still in the runtime: not another thread after it
        Send say;
        {
            std::lock_guard lock(b.gate);
            const auto rest=b.due-clock();
            if(b.guarded && !b.left && (rest>0 || held)) arm(b,std::max(rest,20*ms));    // or a picture came just before
            else if(b.guarded){
                ++b.ended;
                b.guarded=false;b.rumble={};
                for(auto& h:b.hands) h.forget();
                say=b.send;
            }
        }
        if(say) for(int i=0;i<2;++i) say(i,{Order::Stop});
        --b.busy;
    }
    // Under the gate: those that are due go into the hands, and the timer is set for the next.
    static void give(Body& b,Nanos now){
        for(int i=0;i<2;++i) for(auto& l:b.later[i]) if(l.strength>0 && l.at<=now){
            b.hands[i].tick(l.strength,l.length,now);
            b.behind=now-l.at;
            l={};
        }
    }
    static void wind(Body& b){
        Nanos next{};
        for(auto& hand:b.later) for(auto& l:hand) if(l.strength>0 && (!next || l.at<next)) next=l.at;
        if(!next || !b.fine) return;
        LARGE_INTEGER in{};
        in.QuadPart=-std::max<Nanos>(1,(next-clock())/100);
        SetWaitableTimer(b.fine,&in,0,nullptr,nullptr,FALSE);
    }
    static void CALLBACK struck(void* self,BOOLEAN){
        auto& b=*static_cast<Body*>(self);
        ++b.striking;
        Send say;
        Order order[2];
        {
            std::lock_guard lock(b.gate);
            const auto now=clock();
            give(b,now);
            if(b.send && !b.left){
                say=b.send;
                for(int i=0;i<2;++i) order[i]=b.hands[i].step(b.rumble[i],now,false);
                if(b.timer && (b.hands[0].active() || b.hands[1].active())){b.guarded=true;arm(b,waits);}
            }
            wind(b);
        }
        if(say) for(int i=0;i<2;++i) if(order[i].kind!=Order::None){
            say(i,order[i]);
            // Stopped by the display meanwhile: the stop has to be the last word.
            bool over=false;
            {std::lock_guard lock(b.gate);over=!b.hands[i].active();}
            if(over && order[i].kind==Order::Play) say(i,{Order::Stop});
        }
        --b.striking;
    }
    static void drop(Body& b){for(auto& hand:b.later) hand={};}
    void watch(bool on){
        auto& b=*body;
        if(!b.timer || (!on && !b.guarded)) return;
        b.guarded=on;
        if(on) arm(b,waits);
        else SetThreadpoolTimer(b.timer,nullptr,0,0);
    }
    void stop(bool ticksToo){
        auto& b=*body;
        b.rumble={};
        if(ticksToo) drop(b);
        for(int i=0;i<2;++i){
            if(ticksToo) b.hands[i].forget(); else b.hands[i].hush();
            if(b.send) b.send(i,{Order::Stop});
        }
        watch(false);
    }
    void out(int i,Nanos now){
        const auto order=body->hands[i].step(body->rumble[i],now);
        if(order.kind!=Order::None && body->send) body->send(i,order);
    }
    bool active() const {return body->hands[0].active() || body->hands[1].active();}
public:
    Output()=default;
    Output(const Output&)=delete;
    Output& operator=(const Output&)=delete;
    ~Output(){close();}
    // `guard`: not in a test, whose pictures may take longer. Where it cannot be had, nothing is played.
    void open(Send s,bool guard){
        auto& b=*body;
        std::lock_guard lock(b.gate);
        b.rumble={};
        for(auto& h:b.hands) h.forget();
        drop(b);
        if(guard && !b.timer) b.timer=CreateThreadpoolTimer(late,&b,nullptr);
        if(guard && !b.fine){
            b.fine=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
            if(b.fine && !RegisterWaitForSingleObject(&b.rings,b.fine,struck,&b,INFINITE,WT_EXECUTEDEFAULT)){CloseHandle(b.fine);b.fine=nullptr;}
        }
        b.defers=!guard || b.fine;      // a test has its own clock: they go with frame()
        b.send=guard && !b.timer?Send{}:std::move(s);
    }
    // Nothing is sent from here on. Before the session ends; silence() first where the runtime still answers.
    // `leave`: it does not, and the session stays. Then the guard's thread says the last stop, and nobody waits for it.
    // False: the guard is still in the runtime, with this session.
    bool close(bool leave=false){
        auto& b=*body;
        {
            std::lock_guard lock(b.gate);
            drop(b);
            if(leave && b.timer && b.guarded){b.left=true;arm(b,0);}
            else{
                b.guarded=false;b.send=nullptr;
                if(b.timer) SetThreadpoolTimer(b.timer,nullptr,0,0);
            }
        }
        if(!b.timer) return true;
        // The guard may be in the runtime at this moment. One that does not come back must not hold the game.
        bool stuck=leave;
        for(const auto end=clock()+1000*ms;!stuck && (b.busy>0 || b.striking>0);Sleep(1)) stuck=clock()>=end;
        if(stuck){
            static_cast<void>(body.release());      // its thread may still look at it: left to the end of the program
            body=std::make_unique<Body>();
            return false;
        }
        if(b.rings) UnregisterWaitEx(std::exchange(b.rings,nullptr),INVALID_HANDLE_VALUE);      // waits for its callback
        if(b.fine) CloseHandle(std::exchange(b.fine,nullptr));
        b.defers=false;
        WaitForThreadpoolTimerCallbacks(b.timer,TRUE);
        CloseThreadpoolTimer(std::exchange(b.timer,nullptr));
        return true;
    }
    // Once a picture. `live`: the runtime listens to this session.
    void frame(Motors asked,bool live,Nanos now,bool recenterHold=false){
        std::lock_guard lock(body->gate);
        if(!live){
            drop(*body);
            if(active()) stop(true);
            return;
        }
        body->rumble.fill(asked);
        body->hands[1].hold(recenterHold);
        give(*body,now);
        for(int i=0;i<2;++i) out(i,now);
        watch(active());
    }
    // At once, not with the next picture; or `when` that picture is there, if this is said and is not far.
    static constexpr Nanos ahead=100*ms;
    void tick(int hand,float strength,Nanos length,Nanos now,Nanos when=0){
        if(hand<0 || hand>1) return;
        std::lock_guard lock(body->gate);
        if(body->defers && when>now && when-now<=ahead && strength>0 && length>0)
            for(auto& l:body->later[hand]) if(!(l.strength>0)){l={strength,length,when};wind(*body);return;}
        body->hands[hand].tick(strength,length,now);
        if(!body->hands[hand].held()) out(hand,now);
        if(active()) watch(true);
    }
    // Always tells the runtime, also when nothing should play any more. The rest of a tick comes with the next picture.
    // A pause or camera change silences the game, not a physical stick
    // that is still over. Keep the existing watchdog deadline for it.
    void silenceGame(){
        std::lock_guard lock(body->gate);
        if(!body->send) return;
        if(!body->hands[1].held()){stop(false);return;}
        body->rumble={};
        body->hands[0].hush();
        body->send(0,{Order::Stop});
    }
    void silence(){
        std::lock_guard lock(body->gate);
        if(body->send) stop(false);
    }
    float level(int hand){std::lock_guard lock(body->gate);return body->hands[hand&1].level();}
    Nanos behind() const {return body->behind;}
    unsigned lateStops(){std::lock_guard lock(body->gate);return body->ended;}
};

// One line of the log for each rumble, from its first picture to its last: what the game asked and what the hands got.
class Record {
public:
    struct Line { Nanos length{};Motors most{},mean{};float sent{};unsigned pictures{}; };
private:
    Nanos since{};
    Line line;
public:
    std::optional<Line> add(Motors asked,float sent,Nanos now){
        if(asked.heavy>0 || asked.light>0){
            if(!line.pictures) since=now;
            ++line.pictures;
            line.most={std::max(line.most.heavy,asked.heavy),std::max(line.most.light,asked.light)};
            line.mean={line.mean.heavy+asked.heavy,line.mean.light+asked.light};
            line.sent=std::max(line.sent,sent);
            return {};
        }
        if(!line.pictures) return {};
        auto done=std::exchange(line,Line{});
        done.length=now-since;
        done.mean={done.mean.heavy/done.pictures,done.mean.light/done.pictures};
        return done;
    }
};
} // namespace ac6::haptics
