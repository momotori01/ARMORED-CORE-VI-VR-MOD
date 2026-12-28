// Every operation of the game, from every controller of the table (src/controllers.hpp), in every state the pilot can be in:
// each control alone and any two of them, pressed one after the other, through the same translations as in the game.
// An operation that no control gives any more fails here, with the name of the controller.
#include "view_pad.hpp"
#include "menu_stick.hpp"
#include "menu_press.hpp"
#include "arm_trace_controls.hpp"
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <vector>
using namespace ac6;
using namespace ac6::controllers;
static int failures = 0;
namespace {
// What a hand can do with what the table binds for it.
struct Control {
    std::string name;
    bool thumb{};                 // of these a hand has one
    void (*press)(Raw&){};
};
bool has(const Profile& p, int hand, Act a) {
    for (const auto& b : p.binds) if (b.act == a && (b.hands & (hand ? Right : Left))) return true;
    return false;
}
std::vector<Control> controls(const Profile& p, int i) {
    std::vector<Control> c;
    if (has(p, i, Act::Trigger)) c.push_back({"trigger", false, [](Raw& r) { r.trigger = 1; }});
    if (has(p, i, Act::Force) || has(p, i, Act::Travel)) c.push_back({"grip", false, [](Raw& r) { r.grip = 1; }});
    if (has(p, i, Act::Primary)) c.push_back({"lower", true, [](Raw& r) { r.primary = true; }});
    if (has(p, i, Act::Secondary)) c.push_back({"upper", true, [](Raw& r) { r.secondary = true; }});
    if (has(p, i, Act::Click)) c.push_back({"stick press", true, [](Raw& r) { r.click = true; }});
    if (has(p, i, i ? Act::RightStick : Act::LeftStick)) {
        c.push_back({"stick up", true, [](Raw& r) { r.stick = {0, 1}; }});
        c.push_back({"stick down", true, [](Raw& r) { r.stick = {0, -1}; }});
        c.push_back({"stick left", true, [](Raw& r) { r.stick = {-1, 0}; }});
        c.push_back({"stick right", true, [](Raw& r) { r.stick = {1, 0}; }});
    }
    if (has(p, i, Act::Pad) && has(p, i, Act::PadPress)) {
        c.push_back({"pad up", true, [](Raw& r) { r.pad.at = {0, .8f}; r.pad.pressed = true; }});
        c.push_back({"pad down", true, [](Raw& r) { r.pad.at = {0, -.8f}; r.pad.pressed = true; }});
        c.push_back({"pad left", true, [](Raw& r) { r.pad.at = {-.8f, 0}; r.pad.pressed = true; }});
        c.push_back({"pad right", true, [](Raw& r) { r.pad.at = {.8f, 0}; r.pad.pressed = true; }});
        c.push_back({"pad middle", true, [](Raw& r) { r.pad.at = {}; r.pad.pressed = true; }});
        c.push_back({"pad touch up", true, [](Raw& r) { r.pad.at = {0, .8f}; }});
        c.push_back({"pad touch left", true, [](Raw& r) { r.pad.at = {-.8f, 0}; }});
    }
    if (has(p, i, Act::Menu)) c.push_back({"menu", true, [](Raw& r) { r.pad.menu = true; }});
    return c;
}
Raw idle(const Profile& p, int i) {
    Raw r;
    r.force = has(p, i, Act::Force);
    r.stickValid = has(p, i, i ? Act::RightStick : Act::LeftStick);
    r.pad.present = has(p, i, Act::Pad);
    r.pad.hasMenu = has(p, i, Act::Menu);
    return r;
}
enum State { Levers_, Trace, Menu_, Plain, Ashore, States };        // Ashore: a menu or a film where no AC is flown (menu_press.hpp)
const char* const states[] = {"both sticks", "ARM TRACE", "menus", "normal view", "outside a sortie"};
struct Rig {
    State state;
    PadZone zone[2];
    MenuTap tap[2];
    MenuPad menu;
    PlayPad play;
    MenuStick stick;
    MenuPress press;
    uint64_t now = 1000;
    XINPUT_GAMEPAD step(const Raw (&h)[2], unsigned ms = 11) {
        now += ms;
        if (state == Menu_) return stick.step(menu.read(h), false, now);
        if (state == Ashore) return press.step(stick.step(menu.read(h), false, now), true).pad;
        if (state == Plain) return play.step(menu.read(h, true), h, now);
        Buttons b[2]{};
        Levers l{};
        for (int i = 0; i < 2; ++i) {                      // as Display::sampleGrips (src/xr.cpp)
            b[i].stick = h[i].stick; b[i].stickValid = h[i].stickValid;
            b[i].trigger = h[i].trigger; b[i].primary = h[i].primary; b[i].secondary = h[i].secondary; b[i].click = h[i].click;
            face(zone[i], h[i].pad, h[i].stickValid, state == Trace, b[i], !i, tap[i].step(h[i].pad, now, i));
            l.side[i].latched = state == Levers_;
        }
        return armtrace::pad(state == Trace ? armtrace::both : 0, l, b);
    }
};
// Buttons with the triggers as two more bits, and the stick a menu takes for its cursor.
enum : unsigned { LT = 1u << 16, RT = 1u << 17, Up = 1u << 18, Down = 1u << 19, Left_ = 1u << 20, Right_ = 1u << 21, Move = 0xfu << 18 };
unsigned bits(const XINPUT_GAMEPAD& p) {
    return p.wButtons | (p.bLeftTrigger > 127 ? LT : 0) | (p.bRightTrigger > 127 ? RT : 0) | (p.sThumbLY > 19660 ? Up : 0) |
           (p.sThumbLY < -19660 ? Down : 0) | (p.sThumbLX < -19660 ? Left_ : 0) | (p.sThumbLX > 19660 ? Right_ : 0);
}
struct How { std::string text; unsigned cost{~0u}; };        // the plainest way: fewest controls, no thumb used twice
using Ways = std::map<unsigned, How>;
Ways reach(const Profile& p, State state) {
    struct Item { int hand; Control c; };
    std::vector<Item> all;
    for (int i = 0; i < 2; ++i) for (auto& c : controls(p, i)) all.push_back({i, c});
    Ways ways;
    auto run = [&](std::vector<size_t> order) {
        Rig rig{state};
        Raw h[2]{idle(p, 0), idle(p, 1)};
        rig.step(h); rig.step(h, 600);
        std::string text;
        unsigned cost = unsigned(order.size()) * 100;
        for (size_t k = 0; k < order.size(); ++k) {
            const auto& it = all[order[k]];
            text += (k ? " + " : "") + std::string(it.hand ? "R " : "L ") + it.c.name;
            for (size_t j = 0; j < k; ++j) if (all[order[j]].hand == it.hand && it.c.thumb && all[order[j]].c.thumb) cost += 10;
            it.c.press(h[it.hand]);
            if (state == Plain || state == Menu_ || state == Ashore) rig.step(h);
            auto keep = [&](unsigned v, unsigned extra, const char* more) {
                if (v && (!ways.count(v) || ways[v].cost > cost + extra)) ways[v] = {text + more, cost + extra};
            };
            auto note = [&](unsigned v, unsigned extra, const char* more) {
                keep(v, extra, more);
                // Under ARM TRACE the place of the thumb on a wand's pad flies the AC, the press on it as well: a quick boost ahead.
                if (state == Trace && (v & Move) && (v & ~Move)) keep(v & ~Move, extra + 2, " (and moves)");
            };
            const auto v = bits(rig.step(h));
            if (k + 1 == order.size()) {
                note(v, 0, "");
                if (state == Levers_) note(bits(rig.step(h, 700)), 1, " (held)");
                h[0] = idle(p, 0); h[1] = idle(p, 1);      // a tap: what comes after the release
                note(bits(rig.step(h)), 1, " (tap)");
            }
        }
    };
    for (size_t a = 0; a < all.size(); ++a) {
        run({a});
        for (size_t b = 0; b < all.size(); ++b) if (a != b) {
            run({a, b});
            if (state == Plain || state == Levers_)
                for (size_t c = 0; c < all.size(); ++c) if (c != a && c != b) run({a, b, c});
        }
    }
    return ways;
}
struct Need { const char* name; unsigned bits; bool thumbs = false; };  // thumbs: two controls of one thumb would not do
const std::vector<Need> sortie = {
    {"left arm weapon", LT, true}, {"right arm weapon", RT, true}, {"left shoulder weapon", XINPUT_GAMEPAD_LEFT_SHOULDER, true},
    {"right shoulder weapon", XINPUT_GAMEPAD_RIGHT_SHOULDER, true}, {"both arm weapons", LT | RT, true},
    {"both shoulder weapons", XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_RIGHT_SHOULDER, true},
    {"jump", XINPUT_GAMEPAD_A, true}, {"boost", XINPUT_GAMEPAD_B}, {"quick boost", XINPUT_GAMEPAD_X, true},
    {"assault boost", XINPUT_GAMEPAD_LEFT_THUMB, true}, {"target assist", XINPUT_GAMEPAD_RIGHT_THUMB, true},
    {"repair kit", XINPUT_GAMEPAD_DPAD_UP}, {"scan", XINPUT_GAMEPAD_DPAD_DOWN}, {"answer left", XINPUT_GAMEPAD_DPAD_LEFT}, {"answer right", XINPUT_GAMEPAD_DPAD_RIGHT},
    {"access, shift", XINPUT_GAMEPAD_Y}, {"core expansion", XINPUT_GAMEPAD_Y | XINPUT_GAMEPAD_LEFT_THUMB | XINPUT_GAMEPAD_RIGHT_THUMB, true},
    {"reload left arm", XINPUT_GAMEPAD_Y | LT}, {"reload right arm", XINPUT_GAMEPAD_Y | RT},
    {"reload left shoulder", XINPUT_GAMEPAD_Y | XINPUT_GAMEPAD_LEFT_SHOULDER, true},
};
const std::vector<Need> cabinOnly = {                       // TYPE A as the game has it, and both hands go on flying
    {"assault boost with the shift", XINPUT_GAMEPAD_Y | XINPUT_GAMEPAD_LEFT_THUMB, true},
};
const std::vector<Need> plainOnly = {                       // the cabin has the ring and the purge switches for these
    {"pause", XINPUT_GAMEPAD_START}, {"purge left arm", XINPUT_GAMEPAD_DPAD_LEFT | LT},
    {"purge right arm", XINPUT_GAMEPAD_DPAD_LEFT | RT}, {"purge left shoulder", XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_LEFT_SHOULDER},
    {"purge right shoulder", XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_RIGHT_SHOULDER},
};
const std::vector<Need> trace = {                           // weapons stand still, the sticks fly
    {"jump", XINPUT_GAMEPAD_A, true}, {"quick boost", XINPUT_GAMEPAD_X, true}, {"assault boost", XINPUT_GAMEPAD_LEFT_THUMB, true},
    {"target assist", XINPUT_GAMEPAD_RIGHT_THUMB, true}, {"forward", Up, true}, {"to the left", Left_, true},
    {"core expansion", XINPUT_GAMEPAD_Y | XINPUT_GAMEPAD_LEFT_THUMB | XINPUT_GAMEPAD_RIGHT_THUMB, true},
};
const std::vector<Need> menus = {
    {"confirm", XINPUT_GAMEPAD_A, true}, {"back", XINPUT_GAMEPAD_B, true}, {"X", XINPUT_GAMEPAD_X, true}, {"Y", XINPUT_GAMEPAD_Y, true},
    {"page left", XINPUT_GAMEPAD_LEFT_SHOULDER, true}, {"page right", XINPUT_GAMEPAD_RIGHT_SHOULDER, true}, {"LT", LT, true}, {"RT", RT, true},
    {"system", XINPUT_GAMEPAD_START, true}, {"photo mode", XINPUT_GAMEPAD_BACK, true},
    {"L3", XINPUT_GAMEPAD_LEFT_THUMB, true}, {"R3", XINPUT_GAMEPAD_RIGHT_THUMB, true},
};
// Known and written down in docs/controllers.md. Anything else that is missing is a fault.
bool known(const std::string& profile, State s, const std::string& need) {
    const bool wand = profile.find("vive") != std::string::npos, quest = profile.find("touch") != std::string::npos;
    if (s == Menu_ && quest && need == "photo mode") return true;            // one menu button, and it is START. Outside a sortie the left stick is SELECT
    if (s == Menu_ && wand && (need == "L3" || need == "R3")) return true;   // no stick to press in
    if (s == Ashore && (need == "L3" || need == "R3")) return true;          // SELECT instead of the one, START beside the other (173)
    return false;
}
}
int main(int argc, char**) {
    for (const auto& p : profiles) for (int s = 0; s < States; ++s) {
        const auto ways = reach(p, State(s));
        auto needs = s == Menu_ || s == Ashore ? menus : s == Trace ? trace : sortie;
        if (s == Plain) needs.insert(needs.end(), plainOnly.begin(), plainOnly.end());
        if (s == Levers_) needs.insert(needs.end(), cabinOnly.begin(), cabinOnly.end());
        if (argc > 1) std::printf("\n%s, %s\n", p.name, states[s]);
        for (const auto& n : needs) {
            const auto w = ways.find(n.bits);
            const bool there = w != ways.end(), awkward = there && w->second.cost % 100 >= 10, open = known(p.name, State(s), n.name);
            if (argc > 1) std::printf("  %-22s %s%s\n", n.name, there ? w->second.text.c_str() : "NONE", awkward ? "   (one thumb, two controls)" : "");
            if ((!there || (awkward && n.thumbs)) != open) {
                std::printf("FAILED %s, %s: %s %s\n", p.name, states[s], n.name, open ? "is there now: take it out of known()" : there ? "needs one thumb twice" : "cannot be reached");
                ++failures;
            }
        }
        if (s == Menu_) for (auto [pad, stick] : {std::pair{XINPUT_GAMEPAD_DPAD_UP, Up}, {XINPUT_GAMEPAD_DPAD_DOWN, Down}, {XINPUT_GAMEPAD_DPAD_LEFT, Left_}, {XINPUT_GAMEPAD_DPAD_RIGHT, Right_}})
            if (!ways.count(unsigned(pad)) && !ways.count(stick)) { std::printf("FAILED %s, menus: no cursor\n", p.name); ++failures; }
        // Either stick selects, by itself (110). A wand without sticks has its left pad.
        if (s == Menu_ && has(p, 1, Act::RightStick)) for (int hand = 0; hand < 2; ++hand) for (int way = 0; way < 4; ++way) {
            Rig rig{Menu_};
            Raw h[2]{idle(p, 0), idle(p, 1)};
            rig.step(h); rig.step(h);
            h[hand].stick = way == 0 ? XrVector2f{0, 1} : way == 1 ? XrVector2f{0, -1} : way == 2 ? XrVector2f{-1, 0} : XrVector2f{1, 0};
            unsigned got = 0;
            for (int k = 0; k < 6; ++k) got |= bits(rig.step(h));
            h[hand].stick = {};
            for (int k = 0; k < 30; ++k) got |= bits(rig.step(h));
            if (got != (Up << way) || bits(rig.step(h))) { std::printf("FAILED %s, menus: %s stick, way %d gives %x\n", p.name, hand ? "right" : "left", way, got); ++failures; }
        }
    }
    if (failures) { std::printf("%d failures\n", failures); return 1; }
    std::puts("controller reach OK");
}
