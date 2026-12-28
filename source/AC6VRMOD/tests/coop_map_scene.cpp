// The ACs of the friends stay in a scene that lasts (coop_map_scene.hpp, BACKLOG 208): the piece of the map they came out on is
// cleared away in the middle of a mission, and a part of theirs is dropped after that.
#include "coop_foes_game.hpp"
#include "coop_map_scene.hpp"
#include <set>

namespace {
namespace sc = ac6::coopscene;
constexpr uintptr_t kWorld = 0x7FF600000000, kFirst = 0x7FF600010000, kSecond = 0x7FF600020000;
struct Map {
    Game g;
    std::set<uintptr_t> scenes{kWorld, kFirst, kSecond};
    std::map<uintptr_t, uintptr_t> in;                         // a part of an AC, and its scene
    unsigned moves = 0, lost = 0;                              // lost: something was done to a scene that is gone. The game crashes there
    static inline Map* now = nullptr;
    Map() {
        now = this;
        for (const auto s : scenes) { g.block(s, 0x100); g.poke<uint64_t>(s, s + 0x80); g.poke<uint64_t>(s + 0x80, g.base() + 0x3000000); }
        g.poke<uint64_t>(Game::wcm + sc::off::WCM_Scene, kWorld);
    }
    void gone(uintptr_t scene) { scenes.erase(scene); g.poke<uint64_t>(scene, 0x1980); }  // as in the crash
    void into(uintptr_t part, uintptr_t scene) {
        if (in[part] == scene) return;
        lost += (in[part] && !scenes.contains(in[part])) + !scenes.contains(scene);
        in[part] = scene;
    }
    static void parts(uintptr_t set, uintptr_t scene) { now->g.poke<uint64_t>(set + sc::off::Parts_Scene, scene); for (int i = 0; i < 3; ++i) now->into(set + 0xA8 + 8 * i, scene); ++now->moves; }
    static void model(uintptr_t which, uintptr_t scene, uint8_t) { now->into(which, scene); now->g.poke<uint64_t>(which + 0x100 + sc::off::Drawn_Scene, scene); }
    static constexpr sc::Calls calls{&parts, &model};
    // As the game builds one (0x140B64290): the own one into the world's, any other into the one of the piece it stands on.
    void build(uintptr_t c, uintptr_t scene, bool shown = true) {
        const auto set = c + 0xA0000, body = c + 0xA2000;
        if (!g.at(set, 8)) { g.block(set, 0x1000); g.block(body, 0x400); }
        g.poke<uint64_t>(set, g.base() + sc::rva::PartsVtable);
        g.poke<uint64_t>(c + sc::off::Chr_Parts, set); g.poke<uint64_t>(c + sc::off::Chr_Model, body); g.poke<uint64_t>(body + sc::off::Model_Drawn, body + 0x100);
        parts(set, scene); --moves;
        g.poke<uint64_t>(c + sc::off::Chr_Scene, scene);
        if (shown) model(body, scene, 0); else { in[body] = 0; g.poke<uint64_t>(body + 0x100 + sc::off::Drawn_Scene, 0); }
    }
    // A weapon is thrown away (0x1410DF060): a new part, into the scene that the parts name.
    void drops(uintptr_t c) { static uintptr_t part = 0x100; into(part += 8, uintptr_t(g.peek<uint64_t>(c + 0xA0000 + sc::off::Parts_Scene))); }
};

void stays() {
    for (const bool kept : {false, true}) {
        Map a;
        const auto mate = a.g.spawn(0, 10801000, 0, 8000, {1, 0, 2}, 10800000, true), hidden = a.g.spawn(0, 10801000, 0, 8000, {5, 0, 2}, 10800000, true);
        a.build(mate, kFirst); a.build(hidden, kFirst, false);
        if (kept) for (int i = 0; i < 5; ++i) for (const auto c : {mate, hidden}) CHECK(sc::keep(a.g, c, Map::calls) == !i);
        CHECK(a.moves == (kept ? 2u : 0u) && !a.lost);
        a.drops(mate);
        CHECK(!a.lost);
        a.gone(kFirst);                                        // the film: the first piece of the map goes
        if (kept) for (const auto c : {mate, hidden}) CHECK(!sc::keep(a.g, c, Map::calls));
        a.drops(mate); a.drops(hidden);
        CHECK(a.lost == (kept ? 0u : 2u));                     // without it: the crash of 208
        if (!kept) continue;
        CHECK(a.in[mate + 0xA2000] == kWorld && a.in[hidden + 0xA2000] == 0 && a.g.peek<uint64_t>(hidden + sc::off::Chr_Scene) == kWorld);
        // Painted, or with other parts: the game builds it anew, and picks again.
        a.build(mate, kSecond);
        CHECK(sc::keep(a.g, mate, Map::calls) && !sc::keep(a.g, mate, Map::calls));
        a.gone(kSecond);
        a.drops(mate);
        CHECK(!a.lost);
    }
}
void leaves() {
    Map a;
    const auto own = a.g.spawn(0, 0, 0, 8000, {}, 1), foe = a.g.spawn(30201212, 30, 3020, 1000, {}, -1), mate = a.g.spawn(0, 10801000, 0, 8000, {}, 10800000, true);
    a.g.poke<uint64_t>(Game::wcm + mem::off::WCM_LocalPlayer, own);
    for (const auto c : {own, foe, mate}) a.build(c, kFirst);
    CHECK(!sc::keep(a.g, own, Map::calls) && !sc::keep(a.g, foe, Map::calls) && !sc::keep(a.g, 0, Map::calls) && !sc::keep(a.g, mate, {}));
    a.g.poke<uint64_t>(mate + 0xA0000 + sc::off::Parts_Scene, 0);  // still being built
    CHECK(!sc::keep(a.g, mate, Map::calls));
    a.g.poke<uint64_t>(mate + 0xA0000 + sc::off::Parts_Scene, kFirst);
    a.g.poke<uint64_t>(mate + 0xA0000, 0x1234);                    // not the parts of an AC
    CHECK(!sc::keep(a.g, mate, Map::calls));
    a.g.poke<uint64_t>(mate + 0xA0000, a.g.base() + sc::rva::PartsVtable);
    a.g.poke<uint64_t>(Game::wcm + sc::off::WCM_Scene, 0);         // no world
    CHECK(!sc::keep(a.g, mate, Map::calls) && !a.moves);
    a.g.poke<uint64_t>(Game::wcm + sc::off::WCM_Scene, kWorld);
    CHECK(sc::keep(a.g, mate, Map::calls) && a.moves == 1 && !a.lost);
    a.build(mate, kSecond);                                        // too late: nothing is done to what is gone
    a.gone(kSecond);
    CHECK(!sc::keep(a.g, mate, Map::calls) && a.moves == 1 && !a.lost);
}
}  // namespace
int main() {
    stays();
    leaves();
    std::puts("coop map scene: ok");
}
