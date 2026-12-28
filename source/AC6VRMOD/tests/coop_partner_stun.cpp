// The AC of another pilot is thrown here when its owner's is (coop_partner_stun.hpp), on the fake game: when the reaction
// of the game is asked for, what is written to the mark meanwhile, and that coopfoes::Reactions gives it to an AC that
// wears the shell of coopfire::Shell, and to no part of another type.
#include "coop_foes_game.hpp"
#include "coop_foes_reaction.hpp"
#include "coop_partner_stun.hpp"

namespace {
namespace cp = cooppartner;
using cf::Reactions;
Game* game;
struct Asked { uintptr_t chr{}; uint64_t handle{}; float x{}, z{}; };
std::vector<Asked> asked;
bool takes = true;
bool begin(const mem::Memory&, uintptr_t chr, uint64_t handle, float x, float z) { asked.push_back({chr, handle, x, z}); return takes; }

// The game's three functions, as in coop_foes_reaction.cpp.
std::vector<uintptr_t> taken;
void* make(void* h) { std::memset(h, 0, cf::off::Hit_Size); return h; }
void number(void* h) { auto* b = static_cast<uint8_t*>(h); b[cf::off::Hit_Result] = b[cf::off::Hit_NumberOwn]; }
void take(uintptr_t strain, void* h) {
    taken.push_back(strain);
    game->poke<uint8_t>(strain + 0x1000 + cf::off::React_Number, static_cast<uint8_t*>(h)[cf::off::Hit_Result]);
}
constexpr Reactions::Calls kCalls{&make, &number, &take};
Reactions reactions;
bool give(const mem::Memory&, uintptr_t chr, uint64_t handle, float x, float z) { return reactions.ask(chr, handle, x, z); }

struct Ac { uintptr_t chr{}, strain{}, react{}; uint64_t handle{}; };
// An AC made like that of another pilot; `table`: the table of its strain part.
Ac ac(Game& g, uintptr_t table) {
    Ac a{g.spawn(0, 0, 0, 9000, {0, 0, 60}, 10200000)};
    a.strain = a.chr + 0x90000; a.react = a.strain + 0x1000;
    g.block(a.strain, 0x2000);
    g.poke<uint64_t>(a.chr + 0x10000 + cf::off::Mod_Strain, a.strain); g.poke<uint64_t>(a.chr + 0x10000 + cf::off::Mod_React, a.react);
    g.poke<uint64_t>(a.strain, table); g.poke<uint64_t>(a.strain + 8, a.chr);
    g.poke<int32_t>(a.chr + 0x20000 + cf::off::Data_Ap, 9000);
    a.handle = g.peek<uint64_t>(a.chr + cf::off::Chr_Handle);
    return a;
}
uint8_t mark(const Game& g, const Ac& a) { return g.peek<uint8_t>(a.strain + cp::off::Gauge_Full); }
// The end of an update of that AC in the game: its motion sees the number and begins, the part is emptied; then our stage.
void update(Game& g, const Ac& a, uint64_t now) {
    if (g.peek<uint8_t>(a.react + cf::off::React_Number) >= 3) g.poke<uint8_t>(a.strain + cf::off::Strain_Down, 1);
    g.poke<uint8_t>(a.react + cf::off::React_Number, 0);
    reactions.after(g, kCalls, a.chr, now, 7);
}
cp::Strain strain(uint32_t full) { cp::Strain s; s.quick = 300; s.all = 700; s.lasting = 400; s.full = full; return s; }

// When it is asked for, and what goes to the mark.
void asks() {
    Game g; game = &g;
    static_assert(cf::off::Mod_Strain == coopfire::off::Mod_Damage && cf::off::Strain_Down == cp::off::Gauge_Full);
    const auto a = ac(g, g.base() + cf::rva::StrainVtable);
    cp::Stun s;
    uint64_t t = 1000;
    // Nothing that begins it: as it was told, also a full one.
    CHECK(s.step(g, a.chr, a.handle, strain(1), true, 0, nullptr, t) == strain(1) && s.step(g, a.chr, a.handle, strain(0), true, 0, nullptr, t) == strain(0));
    CHECK(s.step(g, a.chr, a.handle, strain(1), true, 0, nullptr, t) == strain(1) && asked.empty());
    // The first that is seen of it is full already: the middle of a reaction is not begun here.
    CHECK(s.step(g, a.chr, a.handle, strain(1), true, 0, begin, t) == strain(1) && asked.empty());
    CHECK(s.step(g, a.chr, a.handle, strain(0), true, 0, begin, t += 16) == strain(0) && asked.empty());
    // It becomes full: asked for once, from the front, and the mark here stays the game's until it has begun.
    const float yaw = .5f;
    CHECK(s.step(g, a.chr, a.handle, strain(1), true, yaw, begin, t += 16) == strain(0));
    CHECK(asked.size() == 1 && asked[0].chr == a.chr && asked[0].handle == a.handle && s.begun == 1 && !s.refused);
    CHECK(std::abs(asked[0].x + std::sin(yaw)) < 1e-6f && std::abs(asked[0].z + std::cos(yaw)) < 1e-6f && std::abs(std::hypot(asked[0].x, asked[0].z) - 1) < 1e-5f);
    for (int i = 0; i < 5; ++i) CHECK(s.step(g, a.chr, a.handle, strain(1), true, yaw, begin, t += 16) == strain(0));
    CHECK(asked.size() == 1);
    // The game has begun it: its mark is what was told, and nothing more is asked.
    g.poke<uint8_t>(a.strain + cp::off::Gauge_Full, 1);
    for (int i = 0; i < 100; ++i) CHECK(s.step(g, a.chr, a.handle, strain(1), true, yaw, begin, t += 16) == strain(1));
    // Over at its owner's a little before it is here: as before, the owner's value.
    CHECK(s.step(g, a.chr, a.handle, strain(0), true, yaw, begin, t += 16) == strain(0) && asked.size() == 1);
    g.poke<uint8_t>(a.strain + cp::off::Gauge_Full, 0);
    // Refused: asked again for a while, then not; and when the game makes nothing of it, the mark is the owner's again.
    takes = false; asked.clear();
    const auto from = t += 16;
    CHECK(s.step(g, a.chr, a.handle, strain(1), true, yaw, begin, t) == strain(0));
    while (t - from <= cp::Stun::kTries) CHECK(s.step(g, a.chr, a.handle, strain(1), true, yaw, begin, t += 16) == strain(0));
    const auto tries = asked.size();
    CHECK(tries > 5 && s.refused == tries && s.begun == 1);
    while (t - from + 16 <= cp::Stun::kWait) CHECK(s.step(g, a.chr, a.handle, strain(1), true, yaw, begin, t += 16) == strain(0));
    CHECK(asked.size() == tries);
    CHECK(s.step(g, a.chr, a.handle, strain(1), true, yaw, begin, t += 16) == strain(1) && asked.size() == tries);
    takes = true; asked.clear();
    CHECK(s.step(g, a.chr, a.handle, strain(0), true, yaw, begin, t += 16) == strain(0));
    // Full for a moment only: nothing is asked after it is over.
    takes = false;
    CHECK(s.step(g, a.chr, a.handle, strain(1), true, yaw, begin, t += 16) == strain(0) && asked.size() == 1);
    takes = true;
    CHECK(s.step(g, a.chr, a.handle, strain(0), true, yaw, begin, t += 16) == strain(0) && s.step(g, a.chr, a.handle, strain(0), true, yaw, begin, t += 16) == strain(0) && asked.size() == 1);
    asked.clear();
    // A wreck: as told, nothing asked, and when it is up again with a full gauge that is not a beginning.
    CHECK(s.step(g, a.chr, a.handle, strain(1), false, yaw, begin, t += 16) == strain(1) && asked.empty());
    CHECK(s.step(g, a.chr, a.handle, strain(1), true, yaw, begin, t += 16) == strain(1) && asked.empty());
    // Nothing was shown of the pilot for a while: the same.
    CHECK(s.step(g, a.chr, a.handle, strain(0), true, yaw, begin, t += 16) == strain(0));
    s.silent();
    CHECK(s.step(g, a.chr, a.handle, strain(1), true, yaw, begin, t += 16) == strain(1) && asked.empty());
    // No handle, a heading that is no number, a part that cannot be read: nothing is asked, and nothing but the owner's value where the mark is not known.
    CHECK(s.step(g, a.chr, a.handle, strain(0), true, yaw, begin, t += 16) == strain(0));
    CHECK(s.step(g, a.chr, 0, strain(1), true, yaw, begin, t += 16) == strain(1) && asked.empty());
    CHECK(s.step(g, a.chr, a.handle, strain(0), true, yaw, begin, t += 16) == strain(0));
    CHECK(s.step(g, a.chr, a.handle, strain(1), true, NAN, begin, t += 16) == strain(0) && asked.empty());
    CHECK(s.step(g, a.chr, a.handle, strain(0), true, yaw, begin, t += 16) == strain(0));
    CHECK(s.step(g, 0x1234, a.handle, strain(1), true, yaw, begin, t += 16) == strain(1) && asked.empty());
    // It was thrown here by itself before the owner's mark came: nothing is asked.
    CHECK(s.step(g, a.chr, a.handle, strain(0), true, yaw, begin, t += 16) == strain(0));
    g.poke<uint8_t>(a.strain + cp::off::Gauge_Full, 1);
    CHECK(s.step(g, a.chr, a.handle, strain(1), true, yaw, begin, t += 16) == strain(1) && asked.empty());
}

// With the game's own way of giving it (Reactions), on an AC that wears the shell.
void given() {
    Game g; game = &g;
    reactions.forget(0);
    // The game's table and the word before it; a copy with that word (the shell); one of another type; one without anything before it.
    const uintptr_t stock = g.base() + cf::rva::StrainVtable, tables = 0x7FF4E0000000;
    g.block(stock - 8, 0x100); g.poke<uint64_t>(stock - 8, 0x143000111);
    g.block(tables, 0x400);
    const uintptr_t shell = tables + 0x108, other = tables + 0x208;
    g.poke<uint64_t>(shell - 8, 0x143000111); g.poke<uint64_t>(other - 8, 0x143000222);
    const auto a = ac(g, shell), b = ac(g, other), c = ac(g, stock);
    CHECK(cf::isShelledStrain(g, a.strain) && !cf::isShelledStrain(g, b.strain) && !cf::isShelledStrain(g, c.strain) && !cf::isStrain(g, a.strain) && cf::isStrain(g, c.strain));
    CHECK(!cf::isShelledStrain(g, 0) && !cf::isShelledStrain(g, a.chr + 0x30000));
    uint64_t t = 5000;
    const auto frame = [&](const Ac& x, cp::Stun& s, uint32_t full) {
        // The controller's update of that AC (Squadron::act), then the end of the AC's update.
        s.step(g, x.chr, x.handle, strain(full), true, 0, give, t).put(g, x.chr);
        update(g, x, t);
        t += 16;
    };
    for (const auto& x : {a, c}) {
        cp::Stun s;
        taken.clear();
        const auto writes = [&] { return g.writes; };
        frame(x, s, 0); frame(x, s, 0);
        CHECK(taken.empty() && !mark(g, x) && g.peek<int32_t>(x.strain + cp::off::Gauge_Strain) == 700);
        // Full at its owner's: given at the end of this update, begun by the game in the next, and then the mark is there.
        frame(x, s, 1);
        CHECK(taken.size() == 1 && taken[0] == x.strain && !mark(g, x) && reactions.of(x.chr).state == Reactions::State::Given && s.begun == 1);
        frame(x, s, 1);
        CHECK(mark(g, x) == 1 && reactions.of(x.chr).state == Reactions::State::Down && taken.size() == 1);
        const auto quiet = writes();
        for (int i = 0; i < 90; ++i) frame(x, s, 1);
        CHECK(taken.size() == 1 && mark(g, x) == 1 && writes() == quiet && s.begun == 1);
        CHECK(g.peek<int32_t>(x.chr + 0x20000 + cf::off::Data_Ap) == 9000);
        // The game ends it here; its owner's ended, too.
        g.poke<uint8_t>(x.strain + cp::off::Gauge_Full, 0);
        frame(x, s, 0); frame(x, s, 0);
        CHECK(taken.size() == 1 && !mark(g, x));
    }
    // What happened before this set: the mark written first, and Reactions gives nothing to an AC that "staggers already".
    {
        taken.clear();
        strain(1).put(g, a.chr);
        CHECK(reactions.ask(a.chr, a.handle, 0, 1));
        update(g, a, t += 16);
        CHECK(taken.empty() && reactions.of(a.chr).state == Reactions::State::Down);
        g.poke<uint8_t>(a.strain + cp::off::Gauge_Full, 0);
    }
    // A part of another type is given nothing.
    {
        cp::Stun s;
        taken.clear();
        frame(b, s, 0); frame(b, s, 1); frame(b, s, 1);
        CHECK(taken.empty() && reactions.of(b.chr).state == Reactions::State::Refused && !mark(g, b));
    }
}
}  // namespace

int main() {
    asks(); given();
    std::puts("stun: asked for once when the owner's gauge becomes full, the mark left to the game until then, given through the shell, refused for another part ok");
    return 0;
}
