#pragma once
#include "lean_hand.hpp"
#include "controls.hpp"
#include "pad.hpp"
#include <cstdio>
#include <limits>

#define LEVER_CHECK(expr) do { if(!(expr)){ \
    std::fprintf(stderr,"%s:%d %s\n",__FILE__,__LINE__,#expr); return false; \
} } while(false)

inline bool leverCases(){
    using namespace ac6;
    Pair pair{};
    pair.panel={{0,0,0,1},{0,0,-2}};
    auto atGrip=[](int side){
        Vec p=minus(grips[side],eyePoint);
        return Vec{p.x,p.y,-p.z};
    };
    constexpr float nanValue=std::numeric_limits<float>::quiet_NaN();
    constexpr float inf=std::numeric_limits<float>::infinity();

    // The right hand pulls below: that looks up (RY) unless the player has chosen otherwise (stick_modes.cpp).
    // Keep every button pressed even when a hand lets go or disappears.
    const Buttons held[2]={{{0,-1},.25f,true,true,true},{{0,1},.75f,true,true,true}};
    constexpr WORD leftMask=XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_X|
                            XINPUT_GAMEPAD_LEFT_THUMB|XINPUT_GAMEPAD_DPAD_UP; // the thumbstick held down
    constexpr WORD rightMask=XINPUT_GAMEPAD_RIGHT_SHOULDER|XINPUT_GAMEPAD_A|
                             XINPUT_GAMEPAD_RIGHT_THUMB|XINPUT_GAMEPAD_B;
    for(bool toggle:{false,true}){
        Levers levers{};
        levers.toggle=toggle;
        // Index force on the left, squeeze travel on the right.
        HandInput hands[2]={{atGrip(0),.099f,true,true},{atGrip(1),.749f,true,false}};
        auto frame=[&](bool left,bool right,int lx=0,int ry=0){
            // Who goes somewhere with a stick leans that way.
            for(int i=0;i<2;++i) if(const auto& p=hands[i].position;std::isfinite(p.x+p.y+p.z)){
                const Vec from=atGrip(i);
                hands[i].oriented=true;
                hands[i].rotation=leansWith({p.x-from.x,0,from.z-p.z});
            }
            levers.update(hands,pair);
            auto pad=typeA(levers,held);
            return levers.side[0].latched==left && levers.side[1].latched==right &&
                   pad.wButtons==((left?leftMask:0)|(right?rightMask:0)|(left && right?XINPUT_GAMEPAD_Y:0)) && // Y: both sticks pressed
                   pad.bLeftTrigger==(left?64:0) && pad.bRightTrigger==(right?191:0) &&
                   pad.sThumbLX==lx && pad.sThumbLY==0 && pad.sThumbRX==0 && pad.sThumbRY==ry;
        };
        auto& left=hands[0];
        auto& right=hands[1];
        LEVER_CHECK(frame(false,false));
        left.pressure=.10f;
        LEVER_CHECK(frame(true,false));
        left.position.x-=.10f;
        right.pressure=.75f;
        LEVER_CHECK(frame(true,true,-32767));
        left.pressure=.051f;
        right.pressure=.351f;
        right.position.z+=.10f;
        LEVER_CHECK(frame(true,true,-32767,32767));
        left.pressure=.05f;
        LEVER_CHECK(frame(toggle,true,toggle?-32767:0,32767));
        if(toggle){
            left.pressure=.10f;
            LEVER_CHECK(frame(false,true,0,32767));
            LEVER_CHECK(frame(false,true,0,32767)); // Held press cannot toggle twice.
            left.pressure=0;
            LEVER_CHECK(frame(false,true,0,32767));
        }
        left.pressure=.10f;
        LEVER_CHECK(frame(true,true,0,32767)); // Regrip establishes a new centre.
        right.pressure=.35f;
        LEVER_CHECK(frame(true,toggle,0,toggle?32767:0));
        if(toggle){
            right.pressure=.75f;
            LEVER_CHECK(frame(true,false));
            right.pressure=0;
            LEVER_CHECK(frame(true,false));
        }
        right.pressure=.75f;
        LEVER_CHECK(frame(true,true));

        // Invalid samples must drop the affected hand immediately. Returning
        // with pressure still high must not fire a weapon or restore old travel.
        auto interrupt=[&](HandInput bad){
            left.position=atGrip(0);
            if(!frame(true,true,32767)) return false;
            left=bad;
            if(!frame(false,true) || levers.side[0].axis.x!=0) return false;
            left={atGrip(0),.10f,true,true};
            if(!frame(false,true)) return false;
            left.pressure=.051f;
            if(!frame(false,true)) return false;
            left.pressure=.05f;
            if(!frame(false,true)) return false;
            left.position.x-=.10f;
            left.pressure=.10f;
            return frame(true,true);
        };
        LEVER_CHECK(interrupt({atGrip(0),.10f,false,true}));
        for(float pressure:{nanValue,inf,-.01f,1.01f})
            LEVER_CHECK(interrupt({atGrip(0),pressure,true,true}));
        for(Vec position:{Vec{nanValue,0,0},Vec{0,inf,0},Vec{0,0,-inf}})
            LEVER_CHECK(interrupt({position,.10f,true,true}));

        levers.clear();
        right.position=atGrip(1);
        LEVER_CHECK(frame(false,false));
        right.pressure=.35f;
        LEVER_CHECK(frame(false,false));
        right.pressure=.75f;
        LEVER_CHECK(frame(false,true));
        right.position.z=atGrip(1).z+.39f;
        LEVER_CHECK(frame(false,true,0,32767)); // However far the hand goes, it is the stick that it holds.
        right.position.z=atGrip(1).z-.10f;
        LEVER_CHECK(frame(false,true,0,-32767));
        levers.clear();
        LEVER_CHECK(frame(false,false)); // Let go for another reason: squeezing on is not a new press.

        // A profile can change while tracked. Require release on the new
        // source, even when the previous sample looked like a clean release.
        left={atGrip(0),0,true,true};
        right={atGrip(1),0,true,false};
        LEVER_CHECK(frame(false,false));
        left.pressure=.10f;
        LEVER_CHECK(frame(true,false));
        left.position.x-=.10f;
        right.force=true;
        right.pressure=.10f;
        LEVER_CHECK(frame(true,false,-32767)); // Travel -> force, no phantom grab.
        right.pressure=.05f;
        LEVER_CHECK(frame(true,false,-32767));
        right.pressure=.10f;
        LEVER_CHECK(frame(true,true,-32767));
        right.position.z+=.10f;
        left.force=false;
        left.pressure=.9f;
        LEVER_CHECK(frame(false,true,0,32767)); // Force -> travel drops the old latch.
        left.pressure=.351f;
        LEVER_CHECK(frame(false,true,0,32767));
        left.pressure=.75f;
        LEVER_CHECK(frame(false,true,0,32767));
        left.pressure=.35f;
        LEVER_CHECK(frame(false,true,0,32767));
        left.pressure=.75f;
        LEVER_CHECK(frame(true,true,0,32767)); // New centre, other hand unaffected.
    }

    Levers levers{};
    HandInput hands[2]={{atGrip(0),1,true,true},{atGrip(1),1,true,true}};
    levers.update(hands,pair);
    Buttons buttons[2]{};
    buttons[0].trigger=nanValue;
    buttons[1].trigger=inf;
    auto pad=typeA(levers,buttons);
    LEVER_CHECK(!pad.bLeftTrigger && !pad.bRightTrigger);
    buttons[0].trigger=1.1f;
    buttons[1].trigger=-.1f;
    pad=typeA(levers,buttons);
    LEVER_CHECK(pad.bLeftTrigger==255 && !pad.bRightTrigger);

    for(float bad:{nanValue,inf,-inf,1.1f,-1.1f}){
        buttons[0]=buttons[1]={};
        buttons[0].stick=buttons[1].stick={0,bad};
        LEVER_CHECK(!typeA(levers,buttons).wButtons);
        buttons[0].stick=buttons[1].stick={bad,1};
        LEVER_CHECK(!typeA(levers,buttons).wButtons);
    }
    // Isolate each mapping so that swapped buttons cannot pass the held-mask checks.
    buttons[0]=buttons[1]={};
    for(int i=0;i<2;++i){
        auto& input=buttons[i];
        input.primary=true;         // the lower button: jump and quick boost (126)
        LEVER_CHECK(typeA(levers,buttons).wButtons==(i?XINPUT_GAMEPAD_A:XINPUT_GAMEPAD_X));
        input.primary=false;
        input.secondary=true;       // the upper one: the shoulder weapons
        LEVER_CHECK(typeA(levers,buttons).wButtons==
                    (i?XINPUT_GAMEPAD_RIGHT_SHOULDER:XINPUT_GAMEPAD_LEFT_SHOULDER));
        input.secondary=false;
        input.click=true;
        LEVER_CHECK(typeA(levers,buttons).wButtons==
                    (i?XINPUT_GAMEPAD_RIGHT_THUMB:XINPUT_GAMEPAD_LEFT_THUMB));
        input.click=false;
        LEVER_CHECK(!typeA(levers,buttons).wButtons);
    }
    // Left up is the scan and never a repair kit, wherever the thumb is above the middle and with whatever else is held; left down is the kit (BACKLOG 182).
    for(int y=-100;y<=100;++y) for(int x=-100;x<=100;++x) for(int with=0;with<4;++with){
        buttons[0].stick={x*.01f,y*.01f};
        buttons[0].click=with&1;buttons[0].trigger=with&2?1.f:0.f;
        const WORD said=typeA(levers,buttons).wButtons&(XINPUT_GAMEPAD_DPAD_UP|XINPUT_GAMEPAD_DPAD_DOWN);
        const bool upright=std::abs(y)>=std::abs(x) && std::abs(y)>70;
        LEVER_CHECK(said==(!upright?0:y>0?XINPUT_GAMEPAD_DPAD_DOWN:XINPUT_GAMEPAD_DPAD_UP));
        buttons[0]={};
    }
    // Right down is Y, alone and with all it is a shift for; the weapons stay as they are.
    for(XrVector2f little:{XrVector2f{0,-.69f},XrVector2f{-.9f,-.8f},XrVector2f{.9f,-.8f}}) for(int i=0;i<2;++i){
        buttons[i].stick=little;
        LEVER_CHECK(!(typeA(levers,buttons).wButtons&(XINPUT_GAMEPAD_Y|XINPUT_GAMEPAD_DPAD_UP|XINPUT_GAMEPAD_DPAD_DOWN)));
        buttons[i].stick={};
    }
    buttons[0].stick={.3f,-.9f};
    LEVER_CHECK(typeA(levers,buttons).wButtons==XINPUT_GAMEPAD_DPAD_UP);
    buttons[1].stick={.3f,-.9f};
    LEVER_CHECK(typeA(levers,buttons).wButtons==(XINPUT_GAMEPAD_DPAD_UP|XINPUT_GAMEPAD_Y));
    buttons[0].stick={};
    LEVER_CHECK(typeA(levers,buttons).wButtons==XINPUT_GAMEPAD_Y);
    // With the left stick pressed: the core expansion of TYPE A, and no target assist.
    buttons[0].click=true;
    LEVER_CHECK(typeA(levers,buttons).wButtons==(XINPUT_GAMEPAD_Y|XINPUT_GAMEPAD_LEFT_THUMB));
    buttons[0].click=false;
    buttons[1].stick={};
    // Both sticks pressed: the core expansion, with the shift control of TYPE A and the target assist of TYPE B.
    buttons[1].click=true;
    LEVER_CHECK(typeA(levers,buttons).wButtons==XINPUT_GAMEPAD_RIGHT_THUMB);
    buttons[0].click=true;
    LEVER_CHECK(typeA(levers,buttons).wButtons==(XINPUT_GAMEPAD_Y|XINPUT_GAMEPAD_LEFT_THUMB|XINPUT_GAMEPAD_RIGHT_THUMB));
    buttons[1].click=false;
    LEVER_CHECK(typeA(levers,buttons).wButtons==XINPUT_GAMEPAD_LEFT_THUMB);
    buttons[0].click=false;
    buttons[1].stick={.3f,-.9f};
    buttons[0].trigger=buttons[1].trigger=1;
    buttons[0].secondary=true;
    {
        const auto shift=typeA(levers,buttons);
        LEVER_CHECK(shift.wButtons==(XINPUT_GAMEPAD_Y|XINPUT_GAMEPAD_LEFT_SHOULDER) && shift.bLeftTrigger==255 && shift.bRightTrigger==255);
    }
    buttons[0]=buttons[1]={};
    // Left selection is valid by itself. Each weapon independently inhibits purge.
    buttons[0].stick={-1,0};
    for(auto& input:buttons){
        LEVER_CHECK(typeA(levers,buttons).wButtons==XINPUT_GAMEPAD_DPAD_LEFT);
        input.trigger=.5f;
        LEVER_CHECK(typeA(levers,buttons).wButtons==0);
        input.trigger=0;
        input.secondary=true;
        LEVER_CHECK(!(typeA(levers,buttons).wButtons&XINPUT_GAMEPAD_DPAD_LEFT));
        input.secondary=false;
    }
    return true;
}

#undef LEVER_CHECK
