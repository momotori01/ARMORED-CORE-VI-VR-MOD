// Whole PCs of a squad as in coop_two_pcs.cpp (coop's: the real squad on the stand-in for Steam, real ACs, a fake game
// for each), and the same enemies on all of them, joined as addon.cpp is to join them. Nothing real is sent.
#include "coop_fighters.hpp"
#include "coop_foes_link.hpp"
#include "coop_foes_strain.hpp"
#include "coop_script_help.hpp"
#include "coop_squad_steam.hpp"
#include "coop_start_wait.hpp"
#include "coop_squadron.hpp"
#include "coop_mission_news.hpp"
#include "coop_partner_game.hpp"
#include "coop_skip.hpp"
#include "coop_catch_up.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include <filesystem>
#include <fstream>
// All that it includes is known already, so that only its own parts are in the namespace, its main among them.
#pragma warning(disable:4716)          // there it is a function like any other, and returns nothing
namespace twopcs {
#include "coop_two_pcs.cpp"
}
using namespace twopcs;

namespace {
constexpr int kFoes = 4;
constexpr int32_t kFull = 1000;
struct Foes {                          // beside a Cabin: the enemies of that PC
    Cabin& s;
    cf::FoeLink link;
    cf::HitWatch hits;
    std::vector<uintptr_t> foe;
    std::map<uintptr_t, int> dying;
    std::set<uintptr_t> gone;
    unsigned refused = 0;
    explicit Foes(Cabin& side) : s(side) {
        s.w.poke<uint64_t>(World::me + cf::off::Chr_Handle, 0xFFFFFFFF13800000ull);
        s.squad.shared.clear();
        s.squad.shared.push_back([this](Id from, std::span<const uint8_t> b) { (void)s.news.hear(from, b); });
        s.squad.shared.push_back([this](Id from, std::span<const uint8_t> b) {
            const auto kind = b.empty() ? uint8_t{} : b[0];
            if (kind == cf::shared::kDamage || kind == cf::shared::kPlaces || kind == cf::shared::kShield) refused += !link.hear(from, from == Party::id(0), b, ticks);
        });
    }
    // The mission has been loaded: the map's own enemies, before anybody else is here.
    void load() {
        CHECK(!s.w.count);
        for (int i = 0; i < kFoes; ++i) { foe.push_back(s.w.spawn(30201212, 30, 3020, kFull, {10.f * float(i), 0, 90})); s.w.poke<uint64_t>(foe.back() + cf::off::Chr_LastAttacker, ac6::mem::kNoHandle); }
        s.known = s.w.count;
    }
    int32_t ap(int i) const { return gone.contains(foe[i]) ? 0 : s.w.peek<int32_t>(foe[i] + 0x20000 + cf::off::Data_Ap); }
    void hit(int i, int32_t by, uint64_t who) {
        if (ap(i) <= 0) return;
        s.w.hit(&hits, foe[i], who, [&] { s.w.poke<int32_t>(foe[i] + 0x20000 + cf::off::Data_Ap, std::max(0, ap(i) - by)); });
    }
    uint64_t me() const { return s.w.peek<uint64_t>(World::me + cf::off::Chr_Handle); }
    uint64_t handle(Id id) const { const auto c = s.ac(id); return c ? s.w.peek<uint64_t>(c + cf::off::Chr_Handle) : 0; }
    void step(uint64_t ms, bool leader) {
        for (const auto c : foe) if (!gone.contains(c) && s.w.down(c) && ++dying[c] > 60) {
            s.w.poke<uint64_t>(uintptr_t(s.w.peek<uint64_t>(c + cf::off::Chr_Place)), 0); gone.insert(c);
        }
        // The fake game makes everybody with 470; the real one gives an AC the AP of its parts.
        for (const Id id : s.squad.others()) if (const auto c = s.ac(id)) s.w.poke<int32_t>(c + 0x20000 + cf::off::Data_ApBase, 11510);
        std::vector<uint64_t> friends;
        for (const Id id : s.squad.others()) if (const auto h = handle(id)) friends.push_back(h);
        if (s.facts.mission != kGarage) link.update(s.w, {s.facts.mission, s.facts.load, leader, friends, {}, false, &hits}, ms);
        for (const auto& b : link.packets(s.facts.load, ms)) for (const Id id : s.squad.others()) (void)s.squad.toss(id, b);
    }
};
void fight(unsigned n) {
    Party r(n);
    std::vector<std::unique_ptr<Foes>> pc;
    for (auto& p : r.pc) pc.push_back(std::make_unique<Foes>(*p));
    const auto run = [&](uint64_t ms, const std::function<void(int)>& play = {}) {
        int f = 0;
        for (const auto end = r.t.ms + ms; r.t.ms < end; ++f) {
            r.t.frame(); ticks = r.t.ms;
            for (auto& p : r.pc) p->step(ticks);
            if (play) play(f);
            for (size_t i = 0; i < n; ++i) pc[i]->step(ticks, i == 0);
        }
    };
    run(4000);
    r.t.allReady();
    run(4500);
    for (size_t i = 0; i < n; ++i) { CHECK(r.pc[i]->squad.crew() == n); r.pc[i]->go(kTest); pc[i]->load(); }
    run(16000);
    for (size_t a = 0; a < n; ++a) for (size_t b = 0; b < n; ++b) if (a != b) CHECK(r.pc[a]->ac(r.id(b)) && pc[a]->handle(r.id(b)));
    for (const auto& p : pc) for (int i = 0; i < kFoes; ++i) CHECK(p->ap(i) == kFull);
    // The last pilot shoots one down: it is gone on every PC.
    run(1000, [&](int f) { if (f % 8 == 0) pc[n - 1]->hit(1, 150, pc[n - 1]->me()); });
    run(4000);
    for (const auto& p : pc) CHECK(p->gone == std::set<uintptr_t>{p->foe[1]});
    // Everybody shoots at another one, 80 each; that pilot's AC on the others' PCs hits, too, and must not count again.
    run(600, [&](int f) { if (f == 4) for (size_t a = 0; a < n; ++a) pc[a]->hit(2, 80, pc[a]->me());
                          if (f == 9) for (size_t a = 0; a < n; ++a) pc[a]->hit(2, 70, pc[a]->handle(r.id((a + 1) % n))); });
    run(4000);
    for (const auto& p : pc) { CHECK(p->ap(2) == kFull - 80 * int(n)); CHECK(p->ap(0) == kFull && p->ap(3) == kFull && !p->link.counts().refused && !p->refused); }
    // The enemies are where they are at the host's.
    pc[0]->s.w.place(pc[0]->foe[3], {36, 0, 97});
    run(4000);
    for (const auto& p : pc) { const auto v = p->s.w.place(p->foe[3]); CHECK(std::hypot(v.x - 36, v.z - 97) < 2); }
    // The ACs of the friends are no enemies: nobody has changed their AP or taken them away.
    bool same = true;
    for (size_t a = 0; a < n; ++a) for (size_t b = 0; b < n; ++b) if (a != b) {
        const auto& w = r.pc[a]->w;
        const auto d = r.pc[a]->ac(r.id(b)) + 0x20000;
        const auto is = w.peek<int32_t>(d + ac6::revive::off::Data_Hp), own = r.pc[b]->w.peek<int32_t>(World::me + 0x20000 + ac6::revive::off::Data_Hp);
        if (is == 7000 + int(b) && own == is) continue;
        same = false;
        std::fprintf(stderr, "%u PCs: AC of %zu at %zu has %d of %d (base %d), at home %d\n", n, b, a, is, w.peek<int32_t>(d + ac6::revive::off::Data_MaxHp), w.peek<int32_t>(d + cf::off::Data_ApBase), own);
    }
    CHECK(same);
    for (auto& p : r.pc) { p->squad.shared.clear(); p->squad.paints({}); }
}
}  // namespace

int main() {
    for (unsigned n = 2; n <= 4; ++n) fight(n);
    std::puts("coop foes squad: 2 to 4 PCs, one shot down on one is gone on all ok");
}
