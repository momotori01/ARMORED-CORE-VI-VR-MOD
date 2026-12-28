#pragma once
#include "controls.hpp"
#include "aux_switches.hpp"
#include "locomotion.hpp"
#include <atomic>
#include <optional>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <Xinput.h>
namespace ac6 {
// Simulation adapter for a controller already selected and consumed by the
// game. Prefer its resolved movement axes if remapping or non-radial input
// processing is active. Never combine a live sample with a saved pad state.
inline std::optional<locomotion::Movement> padMovement(locomotion::Step source,
    const XINPUT_GAMEPAD& pad,float radialDeadzone) noexcept {
    if(pad.wButtons&(XINPUT_GAMEPAD_START|XINPUT_GAMEPAD_BACK)) return {};
    const auto axis=[](SHORT v){return std::max(-1.f,float(v)/32767.f);};
    return locomotion::stickMovement(source,axis(pad.sThumbLX),axis(pad.sThumbLY),radialDeadzone);
}
void enableGamePad(bool diagnoseTest=false);
void reportAcTest();
bool requestAcTest(HWND);
bool acTestReleased();
void cancelAcTest();
void publishPad(const XINPUT_GAMEPAD*);
void publishPad(const XINPUT_GAMEPAD*,ScanRequest,unsigned traceMask=0);
bool tracePadReady();
void publishPlanPad(); // on every Present, for background test runs
// A button or a trigger of the same pad is down.
bool buttonsHeld();
// What the game read last, whichever pad it came from, for hands that only follow (desktop_view.hpp). Nothing while the game does not read.
std::optional<XINPUT_GAMEPAD> padSeen();
// The player's gamepad alone, before anything of the VR hands is put into it. Nothing without one.
std::optional<XINPUT_GAMEPAD> padOwn();
// The player uses the gamepad and not the VR controllers (pad_pilot.hpp). Any thread.
bool padPlays();
// The desktop cockpit, once per presented frame: only looks on, the game keeps its own pad. An unattended run
// (test_drive.hpp) gives it one. `scan`: AUTO SCAN of the cabin asks for a press (desktop_scan.hpp); `keyboard`: the player has that.
bool watchGamePad(HWND game,ScanRequest scan,bool keyboard);
// The same for the headset without a controller: AUTO SCAN presses beside the player's own pad. Nothing asked: nothing pressed.
// `look`: begin to look on at what the game reads, as on the desktop; with controllers their own pad does that (publishPad).
void tapScan(ScanRequest scan,bool look);
// Its buttons and triggers as bits, for "has somebody pressed something"; -1 while the game does not read.
int padHeld();
// Left and right, by the D-pad or the left stick, in what the game read last; nothing while it does not read.
// `take`: a list of this MOD over the game's menu uses them: for the next 200 ms the game does not get them.
struct PadSides { bool left{},right{}; };
inline bool sideways(const XINPUT_GAMEPAD& p) noexcept {return std::abs(int(p.sThumbLX))>std::abs(int(p.sThumbLY));}
inline PadSides sidesOf(const XINPUT_GAMEPAD& p) noexcept {
    const bool far_=sideways(p) && std::abs(int(p.sThumbLX))>19660; // 0.6 of the travel
    return {(p.wButtons&XINPUT_GAMEPAD_DPAD_LEFT)!=0 || (far_ && p.sThumbLX<0),(p.wButtons&XINPUT_GAMEPAD_DPAD_RIGHT)!=0 || (far_ && p.sThumbLX>0)};
}
inline bool withoutSides(XINPUT_GAMEPAD& p) noexcept {      // true when something was taken out
    const auto was=p;
    p.wButtons&=WORD(~(XINPUT_GAMEPAD_DPAD_LEFT|XINPUT_GAMEPAD_DPAD_RIGHT));
    if(sideways(p)) p.sThumbLX=0;
    return p.wButtons!=was.wButtons || p.sThumbLX!=was.sThumbLX;
}
std::optional<PadSides> padSides(bool take);
// Called when the game has read a START that was not down in its poll before: on its own thread, with the pad's lock held. Whoever
// is called takes no lock and waits for nothing.
inline std::atomic<void(*)()> onStart{};
// `asked`: the mission asks its question (choice_pad.hpp).
bool publishPadChecked(const XINPUT_GAMEPAD*,ScanRequest,unsigned traceMask,bool asked=false);
struct Buttons {
    XrVector2f stick{};
    float trigger{};
    bool primary{},secondary{},click{};
    bool primaryValid=true,clickValid=true,stickValid=true,secondaryValid=true;
};
void checkSwitchHand(const HandInput (&hands)[2],const Buttons (&buttons)[2],const Levers&,
                     const XrPosef&,ULONGLONG sampleMs,const AuxSwitches&,const Ignition&,
                     const XINPUT_GAMEPAD* menu=nullptr,unsigned gloves=0);
// The core expansion is the assault boost with the shift control, or with the target assist, as the player has it in the
// game's options (TYPE A, TYPE B). For a VR hand both sticks pressed are it in either: the shift goes along with them.
inline void expansion(XINPUT_GAMEPAD& p) noexcept {
    constexpr WORD both=XINPUT_GAMEPAD_LEFT_THUMB|XINPUT_GAMEPAD_RIGHT_THUMB;
    if((p.wButtons&both)==both) p.wButtons|=XINPUT_GAMEPAD_Y;
}
inline XINPUT_GAMEPAD typeA(const Levers& levers,const Buttons (&inputs)[2]){
    XINPUT_GAMEPAD out{};
    auto axis=[](float value){return SHORT(std::isfinite(value)?std::lround(std::clamp(value,-1.f,1.f)*32767):0);};
    auto trigger=[](float v){return BYTE(std::isfinite(v)?std::lround(std::clamp(v,0.f,1.f)*255):0);};
    auto clean=[](Buttons b){
        if(!(std::abs(b.stick.x)<=1 && std::abs(b.stick.y)<=1)) b.stick={};
        return b;
    };
    auto l=clean(inputs[0]),r=clean(inputs[1]);
    if(levers.side[0].latched){
        const auto [x,y]=levers.says(0);
        out.sThumbLX=axis(x);
        out.sThumbLY=axis(y);
        out.bLeftTrigger=trigger(l.trigger);
        if(l.primary) out.wButtons|=XINPUT_GAMEPAD_X;                  // the lower button: quick boost, as A on a gamepad jumps
        if(l.secondary) out.wButtons|=XINPUT_GAMEPAD_LEFT_SHOULDER;    // the upper one: the shoulder weapon
        if(l.click) out.wButtons|=XINPUT_GAMEPAD_LEFT_THUMB;
        if(std::abs(l.stick.y)>=std::abs(l.stick.x)){
            // Not as on the D-pad (BACKLOG 182): a thumb slips up more easily than down, and a scan costs nothing.
            if(l.stick.y>.7f) out.wButtons|=XINPUT_GAMEPAD_DPAD_DOWN;   // one scan, however long it is held
            if(l.stick.y<-.7f) out.wButtons|=XINPUT_GAMEPAD_DPAD_UP;    // a repair kit
        }else{
            if(l.stick.x>.7f) out.wButtons|=XINPUT_GAMEPAD_DPAD_RIGHT;
            if(l.stick.x<-.7f) out.wButtons|=XINPUT_GAMEPAD_DPAD_LEFT;
        }
    }
    if(levers.side[1].latched){
        auto [x,y]=levers.says(1);
        // Twist and tilt come from two joints: both at their end is still the rim of a gamepad's stick.
        if(const float n=std::hypot(x,y);levers.twist && n>1){x/=n;y/=n;}
        out.sThumbRX=axis(x);
        out.sThumbRY=axis(levers.pushUp==levers.lookReversed?-y:y);
        out.bRightTrigger=trigger(r.trigger);
        if(r.primary) out.wButtons|=XINPUT_GAMEPAD_A;
        if(r.secondary) out.wButtons|=XINPUT_GAMEPAD_RIGHT_SHOULDER;
        if(r.click) out.wButtons|=XINPUT_GAMEPAD_RIGHT_THUMB;
        if(std::abs(r.stick.x)<.5f){
            if(r.stick.y>.7f) out.wButtons|=XINPUT_GAMEPAD_B;
            // Down, for as long as it is held: the game's shift control. With the left stick pressed it is the core expansion,
            // with a weapon its reload, alone it breaks off a charge. The same button is the access (a wreck, a door, a lift).
            if(r.stick.y<-.7f) out.wButtons|=XINPUT_GAMEPAD_Y;
        }
    }
    expansion(out);
    // Do not turn a simultaneous weapon press and a left choice into a purge.
    if((out.wButtons&(XINPUT_GAMEPAD_RIGHT_SHOULDER|XINPUT_GAMEPAD_LEFT_SHOULDER)) ||
       out.bLeftTrigger>0 || out.bRightTrigger>0) out.wButtons&=~XINPUT_GAMEPAD_DPAD_LEFT;
    return out;
}
// AC6 leaves the first part of each stick's travel without effect (docs/locomotion_strafe.md).
// A cockpit lever has its own small rest, so its value starts where the game begins to answer:
// the direction stays, a full tilt stays full, no tilt stays none.
struct StickRest { float left{},right{}; };
// Right: nothing up to half the travel, then in a straight line (49 % turns 0, 60 % 23, 100 % 114 degrees a second).
// Left: the same, but a held lever says so itself (leverfeel::Walk); a thumbstick on it is one of a gamepad, rest and all.
inline constexpr StickRest gameRest{0,.5f};
inline XINPUT_GAMEPAD pastRest(XINPUT_GAMEPAD pad,StickRest rest) noexcept {
    const auto lift=[](SHORT& x,SHORT& y,float from){
        const float fx=std::max(-1.f,x/32767.f),fy=std::max(-1.f,y/32767.f),tilt=std::sqrt(fx*fx+fy*fy);
        if(!(from>0 && from<1) || !(tilt>0) || tilt>=1) return;
        const float gain=(from+(1-from)*tilt)/tilt;
        x=SHORT(std::lround(fx*gain*32767));y=SHORT(std::lround(fy*gain*32767));
    };
    lift(pad.sThumbLX,pad.sThumbLY,rest.left);
    lift(pad.sThumbRX,pad.sThumbRY,rest.right);
    return pad;
}
inline XINPUT_GAMEPAD switchPad(XINPUT_GAMEPAD out,AuxSwitches::Slot event,bool pause){
    using A=AuxSwitches;
    if(!pause && event==A::None) return out;
    // Never mix a held weapon or another D-pad direction into a console command.
    XINPUT_GAMEPAD isolated{};
    if(pause){isolated.wButtons=XINPUT_GAMEPAD_START;return isolated;}
    if(event==A::Scan){isolated.wButtons=XINPUT_GAMEPAD_DPAD_DOWN;return isolated;}
    isolated.wButtons=XINPUT_GAMEPAD_DPAD_LEFT;
    switch(event){
    case A::LeftArm:isolated.bLeftTrigger=255;break;
    case A::RightArm:isolated.bRightTrigger=255;break;
    case A::LeftShoulder:isolated.wButtons|=XINPUT_GAMEPAD_LEFT_SHOULDER;break;
    case A::RightShoulder:isolated.wButtons|=XINPUT_GAMEPAD_RIGHT_SHOULDER;break;
    default:return {};
    }
    return isolated;
}
inline void combine(XINPUT_GAMEPAD& physical,const XINPUT_GAMEPAD& vr){
    // The physical pad can have a little trigger travel even while idle.
    // Never add a weapon to a VR D-pad-left or deliberate purge chord.
    if(vr.wButtons&XINPUT_GAMEPAD_DPAD_LEFT){
        physical.bLeftTrigger=physical.bRightTrigger=0;
        physical.wButtons&=~(XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_RIGHT_SHOULDER);
    }
    physical.wButtons|=vr.wButtons;
    physical.bLeftTrigger=std::max(physical.bLeftTrigger,vr.bLeftTrigger);
    physical.bRightTrigger=std::max(physical.bRightTrigger,vr.bRightTrigger);
    auto merge=[](SHORT& x,SHORT& y,SHORT vx,SHORT vy){
        if((vx || vy) && std::abs(int(x))<7800 && std::abs(int(y))<7800){x=vx;y=vy;}
    };
    merge(physical.sThumbLX,physical.sThumbLY,vr.sThumbLX,vr.sThumbLY);
    merge(physical.sThumbRX,physical.sThumbRY,vr.sThumbRX,vr.sThumbRY);
}
}
