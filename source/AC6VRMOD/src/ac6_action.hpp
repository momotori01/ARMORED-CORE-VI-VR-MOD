#pragma once
// What the player's AC is doing just now and by whose will: a swing of its own (melee, a shot out of a stance, a charged
// shot, the kick, the core expansion) or something the enemy does to it (stagger, a hit that breaks the stance, being
// blown away, shot down). For the seat: while the AC swings its own torso the cockpit stays with the lock sight
// (backlog 76). Reads only. Evidence: docs/ac6_memory_map.md, "今どの動作の最中か".
//
// The game runs one state machine for the whole body and one for each weapon. A state's record names its kind and its
// motion, so begin and end are the updates in which the game itself changes the state; no motion has to be timed.
#include "ac6_mem.hpp"
#include <algorithm>
#include <cmath>
#include <iterator>

namespace ac6::action {

enum class Doer : uint8_t {
    unknown,  // could not be read: treat the AC as moving in the ordinary way
    none,     // standing, walking, boosting, quick boost, assault boost, a shot that leaves the torso where it is
    own,      // the AC swings its torso by the pilot's will
    foe       // the enemy moves it. Always before `own`
};
enum class Move : uint8_t { none, melee, shot, kick, core, struck };

struct Now {
    Doer doer{Doer::unknown};
    Move move{Move::none};
    int kind{-1};        // the state's kind: of the whole body, or of the weapon when machine >= 0
    float seconds{};     // since the state began
    int motion{};        // the motion of that state, without the weapon's set
    int swing{};         // how far this motion turns the torso at most, degrees; 0 = not known
    int machine{-1};     // -1 the whole body, 0 / 1 left / right arm, 2 / 3 left / right shoulder, 13 core expansion
    bool whole{};        // a weapon moves the whole body, legs too: melee, a stance. False for the kick
};

namespace off {
    // whole body, from the module at Mod_AimTurn
    constexpr uint32_t Body_State   = 0x20 + 0x10;    // int: number of the state in the file's order
    constexpr uint32_t Body_Seconds = 0x20 + 0x60;    // float
    constexpr uint32_t Body_Data    = 0x20 + 0x68;    // -> handle; what follows is at +8 in it
    // weapons
    constexpr uint32_t Part_First   = 0x2700, Part_Step = 0x1340;
    constexpr uint32_t Part_State   = 0x00;           // int
    constexpr uint32_t Part_Data    = 0x18;           // -> handle; what follows is at +0 in it
    // handle
    constexpr uint32_t Data_Head    = 0x00;           // -> uint32 [first state, how many, first motion, how many], from the start of the data
    constexpr uint32_t Data_Version = 0x08;           // int
    constexpr uint32_t Data_Start   = 0x10;           // -> the data
    // state record
    constexpr uint32_t State_Kind   = 0x02;           // uint16
    constexpr uint32_t State_Motion = 0x10;           // int16, place in the list of motions, -1 = none
    constexpr uint32_t State_Left   = 0x62;           // int16, the same for a weapon on the left, -1 = none
    constexpr uint32_t State_Right  = 0x64;
    // animation of the character: [[chr + Chr_ChrCtrl] + 0x20], one request for each layer
    constexpr uint32_t Ctrl_Anim    = 0x20;
    constexpr uint32_t Anim_Step    = 0xB0;           // int at +0: weapon's set * 1000000 + motion
    constexpr uint32_t Module_Owner = 0x08;           // -> the character
}
constexpr uint32_t kStateSize = 0xA0, kMotionSize = 0x60, kVersion = 0x3000C;
constexpr int kLayers = 32;
constexpr int kParts[]{0, 1, 2, 3, 13};  // even = left: seen in the game, with the left trigger 0 moves and layer 9 plays 30040

// Kinds of the whole body that are the enemy's doing. The names are the developers' own (docs/ac6_memory_map.md).
// 200, the light jerk laid over any motion, is none of them: it does not break what the AC is doing.
[[nodiscard]] constexpr bool struckKind(int kind) noexcept {
    switch (kind) {
    case 24:   // damage
    case 40:   // guard broken
    case 111:  // blown away
    case 117:  // damage in flight
    case 25: case 180:  // shot down (their motions are 10000 to 10900)
    case 181: case 182: case 183:  // waiting shot down
        return true;
    default: return false;
    }
}
// Struck motions of states that have no kind of their own. +100000 = in the air.
[[nodiscard]] constexpr bool struckMotion(int motion) noexcept {
    const int n = motion >= 100000 && motion < 200000 ? motion - 100000 : motion;
    return (n >= 5300 && n < 5400) || n == 5602 || n == 5603 || n == 5610 || (n >= 6000 && n < 6100) || (n >= 10000 && n < 12000);
}
constexpr int kKickMotion = 26830, kKickSwing = 70;
// The body's part while a weapon moves all of it: melee from the lunge on, a shot out of a stance. +100000 = in the air.
[[nodiscard]] constexpr bool weaponMotion(int motion) noexcept { return motion == 92 || motion == 100092; }
[[nodiscard]] constexpr bool meleeMotion(int motion) noexcept { return motion >= 39000 && motion < 41000; }
[[nodiscard]] constexpr bool coreMotion(int motion) noexcept { return motion >= 50100 && motion < 50200; }

// Shots that turn the torso by 10 degrees or more, and how far: the largest of the four kinds of legs.
struct Swing { int motion; int degrees; };
constexpr Swing kSwings[]{
    {200030120, 11}, {200030124, 62}, {200030130, 60}, {200030140, 11}, {200030144, 62}, {200030150, 60},
    {200031020, 13}, {200031021, 10}, {200031022, 12}, {200031030, 19}, {200031120, 25}, {200031121, 21},
    {200031122, 21}, {200031124, 60}, {200031130, 60}, {200032020, 96}, {200032022, 55}, {200032030, 57},
    {200032040, 86}, {202031020, 21}, {202031021, 21}, {202031022, 21}, {202031030, 21}, {202032030, 60},
    {204030020, 31}, {204030021, 31}, {204030022, 32}, {204030030, 41}, {204030040, 31}, {204030041, 32},
    {204030042, 32}, {204030050, 40}, {205030023, 11}, {205030030, 18}, {205030043, 11}, {205030050, 18},
    {206030020, 50}, {206030021, 50}, {206030030, 51}, {206030040, 50}, {206030041, 50}, {206030050, 51},
    {207030120, 18}, {207030130, 13}, {207030140, 18}, {207030150, 13}, {208031020, 21}, {208031021, 30},
    {208031022, 21}, {208031030, 30}, {209030030, 11}, {209030050, 11}, {210030030, 11}, {210030050, 11},
    {211030130, 61}, {211030150, 61}, {211030230, 63}, {211030250, 63}, {212030130, 60}, {212030150, 60},
    {215030030, 12}, {215030050, 13}, {215030124, 78}, {215030130, 50}, {215030144, 78}, {215030150, 49},
    {217030124, 60}, {217030130, 60}, {217030144, 60}, {217030150, 60}, {218030130, 62}, {218030150, 62},
    {219030030, 18}, {219030050, 18}, {219030130, 60}, {219030150, 60}, {220030230, 63}, {220030250, 62},
    {221030023, 11}, {221030030, 17}, {221030043, 11}, {221030050, 17}, {223030120, 19}, {223030140, 19},
    {301030030, 21},
};
[[nodiscard]] constexpr int shotSwing(int setAndMotion) noexcept {
    const auto i = std::lower_bound(std::begin(kSwings), std::end(kSwings), setAndMotion,
                                    [](const Swing& s, int v) { return s.motion < v; });
    return i != std::end(kSwings) && i->motion == setAndMotion ? i->degrees : 0;
}

struct State { int kind{-1}; int motion{-1}; };
// The record of state `index` behind a handle (`data` = the address of its Data_Head). side: -1 whole body, 0 right, 1 left.
[[nodiscard]] inline std::optional<State> state(const mem::Memory& m, uintptr_t data, int index, int side) noexcept {
    const auto head = mem::ptr(m, data + off::Data_Head), start = mem::ptr(m, data + off::Data_Start);
    int32_t version{};
    uint32_t h[4]{};
    if (!head || !start || !mem::get(m, data + off::Data_Version, version) || version != kVersion || !mem::get(m, head, h) ||
        index < 0 || static_cast<uint32_t>(index) >= h[1] || h[1] > 4096 || h[3] > 4096) return std::nullopt;
    uint8_t r[kStateSize]{};
    if (!mem::get(m, start + h[0] + static_cast<uintptr_t>(index) * kStateSize, r)) return std::nullopt;
    const auto s16 = [&r](uint32_t at) { int16_t v{}; std::memcpy(&v, r + at, sizeof v); return v; };
    State s{static_cast<uint16_t>(s16(off::State_Kind)), -1};
    int place = side < 0 ? -1 : s16(side ? off::State_Left : off::State_Right);
    if (place < 0) place = s16(off::State_Motion);
    if (place >= 0 && static_cast<uint32_t>(place) < h[3] &&
        !mem::get(m, start + h[2] + static_cast<uintptr_t>(place) * kMotionSize, s.motion)) return std::nullopt;
    return s;
}

// `module28` = the character's module at Mod_AimTurn. Game thread. Nothing is written.
[[nodiscard]] inline Now read(const mem::Memory& m, uintptr_t module28) noexcept {
    Now now;
    int32_t index{};
    if (!module28 || !mem::get(m, module28 + off::Body_State, index)) return now;
    const auto handle = mem::ptr(m, module28 + off::Body_Data);
    const auto body = handle ? state(m, handle + 8, index, -1) : std::nullopt;
    if (!body) return now;
    now.kind = body->kind;
    now.motion = body->motion;
    now.seconds = mem::getOr(m, module28 + off::Body_Seconds, 0.f);
    now.doer = Doer::none;
    if (struckKind(body->kind) || struckMotion(body->motion)) {
        now.doer = Doer::foe;
        now.move = Move::struck;
        return now;
    }
    if (body->motion == kKickMotion) {
        now.doer = Doer::own;
        now.move = Move::kick;
        now.swing = kKickSwing;
        return now;
    }
    // The weapon that turns the torso farthest
    int layers[kLayers]{};
    bool haveLayers{}, tried{};
    for (const int part : kParts) {
        const auto at = module28 + off::Part_First + static_cast<uintptr_t>(part) * off::Part_Step;
        const auto data = mem::ptr(m, at + off::Part_Data);
        if (!data || !mem::get(m, at + off::Part_State, index)) continue;
        const auto s = state(m, data, index, part < 4 && !(part & 1) ? 1 : 0);
        if (!s || s->motion < 30000) continue;
        Move move = Move::none;
        int swing = 0;
        if (meleeMotion(s->motion)) move = Move::melee;
        else if (coreMotion(s->motion)) move = Move::core;
        if (move == Move::none || move == Move::melee) {
            // which weapon it is: its motions are played as set * 1000000 + motion
            if (!tried) {
                tried = true;
                const auto chr = mem::ptr(m, module28 + off::Module_Owner);
                const auto ctrl = chr && mem::module(m, chr, mem::off::Mod_AimTurn) == module28 ? mem::ptr(m, chr + mem::off::Chr_ChrCtrl) : 0;
                const auto anim = ctrl ? mem::ptr(m, ctrl + off::Ctrl_Anim) : 0;
                haveLayers = anim != 0;
                for (int i = 0; anim && i < kLayers; ++i) layers[i] = mem::getOr(m, anim + static_cast<uintptr_t>(i) * off::Anim_Step, 0);
            }
            if (haveLayers && move == Move::none)
                for (const int layer : layers)
                    if (layer >= 200000000 && layer < 400000000 && layer % 1000000 == s->motion) swing = (std::max)(swing, shotSwing(layer));
            if (swing) move = Move::shot;
        }
        if (move == Move::none || (now.doer == Doer::own && (now.move == Move::melee || swing <= now.swing) && move != Move::melee)) continue;
        now = {Doer::own, move, s->kind, 0.f, s->motion, swing, part};
    }
    if (weaponMotion(body->motion)) {
        now.whole = true;
        if (now.doer == Doer::none) {  // whichever weapon it is
            now.doer = Doer::own;
            now.move = Move::shot;
        }
    }
    return now;
}

// Where the lock sight points: the yaw the strafe part turns the body to (ac6_strafe.hpp, sampleRest, the same numbers), so
// a seat held on it and the body cannot disagree. forward(yaw) = (-sin, 0, -cos). `ctrl` = the player's ChrCtrl. Game thread.
struct Sight {
    float yaw{};       // rad, from the body's position to the point
    mem::Vec3 point;   // world
};
[[nodiscard]] inline std::optional<Sight> sight(const mem::Memory& m, uintptr_t ctrl) noexcept {
    const auto chr = ctrl ? mem::ptr(m, ctrl + mem::off::Ctrl_Owner) : 0;
    const auto pose = chr ? mem::physicsPose(m, chr) : std::nullopt;
    const auto ctl = pose ? mem::controller(m, ctrl) : 0;
    Sight s;
    if (!ctl || !mem::get(m, ctl + mem::off::Ctl_AimPoint, s.point)) return std::nullopt;
    const float dx = s.point.x - pose->position.x, dz = s.point.z - pose->position.z, away = dx * dx + dz * dz;
    if (!(away >= 1.f) || !std::isfinite(away)) return std::nullopt;  // nearer than a metre: no direction
    s.yaw = std::atan2(-dx, -dz);
    return s;
}

}
