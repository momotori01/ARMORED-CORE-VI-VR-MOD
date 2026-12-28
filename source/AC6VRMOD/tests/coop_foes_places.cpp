// Where the copies of an enemy go (coop_foes_places.hpp), that they go and come with it, and the mark some need to fall.
#include "coop_foes_native.hpp"
#include "coop_foes_trial.hpp"
#include "coop_foes_game.hpp"

namespace {
namespace pl = cf::places;
float flat(const mem::Vec3& a, const mem::Vec3& b) { return std::hypot(a.x - b.x, a.z - b.z); }

// Places, kinds and a map of its own: where the game has its enemies is in no file of ours.
constexpr mem::Vec3 kWalled{100, 7, -300}, kOpen{-2000.5f, 31, 4000}, kThere{500, 0, 500};
constexpr int32_t kKind = 31000000;
constexpr uint64_t kHere = 0x0102030016A00000;                 // the first enemy of m01_02_03
constexpr uint32_t whoIs(uint32_t n) { return pl::whoOf(kHere + n); }
std::vector<pl::Spot> own() {
    std::vector<pl::Spot> v{{whoIs(4), 0, pl::kNone, pl::kNone}, {whoIs(5), pl::cellOf(kOpen), {0, 1, 20}, {-20, 2, 0}}, {whoIs(5), pl::cellOf(kThere), pl::kDefault, {9, 1, 9}}, {whoIs(7), pl::cellOf(kThere), {0, 1, 11}, pl::kNone}};
    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.who != b.who ? a.who < b.who : a.cell < b.cell; });
    return v;
}

void table() {
    static_assert(whoIs(0x21) == 0x02030021 && !pl::whoOf(mem::kNoHandle) && !pl::whoOf(0xFFFFFFFF13B00001) && !pl::whoOf(0x000A000010100000) && !pl::whoOf(0x0102030016A10000) && !pl::whoOf(0));
    unsigned none = 0, one = 0;
    const auto is = [](const pl::Way& w) { return w.y > -1e6f; };
    for (size_t i = 0; i < std::size(pl::kSpots); ++i) {
        const auto& s = pl::kSpots[i];
        if (i) { const auto& b = pl::kSpots[i - 1]; CHECK(b.who < s.who || (b.who == s.who && b.cell < s.cell && is(b.first) == is(s.first) && is(b.second) == is(s.second))); }
        CHECK(s.who >> 24 < 100 && (s.who >> 16 & 0xFF) < 100 && (s.who & 0xFFFF) < 300);
        for (const auto* w : {&s.first, &s.second}) CHECK((!is(*w) && w->x == 0 && w->z == 0) || (std::hypot(w->x, w->z) < 75 && std::fabs(w->y) < 16));
        CHECK(is(s.first) || !is(s.second));                   // room for the second one only is written as room for the first
        if (is(s.second) && s.first.x != 0 && s.second.x != 0) CHECK(std::hypot(s.first.x - s.second.x, s.first.z - s.second.z) > 3);
        CHECK(pl::room(s.who) == (!is(s.first) ? 0u : !is(s.second) ? 1u : 8u));
        none += !is(s.first); one += is(s.first) && !is(s.second);
    }
    CHECK(none > 40 && one > 5);

    static const auto mine = own();
    pl::table() = mine;
    // How many goes by the enemy alone, wherever it stands by now.
    for (const auto& p : {kWalled, kOpen, kThere, mem::Vec3{NAN, 0, 0}, mem::Vec3{1e30f, 0, 0}}) {
        CHECK(!pl::beside(whoIs(4), p, 2, 1) && !pl::beside(whoIs(4), p, 2, 2) && pl::beside(whoIs(6), p, 2, 1) && pl::beside(0, p, 2, 3));
        CHECK(pl::beside(whoIs(7), p, 0, 1) && !pl::beside(whoIs(7), p, 0, 2) && pl::beside(whoIs(5), p, 0, 1) && pl::beside(whoIs(5), p, 0, 2));
    }
    CHECK(pl::beside(whoIs(7), kThere, 0, 1)->z == 511 && pl::beside(whoIs(7), kOpen, 0, 1)->z != kOpen.z + 11);
    CHECK(pl::beside(whoIs(5), kThere, 0, 2)->x == 509 && std::fabs(flat(*pl::beside(whoIs(5), kThere, 0, 1), kThere) - 6) < .01f);
    // It has come down a little, or been pushed: still found, on whatever side of a cell it stood.
    for (const float x : {-1.4f, 0.f, 1.4f}) for (const float y : {-2.9f, 0.f, 2.9f}) for (const float z : {-1.4f, 0.f, 1.4f}) {
        const mem::Vec3 p{kOpen.x + x, kOpen.y + y, kOpen.z + z};
        const auto a = pl::beside(whoIs(5), p, 0, 1), b = pl::beside(whoIs(5), p, 0, 2);
        CHECK(a && b && a->x == p.x && a->y == p.y + 1 && a->z == p.z + 20 && b->x == p.x - 20 && b->y == p.y + 2);
    }
    CHECK(!pl::spotOf(whoIs(5), {NAN, 0, 0}) && !pl::spotOf(whoIs(5), {1e30f, 0, 0}) && !pl::spotOf(whoIs(6), kOpen) && !pl::spotOf(whoIs(5), {kOpen.x + 40, kOpen.y, kOpen.z}));
    // The usual ones: as far as the body is wide, whatever the settings say.
    const mem::Vec3 p{10, 20, 30};
    for (const auto [radius, apart] : {std::pair{0.f, 6.f}, {2.f, 6.f}, {3.f, 7.f}, {18.f, 37.f}, {-1.f, 6.f}, {1e9f, 6.f}, {NAN, 6.f}}) for (unsigned n = 1; n < 8; ++n) {
        const auto a = pl::beside(whoIs(1), p, radius, n);
        CHECK(a && std::fabs(flat(*a, p) - apart) < .01f && a->y == 21);
    }
}
std::vector<cf::Foe> made(const Game& g) {
    std::vector<cf::Foe> v;
    for (const auto c : cf::charactersOf(g, cf::creatorSet(g))) if (const auto f = cf::read(g, c); f && f->ap > 0) v.push_back(*f);
    return v;
}
void copies() {
    Game g;
    const auto a = g.spawn(kKind, 1, 3100, 470, kWalled), b = g.spawn(kKind, 1, 3100, 470, kOpen);
    g.poke<uint64_t>(a + cf::off::Chr_Handle, kHere + 4); g.poke<uint64_t>(b + cf::off::Chr_Handle, kHere + 5);
    g.update(); g.update();
    cf::Reinforcements r;
    CHECK(r.plan(g, cf::enemies(g), {3, 1.3f, 1.f}) == 2);
    for (unsigned n = 0; n < 200 && !r.done(); ++n) { r.tick(g, n * 16); g.update(); }
    g.update();
    CHECK(r.done() && r.replicas().size() == 2 && r.replicas()[0].original == cf::read(g, b)->handle && r.replicas()[1].place == 2);
    CHECK(cf::read(g, a)->ap == 611 && cf::read(g, b)->ap == 611);  // no copy, but the AP of the squad
    const auto all = made(g);
    CHECK(all.size() == 2 && flat(all[0].position, {kOpen.x, 0, kOpen.z + 20}) < .1f && flat(all[1].position, {kOpen.x - 20, 0, kOpen.z}) < .1f);
    CHECK(r.atKnownPlaces() == 2 && r.withoutRoom() == 2);
    // Wide ones: the setting of their kind.
    Game wide;
    wide.poke<float>(Game::row + cf::off::Npc_Radius, 12.f);
    wide.spawn(31000000, 1, 3100, 470, {0, 0, 0}); wide.update(); wide.update();
    cf::Reinforcements w;
    CHECK(w.plan(wide, cf::enemies(wide), {2, 1, 1}) == 1);
    for (unsigned n = 0; n < 200 && !w.done(); ++n) { w.tick(wide, n * 16); wide.update(); }
    CHECK(made(wide).size() == 1 && std::fabs(flat(made(wide)[0].position, {}) - 25) < .1f);
}
// The script takes an enemy off the map and lets it out again.
void taken() {
    Game g;
    const auto me = Game::first + 0x8000000ull;
    g.block(me, 0x400); g.block(me + 0x10000, 0x400); g.block(me + 0x30000, 0x100);
    g.poke<uint64_t>(me, g.base() + mem::rva::PlayerInsVtable);
    g.poke<uint64_t>(me + mem::off::Chr_Modules, me + 0x10000); g.poke<uint64_t>(me + 0x10000 + mem::off::Mod_Physics, me + 0x30000);
    g.poke<uint64_t>(Game::wcm + mem::off::WCM_LocalPlayer, me);
    const auto a = g.spawn(31000000, 1, 3100, 470, {0, 0, 20}), b = g.spawn(31000000, 1, 3100, 470, {0, 0, 80});
    const auto place = uintptr_t(g.peek<uint64_t>(a + cf::off::Chr_Place)) + 8;
    g.update(); g.update();
    cf::Trial t(2);
    uint64_t now = 1000;
    const auto run = [&](uint64_t ms) { for (const auto end = now + ms; now < end; now += 16) { (void)t.step(g, now, true, 1); g.update(); } };
    const auto of = [&](uintptr_t c) { unsigned n = 0; const auto h = cf::read(g, c)->handle; for (const auto& f : made(g)) for (const auto& r : t.copies()) n += r.handle == f.handle && r.original == h; return n; };
    run(6000);
    CHECK(of(a) == 1 && of(b) == 1);
    g.poke<uint32_t>(place, 0x30404); run(1500);
    CHECK(of(a) == 1);                                         // for a moment only
    g.poke<uint32_t>(place, 0x404); run(1000); g.poke<uint32_t>(place, 0x30404); run(2000);
    CHECK(of(a) == 1);
    run(3500);
    CHECK(of(a) == 0 && of(b) == 1);
    const auto gone = g.removed.size();
    run(5000);
    CHECK(gone == 1 && g.removed.size() == 1);
    g.poke<uint32_t>(place, 0x404); run(6000);
    CHECK(of(a) == 1 && of(b) == 1 && t.copies().size() == 3 && t.copies()[2].number == 2 && t.copies()[2].place == 1);
    // The pilot is far from it, and nobody has taken it: nothing changes, however long that is.
    g.poke<uint32_t>(place, 0); g.place(a, {0, 0, 1100}); run(9000);
    CHECK(of(a) == 1 && of(b) == 1 && t.copies().size() == 3);
    g.poke<uint32_t>(place, 0x404); g.place(a, {0, 0, 20}); run(6000);
    CHECK(of(a) == 1 && of(b) == 1 && t.copies().size() == 3 && t.copies()[2].number == 2);
    // Taken while he is far, and let out again before he is back.
    g.poke<uint32_t>(place, 0x10000); g.place(a, {0, 0, 1100}); run(6000);
    CHECK(of(a) == 0);
    g.poke<uint32_t>(place, 0); run(6000);
    CHECK(of(a) == 0 && t.copies().size() == 3);
    g.poke<uint32_t>(place, 0x404); g.place(a, {0, 0, 20}); run(6000);
    CHECK(of(a) == 1 && of(b) == 1 && t.copies().size() == 4 && t.copies()[3].number == 3);
    // Shot down: its copy stays.
    g.poke<int32_t>(b + 0x20000 + cf::off::Data_Ap, 0); run(8000);
    CHECK(made(g).size() == 2);
}
void last() {
    Game g;
    const auto boss = g.spawn(41000100, 1, 4100, 9000, {}), other = g.spawn(42000000, 1, 4200, 9000, {});
    g.update(); g.update();
    CHECK(!cf::fallsAsLast(g, *cf::read(g, boss)));            // nothing to be read there
    for (const auto c : {boss, other}) { g.block(c + 0x90000, 0x1300); g.poke<uint64_t>(c + 0x10000 + cf::off::Mod_Behaviour, c + 0x90000); }
    CHECK(cf::fallsAsLast(g, *cf::read(g, boss)) && g.peek<uint8_t>(boss + 0x90000 + cf::off::Behaviour_Last) == 1);
    CHECK(!cf::fallsAsLast(g, *cf::read(g, other)) && !g.peek<uint8_t>(other + 0x90000 + cf::off::Behaviour_Last));
    g.poke<uint8_t>(boss + 0x90000 + cf::off::Behaviour_Last, 7);
    CHECK(!cf::fallsAsLast(g, *cf::read(g, boss)) && g.peek<uint8_t>(boss + 0x90000 + cf::off::Behaviour_Last) == 7);
}
}

int main() {
    table();
    copies();
    taken();
    last();
    std::puts("places: ok");
}
