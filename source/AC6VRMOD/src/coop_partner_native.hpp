#pragma once
// Another pilot's AC in the running game (AC6 1.09.0.0): made by the game's own debug creator with that pilot's
// parts, and moved by that pilot's requests instead of its AI. Heap values only; docs/coop_game_link.md chapter 4.
//
//   Parts    the twelve part numbers of an AC: read from the own equipment, worn by a CharaInitParam row for the
//            moment of the creation.
//   Paint    the colours of an AC, in the same data of its pilot. The game gives them to the model in every frame in
//            which nothing is loaded, so writing them is all there is to do. Pictures (emblem, decals) are elsewhere.
//   Intent   what a controller asks of its AC in one update: the wanted move, the wanted turn, the action
//            requests. The game makes walking, boosting and shooting of it. This is what a pilot sends. Some
//            requests last one update only (seen live), so none may be skipped on the way.
//            With them goes what counted as pressed in that update. For most buttons that is the moment they go down, but
//            the own controller says it again for some that are held, and the game keeps a press for the own AC that
//            came too early for its motion. Shots are begun by it, not by a button that is down.
//   Puppet   an AC whose controller writes the last Intent it was given. Its function table is a copy of the
//            game's with one other entry, the update, so nothing of the image is changed.
//
// Not used by the add-on outside AC6VR_COOP_PARTNER=1 (Mirror, one PC: the second AC repeats the own requests).
#include "coop_foes_native.hpp"
#include <functional>
#include <mutex>

namespace ac6::cooppartner {
namespace rva {
    constexpr uint32_t GameDataMan     = 0x4E03A08;
    constexpr uint32_t AiControllerVt  = 0x37DB7F0;  // the controller of an AC that acts by itself
    constexpr uint32_t EnemyCtrlVt     = 0x37DC308;  // the part mem::chrCtrl stands for, of a character that is no AC
    constexpr uint32_t RequestVt       = 0x37EA940;  // the module that keeps the action requests
    constexpr uint32_t ControllerReset = 0x07113E0;  // void(controller*): forgets the requests of the last update
    constexpr uint32_t RequestEnds     = 0x0766880;  // void(request module*, Seconds*): pressed and let go, from now and before
    constexpr uint32_t SecondsVt       = 0x42344C0;
}
namespace off {
    constexpr uint32_t Gdm_Own       = 0x08;
    constexpr uint32_t Chr_Pilot     = 0x4700;       // PlayerIns: the data its parts and colours come from
    constexpr uint32_t Mod_Request   = 0x80;         // slot of the module table
    constexpr uint32_t Req_Now       = 0x10;         // 40 bytes, as the next three
    constexpr uint32_t Req_Before    = 0x38;         // the update before it; without a bit, that one counts as pressed again
    constexpr uint32_t Req_Pressed   = 0x60;         // behind it, at +0x88, what was let go
    constexpr uint32_t Req_Kept      = 0xFB0;        // pressed too early: the game fills this for the own AC only, and asks every AC for it
    constexpr uint32_t Ctrl_Steps    = 0xC8;         // of the ChrCtrl: a part whose byte +0x99 every controller sets in its update
    constexpr uint32_t Steps_Updated = 0x99;
    constexpr uint32_t Chr_EveryUpdate = 0x3E0;      // int32: so many more updates it gets in every frame, wherever it is
    constexpr uint32_t Chr_Rate      = 0x188;        // int32: updated in every so many frames; 0 every one, -1 never
    constexpr uint32_t Chr_Fixed     = 0x364;        // byte, 1 = that rate stays as it is (0x140739910), whatever stands at +0x3E0
    constexpr uint32_t Chr_Marks     = 0x36B;        // byte, 8 = never updated (0x140986625)
    constexpr uint32_t Ctl_Move      = 0x10;         // float[4]: right of the AC is -x, forward -z
    constexpr uint32_t Ctl_Turn      = 0x20;         // float[4]
    constexpr uint32_t Ctl_MoveToo[] = {0xD0, 0xE0}; // float[4]: the move again, for the states of the motions (0x140711F10)
    constexpr uint32_t Vt_Update     = 0x50;         // void(controller*, float dt)
    constexpr uint32_t Vt_Size       = 0x308;
}
inline constexpr uint32_t kCharaParam = 0x24;        // CharaInitParam in the repository
// An AC every copy of the game has. Its model number is 0: the parts make the model.
inline constexpr coopfoes::Kind kBody{0, 10801000, 10801000, 10800000};

struct Parts {
    enum Slot { LeftArm, RightArm, LeftShoulder, RightShoulder, Head, Core, Arms, Legs, Booster, Fcs, Generator, Expansion, Count };
    std::array<int32_t, Count> id{};
    bool operator==(const Parts&) const = default;
    static constexpr std::array<uint32_t, Count> kOwn{0x4F4, 0x4F8, 0x4FC, 0x500, 0x53C, 0x540, 0x544, 0x548, 0x550, 0x554, 0x558, 0x520};
    static constexpr std::array<uint32_t, Count> kRow{0x1C, 0x14, 0x34, 0x38, 0x24, 0x28, 0x2C, 0x30, 0x114, 0x154, 0x158, 0x160};
    // Another pilot's numbers come over the network: every one must be of the kind its place takes. Whether the
    // part exists is seen by the creation, which then does not finish.
    [[nodiscard]] bool valid() const noexcept {
        const auto in = [&](Slot s, int32_t from) { return id[s] >= from * 1000000 && id[s] < (from + 1) * 1000000; };
        for (const auto s : {LeftArm, RightArm, LeftShoulder, RightShoulder}) if (id[s] != -1 && (id[s] < 1000000 || id[s] >= 50000000)) return false;
        return in(Head, 50) && in(Core, 51) && in(Arms, 52) && in(Legs, 53) && in(Fcs, 65) && in(Generator, 70) &&
               (in(Booster, 60) || id[Booster] == -1) && (in(Expansion, 75) || id[Expansion] == -1);
    }
    [[nodiscard]] static std::optional<Parts> own(const mem::Memory& m) noexcept {
        const auto man = mem::ptr(m, m.base() + rva::GameDataMan);
        const auto data = man ? mem::ptr(m, man + off::Gdm_Own) : 0;
        Parts p;
        for (size_t i = 0; i < Count; ++i) if (!data || !mem::get(m, data + kOwn[i], p.id[i])) return {};
        return p.valid() ? std::optional(p) : std::nullopt;
    }
};
struct Paint {
    static constexpr size_t kBlocks = 14, kBlock = 0x44, kSize = kBlocks * kBlock;  // one block for each place of an AC
    static constexpr uint32_t kAt = 0xF50;
    // Numbers of rows that every copy of the game has: material of each of the six colours, weathering, pattern.
    static constexpr uint32_t kMaterial = 0x98, kWeathering = 0x99, kPattern = 0x9A;
    std::array<uint8_t, kSize> raw{};
    bool operator==(const Paint&) const = default;
    [[nodiscard]] static std::optional<Paint> at(const mem::Memory& m, uintptr_t data) noexcept {
        Paint p;
        return data && mem::get(m, data + kAt, p.raw) ? std::optional(p) : std::nullopt;
    }
    [[nodiscard]] static uintptr_t ownData(const mem::Memory& m) noexcept {
        const auto man = mem::ptr(m, m.base() + rva::GameDataMan);
        return man ? mem::ptr(m, man + off::Gdm_Own) : 0;
    }
    [[nodiscard]] static std::optional<Paint> own(const mem::Memory& m) noexcept { return at(m, ownData(m)); }
    // Not of the network any more after this: whatever it names is in this copy of the game.
    [[nodiscard]] bool known(const mem::Memory& m) const noexcept {
        const auto has = [&](uint32_t table, int32_t id) { return !id || coopfoes::paramRow(m, table, id); };
        for (size_t b = 0; b < kSize; b += kBlock) {
            uint16_t n{};
            std::memcpy(&n, &raw[b + 4], 2);
            if (!has(kWeathering, n) || !has(kPattern, raw[b + 0x2C])) return false;
            for (size_t i = 0; i < 6; ++i) {
                std::memcpy(&n, &raw[b + 0x20 + i * 2], 2);
                if (!has(kMaterial, n)) return false;
            }
        }
        return true;
    }
    // On an AC that was made here. Never on the data of the own pilot, which is what the game saves.
    [[nodiscard]] bool put(const mem::Memory& m, uintptr_t chr) const noexcept {
        const auto data = chr ? mem::ptr(m, chr + off::Chr_Pilot) : 0;
        const auto mine = ownData(m);
        const auto now = data && mine && data != mine ? at(m, data) : std::nullopt;
        return now && (*now == *this || (now->known(m) && mem::put(m, data + kAt, raw)));
    }
};
// The row of kBody holds other parts for a while. Put back on the next line of the caller, or by the destructor.
//
// The row names a finished design as well. Where there is one the game takes parts and paint from it and never looks at
// the parts of the row (exe+0x4805A7, +0x48068E), so it names none for that while, like most rows of the game.
class Dress {
public:
    static constexpr uint32_t kDesign = 0xA8;
    Dress() = default;
    Dress(const Dress&) = delete;
    Dress& operator=(const Dress&) = delete;
    [[nodiscard]] bool wear(const mem::Memory& m, const Parts& p) noexcept {
        if (row || !p.valid()) return false;
        const auto at = coopfoes::paramRow(m, kCharaParam, kBody.chara);
        Parts now;
        int32_t named{};
        for (size_t i = 0; i < Parts::Count; ++i) if (!at || !mem::get(m, at + Parts::kRow[i], now.id[i])) return false;
        if (!mem::get(m, at + kDesign, named) || named != kBody.chara || !now.valid()) return false;  // not the row this was made for
        row = at;
        before = now;
        design = named;
        for (size_t i = 0; i < Parts::Count; ++i) if (!mem::put(m, row + Parts::kRow[i], p.id[i])) { undo(m); return false; }
        if (!mem::put<int32_t>(m, row + kDesign, -1)) { undo(m); return false; }
        return true;
    }
    void undo(const mem::Memory& m) noexcept {
        for (size_t i = 0; row && i < Parts::Count; ++i) (void)mem::put(m, row + Parts::kRow[i], before.id[i]);
        if (row) (void)mem::put(m, row + kDesign, design);
        row = 0;
    }
    [[nodiscard]] bool worn() const noexcept { return row != 0; }
private:
    uintptr_t row{};
    Parts before;
    int32_t design{};
};

struct Intent {
    std::array<float, 4> move{}, turn{};
    std::array<uint64_t, 5> request{};
    std::array<uint64_t, 5> press{};                 // what counted as pressed, also when it is not in `request` any more
    [[nodiscard]] bool sane() const noexcept {
        for (const auto& v : {move, turn}) for (const float f : v) if (!std::isfinite(f) || std::fabs(f) > 1e6f) return false;
        return true;
    }
};
struct Controls { uintptr_t controller{}, request{}, chr{}; };
// The part of a character that has its controller. mem::chrCtrl knows that of an AC only; any other enemy has one of another class
// (nothing of c4100 could be read in the game for that: fit-lead-2055-boss, 2026-12-27).
[[nodiscard]] inline uintptr_t ctrlOf(const mem::Memory& m, uintptr_t chr) noexcept {
    if (const auto own = mem::chrCtrl(m, chr)) return own;
    const auto ctrl = chr ? mem::ptr(m, chr + mem::off::Chr_ChrCtrl) : 0;
    uintptr_t type{}, owner{};
    return ctrl && mem::get(m, ctrl, type) && type == m.base() + rva::EnemyCtrlVt && mem::get(m, ctrl + mem::off::Ctrl_Owner, owner) && owner == chr ? ctrl : 0;
}
[[nodiscard]] inline Controls controls(const mem::Memory& m, uintptr_t chr) noexcept {
    const auto ctl = mem::controller(m, ctrlOf(m, chr));
    const auto req = mem::module(m, chr, off::Mod_Request);
    uint64_t type{};
    return ctl && req && mem::get(m, req, type) && type == m.base() + rva::RequestVt ? Controls{ctl, req, chr} : Controls{};
}
// The requests of an AC in its last update.
[[nodiscard]] inline std::optional<Intent> intent(const mem::Memory& m, uintptr_t chr) noexcept {
    Intent i;
    const auto c = controls(m, chr);
    if (!c.controller || !mem::get(m, c.controller + off::Ctl_Move, i.move) || !mem::get(m, c.controller + off::Ctl_Turn, i.turn) ||
        !mem::get(m, c.request + off::Req_Now, i.request) || !i.sane()) return {};
    std::array<uint64_t, 5> kept{};
    if (mem::get(m, c.request + off::Req_Pressed, i.press) && mem::get(m, c.request + off::Req_Kept, kept)) for (size_t k = 0; k < kept.size(); ++k) i.press[k] |= kept[k];
    return i;
}
// Instead of what its controller asked for in this update.
inline bool ask(const mem::Memory& m, const Controls& c, const Intent& i) noexcept {
    if (!c.controller || !c.request || !mem::put(m, c.controller + off::Ctl_Move, i.move) ||
        !mem::put(m, c.controller + off::Ctl_Turn, i.turn) || !mem::put(m, c.request + off::Req_Now, i.request)) return false;
    for (const auto to : off::Ctl_MoveToo) (void)mem::put(m, c.controller + to, i.move);
    // Held and pressed again: the game's controllers take the button out of the update before (0x140765B50).
    std::array<uint64_t, 5> before{};
    if (i.press != before && mem::get(m, c.request + off::Req_Before, before)) {
        for (size_t k = 0; k < before.size(); ++k) before[k] &= ~(i.press[k] & i.request[k]);
        (void)mem::put(m, c.request + off::Req_Before, before);
    }
    return true;
}
// The game updates whoever is far from the own pilot in every 2nd, 5th or 30th frame only (0x1409860E0): the AC of a friend
// would jerk, and act late. This one keeps being updated in every frame. The game counts it down by one with each update,
// so that there is nothing to give back.
inline void everyFrame(const mem::Memory& m, uintptr_t chr) noexcept {
    constexpr int32_t kUpdates = 3;
    if (mem::getOr(m, chr + off::Chr_EveryUpdate, kUpdates) < kUpdates) (void)mem::put(m, chr + off::Chr_EveryUpdate, kUpdates);
}

class Puppet {
public:
    using Reset = void (*)(void* controller);
    // The game's own reset, in the running game of this version only.
    [[nodiscard]] static Reset gameReset(const mem::Memory& m) noexcept {
        constexpr mem::Signature code{rva::ControllerReset, 16, {0x0F, 0x28, 0x05, 0xE9, 0x30, 0x8B, 0x04, 0x0F, 0x11, 0x41, 0x10, 0x0F, 0x28, 0x0D, 0xDE, 0x30}};
        return mem::supported(m) && mem::matches(m, code) ? reinterpret_cast<Reset>(m.base() + rva::ControllerReset) : nullptr;
    }
    // How long an update is, as the game hands it on.
    struct alignas(16) Seconds { uint64_t type{}; float seconds{}; uint32_t none{}; };
    // The last thing every controller of the game does in its update, once.
    using Ends = void (*)(void* request, const Seconds* t);
    [[nodiscard]] static Ends gameEnds(const mem::Memory& m) noexcept {
        constexpr mem::Signature code{rva::RequestEnds, 16, {0x4C, 0x8B, 0xDC, 0x55, 0x57, 0x41, 0x56, 0x49, 0x8D, 0x6B, 0xA1, 0x48, 0x81, 0xEC, 0xA0, 0x00}};
        return mem::supported(m) && mem::matches(m, code) ? reinterpret_cast<Ends>(m.base() + rva::RequestEnds) : nullptr;
    }
    // Found by the first attach(). Without it an AC walks and boosts, and shoots nothing.
    static std::atomic<Ends>& ends() { static std::atomic<Ends> e{}; return e; }
    Puppet() = default;
    Puppet(const Puppet&) = delete;
    Puppet& operator=(const Puppet&) = delete;
    // `chr` was made with kBody. From the next update on it stands still until told otherwise.
    [[nodiscard]] bool attach(const mem::Memory& m, uintptr_t chr, Reset reset) {
        const auto c = controls(m, chr);
        const auto stock = m.base() + rva::AiControllerVt;
        uint64_t type{};
        std::lock_guard hold(lock());
        if (live || !reset || !c.controller || !mem::get(m, c.controller, type) || type != stock ||
            !m.read(stock - 8, table.data(), sizeof table)) return false;
        table[1 + off::Vt_Update / 8] = reinterpret_cast<uint64_t>(&update);
        at = c;
        common().store(reset, std::memory_order_release);
        if (!ends().load(std::memory_order_acquire)) ends().store(gameEnds(m), std::memory_order_release);
        for (auto& l : left()) if (l.at.controller == c.controller) l = {};
        memory = &m;
        wanted = {};
        feed = nullptr;
        live = true;
        all().push_back(this);
        if (mem::put(m, c.controller, uint64_t(reinterpret_cast<uintptr_t>(table.data() + 1)))) return true;
        drop();
        return false;
    }
    void ask(const Intent& i) { std::lock_guard hold(lock()); if (i.sane()) wanted = i; }
    // Or: whatever this returns, asked for inside every update, on the game's thread. It must not call a Puppet.
    // Nothing = stands still.
    using Feed = std::function<Intent()>;
    void follow(Feed f) { std::lock_guard hold(lock()); feed = std::move(f); if (!feed) wanted = {}; }
    // From inside a feed only, for its own puppet: done at the end of this update, when none of our locks is held any
    // more. Whatever calls a function of the game belongs here.
    void afterwards(std::function<void()> f) { later = std::move(f); }
    // The requests of this AC, so that none of a single frame is missed (a boost is one). The game updates the
    // own AC first. 0 = none.
    void repeat(uintptr_t chr) { follow(chr ? [this, chr] { return intent(*memory, chr).value_or(Intent{}); } : Feed{}); }
    // Called once per update of the game while there is any puppet, before the first of them. Set it before the first attach.
    static std::function<void()>& before() { static std::function<void()> f; return f; }
    // While the character exists: its own AI again.
    void release(const mem::Memory& m) {
        std::lock_guard hold(lock());
        uint64_t type{};
        if (live && mem::get(m, at.controller, type) && type == reinterpret_cast<uintptr_t>(table.data() + 1))
            (void)mem::put(m, at.controller, uint64_t(m.base() + rva::AiControllerVt));
        drop();
    }
    // The character is gone with its map, or left to it: as long as the game still updates it, it asks for nothing.
    void forget() {
        std::lock_guard hold(lock());
        if (live) { static size_t next = 0; left()[next++ % left().size()] = {at, memory}; }
        drop();
    }
    [[nodiscard]] bool attached() const noexcept { return live; }
    [[nodiscard]] uint64_t updates() const noexcept { return count; }
private:
    // The entry before the table belongs to it (type information). Never freed while the program runs: declare
    // puppets static. An AC being taken down still calls through its table.
    alignas(16) std::array<uint64_t, 1 + off::Vt_Size / 8> table{};
    Controls at;
    const mem::Memory* memory{};
    Intent wanted;
    Feed feed;
    std::function<void()> later;
    bool live{};
    uint64_t count{};

    static std::mutex& lock() { static std::mutex m; return m; }
    static std::vector<Puppet*>& all() { static std::vector<Puppet*> list; return list; }
    // The game's reset: the same one for every AC.
    static std::atomic<Reset>& common() { static std::atomic<Reset> r{}; return r; }
    struct Left { Controls at; const mem::Memory* memory{}; };
    static std::array<Left, 16>& left() { static std::array<Left, 16> list; return list; }
    void drop() { std::erase(all(), this); live = false; at = {}; feed = nullptr; later = nullptr; }
    // In the game's own update of this AC, on the game's thread.
    static void update(void* controller, float seconds) noexcept {
        const auto clear = common().load(std::memory_order_acquire);
        if (!clear) return;
        clear(controller);                                      // the game's own function, and none of our locks around it
        try {
            std::function<void()> then;
            struct { const mem::Memory* memory{}; Controls at; std::array<uint64_t, 5> press{}; } told;
            {
                std::lock_guard hold(lock());
                if (auto* p = of(controller)) {
                    if (p == all().front() && before()) before()();
                    if (p->feed) p->wanted = p->feed();
                    if (!p->wanted.sane()) p->wanted = {};
                    (void)cooppartner::ask(*p->memory, p->at, p->wanted);
                    ++p->count;
                    told = {p->memory, p->at, p->wanted.press};
                    then.swap(p->later);
                } else for (const auto& l : left()) if (l.memory && l.at.controller == reinterpret_cast<uintptr_t>(controller)) {
                    // It goes with its map, and its parts may be gone before it: only memory is written then, and nothing
                    // of the game is called. Without that call what was pressed last would stay pressed.
                    if (!whole(*l.memory, l.at)) continue;
                    (void)cooppartner::ask(*l.memory, l.at, {});
                    (void)mem::put(*l.memory, l.at.request + off::Req_Pressed, std::array<uint64_t, 10>{});
                }
            }
            if (told.memory) finish(*told.memory, told.at, told.press, seconds);
            if (then) then();
        } catch (...) {}                                        // out of memory: this AC asks for nothing in this update
    }
    // The part of the requests is still what it was.
    [[nodiscard]] static bool whole(const mem::Memory& m, const Controls& c) noexcept {
        uint64_t type{};
        return c.request && mem::get(m, c.request, type) && type == m.base() + rva::RequestVt;
    }
    // What is left of an update once everything is asked for.
    static void finish(const mem::Memory& m, const Controls& c, const std::array<uint64_t, 5>& press, float seconds) noexcept {
        if (const auto ctrl = c.chr ? ctrlOf(m, c.chr) : 0)
            if (const auto steps = mem::ptr(m, ctrl + off::Ctrl_Steps)) (void)mem::put(m, steps + off::Steps_Updated, uint8_t{1});
        const auto call = ends().load(std::memory_order_acquire);
        if (!call || !whole(m, c)) return;
        const Seconds t{m.base() + rva::SecondsVt, seconds};
        call(reinterpret_cast<void*>(c.request), &t);
        // Its own update has emptied this place, and fills it for the AC of this PC's player only.
        if (press != std::array<uint64_t, 5>{}) (void)mem::put(m, c.request + off::Req_Kept, press);
    }
    static Puppet* of(const void* controller) {
        for (auto* p : all()) if (p->at.controller == reinterpret_cast<uintptr_t>(controller)) return p;
        return nullptr;
    }
};

// One AC with the parts of another pilot, on the own side: from the request until it can be driven. One at a time,
// because all of them wear the same row for that moment.
class Arrival {
public:
    enum class State { Free, Creating, Settling, Removing, Failed };
    // False: not possible at this moment, or never again after a failure.
    [[nodiscard]] bool begin(const mem::Memory& m, const Parts& p, const mem::Vec3& at, uint64_t nowMs) {
        if (now != State::Free || !creator.open(m) || !dress.wear(m, p)) return false;
        if (!creator.request(m, kBody, at, nowMs)) { dress.undo(m); return false; }
        now = State::Creating;
        return true;
    }
    // An AC that was made here goes off the map; Free again when it is gone. Let go of it first (Puppet::release).
    [[nodiscard]] bool remove(const mem::Memory& m, uintptr_t ac, uint64_t nowMs) {
        if (now != State::Free || !creator.remove(m, ac, nowMs)) return false;
        now = State::Removing;
        return true;
    }
    // Every frame. The AC once, else 0.
    [[nodiscard]] uintptr_t poll(const mem::Memory& m, uint64_t nowMs) {
        if (now == State::Creating) {
            chr = creator.poll(m, nowMs);
            // On a slow PC it may take longer than the creator waits. It has come all the same, with the parts of the row.
            if (!chr && creator.stray) { chr = creator.stray; creator = {}; }
            if (chr) {
                // A player's AC in the pilot's own team: the game makes it an enemy.
                int32_t side{};
                coopfoes::Team team{};
                const auto me = mem::localPlayer(m);
                if (!me || !mem::get(m, me + coopfoes::off::Chr_Side, side) || !mem::get(m, me + coopfoes::off::Chr_Team, team) ||
                    !mem::put(m, chr + coopfoes::off::Chr_Side, side) || !mem::put(m, chr + coopfoes::off::Chr_Team, team)) return fail(m);
                since = nowMs;
                now = State::Settling;
            } else if (creator.state() == coopfoes::Creator::State::Failed && creator.through()) return fail(m);
        } else if (now == State::Settling && nowMs - since >= 1500) {  // its parts are loaded in the first second
            dress.undo(m);
            now = State::Free;
            return chr;
        } else if (now == State::Removing) {
            (void)creator.poll(m, nowMs);
            if (creator.state() == coopfoes::Creator::State::Free) now = State::Free;
            else if (creator.state() == coopfoes::Creator::State::Failed) now = State::Failed;
        } else if (now == State::Failed) (void)creator.poll(m, nowMs);  // puts the fields back once the game is through with them
        return 0;
    }
    // The AC while its parts are loaded: it is there, but nobody drives it yet.
    [[nodiscard]] uintptr_t settling() const noexcept { return now == State::Settling ? chr : 0; }
    // Is that one still among those that the game's maker has made?
    [[nodiscard]] static bool stands(const mem::Memory& m, uintptr_t ac) {
        int32_t n{};
        const auto set = mem::worldChrMan(m) + coopfoes::off::WCM_CreatorSet, places = mem::ptr(m, set + coopfoes::off::Set_Places);
        if (!ac || !places || !mem::get(m, set + coopfoes::off::Set_Capacity, n) || n < 0 || n > 4096) return false;
        for (int32_t i = 0; i < n; ++i) if (mem::ptr(m, places + uintptr_t(i) * 16) == ac) return true;
        return false;
    }
    // Everything of the old map is gone. A row of parameters stays, so it is put back.
    void reset(const mem::Memory& m) { dress.undo(m); creator = {}; now = State::Free; chr = 0; }
    [[nodiscard]] State state() const noexcept { return now; }
private:
    Dress dress;
    coopfoes::Creator creator;
    State now{State::Free};
    uint64_t since{};
    uintptr_t chr{};
    uintptr_t fail(const mem::Memory& m) { dress.undo(m); now = State::Failed; return 0; }
};

// One PC: a second AC with the own parts beside the own one, that repeats what the own pilot asks for.
class Mirror {
public:
    enum class State { Waiting, Creating, Settling, Mirroring, Stopped };
    explicit Mirror(Puppet::Reset reset) noexcept : reset(reset) {}
    State step(const mem::Memory& m, uint64_t nowMs, bool playing, uint64_t mission) {
        if (mission != map) {
            arrival.reset(m);
            puppet.forget();
            map = mission;
            chr = 0;
            since = 0;
            now = State::Waiting;
        }
        const auto me = mem::localPlayer(m);
        switch (now) {
        case State::Waiting: {
            if (!playing || !me) { since = 0; break; }
            if (!since) since = nowMs;
            if (nowMs - since < 3000) break;
            const auto parts = Parts::own(m);
            const auto body = mem::module(m, me, mem::off::Mod_Physics);
            mem::Vec3 at{};
            const bool asked = parts && body && mem::get(m, body + mem::off::Phys_Position, at) &&
                               arrival.begin(m, *parts, {at.x - 6.f, at.y + 1.f, at.z - 4.f}, nowMs);
            now = asked ? State::Creating : State::Stopped;
            break;
        }
        case State::Creating:
        case State::Settling:
            chr = arrival.poll(m, nowMs);
            now = chr ? (puppet.attach(m, chr, reset) ? State::Mirroring : State::Stopped) :
                  arrival.state() == Arrival::State::Settling ? State::Settling :
                  arrival.state() == Arrival::State::Failed ? State::Stopped : State::Creating;
            break;
        case State::Mirroring:
            puppet.repeat(playing ? me : 0);
            break;
        case State::Stopped:
            if (arrival.state() == Arrival::State::Failed) (void)arrival.poll(m, nowMs);
            break;
        }
        return now;
    }
    [[nodiscard]] uint64_t updates() const noexcept { return puppet.updates(); }
    // The second AC while it is there.
    [[nodiscard]] uintptr_t partner() const noexcept { return now == State::Mirroring ? chr : 0; }
private:
    Puppet::Reset reset;
    Puppet puppet;
    Arrival arrival;
    State now{State::Waiting};
    uint64_t map{}, since{};
    uintptr_t chr{};
};
}  // namespace ac6::cooppartner
