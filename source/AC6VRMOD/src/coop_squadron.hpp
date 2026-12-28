#pragma once
// The other pilots' ACs in a co-op sortie of this PC. docs/coop_game_link.md chapter 4.
//
//   out   what the own controller asks for, once per update of the game (Recorder)
//   in    the packets of up to three pilots (Playback); each of them has one AC here, made with that pilot's parts
//
// Two threads. The present thread calls begin(), step(), hear(), packet() and end(). The game's thread makes the ACs
// (work(), in the update of the own AC: the game may be using its lists at any other time) and runs the puppets; what
// they need of a pilot is behind `lock`. The order is always `whole`, puppet, `lock`: nothing here calls a Puppet
// while it holds `lock`.
//
// A pilot is here while its packets come from the mission this PC is in. Nobody has to say that a sortie begins.
//
// Whether an AC is hit, and its AP, are the business of its owner's PC. Here it is kept from being destroyed and
// shows the AP that was sent (PartnerDown). It walks by itself, and what it is off by is taken away little by little.
// Its shots are real in this world: they hurt the enemies, and the own AC when they really hit it here. It aims at what
// its pilot has locked, where that is in this world (coop_partner_aim.hpp, coop_friendly_fire.hpp).
//
// The game finishes the pose of an AC wherever it likes: pose() takes no lock of ours but the one of that AC's arms.
#include "coop_ally_lock.hpp"
#include "coop_squad_down.hpp"
#include "coop_partner_stream.hpp"
#include "coop_partner_posture.hpp"
#include "coop_partner_sight.hpp"
#include "coop_partner_stores.hpp"
#include "coop_partner_stun.hpp"
#include "coop_partner_wreck.hpp"
#include "coop_origin.hpp"
#include "coop_put_place.hpp"
#include <chrono>

namespace ac6::cooppartner {
class Squadron {
public:
    struct Pilot {
        uint64_t id{};
        Parts parts;
        bool operator==(const Pilot&) const = default;
    };
    using Clock = uint64_t (*)();                               // ms, of the present thread and of the game's
    using Spawn = bool (*)(const mem::Memory&, downed::Burst);
    static constexpr size_t kOthers = 3;
    // Declare it static: a puppet is never taken away while the program runs.
    Squadron(const mem::Memory& memory, Puppet::Reset reset, Clock clock, Spawn spawn) : m(memory), reset(reset), clock(clock), spawn(spawn) {
        Puppet::before() = [this] { if (!driven) tap(); };
    }
    Squadron(const Squadron&) = delete;
    Squadron& operator=(const Squadron&) = delete;

    // Before the first step(). `self` is the own pilot, as the others know it; `board` the switch for the lock on friends;
    // `glance` what the game shows of a hit that another PC judges (Shell::gameGlance); `tables` writes who is whose enemy
    // (coopfire::gameTables). Without the last two the friends stay the own team, and nobody can hit anybody.
    void arms(uint64_t self, allylock::Board& board, coopfire::Shell::Hit glance, const mem::Memory& tables) noexcept {
        mine = self; allies = &board; shows = glance; sides = &tables;
    }
    // The pilots of the sortie without the own one, as the squad was when the host started it.
    bool begin(std::span<const Pilot> others) {
        if (others.empty() || others.size() > kOthers) return false;
        for (size_t i = 0; i < others.size(); ++i) {
            if (!others[i].id || !others[i].parts.valid()) return false;
            for (size_t k = 0; k < i; ++k) if (others[k].id == others[i].id) return false;
        }
        end();
        const std::scoped_lock hold(whole, lock);
        for (size_t i = 0; i < others.size(); ++i) mates[i].who = others[i];
        count = others.size();
        return true;
    }
    // Somebody who joins, or comes back, while the others fly.
    bool join(const Pilot& who) {
        if (!who.id || !who.parts.valid()) return false;
        const std::scoped_lock all(whole);
        if (auto* a = find(who.id)) {
            if (!a->out) return a->who.parts == who.parts;
            if (a->chr && a->who.parts != who.parts) return false;  // the AC that stands there has the old parts
            const bool there = a->chr != 0 && leaving != a;     // on its way off the map: made again afterwards
            {
                const std::scoped_lock hold(lock);
                a->who = who;
                a->out = a->failed = false;
                a->line = {};
                a->told = {};
            }
            if (there) a->puppet.follow([this, a] { return act(*a); });
            return true;
        }
        if (count == kOthers) return false;
        const std::scoped_lock hold(lock);
        mates[count].who = who;
        ++count;
        return true;
    }
    // The colours of that pilot, as often as they are told. They may come, and change, at any time.
    void paint(uint64_t id, const Paint& colours) {
        auto* a = find(id);
        const std::scoped_lock hold(lock);
        if (!a || a->coat == colours) return;
        a->coat = colours;
        a->painted = Coat::New;
    }
    // Back in the garage, or out of the squad. The ACs that still stand are left to their map and ask for nothing.
    void end() {
        const std::scoped_lock all(whole);
        gone();
        const std::scoped_lock hold(lock);
        for (auto& a : mates) { a.who = {}; a.line = {}; a.told = {}; a.out = false; a.coat.reset(); a.painted = Coat::None; }
        record.clear();
        count = 0;
    }
    // A pilot whose connection is over: the AC stands still, goes off the map after a while, and is not made again.
    static constexpr uint64_t kStands = 5000;
    static constexpr uint64_t kRefused = 60000;                 // ms of refusals in a row until an AC is not asked for any more on this map
    void lost(uint64_t id) {
        const std::scoped_lock all(whole);
        if (auto* a = find(id)) {
            a->puppet.follow({});
            const std::scoped_lock hold(lock);
            if (!a->out) a->since = clock();
            a->out = true;
            a->line = {};
        }
    }
    // The game may stop updating one AC for good while all the rest goes on: on 12-27 one of three stood still for minutes on
    // two PCs, a few seconds after the own AC had been put back from a fall. Whatever is asked of it counts for nothing then.
    // One that was not updated for so long, while its pilot is heard and is up, goes off the map and is made again.
    static constexpr unsigned kAsleep = 120;                    // updates of the own AC: a world that stands still is no reason
    static constexpr uint64_t kAsleepMs = 2000;                 // and so long at least, however fast the PC is
    static constexpr unsigned kRenewals = 8;                    // on one map
    // How one was found, for the log: its handle now and as it was made, and what the game goes by when it leaves an AC out.
    struct Asleep { uint64_t id{}; unsigned times{}; uint64_t handle{}, was{}; int32_t rate{}, every{}; uint8_t state{}, flags{}, fixed{}, marks{}; bool stands{}; };
    [[nodiscard]] std::optional<Asleep> asleep() {
        const std::scoped_lock hold(lock);
        if (slept.empty()) return {};
        const auto first = slept.front();
        slept.erase(slept.begin());
        return first;
    }
    // Every frame. `load` is another number after every load, `mission` the number of the mission.
    void step(bool playing, uint64_t load, int32_t mission) {
        const std::scoped_lock all(whole);
        if (load != map || mission != mission_.load(std::memory_order_relaxed)) { map = load; mission_.store(mission, std::memory_order_release); gone(); }
        const auto me = count ? mem::localPlayer(m) : 0;
        flown.store(me, std::memory_order_release);
        if (!count) return;
        self.store(playing ? me : 0, std::memory_order_release);
        if (!playing || !me) { since = 0; return; }
        if (!since) since = clock();
        if (!driven) make();
    }
    // From now on work() is called on the game's thread, inside the update of the own AC. Without it step() does it all.
    void onGameThread() noexcept { driven = true; }
    // The own requests of this update are complete there. They are noted there every time: the game may update an AC
    // that is far away less often, and a press must not wait for that.
    void work() {
        const std::scoped_lock all(whole);
        if (!driven) return;
        tap();
        if (since) make();
        fire();                                                // also in a menu or a film: a switch taken back lets go there too
    }
    // A packet that `id` sent, over a connection that proves it.
    bool hear(uint64_t id, std::span<const uint8_t> bytes) {
        auto* a = find(id);
        if (!a || a->out) return false;
        const std::scoped_lock hold(lock);
        if (!a->line.receive(bytes, clock())) return false;
        a->told.ms = clock();
        a->told.place = a->line.latest();
        return true;
    }
    // Every frame, what the news of that pilot say (MissionNews). `aloft`: it still flies this mission, and the last of them
    // came that many ms ago. A film stops its moments for longer than kGone, and it is with us all the same. `home`: it has
    // lost, given up or left.
    static constexpr uint64_t kWord = 5000;                     // ms, as lobby::kSilent
    void news(uint64_t id, std::optional<uint64_t> aloft, bool home) {
        auto* a = find(id);
        const std::scoped_lock hold(lock);
        if (!a || a->out) return;
        const auto now = clock();
        if (aloft && *aloft >= now) aloft.reset();
        if (aloft) a->told.still = std::max(a->told.still, now - *aloft);
        a->told.open = aloft && *aloft <= kWord;
        a->told.home = home;
    }
    // Who is in this mission with us: heard from it in the last seconds. A film or a menu of a friend is a silence, too.
    static constexpr uint64_t kGone = 20000;
    [[nodiscard]] bool here(uint64_t id) {
        const auto* a = find(id);
        const std::scoped_lock hold(lock);
        return a && fresh(*a);
    }
    [[nodiscard]] unsigned company() {
        const std::scoped_lock hold(lock);
        unsigned n = 0;
        for (size_t i = 0; i < count; ++i) n += fresh(mates[i]) || unmet(mates[i]);
        return n;
    }
    // Everybody who flies here, for the name and the AP (friend_tags.hpp). The AP is the newest one told. `chr` 0: no AC of
    // it stands on this PC, only `at` is known, on the map. `reboot`: how far the standby of a wreck is, 0 to 100; -1 for who is up.
    struct Sign { uint64_t id{}; uintptr_t chr{}; uint64_t handle{}; int32_t ap{}, full{}; bool down{}, silent{}; int reboot{-1}; std::array<float, 3> at{}; };
    [[nodiscard]] std::array<Sign, kOthers> signs() {
        std::array<Sign, kOthers> all{};
        const std::scoped_lock hold(lock);
        for (size_t i = 0; i < count; ++i) {
            const auto& a = mates[i];
            if (!fresh(a)) continue;
            const auto& p = *a.told.place;
            const bool here = a.chr && a.handle;
            const bool down = downed::down(p.ap, true);
            const auto& at = !here && a.shown && a.shown->mission == p.mission ? a.shown->at : p.at;   // smoother than the packets
            all[i] = {a.who.id, here ? a.chr : 0, here ? a.handle : 0, p.ap, p.full, down, !audible(a), down && p.standby <= 100 ? p.standby : -1, at};
        }
        return all;
    }
    // The switch of that pilot (allylock::Word). Nothing while the pilot is not heard in this mission.
    [[nodiscard]] std::optional<uint32_t> ally(uint64_t id) {
        const auto* a = find(id);
        const std::scoped_lock hold(lock);
        return a && audible(*a) ? std::optional(a->told.place->ally) : std::nullopt;
    }
    // Hits between this pilot and that one count, and the lock follows the switch.
    [[nodiscard]] bool armed(uint64_t id) const { const auto* a = find(id); return a && a->apart; }
    // Missiles that were taken off their target since the program runs.
    [[nodiscard]] unsigned cut() const noexcept { return stopped.load(std::memory_order_relaxed); }
    // Of these, who could help the own AC. The distance is to the place on the friend's PC: both see the wreck there.
    [[nodiscard]] coopdown::Friends friends() {
        const auto at = onMap(mem::localPlayer(m));
        coopdown::Friends f;
        const std::scoped_lock hold(lock);
        for (size_t i = 0; i < count; ++i) {
            const auto& a = mates[i];
            if (unmet(a)) { ++f.up; continue; }
            if (!fresh(a) || a.told.home || (downed::down(a.told.place->ap, true) && !unseen(a))) continue;
            ++f.up;
            const auto& p = a.told.place->at;
            if (!at || clock() - a.told.ms > 1000) continue;
            const auto d = float(std::hypot(at->x - p[0], at->y - p[1], at->z - p[2]));
            if (std::isfinite(d) && (!f.nearest || d < f.nearest->distance)) f.nearest = {a.who.id, d};
        }
        return f;
    }
    // The next packet for every other pilot, when it is time for one.
    [[nodiscard]] std::optional<std::vector<uint8_t>> packet() {
        const auto me = self.load(std::memory_order_acquire);
        auto now = me && count ? place(me) : std::nullopt;
        if (!now || !steady.step({now->at[0], now->at[1], now->at[2]}, coopplace::moves(m))) return {};
        if (allies) now->ally = allylock::Word::of(allies->view());
        now->standby = downed::down(now->ap, true) ? standby.load(std::memory_order_relaxed) : uint8_t(255);
        const std::scoped_lock hold(lock);
        now->aim = carried.aim;
        now->rounds = carried.rounds;
        now->strain = carried.strain;
        now->stance = carried.stance;
        now->hands = carried.hands;
        now->counts = carried.counts;
        return record.packet(*now);
    }
    // How far the reboot standby of the own wreck is, 0 to 1 (coopdown::Rescue). The friends beside it see it, too.
    void waits(float progress) noexcept { standby.store(uint8_t(std::isfinite(progress) ? std::clamp(progress, 0.f, 1.f) * 100 : 0), std::memory_order_relaxed); }
    // The own traced arms, asked for once per packet. Set it before the first step().
    void traces(std::function<Arms()> f) { ownArms = std::move(f); }
    // The game finishes the pose of some AC (arms::others()): the traced arms of a pilot go in, if it is one of ours.
    template<class SyncLocal> void pose(uintptr_t models, uintptr_t holder, int64_t now, SyncLocal sync) noexcept {
        for (auto& a : mates) if (a.arms.pose(m, models, holder, now, sync)) return;
    }
    // What the arms of that pilot's AC show here.
    [[nodiscard]] std::optional<arms::Seen> traced(uint64_t id) { auto* a = find(id); return a && a->chr ? std::optional(a->arms.look()) : std::nullopt; }
    [[nodiscard]] uintptr_t character(uint64_t id) const { const auto* a = find(id); return a ? a->chr : 0; }
    // None: no colours were told yet. Refused: they name something this game does not have, or the AC does not take them.
    enum class Coat { None, New, Worn, Refused };
    [[nodiscard]] Coat painted(uint64_t id) {
        const auto* a = find(id);
        const std::scoped_lock hold(lock);
        return a ? a->painted : Coat::None;
    }
    [[nodiscard]] bool failed(uint64_t id) const { const auto* a = find(id); return a && a->failed; }
    // Off: the ACs only follow the requests of their pilots. For a check of how far that goes.
    void steers(bool on) noexcept { steering.store(on, std::memory_order_release); }
    // Off: the boost request goes out as the controller wrote it, not as the boost part took it. For a check.
    void holdsBoost(bool on) noexcept { holding.store(on, std::memory_order_release); }
    // What puts another weapon of its weapon bay into the hand of an AC here that has missed it. Null: nothing does.
    void swaps(coopstores::BayFix::Step f) noexcept { swap.store(f, std::memory_order_release); }
    // What begins the game's own reaction to a full strain gauge on the AC of a pilot who is thrown. Null: nothing does.
    void staggers(Stun::Begin f) noexcept { stagger.store(f, std::memory_order_release); }
    // How often that was asked for and taken.
    [[nodiscard]] unsigned staggered() const noexcept { return staggerCount.load(std::memory_order_relaxed); }
    // How often, and the marks of the last one: before it * 256 + after it (coopstores::BayFix::Mark).
    [[nodiscard]] std::pair<unsigned, unsigned> swapped() const noexcept { return {swapCount.load(std::memory_order_acquire), swapMark.load(std::memory_order_relaxed)}; }
    // Metres between the AC here and where its owner has it.
    [[nodiscard]] std::optional<float> drift(uint64_t id) {
        auto* a = find(id);
        const auto is = a && a->chr ? onMap(a->chr) : std::nullopt;
        const auto should = is ? where(*a) : std::nullopt;
        if (!should) return {};
        return std::hypot(is->x - should->x, is->y - should->y, is->z - should->z);
    }
    // For the log (coop_record.hpp): what is known of that pilot, and why no AC stands here. Every place is one on the map.
    //   here       the AC is there                    left       out of the squad; an AC that still stands goes soon
    //   unheard    no packet of the pilot yet         elsewhere  it says that it is in another mission
    //   silent     nothing for 20 s                   idle       the own pilot has no control yet, or not any more
    //   waits      the first seconds, or another AC comes first
    //   close      too near to the own AC to be made (kTouch)
    //   coming     asked for                          busy       the game's maker of characters is not free
    //   failed     not asked for any more on this map
    enum class Stage { here, left, unheard, elsewhere, silent, idle, waits, close, coming, busy, failed };
    [[nodiscard]] static const char* name(Stage s) noexcept {
        static constexpr const char* names[]{"here", "left", "unheard", "elsewhere", "silent", "idle", "waits", "close", "coming", "busy", "failed"};
        return names[size_t(s)];
    }
    struct Report {
        Stage stage{};
        int32_t mission{};                                      // what the pilot says; 0: nothing yet
        int64_t quiet{-1};                                      // ms since the last packet
        std::optional<double> lag;
        double behind{};                                        // ms that are kept back for an even movement
        Playback::Count count;
        std::optional<mem::Vec3> told, here;                    // where its newest packet has it; where the AC stands
        int32_t ap{};
        uint32_t unplaced{};                                    // updates in which it could not be put where it belongs
    };
    [[nodiscard]] std::optional<Report> report(uint64_t id) {
        const std::scoped_lock all(whole);
        const auto* a = find(id);
        if (!a) return {};
        const auto at = a->chr ? onMap(a->chr) : std::nullopt;
        const auto now = clock();
        const std::scoped_lock hold(lock);
        Report r;
        r.here = at;
        r.lag = a->line.lag();
        r.behind = a->line.delay();
        r.count = a->line.count();
        r.unplaced = a->unplaced;
        const auto& t = a->told;
        if (t.place) {
            r.mission = t.place->mission;
            r.quiet = int64_t(now - t.ms);
            r.told = mem::Vec3{t.place->at[0], t.place->at[1], t.place->at[2]};
            r.ap = t.place->ap;
        }
        r.stage = a->out ? Stage::left : a->chr ? Stage::here : a->failed ? Stage::failed : !t.place ? Stage::unheard :
                  t.place->mission != mission_.load(std::memory_order_acquire) ? Stage::elsewhere : now - std::max(t.ms, t.still) >= kGone ? Stage::silent :
                  !since ? Stage::idle : a == coming ? Stage::coming : a->refused && now - a->refused <= 1000 ? Stage::busy : a->close ? Stage::close : Stage::waits;
        return r;
    }
    // The own place, as the friends are told it.
    [[nodiscard]] std::optional<mem::Vec3> own() const { const auto me = flown.load(std::memory_order_acquire); return me ? onMap(me) : std::nullopt; }
    // The same for the heading, in radians.
    [[nodiscard]] std::optional<float> turned(uint64_t id) {
        auto* a = find(id);
        const auto is = a && a->chr ? coopplace::heading(m, a->chr) : std::nullopt;
        const std::scoped_lock hold(lock);
        return is && a->shown ? std::optional(std::remainder(a->shown->yaw - *is, 6.2831853f)) : std::nullopt;
    }
private:
    struct Mate {
        Pilot who;
        Puppet puppet;
        Playback line;
        std::optional<Place> shown;                             // of the last update
        struct Told { uint64_t ms{}; std::optional<Place> place; uint64_t still{}; bool open{}, home{}; } told;  // the newest packet; from `still` on: news()
        coopdown::PartnerDown down;                             // the game's thread only
        PartnerArms arms;
        coopfire::Shell shell;
        Stance stance;                                          // the game's thread only
        Stun stun;                                              // the game's thread only
        bool apart{};                                           // it has its own team number, and the shell
        uint8_t team{};                                         // the number the game gave it, while `apart`
        uint64_t handle{};
        coopstores::BayFix bay;                                 // the game's thread only
        Sight sight;                                            // the game's thread only
        RoundsKeeper rounds;                                    // these two: the game's thread only
        Found foe;
        uint64_t steered{};
        uint32_t unplaced{};                                    // Report
        uintptr_t chr{};
        uint64_t since{};                                       // when the pilot left
        std::optional<Paint> coat;
        Coat painted{};
        uint64_t brush{};                                       // the time of the next look at the colours
        uint64_t refused{}, refusals{};                         // the last time that no AC could be asked for, the first of these in a row
        bool failed{}, out{}, close{};                          // close: Stage::close
        std::atomic<unsigned> idle{};                           // updates of the own AC since the last one of this AC: kAsleep
        uint64_t idleFrom{};
        unsigned renewed{};
    };
    const mem::Memory& m;
    const Puppet::Reset reset;
    const Clock clock;
    const Spawn spawn;
    std::mutex whole;                                           // everything else, see the top
    std::mutex lock;                                            // who, line, told, shown, coat, painted, record
    std::array<Mate, kOthers> mates;
    std::vector<Asleep> slept;                                  // behind `lock`
    size_t count{};
    Recorder record;
    Arrival arrival;
    Mate* coming{};
    Mate* leaving{};
    std::atomic<uintptr_t> self{};                              // the own AC while the pilot has control, else 0
    std::atomic<uintptr_t> flown{};                             // the own AC
    std::atomic<int32_t> mission_{};
    uint64_t map{}, since{};
    std::atomic<bool> driven{};
    std::function<Arms()> ownArms;
    std::atomic<bool> steering{true};
    std::atomic<bool> holding{true};
    uint64_t mine{};
    allylock::Board* allies{};
    coopfire::Shell::Hit shows{};
    const mem::Memory* sides{};                                 // the tables of the teams, for coopfire::Teams alone
    coopfire::Teams teams;
    Found locked;                                               // the enemy the own AC has locked
    struct Carried { Aim aim; Rounds rounds; Strain strain; uint8_t stance{}; std::array<uint8_t, 2> hands{255, 255}; uint8_t counts{255}; } carried;  // of the own AC in its last update, behind `lock`
    std::atomic<unsigned> stopped{};
    std::atomic<uint8_t> standby{};
    std::atomic<coopstores::BayFix::Step> swap{};
    std::atomic<Stun::Begin> stagger{};
    std::atomic<unsigned> staggerCount{};
    std::atomic<unsigned> swapCount{}, swapMark{};
    // All of a squad begin a mission at one spot. Two ACs in one place push each other away, and a friend's is held where its
    // owner has it: the own one would slide off, with the friend's around its cockpit. So that one is made once they are apart.
    // Only of two who are up: who lies there does not go away by himself, and helping is something to be seen, by both.
    // Two bodies with medium legs touch at up to 7.8 m (12-25). Metres.
    static constexpr float kTouch = 9;
    static constexpr uint64_t kDeaf = 1000;                     // ms without a packet until the switch of a pilot counts as off

    const Mate* find(uint64_t id) const {
        for (size_t i = 0; i < count; ++i) if (mates[i].who.id == id) return &mates[i];
        return nullptr;
    }
    Mate* find(uint64_t id) { return const_cast<Mate*>(std::as_const(*this).find(id)); }
    bool fresh(const Mate& a) const {
        return !a.out && a.told.place && a.told.place->mission == mission_.load(std::memory_order_acquire) && clock() - std::max(a.told.ms, a.told.still) < kGone;
    }
    bool audible(const Mate& a) const { return fresh(a) && clock() - a.told.ms <= kDeaf; }
    // In a film: its news go on, its moments do not. It may have been started again meanwhile, so nobody is given up for it.
    bool unseen(const Mate& a) const { return a.told.open && clock() - a.told.ms > kDeaf; }
    // It was in a film already when this PC came into the mission: its news say that it flies here, and not one moment of it has come.
    bool unmet(const Mate& a) const {
        return !a.out && a.told.open && !a.told.home && !(a.told.place && a.told.place->mission == mission_.load(std::memory_order_acquire));
    }
    bool running() const { return std::any_of(mates.begin(), mates.end(), [](const Mate& a) { return a.puppet.attached(); }); }
    // The ACs of the others, one after the other. In play, with `whole` held.
    void make() {
        const auto nowMs = clock();
        // Without a puppet nobody records for us. Requests of one update may be missed then.
        if (!driven && !running()) tap();
        // What a pilot does before the AC is there is over when it comes.
        for (size_t i = 0; i < count; ++i) if (!mates[i].chr) (void)where(mates[i]);
        for (size_t i = 0; i < count; ++i) if (leaving != &mates[i]) colour(mates[i]);
        for (size_t i = 0; i < count; ++i) if (const auto& a = mates[i]; a.chr && a.puppet.attached() && a.handle && handleOf(m, a.chr) == a.handle) everyFrame(m, a.chr);
        for (size_t i = 0; i < count; ++i) rest(mates[i], nowMs);
        if (leaving) {
            (void)arrival.poll(m, nowMs);
            if (arrival.state() == Arrival::State::Removing) return;
            without(*std::exchange(leaving, nullptr));          // or the game did not take it: it stands there, nobody's
            return;
        }
        if (coming) {
            if (const auto chr = arrival.poll(m, nowMs)) {
                coming->chr = coming->puppet.attach(m, chr, reset) ? chr : 0;
                coming->failed = !coming->chr;
                if (coming->chr) arm(*coming);
                if (coming->chr && !coming->out) coming->puppet.follow([this, a = coming] { return act(*a); });
                coming = nullptr;
            } else if (arrival.state() == Arrival::State::Failed) { coming->failed = true; coming = nullptr; }
            return;
        }
        if (arrival.state() == Arrival::State::Failed) {        // no more on this map; the game may still be busy with it
            (void)arrival.poll(m, nowMs);
            for (size_t i = 0; i < count; ++i) if (!mates[i].chr) mates[i].failed = true;
            return;
        }
        if (nowMs - since < 3000) return;
        for (size_t i = 0; i < count; ++i) {
            auto& a = mates[i];
            const bool still = !a.out && a.idle.load(std::memory_order_relaxed) >= kAsleep && nowMs - a.idleFrom >= kAsleepMs && a.renewed < kRenewals;
            if (!a.chr || !(still || (a.out && nowMs - a.since >= kStands))) continue;
            const auto how = still ? look(a) : Asleep{};
            const bool there = !still || how.stands;
            if (there && !arrival.remove(m, a.chr, nowMs)) continue;
            if (still) {
                ++a.renewed;
                const std::scoped_lock hold(lock);
                if (slept.size() < 16) slept.push_back(how);
                a.handle = 0;                                   // nobody looks for it any more: signs(), fire()
            }
            if (!there) {                                       // the game has taken it away by itself: nothing in it is ours any more
                a.puppet.forget(); a.sight.forget(); a.stance.forget();
                without(a);
                return;
            }
            a.puppet.release(m);                                // before the game's next look at it
            (void)a.stance.step(m, a.chr, {});
            (void)a.sight.step(m, a.chr, {});
            // The own team again, or the hits of its last moments would count here. Without that it keeps the shell.
            if (!a.apart || mem::put(m, a.chr + coopfoes::off::Chr_Team, a.team)) a.shell.release(m);
            a.arms.forget();
            leaving = &a;
            return;
        }
        for (size_t i = 0; i < count; ++i) {
            auto& a = mates[i];
            if (a.chr || a.failed || a.out) continue;
            auto at = where(a);
            if (!at) continue;                                  // not in this mission, or not yet
            const auto me = own();
            const auto armour = revive::read(m, flown.load(std::memory_order_acquire));
            const bool lies = downed::down(a.shown->ap, true) || (armour && downed::down(armour->now, true));
            a.close = me && !lies && std::hypot(at->x - me->x, at->y - me->y, at->z - me->z) < kTouch;
            if (a.close) continue;
            at->y += 1.f;
            if (arrival.begin(m, a.who.parts, coopplace::Origin(m).here(*at), nowMs)) coming = &a;
            else {                                              // the creator may be busy with the enemies, one after the other
                if (!a.refused || nowMs - a.refused > 1000) a.refusals = nowMs;
                a.refused = nowMs;
                a.failed = nowMs - a.refusals > kRefused;
            }
            return;
        }
    }
    // The AC of that pilot is off the map, and the map stays. Another one of it may come.
    void without(Mate& a) {
        a.arms.forget(); a.shell.forget(); a.stun.forget(); a.bay.forget();   // the shell: it may have been kept
        a.rounds = {};
        a.foe = {};
        a.idle = 0;
        const std::scoped_lock hold(lock);
        a.chr = 0;
        a.shown.reset();
        a.down = {};
        a.steered = a.handle = a.brush = 0;
        a.apart = false;
        if (a.painted != Coat::None) a.painted = Coat::New;
    }
    // Once per update of the own AC; act() begins it anew. Who lies there may be left alone by the game.
    void rest(Mate& a, uint64_t nowMs) {
        bool counts = a.chr && a.puppet.attached();
        if (counts) {
            const std::scoped_lock hold(lock);
            counts = audible(a) && !downed::down(a.told.place->ap, true);
        }
        if (!counts) a.idle = 0;
        else if (!a.idle.fetch_add(1, std::memory_order_relaxed)) a.idleFrom = nowMs;
    }
    [[nodiscard]] Asleep look(const Mate& a) const {
        const auto place = mem::ptr(m, a.chr + coopfoes::off::Chr_Place);
        return {a.who.id, a.renewed + 1, handleOf(m, a.chr), a.handle, mem::getOr(m, a.chr + off::Chr_Rate, int32_t{-9}), mem::getOr(m, a.chr + off::Chr_EveryUpdate, int32_t{-9}),
                place ? mem::getOr(m, place + coopfoes::off::Place_State, uint8_t{255}) : uint8_t{255}, place ? mem::getOr(m, place + coopfoes::off::Place_Flags, uint8_t{255}) : uint8_t{255},
                mem::getOr(m, a.chr + off::Chr_Fixed, uint8_t{255}), mem::getOr(m, a.chr + off::Chr_Marks, uint8_t{255}), Arrival::stands(m, a.chr)};
    }
    // The game paints a new AC itself, some time while its parts are loaded: looked after often until then.
    void colour(Mate& a) {
        const auto chr = a.chr ? a.chr : &a == coming ? arrival.settling() : 0;
        const auto nowMs = clock();
        if (!chr || nowMs < a.brush) return;
        a.brush = nowMs + (a.chr ? 500 : 50);
        std::optional<Paint> coat;
        Coat was{};
        {
            const std::scoped_lock hold(lock);
            coat = a.coat;
            was = a.painted;
        }
        if (!coat || was == Coat::Refused) return;
        const bool worn = (was == Coat::Worn || coat->known(m)) && coat->put(m, chr);
        const std::scoped_lock hold(lock);
        if (a.coat == coat) a.painted = worn ? Coat::Worn : a.chr ? Coat::Refused : Coat::New;  // not yet is not never
    }
    // The map is gone, and every character of it.
    void gone() {
        arrival.reset(m);
        coming = leaving = nullptr;
        self.store(0, std::memory_order_release);
        flown.store(0, std::memory_order_release);
        since = 0;
        for (auto& a : mates) { a.puppet.forget(); a.arms.forget(); a.shell.forget(); a.sight.forget(); a.stance.forget(); a.stun.forget(); a.bay.forget(); a.rounds = {}; a.foe = {}; a.idle = 0; a.renewed = 0; }
        locked = {};
        if (allies) { allies->friends({}); allies->locked(false); }
        const std::scoped_lock hold(lock);
        carried = {};
        for (auto& a : mates) { a.apart = false; a.handle = 0; }
        for (auto& a : mates) { a.chr = 0; a.refused = 0; a.failed = false; a.shown.reset(); a.down = {}; a.steered = a.brush = 0; if (a.painted != Coat::None) a.painted = Coat::New; }
        record.clear();
    }
    // The own requests of this update.
    void tap() {
        const auto me = self.load(std::memory_order_acquire);
        auto i = me ? intent(m, me) : std::nullopt;
        if (!i) return;
        // The other PCs take the boost request as "on while it is there" (coop_partner_posture.hpp).
        if (holding.load(std::memory_order_acquire)) carryBoost(*i, boostOn(m, me));
        // As the last update of the game has left them.
        auto aim = aimOf(m, me, [this](uint64_t handle) {
            if (driven) for (size_t k = 0; k < count; ++k) if (mates[k].handle == handle) return std::pair(mates[k].who.id, mates[k].chr);
            return std::pair(uint64_t{}, uintptr_t{});
        }, locked, clock());
        const auto fixed = Stance::ownFixed(m, me);
        const auto held = coopstores::hands(m, me);
        const auto counts = outgoingSight(m, me, aim);
        const Carried now{aim.value_or(Aim{}), Rounds::of(m, me), Strain::of(m, me), uint8_t(fixed ? *fixed ? 2 : 1 : 0),
                          held ? held->slot : std::array<uint8_t, 2>{255, 255}, counts};
        const std::scoped_lock hold(lock);
        carried = now;
        record.add(uint32_t(clock()), *i);
    }
    // An AC that has just come: a team of its own, and no hit in this world counts for it. Both or none.
    void arm(Mate& a) {
        const auto handle = handleOf(m, a.chr);
        const bool apart = driven && allies && shows && sides && teams.install(*sides) && a.shell.attach(m, a.chr, shows);
        const bool alone = apart && mem::get(m, a.chr + coopfoes::off::Chr_Team, a.team) &&
                           mem::put(m, a.chr + coopfoes::off::Chr_Team, coopfire::Teams::of(size_t(&a - mates.data())));
        if (apart && !alone) a.shell.release(m);
        const std::scoped_lock hold(lock);
        a.handle = handle;
        a.apart = alone;
    }
    // Once per update of the own AC: who may lock whom, after the switches. Taken back, everything lets go at once.
    void fire() {
        const auto me = flown.load(std::memory_order_acquire);
        if (!allies || !me) return;
        const bool on = allies->on();
        const auto own = handleOf(m, me);
        std::array<uint64_t, kOthers> handles{};
        std::array<bool, kOthers> may{}, theirs{}, apart{};
        {
            const std::scoped_lock hold(lock);
            for (size_t i = 0; i < count; ++i) {
                const auto& a = mates[i];
                if (!a.chr || !a.handle) continue;
                handles[i] = a.handle;
                apart[i] = a.apart;
                const bool up = a.apart && a.told.place && !downed::down(a.told.place->ap, true);  // nobody locks a wreck
                may[i] = on && up && fresh(a);
                theirs[i] = up && audible(a) && allylock::Word::from(a.told.place->ally).on;
            }
        }
        const auto among = [&](uint64_t handle) { return !handle ? kOthers : size_t(std::find(handles.begin(), handles.end(), handle) - handles.begin()); };
        for (size_t i = 0; i < kOthers; ++i) if (apart[i]) {
            teams.open(*sides, i, may[i], theirs[i]);
            if (!may[i]) (void)coopfire::unlock(m, me, handles[i]);
        }
        const auto target = mem::lockTarget(m, me).value_or(0);
        allies->friends(handles);
        allies->locked(target && among(target) < kOthers);
        if (std::none_of(apart.begin(), apart.end(), [](bool b) { return b; })) return;
        stopped.fetch_add(coopfire::cutSeekers(m, [&](uint64_t owner, uint64_t at) {
            const auto t = among(at), o = among(owner);
            if (t == kOthers && at != own) return true;         // at somebody who is no pilot
            if (owner == own) return t == kOthers || may[t];
            return o == kOthers || theirs[o];
        }), std::memory_order_relaxed);
    }
    // What another pilot has locked, in this world.
    [[nodiscard]] Target targetOf(Mate& a, const Place& p) {
        if (p.aim.at == Aim::At::Thing) return {a.foe.get(m, p.aim.who, clock()), true};
        if (p.aim.at != Aim::At::Pilot || p.aim.who == a.who.id) return {};
        const bool may = a.apart && allylock::Word::from(p.ally).on;
        if (p.aim.who == mine) return {self.load(std::memory_order_acquire), may};
        for (size_t i = 0; i < count; ++i) if (mates[i].who.id == p.aim.who) return {mates[i].chr, may};
        return {};
    }
    // One update of another pilot's AC, on the game's thread.
    Intent act(Mate& a) {
        a.idle.store(0, std::memory_order_relaxed);
        Playback::Shown s;
        bool wreck = false;                                     // nothing is heard of a pilot who was shot down
        {
            const std::scoped_lock hold(lock);
            s = a.line.step(clock());
            if (s.place && s.place->mission != mission_.load(std::memory_order_acquire)) s = {};
            if (s.place) a.shown = s.place;
            else wreck = lies(s.place, a.shown, mission_.load(std::memory_order_acquire));
        }
        if (s.place) {
            downed::Bursts bursts;
            (void)a.down.step(m, a.chr, {s.place->ap, wrecked(*s.place), coopdown::attacks(s.intent)}, body(a.chr), double(clock()) / 1000, bursts);
            const bool isDown = a.down.lies();                  // and a moment longer than its owner says: Rest
            // The game makes them, and nothing of ours is held then.
            if (bursts.count) a.puppet.afterwards([this, bursts] { for (const auto& b : bursts) (void)spawn(m, b); });
            if (steering.load(std::memory_order_acquire)) steer(a, *s.place, !isDown, s.relocated);
            if (isDown) aimAtNothing(m, a.chr);
            else (void)aimAt(m, a.chr, s.place->aim, targetOf(a, *s.place));
            (void)a.sight.step(m, a.chr, isDown || s.place->counts > 1 ? std::nullopt : std::optional(s.place->counts == 1));
            (void)a.stance.step(m, a.chr, isDown || !s.place->stance ? std::nullopt : std::optional(s.place->stance == 2));  // after the target
            if (isDown) a.bay.forget();
            else if (a.bay.step(m, a.chr, {s.place->hands}, swap.load(std::memory_order_acquire))) {
                swapMark.store(a.bay.mark().before * 256u + a.bay.mark().after, std::memory_order_relaxed);
                swapCount.fetch_add(1, std::memory_order_release);
            }
            (void)a.rounds.step(m, a.chr, s.place->rounds, clock());
            if (a.apart) {                                      // thrown there: the game's own reaction here (coop_partner_stun.hpp)
                const auto before = a.stun.begun;
                a.stun.step(m, a.chr, handleOf(m, a.chr), s.place->strain, !isDown, s.place->yaw, stagger.load(std::memory_order_acquire), clock()).put(m, a.chr);
                if (a.stun.begun != before) staggerCount.fetch_add(1, std::memory_order_relaxed);
            }
        } else {
            (void)a.sight.step(m, a.chr, {});
            a.steered = 0;
            aimAtNothing(m, a.chr);
            (void)a.stance.step(m, a.chr, {});
            a.stun.silent();
            if (wreck) {                                        // the pose is asked for again, and the smoke goes on
                downed::Bursts bursts;
                (void)a.down.step(m, a.chr, {1, true}, body(a.chr), double(clock()) / 1000, bursts);
                if (bursts.count) a.puppet.afterwards([this, bursts] { for (const auto& b : bursts) (void)spawn(m, b); });
            }
        }
        // A wreck, a film or a pilot who is not heard: back to the game's own animation.
        a.arms.show(a.chr, s.place && !a.down.lies() ? s.place->arms : Arms{}, armsClock());
        return self.load(std::memory_order_acquire) && !a.down.lies() ? allowed(s.intent, s.place) : Intent{};  // a film or the pause menu
    }
    // In the update of this AC, before the game moves it: a part of the way to where its owner had it at the moment
    // that is shown. All of the way after a jump. The heading is the owner's as well: by itself the AC would turn to
    // where it walks, while its owner's keeps facing the aim (ac6_strafe.hpp).
    void steer(Mate& a, const Place& want, bool up, bool relocated) {
        constexpr float kReset = 100;                          // m: a different part of the map, including after silence
        const auto now = clock();
        const auto dt = a.steered ? float(std::min<uint64_t>(now - a.steered, 100)) : 0.f;
        a.steered = now;
        if (up) (void)coopplace::face(m, a.chr, want.yaw);
        const auto is = onMap(a.chr);
        if (!is || coopplace::moves(m)) return;
        const mem::Vec3 off{want.at[0] - is->x, want.at[1] - is->y, want.at[2] - is->z};
        const float away = std::hypot(off.x, off.y, off.z);
        if (!std::isfinite(away) || away < .02f) return;
        const bool jump = away > kReset || (away > Playback::kWarp && (relocated || !up));
        const float k = jump ? 1.f : coopplace::flightCorrection(away, dt);
        if (!(k > 0)) return;
        if (coopplace::shift(m, a.chr, {off.x * k, off.y * k, off.z * k}, jump)) return;
        const std::scoped_lock hold(lock);
        ++a.unplaced;
    }
    // The clock of the pose hook (arms::clockNow).
    [[nodiscard]] static int64_t armsClock() { return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
    [[nodiscard]] std::optional<mem::Vec3> position(uintptr_t chr) const {
        mem::Vec3 p{};
        const auto body = mem::module(m, chr, mem::off::Mod_Physics);
        if (!body || !mem::get(m, body + mem::off::Phys_Position, p) || !std::isfinite(p.x + p.y + p.z)) return {};
        return p;
    }
    // The same for every PC and for the whole mission, as `at` of a packet (coop_origin.hpp). position() is where the game has it.
    [[nodiscard]] std::optional<mem::Vec3> onMap(uintptr_t chr) const {
        const coopplace::Origin origin(m);
        const auto p = position(chr);
        return p ? std::optional(origin.map(*p)) : std::nullopt;
    }
    coopplace::Steady steady;                                  // packet() may be called beside the game's thread
    // Where its smoke and sparks come from. The bones of another AC are not read.
    [[nodiscard]] downed::Body body(uintptr_t chr) const {
        const auto p = position(chr);
        return p ? downed::Body::around(*p) : downed::Body{{NAN, NAN, NAN}, {}, {}, {}};
    }
    // On the map.
    [[nodiscard]] std::optional<mem::Vec3> where(Mate& a) {
        const std::scoped_lock hold(lock);
        if (!a.chr) a.shown = a.line.step(clock()).place;       // before the AC is there nobody else asks
        if (!a.shown || a.shown->mission != mission_.load(std::memory_order_acquire)) return {};
        return mem::Vec3{a.shown->at[0], a.shown->at[1], a.shown->at[2]};
    }
    [[nodiscard]] std::optional<Place> place(uintptr_t me) const {
        const auto at = onMap(me);
        const auto body = mem::module(m, me, mem::off::Mod_Physics);
        const auto ap = revive::read(m, me);
        std::array<float, 4> q{};
        if (!at || !ap || !mem::get(m, body + mem::off::Phys_Orientation, q)) return {};
        const Place p{{at->x, at->y, at->z}, 2 * std::atan2(q[1], q[3]), std::clamp(ap->now, 0, std::max(ap->max, 0)), ap->max, mission_.load(std::memory_order_acquire), ownArms ? ownArms() : Arms{}};
        return p.sane() ? std::optional(p) : std::nullopt;
    }
};

// The squad of the garage (steamsquad::SteamSquad) in the air. Every load takes the members and their parts anew. Who
// joins during a mission gets an AC as soon as the parts are known, who leaves stands still at once.
template<class Squad> class Flight {
public:
    static constexpr int32_t kGarage = 9001;
    Flight(Squad& squad, Squadron& acs) : squad(squad), acs(acs) {
        squad.moved = [this](uint64_t id, std::span<const uint8_t> bytes) { (void)this->acs.hear(id, bytes); };
    }
    ~Flight() { squad.moved = nullptr; }
    Flight(const Flight&) = delete;
    Flight& operator=(const Flight&) = delete;
    // Every frame, after the squad's own tick. `load` is another number after every load.
    void step(bool playing, uint64_t load, int32_t mission) {
        const bool out = mission > 0 && mission != kGarage;
        const auto all = squad.others();
        if (load != map || out != flying) {
            map = load;
            flying = out;
            pilots.clear();
            acs.end();
        }
        std::erase_if(pilots, [&](const Squadron::Pilot& p) {
            if (std::find(all.begin(), all.end(), p.id) != all.end()) return false;
            acs.lost(p.id);
            return true;
        });
        if (out) for (const auto id : all) {
            if (std::any_of(pilots.begin(), pilots.end(), [&](const auto& p) { return p.id == id; })) continue;
            if (const auto p = squad.parts(id); p && acs.join({id, *p})) pilots.push_back({id, *p});
        }
        for (const auto& p : pilots) if (const auto coat = squad.paint(p.id)) acs.paint(p.id, *coat);
        acs.step(playing && out, load, mission);
        if (pilots.empty()) return;
        if (const auto bytes = acs.packet()) for (const auto& p : pilots) (void)squad.toss(p.id, *bytes);
    }
    [[nodiscard]] const std::vector<Squadron::Pilot>& flyingWith() const noexcept { return pilots; }
private:
    Squad& squad;
    Squadron& acs;
    std::vector<Squadron::Pilot> pilots;
    uint64_t map{};
    bool flying{};
};

// One PC: a pilot whose packets are the own ones, a moment later and some metres aside. Everything but Steam is on
// the way: Recorder, packet, Playback, the AC with its parts, AP.
class Echo {
public:
    static constexpr uint64_t kPilot = 1, kLater = 80, kSelf = 2;
    static constexpr std::array<float, 2> kBeside{-12, -8};     // further than Squadron::kTouch: it goes where the own AC goes, and would push it on for ever
    static constexpr float kHelps = 9.3f;                       // when that one lies there it comes this near: inside RebootStandby::radius, outside kTouch
    Echo(const mem::Memory& memory, Puppet::Reset reset, Squadron::Clock clock, Squadron::Spawn spawn) : m(memory), clock(clock), squadron(memory, reset, clock, spawn) {}
    // Instead of beside the own AC: so many metres in front of it, the way its weapons point when it starts. 0: beside it.
    float ahead{};
    bool holds{};                     // it stays where it is; else it goes on to where the weapons point
    // That pilot is shot down for a while, whatever the own AC does. AC6VR_COOP_WRECK=<s>,<s>.
    WreckWindow wreck;
    // That pilot has the weapon of the right shoulder in its hand for a while. AC6VR_COOP_SWAP=<s>,<s>.
    WreckWindow swap;
    // For that its right shoulder has to hold what a hand can hold: the weapon of its right arm once more.
    bool bay{};
    // That pilot tells of a full strain gauge for a while, whatever the own AC does. AC6VR_COOP_STUNNED=<s>,<s>.
    WreckWindow stun;
    void step(bool playing, uint64_t load, int32_t mission) {
        // For every map, before its AC is asked for: on the title screen the save is not read yet, and the parts are those of
        // a new one.
        if (!on || (playing && dressed != load)) {
            auto parts = Parts::own(m);
            if (parts && bay && parts->id[Parts::RightArm] > 0) parts->id[Parts::RightShoulder] = parts->id[Parts::RightArm];
            const std::array<Squadron::Pilot, 1> pilot{{{kPilot, parts.value_or(Parts{})}}};
            if (!parts || !(on = squadron.begin(pilot))) return;
            if (playing) dressed = load;
        }
        if (const auto coat = Paint::own(m)) squadron.paint(kPilot, *coat);
        squadron.step(playing, load, mission);
        const auto now = clock();
        if (const auto bytes = squadron.packet()) if (auto p = motion::decode(*bytes)) {
            if (!aside || (ahead > 0 && !holds)) {
                const auto& to = p->place.aim.at == Aim::At::Ahead ? p->place.aim.point : p->place.aim.apart;
                const float d = std::hypot(to[0], to[2]);
                const bool points = ahead > 0 && p->place.aim.at != Aim::At::Pilot && d > 1;
                if (points || ahead <= 0) aside = points ? std::array<float, 2>{to[0] / d * ahead, to[2] / d * ahead} : kBeside;
            }
            auto off = aside.value_or(kBeside);
            if (downed::down(p->place.ap, true)) if (const float d = std::hypot(off[0], off[1]); d > kHelps) for (auto& v : off) v *= kHelps / d;
            p->place.at[0] += off[0];
            p->place.at[2] += off[1];
            if (downed::down(p->place.ap, true)) p->place.ap = p->place.full;  // a friend who is up when the own AC is not
            p->place.standby = 255;
            if (wreck.at(partner() != 0, now)) {
                p->place.ap = 1;
                p->place.standby = uint8_t(std::min<uint64_t>((now - *wreck.came - wreck.ms[0]) / 100, 100));
            }
            if (swap.at(partner() != 0, now)) if (const auto b = coopstores::bay(m, mem::localPlayer(m))) p->place.hands[0] = b->slot[2];
            if (stun.at(partner() != 0, now)) p->place.strain.full = 1;
            if (const auto t = since(now)) {
                const auto n = nudgeAt(*t);
                p->place.at[0] += n.aside;
                p->place.yaw = std::remainder(p->place.yaw + n.turn, 6.2831853f);
            }
            if (p->place.aim.at == Aim::At::Pilot) p->place.aim.who = kSelf;  // I aim at it: it aims at me
            way.push_back({now + kLater, motion::encode(*p)});
            ++sent;
        }
        while (!way.empty() && way.front().first <= now) { heard += squadron.hear(kPilot, way.front().second); way.pop_front(); }
    }
    [[nodiscard]] Squadron& acs() noexcept { return squadron; }
    [[nodiscard]] uintptr_t partner() const { return squadron.character(kPilot); }
    [[nodiscard]] bool failed() const { return squadron.failed(kPilot); }
    [[nodiscard]] std::optional<float> drift() { return squadron.drift(kPilot); }
    unsigned sent{}, heard{};
    // Does the AC go where its owner has it, and turn? 3 m aside, back, 40 m aside at once, back, a quarter turn. Ten
    // seconds, from the first step with `nudges` on which the AC is there. AC6VR_COOP_NUDGE=1.
    bool nudges{};
    struct Nudge { float aside, turn; };
    [[nodiscard]] static constexpr Nudge nudgeAt(uint64_t ms) noexcept {
        if (ms >= 1000 && ms < 3000) return {3, 0};
        if (ms >= 4500 && ms < 6000) return {40, 0};
        if (ms >= 7500 && ms < 9500) return {0, 1.5707963f};
        return {};
    }
    // For the log, four times a second: what is asked of it, what is missing (metres, radians), and where it is.
    struct Look { uint64_t ms; Nudge asked; float off, turn; mem::Vec3 at; };
    [[nodiscard]] std::optional<Look> look() {
        const auto t = since(clock());
        if (!t || *t >= 10500 || *t / 250 == looked) return {};
        looked = *t / 250;
        return Look{*t, nudgeAt(*t), squadron.drift(kPilot).value_or(-1.f), squadron.turned(kPilot).value_or(9.f), coopplace::now(m, partner()).value_or(mem::Vec3{})};
    }
private:
    [[nodiscard]] std::optional<uint64_t> since(uint64_t now) {
        if (!nudges || !partner()) { begun = 0; return {}; }
        if (!begun) begun = now;
        return now - begun;
    }
    uint64_t begun{}, looked{~0ull};
    const mem::Memory& m;
    const Squadron::Clock clock;
    Squadron squadron;
    std::deque<std::pair<uint64_t, std::vector<uint8_t>>> way;
    std::optional<std::array<float, 2>> aside;
    bool on{};
    std::optional<uint64_t> dressed;                            // the load the parts were read for
};
}  // namespace ac6::cooppartner
