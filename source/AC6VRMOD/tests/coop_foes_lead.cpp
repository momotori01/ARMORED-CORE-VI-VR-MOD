// The enemies that the leader's PC flies for all: the datagram alone, the presses of one enemy, and two PCs with the fake
// game of coop_partner_game.hpp over a bad line.
#include "coop_partner_game.hpp"
#include "coop_foes_lead.hpp"
#include <memory>
#include <random>
#include <thread>

namespace {
using cf::LeadLink;
using cf::Rank;
using cf::Wish;
constexpr int32_t kMission = 2010, kNpc = 30201212, kPlain = 31000000;
constexpr uint64_t kHost = 7001, kGuest = 7002;
uint64_t nowMs = 10000;
uint64_t clockMs() { return nowMs; }
std::map<uintptr_t, uint8_t*> partOf;                          // the request part of a controller
// As the game's own: also what only an enemy that is no AC has, and the requests of the update before.
void empty(void* controller) {
    reset(controller);
    for (const auto at : cf::off::Ctl_States) std::memset(static_cast<uint8_t*>(controller) + at, 0, 16);
    if (const auto p = partOf.find(reinterpret_cast<uintptr_t>(controller)); p != partOf.end()) {
        std::memcpy(p->second + cp::off::Req_Before, p->second + cp::off::Req_Now, 40);
        std::memset(p->second + cp::off::Req_Now, 0, 40);
        std::memset(p->second + cf::off::Req_Numbers, 0, Wish::kTriggers);
        std::memset(p->second + cf::off::Req_Numbers + Wish::kTriggers, Wish::kNoWay, 2);
    }
    std::memset(static_cast<uint8_t*>(controller) + cf::off::Ctl_Orders, 0, 1);
    std::memset(static_cast<uint8_t*>(controller) + cf::off::Ctl_Order, 0, 4);
}
Wish wishing(const std::function<void(Wish&)>& f) { Wish w; f(w); return w; }

void wire() {
    std::mt19937 dice(5);
    std::uniform_real_distribution<float> f(-300, 300);
    const auto any = [&] { return cp::Float3{f(dice), f(dice), f(dice)}; };
    std::vector<std::vector<uint8_t>> lines;
    std::vector<cf::Line> all;
    for (int k = 0; k < 24; ++k) {
        cf::Line l;
        l.key = {0xFFFFFFFF16A00000ull + k, kNpc, uint32_t(k % 3)};
        l.first = 1 + 5u * k;
        l.stand = {any(), 1.5f, {}, k % 2 != 0};
        auto& aim = l.stand.aim;
        aim.at = cp::Aim::At(k % 3); aim.point = any();
        if (aim.at != cp::Aim::At::Ahead) { aim.who = kGuest; aim.apart = any(); aim.offset = any(); aim.seeks = k / 3 % 2; }
        aim.hasShot = k / 6 % 2; aim.hasFlag = k / 12 % 2;
        if (aim.hasShot) aim.shot = any();
        if (aim.hasFlag) aim.flag = any();
        Wish w;
        w.turn = {.123f, -7.7f, 1e-6f, 0};
        for (int n = 0; n < 1 + k; ++n) {
            w.move = {.01f * float(n), 0, -1, 0}; w.move[3] = n / 8 % 2 ? .5f : 0;  // comes and goes
            w.states = {w.move, w.move};
            if (n % 6 == 4) w.states[n / 6 % 2] = {-.5f, 0, .25f, n % 4 ? 0 : 2.f};
            w.bits[1] = uint64_t(n % 2) << 40;
            w.bits[2] = n % 5 == 0 ? 1ull << 20 | 1ull << 3 : 0;
            w.numbers[20] = n % 5 == 0 ? uint8_t(10 + n) : 0; w.numbers[3] = n % 5 == 0; w.numbers[33] = n % 7 == 0 ? 2 : Wish::kNoWay;
            w.bits[5] = n == 9; w.order = n == 9 ? 1120 : 0;
            l.moments.push_back({uint32_t(1000 + 16 * n), w});
        }
        l.stood = l.moments.back().ms + uint32_t(k);
        const auto bytes = cf::wishwire::bytesOf(l);
        lines.push_back(bytes); all.push_back(l);
        cf::shared::Reader r(bytes);
        cf::Line q;
        CHECK(cf::wishwire::get(r, q) && r.empty() && q.key == l.key && q.first == l.first && q.stand == l.stand && q.stood == l.stood && !q.over && q.moments.size() == l.moments.size());
        for (size_t n = 0; n < q.moments.size(); ++n) {
            const auto &x = l.moments[n], &y = q.moments[n];
            CHECK(x.ms == y.ms && x.wish.bits == y.wish.bits && x.wish.numbers == y.wish.numbers && x.wish.order == y.wish.order);
            for (int s = 0; s < 2; ++s) for (int e = 0; e < 4; ++e) CHECK(std::fabs(x.wish.states[s][e] - y.wish.states[s][e]) <= std::fabs(x.wish.states[s][e]) / 250);
            CHECK((x.wish.states[0] == x.wish.move) == (y.wish.states[0] == y.wish.move) && (x.wish.states[1] == x.wish.move) == (y.wish.states[1] == y.wish.move));
            for (int e = 0; e < 4; ++e) CHECK(std::fabs(x.wish.move[e] - y.wish.move[e]) <= std::fabs(x.wish.move[e]) / 250 && std::fabs(x.wish.turn[e] - y.wish.turn[e]) <= std::fabs(x.wish.turn[e]) / 250);
        }
    }
    all.push_back({{5, kNpc, 1}, true}); lines.push_back(cf::wishwire::bytesOf(all.back()));
    const auto packets = cf::wishwire::pack({kMission, 77}, lines, 3);
    CHECK(packets.size() > 1 && packets.size() < lines.size());
    size_t n = 0;
    for (const auto& b : packets) {
        const auto q = cf::wishwire::decode(b);
        CHECK(b.size() <= 1100 && q && q->head.mission == kMission && q->head.load == 77 && q->round == 3);
        for (const auto& l : q->lines) { CHECK(l.key == all[n].key && l.over == all[n].over && l.moments.size() == all[n].moments.size()); ++n; }
        for (size_t c = 0; c < b.size(); ++c) CHECK(!cf::wishwire::decode(std::span(b).first(c)));
        for (int c = 0; c < 400; ++c) {                        // whatever comes, nothing that is not sane goes on
            auto bad = b;
            bad[dice() % bad.size()] ^= uint8_t(1u << dice() % 8);
            if (const auto x = cf::wishwire::decode(bad)) for (const auto& l : x->lines) { CHECK(l.stand.sane()); for (const auto& m : l.moments) CHECK(m.wish.sane()); }
        }
        auto longer = b; longer.push_back(0); CHECK(!cf::wishwire::decode(longer));
    }
    CHECK(n == all.size() && cf::wishwire::pack({kMission, 77}, {}).empty());
}

// What is too long for one line goes from its old end, moment by moment, and no more than has to.
void shorter() {
    std::mt19937 dice(11);
    const auto one = [&](unsigned n) { return dice() % n == 0; };
    size_t cut = 0, single = 0;
    for (int k = 0; k < 400; ++k) {
        cf::WishRecorder r;
        std::deque<cf::WishMoment> all;
        const cf::Stand stand{{1, 2, 3}, .5f, {}, true};
        Wish w;
        const auto moments = 1 + dice() % cf::wishwire::kMoments;
        for (uint32_t n = 0; n < moments; ++n) {
            if (one(2)) w.move = {float(dice() % 100) / 50 - 1, 0, float(dice() % 100) / 50 - 1, one(5) ? .5f : 0};
            if (one(3)) w.turn = {float(dice() % 100), 0, one(2) ? 1.f : 0, 0};
            w.states = {w.move, w.move};
            if (one(6)) w.states[dice() % 2] = {.25f, 0, .125f, 0};
            for (auto& b : w.bits) if (one(4)) b = one(2) ? 0 : 1ull << dice() % 34;
            for (int c = 0; c < 6; ++c) if (one(3)) w.numbers[dice() % 30] = uint8_t(dice() % 9);
            if (!w.sane()) { w = {}; continue; }
            all.push_back({1000 + 16 * n, w});
            r.add(all.back().ms, w);
        }
        if (all.empty()) continue;
        const size_t most = 60 + dice() % 1200;
        const cf::Key key{77, kNpc, 0};
        uint32_t first = 1;
        std::vector<uint8_t> want;
        for (;; all.pop_front(), ++first) {
            want = cf::wishwire::bytesOf({key, false, first, {all.begin(), all.end()}, stand});
            if (first == 1) cut += want.size() > std::min(most, cf::WishRecorder::kMostLine);
            if (want.size() <= std::min(most, cf::WishRecorder::kMostLine) || all.size() == 1) break;
        }
        single += all.size() == 1;
        CHECK(r.line(key, stand, 60000, most) == want);
        CHECK(r.line(key, stand, 60000, most).empty());        // nothing new
    }
    CHECK(cut > 100 && single > 5);
}

// One enemy whose AI asks for attacks, boosts and scripted motions, told at one rate and shown at another, one packet of
// five lost. Of a rough line, packets also come late, in another order, and some of them twice.
void presses() {
    for (const auto [told, shown, every, rough] : {std::array{16, 14, 50, 0}, std::array{16, 33, 100, 0}, std::array{33, 11, 150, 0}, std::array{16, 48, 150, 0}, std::array{16, 14, 50, 1}, std::array{16, 33, 50, 1}}) {
        std::mt19937 dice(uint32_t(told * shown));
        cf::WishRecorder from;
        cf::WishPlayback to;
        std::vector<std::pair<uint64_t, std::vector<uint8_t>>> way;
        std::vector<int> want, is;                             // what was asked for, in this order
        std::vector<int> motions, played, ways, gone;
        Wish last;
        uint64_t sent = 0;
        int frame = 0, left = 0, boosted = 0;
        Wish w;
        for (uint64_t now = 5000; now < 65000; ++now) {
            if (now % told == 0) {
                ++frame;
                if (left) --left; else if (dice() % 12 == 0) left = 1 + dice() % 3; // an attack is asked for in one to three updates
                const bool pull = left > 0, began = pull && !w.pulls(20);
                if (began) { w.numbers[20] = uint8_t(1 + dice() % 30); want.push_back(w.numbers[20]); }
                if (!pull) w.numbers[20] = 0;
                w.bits[2] = pull ? 1ull << 20 : 0;
                const bool boost = frame - boosted > 12 && dice() % 10 == 0;  // for one update, and only that one has its way
                w.bits[0] = boost ? 1ull << 3 : 0;
                w.numbers[32] = boost ? uint8_t(dice() % 4) : Wish::kNoWay;
                if (boost) { boosted = frame; ways.push_back(w.numbers[32]); }
                const bool order = frame % 97 == 0;            // for one update
                w.bits[5] = order; w.order = order ? 1100 + frame % 13 : 0;
                if (order) motions.push_back(w.order);
                from.add(uint32_t(now), w);
            }
            if (frame && now - sent >= uint64_t(every)) {
                auto b = from.line({1, kNpc, 0}, {}, uint32_t(std::max(200, 2 * every + 50)));
                CHECK(!b.empty());
                sent = now;
                if (rough && dice() % 5 == 0) way.push_back({now + 40 + dice() % 160, b});
                if (dice() % 5) way.push_back({now + 40 + dice() % (rough ? 160 : 25), std::move(b)});
            }
            for (size_t i = 0; i < way.size();) if (way[i].first <= now) {
                cf::shared::Reader r(way[i].second);
                cf::Line l;
                CHECK(cf::wishwire::get(r, l));
                (void)to.receive(l, now);
                way.erase(way.begin() + i);
            } else ++i;
            if (now % shown == 0) {
                const auto s = to.step(now);
                if (s.wish.pulls(20) && (!last.pulls(20) || last.numbers[20] != s.wish.numbers[20])) { CHECK(s.wish.numbers[20]); is.push_back(s.wish.numbers[20]); }
                else if (!s.wish.pulls(20)) CHECK(!s.wish.numbers[20]);
                if (s.wish.orders()) played.push_back(s.wish.order); else CHECK(!s.wish.order);
                CHECK((s.wish.numbers[32] != Wish::kNoWay) == ((s.wish.bits[0] >> 3 & 1) != 0) && s.wish.numbers[33] == Wish::kNoWay);
                if (s.wish.bits[0] >> 3 & 1 && !(last.bits[0] >> 3 & 1)) gone.push_back(s.wish.numbers[32]);
                last = s.wish;
            }
        }
        // In the same order, and next to none missing: a bad line may lose one that several packets in a row have told of.
        size_t at = 0, wrong = 0;
        for (const int n : is) { while (at < want.size() && want[at] != n) ++at; if (at == want.size()) { ++wrong; break; } ++at; }
        size_t to2 = 0;
        for (const int n : played) { while (to2 < motions.size() && motions[to2] != n) ++to2; CHECK(to2 < motions.size()); ++to2; }
        size_t to3 = 0, astray = 0;
        for (const int n : gone) { while (to3 < ways.size() && ways[to3] != n) ++to3; if (to3 == ways.size()) { ++astray; break; } ++to3; }
        std::printf("  %zu boosts, %zu shown%s\n", ways.size(), gone.size(), rough ? ", rough line" : "");
        CHECK(!astray && gone.size() <= ways.size() && gone.size() * 100 >= ways.size() * (rough ? 75 : 90));
        std::printf("asked every %d ms, shown every %d, told every %d: %zu attacks, %zu shown; %zu motions, %zu shown; %.0f ms behind\n", told, shown, every, want.size(), is.size(), motions.size(), played.size(), to.delay());
        CHECK(!wrong && is.size() <= want.size() && is.size() * 100 >= want.size() * (rough ? 75 : 92));
        CHECK(played.size() <= motions.size() && played.size() * 100 >= motions.size() * (rough ? 75 : 90));
    }
}

// The request part in its whole length: the numbers of the attacks are far behind the requests.
struct Arena : World {
    static constexpr size_t kLong = 0x33480;
    std::vector<std::unique_ptr<std::array<uint8_t, kLong>>> parts;
    void requests(uintptr_t c) {
        auto& p = *parts.emplace_back(std::make_unique<std::array<uint8_t, kLong>>());
        real(p.data()) = base() + cp::rva::RequestVt;
        poke<uint64_t>(c + 0x10000 + cp::off::Mod_Request, reinterpret_cast<uintptr_t>(p.data()));
        partOf[reinterpret_cast<uintptr_t>(bodies.at(c)->controller.data())] = p.data();
        static_assert(cp::off::Ctrl_Steps == cf::off::Ctrl_Model);  // one object
        block(c + 0x58000, 0xA0); poke<uint64_t>(c + 0x50000 + cp::off::Ctrl_Steps, c + 0x58000);
    }
    // World turns a body by writing a plain heading, and what it leaned by is gone. Here it turns about the upright.
    void update() {
        using Quat = std::array<float, 4>;
        const auto at_ = [](uintptr_t c) { return c + 0x30000 + mem::off::Phys_Orientation; };
        std::map<uintptr_t, Quat> was;
        for (const auto& [c, b] : bodies) if (at(c + 0x30000, 0x300)) was[c] = peek<Quat>(at_(c));
        World::update();
        for (const auto& [c, q] : was) if (const auto is = peek<Quat>(at_(c)); is != q) {
            const float by = std::atan2(is[1], is[3]) - std::atan2(q[1], q[3]), s_ = std::sin(by), c_ = std::cos(by);
            poke(at_(c), Quat{c_ * q[0] + s_ * q[2], c_ * q[1] + s_ * q[3], c_ * q[2] - s_ * q[0], c_ * q[3] - s_ * q[1]});
        }
    }
    [[nodiscard]] bool inPart(uintptr_t a, size_t n) const {
        for (const auto& p : parts) if (const auto b = reinterpret_cast<uintptr_t>(p->data()); a >= b && a + n <= b + kLong) return true;
        return false;
    }
    bool read(uintptr_t a, void* out, size_t n) const noexcept override {
        if (inPart(a, n)) { std::memcpy(out, reinterpret_cast<const void*>(a), n); return true; }
        return World::read(a, out, n);
    }
    bool write(uintptr_t a, const void* in, size_t n) const noexcept override {
        if (inPart(a, n)) { std::memcpy(reinterpret_cast<void*>(a), in, n); return true; }
        return World::write(a, in, n);
    }
};
struct Pc {
    Arena w;
    static inline std::map<uintptr_t, unsigned> ended;         // how often the end of its update was called for a request part
    static inline std::map<uintptr_t, std::array<uint64_t, 5>> pressed;  // in the last one, as the game makes it out
    static void ends(void* part, const cp::Puppet::Seconds* t) {
        const auto request = reinterpret_cast<uintptr_t>(part);
        CHECK(t->seconds > 0 && t->seconds <= .1f);
        ++ended[request];
        std::array<uint64_t, 5> is, was;
        std::memcpy(is.data(), reinterpret_cast<const void*>(request + cp::off::Req_Now), 40);
        std::memcpy(was.data(), reinterpret_cast<const void*>(request + cp::off::Req_Before), 40);
        for (size_t i = 0; i < 5; ++i) pressed[request][i] = is[i] & ~was[i];
    }
    // Where the game counts from: one block of the map, as ac6_origin.hpp finds it.
    static constexpr uintptr_t kField = 0x7FF402000000;
    void origin(mem::Vec3 at) {
        using namespace origin;
        if (!w.at(kField, 8)) {
            w.block(w.base() + rva::Field, 8); w.poke<uint64_t>(w.base() + rva::Field, kField);
            w.block(kField, 0x300); w.poke<uint32_t>(kField + off::Field_Block, 0x5A0000); w.poke<uint64_t>(kField + off::Field_World, kField + 0x10000);
            w.block(kField + 0x10000, 0x4400); w.poke<int32_t>(kField + 0x10000 + off::World_Count, 1); w.poke<uint64_t>(kField + 0x10000 + off::World_Blocks, kField + 0x20000);
            w.block(kField + 0x20000, 0x740); w.poke<uint64_t>(kField + 0x20000 + off::Block_Info, kField + 0x30000);
            w.block(kField + 0x30000, 0x100); w.poke<uint32_t>(kField + 0x30000 + off::Info_Number, 0x5A0000); w.poke<uint8_t>(kField + 0x30000 + off::Info_Loaded, 1);
        }
        w.poke(kField + 0x30000 + off::Info_Origin, at);
    }
    // The game moves everything, and the origin with it. In between it is `at` it.
    void moved(mem::Vec3 by, const std::function<void()>& between = {}) {
        const auto o = w.peek<mem::Vec3>(kField + 0x30000 + ::ac6::origin::off::Info_Origin);
        w.poke<uint8_t>(kField + ::ac6::origin::off::Field_Asked, 1);
        origin({o.x + by.x, o.y + by.y, o.z + by.z});
        if (between) between();
        w.poke<uint8_t>(kField + ::ac6::origin::off::Field_Asked, 0);
        for (const auto& [c, b] : w.bodies) {
            const auto p = w.place(c);
            const mem::Vec3 to{p.x + by.x, p.y + by.y, p.z + by.z};
            w.poke(c + 0x30000 + mem::off::Phys_Position, to); w.poke(c + 0x30000 + coopplace::off::Now, to); w.solid[c] = to;
        }
    }
    LeadLink link{&clockMs, &empty};
    std::vector<uintptr_t> foes;
    std::vector<cf::Reinforcements::Replica> copies;
    std::vector<LeadLink::Pilot> pilots;
    uint64_t self{};
    uint32_t load{};
    int32_t round{};
    bool playing{true};
    std::function<Rank(const cf::Foe&)> leads = [](const cf::Foe&) { return Rank::Always; };
    static constexpr uint32_t kRuns = 0x50000 + cf::off::Ctrl_Runs;
    static constexpr uint64_t kOtherKind = 0x1234;             // the table of a controller that is none of an AI: nothing is there to be called
    // Its body as the game makes it, with each load anew.
    void body(uintptr_t c, int32_t model = 0) {
        w.ac(c, 5, cp::rva::AiControllerVt);
        if (model) { w.poke<uint64_t>(c, w.base() + cf::rva::EnemyVtable); w.poke<uint64_t>(c + 0x50000, w.base() + cp::rva::EnemyCtrlVt); }  // as in the game
        w.requests(c);
        w.poke<uint8_t>(c + kRuns, 0xF);
        w.poke<float>(c + 0x78000 + mem::off::Turn_BaseSpeed, 90.f);
    }
    // An AC, or with a model any other enemy.
    uintptr_t foe(mem::Vec3 at, int32_t npc = kNpc, bool byCreator = false, int32_t model = 0) {
        const auto c = w.spawn(npc, !model || model == 4200 || model == 4100 ? npc : 30201000, model, 9000, at, model ? -1 : 5, byCreator);  // the numbers of kBosses
        body(c, model);
        w.place(c, at); w.solid.erase(c);
        w.poke(c + 0x30000 + mem::off::Phys_Orientation, std::array<float, 4>{0, 0, 0, 1});
        foes.push_back(c);
        return c;
    }
    // Another pilot's AC, or the own one.
    uintptr_t pilot(uint64_t id, uintptr_t c, mem::Vec3 at, uint32_t place) {
        if (c != World::me) { w.ac(c, 1, cp::rva::AiControllerVt); }
        w.poke<uint64_t>(c + cf::off::Chr_Handle, 0xFFFFFFFF13800000ull + place);
        w.poke(c + 0x30000 + mem::off::Phys_Position, at); w.poke(c + 0x30000 + coopplace::off::Now, at); w.solid.erase(c);
        pilots.push_back({id, c});
        return c;
    }
    [[nodiscard]] bool ownAi(uintptr_t c) const { return World::real(w.bodies.at(c)->controller.data()) == w.base() + cp::rva::AiControllerVt; }
    [[nodiscard]] uint8_t runs(uintptr_t c) const { return w.peek<uint8_t>(c + kRuns); }
    void script(uintptr_t c, bool on) { w.poke<uint8_t>(c + kRuns, uint8_t((runs(c) & ~1) | on)); }
    // What its AI asks for here. Only where the controller is the game's own.
    void wants(uintptr_t c, const cp::Intent& i) {
        if (!ownAi(c)) return;
        CHECK(cp::ask(w, cp::controls(w, c), i));
    }
    void asks(uintptr_t c, const Wish& i) {
        if (!ownAi(c)) return;
        const auto at = cp::controls(w, c);
        empty(reinterpret_cast<void*>(at.controller));
        CHECK(cp::ask(w, at, i.intent()) && cf::askMore(w, at, i));
        for (size_t n = 0; n < 2; ++n) CHECK(mem::put(w, at.controller + cf::off::Ctl_States[n], i.states[n]));
    }
    void step(bool leader) {
        link.update(w, {kMission, playing ? load : 0, leader, copies, pilots, leads, false, round}, nowMs);
        for (const auto c : foes) if (w.at(c, 8) && (runs(c) & 0xF) == 0xF && World::real(w.bodies.at(c)->controller.data()) != kOtherKind) w.think(c);
        w.update();
    }
};
// The tables of the puppets are used for as long as the program runs.
struct Two {
    Pc& host = *new Pc; Pc& guest = *new Pc;
    std::mt19937 dice{3};
    struct Mail { uint64_t at; std::vector<uint8_t> bytes; };
    std::vector<Mail> way;
    double loss = .1, twice = 0;
    unsigned spread = 25;                                      // ms between the quickest packet and the slowest
    bool cut = false;
    size_t bytes = 0, sent = 0;
    uint64_t next[2]{};
    Two() {
        host.self = kHost; guest.self = kGuest;
        host.load = 100; guest.load = 200;
        host.pilot(kHost, World::me, {0, 0, 50}, 0); host.pilot(kGuest, 0x7FF4F1000000, {80, 0, 50}, 1);
        guest.pilot(kGuest, World::me, {81, 0, 52}, 0); guest.pilot(kHost, 0x7FF4F1000000, {0, 0, 51}, 1);
        next[0] = next[1] = nowMs;
    }
    // Every ms; the leader at about 60 pictures a second, the other at 72.
    void run(uint64_t ms, const std::function<void()>& ai = {}, const std::function<void()>& seen = {}) {
        for (const auto end = nowMs + ms; nowMs < end; ++nowMs) {
            for (size_t i = 0; i < way.size();) if (way[i].at <= nowMs) { (void)guest.link.hear(kHost, true, way[i].bytes, nowMs); way.erase(way.begin() + i); } else ++i;
            if (nowMs >= next[0]) {
                next[0] += 16;
                if (ai) ai();
                host.step(true);
                for (auto& b : host.link.packets(nowMs)) {
                    CHECK(b.size() <= 1100);
                    bytes += b.size(); ++sent;
                    if (!cut && twice > 0 && std::uniform_real_distribution<>(0, 1)(dice) < twice) way.push_back({nowMs + 40 + dice() % spread, b});
                    if (!cut && std::uniform_real_distribution<>(0, 1)(dice) >= loss) way.push_back({nowMs + 40 + dice() % spread, std::move(b)});
                }
                CHECK(guest.link.packets(nowMs).empty());
            }
            if (nowMs >= next[1]) { next[1] += 14; guest.step(false); if (seen) seen(); }
        }
    }
};
// The word that an enemy is over never came for 128 of them: the next one still gets a line, but not in the place of one that is told of.
void full() {
    auto& pc = *new Pc;
    pc.self = kGuest; pc.load = 5;
    pc.pilot(kGuest, World::me, {0, 0, 0}, 0);
    pc.step(false);
    const auto tell = [&](uint64_t n) {
        cf::Line l;
        l.key = {0xFFFFFFFF17000000ull + n, kNpc, 0}; l.first = 1; l.stand = {{0, 0, 0}, 0, {}, true};
        l.moments.push_back({uint32_t(1000 + nowMs % 100000), Wish{}});
        bool good = true;
        for (const auto& b : cf::wishwire::pack({kMission, 9}, {cf::wishwire::bytesOf(l)})) good &= pc.link.hear(kHost, true, b, nowMs);
        return good;
    };
    for (uint64_t n = 0; n < LeadLink::kLines; ++n) { CHECK(tell(n)); ++nowMs; }
    CHECK(!tell(500));                                         // all of them were just heard
    nowMs += LeadLink::kGone;
    CHECK(tell(1));
    CHECK(tell(500) && tell(501));                             // in the places of 0 and 2
    nowMs += 10;
    CHECK(tell(1) && tell(500));
}
void lockOn(Pc& pc, uintptr_t c, uintptr_t target) {
    const auto h = target ? pc.w.peek<uint64_t>(target + cf::off::Chr_Handle) : mem::kNoHandle;
    pc.w.poke<uint64_t>(c + mem::off::Chr_LockTarget, h);
    const auto at = target ? pc.w.place(target) : mem::Vec3{};
    pc.w.poke(c + cp::off::Chr_AimPoint, std::array<float, 4>{at.x + 1, at.y + 2, at.z, 1});
}
float between(const mem::Vec3& a, const mem::Vec3& b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }

void follows() {
    Two t;
    auto [h, g] = std::tie(t.host, t.guest);
    const auto a = h.foe({0, 0, 0}), b = g.foe({3, 0, 2});
    CHECK(a == b);
    // It flies in a circle, boosts now and then for one single update, and holds its trigger for longer.
    unsigned frame = 0, asked = 0, seen = 0;
    bool was = false;
    std::vector<std::pair<uint64_t, mem::Vec3>> path;
    const auto ai = [&] {
        ++frame;
        const float p = float(frame) * .016f * .6f;
        const mem::Vec3 at{30 * std::sin(p), 4, 30 * std::cos(p) - 30};
        h.w.poke(a + 0x30000 + coopplace::off::Now, at); h.w.poke(a + 0x30000 + mem::off::Phys_Position, at); h.w.solid[a] = at;
        path.push_back({nowMs, at});
        cp::Intent i;
        i.move = {std::cos(p), 0, -std::sin(p), 0};
        i.request[0] = frame % 23 == 0 ? 4 : 0;
        asked += frame % 23 == 0;
        i.request[1] = frame / 40 % 2 ? 1ull << 33 : 0;
        h.wants(a, i);
        lockOn(h, a, h.pilots[1].chr);
    };
    unsigned held = 0, updates = 0;
    float worst = 0;
    const auto look = [&] {
        const auto i = cp::intent(g.w, b);
        CHECK(i);
        const bool press = i->request[0] & 4;
        seen += press && !was; was = press;
        held += (i->request[1] >> 33) & 1; ++updates;
        if (path.size() < 120) return;
        float best = 1e9f;                                     // somewhere on the way of the last 300 ms
        for (const auto& [ms, at] : path) if (ms + 300 >= nowMs) best = std::min(best, between(g.w.place(b), at));
        worst = std::max(worst, best);
    };
    t.run(12000, ai, look);
    CHECK(!g.ownAi(b) && h.ownAi(a) && g.link.flies(b) && !h.link.flies(a) && g.link.counts().flown == 1 && h.link.counts().flown == 1);
    CHECK(asked > 25 && seen + 2 >= asked && seen <= asked);
    CHECK(held * 10 > updates * 4 && held * 10 < updates * 6);
    CHECK(worst < 6 && g.link.counts().apart < 6);
    std::printf("one AC: %zu bytes a second in %zu packets\n", t.bytes / 12, t.sent / 12);
    CHECK(h.w.peek<int32_t>(a + cf::off::Chr_InFull) == 3 && g.w.peek<int32_t>(b + cf::off::Chr_InFull) == 3);  // on both PCs, however far away
    CHECK(t.bytes / 12 < 6000);                                // to one pilot
    // It aims at this PC's own AC, where that is here, with the lead that it had there.
    const auto aim = g.w.peek<std::array<float, 4>>(b + cp::off::Chr_AimPoint);
    CHECK(std::fabs(aim[0] - 82) < .1f && std::fabs(aim[1] - 2) < .1f && std::fabs(aim[2] - 52) < .1f);
    CHECK(g.w.peek<uint64_t>(b + mem::off::Chr_LockTarget) == g.w.peek<uint64_t>(World::me + cf::off::Chr_Handle));
    // Nothing is heard: it stands and shoots at nobody. After a while its own AI has it again, until the leader is heard.
    t.cut = true;
    t.run(1000, ai);
    const auto stood = g.w.place(b);
    t.run(300, ai);
    CHECK(between(stood, g.w.place(b)) < .01f && cp::intent(g.w, b)->request == cp::Intent{}.request && !g.ownAi(b) && g.w.peek<uint64_t>(b + mem::off::Chr_LockTarget) == mem::kNoHandle);
    t.run(500, ai);
    CHECK(g.ownAi(b) && !g.link.flies(b) && !g.link.counts().odd);
    t.run(20000, ai);
    CHECK(g.ownAi(b) && !g.link.flies(b) && !g.link.counts().odd);
    t.cut = false;
    seen = asked = 0;
    t.run(6000, ai, look);
    CHECK(seen + 3 >= asked && seen && !g.link.counts().odd && g.link.counts().apart < 6);
    // A film here: it stands, whatever is told.
    g.playing = false;
    t.run(500, ai);
    const auto still = g.w.place(b);
    t.run(1000, ai);
    CHECK(between(still, g.w.place(b)) < .01f && cp::intent(g.w, b)->move == cp::Intent{}.move);
    g.playing = true;
    t.run(500, ai);
    CHECK(!g.ownAi(b) && g.link.counts().flown == 1 && cp::intent(g.w, b)->move != cp::Intent{}.move);
    // Shot down there and here: its controller is the game's again, and nobody speaks of it any more.
    t.run(500, ai);
    for (auto* pc : {&h, &g}) pc->w.poke<int32_t>(a + 0x20000 + cf::off::Data_Ap, 0);
    t.run(300);
    CHECK(g.ownAi(b) && !g.link.flies(b) && !g.link.counts().foes && !h.link.counts().foes);
    // That is said again for a while, because a packet may get lost. Then there is nothing left to say.
    const auto n = t.sent;
    t.run(LeadLink::kGone);
    CHECK(t.sent > n && t.sent - n <= LeadLink::kGone / LeadLink::kGoneAgain);
    const auto end = t.sent;
    t.run(500);
    CHECK(t.sent == end);
}
// The scripts of the two PCs do not speak at the same moment.
void scripts() {
    Two t;
    auto [h, g] = std::tie(t.host, t.guest);
    const auto c = h.foe({0, 0, 0}); (void)g.foe({0, 0, 0});
    const auto ai = [&] { h.wants(c, {}); };
    h.script(c, false); g.script(c, false);                    // both begin asleep
    t.run(1000, ai);
    CHECK(g.runs(c) == 0xE);
    h.script(c, true);                                         // the leader's first
    t.run(500, ai);
    CHECK(g.runs(c) == 0xF);
    g.script(c, true);
    t.run(100, ai);
    g.script(c, false);                                        // this one first
    t.run(500, ai);
    CHECK(g.runs(c) == 0xF);
    // Given back: it stays awake, although the script here has said "sleep" last. It might have said "wake" while it was
    // awake already, which nobody sees.
    for (auto* pc : {&h, &g}) pc->leads = [](const cf::Foe&) { return Rank::No; };
    t.run(300, ai);
    CHECK(g.ownAi(c) && g.runs(c) == 0xF);
    // Taken again, and the numbers of the packets go on.
    for (auto* pc : {&h, &g}) pc->leads = [](const cf::Foe&) { return Rank::Always; };
    t.run(1000, ai);
    CHECK(!g.ownAi(c) && g.runs(c) == 0xF && g.link.counts().flown == 1);
    // Asleep on both, woken here first: the leader's holds until it is given back.
    for (auto* pc : {&h, &g}) pc->script(c, false);
    t.run(500, ai);
    CHECK(g.runs(c) == 0xE);
    g.script(c, true);
    t.run(500, ai);
    CHECK(g.runs(c) == 0xE);
    for (auto* pc : {&h, &g}) pc->leads = [](const cf::Foe&) { return Rank::No; };
    t.run(300, ai);
    CHECK(g.ownAi(c) && g.runs(c) == 0xF);
}
// The leader flies one no longer: it has its own AI here, too, and is not left standing.
void over() {
    Two t;
    auto [h, g] = std::tie(t.host, t.guest);
    const auto c = h.foe({0, 0, 0}), d = h.foe({9, 0, 0}); (void)g.foe({0, 0, 0}); (void)g.foe({9, 0, 0});
    const auto ai = [&] { cp::Intent i; i.move = {0, 0, -1, 0}; if (h.w.at(c, 8)) h.wants(c, i); h.wants(d, i); };
    t.run(1000, ai);
    CHECK(!g.ownAi(c) && !g.ownAi(d));
    // The script of the leader's PC alone has hidden it.
    h.leads = [&](const cf::Foe& f) { return f.chr != c ? Rank::Always : Rank::No; };
    t.run(600, ai);
    CHECK(g.ownAi(c) && !g.ownAi(d) && g.link.counts().flown == 1 && h.link.counts().flown == 1);
    t.run(4000, ai);
    CHECK(g.ownAi(c));
    h.leads = [](const cf::Foe&) { return Rank::Always; };
    t.run(600, ai);
    CHECK(!g.ownAi(c) && cp::intent(g.w, c)->move[2] == -1);
    // Its requests cannot be read there any more.
    auto& kind = World::real(partOf.at(reinterpret_cast<uintptr_t>(h.w.bodies.at(c)->controller.data())));
    const auto vt = std::exchange(kind, Pc::kOtherKind);
    h.w.poke<int32_t>(d + 0x20000 + cf::off::Data_Ap, 0);      // and the other one is down there, not yet here
    t.run(2500, [] {});
    CHECK(g.ownAi(c) && g.ownAi(d) && !g.link.counts().flown);
    kind = vt;
    // Here alone it is down: nothing of it is touched again, and the leader goes on.
    t.run(600, ai);
    CHECK(!g.ownAi(c));
    g.w.poke<int32_t>(c + 0x20000 + cf::off::Data_Ap, 0);
    t.run(600, ai);
    CHECK(g.ownAi(c) && h.link.counts().flown == 1 && !g.link.counts().flown);
}
// Something else stands at its address before the next look for new ones.
void another() {
    Two t;
    auto [h, g] = std::tie(t.host, t.guest);
    const auto c = h.foe({0, 0, 0}); (void)g.foe({0, 0, 0});
    const auto ai = [&] { h.wants(c, {}); };
    h.script(c, false);
    t.run(1000, ai);
    CHECK(!g.ownAi(c) && g.runs(c) == 0xE);
    g.w.poke<uint64_t>(c + cf::off::Chr_Handle, 0xFFFFFFFF16A0ABCDull);
    g.script(c, true);
    t.run(300, ai);
    CHECK(g.runs(c) == 0xF && !g.link.flies(c));
    // The same before it is taken: it waits for whoever drives it, is gone, and another one has its place in memory.
    Two u;
    const auto d = u.host.foe({0, 0, 0}); (void)u.guest.foe({0, 0, 0});
    const auto handle = u.guest.w.peek<uint64_t>(d + cf::off::Chr_Handle);
    const auto still = [&] { u.host.wants(d, {}); };
    for (unsigned n = 0; n < 12; ++n) {
        u.guest.w.poke<uint64_t>(d + 0x50000 + cf::off::Ctrl_Other, d + 0x60000);
        u.guest.w.poke<uint64_t>(d + cf::off::Chr_Handle, handle);
        u.run(400 + 9 * n, still);
        CHECK(u.guest.ownAi(d));
        u.guest.w.poke<uint64_t>(d + cf::off::Chr_Handle, 0xFFFFFFFF16A0ABCDull);
        u.guest.w.poke<uint64_t>(d + 0x50000 + cf::off::Ctrl_Other, 0);
        u.run(300, still);
        CHECK(u.guest.ownAi(d) && !u.guest.link.flies(d));
    }
    u.guest.w.poke<uint64_t>(d + cf::off::Chr_Handle, handle);
    u.run(400, still);
    CHECK(!u.guest.ownAi(d));
}
void oddOnes() {
    Two t;
    auto [h, g] = std::tie(t.host, t.guest);
    const auto c = h.foe({0, 0, 0}); (void)g.foe({200, 0, 0});
    const auto ai = [&] { h.wants(c, {}); };
    g.w.refuse = c + 0x30000 + coopplace::off::Now;            // it stays where it is
    t.run(3000, ai);
    CHECK(!g.ownAi(c) && g.link.counts().apart > 150 && !g.link.counts().odd);
    t.run(4000, ai);
    CHECK(g.ownAi(c) && g.link.counts().odd == 1 && !g.link.flies(c));
    g.w.refuse = 0;
    t.run(3000, ai);
    CHECK(g.ownAi(c));                                         // for the rest of this load
    h.load = 101; g.load = 201;
    t.run(3000, ai);
    CHECK(!g.ownAi(c) && !g.link.counts().odd && between(g.w.place(c), {0, 0, 0}) < .5f);
    // Everybody loads again, the leader is quicker: its first word here comes in the try before. No waiting then.
    const auto moves = [&] { cp::Intent i; i.move = {0, 0, -1, 0}; h.wants(c, i); };
    const auto moved = [&] { return !g.ownAi(c) && cp::intent(g.w, c)->move[2] == -1; };
    const auto again = [&](Pc& pc) { pc.playing = false; pc.body(c); };
    h.load = 102;
    t.run(1500, moves);
    g.playing = false;
    t.run(700, moves);
    again(g); g.load = 202; g.playing = true;
    t.run(100, [] {});
    CHECK(g.ownAi(c) || moved());                              // never the word of the try before
    t.run(1000, moves);
    CHECK(moved() && g.link.counts().flown == 1);
    // This PC alone loads again: its own AI flies it until the leader's is sure to be the same try.
    t.run(21000, moves);
    again(g); g.load = 203; g.playing = true;
    t.run(15000, moves);
    CHECK(g.ownAi(c) && !g.link.counts().flown);
    t.run(6000, moves);
    CHECK(moved());
    // Another kind of controller: not touched, and no longer asked after three tries.
    Two u;
    const auto d = u.host.foe({0, 0, 0}); (void)u.guest.foe({0, 0, 0});
    World::real(u.guest.w.bodies.at(d)->controller.data()) = Pc::kOtherKind;
    u.run(1000, [&] { u.host.wants(d, {}); });
    CHECK(World::real(u.guest.w.bodies.at(d)->controller.data()) == Pc::kOtherKind && u.guest.link.counts().odd == 1);
}
void whichOnes() {
    Two t;
    auto [h, g] = std::tie(t.host, t.guest);
    // One that is not asked for, and more ACs that are than there is room for.
    constexpr int kMany = int(LeadLink::kMost) + 2;
    for (auto* pc : {&h, &g}) {
        (void)pc->foe({0, 0, -20}, kNpc + 7);
        for (int i = 0; i < kMany; ++i) (void)pc->foe({float(i) * 4, 0, 0});
        pc->leads = [](const cf::Foe& f) { return f.kind.npc == kNpc ? Rank::Always : Rank::No; };
    }
    const auto ai = [&] { for (const auto c : h.foes) { const float p = float(nowMs) * .001f; cp::Intent i; i.move = {std::cos(p), 0, std::sin(p), 0}; i.turn = {0, std::sin(3 * p), 0, 0}; i.request[2] = uint64_t(c); h.wants(c, i); } };
    t.bytes = 0;
    t.run(3000, ai);
    unsigned flown = 0;
    for (const auto c : g.foes) if (!g.ownAi(c)) { ++flown; CHECK(cp::intent(g.w, c)->request[2] == uint64_t(c)); }
    std::printf("%u ACs: %zu bytes a second in %zu packets\n", flown, t.bytes / 3, t.sent / 3);
    CHECK(!h.w.peek<int32_t>(h.foes[0] + cf::off::Chr_InFull) && !g.w.peek<int32_t>(g.foes[0] + cf::off::Chr_InFull));
    CHECK(flown == LeadLink::kMost && g.ownAi(g.foes[0]) && t.bytes / 3 < 24000);
    // More than the line is for: each is told less, but not less often. None is left out, and none stands meanwhile, except
    // where two packets in a row are lost.
    t.bytes = 0;
    uint32_t tick = 0;
    const auto busy = [&] { ++tick; for (const auto c : h.foes) { cp::Intent i; i.move = {std::cos(float(tick)), 0, std::sin(float(tick)), 0}; i.request = {1ull << (tick % 3 + 5), uint64_t(tick) * 0x9E3779B97F4A7C15ull, 1ull << tick % 32, tick, 0}; h.wants(c, i); } };
    std::map<uintptr_t, uint64_t> told, longest;
    uint64_t looks = 0, still = 0;
    t.run(6000, busy, [&] { for (const auto c : g.foes) if (g.link.flies(c)) { auto& at = told[c]; ++looks; if (cp::intent(g.w, c)->request[3]) at = nowMs; else if (at) { ++still; longest[c] = std::max(longest[c], nowMs - at); } } });
    uint64_t most = 0;
    for (const auto& [c, n] : longest) most = std::max(most, n);
    std::printf("busy ones: %zu bytes a second, %zu told of, still for %llu ms at most, in %llu of %llu looks\n", t.bytes / 6, told.size(), (unsigned long long)most, (unsigned long long)still, (unsigned long long)looks);
    CHECK(t.bytes / 6 < 22000 && told.size() == LeadLink::kMost);
    CHECK(looks > 1000 && still * 25 < looks && most < 500);
    // One line that may not have what it takes: the newest moments, and what the whole one would have been.
    {
        cf::WishRecorder r;
        for (uint32_t k = 1; k <= 40; ++k) { cf::Wish w; w.bits[1] = k * 0x9E3779B97F4A7C15ull; r.add(k * 16, w); }
        const auto l = r.line({1, 2, 0}, {}, 200, 187);
        CHECK(l.size() <= 187 && r.wants() > 2 * l.size());
        const auto p = cf::wishwire::decode(cf::wishwire::pack({3130, 1}, {l}).front());
        CHECK(p && p->lines.size() == 1 && p->lines[0].moments.back().wish.bits[1] == 40 * 0x9E3779B97F4A7C15ull && p->lines[0].first + p->lines[0].moments.size() == 41);
        CHECK(r.line({1, 2, 0}, {}, 200, 187).empty() && r.line({1, 2, 0}, {}, 200, 0).empty());
        r.add(41 * 16, {});
        CHECK(!r.line({1, 2, 0}, {}, 200, 0).empty());         // one moment, whatever it may have
    }
    // One that the creator has made: by the number of the copy, whatever handle and place it has here.
    Two u;
    const auto o = u.host.foe({0, 0, 0}); (void)u.guest.foe({0, 0, 0});
    (void)u.guest.foe({50, 0, 0}, kNpc + 1, true);             // something else came first on this PC
    const auto x = u.host.foe({9, 0, 0}, kNpc, true), y = u.guest.foe({9, 0, 0}, kNpc, true);
    const auto handle = [](const Pc& pc, uintptr_t c) { return pc.w.peek<uint64_t>(c + cf::off::Chr_Handle); };
    CHECK(handle(u.host, x) != handle(u.guest, y));
    u.host.copies = {{handle(u.host, o), handle(u.host, x), x, 3, 1}}; u.guest.copies = {{handle(u.guest, o), handle(u.guest, y), y, 3, 2}};
    u.run(1000, [&] { cp::Intent i; i.request[3] = 9; u.host.wants(x, i); u.host.wants(o, {}); });
    CHECK(!u.guest.ownAi(y) && cp::intent(u.guest.w, y)->request[3] == 9 && !cp::intent(u.guest.w, o)->request[3] && u.guest.ownAi(u.guest.foes[1]));
    // Not from the leader, or to the leader.
    nowMs += 100;
    const auto all = u.host.link.packets(nowMs);
    CHECK(!all.empty());
    const auto& b = all[0];
    CHECK(!u.guest.link.hear(kHost, false, b, nowMs) && !u.host.link.hear(kGuest, true, b, nowMs) && !u.guest.link.hear(kHost, true, {}, nowMs));
    auto other = b; other[2] ^= 1;                             // another mission
    CHECK(!u.guest.link.hear(kHost, true, other, nowMs) && u.guest.link.hear(kHost, true, b, nowMs));
}
// A boss walks by itself on both PCs, attacks by numbers, and goes through a motion of the script.
void boss() {
    Two t;
    auto [h, g] = std::tie(t.host, t.guest);
    const auto b = h.foe({0, 0, 0}, 42000000, false, 4200); (void)g.foe({2, 0, 0}, 42000000, false, 4200);
    unsigned frame = 0;
    std::vector<int> asked, seen, motions, played;
    Wish last;
    mem::Vec3 at{};
    float worst = 0;
    const auto ai = [&] {
        ++frame;
        at.z -= .08f;                                          // 5 m a second
        h.w.place(b, at); h.w.solid[b] = at;
        Wish w;
        w.move = {0, 0, -1, 0};
        if (frame % 60 < 2) { w.bits[2] = 1ull << 20 | 1ull << 34; w.numbers[20] = uint8_t(10 + frame / 60 % 20); }
        if (frame % 60 == 0) asked.push_back(w.numbers[20]);
        if (frame / 50 % 2) w.bits[0] = 1ull << 0x16 | 1ull << 5;  // for 0.8 s each time: the first is pressed once, the second for as long
        w.states = {w.move, {.5f, 0, -.5f, 0}};
        if (frame % 180 == 90) { w.bits[5] = 1; w.order = int32_t(1120 + frame / 180); motions.push_back(w.order); }
        h.asks(b, w);
        lockOn(h, b, World::me);
    };
    unsigned puts = 0, once = 0, holds = 0;
    const auto look = [&] {
        const auto w = cf::wishOf(g.w, b);
        CHECK(w);
        if (g.link.flies(b) && w->move[2] == -1) {
            const auto& p = Pc::pressed[cp::controls(g.w, b).request];
            CHECK(p[2] == w->bits[2] && (p[0] >> 5 & 1) == (w->bits[0] >> 5 & 1) && std::fabs(w->states[1][0] - .5f) < .01f && w->states[0] == w->move);
            once += p[0] >> 0x16 & 1; holds += (w->bits[0] >> 0x16 & 1) && !(last.bits[0] >> 0x16 & 1);
            const auto to = g.w.peek<std::array<float, 4>>(cp::controls(g.w, b).controller + cf::off::Ctl_Faces[1]);
            CHECK(to[3] == 1 && std::fabs(to[2] - g.w.place(g.pilots[1].chr).z) < .1f && g.w.peek<uint8_t>(b + 0x58000 + cp::off::Steps_Updated) == 1);
        }
        if (w->pulls(20) && !last.pulls(20)) { CHECK((w->bits[2] >> 34 & 1) && w->numbers[20]); seen.push_back(w->numbers[20]); }
        if (w->orders()) played.push_back(w->order);
        last = *w;
        worst = std::max(worst, g.link.counts().apart);
        puts += g.link.flies(b);
    };
    t.run(20000, ai, look);
    CHECK(!g.ownAi(b) && h.ownAi(b) && puts && g.link.counts().flown == 1);
    CHECK(holds >= 10 && once == holds);
    CHECK(asked.size() >= 20 && seen.size() + 2 >= asked.size() && std::equal(seen.begin(), seen.end(), asked.begin()));
    CHECK(motions.size() >= 6 && played.size() + 1 >= motions.size() && std::equal(played.begin(), played.end(), motions.begin()));
    CHECK(Pc::ended[cp::controls(g.w, b).request] > 1000);
    CHECK(worst < 8);                                          // the fake one does not walk at all: only what is put
    std::printf("one boss: %zu bytes a second, %.1f m apart at most\n", t.bytes / 20, worst);
    // It is told nothing more: no attack goes on.
    t.cut = true;
    t.run(1000, ai);
    const auto w = cf::wishOf(g.w, b);
    CHECK(w && *w == Wish{} && !g.ownAi(b));
    // Somebody drives it from outside, as in a vehicle: not taken.
    Two u;
    const auto c = u.host.foe({0, 0, 0}, 42000000, false, 4200); (void)u.guest.foe({0, 0, 0}, 42000000, false, 4200);
    u.guest.w.poke<uint64_t>(c + 0x50000 + cf::off::Ctrl_Other, c + 0x60000);
    u.run(1000, [&] { u.host.asks(c, {}); });
    CHECK(u.guest.ownAi(c) && !u.guest.link.counts().odd);
    u.guest.w.poke<uint64_t>(c + 0x50000 + cf::off::Ctrl_Other, 0);
    u.run(500, [&] { u.host.asks(c, {}); });
    CHECK(!u.guest.ownAi(c));
}
// It turns as the leader's does, also in a big move, in which its own game lets it turn by 3 degrees a second only. It leans as it did.
// Of a line that loses three packets of ten: when some in a row are lost, nobody can know the heading for that long. So there it is
// most of the time that counts, and that it is never off for longer in one piece than the line may be silent; six times, as the dice decide.
void heading() {
    for (const unsigned seed : {3u, 103u, 104u, 105u, 106u, 107u, 108u}) {
        const bool rough = seed > 100;
        Two t;
        t.dice.seed(seed);
        if (rough) t.loss = .3;
        auto [h, g] = std::tie(t.host, t.guest);
        const auto b = h.foe({0, 0, 0}, 42000000, false, 4200); (void)g.foe({2, 0, 0}, 42000000, false, 4200);
        const auto put = [&](Pc& pc, float yaw, float lean) { pc.w.poke(b + 0x30000 + mem::off::Phys_Orientation, std::array<float, 4>{std::cos(yaw / 2) * std::sin(lean / 2), std::sin(yaw / 2) * std::cos(lean / 2), -std::sin(yaw / 2) * std::sin(lean / 2), std::cos(yaw / 2) * std::cos(lean / 2)}); };
        const auto far_ = [](float x) { return std::fabs(std::remainder(x, 6.2831853f)); };
        put(g, 2.5f, .2f);                                     // it looks another way when it is taken
        std::deque<std::pair<uint64_t, float>> was;
        float yaw = 0, worst = 0, step = 0;
        std::optional<float> before;
        unsigned frame = 0, looks = 0, close = 0;
        uint64_t since = 0, longest = 0;
        const auto from = nowMs;
        t.run(15000, [&] {
            yaw += std::array<float, 4>{-300, 0, 200, 90}[++frame / 60 % 4] * .016f * .0174533f;
            put(h, yaw, 0);
            was.push_back({nowMs, yaw});
            h.asks(b, {});
        }, [&] {
            g.w.poke<uint8_t>(b + 0x78000 + mem::off::Turn_OneShotOn, 1); g.w.poke<float>(b + 0x78000 + mem::off::Turn_OneShotSpeed, 3.f);
            const auto q = g.w.peek<std::array<float, 4>>(b + 0x30000 + mem::off::Phys_Orientation);
            CHECK(std::fabs(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3] - 1) < .01f && std::fabs(2 * (q[1] * q[2] - q[0] * q[3]) + std::sin(.2f)) < .01f);
            const float is = 2 * std::atan2(q[1], q[3]);
            if (!g.link.flies(b) || nowMs < from + 3000) return;
            float best = 9;
            for (const auto& [when, then] : was) if (when + 30 <= nowMs && when + 350 >= nowMs) best = std::min(best, far_(then - is));
            worst = std::max(worst, best); ++looks; close += best < .1f;
            if (best < .2f) since = 0; else if (!since) since = nowMs;
            if (since) longest = std::max(longest, nowMs - since);
            if (before) step = std::max(step, far_(is - *before));
            before = is;
        });
        std::printf("a boss that turns%s: %.1f degrees off at most, near for %.1f %% of the time, far for %llu ms in one piece, %.1f from one picture to the next\n", rough ? ", rough line" : "", worst * 57.29578f, 100. * close / looks, longest, step * 57.29578f);
        CHECK(looks > 500 && step < .25f && (rough || worst < .1f));
        CHECK(close * 100 >= looks * 95 && longest <= cf::WishPlayback::kSilence);
    }
}
// The boss over a rough line: packets in another order, late, twice, lost. Each attack once, in their order.
void rough() {
    Two t;
    t.spread = 160; t.twice = .2; t.loss = .15;
    auto [h, g] = std::tie(t.host, t.guest);
    const auto b = h.foe({0, 0, 0}, 42000000, false, 4200); (void)g.foe({0, 0, 0}, 42000000, false, 4200);
    unsigned frame = 0;
    std::vector<int> asked, seen;
    Wish last;
    t.run(30000, [&] {
        ++frame;
        Wish w;
        if (frame >= 40 && frame % 40 < 2) { w.bits[2] = 1ull << 20; w.numbers[20] = uint8_t(1 + frame / 40 % 200); }
        if (frame % 40 == 0) asked.push_back(w.numbers[20]);
        h.asks(b, w);
    }, [&] {
        const auto w = cf::wishOf(g.w, b);
        CHECK(w);
        if (w->pulls(20) && !last.pulls(20)) seen.push_back(w->numbers[20]);
        last = *w;
    });
    size_t at = 0;
    for (const int n : seen) { while (at < asked.size() && asked[at] != n) ++at; CHECK(at < asked.size()); ++at; }
    std::printf("rough line: %zu attacks, %zu shown\n", asked.size(), seen.size());
    CHECK(seen.size() * 100 >= asked.size() * 80);
}
// The two PCs count their places from different origins, and each moves its own on the way: nothing comes of it.
void origins() {
    Two t;
    auto [h, g] = std::tie(t.host, t.guest);
    const auto a = h.foe({0, 0, 0}); (void)g.foe({0, 0, 0});
    const auto b = h.foe({40, 0, 0}, kPlain, false, 3000); (void)g.foe({40, 0, 0}, kPlain, false, 3000);
    h.origin({}); g.origin({});
    g.moved({-31 * 256.f, -11 * 256.f, 27 * 256.f});
    float ahead = 0, worst = 0;
    const auto ai = [&] {
        ahead += .16f;                                         // 10 m a second
        const auto o = h.w.peek<mem::Vec3>(Pc::kField + 0x30000 + ac6::origin::off::Info_Origin);
        for (const auto c : {a, b}) { const mem::Vec3 at{o.x + (c == a ? 0.f : 40.f), o.y, o.z - ahead}; h.w.place(c, at); h.w.solid[c] = at; }
        h.wants(a, {{0, 0, -1, 0}});
        h.asks(b, wishing([](Wish& w) { w.move = {0, 0, -1, 0}; }));
    };
    const auto look = [&] {
        const auto o = g.w.peek<mem::Vec3>(Pc::kField + 0x30000 + ac6::origin::off::Info_Origin);
        for (const auto c : {a, b}) { const auto p = g.w.place(c); worst = std::max(worst, between({p.x - o.x, p.y - o.y, p.z - o.z}, {c == a ? 0.f : 40.f, 0, -ahead})); }
    };
    t.run(3000, ai);
    CHECK(!g.ownAi(a) && !g.ownAi(b));
    const auto jumps = g.w.taken;
    for (const auto by : {mem::Vec3{0, 0, 16 * 256.f}, mem::Vec3{256 * 3.f, 0, -256.f}}) {
        t.run(1500, ai, look);
        g.moved(by, [&] { const auto at = g.w.place(a).z; for (const auto c : {a, b}) g.w.think(c); CHECK(at == g.w.place(a).z); });
        t.run(1500, ai, look);
        h.moved({by.z, by.y, by.x}, [&] { h.step(true); (void)h.link.packets(nowMs); });
    }
    t.run(1000, ai, look);
    CHECK(worst < 12 && g.w.taken == jumps && !g.link.counts().odd && !g.ownAi(a) && !g.ownAi(b));
    std::printf("origins that move: %.1f m from the leader's at most\n", worst);
}
// Of the plain ones those near any pilot, the nearest first, and never instead of a boss.
void nearOnes() {
    CHECK(cf::rankOf(kMission, {3000, kPlain, 1, -1}, 0) == Rank::No && cf::rankOf(kMission, {3000, kPlain, 1, -1}, 2) == Rank::No && cf::rankOf(kMission, {3000, kPlain, 1, -1}, 3) == Rank::Near);
    CHECK(cf::rankOf(kMission, {0, 1, 1, 5}, 1) == Rank::Always && cf::rankOf(kMission, {4200, 42000000, 42000000, -1}, 1) == Rank::No && cf::rankOf(kMission, {4200, 42000000, 42000000, -1}, 2) == Rank::Always);
    CHECK(cf::rankOf(kMission, {6250, 1, 1, -1}, 3) == Rank::No);
    CHECK(cf::rankOf(2055, {0, 10201000, 10201000, 10200000}, 0) == Rank::Always && cf::rankOf(2055, {4100, 41000100, 41000100, -1}, 0) == Rank::Always && cf::rankOf(2055, {4200, 42000000, 42000000, -1}, 0) == Rank::No);  // what the game has shown
    Two t;
    auto [h, g] = std::tie(t.host, t.guest);
    const auto rank = [](const cf::Foe& f) { return cf::rankOf(kMission, f.kind, 3); };
    constexpr int kAll = 20;
    // 25 m from one to the next: the last ones are too far away from both pilots.
    for (auto* pc : {&h, &g}) { pc->leads = rank; for (int i = 0; i < kAll; ++i) (void)pc->foe({80.f + 25 * float(i), 0, 50}, kPlain, false, 3000); }
    const auto ai = [&] { for (const auto c : h.foes) h.asks(c, wishing([&](Wish& w) { w.move = {0, 0, -1, 0}; w.turn = {0, std::sin(float(nowMs) * .003f), 0, 0}; if (nowMs / 700 % 3 == 0) { w.bits[2] = 1; w.numbers[0] = 3; } })); };
    const auto flown = [&](Pc& pc) { std::vector<int> is; for (size_t i = 0; i < pc.foes.size(); ++i) if (!pc.ownAi(pc.foes[i])) is.push_back(int(i)); return is; };
    t.bytes = t.sent = 0;
    t.run(4000, ai);
    auto is = flown(g);
    CHECK(is.size() == LeadLink::kMostNear && is.front() == 0 && is.back() == int(LeadLink::kMostNear) - 1);
    std::printf("%zu near ones: %zu bytes a second in %zu packets\n", is.size(), t.bytes / 4, t.sent / 4);
    CHECK(t.bytes / 4 < 16000);
    // The squad goes on: those behind are let go, the next ones are taken.
    const auto go = [&](float x) { for (auto* pc : {&h, &g}) for (const auto& p : pc->pilots) { auto at = pc->w.place(p.chr); at.x = x; pc->w.place(p.chr, at); pc->w.solid[p.chr] = at; } };
    go(80 + 25 * 25);
    t.run(3000, ai);
    is = flown(g);
    CHECK(!is.empty() && is.front() >= 10 && is.back() == kAll - 1);
    for (int i = 0; i < 10; ++i) CHECK(g.ownAi(g.foes[i]));
    // Everybody far away: nothing is flown, and nothing told.
    go(9000);
    t.run(3000, ai);
    CHECK(flown(g).empty() && !h.link.counts().flown);
    t.sent = 0;
    t.run(500, ai);
    CHECK(!t.sent);
    // As many bosses as there is room for: the near ones go.
    go(80);
    t.run(1000, ai);
    CHECK(flown(g).size() == LeadLink::kMostNear);
    std::vector<uintptr_t> strong;
    for (size_t i = 0; i < LeadLink::kMost; ++i) { strong.push_back(h.foe({500, 0, float(i)}, 42000000, false, 4200)); (void)g.foe({500, 0, float(i)}, 42000000, false, 4200); }
    t.run(2000, ai);
    is = flown(g);
    CHECK(is.size() == LeadLink::kMost && is.front() == kAll);
}
// The game on one thread, the network on another.
void threads() {
    Two t;
    auto [h, g] = std::tie(t.host, t.guest);
    for (int i = 0; i < 3; ++i) { (void)h.foe({float(i) * 9, 0, 0}); (void)g.foe({float(i) * 9, 0, 0}); }
    std::mutex post;
    std::vector<std::vector<uint8_t>> way;
    std::atomic<bool> done{};
    std::atomic<unsigned> heard{}, flies{};
    std::thread net([&] {
        for (uint64_t now = nowMs; !done; now += 1) {
            std::vector<std::vector<uint8_t>> in;
            { const std::scoped_lock hold(post); in.swap(way); }
            for (const auto& b : in) heard += g.link.hear(kHost, true, b, now);
            for (const auto c : g.foes) flies += g.link.flies(c);
            (void)g.link.counts(); (void)g.link.packets(now);
        }
    });
    for (int k = 0; k < 3000; ++k) {
        nowMs += 16;
        for (const auto c : h.foes) { cp::Intent i; i.move = {0, 0, k % 3 ? -1.f : 1.f, 0}; h.wants(c, i); }
        h.step(true);
        auto out = h.link.packets(nowMs);
        { const std::scoped_lock hold(post); for (auto& b : out) way.push_back(std::move(b)); }
        g.step(false);
        if (k % 1000 == 999) { h.load += 1; g.load += 1; }
        if (k % 200 == 0) std::this_thread::yield();
    }
    done = true;
    net.join();
    CHECK(heard > 100 && flies);
}
// One PC: the second one flies after the first.
void echo() {
    auto& pc = *new Pc;
    auto& both = *new cf::LeadEcho(&clockMs, &empty);
    pc.load = 5;
    pc.pilot(kHost, World::me, {0, 0, 50}, 0);
    const auto a = pc.foe({0, 0, 0}), b = pc.foe({40, 0, 0}, kNpc, true), c = pc.foe({80, 0, 0});  // the third has no second
    const auto handle = [&](uintptr_t x) { return pc.w.peek<uint64_t>(x + cf::off::Chr_Handle); };
    pc.copies = {{handle(a), handle(b), b, 2, 1}};
    float ahead = 0;
    for (int k = 0; k < 400; ++k, nowMs += 16) {
        if (k > 100) ahead += .2f;
        const mem::Vec3 at{0, 0, -ahead};
        pc.w.place(a, at); pc.w.solid[a] = at;
        cp::Intent i; i.move = {0, 0, -1, 0}; i.request[0] = k % 50 == 0 ? 4 : 0;
        pc.wants(a, i); pc.wants(c, i);
        both.update(pc.w, {kMission, pc.load, false, pc.copies, pc.pilots, {}}, nowMs);
        pc.w.think(b);
        pc.w.update();
    }
    const auto is = pc.w.place(b);
    CHECK(pc.ownAi(a) && pc.ownAi(c) && !pc.ownAi(b) && both.counts().flown == 1 && !both.counts().odd);
    CHECK(std::fabs(is.x - 15) < .5f && is.z < -ahead * .8f && is.z > -ahead && cp::intent(pc.w, b)->move[2] == -1);
}
// The other way round: the mission's own one flies after the one that was added, its script still puts it to sleep and wakes
// it, and it stays flown when the other has fallen, until it falls itself.
void echoBack() {
    auto& pc = *new Pc;
    auto& both = *new cf::LeadEcho(&clockMs, &empty, true);
    pc.load = 5;
    pc.pilot(kHost, World::me, {0, 0, 50}, 0);
    const auto a = pc.foe({0, 0, 0}), b = pc.foe({40, 0, 0}, kNpc, true);
    const auto handle = [&](uintptr_t x) { return pc.w.peek<uint64_t>(x + cf::off::Chr_Handle); };
    pc.copies = {{handle(a), handle(b), b, 1, 1}};
    float ahead = 0;
    const auto go = [&](int frames, bool leads = true) {
        for (int k = 0; k < frames; ++k, nowMs += 16) {
            if (leads) {
                ahead += .2f;
                const mem::Vec3 at{40, 0, -ahead};
                pc.w.place(b, at); pc.w.solid[b] = at;
                pc.wants(b, {{0, 0, -1, 0}});
            }
            both.update(pc.w, {kMission, pc.load, false, pc.copies, pc.pilots, {}}, nowMs);
            if (pc.runs(a) == 0xF) pc.w.think(a);
            pc.w.update();
        }
    };
    go(300);
    auto is = pc.w.place(a);
    CHECK(!pc.ownAi(a) && pc.ownAi(b) && both.counts().flown == 1 && !both.counts().odd);
    CHECK(std::fabs(is.x - 55) < .5f && is.z < -ahead * .8f && is.z > -ahead && cp::intent(pc.w, a)->move[2] == -1);
    // Asleep by its script while the other goes on: it stays so, however long, and is no stray.
    pc.script(a, false);
    go(600);
    CHECK(pc.runs(a) == 0xE && !pc.ownAi(a) && !both.counts().odd);
    pc.script(a, true);
    go(300);
    is = pc.w.place(a);
    CHECK(pc.runs(a) == 0xF && std::fabs(is.x - 55) < .5f && is.z < -ahead * .8f && !both.counts().odd);
    // The one it flies after has fallen: it stands, and nobody gives it back.
    pc.w.poke<int32_t>(b + 0x20000 + cf::off::Data_Ap, 0);
    go(200, false);
    const auto stood = pc.w.place(a);
    go(200, false);
    CHECK(!pc.ownAi(a) && between(stood, pc.w.place(a)) < .01f && cp::intent(pc.w, a)->move == cp::Intent{}.move);
    // Its own end: the controller is the game's again.
    pc.w.poke<int32_t>(a + 0x20000 + cf::off::Data_Ap, 0);
    go(30, false);
    CHECK(pc.ownAi(a) && !both.counts().foes);
}
}

void paceChange(){
    cf::WishPlayback p;
    float last=0,peak=0;
    uint32_t sent=1000;
    // Same boss and host throughout. A faster route after one second.
    for(uint32_t t=1000;t<=2800;t+=10){
        while(sent+(t<2000?140:20)<=t){
            cf::Line line{};line.first=1+(sent-1000)/40;
            line.moments.push_back({sent,{}});
            line.stood=sent;
            line.stand.at={.5f*sent,10,0};
            CHECK(p.receive(line,5000+t));sent+=40;
        }
        const auto s=p.step(5000+t);
        if(!s.stand) continue;
        if(t>1600)peak=std::max(peak,s.stand->at[0]-last);
        last=s.stand->at[0];
    }
    std::printf("boss queue drains: biggest step %.2f m\n",double(peak));
    CHECK(peak<6);
}

int main() {
    paceChange();
    cp::Puppet::ends() = &Pc::ends;                            // in the game: found by the first attach
    wire();
    shorter();
    full();
    presses();
    follows();
    scripts();
    over();
    another();
    oddOnes();
    whichOnes();
    boss();
    rough();
    heading();
    nearOnes();
    threads();
    echo();
    echoBack();
    origins();                                                 // the last one: coopplace::moves() remembers that a map can be read
    std::puts("coop foes lead: ok");
    return 0;
}
