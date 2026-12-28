#pragma once
#include "finger_feel.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ac6 {
// What a hand feels and hears in the cabin: one tick at the moment when the control that it works changes, and a click from where that
// stands. Not for a touch, not for a push that changes nothing, not for what the cabin does by itself (switches that fall at a
// shutdown). Nothing holds the hand up, so this is all that tells it. The ring of the seat, which is mostly out of sight, has two of
// its own. Cockpit::track gathers, Display::tick sends, clickSwitches in cockpit.cpp plays.
// Some runtimes make anything shorter than 20 ms as long as that (controllers::shortest).
struct SwitchFeel {
    struct Tick {float strength{};int ms{};};
    static constexpr Tick push{fingerfeel::pushTick,fingerfeel::pushMs};    // a switch latches, a button bottoms out, a rocker tips over, the lever of the seat is taken
    static constexpr Tick notch{fingerfeel::markTick,fingerfeel::markMs};   // a tenth of the volume knob
    static constexpr Tick start{fingerfeel::startTick,fingerfeel::startMs}; // the starter
    static constexpr Tick rib{.20f,fingerfeel::markMs};     // a rib of the wheel of ARM TRACE goes by under the finger
    static constexpr int notches=10;
    static constexpr std::int64_t gap=70'000'000;   // ns between two notches: a knob that is turned fast does not buzz
    Tick out[2]{};                          // for this pair of pictures, one for each hand at most
    void begin(std::int64_t now){
        clock=now;
        out[0]=out[1]=soft[0]=soft[1]={};
    }
    // A button comes up again under the finger: a faint tick and a quiet click, of a kind of their own. What is counted is the push.
    Tick soft[2]{};
    struct Undo {unsigned serial{};float x{},y{},z{};std::int64_t at{};} undo[2];
    template<class Place> void comesUp(int hand,const Place& there){
        if(hand<0 || hand>1) return;
        soft[hand]={fingerfeel::upTick,fingerfeel::upMs};
        undo[hand]={undo[hand].serial+1,there.x,there.y,there.z,clock};
    }
    void give(int hand,Tick t){
        if(hand>=0 && hand<2 && t.strength>out[hand].strength) out[hand]=t;
    }
    // Something has changed under this hand, there (seat metres): felt and heard. The last one of each hand stands until the next.
    struct Click {unsigned serial{};float x{},y{},z{};std::int64_t at{};bool big{},faint{};float loud=1;} click[2];
    float speed[2]{};                       // of each hand, metres a second; 0 = nobody knows
    static float louder(float v){
        using namespace fingerfeel;
        if(!(v>0)) return 1;
        const float x=std::log(std::clamp(v,slowPush,fastPush)/slowPush)/std::log(fastPush/slowPush);
        return std::pow(mostLouder,2*x-1);
    }
    template<class Place> void press(int hand,const Place& there,Tick t=push){
        give(hand,t);
        if(hand<0 || hand>1) return;
        auto& c=click[hand];
        c={c.serial+1,there.x,there.y,there.z,clock,t.strength>push.strength,false,louder(speed[hand])};
    }
    // The cabin itself, as its current comes up: heard, not felt. By the voice of a hand that does nothing at that moment.
    template<class Place> void relay(int voice,const Place& there){
        for(int i=0;i<2;++i){
            auto& c=click[(voice+i)&1];
            if(c.serial && c.at==clock) continue;
            c={c.serial+1,there.x,there.y,there.z,clock,false,true};
            return;
        }
    }
    // Quietly, and not faster than the notches of the knob. Before press(): the click of what it does goes over it.
    template<class Place> void rattle(int hand,const Place& there){
        if(hand<0 || hand>1 || (clock>=ribAt[hand] && clock-ribAt[hand]<gap)) return;
        ribAt[hand]=clock;
        press(hand,there,rib);
        click[hand].faint=true;
    }
    // hand: the one that turns the knob now, or -1. The mark that it passed last does not count again before another one:
    // a finger that trembles on it feels nothing.
    // A line that comes closer after the last one than the gap is felt when that is over; of several, the last. None gets lost.
    template<class Place> void knob(int hand,float value,const Place& there){
        const float at=std::clamp(value,0.f,1.f)*notches;
        if(hand!=turning){passed=-1;owes=false;}
        else if(hand>=0 && at!=before){
            const int mark=int(at>before?std::floor(at):std::ceil(at));
            if((at>before?float(mark)>before:float(mark)<before) && mark!=passed){
                passed=mark;
                owes=true;
            }
        }
        if(owes && (clock<notchAt || clock-notchAt>=gap)){
            owes=false;
            notchAt=clock;
            rattle(hand,there);
            give(hand,notch);
        }
        turning=hand;
        before=at;
    }
private:
    std::int64_t clock{},notchAt{-gap},ribAt[2]{-gap,-gap};
    int turning=-1,passed=-1;
    bool owes{};
    float before{};
};
} // namespace ac6
