#pragma once
// The copy of the own AC that a cutscene has on its stage. In 51 of the 55 cutscenes with the own AC the game leaves the PlayerIns where it stands and
// builds a second AC with the same parts, moves that and draws that (docs/body_camera.md). The seat goes into it by the same three things it takes from
// the PlayerIns, each checked in every frame:
//
//   actor (OwnCut) +0x958 -> +0x28                 the assembled hkaPose, of the class at [PlayerIns+0x41B0]
//                  +0x890 -> +0x20 -> +0xA0        the matrix it is drawn with: rows X, Y, Z in the world, then its place
//                  +0x8A0                          its part models, of the class at [PlayerIns+0x47F8], +8 == [actor+0x890]
//
// The seat only reads. What is hidden of the copy is written by the switches of ac6_parts.hpp, and only while CopyParts::turn says so.
#include "ac6_body.hpp"
#include "ac6_parts.hpp"
#include "ac6_scene.hpp"
#include "scene_step.hpp"
#include <atomic>

namespace ac6::scene {

namespace off {
    constexpr uint32_t Act_Model  = 0x890;      // the model of the whole AC
    constexpr uint32_t Act_Parts  = 0x8A0;      // its part models
    constexpr uint32_t Act_Anim   = 0x958;      // what moves its bones
    constexpr uint32_t Anim_Pose  = 0x28;       // the holder of the hkaPose
    constexpr uint32_t Model_Root = 0x20;
    constexpr uint32_t Root_World = 0xA0;       // 16 floats
}
static_assert(off::Act_Parts - off::Act_Model == parts::off::Copy_Model);

// Copies are sat in at all. Off: nothing below is asked, every cutscene is as OwnCut alone has it.
inline std::atomic<bool> copySeat{false};

struct Copy {
    body::Other from;       // for body::Reader
    uintptr_t set{};        // where the actor keeps its set, for CoreSwitch::of and FadeSwitch::of
};
// Empty unless everything the seat and the switches need is there: a cutscene whose AC cannot be told, or whose core cannot be hidden, is not seen from a seat.
[[nodiscard]] inline std::optional<Copy> copyOf(const mem::Memory& m, uintptr_t act) noexcept {
    uintptr_t setting{};
    if (!parts::isA(m, act, rva::ActVtable) || !mem::get(m, act + off::Act_Itself, setting) || setting != m.base() + rva::YesNoVtable ||
        mem::getOr(m, act + off::Act_Itself + 0x21, uint8_t{1}) != 0) return {};
    Copy c;
    const auto anim = mem::ptr(m, act + off::Act_Anim), model = mem::ptr(m, act + off::Act_Model);
    c.from.actor = act;
    c.from.holder = anim ? mem::ptr(m, anim + off::Anim_Pose) : 0;
    if (!parts::isA(m, c.from.holder, body::rva::PoseHolderVtable)) return {};
    const auto root = model ? mem::ptr(m, model + off::Model_Root) : 0;
    if (!root || !mem::get(m, root + off::Root_World, c.from.matrix)) return {};
    c.set = act + off::Act_Parts;
    const auto set = parts::setAt(m, c.set);
    const auto core = set ? parts::frame(m, set, parts::Core) : std::nullopt;
    c.from.model = core ? parts::number(core->name) : 0;
    if (!c.from.model) return {};
    return c;
}
// The cutscene whose stage stands now, 0 without one. The game takes it off its list (exe+0x11F1997) before its actors go: from then on nothing may be
// written to a copy, for the memory of its parts is given to something else while the old pointers can still be read.
[[nodiscard]] inline uintptr_t stage(const mem::Memory& m) noexcept {
    const auto owner = mem::ptr(m, m.base() + rva::Remo), man = owner ? mem::ptr(m, owner + off::Remo_Man) : 0;
    if (!parts::isA(m, man, rva::RemoVtable) || !mem::getOr(m, man + off::Man_List + 8, uint64_t{0})) return 0;
    const auto head = mem::ptr(m, man + off::Man_List), node = head ? mem::ptr(m, head) : 0, one = node ? mem::ptr(m, node + 0x10) : 0;
    return parts::isA(m, one, rva::InsVtable) ? one : 0;
}
// For Reader::fits: can the pilot sit in the AC that this actor moves?
[[nodiscard]] inline bool copyFits(const mem::Memory& m, uintptr_t act) noexcept { return copyOf(m, act).has_value(); }

// Whose torso the pilot sits in, for each camera write of a cutscene that is seen from the seat. Looked up in the camera write itself, for a cut brings
// another copy, and whether the next cut is seen from a seat at all arrives here a few pictures after it began.
class Ride {
public:
    struct Seat {
        uintptr_t actor{};          // of the copy. 0: none, the controlled AC is the one
        std::optional<Copy> copy;
        bool rests{};               // no AC to sit in: the seat stays where it was. Never the controlled AC in place of a copy, it stands somewhere else
    };
    // `number`: of the cutscene, 0 while it cannot be read.
    [[nodiscard]] Seat look(const mem::Memory& m, int32_t number) noexcept {
        Seat s;
        const bool away = cut_.away(m, number, true, &copyFits);
        if (number) number_ = number;
        s.actor = cut_.copy();
        if (s.actor) s.copy = copyOf(m, s.actor);
        s.rests = s.actor ? !s.copy : away && number_ && !opening(number_);     // in the openings of a sortie the AC plays itself in every cut
        return s;
    }
    void reset() noexcept { cut_ = {}; number_ = 0; }
private:
    OwnCut cut_;
    int32_t number_{};
};

// What is hidden of the copies, with switches of its own: nothing that is hidden on the controlled AC is forgotten meanwhile. Game thread.
// A copy may be taken down at the end of its cut or with its cutscene. So before anything is written to one, also to give its parts back, the cutscene
// has to be on the game's list and every link from the actor to the parts has to hold. What does not stand any more is forgotten without a write.
class CopyParts {
public:
    static constexpr unsigned kIdle = 8;        // camera writes outside, longer than the linger of both switches: given back by then, and forgotten
    parts::CoreSwitch core;
    parts::FadeSwitch fade;
    // Once per camera write, before the switches are applied. `at`: Copy::set of the copy the pilot sits in, 0 in none.
    // True: core and fade may be applied to it in this write.
    [[nodiscard]] bool turn(const mem::Memory& m, uintptr_t at) noexcept {
        left_.reset();
        if (!at && !at_) return false;
        const auto now = stage(m);
        if (at_ && stage_ != now) let(m, 0, false);
        const bool ready = at && now && stands(m, at);
        if (ready) {
            if (at != at_) {
                const bool there = at_ && stands(m, at_);
                if (at_) left_ = there;
                let(m, at, there);
            }
            stage_ = now;
            idle_ = 0;
        } else if (!at && at_) {
            const bool there = stands(m, at_);
            if (there) {
                core.apply(m, false);
                fade.apply(m, false);
            }
            if (++idle_ >= kIdle) let(m, 0, there);
        }
        return ready;
    }
    // In the turn just made the seat went on to another copy of the same cutscene: did the one before still stand?
    [[nodiscard]] std::optional<bool> left() const noexcept { return left_; }
private:
    [[nodiscard]] static bool stands(const mem::Memory& m, uintptr_t at) noexcept { return copyFits(m, at - off::Act_Parts); }
    void let(const mem::Memory& m, uintptr_t at, bool there) noexcept {
        core.of(m, at, there);
        fade.of(m, at, there);
        at_ = at;
        stage_ = 0;
        idle_ = 0;
    }
    uintptr_t at_{}, stage_{};      // whose parts are held, and its cutscene
    unsigned idle_{};
    std::optional<bool> left_;
};

}  // namespace ac6::scene
