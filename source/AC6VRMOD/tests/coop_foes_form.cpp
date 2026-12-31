// A boss with two forms, as the game plays it (model 4250, missions 4030 and 4035): an effect of the kind 0x8F keeps it at AP 1, and with
// AP 1 it changes its form by itself: 40 s in which nothing hurts it, then all of its AP is back, and the effect is gone. On one to four
// PCs, each with the fake game, over a bad line: the hits of all together end the first form on every PC, nobody's falls in it, and
// the second one is fought to the end by all. The same for a motion that keeps it from falling, and for everything that has neither.
#include "coop_foes_game.hpp"
#include "coop_foes_link.hpp"
#include <memory>
#include <random>
#include <set>

namespace {
using cf::FoeLink;
constexpr int32_t kMission = 4030, kAp = 40000;
constexpr uint64_t kFriend = 0xFFFFFFFF13B0007Full;
constexpr uintptr_t kEffects = 0x7FF700000000, kRows = 0x7FF700010000;
constexpr double kBack = 40.3, kFree = 40.66;                  // s after AP 1: motions 6579 to 6582, 14.47 s and 14.83 s in the last one
constexpr int kEffect = 3;                                     // its place among the others
constexpr uint64_t kKind = 1ull << 36;                         // one of the kind 0x8F is there
constexpr uintptr_t row(int i) { return kRows + uintptr_t(i) * 956; }  // the length of a row in the game's table
static_assert(row(kEffect) % 8 == 4);                          // and the one of this boss lies there like this, too

struct Pc {
    Game g;
    FoeLink link;
    cf::HitWatch hits;
    std::mt19937 rng;
    uintptr_t me{}, boss{};
    uint32_t load{};
    double t = 0, began = -1;                                  // s; when it began to change its form
    bool forms = true;                                         // it is that boss, and no other enemy
    int fellIn = 0, form = 1;                                  // the form it fell in
    bool away = false;                                         // still far from it: the game has it, but not out
    int lowest = kAp;                                          // the least AP of the first form
    explicit Pc(unsigned seed, uint32_t loaded) : rng(seed), load(loaded) {
        boss = g.spawn(42500000, 42500000, 4250, kAp, {0, 0, 200});
        me = 0x7FF500000000;
        g.block(me, 0x5000); g.block(me + 0x10000, 0x400); g.block(me + 0x30000, 0x100);
        g.poke<uint64_t>(me, g.base() + mem::rva::PlayerInsVtable); g.poke<uint64_t>(me + cf::off::Chr_Handle, 0xFFFFFFFF13800000ull);
        g.poke<uint64_t>(me + mem::off::Chr_Modules, me + 0x10000); g.poke<uint64_t>(me + 0x10000 + mem::off::Mod_Physics, me + 0x30000);
        g.poke<float>(me + 0x30000 + mem::off::Phys_Orientation + 12, 1.f);
        g.poke<uint64_t>(Game::wcm + mem::off::WCM_LocalPlayer, me);
        g.poke<uint64_t>(boss + cf::off::Chr_LastAttacker, mem::kNoHandle);
        // Its effects: eight, one of them of the kind. A row of the table says the kind.
        g.block(kEffects, 0x100 + 8 * 0x80); g.block(kRows, 8 * 0x400);
        for (int i = 0; i < 8; ++i) {
            g.poke<int32_t>(effect(i), 42502000 + i); g.poke<uint64_t>(effect(i) + 8, row(i));
            g.poke<uint64_t>(effect(i) + cf::off::Effect_Next, i < 7 ? effect(i + 1) : 0); g.poke<uint16_t>(row(i) + 0x15E, uint16_t(1500 + i));
        }
        g.poke<uint16_t>(row(kEffect) + 0x15E, uint16_t{0x8F});
        g.poke<uint64_t>(kEffects + cf::off::Effects_First, effect(0));
        g.poke<uint64_t>(boss + cf::off::Chr_Effects, kEffects);
        keeps(true);
        for (int i = 0; i < 3; ++i) g.update();
    }
    static uintptr_t effect(int i) { return kEffects + 0x100 + uintptr_t(i) * 0x80; }
    uint64_t myHandle() const { return g.peek<uint64_t>(me + cf::off::Chr_Handle); }
    int32_t ap() const { return g.peek<int32_t>(boss + 0x20000 + cf::off::Data_Ap); }
    void ap(int32_t v) { g.poke<int32_t>(boss + 0x20000 + cf::off::Data_Ap, v); }
    void bit(bool on) { g.poke<uint8_t>(boss + 0x20000 + cf::off::Data_Floors, on); }
    void keeps(bool on) { g.poke<uint32_t>(effect(kEffect) + 0x64, on ? 0u : 1u); g.poke<uint64_t>(kEffects + 0x28, 0x1111 | (on ? kKind : 0)); }
    void motion(bool on) { g.poke<uint32_t>(boss + 0x60000 + 0x20, on ? 2u : 0u); }
    // The game's question before a hit writes AP 0 (0x14082A290), read here in its own way.
    bool kept() const { return g.peek<uint8_t>(boss + 0x20000 + cf::off::Data_Floors) & 1 || g.peek<uint32_t>(boss + 0x60000 + 0x20) & 2 || !g.peek<uint32_t>(effect(kEffect) + 0x64); }
    void hurt(int32_t by, uint64_t who) {
        if (began >= 0 || away || cf::fallen(g, boss)) return;
        g.hit(&hits, boss, who, [&] { ap(std::max(ap() - by, kept() ? 1 : 0)); });
    }
    void again(uint32_t loaded) {                              // the mission is loaded once more
        load = loaded; began = -1; fellIn = 0; form = 1; lowest = kAp;
        ap(kAp); keeps(true); g.fell(boss, 0); g.poke<uint8_t>(boss + cf::off::Chr_Falls, uint8_t{0});
    }
    void update() {
        g.update();
        if (form == 1) lowest = std::min(lowest, ap());
        // AP 0 and the mark: its falling motion goes before the change of its form (state machine, place 627 after 563).
        if (cf::fallen(g, boss)) { if (!fellIn) fellIn = form; return; }
        if (!forms || away) return;
        if (form == 1 && began < 0 && ap() <= 1) began = t;
        if (began >= 0 && form == 1 && t - began >= kBack) { ap(kAp); form = 2; }
        if (began >= 0 && t - began >= kFree) { keeps(false); began = -1; }
    }
};
struct Mail { uint64_t due; int from, to; std::vector<uint8_t> bytes; };
struct Squad {
    std::vector<std::unique_ptr<Pc>> pc;
    std::vector<Mail> mail;
    std::mt19937 rng;
    double loss;
    uint64_t now = 5000;
    Squad(int n, double bad, unsigned seed) : rng(seed), loss(bad) { for (int i = 0; i < n; ++i) pc.push_back(std::make_unique<Pc>(seed * 16 + i, 11 + 7 * i)); }
    double chance() { return std::uniform_real_distribution<>(0, 1)(rng); }
    void run(double seconds, const std::function<void()>& play = {}, const std::function<bool()>& until = {}) {
        static constexpr uint64_t friends[]{kFriend};
        for (const auto end = now + uint64_t(seconds * 1000); now < end && !(until && until()); now += 16) {
            if (play) play();
            for (int i = 0; i < int(pc.size()); ++i) {
                auto& p = *pc[i];
                p.t = double(now) / 1000;
                p.update();
                FoeLink::Frame frame{kMission, p.load, i == 0, friends, {}, false, &p.hits, {}};
                frame.self = 100 + uint64_t(i);
                if (!p.away) p.link.update(p.g, frame, now);
                for (auto& b : p.link.packets(p.load, now)) for (int to = 0; to < int(pc.size()); ++to)
                    if (to != i && chance() >= loss) mail.push_back({now + 20 + rng() % 120, i, to, b});
            }
            for (size_t k = 0; k < mail.size();) if (mail[k].due <= now) {
                (void)pc[mail[k].to]->link.hear(100 + uint64_t(mail[k].from), mail[k].from == 0, mail[k].bytes, now);
                mail[k] = std::move(mail.back()); mail.pop_back();
            } else ++k;
        }
    }
    bool all(const std::function<bool(const Pc&)>& is) const { return std::all_of(pc.begin(), pc.end(), [&](const auto& p) { return is(*p); }); }
    // Everybody shoots it all the time, `each` AP four times a second.
    std::function<void()> fire(int32_t each) {
        return [this, each] { for (auto& p : pc) if (p->rng() % 15 == 0) p->hurt(int32_t(each / 2 + p->rng() % unsigned(each)), p->myHandle()); };
    }
};
int failed = 0;
void expect(bool is, const char* what, int n, unsigned seed) { if (!is) { ++failed; std::printf("FAILED: %s, %d PCs, seed %u\n", what, n, seed); } }

// All shoot until it is over. Nobody's falls in its first form, and it is over for all, once.
void together() {
    for (int n = 1; n <= 4; ++n) {
        int first = 0;
        double apart = 0;
        for (unsigned seed = 1; seed <= 24; ++seed) {
            Squad s(n, seed % 2 ? .2 : 0, seed);
            s.run(1);
            s.run(60, s.fire(900), [&] { return s.all([](const Pc& p) { return p.began >= 0 || p.fellIn; }); });
            s.run(kFree + 1);
            for (const auto& p : s.pc) { first += p->fellIn == 1; expect(!p->fellIn && p->form == 2, "falls in the first form", n, seed); if (p->fellIn) continue; expect(p->lowest == 1, "not at AP 1", n, seed); }
            // What the hits were too much for the first form is off the second one, for all alike.
            for (const auto& p : s.pc) { expect(p->ap() == s.pc[0]->ap() && (p->ap() > kAp * 8 / 10 || p->fellIn), "not the same AP", n, seed); apart = std::max(apart, double(kAp - p->ap())); }
            s.run(60, s.fire(900), [&] { return s.all([](const Pc& p) { return p.fellIn != 0; }); });
            expect(s.all([](const Pc& p) { return p.fellIn == 2; }), "not down in the second form", n, seed);
        }
        std::printf("%d PCs, 24 fights: %d fell in the first form, the second one began with %.0f AP less at most\n", n, first, apart);
    }
}
// One is far away while a friend does all of it, both forms: it changes there, too, and is down after that. The friend is not waited for.
void behind() {
    for (unsigned seed = 1; seed <= 6; ++seed) {
        Squad s(2, .2, 50 + seed);
        s.run(1);
        s.pc[1]->away = true;
        const auto alone = [&] { if (s.pc[0]->rng() % 6 == 0) s.pc[0]->hurt(900, s.pc[0]->myHandle()); };
        s.run(150, alone, [&] { return s.pc[0]->fellIn != 0; });
        expect(s.pc[0]->fellIn == 2 && s.pc[1]->ap() == kAp, "the friend's fight", 2, seed);
        s.pc[1]->away = false;
        s.run(3);
        expect(!s.pc[1]->fellIn && s.pc[1]->ap() == 1, "who comes late has not the first form", 2, seed);
        s.run(kFree + 2);
        expect(s.pc[1]->fellIn == 2, "who comes late is not through", 2, seed);
    }
}
// Out again after the first try: whole, in its first form, on every PC.
void onceMore() {
    Squad s(3, .1, 70);
    s.run(1);
    s.run(60, s.fire(900), [&] { return s.all([](const Pc& p) { return p.began >= 0 || p.fellIn; }); });
    s.run(12);
    for (auto& p : s.pc) p->again(p->load + 100);
    s.mail.clear();
    s.run(3);
    for (const auto& p : s.pc) expect(p->ap() == kAp && p->form == 1 && !p->fellIn, "not whole after the start again", 3, 70);
    s.run(60, s.fire(900), [&] { return s.all([](const Pc& p) { return p.began >= 0 || p.fellIn; }); });
    s.run(kFree + 1);
    expect(s.all([](const Pc& p) { return p.form == 2 && !p.fellIn; }), "no second form after the start again", 3, 70);
}
// Any other enemy: with an effect or a motion for a few seconds that keeps it from falling, what a friend has done waits at AP 1 so long,
// then it falls. With neither it falls at once, whatever else is on it; and a list that cannot be read keeps nobody alive.
void others() {
    enum class What { effect, motion, script, nothing, noList, loop };
    for (const auto what : {What::effect, What::motion, What::script, What::nothing, What::noList, What::loop}) {
        Squad s(2, .1, 90 + unsigned(what));
        for (auto& p : s.pc) { p->forms = false; p->keeps(false); }
        auto& p = *s.pc[1];
        if (what == What::noList) p.g.poke<uint64_t>(p.boss + cf::off::Chr_Effects, 0);
        if (what == What::loop) { p.g.poke<uint64_t>(kEffects + 0x28, kKind); p.g.poke<uint64_t>(Pc::effect(7) + cf::off::Effect_Next, Pc::effect(2)); }
        s.run(1);
        if (what == What::effect) p.keeps(true);
        if (what == What::motion) p.motion(true);
        if (what == What::script) p.bit(true);
        s.pc[0]->hurt(kAp + 500, s.pc[0]->myHandle());
        s.run(2, [&] { if (what <= What::script) p.hurt(50, p.myHandle()); });
        const bool waits = what <= What::script;
        expect(s.pc[0]->fellIn && (waits ? !p.fellIn && p.ap() == 1 && p.lowest == 1 : p.fellIn != 0), "what keeps it, or does not", int(what), 0);
        p.keeps(false); p.motion(false); p.bit(false);
        s.run(1);
        expect(p.fellIn != 0, "does not fall after that", int(what), 0);
    }
}
}  // namespace
int main() {
    together();
    behind();
    onceMore();
    others();
    if (failed) { std::printf("%d faults\n", failed); return 1; }
    std::puts("coop_foes_form: ok");
    return 0;
}
