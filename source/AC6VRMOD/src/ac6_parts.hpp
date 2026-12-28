#pragma once
// AC6 1.09.0.0: the controlled AC's part models, the engine's own draw switch
// for one part and its own near-camera fade row. Used to remove the core's
// exterior from the cockpit view and to keep the arms solid there, without
// touching draw calls.
//
//   PlayerIns +0x47F8 -> part model set   (vtable exe+0x39F8B10, +0x8 == [PlayerIns+0x58])
//     set +0xB0 + 8*slot -> holder        (vtable exe+0x39FBF18, null when the slot is empty)
//       holder +0x8 + 8*i -> part model   (vtable exe+0x39FBC40, +0x120 == set), i < int [holder+0x88]
//         model +0x10 -> model item       (vtable exe+0x3A88298, a heap block of its own)
//           item +0x6D0 -> const wchar_t* "BD_M_8070"
//         model +0x18 -> display entity   (vtable exe+0x3A73A78)
//           display +0x20 u32, bit 0      drawn by the camera passes
//           display +0x158 int            row id of the near-camera dither table
//           display +0x208 u8             "changed", set by every setter of the entity
//
// Measured on the running game (docs/core_hide.md): with bit 0 clear the part
// has no depth, G-buffer or velocity draw in the 1920x1080 view, the 8192x8192
// shadow passes still draw it, and the other parts, their animation and other
// ACs are unchanged. The game does not write the bit back by itself.
// display+0x24 = 0 also hides the part but removes its shadow: not used.
//
// Near-camera fade (docs/core_hide.md). A part close to the camera is dithered
// away by a table of distance bands ([[exe+0x4E1AD40]+0x58]+0x1050, 0x18 bytes
// a row, looked up by exe+0x23C5340). Which row a part uses is the int at
// display+0x158, copied into its draw record every frame. Row 0 is never
// looked up: the part stays solid at any distance. The game writes the row
// with exe+0x12C6060 (the row, then byte +0x208 = 1): 100 or 101 when the AC
// is assembled (exe+0x10E80F1), 120 every frame in the garage (exe+0x17CA968).
// The table itself is shared by every character and is never written here.
//
// Rules
//  - CoreSwitch::apply writes one u32 of the local player's own core, of the
//    booster that hangs from it and of the parts the pilot has put away,
//    FadeSwitch::apply the row and the changed byte of the local player's own
//    parts. Call them from a game thread (the render camera write hook), never
//    from Present.
//  - Every call resolves the chain again from WorldChrMan and checks each
//    vtable and back pointer. A remembered address that is no longer the
//    player's core is forgotten, never written. While the core cannot be
//    identified at all the state is kept and nothing is written, so a core
//    hidden by us is given back as soon as it can be identified again.
//  - Any doubt means no write. A part the game itself has hidden is left alone.
//  - A word is replaced only while it still holds the value just read, in one
//    locked instruction. If another thread changed it, or freed the entity and
//    the memory became something else, nothing is written and the next camera
//    write looks everything up again.
//  - The copy of the own AC in a cutscene (of()): the same rules, with its
//    actor in the place of WorldChrMan and the PlayerIns. It is written to
//    only while its cutscene is on the game's list and every link of the actor
//    holds (scene_copy.hpp, CopyParts). One that is taken down is forgotten.
#include "ac6_mem.hpp"
#include <array>
#include <atomic>
#include <initializer_list>

namespace ac6::parts {

enum class Change : uint8_t { done, moved, refused };
#ifndef AC6_MEM_NO_WINDOWS
namespace detail {
// Kept free of C++ objects so MSVC accepts __try here.
inline Change guardedSwap(uintptr_t address, long was, long now) noexcept {
    __try {
        return InterlockedCompareExchange(reinterpret_cast<volatile long*>(address), now, was) == was ? Change::done
                                                                                                      : Change::moved;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return Change::refused;
    }
}
}
#endif
// was -> now, only if the word still is was.
[[nodiscard]] inline Change change(const mem::Memory& m, uintptr_t address, uint32_t was, uint32_t now) noexcept {
    uint32_t here{};
    if ((address & 3) || !mem::get(m, address, here)) return Change::refused;
    if (here != was) return Change::moved;
#ifndef AC6_MEM_NO_WINDOWS
    if (&m == &mem::process()) {
        const auto b = m.base();
        if (b && address >= b && address < b + mem::ProcessMemory::imageSize()) return Change::refused;
        return detail::guardedSwap(address, static_cast<long>(was), static_cast<long>(now));
    }
#endif
    return mem::put(m, address, now) ? Change::done : Change::refused;
}

namespace rva {
    constexpr uint32_t ModelSetVtable  = 0x39F8B10;  // object at [PlayerIns+0x47F8]
    constexpr uint32_t HolderVtable    = 0x39FBF18;
    constexpr uint32_t PartModelVtable = 0x39FBC40;
    constexpr uint32_t ItemVtable      = 0x3A88298;
    constexpr uint32_t DisplayVtable   = 0x3A73A78;
}
namespace off {
    // PlayerIns
    constexpr uint32_t Chr_Model     = 0x58;    // the character's own model (c0200)
    constexpr uint32_t Chr_ModelSet  = 0x47F8;  // part models
    // actor of a cutscene
    constexpr uint32_t Copy_Model    = 0x10;    // the pointer to the model of a copy stands so far before the one to its set
    // part model set
    constexpr uint32_t Set_ChrModel  = 0x8;     // == [PlayerIns+0x58]
    constexpr uint32_t Set_Slots     = 0xB0;    // 32 holder pointers
    // holder
    constexpr uint32_t Holder_Model  = 0x8;     // first of up to 16 part model pointers
    constexpr uint32_t Holder_Count  = 0x88;    // int, models in use (the booster has 2)
    // part model
    // The item is allocated by exe+0x10F6940 (0x700 bytes). It mostly lands right
    // behind its model, at +0x2D0, but not always: follow the pointer only.
    constexpr uint32_t Model_Item    = 0x10;
    constexpr uint32_t Model_Display = 0x18;
    constexpr uint32_t Model_Set     = 0x120;   // back pointer to the set
    // model item
    constexpr uint32_t Item_Name     = 0x6D0;   // const wchar_t*, "BD_M_8070"
    // display entity
    constexpr uint32_t Disp_Flags    = 0x20;
    constexpr uint32_t Disp_FadeRow  = 0x158;   // int: 0 never fades, -1 the model's own row
    constexpr uint32_t Disp_Changed  = 0x208;   // u8
}

constexpr unsigned kSlots = 32;
// Slots of the frame parts. Weapons, booster and the rest use 4..21.
enum Slot : unsigned { Head = 0, Core = 1, Arms = 2, Legs = 3 };
constexpr const wchar_t* kPrefix[] = {L"HD_", L"BD_", L"AM_", L"LG_"};
constexpr unsigned kBooster = 21;     // "BS_A_9999", two models: the left and right half
constexpr const wchar_t* kBoosterPrefix = L"BS_";
constexpr unsigned kWeapons = 4, kWeaponSlots = 17;   // slots 4..20: what is in the hands, on the shoulders and the back
constexpr const wchar_t* kWeaponPrefix = L"WP_";
constexpr uint32_t kCameraDraw = 1;  // display flags bit 0
constexpr unsigned kHolderModels = 16;
constexpr int32_t kNoFade = 0;       // fade row that is never looked up
// A row the game set and that can be given back: the table's ids are small.
[[nodiscard]] constexpr bool fadeRow(int32_t row) noexcept { return row > 0 && row <= 0xFFFF; }
constexpr unsigned kNameChars = 16;
static_assert(sizeof(wchar_t) == 2, "UTF-16 names");

struct Part {
    uintptr_t model{}, display{};
    uint32_t flags{};
    wchar_t name[kNameChars]{};  // always terminated
    [[nodiscard]] bool drawn() const noexcept { return (flags & kCameraDraw) != 0; }
};

[[nodiscard]] inline bool isA(const mem::Memory& m, uintptr_t object, uint32_t vtableRva) noexcept {
    uintptr_t vtable{};
    return object && mem::get(m, object, vtable) && vtable == m.base() + vtableRva;
}
// The local player's part model set, or 0.
[[nodiscard]] inline uintptr_t modelSet(const mem::Memory& m, uintptr_t player) noexcept {
    const auto set = player ? mem::ptr(m, player + off::Chr_ModelSet) : 0;
    uintptr_t owner{}, model{};
    return isA(m, set, rva::ModelSetVtable) &&
           mem::get(m, set + off::Set_ChrModel, owner) && owner &&
           mem::get(m, player + off::Chr_Model, model) && owner == model ? set : 0;
}
// The set of a copy of that AC in a cutscene, or 0: `at` is where its actor keeps the pointer to it (scene_copy.hpp).
[[nodiscard]] inline uintptr_t setAt(const mem::Memory& m, uintptr_t at) noexcept {
    const auto set = at ? mem::ptr(m, at) : 0;
    uintptr_t owner{}, model{};
    return isA(m, set, rva::ModelSetVtable) &&
           mem::get(m, set + off::Set_ChrModel, owner) && owner &&
           mem::get(m, at - off::Copy_Model, model) && owner == model ? set : 0;
}
// One equipped part with every link checked. nullopt for an empty slot too.
[[nodiscard]] inline std::optional<Part> part(const mem::Memory& m, uintptr_t set, unsigned slot) noexcept {
    if (!set || slot >= kSlots) return {};
    const auto holder = mem::ptr(m, set + off::Set_Slots + 8 * slot);
    if (!isA(m, holder, rva::HolderVtable)) return {};
    Part p;
    p.model = mem::ptr(m, holder + off::Holder_Model);
    uintptr_t back{}, item{};
    if (!isA(m, p.model, rva::PartModelVtable) ||
        !mem::get(m, p.model + off::Model_Set, back) || back != set ||
        !(item = mem::ptr(m, p.model + off::Model_Item)) || !isA(m, item, rva::ItemVtable)) return {};
    p.display = mem::ptr(m, p.model + off::Model_Display);
    if (!isA(m, p.display, rva::DisplayVtable) || !mem::get(m, p.display + off::Disp_Flags, p.flags)) return {};
    uintptr_t text{};  // in a string pool, not 8-byte aligned in general
    if (!mem::get(m, item + off::Item_Name, text) || text < 0x10000 || (text & 1)) return {};
    // Names are at most 9 characters ("BD_M_8070"). Read what the page allows.
    if (!m.read(text, p.name, sizeof(wchar_t) * 4)) return {};
    for (unsigned i = 4; i + 1 < kNameChars && p.name[i - 1]; ++i)
        if (!m.read(text + sizeof(wchar_t) * i, &p.name[i], sizeof(wchar_t))) p.name[i] = 0;
    p.name[kNameChars - 1] = 0;
    return p;
}
// The model number in a name, 7010 for "AM_M_7010". 0 when it is not one.
[[nodiscard]] constexpr unsigned number(const wchar_t (&name)[kNameChars]) noexcept {
    unsigned n = 0;
    for (unsigned i = 5; i < 9; ++i) {
        if (name[i] < L'0' || name[i] > L'9') return 0;
        n = n * 10 + unsigned(name[i] - L'0');
    }
    return name[9] ? 0 : n;
}
// A frame part: the fixed slot must also hold a model of the matching kind.
[[nodiscard]] inline std::optional<Part> frame(const mem::Memory& m, uintptr_t set, Slot slot) noexcept {
    auto p = part(m, set, slot);
    if (!p) return {};
    const auto* prefix = kPrefix[slot];
    for (unsigned i = 0; i < 3; ++i)
        if (p->name[i] != prefix[i]) return {};
    return p;
}
[[nodiscard]] inline std::optional<Part> core(const mem::Memory& m, uintptr_t player) noexcept {
    return frame(m, modelSet(m, player), Core);
}

// Every model one slot holds right now, with its fade row. A holder can carry
// several models (the booster's two halves).
struct SlotModels {
    enum State : uint8_t {
        unknown,  // not readable now: no conclusion
        empty,    // the slot pointer is null
        known     // count and the checked models below
    } state{unknown};
    unsigned count{};
    struct Model {
        uintptr_t display{};  // 0 unless the model's own links hold
        int32_t row{};
        bool ok{};            // display is a display entity and row was read
    } model[kHolderModels]{};
};
[[nodiscard]] inline SlotModels slotModels(const mem::Memory& m, uintptr_t set, unsigned slot) noexcept {
    SlotModels s;
    uintptr_t holder{};
    if (!set || slot >= kSlots || !mem::get(m, set + off::Set_Slots + 8 * slot, holder)) return s;
    if (!holder) { s.state = SlotModels::empty; return s; }
    int32_t count{};
    if (!mem::plausible(holder) || !isA(m, holder, rva::HolderVtable) ||
        !mem::get(m, holder + off::Holder_Count, count) || count < 0 || count > int32_t(kHolderModels)) return s;
    s.state = SlotModels::known;
    s.count = static_cast<unsigned>(count);
    for (unsigned i = 0; i < s.count; ++i) {
        auto& e = s.model[i];
        const auto model = mem::ptr(m, holder + off::Holder_Model + 8 * i);
        uintptr_t back{}, item{};
        if (!isA(m, model, rva::PartModelVtable) ||
            !mem::get(m, model + off::Model_Set, back) || back != set ||
            !(item = mem::ptr(m, model + off::Model_Item)) || !isA(m, item, rva::ItemVtable)) continue;
        e.display = mem::ptr(m, model + off::Model_Display);
        e.ok = isA(m, e.display, rva::DisplayVtable) && mem::get(m, e.display + off::Disp_FadeRow, e.row);
    }
    return s;
}

enum class Step : uint8_t {
    idle,        // nothing wanted, nothing held
    hidden,      // bit cleared by this call
    held,        // still hidden by us
    reasserted,  // the game showed it again while wanted hidden: cleared again
    restored,    // bit set again by this call
    released,    // the player is gone or the core was replaced: forgotten without a write
    yielded,     // the game hides the whole AC: ownership dropped without a write
    foreign,     // wanted, but the game already hides it: left alone
    unresolved,  // the core cannot be identified now: no write, state kept
    unsupported, // other game build
    refused      // write failed
};
[[nodiscard]] constexpr const char* name(Step s) noexcept {
    switch (s) {
    case Step::idle: return "idle";
    case Step::hidden: return "hidden";
    case Step::held: return "held";
    case Step::reasserted: return "reasserted";
    case Step::restored: return "restored";
    case Step::released: return "released";
    case Step::yielded: return "yielded";
    case Step::foreign: return "foreign";
    case Step::unresolved: return "unresolved";
    case Step::unsupported: return "unsupported";
    case Step::refused: return "refused";
    }
    return "?";
}

// Hides the local player's core in the camera passes while the cockpit view
// is the view being drawn, and gives it back the moment it is not. Two parts
// go with it, hidden exactly while the core is held, by the same bit:
//  - the booster, both halves: it hangs from the core's back and would float.
//  - the head, the arms, the legs and the weapons, each if the player wants
//    that (OWN HEAD: HIDE and so on). The chin of some heads stands little
//    above the front view (docs/body_camera.md). Hidden all the time then, not
//    only when it is in the way: a part that comes and goes is worse than one
//    that is not there. Their shadows stay, as the core's does.
class CoreSwitch {
public:
    enum Own : unsigned { OwnHead = 1, OwnArms = 2, OwnLegs = 4, OwnWeapons = 8 };   // partfade::Part
    // Game thread, before apply(). Whose parts these are: 0 the player's, else those of the copy whose actor keeps its set at this address
    // (scene_copy.hpp, CopyParts). What is held on the one before is given back at once.
    // `there` false: that one is taken down, or may be. Nothing is written to it then, and it is forgotten.
    void of(const mem::Memory& m, uintptr_t at, bool there = true) noexcept {
        if (at == at_) return;
        leaves_ = true;
        for (int i = 0; there && i < 3 && (display_ || booster_.count || away()); ++i) apply(m, false);     // again when somebody wrote the same word meanwhile
        leaves_ = false;
        at_ = at;
        display_ = 0;
        misses_ = 0;
        booster_.count = skull_.count = armsAway_.count = legsAway_.count = 0;
        for (auto& w : weapons_) w.count = 0;
    }
    // Any thread. While false, apply() only restores. Default true.
    void allow(bool on) noexcept { allowed_.store(on, std::memory_order_relaxed); }
    [[nodiscard]] bool allowed() const noexcept { return allowed_.load(std::memory_order_relaxed); }
    // Camera writes without the seat that a hidden core survives, so one frame
    // whose tracking request came late does not flash the core. Set once
    // before use. 0 restores at the first such write.
    void linger(unsigned writes) noexcept { linger_ = writes; }
    // Which parts leave the picture as well, of Own. May change at any time: the next apply() follows.
    void take(unsigned parts) noexcept { take_ = parts; }

    // Game thread, once per camera write. want: the camera written now is the
    // seat inside the player's own core.
    Step apply(const mem::Memory& m, bool want) noexcept {
        const Step step = core(m, want);
        if (display_ || booster_.count) goWith(m, booster_, display_ != 0);
        if (display_ || skull_.count) goWith(m, skull_, display_ != 0 && (take_ & OwnHead));
        if (armsAway_.count || (display_ && (take_ & OwnArms))) goWith(m, armsAway_, display_ != 0 && (take_ & OwnArms));
        if (legsAway_.count || (display_ && (take_ & OwnLegs))) goWith(m, legsAway_, display_ != 0 && (take_ & OwnLegs));
        const bool unarmed = display_ != 0 && (take_ & OwnWeapons);
        for (auto& w : weapons_)
            if (w.count || unarmed) goWith(m, w, unarmed);
        if (want && supported_ == 1) {
            const auto set = setOf(m, owner(m));
            if (const auto arms = frame(m, set, Arms)) arms_ = number(arms->name);
            if (const auto head = frame(m, set, Head)) head_ = number(head->name);
            if (const auto legs = frame(m, set, Legs)) legs_ = number(legs->name);
            if (set && looks_++ % 16 == 0) findHolders(m, set);
        }
        return step;
    }
    [[nodiscard]] bool holding() const noexcept { return display_ != 0; }
    [[nodiscard]] unsigned boosters() const noexcept { return booster_.count; }  // halves hidden by us
    [[nodiscard]] bool headless() const noexcept { return skull_.count != 0; }   // the head is hidden by us
    // The parts of Own that are hidden by us now. Weapons: at least one.
    [[nodiscard]] unsigned away() const noexcept {
        unsigned n = (skull_.count ? OwnHead : 0u) | (armsAway_.count ? OwnArms : 0u) | (legsAway_.count ? OwnLegs : 0u);
        for (const auto& w : weapons_)
            if (w.count) n |= OwnWeapons;
        return n;
    }
    // Model number of the arms last seen from the seat, 0 before that. Kept while they cannot be read.
    [[nodiscard]] unsigned arms() const noexcept { return arms_; }
    [[nodiscard]] unsigned head() const noexcept { return head_; }  // the same for the head
    [[nodiscard]] unsigned legs() const noexcept { return legs_; }  // and the legs
    // On which shoulder a weapon hangs by a holder of its own (WP_L_8955, WP_R_8950 and so on): 1 left, 2 right. A few frames late.
    [[nodiscard]] unsigned holders() const noexcept { return holders_; }

    struct Counts { unsigned hidden{}, restored{}, reasserted{}, released{}, yielded{}; };
    [[nodiscard]] const Counts& counts() const noexcept { return counts_; }

private:
    [[nodiscard]] uintptr_t owner(const mem::Memory& m) const noexcept { return at_ ? at_ : mem::localPlayer(m); }
    [[nodiscard]] uintptr_t setOf(const mem::Memory& m, uintptr_t who) const noexcept { return at_ ? setAt(m, at_) : modelSet(m, who); }
    Step core(const mem::Memory& m, bool want) noexcept {
        const bool on = allowed() && !leaves_;
        want = want && on;
        if (!want && !display_) return Step::idle;  // the ordinary case costs nothing
        if (!supported_) supported_ = mem::supported(m) ? 1 : 2;
        if (supported_ != 1) return Step::unsupported;

        const auto player = owner(m);
        const auto set = setOf(m, player);
        const auto now = frame(m, set, Core);
        if (display_ && (!player || (now && now->display != display_))) {
            // Unloaded, respawned or reassembled. The old address is not ours.
            display_ = 0;
            misses_ = 0;
            ++counts_.released;
            if (!want) return Step::released;
        }
        // A player whose core cannot be read right now: keep what we hold and
        // try again at the next camera write.
        if (!now) return Step::unresolved;
        if (!want) {
            // display_ == now->display here.
            if (on && misses_ < linger_) { ++misses_; return Step::held; }
            const bool shown = now->drawn();   // the game already showed it
            const bool whole = !shown && wholeBodyHidden(m, set);
            const auto given = shown || whole ? Change::done
                : change(m, now->display + off::Disp_Flags, now->flags, now->flags | kCameraDraw);
            if (given == Change::moved) return Step::unresolved;  // still hidden by us: again at the next write
            display_ = 0;
            misses_ = 0;
            if (shown) return Step::restored;
            if (whole) { ++counts_.yielded; return Step::yielded; }
            if (given == Change::refused) return Step::refused;
            ++counts_.restored;
            return Step::restored;
        }
        misses_ = 0;
        if (!now->drawn()) return display_ ? Step::held : Step::foreign;
        const auto taken = change(m, now->display + off::Disp_Flags, now->flags, now->flags & ~kCameraDraw);
        if (taken != Change::done) return taken == Change::moved ? Step::unresolved : Step::refused;
        const bool again = display_ != 0;
        display_ = now->display;
        ++(again ? counts_.reasserted : counts_.hidden);
        return again ? Step::reasserted : Step::hidden;
    }
    // A part that goes with the core: the entities whose bit we cleared, one per model of its slot.
    struct Companion {
        unsigned slot{};
        const wchar_t* prefix{};
        struct Model { uintptr_t display{}; unsigned index{}; } model[kHolderModels]{};
        unsigned count{};
    };
    // Only entities found in the part's own slot by this very call are written.
    void goWith(const mem::Memory& m, Companion& c, bool hide) const noexcept {
        const auto player = owner(m);
        if (!player) { c.count = 0; return; }
        const auto set = setOf(m, player);
        const auto here = slotModels(m, set, c.slot);
        if (here.state == SlotModels::unknown) return;  // not readable now: kept, tried again
        for (unsigned k = 0; k < c.count;) {
            const auto& h = c.model[k];
            const auto* e = h.index < here.count ? &here.model[h.index] : nullptr;
            // Refitted or removed: the old address is not ours.
            if (!e || (e->ok && e->display != h.display)) c.model[k] = c.model[--c.count];
            else ++k;
        }
        if (hide) {
            const auto first = part(m, set, c.slot);
            if (!first) return;
            for (unsigned i = 0; i < 3; ++i)
                if (first->name[i] != c.prefix[i]) return;
            for (unsigned i = 0; i < here.count; ++i) {
                const auto& e = here.model[i];
                uint32_t flags{};
                if (!e.ok || !mem::get(m, e.display + off::Disp_Flags, flags) || !(flags & kCameraDraw)) continue;
                if (change(m, e.display + off::Disp_Flags, flags, flags & ~kCameraDraw) != Change::done) continue;
                bool known = false;
                for (unsigned k = 0; k < c.count; ++k) known = known || c.model[k].index == i;
                if (!known) c.model[c.count++] = {e.display, i};
            }
            return;
        }
        const bool whole = c.count && wholeBodyHidden(m, set);
        for (unsigned k = 0; k < c.count;) {
            const auto& e = here.model[c.model[k].index];
            uint32_t flags{};
            if (!e.ok || !mem::get(m, e.display + off::Disp_Flags, flags)) { ++k; continue; }
            // One attempt, like the core: never retried on an address that refused.
            if (!(flags & kCameraDraw) && !whole &&
                change(m, e.display + off::Disp_Flags, flags, flags | kCameraDraw) == Change::moved) { ++k; continue; }
            c.model[k] = c.model[--c.count];
        }
    }
    // True when arms and legs exist and neither is drawn, nor the head when it
    // can be read: the game has hidden the AC itself (it will show every part
    // again on its own). A part hidden by us says nothing, the others decide.
    // With all three hidden by us nobody can tell: then it is not the game, or
    // an AC whose head, arms and legs the pilot has put away never came back.
    [[nodiscard]] bool wholeBodyHidden(const mem::Memory& m, uintptr_t set) const noexcept {
        bool told = false;
        for (const Slot slot : {Arms, Legs}) {
            if ((slot == Arms ? armsAway_ : legsAway_).count) continue;
            const auto other = frame(m, set, slot);
            if (!other || other->drawn()) return false;
            told = true;
        }
        if (skull_.count) return told;
        const auto head = frame(m, set, Head);
        return head ? !head->drawn() : told;
    }
    // One that the game itself does not show counts for none, one that is hidden by us does. Gone only when it was missing twice.
    void findHolders(const mem::Memory& m, uintptr_t set) noexcept {
        unsigned found = 0;
        for (unsigned i = 0; i < kWeaponSlots; ++i) {
            const auto p = part(m, set, kWeapons + i);
            if (!p || (!p->drawn() && !weapons_[i].count)) continue;
            const auto n = number(p->name);
            if ((n != 8950 && n != 8955) || p->name[0] != L'W' || p->name[1] != L'P') continue;
            found |= p->name[3] == L'L' ? 1u : p->name[3] == L'R' ? 2u : 0u;
        }
        holders_ = found | std::exchange(found_, found);
    }
    std::atomic<bool> allowed_{true};
    uintptr_t at_{};       // of()
    bool leaves_{};
    uintptr_t display_{};  // entity whose bit we cleared
    Companion booster_{kBooster, kBoosterPrefix}, skull_{Head, kPrefix[Head]};
    Companion armsAway_{Arms, kPrefix[Arms]}, legsAway_{Legs, kPrefix[Legs]};
    std::array<Companion, kWeaponSlots> weapons_ = [] {
        std::array<Companion, kWeaponSlots> all{};
        for (unsigned i = 0; i < kWeaponSlots; ++i) all[i].slot = kWeapons + i, all[i].prefix = kWeaponPrefix;
        return all;
    }();
    unsigned take_{};
    unsigned linger_{}, misses_{};
    unsigned arms_{}, head_{}, legs_{};
    unsigned looks_{}, found_{}, holders_{};
    unsigned char supported_{};  // 0 unknown, 1 yes, 2 no
    Counts counts_{};
};

// Keeps the local player's own parts solid while the cockpit view is the view
// being drawn: their near-camera fade row is set to 0 the way the game's own
// setter does it, and the row the game had chosen is given back the moment the
// view is not the cockpit. Other characters and the shared table are untouched.
//
// Step, as apply() returns it here:
//   hidden      the fade of at least one part was stopped by this call
//   held        still stopped
//   reasserted  the game set a row again (the garage does, every frame): stopped again
//   restored    every row given back (a row the game changed meanwhile is kept)
//   released    forgotten without a write: the player or the parts are gone
//   foreign     wanted, but no part has a row to stop
//   unresolved  some part cannot be identified now: no write to it, state kept
class FadeSwitch {
public:
    static constexpr unsigned kParts = 48;  // remembered rows; a full AC has 13
    // Every slot but the core, whose exterior CoreSwitch removes.
    static constexpr uint32_t kDefaultSlots = ~(uint32_t{1} << Core);
    // Game thread, before apply(). As CoreSwitch::of: 0 the player's, else those of the copy whose actor keeps its set at this address
    // (scene_copy.hpp, CopyParts). What is held on the one before is given back at once.
    // `there` false: that one is taken down, or may be. Nothing is written to it then, and it is forgotten.
    void of(const mem::Memory& m, uintptr_t at, bool there = true) noexcept {
        if (at == at_) return;
        leaves_ = true;
        for (int i = 0; there && i < 3 && (held_); ++i) apply(m, false);     // again when somebody wrote the same word meanwhile
        leaves_ = false;
        at_ = at;
        held_ = 0;
        misses_ = 0;
    }

    // Any thread. While false, apply() only restores. Default true.
    void allow(bool on) noexcept { allowed_.store(on, std::memory_order_relaxed); }
    [[nodiscard]] bool allowed() const noexcept { return allowed_.load(std::memory_order_relaxed); }
    // As CoreSwitch::linger. Set once before use.
    void linger(unsigned writes) noexcept { linger_ = writes; }
    // One bit per slot of the part model set. Set once before use.
    void slots(uint32_t mask) noexcept { slots_ = mask; }
    // Game thread, before apply(): these slots get `row` instead of no fade at all (arm_clear.hpp). 0 slots: none.
    void own(uint32_t mask, int32_t row) noexcept {
        ownSlots_ = fadeRow(row) ? mask : 0;
        ownRow_ = row;
    }

    // Game thread, once per camera write. want: the camera written now is the
    // seat inside the player's own core.
    Step apply(const mem::Memory& m, bool want) noexcept {
        const bool on = allowed() && !leaves_;
        want = want && on;
        if (!want && !held_) return Step::idle;  // the ordinary case costs nothing
        if (!supported_) supported_ = mem::supported(m) ? 1 : 2;
        if (supported_ != 1) return Step::unsupported;

        const auto player = at_ ? at_ : mem::localPlayer(m);
        if (!player) {
            // Unloaded: none of the remembered entities is ours any more.
            const bool had = held_ != 0;
            held_ = 0;
            misses_ = 0;
            counts_.released += had;
            return want ? Step::unresolved : had ? Step::released : Step::idle;
        }
        const auto set = at_ ? setAt(m, at_) : modelSet(m, player);
        if (!set) return Step::unresolved;
        if (want) misses_ = 0;
        else if (on && misses_ < linger_) { ++misses_; return Step::held; }
        else misses_ = 0;

        Counts now{};
        unsigned seen = 0;
        for (unsigned slot = 0; slot < kSlots; ++slot) {
            if (!(slots_ >> slot & 1)) continue;
            const auto here = slotModels(m, set, slot);
            const int32_t goal = ownSlots_ >> slot & 1 ? ownRow_ : kNoFade;
            for (unsigned k = 0; k < held_;) {
                auto& h = table_[k];
                if (h.slot != slot) { ++k; continue; }
                const auto* e = here.state == SlotModels::known && h.index < here.count ? &here.model[h.index] : nullptr;
                // Emptied, shrunk or holding another entity: the old address is not ours.
                if (here.state == SlotModels::empty || (here.state == SlotModels::known && !e) ||
                    (e && e->ok && e->display != h.display)) {
                    drop(k);
                    ++now.released;
                    continue;
                }
                if (!e || !e->ok) { ++k; continue; }  // not readable now: kept, not written
                if (want) {
                    if (e->row == h.put) {  // still as we left it
                        if (goal != h.put) {
                            const auto turned = setRow(m, h.display, h.put, goal);
                            if (turned == Change::done) h.put = goal;
                            else if (turned == Change::refused) ++now.refused;
                        }
                        ++k;
                        continue;
                    }
                    if (e->row == kNoFade) { ++k; continue; }
                    if (!fadeRow(e->row)) {  // a value we do not understand: the game's from now on
                        drop(k);
                        ++now.released;
                        continue;
                    }
                    const auto set0 = setRow(m, h.display, e->row, goal);
                    if (set0 == Change::done) h.put = goal;
                    if (set0 != Change::moved) {
                        h.row = e->row;  // what the game wants now is what it gets back
                        ++(set0 == Change::done ? now.reasserted : now.refused);
                    }
                    ++k;
                    continue;
                }
                // Give it back unless the game has chosen a row itself meanwhile.
                const auto given = e->row == h.put ? setRow(m, h.display, h.put, h.row) : Change::done;
                if (given == Change::moved) { ++k; continue; }  // looked up again at the next camera write
                ++(given == Change::done ? now.restored : now.refused);
                drop(k);  // never retried on an address that refused
            }
            if (!want || here.state != SlotModels::known) continue;
            for (unsigned i = 0; i < here.count; ++i) {
                const auto& e = here.model[i];
                if (!e.ok) continue;
                ++seen;
                if (!fadeRow(e.row) || holds(slot, i) || held_ == kParts) continue;
                const auto taken = change(m, e.display + off::Disp_FadeRow, static_cast<uint32_t>(e.row), static_cast<uint32_t>(kNoFade));
                if (taken == Change::moved) continue;
                if (taken == Change::refused) { ++now.refused; continue; }
                table_[held_++] = {e.display, e.row, static_cast<uint8_t>(slot), static_cast<uint8_t>(i)};
                ++now.hidden;
                if (!mem::put(m, e.display + off::Disp_Changed, uint8_t{1})) ++now.refused;
            }
        }
        counts_.hidden += now.hidden;
        counts_.restored += now.restored;
        counts_.reasserted += now.reasserted;
        counts_.released += now.released;
        counts_.refused += now.refused;
        if (now.refused) return Step::refused;
        if (!want) return held_ ? Step::unresolved : now.restored ? Step::restored : Step::released;
        if (now.hidden) return Step::hidden;
        if (now.reasserted) return Step::reasserted;
        if (held_) return Step::held;
        return seen ? Step::foreign : Step::unresolved;
    }
    [[nodiscard]] bool holding() const noexcept { return held_ != 0; }
    [[nodiscard]] unsigned held() const noexcept { return held_; }

    // Parts, not calls.
    struct Counts { unsigned hidden{}, restored{}, reasserted{}, released{}, refused{}; };
    [[nodiscard]] const Counts& counts() const noexcept { return counts_; }

private:
    struct Held {
        uintptr_t display{};
        int32_t row{};  // the game's row, to give back
        uint8_t slot{}, index{};
        int32_t put{kNoFade};  // what it was given
    };
    // The game's own setter, exe+0x12C6060: the row, then the changed byte.
    [[nodiscard]] static Change setRow(const mem::Memory& m, uintptr_t display, int32_t was, int32_t row) noexcept {
        const auto done = change(m, display + off::Disp_FadeRow, static_cast<uint32_t>(was), static_cast<uint32_t>(row));
        if (done != Change::done) return done;
        return mem::put(m, display + off::Disp_Changed, uint8_t{1}) ? Change::done : Change::refused;
    }
    [[nodiscard]] bool holds(unsigned slot, unsigned index) const noexcept {
        for (unsigned k = 0; k < held_; ++k)
            if (table_[k].slot == slot && table_[k].index == index) return true;
        return false;
    }
    void drop(unsigned k) noexcept { table_[k] = table_[--held_]; }

    std::atomic<bool> allowed_{true};
    uintptr_t at_{};       // of()
    bool leaves_{};
    Held table_[kParts]{};
    unsigned held_{};
    uint32_t slots_{kDefaultSlots}, ownSlots_{};
    int32_t ownRow_{};
    unsigned linger_{}, misses_{};
    unsigned char supported_{};  // 0 unknown, 1 yes, 2 no
    Counts counts_{};
};

}  // namespace ac6::parts
