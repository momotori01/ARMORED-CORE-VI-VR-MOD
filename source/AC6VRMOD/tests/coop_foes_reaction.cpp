// The reaction without a hit (coop_foes_reaction.hpp) on the fake game: only at the end of the enemy's own update, only for the
// one that was meant, once more if nothing comes of it, and never when a part is not what it should be.
#include "coop_foes_game.hpp"
#include "coop_foes_reaction.hpp"
#include <thread>

namespace {
using cf::Reactions;
Game* game;
struct Taken { uintptr_t strain{}; std::array<uint8_t, cf::off::Hit_Size> hit{}; };
std::vector<Taken> taken;
uint8_t result = 3;
void* make(void* h) { auto* b = static_cast<uint8_t*>(h); std::memset(b, 0, cf::off::Hit_Size); const int32_t none = -1; std::memcpy(b + 0x38, &none, 4); return h; }
void number(void* h) { auto* b = static_cast<uint8_t*>(h); b[cf::off::Hit_Result] = b[cf::off::Hit_ResultDead] = b[cf::off::Hit_NumberOwn] ? result : 0; }
void take(uintptr_t strain, void* h) {
    Taken t{strain};
    std::memcpy(t.hit.data(), h, t.hit.size());
    taken.push_back(t);
    const auto react = strain + 0x1000;
    game->poke<uint8_t>(react + cf::off::React_Number, t.hit[cf::off::Hit_Result]); game->poke<uint8_t>(react + cf::off::React_NumberLast, t.hit[cf::off::Hit_Result]);
    game->poke<uint8_t>(react + cf::off::React_NumberFall, t.hit[cf::off::Hit_ResultDead]);
}
constexpr Reactions::Calls kCalls{&make, &number, &take};
struct Foe { uintptr_t chr{}, strain{}, react{}; uint64_t handle{}; };
Foe foe(Game& g, uint32_t vtable = cf::rva::StrainVtableFoe, int32_t chara = -1) {
    Foe f{g.spawn(30200000, 30200000, chara < 0 ? 3020 : 0, 470, {0, 0, 60}, chara)};
    f.strain = f.chr + 0x90000; f.react = f.strain + 0x1000;
    g.block(f.strain, 0x2000);
    g.poke<uint64_t>(f.chr + 0x10000 + cf::off::Mod_Strain, f.strain); g.poke<uint64_t>(f.chr + 0x10000 + cf::off::Mod_React, f.react);
    g.poke<uint64_t>(f.strain, g.base() + vtable); g.poke<uint64_t>(f.strain + 8, f.chr);
    g.poke<int32_t>(f.chr + 0x20000 + cf::off::Data_Ap, 470);
    f.handle = g.peek<uint64_t>(f.chr + cf::off::Chr_Handle);
    return f;
}
// What the game does with it: the motion part sees the number and begins; the end of the update empties the part.
void motion(Game& g, const Foe& f, bool deaf = false) {
    if (g.peek<uint8_t>(f.react + cf::off::React_Number) >= 3 && !deaf) g.poke<uint8_t>(f.strain + cf::off::Strain_Down, 1);
    g.poke<uint8_t>(f.react + cf::off::React_Number, 0);
}
using S = Reactions::State;
}

int main() {
    Game g;
    game = &g;
    const auto a = foe(g), b = foe(g, cf::rva::StrainVtableMore), ac = foe(g, cf::rva::StrainVtable, 10200000);
    Reactions r;
    const auto update = [&](const Foe& f, uint64_t now, bool deaf = false) { motion(g, f, deaf); r.after(g, kCalls, f.chr, now, 7); };
    // Nobody is asked for: nothing is called or written.
    const auto quiet = g.writes;
    for (const auto& f : {a, b, ac}) r.after(g, kCalls, f.chr, 1, 7);
    CHECK(g.writes == quiet && taken.empty() && r.of(a.chr).state == S::None);
    // One of each kind, and only by its own update.
    for (const auto& f : {a, b, ac}) {
        taken.clear();
        const auto ap = g.peek<int32_t>(f.chr + 0x20000 + cf::off::Data_Ap);
        CHECK(r.ask(f.chr, f.handle, .6f, -.8f) && !r.ask(f.chr, f.handle, 0, 0) && r.of(f.chr).state == S::Asked);
        for (const auto& other : {a, b, ac}) if (other.chr != f.chr) update(other, 100);
        CHECK(taken.empty());
        update(f, 100);
        CHECK(taken.size() == 1 && taken[0].strain == f.strain && r.of(f.chr).state == S::Given);
        const auto at = [&]<class T>(uint32_t o, T) { T v{}; std::memcpy(&v, taken[0].hit.data() + o, sizeof v); return v; };
        CHECK(at(cf::off::Hit_Number, uint8_t{}) == 3 && at(cf::off::Hit_NumberOwn, uint8_t{}) == 3 && at(0x38, int32_t{}) == -1);
        CHECK(at(cf::off::Hit_By, uint64_t{}) == f.chr && at(cf::off::Hit_On, uint64_t{}) == f.chr && at(cf::off::Hit_X, float{}) == .6f && at(cf::off::Hit_Z, float{}) == -.8f);
        update(f, 116);
        const auto end = r.of(f.chr);
        CHECK(end.state == S::Down && end.tries == 1 && end.result == 3 && end.number == 3 && end.last == 3 && end.thread == 7 && end.given == 100 && end.down == 116);
        CHECK(taken.size() == 1 && g.peek<int32_t>(f.chr + 0x20000 + cf::off::Data_Ap) == ap);
        // It staggers already: nothing is given.
        CHECK(r.ask(f.chr, f.handle, 0, 0));
        update(f, 132);
        CHECK(r.of(f.chr).state == S::Down && !r.of(f.chr).tries && taken.size() == 1);
        g.poke<uint8_t>(f.strain + cf::off::Strain_Down, 0);
    }
    // The game makes nothing of it: once more after half a second, then never again.
    taken.clear();
    CHECK(r.ask(a.chr, a.handle, 0, 0));
    for (uint64_t t = 1000; t < 4000; t += 16) update(a, t, true);
    CHECK(taken.size() == 2 && r.of(a.chr).state == S::Nothing && r.of(a.chr).tries == 2);
    // Asked again without a look in between: it waits its whole time again.
    CHECK(r.ask(a.chr, a.handle, 0, 0));
    r.forget(4000); r.forget(4100);
    CHECK(r.of(a.chr).state == S::Asked);
    update(a, 4116);
    CHECK(r.of(a.chr).state == S::Given);
    update(a, 4132);
    CHECK(r.of(a.chr).state == S::Down);
    g.poke<uint8_t>(a.strain + cf::off::Strain_Down, 0);
    CHECK(r.ask(a.chr, a.handle, 0, 0));
    r.forget(9000);                                            // long after it was asked for the last time
    CHECK(r.of(a.chr).state == S::Asked);
    CHECK(r.ask(b.chr, b.handle, 0, 0) && r.of(a.chr).state == S::Asked);
    update(a, 9016); update(a, 9032); update(b, 9016); update(b, 9032);
    CHECK(r.of(a.chr).state == S::Down && r.of(b.chr).state == S::Down);
    for (const auto& f : {a, b}) g.poke<uint8_t>(f.strain + cf::off::Strain_Down, 0);
    taken.resize(2);
    // The values alone, for the trial.
    CHECK(r.ask(a.chr, a.handle, 0, 0, Reactions::Way::Values));
    update(a, 5000);
    CHECK(taken.size() == 2 && g.peek<uint8_t>(a.react + 0x18) == 3 && g.peek<uint8_t>(a.react + 0x130) == 3 && g.peek<uint32_t>(a.react + 0x80) == 4 && g.peek<uint32_t>(a.react + 0x104) == 1 &&
          g.peek<int32_t>(a.react + 0x10C) == 2 && g.peek<int32_t>(a.react + 0x114) == 2);
    update(a, 5016);
    CHECK(r.of(a.chr).state == S::Down);
    g.poke<uint8_t>(a.strain + cf::off::Strain_Down, 0);
    // The last hit: the AP is gone in the same moment, once, also for one that staggers or has no AP any more.
    for (const int32_t left : {470, 1, 0}) for (const uint8_t down : {uint8_t{0}, uint8_t{1}}) for (const auto& f : {a, b, ac}) {
        taken.clear();
        g.poke<int32_t>(f.chr + 0x20000 + cf::off::Data_Ap, left); g.poke<uint8_t>(f.strain + cf::off::Strain_Down, down);
        CHECK(r.ask(f.chr, f.handle, 0, 1, Reactions::Way::Last));
        CHECK(g.peek<int32_t>(f.chr + 0x20000 + cf::off::Data_Ap) == left);
        for (uint64_t t = 5100; t < 7100; t += 16) update(f, t);
        const auto end = r.of(f.chr);
        CHECK(end.state == S::Ended && end.tries == 1 && end.last == 3 && end.given == 5100 && taken.size() == 1 && g.peek<int32_t>(f.chr + 0x20000 + cf::off::Data_Ap) == 0);
        g.poke<int32_t>(f.chr + 0x20000 + cf::off::Data_Ap, 470); g.poke<uint8_t>(f.strain + cf::off::Strain_Down, 0);
    }
    // Not what it should be: nothing is called.
    taken.clear();
    const auto refused = [&](const std::function<void()>& change, const std::function<void()>& back) {
        CHECK(r.ask(a.chr, a.handle, 0, 0));
        change();
        const auto w = g.writes;
        r.after(g, kCalls, a.chr, 6000, 7);
        CHECK(r.of(a.chr).state == S::Refused && taken.empty() && g.writes == w);
        back();
    };
    const auto swap = [&]<class T>(uintptr_t at, T v) { const auto was = g.peek<T>(at); refused([&] { g.poke<T>(at, v); }, [&] { g.poke<T>(at, was); }); };
    swap(a.chr + cf::off::Chr_Handle, uint64_t{1}); swap(a.strain, uint64_t{5}); swap(a.strain + 8, uint64_t(b.chr)); swap(a.chr, uint64_t{8});
    swap(a.chr + 0x10000 + cf::off::Mod_React, uint64_t{0}); swap(a.chr + 0x20000 + cf::off::Data_Ap, int32_t{0});
    result = 0;                                                // not a character for the game
    CHECK(r.ask(a.chr, a.handle, 0, 0));
    update(a, 6500);
    CHECK(r.of(a.chr).state == S::Refused && taken.empty());
    result = 3;
    // It is gone, and updated no more: the place is free again.
    CHECK(r.ask(a.chr, a.handle, 0, 0));
    r.forget(7000); r.forget(8000); CHECK(r.of(a.chr).state == S::Asked);
    r.forget(9100); CHECK(r.of(a.chr).state == S::Nothing);
    // Every enemy on a thread of its own, as the game may do it.
    Game many;
    game = &many;
    std::vector<Foe> all;
    for (int i = 0; i < 12; ++i) all.push_back(foe(many));
    Reactions w;
    static std::atomic<int> calls;
    const Reactions::Calls count{&make, &number, [](uintptr_t, void*) { ++calls; }};
    std::atomic<bool> stop{};
    std::vector<std::thread> threads;
    for (const auto& f : all) threads.emplace_back([&, f] { for (uint64_t t = 1; !stop; ++t) w.after(many, count, f.chr, t / 1000, 1); });
    for (int round = 0; round < 50; ++round) for (const auto& f : all) (void)w.ask(f.chr, f.handle, 0, 0);
    while (std::any_of(all.begin(), all.end(), [&](const Foe& f) { return w.of(f.chr).state != S::Nothing; })) std::this_thread::yield();
    stop = true;
    for (auto& t : threads) t.join();
    CHECK(calls >= 24);
    std::puts("coop foes reaction: one at a time, by its own update, twice at most ok");
}
