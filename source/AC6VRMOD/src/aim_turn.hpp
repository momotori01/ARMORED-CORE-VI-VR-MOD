#pragma once
// 129: the aim up or down to the horizon in a tenth to a sixth of a second, from any angle.
//
// The game's stick turns the aim by 72 to 95 degrees a second and no faster, so this does not ask for a turn. The camera of
// the aim keeps its direction as two points, the one it looks at from (eye) and the one it turns about (pivot): every frame
// exe+0x6CDFF0 takes both angles from them, adds the stick, draws the up and down one towards the angle it last had by the
// stick, and makes both points anew. So the eye is led around the pivot here, up and down only, and the two angles that go
// with it are given along. Whatever turns the aim to the left and right meanwhile goes on.
//
// Tried in the real game on 12-24 (AC TEST, written from outside): from 44 degrees up, 42 and 81 down, while turning, in an
// assault boost and with the target assist the aim comes to the horizon and stays, the turn to the side goes on. The picture
// looks 1.0 degree lower than the two points say (0.1 in an assault boost), so level is where the picture is level.
//
// Written on the game thread, once per update of the own AC (ac6_strafe_hook.hpp), before the camera's own turn comes. The
// picture's thread asks, looks how far it is, and takes it back.
#include "ac6_mem.hpp"
#include <atomic>
#include <cmath>
#include <cstdint>
#include <optional>

namespace ac6::aimlevel {
constexpr float kDegree = 3.14159265f / 180;

struct Points {
    uintptr_t part{};
    float pivot[3]{}, eye[3]{};
    float pitch{}, rest{};              // as the game counts them
    bool held{};                        // the fixed lock has the aim, or the game leads it back itself
    float up{}, distance{}, flat{};     // of eye to pivot: elevation in radians, metres, metres over the ground
    std::optional<float> lean;          // how much higher the picture looks than that; nothing in a jolt of the picture
};
// Nothing: no aim camera, or it is not what it was read to be.
[[nodiscard]] inline std::optional<Points> points(const mem::Memory& m) noexcept {
    uintptr_t manager{}, camera{}, vtable{};
    Points p;
    uint8_t locked{}, returning{};
    float forward[3]{};
    if (!m.base() || !mem::get(m, m.base() + mem::rva::LockTgtMan, manager) || !mem::plausible(manager) ||
        !mem::get(m, manager + mem::off::LockMgr_AimCamera, camera) || !mem::plausible(camera) ||
        !mem::get(m, camera + mem::off::AimCam_Part, p.part) || !mem::plausible(p.part) || !mem::get(m, camera + 0x30, forward) ||
        !mem::get(m, p.part, vtable) || vtable != m.base() + mem::rva::AimPartVtable ||
        !mem::get(m, p.part + mem::off::AimPart_Pivot, p.pivot) || !mem::get(m, p.part + mem::off::AimPart_Eye, p.eye) ||
        !mem::get(m, p.part + mem::off::AimPart_Pitch, p.pitch) || !mem::get(m, p.part + mem::off::AimPart_Rest, p.rest) ||
        !mem::get(m, p.part + mem::off::AimPart_Locked, locked) || !mem::get(m, p.part + mem::off::AimPart_Returning, returning)) return {};
    const float x = p.pivot[0] - p.eye[0], y = p.pivot[1] - p.eye[1], z = p.pivot[2] - p.eye[2];
    p.flat = std::hypot(x, z);
    p.distance = std::hypot(p.flat, y);
    if (!(p.distance > .05f && p.distance < 200) || !(p.flat > .001f*p.distance) || !(std::abs(p.pitch) < 1.6f) || !(std::abs(p.rest) < 1.6f)) return {};
    p.up = std::atan2(y, p.flat);
    const float lean = std::asin(std::fmin(std::fmax(forward[1], -1.f), 1.f)) - p.up;
    if (std::abs(lean) < 2*kDegree) p.lean = lean;
    p.held = locked || returning;
    return p;
}

class Turn {
public:
    enum class State : uint8_t { idle, asked, going, level, held, refused, lost };
    // As an eye goes: off at once, a soft end, and a long way hardly takes longer than a short one. 45 degrees in 0.126 s, nine
    // tenths of them in 0.086 (42n: the same rise and fall of the speed in 0.18 s, nine tenths in 0.145).
    [[nodiscard]] static constexpr double seconds(float way) noexcept { return .09 + .0008*double(way < 0 ? -way : way)/double(kDegree); }
    [[nodiscard]] static constexpr float part(float u) noexcept { const float left = 1 - u; return 1 - left*left*left*(1 + 3*u); }
    static constexpr double kSettles = .06;             // seconds after the way, for a picture whose lean still changes
    static constexpr double kFirst = .011;              // the first picture has moved already
    static constexpr float kAgree = 3*kDegree;          // the angle, the points and the picture say the same
    static constexpr float kStays = 2.5f*kDegree;       // what was written is still there, an assist may have drawn at it
    static constexpr int kMisses = 3;                   // updates in a row

    // The picture's thread.
    void ask() noexcept { state_.store(State::asked, std::memory_order_release); }
    void drop() noexcept { state_.store(State::idle, std::memory_order_release); }
    [[nodiscard]] State state() const noexcept { return state_.load(std::memory_order_acquire); }
    // The game thread, once per update.
    [[nodiscard]] bool wanted() const noexcept { const auto s = state(); return s == State::asked || s == State::going; }
    void update(const mem::Memory& m, double now) noexcept {
        auto s = state();
        if (s != State::asked && s != State::going) return;
        const auto p = points(m);
        if (!p) return end(s, s == State::asked ? State::refused : State::lost);
        if (p->held) return end(s, State::held);
        if (s == State::asked) level = 0;
        if (p->lean) level = -*p->lean;
        if (s == State::asked) {
            if (std::abs(std::abs(p->pitch) - std::abs(p->up)) > kAgree) return end(s, State::refused);
            from = wrote = p->up;
            sign = p->pitch*p->up < 0 ? -1.f : 1.f;
            begun = now - kFirst;
            takes = seconds(from);
            whole = false;
            misses = 0;
            if (!state_.compare_exchange_strong(s, State::going, std::memory_order_acq_rel)) return;
            s = State::going;
        } else {
            const bool stays = std::abs(p->up - wrote) <= kStays;
            misses = stays ? 0 : misses + 1;
            if (misses >= kMisses) return end(s, State::lost);
            // The last step is written. A picture that goes on leaning, as when an assault boost begins, is followed for a moment more.
            if (stays && whole && (std::abs(wrote - level) < .05f*kDegree || now - begun >= takes + kSettles)) return end(s, State::level);
        }
        const float u = float(std::fmin(std::fmax((now - begun)/takes, 0.), 1.));
        const float up = from + (level - from)*part(u);
        const float out = std::cos(up)*p->distance/p->flat;
        const float eye[3]{p->pivot[0] - (p->pivot[0] - p->eye[0])*out, p->pivot[1] - std::sin(up)*p->distance,
                           p->pivot[2] - (p->pivot[2] - p->eye[2])*out};
        const float angle = sign*up;
        if (state() != State::going) return;            // taken back in between
        if (!mem::put(m, p->part + mem::off::AimPart_Eye, eye) || !mem::put(m, p->part + mem::off::AimPart_Pitch, angle) ||
            !mem::put(m, p->part + mem::off::AimPart_Rest, angle)) return end(s, State::lost);
        wrote = up;
        whole = u >= 1;
    }

private:
    // Not when the other thread has taken it back, or asked again, meanwhile.
    void end(State now, State next) noexcept { state_.compare_exchange_strong(now, next, std::memory_order_acq_rel); }
    std::atomic<State> state_{State::idle};
    double begun{}, takes{};
    float from{}, wrote{}, level{}, sign{1};
    bool whole{};                       // the last step of the way is written
    int misses{};
};
// The one of this process: the hook in the game's update and the picture's thread share it.
[[nodiscard]] inline Turn& turn() noexcept {
    static Turn value;
    return value;
}
}  // namespace ac6::aimlevel
