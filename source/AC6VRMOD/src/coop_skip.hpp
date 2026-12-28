#pragma once
// The cutscenes of a mission in a squad: only the host skips, and then the same one is skipped on every PC
// (AC6 1.09.0.0). Evidence and rules: docs/coop_skip.md.
//
//   look()     the cutscene in play, as the game itself looks it up
//   Skips      who may skip and which cutscene is to end: the host tells twice a second and at every change which ones
//              are over there, so a lost packet costs nothing. Pure.
//   Grip       does it in the game: one byte of the cutscene that the game's own question "may this be skipped?" reads,
//              and the bit its own skip window sets. The fade and the end are the game's.
//
// Alone, in the garage and in an AC TEST nothing is touched. step(), packet() and Grip on the Present thread, once per
// frame; hear() may be called on another.
#include "ac6_scene.hpp"
#include "coop_partner_stream.hpp"
#include <algorithm>
#include <intrin.h>
#include <mutex>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace ac6::coopskip {
inline constexpr uint8_t kSkip = 0x57, kVersion = 1;           // the first byte (build/tmp/ws-coop/PACKETS.md)

namespace rva { inline constexpr uint32_t InsVtable = 0x3A3D098; }   // CSRemoIns
namespace off {
    inline constexpr uint32_t Ins_Scene = 0xB0;                // its data; the flags of it at +0x30
    inline constexpr uint32_t Scene_Flags = 0x30;
    inline constexpr uint32_t Ins_Flags = 0xBC;
    inline constexpr uint32_t Ins_Fixed = 0x130;               // uint8, not 0: exe+0x11ECC40 says "not to be skipped"
}
inline constexpr uint32_t kAsked = 0x1000;                     // CSRemoMan+0x150: exe+0x11F1610, the skip was asked for
inline constexpr uint32_t kSceneFixed = 2;                     // the data of this cutscene: nobody skips it
inline constexpr uint32_t kInsOver = 2;                        // CSRemoIns+0xBC: ended or skipped, about to go

struct Film {
    uintptr_t man{}, ins{};
    int32_t number{};
    bool camera{};                                             // on the screen; before that it is only being loaded
    bool asked{}, over{};
    bool fixed{};                                              // by its data
    bool shut{};                                               // off::Ins_Fixed is set, by the game or by Grip
};
struct Look { bool known{}; std::optional<Film> film; };
[[nodiscard]] inline Look look(const mem::Memory& m) noexcept {
    const auto r = scene::remo(m);
    if (!r) return {};
    const auto owner = mem::ptr(m, m.base() + scene::rva::Remo);
    const auto man = owner ? mem::ptr(m, owner + scene::off::Remo_Man) : 0;
    uint64_t count{};
    if (!man || !mem::get(m, man + scene::off::Man_List + 8, count)) return {};
    if (!r->active() || !count) return {true, {}};
    const auto head = mem::ptr(m, man + scene::off::Man_List), node = head ? mem::ptr(m, head) : 0;
    const auto ins = node ? mem::ptr(m, node + 0x10) : 0;
    const auto data = ins ? mem::ptr(m, ins + off::Ins_Scene) : 0;
    uintptr_t vtable{};
    uint32_t own{}, given{};
    uint8_t shut{};
    if (!data || !mem::get(m, ins, vtable) || vtable != m.base() + rva::InsVtable || !r->number ||
        !mem::get(m, ins + off::Ins_Flags, own) || !mem::get(m, data + off::Scene_Flags, given) || !mem::get(m, ins + off::Ins_Fixed, shut)) return {};
    return {true, Film{man, ins, r->number, r->camera(), (r->flags & kAsked) != 0, (own & kInsOver) != 0, (given & kSceneFixed) != 0, shut != 0}};
}

enum class How : uint8_t { skipped, over };
struct Passed {
    int32_t mission{}, number{};
    How how{};
    bool operator==(const Passed&) const = default;
};
struct Here {                                                  // how things stand on this PC
    int32_t mission{};                                         // progress::State: changes before the old world is gone
    uint32_t load{};                                           // another number for every world
    bool garage{};
    uint64_t self{}, host{};
    std::span<const uint64_t> others;                          // on the same sortie, without oneself
    bool press{};                                              // a button of the pad or a key is down
};
struct Do {
    bool shut{};                                               // the own pilot cannot skip it
    bool end{};                                                // skip it now
    bool note{};                                               // "SKIP: HOST ONLY"
    bool operator==(const Do&) const = default;
};

class Skips {
public:
    static constexpr uint64_t kEvery = 500, kSilent = 10000;   // ms
    static constexpr uint64_t kArrive = 60000;                 // for a host that is still on the way into the mission
    static constexpr uint64_t kSettle = 500;                   // on the screen here before it is skipped
    static constexpr uint64_t kOwnEnd = 3000;                  // over there by itself: the same here in a moment
    static constexpr uint64_t kAgain = 4000;                   // begun again here, and the host perhaps about to do so
    static constexpr uint64_t kHeld = 300, kNote = 3000;
    static constexpr size_t kMost = 8;
    explicit Skips(uint32_t runNumber) : run(runNumber) {}     // another one with every start of the game

    Do step(const Here& now, const Look& seen, uint64_t ms) {
        const std::scoped_lock hold(lock);
        time = ms;
        world(now);
        if (seen.known) film(now, seen.film);
        return decide(now, seen);
    }
    // For all the others, when it is time for one. Only the host of this sortie has something to say.
    [[nodiscard]] std::optional<std::vector<uint8_t>> packet() {
        const std::scoped_lock hold(lock);
        if (!leads || !company || !load || (sent && time < next)) return {};
        sent = true;
        next = time + kEvery;
        cooppartner::motion::Writer w;
        w.put(kSkip);
        w.put(kVersion);
        w.put(run);
        w.put(count);
        w.put(mission);
        w.put(load);
        w.put(uint8_t(passed.size()));
        for (const auto& p : passed) { w.put(p.mission); w.put(p.number); w.put(uint8_t(p.how)); }
        return w.bytes;
    }
    // A packet that `id` sent, over a connection that proves it. False: not one of these, or not from the host.
    bool hear(uint64_t id, bool isHost, std::span<const uint8_t> bytes) {
        cooppartner::motion::Reader r(bytes);
        uint8_t kind{}, version{}, n{};
        Word w;
        if (!r.get(kind) || kind != kSkip || !r.get(version) || version != kVersion || !r.get(w.run) || !r.get(w.count) || !r.get(w.mission) ||
            !r.get(w.load) || !w.load || !r.get(n) || n > kMost) return false;
        for (unsigned i = 0; i < n; ++i) {
            Passed p;
            uint8_t how{};
            if (!r.get(p.mission) || !r.get(p.number) || p.number <= 0 || p.number > 99999999 || !r.get(how) || how > uint8_t(How::over)) return false;
            p.how = How(how);
            w.passed.push_back(p);
        }
        if (!r.empty() || !isHost || !id) return false;
        const std::scoped_lock hold(lock);
        w.from = id;
        if (last.from == id && last.run == w.run && int32_t(w.count - last.count) < 0) return true;   // overtaken on the way
        w.at = time;
        w.met = last.from == id && last.met;
        last = std::move(w);
        return true;
    }

private:
    struct Word {
        uint64_t from{}, at{};
        uint32_t run{}, count{}, load{};
        int32_t mission{};
        bool met{};                                            // was in this mission with us since the garage
        std::vector<Passed> passed;
    };
    struct Playing {
        int32_t mission{}, number{};
        uint64_t since{};                                      // on the screen, 0 = not yet
        uint64_t due{};                                        // the host is past it: to end then, 0 = not
        uint64_t heldSince{}, noteUntil{};
        bool done{};                                           // told already
    };

    void change() noexcept { ++count; sent = false; }
    void world(const Here& now) {
        const bool out = garage && !now.garage, other = now.load != load;
        if (other || now.mission != mission) change();
        // What was over in the last world counts there only. In the garage it stays: a friend may still be in the ending.
        if ((other && !now.garage) || out) { if (!passed.empty()) change(); passed.clear(); }
        if (now.garage) { captain = 0; last.met = false; last.passed.clear(); again = false; }
        // The way into the mission, for a host that is not heard yet. The number of the garage is not always there (AC TEST).
        if (out || (!company && !now.others.empty())) began = time;
        // The same mission once more, from its beginning or from a checkpoint.
        if (other && !now.garage && !garage && now.mission == worldMission) { again = true; hostLoad = last.load; }
        if (other) worldMission = now.mission;
        mission = now.mission;
        load = now.load;
        garage = now.garage;
        company = !now.others.empty();
        // Whoever leads the squad when the sortie begins is its host to the end. If it goes, everybody skips for oneself.
        if (!captain && company && !garage) captain = now.host;
        leads = captain && captain == now.self && now.host == now.self;
        if (last.from == captain && last.mission == mission && captain && !garage) last.met = true;
    }
    void pass(const Playing& p, How how) {
        std::erase_if(passed, [&](const Passed& x) { return x.mission == p.mission && x.number == p.number; });
        if (passed.size() == kMost) passed.erase(passed.begin());
        passed.push_back({p.mission, p.number, how});
        change();
    }
    void film(const Here& now, const std::optional<Film>& f) {
        if (playing && (!f || f->number != playing->number || playingLoad != now.load)) {
            if (playing->since && !playing->done) pass(*playing, How::over);
            playing.reset();
        }
        if (!f) return;
        if (!playing) {
            playing = Playing{.mission = now.mission, .number = f->number};
            playingLoad = now.load;
        }
        if (f->camera && !playing->since) {
            playing->since = time ? time : 1;
            if (std::erase_if(passed, [&](const Passed& x) { return x.mission == playing->mission && x.number == playing->number; })) change();
        }
        // Marked as ended, and nobody has asked for it: that is its own end, seen one picture before it is gone.
        if (playing->since && !playing->done && (f->asked || f->over)) { playing->done = true; pass(*playing, f->asked ? How::skipped : How::over); }
    }
    // The host is in this mission with us, or on its way.
    [[nodiscard]] bool hostHere(const Here& now) const {
        if (garage || !captain || captain == now.self || now.host != captain ||
            std::find(now.others.begin(), now.others.end(), captain) == now.others.end()) return false;
        if (last.from != captain || !last.met) return time - began < kArrive;
        return last.mission == mission && time - last.at < kSilent;
    }
    [[nodiscard]] Do decide(const Here& now, const Look& seen) {
        Do d;
        if (!playing || !captain || captain == now.self) return d;
        auto& p = *playing;
        d.shut = hostHere(now) && !(seen.film && seen.film->fixed);
        // Once it is known to be over there it ends here, too, whatever the host does next.
        if (!p.due && p.since && last.from == captain)
            for (const auto& x : last.passed)
                if (x.mission == p.mission && x.number == p.number) {
                    p.due = p.since + kSettle;
                    if (x.how == How::over) p.due = std::max(p.due, time + kOwnEnd);
                    if (again && last.load == hostLoad) p.due = std::max(p.due, p.since + kAgain);
                }
        // The host has begun again meanwhile, as this PC has: this one is not over there any more.
        if (p.due && time < p.due && again && last.load != hostLoad && last.from == captain &&
            std::none_of(last.passed.begin(), last.passed.end(), [&](const Passed& x) { return x.mission == p.mission && x.number == p.number; })) p.due = 0;
        d.end = p.due && time >= p.due;
        const bool open = d.shut && !d.end && p.since && seen.film && !seen.film->fixed && !seen.film->asked && !seen.film->over;
        if (!open || !now.press) p.heldSince = 0;
        else if (!p.heldSince) p.heldSince = time ? time : 1;
        if (p.heldSince && time - p.heldSince >= kHeld) p.noteUntil = time + kNote;
        d.note = open && time < p.noteUntil;
        return d;
    }

    mutable std::mutex lock;
    const uint32_t run;
    uint64_t time{}, next{}, began{}, captain{};
    uint32_t count{}, load{}, playingLoad{}, hostLoad{};
    int32_t mission{}, worldMission{-1};
    bool garage{true}, company{}, leads{}, sent{}, again{};
    std::vector<Passed> passed;
    std::optional<Playing> playing;
    Word last;
};

// One instruction in the running game, which may change the other bits of this byte at any moment. Without C++ objects,
// so that MSVC accepts __try.
inline bool guardedOr(volatile char* at, char bits) noexcept {
    __try {
        _InterlockedOr8(at, bits);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
class Grip {
public:
    enum class Did : uint8_t { nothing, shut, opened, asked };
    Did step(const mem::Memory& m, const Look& seen, const Do& want) noexcept {
        if (!seen.known) return Did::nothing;
        if (!seen.film || seen.film->ins != ours || !seen.film->shut) ours = 0;     // gone, or another one in its place
        if (!seen.film) return Did::nothing;
        const auto& f = *seen.film;
        const bool own = ours == f.ins;
        // About to go: the game may take it away before a write of ours lands, and nobody asks any more whether it may be skipped
        // (exe+0x11ECC40 is called from +0x11EFEE4, +0x11F1175 and +0x11F1665, all of them before the skip is asked for).
        if (f.over) { ours = 0; return Did::nothing; }
        if (f.asked) return own ? open(m, f) : Did::nothing;                        // it fades out: as the game made it
        if (want.end && f.camera && !f.fixed && (own || !f.shut)) {
            if (own) (void)open(m, f);
            constexpr uintptr_t at = scene::off::Man_Flags + 1;                      // the byte with this bit alone
            constexpr uint8_t bit = kAsked >> 8;
            if (&m == &mem::process()) return guardedOr(reinterpret_cast<volatile char*>(f.man + at), char(bit)) ? Did::asked : Did::nothing;
            uint8_t was{};
            return mem::get(m, f.man + at, was) && mem::put(m, f.man + at, uint8_t(was | bit)) ? Did::asked : Did::nothing;
        }
        if (!want.shut) return own ? open(m, f) : Did::nothing;
        if (f.shut || !mem::put(m, f.ins + off::Ins_Fixed, uint8_t{1})) return Did::nothing;
        ours = f.ins;
        return Did::shut;
    }
private:
    uintptr_t ours{};
    Did open(const mem::Memory& m, const Film& f) noexcept {
        ours = 0;
        return mem::put(m, f.ins + off::Ins_Fixed, uint8_t{0}) ? Did::opened : Did::nothing;
    }
};
[[nodiscard]] constexpr const char* name(Grip::Did d) noexcept {
    switch (d) {
    case Grip::Did::shut: return "only the host skips";   case Grip::Did::opened: return "the own pilot may skip";
    case Grip::Did::asked: return "skipped with the host"; default: return "nothing";
    }
}
}  // namespace ac6::coopskip
