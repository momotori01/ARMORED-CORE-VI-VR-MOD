#pragma once
// Which physical control of each controller does what, in one table, and the two
// translations that need more than a name: a trackpad in place of face buttons,
// and the game's menus. No OpenXR call here. docs/controllers.md is the pilot's view.
#include "pad.hpp"
#include "scene_step.hpp"
#include <atomic>
#include <span>
#include <string_view>

namespace ac6::controllers {

// The actions of the action set, in the order Display creates them.
enum class Act : uint8_t {
    RightStick, // the centring stroke, right hand only
    LeftStick,
    Pose,
    Force,      // squeeze as force (Index)
    Travel,     // squeeze as travel, or a plain button
    Trigger,
    Primary,    // the lower face button: X / A of a Quest
    Secondary,  // the upper one: Y / B
    Click,      // stick press
    Pad,        // a trackpad that stands in for missing buttons
    PadPress,
    Menu,       // the game's menus only
    Haptic,
    Fingers,    // how far the hand is closed round the grip, for the picture of the hand only (Index)
    ThumbStick, ThumbPad, ThumbLower, ThumbUpper,
    Touch,      // a finger lies on the trigger: then one that has its stick on the glove does not point (FingerPoint)
};
enum Hand : uint8_t {Left=1,Right=2,Both=3};
struct Bind {
    Act act;
    uint8_t hands;
    const char* control;    // below /user/hand/<side>
    bool extra=false;       // a runtime that refuses it must not cost the rest
};
struct Profile {
    const char* name;
    std::span<const Bind> binds;
    int shortest=20;        // ms: a vibration that is asked for shorter is played as long as this (Display::tick)
};

inline constexpr Bind index[]={
    {Act::RightStick,Right,"/input/thumbstick"},{Act::LeftStick,Left,"/input/thumbstick"},
    {Act::Pose,Both,"/input/grip/pose"},{Act::Force,Both,"/input/squeeze/force"},
    {Act::Trigger,Both,"/input/trigger/value"},{Act::Click,Both,"/input/thumbstick/click"},
    {Act::Primary,Both,"/input/a/click"},{Act::Secondary,Both,"/input/b/click"},
    {Act::Menu,Both,"/input/trackpad/force",true},{Act::Haptic,Both,"/output/haptic",true},
    {Act::ThumbStick,Both,"/input/thumbstick/touch",true},{Act::ThumbPad,Both,"/input/trackpad/touch",true},
    {Act::ThumbLower,Both,"/input/a/touch",true},{Act::ThumbUpper,Both,"/input/b/touch",true},
    {Act::Fingers,Both,"/input/squeeze/value",true},{Act::Touch,Both,"/input/trigger/touch",true},
};
// Quest over Link, Steam Link and Virtual Desktop, and every controller a runtime presents as one.
inline constexpr Bind touch[]={
    {Act::RightStick,Right,"/input/thumbstick"},{Act::LeftStick,Left,"/input/thumbstick"},
    {Act::Pose,Both,"/input/grip/pose"},{Act::Travel,Both,"/input/squeeze/value"},
    {Act::Trigger,Both,"/input/trigger/value"},{Act::Click,Both,"/input/thumbstick/click"},
    {Act::Primary,Left,"/input/x/click"},{Act::Secondary,Left,"/input/y/click"},
    {Act::Primary,Right,"/input/a/click"},{Act::Secondary,Right,"/input/b/click"},
    {Act::Menu,Left,"/input/menu/click",true},{Act::Haptic,Both,"/output/haptic",true},
    {Act::ThumbStick,Both,"/input/thumbstick/touch",true},{Act::ThumbPad,Both,"/input/thumbrest/touch",true},
    {Act::ThumbLower,Left,"/input/x/touch",true},{Act::ThumbUpper,Left,"/input/y/touch",true},
    {Act::ThumbLower,Right,"/input/a/touch",true},{Act::ThumbUpper,Right,"/input/b/touch",true},
    {Act::Touch,Both,"/input/trigger/touch",true},
};
inline constexpr Bind motion[]={
    {Act::RightStick,Right,"/input/thumbstick"},{Act::LeftStick,Left,"/input/thumbstick"},
    {Act::Pose,Both,"/input/grip/pose"},{Act::Travel,Both,"/input/squeeze/click"},
    {Act::Trigger,Both,"/input/trigger/value"},{Act::Click,Both,"/input/thumbstick/click"},
    {Act::Pad,Both,"/input/trackpad"},{Act::PadPress,Both,"/input/trackpad/click"},
    {Act::Menu,Both,"/input/menu/click",true},{Act::Haptic,Both,"/output/haptic",true},
};
inline constexpr Bind vive[]={
    {Act::Pose,Both,"/input/grip/pose"},{Act::Travel,Both,"/input/squeeze/click"},
    {Act::Trigger,Both,"/input/trigger/value"},{Act::Pad,Both,"/input/trackpad"},
    {Act::PadPress,Both,"/input/trackpad/click"},{Act::Menu,Both,"/input/menu/click"},
    {Act::Haptic,Both,"/output/haptic",true},
};
inline constexpr Profile profiles[]={
    {"/interaction_profiles/valve/index_controller",index,10},     // SteamVR: nothing says that it makes them longer
    {"/interaction_profiles/oculus/touch_controller",touch},
    // No source tells what motor these have. One that has to spin up first is not felt in 20 ms, so they get longer.
    {"/interaction_profiles/microsoft/motion_controller",motion,40},
    {"/interaction_profiles/htc/vive_controller",vive},
};
// Before the runtime has named the controller, or for one that is in no table: as it is asked for.
constexpr int shortest(std::string_view profile){
    for(const auto& p:profiles) if(profile==p.name) return p.shortest;
    return 0;
}

// A trackpad and the menu button of one hand, as sampled.
struct Pad {
    XrVector2f at{};
    bool present{},pressed{},menu{},hasMenu{};
};
// Where a press landed. It stays there until the release: a thumb that slides
// off the upper half must not turn a jump into a shoulder weapon.
class PadZone {
public:
    enum Zone : uint8_t {None,Centre,Up,Down,Left,Right};
private:
    Zone zone{None};
    bool shifted{};
public:
    // `sides`: whether the left and the right of a round pad mean something; else they belong to its halves.
    static Zone of(XrVector2f p,bool halves,bool sides=true){
        if(!(std::abs(p.x)<=1 && std::abs(p.y)<=1)) return None;
        if(halves) return p.y>=0?Up:Down;
        if(p.x*p.x+p.y*p.y<.35f*.35f) return Centre;
        if(!sides || std::abs(p.y)>=std::abs(p.x)) return p.y>=0?Up:Down;
        return p.x>0?Right:Left;
    }
    Zone at() const {return zone;}
    bool shift() const {return shifted;}
    void update(const Pad& p,bool halves,bool sides=true){
        if(!p.present || !p.pressed){zone=None;shifted=false;return;}
        if(zone==None){zone=of(p.at,halves,sides);shifted=p.menu;}
    }
};
// A wand's menu button alone stands for the stick it has not got. Pressed and let go: up, the scan, on the right the
// boost. Held: down, the repair kit, on the right the shift control. With the rim of the pad each is two presses of one thumb in
// the right order, or a quick boost or a jump instead; a fight leaves no time for that. The game sees the short press for a
// moment after it, and the long one until it ends. The left one is long later: who holds it and is slow to reach the rim has not
// asked for a kit (BACKLOG 182).
class MenuTap {
    static constexpr uint64_t longest[2]{600,350},shown=100; // ms
    bool down{true},other{true};   // held since before: not until it was let go once
    uint64_t since{},until{};
public:
    int step(const Pad& p,uint64_t ms,int hand){     // 1 up, -1 down, 0 neither
        if(p.menu && !down){other=false;since=ms;}
        other|=p.pressed;
        if(!p.menu && down && !other && ms-since<=longest[hand]) until=ms+shown;
        down=p.menu;
        if(p.pressed) return 0;
        return down && !other && ms-since>longest[hand]?-1:ms<until?1:0;
    }
};
// The held lever, for a controller without face buttons. WMR keeps its stick, the
// pad's halves are the two buttons. A Vive wand has nothing else: the rim is the two
// buttons and the sides of the stick, the middle its press, and with the menu
// button held the rim is the stick itself. `free`: the hands are off the levers
// (ARM TRACE), where the stick moves the AC, so there a touch is the stick, and a press on either half its lower button.
// `sides`: the left and the right of the rim are asked for (the left hand; both while the mission asks its question).
// `menu`: MenuTap. `flies`: the thumb moves the AC, with the stick on the glove (lever_detach.hpp): the
// place of the thumb is the stick, the rim and the middle are pressed as ever.
inline void face(PadZone& zone,const Pad& p,bool stick,bool free,Buttons& b,bool sides=true,int menu=0,bool flies=false){
    using Z=PadZone;
    flies=flies && !free;
    zone.update(p,stick,sides && !flies);
    if(!p.present) return;
    const auto z=zone.at();
    b.primaryValid=b.secondaryValid=true;
    if(stick){
        b.secondary=z==Z::Up;
        b.primary=z==Z::Down;
        return;
    }
    b.clickValid=b.stickValid=true;
    b.click=z==Z::Centre;
    b.secondary=z==Z::Up && (flies || !zone.shift());
    b.primary=z==Z::Down && (flies || !zone.shift());
    b.stick={};
    if(flies){
        if(std::abs(p.at.x)<=1 && std::abs(p.at.y)<=1) b.stick=p.at;
        return;
    }
    if(free){
        // The place of the thumb flies and the weapons stand still: either half is the quick boost or the jump, or none would
        // go forward.
        b.primary|=b.secondary;
        b.secondary=false;
        if(std::abs(p.at.x)<=1 && std::abs(p.at.y)<=1) b.stick=p.at;
        return;
    }
    if(z==Z::Left || z==Z::Right) b.stick.x=z==Z::Right?1.f:-1.f;
    else if(zone.shift() && (z==Z::Up || z==Z::Down)) b.stick.y=z==Z::Up?1.f:-1.f;
    else if(z==Z::None) b.stick.y=float(menu);
}

// One hand as the game's menus see it. No pose needed: a controller on the lap works.
struct Raw {
    XrVector2f stick{};
    float trigger{},grip{};
    bool force{};   // grip is a force, not travel
    bool gripTaken{};   // the hand squeezes for something in the cabin
    bool stickValid{};
    bool primary{},secondary{},click{};
    Pad pad{};
};
// The right pad stands for A, B, X and Y: a Vive wand or WMR. The pad of an Index is only a menu button (Act::Menu), and it has A and B.
inline std::atomic<bool>& padForButtons() noexcept { static std::atomic<bool> on; return on; }
// The menus take the controllers as an ordinary gamepad: every control sits where
// the gamepad has it. Nothing held while a menu opens reaches it: each control is
// dead until it has been seen released.
class MenuPad {
    WORD blocked{0xffff};
    bool heldTrigger[2]{true,true},heldStick[2]{true,true},grip[2]{};
    PadZone zone[2];
public:
    void reset(){*this=MenuPad{};}
    // `play`: for PlayPad (view_pad.hpp), which sorts a left press and a weapon itself.
    XINPUT_GAMEPAD read(const Raw (&hands)[2],bool play=false){
        using Z=PadZone;
        XINPUT_GAMEPAD out{};
        padForButtons().store(hands[1].pad.present,std::memory_order_relaxed);
        WORD held=0;
        auto on=[&](bool down,WORD bit){if(down) held|=bit;};
        for(int i=0;i<2;++i){
            const auto& h=hands[i];
            on(h.primary,i?XINPUT_GAMEPAD_A:XINPUT_GAMEPAD_X);
            on(h.secondary,i?XINPUT_GAMEPAD_B:XINPUT_GAMEPAD_Y);
            on(h.click,i?XINPUT_GAMEPAD_RIGHT_THUMB:XINPUT_GAMEPAD_LEFT_THUMB);
            // A single menu button (Quest, left) is START.
            on(h.pad.menu,i || !hands[1].pad.hasMenu?XINPUT_GAMEPAD_START:XINPUT_GAMEPAD_BACK);
            // Resting fingers are no press. An Index lever needs .10, a shoulder button here .50.
            const float close=h.force?.50f:.75f,open=h.force?.25f:.45f;
            grip[i]=h.grip>=0 && h.grip<=1 && (grip[i]?h.grip>open:h.grip>=close);
            const WORD shoulder=i?XINPUT_GAMEPAD_RIGHT_SHOULDER:XINPUT_GAMEPAD_LEFT_SHOULDER;
            on(grip[i],shoulder);
            if(h.gripTaken) blocked|=shoulder;
            // Without face buttons the right pad is their diamond, the left one the D-pad.
            zone[i].update(h.pad,false);
            const auto z=zone[i].at();
            on(z==Z::Up,i?XINPUT_GAMEPAD_Y:XINPUT_GAMEPAD_DPAD_UP);
            on(z==Z::Down || (i && z==Z::Centre),i?XINPUT_GAMEPAD_A:XINPUT_GAMEPAD_DPAD_DOWN);
            on(z==Z::Left,i?XINPUT_GAMEPAD_X:XINPUT_GAMEPAD_DPAD_LEFT);
            on(z==Z::Right,i?XINPUT_GAMEPAD_B:XINPUT_GAMEPAD_DPAD_RIGHT);
            // A wand has no stick to press in, and misses none: SELECT and START are its two menu buttons. The middle of its left pad is
            // nothing in a menu (from 42n to 42o it took the view anew).
            float t=h.trigger>=0 && h.trigger<=1?h.trigger:0.f;
            if(heldTrigger[i]){
                if(t*255<=XINPUT_GAMEPAD_TRIGGER_THRESHOLD) heldTrigger[i]=false;
                t=0;
            }
            (i?out.bRightTrigger:out.bLeftTrigger)=BYTE(std::lround(t*255));
            auto s=h.stickValid && std::abs(h.stick.x)<=1 && std::abs(h.stick.y)<=1?h.stick:XrVector2f{};
            if(heldStick[i]){
                if(std::max(std::abs(s.x),std::abs(s.y))<=.35f) heldStick[i]=false;
                s={};
            }
            auto axis=[](float v){return SHORT(std::lround(v*32767));};
            (i?out.sThumbRX:out.sThumbLX)=axis(s.x);
            (i?out.sThumbRY:out.sThumbLY)=axis(s.y);
        }
        blocked&=held;
        out.wButtons=WORD(held&~blocked);
        // The delivery takes a left press with a weapon control for a purge and drops the pad.
        if(!play && (out.wButtons&XINPUT_GAMEPAD_DPAD_LEFT)){
            out.wButtons&=~(XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_RIGHT_SHOULDER);
            out.bLeftTrigger=out.bRightTrigger=0;
        }
        return out;
    }
};

// Whether the pad works a menu now: outside a sortie, under the pause menu, during a
// cut, once the AC is lost, and with the page of the mission's end (progress::FinalPage).
// A reading that only flickers starts nothing.
class Menus {
    uint64_t off{};
    bool open{};
public:
    static constexpr uint32_t settle=150,lost=1000; // ms
    bool step(const scene::Reading& r,uint64_t ms,bool endPage=false){
        if(!r.known){off=0;return open=false;}
        if(r.paused || r.cut || r.film || endPage){off=0;return open=true;}
        if(r.control && r.ap){off=0;return open=false;}
        if(!off) off=ms;
        return open=open || ms-off>=(r.control?lost:settle);
    }
};
} // namespace ac6::controllers
