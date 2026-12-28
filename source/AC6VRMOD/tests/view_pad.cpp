// The VR controllers as a gamepad in the game's own view: what a controller has no button for.
#include "view_pad.hpp"
#include <cstdio>
using namespace ac6;
using namespace ac6::controllers;
static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); ++failures; } } while (0)
namespace {
struct Rig {
    MenuPad menu;
    PlayPad play;
    Raw hands[2]{};
    uint64_t now = 1000;
    explicit Rig(bool sticks) {
        for (auto& h : hands) { h.stickValid = sticks; h.pad.present = !sticks; }
        step(); step();                                   // everything seen released once
    }
    XINPUT_GAMEPAD step(unsigned ms = 11) { now += ms; return play.step(menu.read(hands, true), hands, now); }
};
}
int main() {
    {   // Index: a menu control in both hands, no D-pad
        Rig r(true);
        r.hands[0].pad.hasMenu = r.hands[1].pad.hasMenu = true;
        r.hands[0].stick = {.5f, 1};
        r.hands[1].stick = {-.8f, .1f};
        r.hands[0].trigger = 1;
        auto p = r.step();
        CHECK(p.sThumbLY == 32767 && p.sThumbRX < -26000 && p.bLeftTrigger == 255 && !p.wButtons);   // as it is
        r.hands[0].trigger = 0;
        r.hands[1].pad.menu = true;
        CHECK(r.step().wButtons == XINPUT_GAMEPAD_START);
        r.hands[1].pad.menu = false;
        r.hands[1].stick = {};
        r.hands[0].pad.menu = true;
        p = r.step();
        CHECK(!p.wButtons && p.sThumbLY == 32767);        // the AC goes on moving
        r.hands[1].stick = {.1f, .9f};
        p = r.step();
        CHECK(p.wButtons == XINPUT_GAMEPAD_DPAD_UP && !p.sThumbRY && !p.sThumbRX);   // the repair kit, and the camera stays
        r.hands[1].stick = {.9f, .5f};
        CHECK(r.step().wButtons == XINPUT_GAMEPAD_DPAD_UP);   // a direction stays until the stick was back
        r.hands[1].stick = {};
        CHECK(!r.step().wButtons);
        r.hands[1].stick = {.9f, .5f};
        CHECK(r.step().wButtons == XINPUT_GAMEPAD_DPAD_RIGHT);
        r.hands[0].pad.menu = false;
        p = r.step();
        CHECK(!p.wButtons && !p.sThumbRX);                // used: no BACK, and the camera waits for the stick
        CHECK(!r.step(700).sThumbRX);
        r.hands[1].stick = {};
        r.step();
        r.hands[1].stick = {.5f, 0};
        CHECK(r.step().sThumbRX > 16000);
        r.hands[1].stick = {};
        r.hands[0].pad.menu = true;                       // a tap alone is the button
        CHECK(!r.step(50).wButtons);
        r.hands[0].pad.menu = false;
        CHECK(r.step().wButtons == XINPUT_GAMEPAD_BACK && r.step(80).wButtons == XINPUT_GAMEPAD_BACK && !r.step(40).wButtons);
        r.hands[0].pad.menu = true;                       // held for long and nothing done: nothing
        r.step();
        r.step(900);
        r.hands[0].pad.menu = false;
        CHECK(!r.step().wButtons);
        // D-pad left with a weapon: that one alone, as the switches of the cabin send it
        r.hands[0].pad.menu = true;
        r.hands[1].stick = {-1, 0};
        CHECK(r.step().wButtons == XINPUT_GAMEPAD_DPAD_LEFT);
        r.hands[1].trigger = 1;
        r.hands[0].grip = 1;
        r.hands[0].force = true;
        r.hands[1].primary = true;
        p = r.step();
        CHECK(p.wButtons == XINPUT_GAMEPAD_DPAD_LEFT && p.bRightTrigger == 255 && !p.bLeftTrigger && !p.sThumbLY);
        r.hands[1].trigger = 0;
        r.step();
        p = r.step();
        CHECK(p.wButtons == (XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_LEFT_SHOULDER) && !p.bRightTrigger);
        // A weapon that was firing as the left came is not thrown away: it goes on, and the left waits until it is let go.
        r.hands[0].grip = 0;
        r.hands[1].primary = false;
        r.hands[1].stick = {};
        r.hands[0].pad.menu = false;
        r.step(); r.step();
        r.hands[1].trigger = 1;
        r.step();
        r.hands[0].pad.menu = true;
        r.hands[1].stick = {-1, 0};
        for (int k = 0; k < 3; ++k) { p = r.step(); CHECK(!p.wButtons && p.bRightTrigger == 255 && !p.sThumbRX); }
        r.hands[1].trigger = 0;
        CHECK(r.step().wButtons == XINPUT_GAMEPAD_DPAD_LEFT);
        r.hands[1].trigger = 1;
        p = r.step();
        CHECK(p.wButtons == XINPUT_GAMEPAD_DPAD_LEFT && p.bRightTrigger == 255);   // pulled after it: the purge
    }
    {   // Quest: one menu button, left. It is START.
        Rig r(true);
        r.hands[0].pad.hasMenu = true;
        r.hands[0].pad.menu = true;
        CHECK(!r.step().wButtons);
        r.hands[0].pad.menu = false;
        CHECK(r.step().wButtons == XINPUT_GAMEPAD_START);
        CHECK(!r.step(200).wButtons);
        // X and Y together are the menu button as well: SteamVR keeps the real one. Neither alone until both are let go.
        r.hands[0].primary = r.hands[0].secondary = true;
        CHECK(!r.step().wButtons);
        r.hands[1].stick = {0, 1};
        CHECK(r.step().wButtons == XINPUT_GAMEPAD_DPAD_UP);
        r.hands[1].stick = {};
        r.step();
        r.hands[0].primary = false;
        CHECK(!r.step().wButtons);
        r.hands[0].secondary = false;
        CHECK(!r.step().wButtons);
        r.hands[0].secondary = true;
        CHECK(r.step().wButtons == XINPUT_GAMEPAD_Y);
        r.hands[0].secondary = false;
        r.step();
        r.hands[0].primary = r.hands[0].secondary = true;                   // short and alone: START
        r.step(50);
        r.hands[0].primary = r.hands[0].secondary = false;
        CHECK(r.step().wButtons == XINPUT_GAMEPAD_START && !r.step(200).wButtons);
    }
    {   // An Index has its own: A and B stay what they are
        Rig r(true);
        r.hands[0].pad.hasMenu = r.hands[1].pad.hasMenu = true;
        r.hands[0].primary = r.hands[0].secondary = true;
        CHECK(r.step().wButtons == (XINPUT_GAMEPAD_X | XINPUT_GAMEPAD_Y));
    }
    {   // Held while the view changes: nothing until it was let go
        Rig r(true);
        r.hands[0].pad.hasMenu = r.hands[0].pad.menu = true;
        r.play.reset();
        r.hands[1].stick = {0, 1};
        auto p = r.step();
        CHECK(!p.wButtons && p.sThumbRY == 32767);
        r.hands[0].pad.menu = false;
        CHECK(!r.step().wButtons);
    }
    {   // Vive: the pads are the sticks
        Rig r(false);
        r.hands[0].pad.at = {0, 1};
        r.hands[1].pad.at = {-.5f, 0};
        auto p = r.step();
        CHECK(p.sThumbLY == 32767 && p.sThumbRX < -16000 && !p.wButtons);
        r.hands[0].pad = {{0, .1f}, true, true};
        r.hands[1].pad = {{0, .1f}, true, true};
        p = r.step();
        CHECK(p.wButtons == (XINPUT_GAMEPAD_LEFT_THUMB | XINPUT_GAMEPAD_RIGHT_THUMB | XINPUT_GAMEPAD_Y) && !p.sThumbLY);   // the core expansion
        r.hands[0].pad.pressed = r.hands[1].pad.pressed = false;
        r.step();
        r.hands[0].pad = {{0, .9f}, true, true};
        r.hands[1].pad = {{0, -.9f}, true, true};
        CHECK(r.step().wButtons == (XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_A));
        r.hands[0].pad.at = {NAN, 0};
        r.hands[0].pad.pressed = false;
        CHECK(!r.step().sThumbLX);
    }
    for (bool sticks : {false, true}) {   // Vive, and WMR with its sticks: the left pad's left, then a weapon
        Rig r(false);
        for (auto& h : r.hands) { h.stickValid = sticks; h.pad.hasMenu = true; }
        r.step();
        const auto side = [&](bool down) { r.hands[0].pad.at = {-.9f, 0}; r.hands[0].pad.pressed = down; };
        side(true);
        CHECK(r.step().wButtons == XINPUT_GAMEPAD_DPAD_LEFT);
        for (int k = 0; k < 4; ++k) {
            const auto arm = [&](float on) { (k < 2 ? r.hands[k].trigger : r.hands[k - 2].grip) = on; };
            arm(1);
            auto p = r.step();
            CHECK(p.wButtons == WORD(XINPUT_GAMEPAD_DPAD_LEFT | (k == 2 ? XINPUT_GAMEPAD_LEFT_SHOULDER : k == 3 ? XINPUT_GAMEPAD_RIGHT_SHOULDER : 0)) &&
                  p.bLeftTrigger == (k == 0 ? 255 : 0) && p.bRightTrigger == (k == 1 ? 255 : 0));
            side(false);
            r.step();
            side(true);                                   // still firing: no purge of what the pilot shoots with
            p = r.step();
            CHECK(p.wButtons == WORD(k == 2 ? XINPUT_GAMEPAD_LEFT_SHOULDER : k == 3 ? XINPUT_GAMEPAD_RIGHT_SHOULDER : 0) &&
                  p.bLeftTrigger == (k == 0 ? 255 : 0) && p.bRightTrigger == (k == 1 ? 255 : 0));
            arm(0);
            CHECK(r.step().wButtons == XINPUT_GAMEPAD_DPAD_LEFT);
        }
        side(false);
        CHECK(!r.step().wButtons);
    }
    std::printf(failures ? "%d failed\n" : "ok\n", failures);
    return failures ? 1 : 0;
}
