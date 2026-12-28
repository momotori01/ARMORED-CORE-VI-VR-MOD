#pragma once
// What the enemies are up to - at rest, alarmed, searching, fighting - as it is on the leader's PC. The scripts of the
// missions wait for it ("as soon as this one fights"), and an enemy whose AI is stopped on a guest's PC never gets
// there by itself. docs/coop_game_link.md, chapter 5.
//
//   SharedMinds  one byte for every enemy, from the leader to the others. Pure: no game memory, no Steam.
//   MindLink     reads it from the game on the leader's PC and writes it on the others'. One value of a heap object, as
//                the game's own 0x1406091F0 writes it; no code is called or changed.
//
// Written only where the AI is stopped: one that runs decides again in its next update. One enemy per update, in the
// order in which they changed at the leader's: some scripts wait for the moment when exactly one of a group fights.
//
// update() on the game's thread. hear() and packets() may be called on another.
#include "coop_foes_native.hpp"
#include "coop_foes_shared.hpp"

namespace ac6::coopfoes {
namespace rva { constexpr uint32_t MindVtable = 0x37ACCC0; }
namespace off {
    constexpr uint32_t Chr_Think   = 0x3D0;    // 0x140532810: chr -> this -> the AI
    constexpr uint32_t Think_Ai    = 0x1A0;
    constexpr uint32_t Ai_Mind     = 0x2328;
    constexpr uint32_t Mind_Now    = 0x334;    // uint32: 0 at rest, 1 alarmed, 5 6 7 searching, 8 fighting
    constexpr uint32_t Mind_Before = 0x338;    // uint32: the one before it
    constexpr uint32_t Ctrl_Runs   = 0x118;    // byte: the controller is updated only while the lowest four bits are set (0x140706070)
}
namespace shared {
inline constexpr uint8_t kMinds = 0x5B;
inline constexpr size_t kMostMinds = 70;                       // one datagram
inline constexpr uint8_t kMostMind = 8;                        // the game refuses more, too
}
struct Mind { uintptr_t at{}; uint8_t state{}; };
[[nodiscard]] inline std::optional<Mind> mind(const mem::Memory& m, uintptr_t chr) noexcept {
    const auto think = chr ? mem::ptr(m, chr + off::Chr_Think) : 0, ai = think ? mem::ptr(m, think + off::Think_Ai) : 0;
    const auto s = ai ? mem::ptr(m, ai + off::Ai_Mind) : 0;
    uint64_t type{};
    uint32_t state{};
    if (!s || !mem::get(m, s, type) || type != m.base() + rva::MindVtable || !mem::get(m, s + off::Mind_Now, state) || state > shared::kMostMind) return {};
    return Mind{s, uint8_t(state)};
}
// Bit 3 is the one that a co-op PC takes away to stop an enemy's AI. Not known: it runs.
[[nodiscard]] inline bool aiStopped(const mem::Memory& m, uintptr_t chr) noexcept {
    const auto ctrl = mem::ptr(m, chr + mem::off::Chr_ChrCtrl);
    uint8_t runs{};
    return ctrl && mem::get(m, ctrl + off::Ctrl_Runs, runs) && !(runs & 8);
}
[[nodiscard]] inline bool changeMind(const mem::Memory& m, uint64_t handle, uintptr_t chr, uint8_t to) noexcept {
    const auto f = read(m, chr);
    const auto is = f && f->handle == handle && f->ap > 0 && to <= shared::kMostMind && aiStopped(m, chr) ? mind(m, chr) : std::nullopt;
    return is && mem::put(m, is->at + off::Mind_Before, uint32_t(is->state)) && mem::put(m, is->at + off::Mind_Now, uint32_t(to));
}

class SharedMinds {
public:
    static constexpr uint64_t kSoon = 50, kEvery = 500;        // ms between two packets: with news, without
    static constexpr unsigned kNews = 3;                       // a change is told so often before it waits for its turn
    static constexpr uint64_t kTogether = SharedDamage::kTogether;
    // The mission was loaded (again). After a common restart the leader may still tell of the try before.
    void begin(int32_t number, uint32_t loaded, uint64_t now) {
        if (number != mission) before = 0;
        else if (heardLoad) before = heardLoad;                // else nothing was heard since the last one: still that
        mission = number;
        load = loaded;
        started = now;
        heardLoad = 0;
        own.clear();
        heard.clear();
        sent = 0;
    }
    // The leader's PC: how it is now.
    void set(const Key& k, uint8_t state) {
        const auto [e, first] = own.try_emplace(k, Own{state});
        if (!first && e->second.state != state) e->second = {state, 0, e->second.sent};
    }
    void drop(const Key& k) { own.erase(k); }
    // For every other pilot, when it is time: the news first, then those that have not been told for the longest time.
    [[nodiscard]] std::optional<std::vector<uint8_t>> packet(uint64_t now) {
        if (!load || own.empty()) return {};
        const bool news = std::any_of(own.begin(), own.end(), [](const auto& e) { return e.second.told < kNews; });
        if (sent && now - sent < (news ? kSoon : kEvery)) return {};
        std::vector<std::pair<const Key, Own>*> all;
        for (auto& e : own) all.push_back(&e);
        std::stable_sort(all.begin(), all.end(), [](const auto* a, const auto* b) {
            return std::pair(a->second.told >= kNews, a->second.sent) < std::pair(b->second.told >= kNews, b->second.sent);
        });
        all.resize(std::min(all.size(), shared::kMostMinds));
        shared::Writer w;
        shared::begin(w, shared::kMinds, all.size(), {mission, load});
        w.put(uint32_t(now));
        for (auto* e : all) {
            shared::put(w, e->first);
            w.put(e->second.state);
            e->second.sent = now;
            e->second.told = std::min(e->second.told + 1, kNews);
        }
        sent = now;
        return std::move(w.bytes);
    }
    // The others, from the leader, who is `id`. False: not one of these, broken, too old, or from another mission.
    bool hear(uint64_t id, std::span<const uint8_t> bytes, uint64_t now) {
        shared::Reader r(bytes);
        shared::Head h;
        uint32_t when{};
        const auto n = shared::open(r, shared::kMinds, shared::kMostMinds, h);
        if (!n || !r.get(when)) return false;
        std::vector<std::pair<Key, uint8_t>> in(*n);
        for (auto& e : in) if (!shared::get(r, e.first) || !r.get(e.second) || e.second > shared::kMostMind) return false;
        if (!r.empty() || !load || h.mission != mission) return false;
        if (id != leader) {                                    // another PC with another clock, and its own count of loads
            leader = id;
            heard.clear();
            heardLoad = before = 0;
        }
        if (h.load == before && now - started < kTogether) return false;
        if (h.load != heardLoad) {                             // the leader has loaded it again
            if (heardLoad) { before = heardLoad; started = now; }
            heardLoad = h.load;
            heard.clear();
        }
        for (const auto& [k, state] : in) {
            const auto [e, first] = heard.try_emplace(k, Heard{state, when, when});
            auto& s = e->second;
            if (first || int32_t(when - s.when) <= 0) continue;
            if (s.state != state) { s.state = state; s.changed = when; }
            s.when = when;
        }
        return true;
    }
    struct Heard { uint8_t state{}; uint32_t when{}, changed{}; };   // both of the leader's clock
    [[nodiscard]] std::optional<Heard> told(const Key& k) const { const auto e = heard.find(k); return e == heard.end() ? std::nullopt : std::optional(e->second); }
private:
    struct Own { uint8_t state{}; unsigned told{}; uint64_t sent{}; };
    std::map<Key, Own> own;
    std::map<Key, Heard> heard;
    int32_t mission{};
    uint32_t load{}, heardLoad{}, before{};                    // the own one, the leader's, and the leader's of the try before
    uint64_t sent{}, started{}, leader{};
};

class MindLink {
public:
    static constexpr uint64_t kLook = 100;                     // ms between two looks for new enemies
    struct Frame {
        int32_t mission{};
        uint32_t load{};                                       // as FoeLink::Frame
        bool leader{};
        std::span<const Reinforcements::Replica> copies{};
        bool writes{};                                         // false: only counted
    };
    // Of the last update: enemies, and those that are otherwise than the leader's; of these, whose AI runs. Since the load: written, refused.
    struct Count { unsigned foes{}, other{}, runs{}, written{}, refused{}; };
    // The same of every enemy, for the log. told: the leader's, where it is otherwise; -1: as here, not heard, or not out here. runs: with a running AI.
    struct Is { Key key; uint8_t state{}; int told{-1}; bool runs{}; };

    void update(const mem::Memory& m, const Frame& f, uint64_t now) {
        const std::scoped_lock hold(lock);
        if (!f.load) return;
        if (f.load != load || f.mission != mission) {
            mission = f.mission;
            load = f.load;
            minds.begin(mission, load, now);
            known.clear();
            looked = 0;
            count = {};
        }
        leader = f.leader;
        if (!looked || now - looked >= kLook) { looked = now; find(m, f); }
        count.foes = count.other = count.runs = 0;
        all.clear();
        const Seen* first{};
        SharedMinds::Heard to{};
        for (const auto& s : known) {
            const auto is = mem::getOr(m, s.chr + off::Chr_Handle, mem::kNoHandle) == s.handle ? mind(m, s.chr) : std::nullopt;
            if (!is) { if (leader) minds.drop(s.key); continue; }
            ++count.foes;
            all.push_back({s.key, is->state});
            if (leader) { minds.set(s.key, is->state); continue; }
            const auto want = minds.told(s.key);
            if (!want || want->state == is->state || !active(m, s.chr)) continue;   // not out yet: left alone until it is
            ++count.other;
            all.back().told = want->state;
            if (!aiStopped(m, s.chr)) { ++count.runs; all.back().runs = true; continue; }
            if (first && int32_t(want->changed - to.changed) >= 0) continue;
            first = &s;
            to = *want;
        }
        if (first && f.writes) ++(changeMind(m, first->handle, first->chr, to.state) ? count.written : count.refused);
    }
    [[nodiscard]] std::vector<std::vector<uint8_t>> packets(uint64_t now) {
        const std::scoped_lock hold(lock);
        std::vector<std::vector<uint8_t>> out;
        if (leader) if (auto p = minds.packet(now)) out.push_back(std::move(*p));
        return out;
    }
    bool hear(uint64_t id, bool fromLeader, std::span<const uint8_t> bytes, uint64_t now) {
        const std::scoped_lock hold(lock);
        return fromLeader && !leader && !bytes.empty() && bytes[0] == shared::kMinds && minds.hear(id, bytes, now);
    }
    [[nodiscard]] Count counts() const { const std::scoped_lock hold(lock); return count; }
    [[nodiscard]] std::vector<Is> states() const { const std::scoped_lock hold(lock); return all; }
private:
    struct Seen { uintptr_t chr{}; uint64_t handle{}; Key key; };
    mutable std::mutex lock;
    SharedMinds minds;
    std::vector<Seen> known;
    std::vector<Is> all;
    Count count;
    int32_t mission{};
    uint32_t load{};
    uint64_t looked{};
    bool leader{};

    void find(const mem::Memory& m, const Frame& f) {
        auto were = std::exchange(known, {});
        for (const auto& e : enemies(m)) known.push_back({e.chr, e.handle, {e.handle, e.kind.npc, 0}});
        if (!f.copies.empty()) {                               // the same keys as FoeLink's
            std::map<uint64_t, uint32_t> number;
            std::map<uint64_t, Key> keys;
            for (const auto& c : f.copies) { const auto n = ++number[c.original]; keys[c.handle] = {c.original, 0, c.number ? c.number : n}; }
            for (const auto chr : charactersOf(m, creatorSet(m))) {
                const auto e = read(m, chr);
                const auto k = e ? keys.find(e->handle) : keys.end();
                if (k == keys.end() || e->ap <= 0) continue;
                k->second.npc = e->kind.npc;
                known.push_back({e->chr, e->handle, k->second});
            }
        }
        // Destroyed or off the map: nobody has to hear of it any more.
        for (const auto& w : were) if (std::none_of(known.begin(), known.end(), [&](const Seen& s) { return s.key == w.key; })) minds.drop(w.key);
    }
};
}  // namespace ac6::coopfoes
