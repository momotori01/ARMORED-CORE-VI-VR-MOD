#pragma once
// The catching up as the add-on runs it: step() on the thread that shows the picture, work() on the game's, in the update of
// the own AC. docs/coop_catch_up.md
#include "coop_catch_up_native.hpp"
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace ac6::catchup {
// The table that setup has made from the player's own game.
[[nodiscard]] inline std::optional<Table> readTable(const std::filesystem::path& file, std::string* why = nullptr) {
    std::error_code e;
    const auto size = std::filesystem::file_size(file, e);
    if (e || size > Table::kMostBytes) { if (why) *why = e ? "not there" : "too large"; return {}; }
    std::ifstream in(file, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    return Table::read(text, why);
}
// A friend who is not there, for a check on one PC: he is through with what the own script waits for, 8 s later, and walks
// ahead of the pilot. His news go the way of real ones.
class Echo {
public:
    static constexpr uint64_t kPilot = 2, kAhead = 8000;
    explicit Echo(const Table* t) : table(t), part(t) {}
    std::optional<std::vector<uint8_t>> step(Facts f, uint64_t ms, const progress::Watch& w) {
        {
            const std::scoped_lock hold(lock);
            if (f.load != load || !f.running) waits.clear(), load = f.load, out = 0;
            for (auto& [n, since] : waits) if (!since) since = ms;
        }
        f.self = kPilot;
        f.asks = chooses.exchange(false) ? Again::beginning : Again::no, f.leads = true;
        if (f.at) f.at->z += std::min(float(out += 1) * .1f, 60.f), f.ground = true;      // straight on, at most 60 m
        part.step(f, ms, [&](int n) {
            const std::scoped_lock hold(lock);
            const auto at = waits.find(uint16_t(n));
            return w.done(n) || (at != waits.end() && at->second && ms - at->second >= kAhead);
        });
        return part.packet();
    }
    // The script's thread: what it waits for the player to do.
    void look(const mem::Memory& m, int script) {
        const auto row = table ? table->of(script) : nullptr;
        if (!row) return;
        for (const auto& n : lookAt(m, *row)) if (n.asks) {
            const std::scoped_lock hold(lock);
            waits.try_emplace(n.event);
        }
    }
    // Does the script system stand still while Marks writes? Its events are read twice, 0.3 ms apart.
    void still(const mem::Memory& m) {
        const auto sum = [&] {
            uint64_t s = 1469598103934665603ull;
            eachEvent(m, [&](uintptr_t e, uint32_t) {
                std::array<uint8_t, 0x30> a{};
                std::array<uint8_t, 0x28> b{};
                (void)m.read(e + off::Event_First, a.data(), a.size());
                if (const auto c = mem::ptr(m, e + off::Event_First)) (void)m.read(c + 0x18, b.data(), b.size());
                for (const auto x : a) s = (s ^ x) * 1099511628211ull;
                for (const auto x : b) s = (s ^ x) * 1099511628211ull;
                return true;
            });
            return s;
        };
        const auto a = sum();
        for (const auto end = std::chrono::steady_clock::now() + std::chrono::microseconds(300); std::chrono::steady_clock::now() < end;) {}
        const auto b = sum();
        ++looked;
        if (a != b) ++moved;
        if (a != before) ++changed;                           // it does change from one update to the next
        before = b;
    }
    std::atomic<unsigned> looked{}, moved{}, changed{};
    std::atomic<bool> chooses{};                              // he begins the mission again, once
private:
    const Table* table{};
    CatchUp part;
    std::mutex lock;
    std::map<uint16_t, uint64_t> waits;
    uint32_t load{};
    unsigned out{};
    uint64_t before{};
};

// The setting down alone, for a check on one PC: 30 m to the side, back, and 30 m on, every 8 s, each time with another heading.
class Hop {
public:
    [[nodiscard]] std::optional<Move> step(const mem::Vec3& at, uint64_t ms) noexcept {
        if (!begun) begun = ms, first = at;
        if (next >= 3 || ms - begun < 8000ull * unsigned(next + 1)) return {};
        constexpr std::array<Vec3, 3> way{{{30, 0, 0}, {0, 0, 0}, {0, 0, 30}}};
        constexpr std::array<float, 3> yaw{1.5707963f, 0, -2};
        const auto& w = way[size_t(next)];
        return Move{{first.x + w.x, first.y, first.z + w.z}, yaw[size_t(next++)], true, 0};
    }
private:
    uint64_t begun{};
    mem::Vec3 first{};
    int next{};
};

class Live {
public:
    // `file`: catch-up.txt, made at setup. Without it, or in another build of the game, all of this is off, and why() says so.
    Live(const mem::Memory& memory, const std::filesystem::path& file)
        : m(memory), table(readTable(file, &reason)), on(table && fits(memory)), carrier(Carrier::Calls::of(memory)), part(table ? &*table : nullptr) {
        if (table && !on) reason = "another version of the game";
    }
    ~Live() {
        auto me = this;
        if (one.compare_exchange_strong(me, nullptr)) scripttask::out(m);
    }
    Live(const Live&) = delete;
    Live& operator=(const Live&) = delete;
    [[nodiscard]] bool works() const noexcept { return on; }
    [[nodiscard]] const std::string& why() const noexcept { return reason; }
    // Every frame. `still`: a scene, a load, or no AC of the player's own. What is to go to all the others, if anything.
    [[nodiscard]] std::optional<std::vector<uint8_t>> step(const progress::Watch& w, uint64_t self, bool still, uint64_t ms, bool leads = false) {
        if (!on) return {};
        auto at = still ? std::nullopt : whereIs(m, mem::localPlayer(m));
        if (at) at = steady.step(*at, coopplace::moves(m)) || !stood ? at : stood;  // this is not the game's thread: where it stood, for one look
        stood = at;
        auto f = factsOf(w.now(), self, still, at, at && footing.step(*at, ms) && standing.load(std::memory_order_relaxed));
        f.asks = asksOf(m, w.now());
        f.leads = leads;
        if (at) f.down = isDown(m, mem::localPlayer(m)), f.boost = isBoosting(m, mem::localPlayer(m));
        script = f.script;
        part.step(f, ms, [&](int n) { return w.done(n); });
        if (echo) if (const auto b = echo->step(f, ms, w)) (void)part.hear(Echo::kPilot, *b);
        return part.packet();
    }
    // Which try of the squad the world `load` is (CatchUp::round), 0: not known. Any thread.
    [[nodiscard]] int32_t round(uint32_t load) const { return on ? part.round(load) : 0; }
    void alone() { if (!echo) echo.emplace(table ? &*table : nullptr); }               // before the first work()
    void hops() { if (!hop) hop.emplace(); }
    // The game's thread, once per update of the own AC.
    void work(uint64_t ms) {
        if (!on) return;
        const auto me = mem::localPlayer(m);
        stand(me, ms);
        if (echo) feel(me, ms);
        clock.store(ms, std::memory_order_relaxed);
        one.store(this, std::memory_order_release);
        scripttask::before.store(+[]() noexcept { if (const auto l = one.load(std::memory_order_acquire)) l->events(); }, std::memory_order_release);
        const bool in = scripttask::into(m);
        inside.store(in, std::memory_order_relaxed);
        if (in) fresh.store(kFresh, std::memory_order_release);
        auto r = carrier.work(m, part, me, ms);
        if (hop) if (const auto at = whereIs(m, me)) if (const auto to = hop->step(*at, ms); to && carrier.put(m, me, *to)) r.moved = to;
        if (!r.moved && r.began == Again::no && !r.inside && !r.none) return;
        const std::scoped_lock hold(lock);
        said.inside |= r.inside, said.none |= r.none, said.spots = std::max(said.spots, r.spots);
        if (r.moved) said.moved = r.moved;
        if (r.began != Again::no) said.began = r.began;
    }
    // The script system's update calls us: without that no condition is taken as met.
    [[nodiscard]] bool inScript() const noexcept { return inside.load(std::memory_order_relaxed); }
    // For the check on one PC: what the ray test says about the own place, every 2 s.
    struct Feel { Vec3 at; std::optional<Floor> floor; std::array<bool, 5> open{}; float foe{}, us{}; };
    [[nodiscard]] std::optional<Feel> felt() { const std::scoped_lock hold(lock); return std::exchange(feeling, std::nullopt); }
    // What work() has done since the last call, for the log.
    [[nodiscard]] Carrier::Report report() { const std::scoped_lock hold(lock); return std::exchange(said, {}); }
private:
    const mem::Memory& m;
    std::string reason;
    const std::optional<Table> table;                         // before all that points to it
    const bool on;
    Carrier carrier;
public:
    CatchUp part;
    std::optional<Echo> echo;
    std::optional<Hop> hop;
private:
    // On the script's thread, before its events run. Only while the own AC is there: a map that loads begins its script anew,
    // and what was wanted of the old one is not true of it.
    void events() noexcept try {
        if (fresh.load(std::memory_order_acquire) <= 0) return;
        fresh.fetch_sub(1, std::memory_order_acq_rel);
        if (echo) echo->look(m, script), echo->still(m);
        const int n = marks.work(m, part, clock.load(std::memory_order_relaxed));
        if (!n) return;
        const std::scoped_lock hold(lock);
        said.marks += n;
    } catch (...) {}
    static constexpr int kFresh = 3;                          // updates of the script after one of the own AC
    static inline std::atomic<Live*> one{};
    // The same height for a while is not yet standing: something has to be below.
    void stand(uintptr_t me, uint64_t ms) {
        if (ms < standAt) return;
        standAt = ms + 200;
        const auto at = whereIs(m, me);
        const Ground map(m, Carrier::Calls::of(m).ray, false);
        standing.store(at && map.works() && map.floor({at->x, at->y + room::kEye, at->z}, room::kEye + 1.5f).has_value(), std::memory_order_relaxed);
    }
    void feel(uintptr_t me, uint64_t ms) {
        const auto at = whereIs(m, me);
        if (!at || ms < feelAt) return;
        feelAt = ms + 2000;
        const auto t0 = std::chrono::steady_clock::now();
        const Ground map(m, Carrier::Calls::of(m).ray);
        Feel f{{at->x, at->y, at->z}};
        const Vec3 eye{at->x, at->y + room::kEye, at->z};
        f.floor = map.floor(eye, room::kDeep);
        for (size_t k = 0; k < 4; ++k) f.open[k] = map.open(eye, {eye.x + (k == 0 ? 60.f : k == 1 ? -60.f : 0), eye.y, eye.z + (k == 2 ? 60.f : k == 3 ? -60.f : 0)});
        f.open[4] = map.open(eye, {eye.x, eye.y + 60, eye.z}), f.foe = map.foe(f.at);
        f.us = std::chrono::duration<float, std::micro>(std::chrono::steady_clock::now() - t0).count();
        const std::scoped_lock hold(lock);
        if (map.works()) feeling = f;
    }
    coopplace::Steady steady;
    std::optional<mem::Vec3> stood;
    uint64_t feelAt{}, standAt{};
    std::atomic<bool> standing{};
    std::optional<Feel> feeling;
    Footing footing;
    std::atomic<int> script{}, fresh{};
    std::atomic<uint64_t> clock{};
    std::atomic<bool> inside{};
    Marks marks;
    std::mutex lock;
    Carrier::Report said;
};
}  // namespace ac6::catchup
