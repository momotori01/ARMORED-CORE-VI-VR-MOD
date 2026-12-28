#pragma once
// Whose turn it is while a gamepad is plugged in beside the VR controllers: the hands' or the gamepad's.
//
// Nearly everybody plays with one of the two, and the other lies there: on the table, in the lap, with a stick that does not come
// back to the middle or a trigger under a cushion. Until 42l any part of the gamepad past its threshold stopped the hands
// altogether. Now lying there is nothing done, on either side:
//   the hands take the game with the first thing they do, and keep it as long as they do anything;
//   the gamepad takes it with the first thing somebody does on it once the hands have been still for half a second.
// What one side held when it lost the game must be let go before it counts there again. Only the side whose turn it is gets through.
#include <Windows.h>
#include <Xinput.h>
#include <algorithm>
#include <cstdlib>

namespace ac6 {
class PadTurn {
    using Pad=XINPUT_GAMEPAD;
    static constexpr BYTE pulled=XINPUT_GAMEPAD_TRIGGER_THRESHOLD;
    // How a side lay there when it did something last or lost the game. What is let go since is out of it.
    struct Side {
        Pad rest{};
        void follow(const Pad& p) noexcept {
            rest.wButtons&=p.wButtons;
            if(p.bLeftTrigger<=pulled) rest.bLeftTrigger=0;
            if(p.bRightTrigger<=pulled) rest.bRightTrigger=0;
            // A stick that comes back is no push, and from there it can be pushed again.
            const auto back=[](SHORT& r,SHORT v){r=r>0?std::clamp<SHORT>(v,0,r):std::clamp<SHORT>(v,r,0);};
            back(rest.sThumbLX,p.sThumbLX);back(rest.sThumbLY,p.sThumbLY);back(rest.sThumbRX,p.sThumbRX);back(rest.sThumbRY,p.sThumbRY);
        }
        bool pressed(const Pad& p) const noexcept {
            return (p.wButtons&~rest.wButtons) || (p.bLeftTrigger>pulled && rest.bLeftTrigger<=pulled) || (p.bRightTrigger>pulled && rest.bRightTrigger<=pulled);
        }
        bool pushed(const Pad& p,int by) const noexcept {
            const auto far_=[&](SHORT a,SHORT b){return std::abs(int(a)-int(b))>by;};
            return far_(p.sThumbLX,rest.sThumbLX) || far_(p.sThumbLY,rest.sThumbLY) || far_(p.sThumbRX,rest.sThumbRX) || far_(p.sThumbRY,rest.sThumbRY);
        }
        void sticks(const Pad& p) noexcept {rest.sThumbLX=p.sThumbLX;rest.sThumbLY=p.sThumbLY;rest.sThumbRX=p.sThumbRX;rest.sThumbRY=p.sThumbRY;}
        void without(Pad& p) const noexcept {
            p.wButtons&=WORD(~rest.wButtons);
            if(rest.bLeftTrigger>pulled) p.bLeftTrigger=0;
            if(rest.bRightTrigger>pulled) p.bRightTrigger=0;
        }
    };
    Side lap,hand;
    Pad seen{},mark{};       // of the hands: the newest, and the one from which `changed` counts
    ULONGLONG last{},changed{};
    bool hands{};
    static bool stirred(const Pad& a,const Pad& b) noexcept {   // more than the noise of a thing that lies there
        const auto by=[](int x,int y,int n){return std::abs(x-y)>n;};
        return a.wButtons!=b.wButtons || by(a.bLeftTrigger,b.bLeftTrigger,8) || by(a.bRightTrigger,b.bRightTrigger,8) ||
               by(a.sThumbLX,b.sThumbLX,800) || by(a.sThumbLY,b.sThumbLY,800) || by(a.sThumbRX,b.sThumbRX,800) || by(a.sThumbRY,b.sThumbRY,800);
    }
    // Held and meant: more than a stick or a trigger that does not come back all the way.
    static bool meant(const Pad& p) noexcept {
        const auto off=[](SHORT v){return std::abs(int(v))>11500;};
        return p.wButtons || p.bLeftTrigger>127 || p.bRightTrigger>127 || off(p.sThumbLX) || off(p.sThumbLY) || off(p.sThumbRX) || off(p.sThumbRY);
    }
public:
    static constexpr ULONGLONG still=500,dead=10000;    // ms. dead: no hand holds a lever or a button and nothing changes for so long
    static constexpr int padMoved=8000,handMoved=4500;
    bool theirs() const noexcept {return hands;}
    void reset() noexcept {*this={};}
    // One poll of the game. `vr`: what the hands say, null while they have no say. True: the hands have the game.
    bool step(Pad* vr,Pad& pad,ULONGLONG now) noexcept {
        lap.follow(pad);
        if(vr){
            hand.follow(*vr);
            seen=*vr;
            if(stirred(mark,seen)){mark=seen;changed=now;}
            const bool fresh=hand.pressed(*vr) || hand.pushed(*vr,handMoved);
            hand.without(*vr);
            if(!hands && fresh) hands=true;
            else if(hands && !hand.pushed(*vr,handMoved) && !(meant(*vr) && now-changed<dead)) vr=nullptr; // still, or lying there
            if(hands && vr){
                last=now;
                hand.sticks(*vr);
                lap.rest=pad;
            }
        }
        if(hands && now-last>=still && (lap.pressed(pad) || lap.pushed(pad,padMoved))){
            hands=false;
            hand.rest=seen;
        }
        if(!hands) lap.without(pad);
        return hands;
    }
};
} // namespace ac6
