// The bosses of a squad on two to four PCs, each with the fake game of coop_foes_game.hpp and the mission's script, over a
// bad line: as many as there should be, each with its gauge, whichever falls first; the mission goes on when all are down,
// on every PC, and never before; the second form the same.
#include "coop_foes_game.hpp"
#include "coop_pinned.hpp"
#include "coop_foes_link.hpp"
#include "coop_foes_trial.hpp"
#include "coop_boss_gauges.hpp"
#include <limits>
#include <random>
#include <set>
#include <string>

namespace {
using cf::FoeLink;
constexpr int32_t kMission = 2020, kName = 6010;
constexpr uintptr_t kFe = 0x7FF480000000, kText = 0x7FF481000000, kMe = 0x7FF500000000;
constexpr uint64_t kOwn = 0xFFFFFFFF13800000ull, kFriend = 0xFFFFFFFF13B0007Full;
struct Pc {
    Game g;
    cf::Trial trial;
    FoeLink link;
    cf::HitWatch hits;
    std::vector<uintptr_t> boss;                               // the mission's own
    std::map<uintptr_t, int> dying;
    std::set<uintptr_t> gone;
    uint32_t load{};
    uint64_t won{}, opens{};                                   // the script: when it went on; when it shows the gauges
    int forms = 0;                                             // how often the boss will come back
    unsigned handovers = 0, early = 0;
    uint64_t target = mem::kNoHandle;                          // whom the pilot has locked on to
    cf::Trial::Status status;
    std::function<void(uint64_t, bool)> also;                  // another part of the add-on, before the link: coop_foes_flown.cpp
    std::function<bool(uintptr_t)> flown;
    explicit Pc(unsigned pilots) : trial(pilots) {
        g.block(g.base() + cf::gauge::FeMan, 8); g.poke<uint64_t>(g.base() + cf::gauge::FeMan, kFe);
        g.block(kFe + cf::gauge::Places, 0x60);
        close();
        texts();
        g.block(kMe, 0x5000); g.block(kMe + 0x10000, 0x400); g.block(kMe + 0x30000, 0x100);
        g.poke<uint64_t>(kMe, g.base() + mem::rva::PlayerInsVtable); g.poke<uint64_t>(kMe + cf::off::Chr_Handle, kOwn);
        g.poke<uint64_t>(kMe + mem::off::Chr_Modules, kMe + 0x10000); g.poke<uint64_t>(kMe + 0x10000 + mem::off::Mod_Physics, kMe + 0x30000);
        g.poke<float>(kMe + 0x30000 + mem::off::Phys_Orientation + 12, 1.f);
        g.poke<uint64_t>(Game::wcm + mem::off::WCM_LocalPlayer, kMe);
    }
    ~Pc() { for (const auto& lent : cf::BossNames::kFree) cf::BossNames::back(g, lent.row); }
    // The names, as the game finds them: a gauge has the number of a row, the row the id of the machine; the pilot is behind it. The
    // rows of the bosses, and those without a text; the ids without a text, and those of the bosses.
    static constexpr std::array<std::array<uint32_t, 4>, 5> kGroups{{{0, 13, 22, 0}, {10, 54, 59, 0}, {16, 64, 69, 0}, {22, 114, 119, 0}, {28, 2000, 2059, 0}}};
    static constexpr int32_t textOf(int32_t name) noexcept { return 2000 + 10 * (name - kName); }
    uintptr_t rows{};
    uintptr_t row(int32_t name) const { return name >= kName && name < kName + 6 ? rows + (name - kName) * 0x400 : name >= 91000 && name <= 91070 && name % 10 == 0 ? rows + (6 + (name - 91000) / 10) * 0x400 : 0; }
    void texts() {
        std::vector<int32_t> ids;
        for (int32_t k = 0; k < 6; ++k) ids.push_back(kName + k);
        for (int32_t k = 0; k < 8; ++k) ids.push_back(91000 + 10 * k);
        rows = g.params(199, ids);
        for (const auto id : ids) g.poke<int32_t>(row(id), id >= 91000 ? id : textOf(id));
        g.poke<int32_t>(row(kName) + 4, 7);                    // its emblem
        g.block(g.base() + 0x4E256D8, 8); g.poke<uint64_t>(g.base() + 0x4E256D8, kText);
        g.block(kText, 0x1000);
        g.poke<uint32_t>(kText + 0x14, 40); g.poke<uint64_t>(kText + 0x08, kText + 0x100); g.poke<uint64_t>(kText + 0x100, kText + 0x200);
        const auto f = kText + 0x800;
        g.poke<uint64_t>(kText + 0x200 + 18 * 8, f);
        g.poke<uint32_t>(f + 0x08, 1); g.poke<uint32_t>(f + 0x0C, uint32_t(kGroups.size())); g.poke<uint64_t>(f + 0x18, f + 0x100);
        for (size_t i = 0; i < kGroups.size(); ++i) g.poke(f + 0x28 + i * 16, kGroups[i]);
        g.poke<uint64_t>(slot(2000), 0x500); g.poke<uint64_t>(slot(2001), 0x520); g.poke<uint64_t>(slot(2010), 0x540);
        const auto put = [&](uintptr_t a, std::wstring_view w) { for (size_t i = 0; i < w.size(); ++i) g.poke<wchar_t>(a + 2 * i, w[i]); };
        put(f + 0x500, L"BOSS ONE"); put(f + 0x520, L"PILOT"); put(f + 0x540, L"BOSS TWO");
    }
    static uintptr_t slot(int32_t id) noexcept { for (const auto& k : kGroups) if (uint32_t(id) >= k[1] && uint32_t(id) <= k[2]) return kText + 0x900 + (k[0] + uint32_t(id) - k[1]) * 8ull; return 0; }
    uint64_t offset(int32_t id) const { return slot(id) ? g.peek<uint64_t>(slot(id)) : 0; }
    std::wstring text(int32_t id) const {
        const auto from = kText + 0x800 + uintptr_t(offset(id));
        std::wstring w;
        if (id >= 2000 && offset(id)) for (wchar_t c{}; (c = g.peek<wchar_t>(from + w.size() * 2)) != 0;) w += c;
        else if (offset(id)) w = reinterpret_cast<const wchar_t*>(from);
        return w;
    }
    // What stands at a gauge with this number.
    std::wstring word(int32_t name) const {
        if (!row(name)) return L"";
        const auto id = g.peek<int32_t>(row(name));
        const auto pilot = text(id + 1);
        return text(id) + (pilot.empty() ? L"" : L" / " + pilot);
    }
    std::vector<std::pair<std::wstring, int32_t>> screen() const { std::vector<std::pair<std::wstring, int32_t>> v; for (const auto& [name, ap] : hud()) v.push_back({word(name), ap}); return v; }
    // 2003[11], as the game does it.
    void open(size_t i, uintptr_t c, int32_t name) {
        g.poke<uint64_t>(kFe + cf::gauge::Places + i * 0x20 + 8, g.peek<uint64_t>(c + cf::off::Chr_Handle)); g.poke<int32_t>(kFe + cf::gauge::Places + i * 0x20, name);
    }
    void close() const { for (size_t i = 0; i < 3; ++i) { g.poke<int32_t>(kFe + cf::gauge::Places + i * 0x20, -1); g.poke<uint64_t>(kFe + cf::gauge::Places + i * 0x20 + 8, ~0ull); } }
    // What the HUD shows: name and AP of every place whose enemy is there.
    std::vector<std::pair<int32_t, int32_t>> hud() const {
        std::vector<std::pair<int32_t, int32_t>> v;
        const auto all = cf::gauge::read(g);
        for (const auto& p : *all) for (const auto c : bodies()) if (g.peek<uint64_t>(c + cf::off::Chr_Handle) == p.handle) v.push_back({p.name, ap(c)});
        return v;
    }
    std::vector<uintptr_t> bodies(bool living = false) const {
        std::vector<uintptr_t> v;
        for (unsigned i = 0; i < g.count; ++i) { const auto c = Game::first + i * 0x100000ull; if (!gone.contains(c) && g.at(c, 8) && (!living || ap(c) > 0)) v.push_back(c); }
        return v;
    }
    int32_t ap(uintptr_t c) const { return gone.contains(c) ? 0 : g.peek<int32_t>(c + 0x20000 + cf::off::Data_Ap); }
    mem::Vec3 at(uintptr_t c) const { return g.place(c); }
    // The shield of a boss: it comes back by itself, all of it when it was broken, and nothing gets through while it is up.
    static constexpr uint32_t kPart = 0x80000;
    float most = 0;                                            // 0: these have none
    unsigned opened = 0;
    void shield(uintptr_t c) {
        const auto p = c + kPart;
        g.block(p, 0x100); g.poke<uint64_t>(c + 0x10000 + cf::off::Mod_Shield, p); g.poke<uint64_t>(p, g.base() + cf::rva::ShieldVtable);
        g.poke<uint64_t>(p + cf::off::Shield_Uses, p + cf::off::Shield_Row);
        g.poke<float>(p + cf::off::Shield_Most, most); g.poke<float>(p + cf::off::Shield_Now, most);
        g.poke<float>(p + cf::off::Shield_Pause, 3.f); g.poke<float>(p + cf::off::Shield_PauseBroken, 5.f);
    }
    void shields() {
        for (const auto c : bodies(true)) {
            const auto p = c + kPart;
            if (!g.at(p, 0x100)) { shield(c); continue; }
            auto now = g.peek<float>(p + cf::off::Shield_Now), wait = std::max(0.f, g.peek<float>(p + cf::off::Shield_Wait) - .016f);
            const bool broken = g.peek<uint8_t>(p + cf::off::Shield_State) == 1;
            if (broken && wait <= 0) { now = most; g.poke<uint8_t>(p + cf::off::Shield_State, 0); }
            else if (!broken && now <= 0) { wait = g.peek<float>(p + cf::off::Shield_PauseBroken); g.poke<uint8_t>(p + cf::off::Shield_State, 1); ++opened; }
            else if (!broken && wait <= 0) now = std::min(most, now + most * .004f);
            g.poke(p + cf::off::Shield_Now, now); g.poke(p + cf::off::Shield_Wait, wait);
        }
    }
    void hit(uintptr_t c, int32_t by, uint64_t who) {
        if (ap(c) <= 0) return;
        if (most > 0 && g.at(c + kPart, 0x100)) if (const auto up = g.peek<float>(c + kPart + cf::off::Shield_Now); up > 0) {
            g.hit(&hits, c, who, [&] { g.poke<float>(c + kPart + cf::off::Shield_Now, std::max(0.f, up - float(by))); g.poke<float>(c + kPart + cf::off::Shield_Wait, 3.f); });
            return;
        }
        const int32_t least = g.peek<uint8_t>(c + 0x20000 + 0x384) & 1;
        g.hit(&hits, c, who, [&] { g.poke<int32_t>(c + 0x20000 + cf::off::Data_Ap, std::max(least, ap(c) - by)); });
    }
    void update(uint64_t now, bool leader) {
        g.update();
        if (most > 0) shields();
        for (const auto c : bodies()) if (g.down(c) && ++dying[c] > 60 && !(forms && std::find(boss.begin(), boss.end(), c) != boss.end())) {
            g.poke<uint64_t>(uintptr_t(g.peek<uint64_t>(c + cf::off::Chr_Place)), 0); gone.insert(c);
        }
        if (opens && now >= opens) { for (size_t i = 0; i < boss.size(); ++i) open(i, boss[i], kName + int32_t(i)); opens = 0; }
        // The script goes on when the mission's own ones are down.
        if (!won && !boss.empty() && std::all_of(boss.begin(), boss.end(), [&](uintptr_t c) { return ap(c) <= 0; })) {
            won = now;
            early += unsigned(bodies(true).size());            // somebody of them still stands: too early
            close();
        }
        if (won && forms && now - won > 2500) {
            --forms; won = 0; opens = now + 300; dying.clear();
            for (const auto c : boss) g.poke<int32_t>(c + 0x20000 + cf::off::Data_Ap, g.peek<int32_t>(c + 0x20000 + cf::off::Data_ApMax));
        }
        status = trial.step(g, now, true, load);
        if (also) also(now, leader);
        static constexpr uint64_t friends[]{kFriend};
        FoeLink::Frame f{kMission, load, leader, friends, trial.copies()};
        f.hits = &hits;
        f.factor = [&](const cf::Foe& foe) { return trial.factor(foe); };
        f.waits = [&](const cf::Foe& foe) { return trial.waits(foe); };
        f.flown = flown;
        link.update(g, f, now);
        if (const auto h = trial.after(g, now, target)) { link.change(g, h->original, h->copy); ++handovers; }
    }
};
struct Mail { uint64_t due; int from, to; std::vector<uint8_t> bytes; };
struct Squad {
    std::vector<std::unique_ptr<Pc>> pc;
    std::vector<Mail> mail;
    std::mt19937 rng;
    double loss;
    uint64_t now = 5000;
    Squad(int n, double bad, unsigned seed, std::span<const cf::Kind> kinds, unsigned difficulty) : rng(seed), loss(bad) {
        for (int i = 0; i < n; ++i) {
            auto& p = *pc.emplace_back(std::make_unique<Pc>(difficulty));
            p.load = 11 + 7 * i;
            for (size_t k = 0; k < kinds.size(); ++k) p.boss.push_back(p.g.spawn(kinds[k].npc, kinds[k].think, kinds[k].model, 470, {float(80 * k), 0, 50}, kinds[k].chara));
            p.g.update(); p.g.update(); p.g.update();
        }
    }
    double chance() { return std::uniform_real_distribution<>(0, 1)(rng); }
    template<class T> const T& any(const std::vector<T>& v) { return v[rng() % v.size()]; }
    void run(int frames, const std::function<void(int)>& play = {}) {
        for (int f = 0; f < frames; ++f, now += 16) {
            if (play) play(f);
            for (int i = 0; i < int(pc.size()); ++i) {
                pc[i]->update(now, i == 0);
                for (auto& b : pc[i]->link.packets(pc[i]->load, now)) for (int to = 0; to < int(pc.size()); ++to)
                    if (to != i && chance() >= loss) mail.push_back({now + 20 + rng() % 120, i, to, b});
            }
            for (size_t k = 0; k < mail.size();) if (mail[k].due <= now) {
                (void)pc[mail[k].to]->link.hear(100 + uint64_t(mail[k].from), mail[k].from == 0, mail[k].bytes, now);
                mail[k] = std::move(mail.back()); mail.pop_back();
            } else ++k;
        }
    }
    // The same number of them, with the same AP, at the same places.
    void same(size_t living) const {
        for (const auto& p : pc) {
            CHECK(p->bodies(true).size() == living);
            for (const auto c : p->bodies(true)) {
                const auto v = p->at(c);
                bool found = false;
                for (const auto d : pc[0]->bodies(true)) { const auto w = pc[0]->at(d); found |= pc[0]->ap(d) == p->ap(c) && std::hypot(v.x - w.x, v.z - w.z) < 2; }
                CHECK(found);
            }
        }
    }
};
constexpr cf::Kind kOne[]{{4100, 41000100, 41000100, -1}};
constexpr cf::Kind kTwo[]{{3200, 32000000, 32001001, -1}, {3200, 32000200, 32001201, -1}};
constexpr cf::Kind kPilot[]{{0, 10201000, 10201000, 10200000}};
constexpr cf::Kind kLone[]{{6050, 60500010, 60501000, -1}};

// Whom each pilot shoots at: 0 the mission's own first, 1 the copies first, 2 anybody, 3 everybody at one until it is down,
// 4 one pilot only.
// `parts`: the most AP of an AC is what its parts give, whatever is written there; `row`: or its row of CharaInitParam.
void fight(int n, unsigned seed, int way, std::span<const cf::Kind> kinds, int forms, float shield = 0, int32_t parts = 0, bool row = false) {
    Squad s(n, seed % 3 * .15, seed, kinds, unsigned(n));
    const size_t each = n == 4 ? 3 : 2, all = each * kinds.size();
    for (auto& p : s.pc) { p->opens = s.now + 4000 + s.rng() % 600; p->forms = forms; p->most = shield; p->g.ofParts = parts; if (row) p->g.charaRows({10100000, 10200000, 10800000}); }
    s.run(220);
    for (const auto& p : s.pc) CHECK(p->bodies().size() == kinds.size());       // the entrance: nobody has been added yet
    for (int form = 0; form <= forms; ++form) {
        s.run(500);
        s.same(all);
        for (const auto& p : s.pc) {
            const auto h = p->hud();
            CHECK(h.size() == std::min<size_t>(3, all));
            for (const auto& [name, ap] : h) CHECK(cf::BossNames::mission(name) >= kName && cf::BossNames::mission(name) < kName + int32_t(kinds.size()) && ap == (n == 3 && (!parts || row) ? 611 : 470));
        }
        for (int guard = 0; guard < 400 && std::any_of(s.pc.begin(), s.pc.end(), [](const auto& p) { return !p->won; }); ++guard)
            s.run(20, [&](int f) {
                for (int i = 0; i < n; ++i) {
                    auto& p = *s.pc[i];
                    if ((f + 3 * i) % 10 || (way == 4 && i)) continue;
                    auto v = p.bodies(true);
                    if (v.empty()) continue;
                    const auto own = [&](uintptr_t c) { return std::find(p.boss.begin(), p.boss.end(), c) != p.boss.end(); };
                    std::stable_partition(v.begin(), v.end(), [&](uintptr_t c) { return own(c) == (way != 1); });
                    p.hit(way == 2 ? s.any(v) : v.front(), 17 + int32_t(s.rng() % 40), kOwn);
                    if (n > 1 && s.chance() < .3) p.hit(s.any(v), 11, kFriend);  // a friend's AC here: does not count
                }
            });
        uint64_t first = ~0ull, last = 0;
        for (const auto& p : s.pc) { CHECK(p->won && !p->early); first = std::min(first, p->won); last = std::max(last, p->won); }
        CHECK(last - first < 2500);
        for (const auto& p : s.pc) CHECK(p->hud().empty() && !p->status.stopped && (shield <= 0 || p->opened));
    }
    unsigned over = 0;
    for (const auto& p : s.pc) over += p->handovers;
    if (way == 0) CHECK(over >= unsigned(n) * (each - 1));     // the mission's own one was down first: it went on
    s.run(200);
    for (const auto& p : s.pc) CHECK(p->bodies(true).empty());
}
// The one that falls goes on where the copy was, and its empty gauge is the one that goes.
void seen() {
    Squad s(1, 0, 3, kOne, 2);
    auto& p = *s.pc[0];
    p.opens = s.now + 100;
    s.run(500);
    const auto boss = p.boss[0], copy = p.bodies(true).back();
    CHECK(boss != copy && p.hud().size() == 2);
    p.hit(copy, 100, kOwn);
    p.g.place(copy, {40, 3, 90});
    s.run(2);
    using Screen = std::vector<std::pair<std::wstring, int32_t>>;
    CHECK((p.screen() == Screen{{L"BOSS ONE / PILOT", 470}, {L"BOSS ONE 2 / PILOT", 370}}));
    CHECK(p.g.peek<int32_t>(p.row(cf::gauge::read(p.g)->at(1).name) + 4) == 7);  // with the emblem of the first
    p.hit(boss, 1000, kOwn);
    s.run(1);
    CHECK(p.handovers == 1 && p.ap(boss) == 370 && p.at(boss).x == 40 && p.at(boss).z == 90 && p.ap(copy) == 0 && p.at(copy).z == 50);
    CHECK(!p.won);
    CHECK((p.screen() == Screen{{L"BOSS ONE / PILOT", 0}, {L"BOSS ONE 2 / PILOT", 370}}));
    s.run(120);
    CHECK((p.screen() == Screen{{L"BOSS ONE 2 / PILOT", 370}}));
    // The last one falls like any boss.
    CHECK(!(p.g.peek<uint8_t>(boss + 0x20000 + 0x384) & 1));
    p.hit(boss, 1000, kOwn);
    s.run(1);
    CHECK(p.won && p.hud().empty());
    s.run(1);
    // The tables are as they were.
    for (const auto& lent : cf::BossNames::kFree) {
        for (int k = 0; k < 4; ++k) CHECK(!p.offset(lent.text + k));
        CHECK(p.g.peek<int32_t>(p.row(lent.row)) == lent.row && !p.g.peek<int32_t>(p.row(lent.row) + 4) && cf::BossNames::mission(lent.row) == lent.row);
    }
    CHECK(p.word(kName) == L"BOSS ONE / PILOT");
}
// The names alone: a boss without a pilot, one without any text, one that is no row; all of them in use; never the same row twice in a row.
void names() {
    using N = cf::BossNames;
    Pc p(2);
    const auto one = N::give(p.g, kName, 2), again = N::give(p.g, one, 3), two = N::give(p.g, kName + 1, 2);
    CHECK(p.word(one) == L"BOSS ONE 2 / PILOT" && p.word(again) == L"BOSS ONE 3 / PILOT" && p.word(two) == L"BOSS TWO 2" && N::mission(again) == kName && N::mission(two) == kName + 1);
    CHECK(N::give(p.g, kName + 2, 2) == kName + 2 && N::give(p.g, 77, 2) == 77 && N::give(p.g, kName, 1) == kName);
    // The fake table has room for five of the eight. Then it is the name without a number.
    CHECK(N::give(p.g, kName, 4) != kName && N::give(p.g, kName, 5) != kName && N::give(p.g, kName, 6) == kName);
    int32_t before = 0;
    for (const auto& lent : N::kFree) N::back(p.g, lent.row);
    for (int n = 0; n < 20; ++n) { const auto now = N::give(p.g, kName, 2); CHECK(now != kName && now != before); before = now; N::back(p.g, now); }
    // The game has put a text of its own there meanwhile: it stays.
    const auto mine = N::give(p.g, kName, 2);
    const auto text = p.g.peek<int32_t>(p.row(mine));
    p.g.poke<uint64_t>(Pc::slot(text), 0x540);
    N::back(p.g, mine);
    CHECK(p.offset(text) == 0x540 && !p.offset(text + 1) && p.g.peek<int32_t>(p.row(mine)) == mine);
    for (int n = 0; n < 12; ++n) { const auto now = N::give(p.g, kName, 2); CHECK(now != kName && now != mine); N::back(p.g, now); }
}
// Six bosses and three places. The one the pilot looks at for a while gets one, but none that was given just now.
void crowded() {
    Squad s(1, 0, 3, kTwo, 4);
    auto& p = *s.pc[0];
    p.opens = s.now + 100;
    s.run(600);
    CHECK(p.bodies(true).size() == 6 && p.hud().size() == 3);
    const auto shown = [&](uintptr_t c) { return cf::gauge::shown(p.g, p.g.peek<uint64_t>(c + cf::off::Chr_Handle)); };
    std::vector<uintptr_t> hidden;
    for (const auto c : p.bodies(true)) if (!shown(c)) hidden.push_back(c);
    CHECK(hidden.size() == 3 && shown(p.boss[0]) && shown(p.boss[1]));
    p.target = p.g.peek<uint64_t>(hidden[0] + cf::off::Chr_Handle);
    s.run(30);
    CHECK(!shown(hidden[0]));                                  // half a second
    s.run(40);
    CHECK(shown(hidden[0]) && p.hud().size() == 3 && shown(p.boss[0]) && shown(p.boss[1]));
    p.target = p.g.peek<uint64_t>(hidden[1] + cf::off::Chr_Handle);
    s.run(150);
    CHECK(!shown(hidden[1]) && shown(hidden[0]));              // the last one has been there for two seconds only
    s.run(150);
    CHECK(shown(hidden[1]) && !shown(hidden[0]));
}
// One of these: never more, with the AP of its table; and the difficulty switched off changes nothing at all.
void alone() {
    for (const unsigned pilots : {1u, 2u, 3u, 4u}) {
        Squad s(1, 0, 3, kLone, pilots);
        s.pc[0]->opens = s.now + 100;
        s.run(600);
        constexpr std::array ap{470, 1175, 1880, 2820};
        CHECK(s.pc[0]->bodies().size() == 1 && s.pc[0]->ap(s.pc[0]->boss[0]) == ap[pilots - 1] && s.pc[0]->hud().size() == 1);
        CHECK(!(s.pc[0]->g.peek<uint8_t>(s.pc[0]->boss[0] + 0x20000 + 0x384) & 1));
    }
    Squad off(3, .1, 5, kOne, 1);                              // three pilots, difficulty off: one boss as for one, and its AP is everybody's
    for (auto& p : off.pc) p->opens = off.now + 100;
    off.run(400);
    off.same(1);
    for (const auto& p : off.pc) CHECK(p->ap(p->boss[0]) == 470 && p->hud().size() == 1);
    off.pc[2]->hit(off.pc[2]->boss[0], 100, kOwn);
    off.run(120);
    for (const auto& p : off.pc) CHECK(p->ap(p->boss[0]) == 370);
}
// "Only stronger": the script lets the enemies out at another time on every PC, and the first pilot has nearly shot them
// down by then. What is taken off waits until they have their AP, so nobody's falls early; and the last points count for all.
void harder() {
    static constexpr cf::Kind kinds[]{{4100, 41000100, 41000100, -1}, {3020, 30201212, 30, -1}, {3020, 30201212, 30, -1}, {3020, 30201212, 30, -1}};
    constexpr std::array<std::array<int32_t, 2>, 3> most{{{1175, 940}, {1880, 1410}, {2820, 1880}}};  // of 470: the boss, the others
    std::array<int, 2> slowest{};
    for (int n = 2; n <= 4; ++n) for (unsigned seed = 1; seed <= 6; ++seed) {
        Squad s(n, seed % 3 * .15, seed, kinds, unsigned(n));
        const auto out = [](Pc& p, bool yes) { for (const auto c : p.boss) p.g.poke<uint32_t>(uintptr_t(p.g.peek<uint64_t>(c + cf::off::Chr_Place)) + 8, yes ? 0x404 : 0x30404); };
        for (auto& p : s.pc) { p->trial.squad(unsigned(n), true); out(*p, p == s.pc[0]); }
        s.run(30);
        const auto& want = most[size_t(n - 2)];
        for (size_t k = 0; k < 4; ++k) {
            CHECK(s.pc[0]->ap(s.pc[0]->boss[k]) == want[k ? 1 : 0]);
            s.pc[0]->hit(s.pc[0]->boss[k], want[k ? 1 : 0] - 40, kOwn);
        }
        std::vector<int> when;
        for (int i = 0; i < n; ++i) when.push_back(i ? 20 + int(s.rng() % 200) : 0);
        s.run(400, [&](int f) {
            for (int i = 1; i < n; ++i) if (f == when[size_t(i)]) out(*s.pc[size_t(i)], true);
            for (const auto& p : s.pc) for (const auto c : p->boss) CHECK(p->ap(c) > 0);
        });
        for (const auto& p : s.pc) {
            CHECK(p->bodies().size() == 4 && p->status.stronger == 4 && !p->status.originals && !p->status.again);
            for (const auto c : p->boss) CHECK(p->ap(c) == 40);
        }
        for (size_t k = 0; k < 4; ++k) s.pc[size_t(n - 1)]->hit(s.pc[size_t(n - 1)]->boss[k], 40, kOwn);
        // The packet that is lost comes again half a second later. Without losses 200 updates are more than enough.
        const auto over = [&] { return std::all_of(s.pc.begin(), s.pc.end(), [](const auto& p) { return p->bodies().empty() && p->won; }); };
        int took = 0;
        for (; !over() && took < (s.loss > 0 ? 500 : 200); took += 10) s.run(10);
        slowest[s.loss > 0] = std::max(slowest[s.loss > 0], took);
        if (!over()) for (const auto& p : s.pc) {
            std::printf("harder: %d PCs, seed %u, %d updates: %zu bodies, won %d, AP", n, seed, took, p->bodies().size(), p->won != 0);
            for (const auto c : p->boss) std::printf(" %d", p->ap(c));
            std::puts("");
        }
        std::fflush(stdout);
        CHECK(over());
    }
    std::printf("only stronger: down for all after %d updates at most, %d where packets are lost\n", slowest[0], slowest[1]);
}
// Enemies are added, and each has 1.3 times the AP. A friend has done more to his already than one for one pilot stands. It has the AP for all first:
// wherever between two looks it comes out, far from the pilot, and where there are too many for copies.
constexpr cf::Kind kSoldier[]{{3020, 30201212, 30, -1}};
void hardened() {
    const auto state = [](Pc& p, uintptr_t c, uint32_t is) { p.g.poke<uint32_t>(uintptr_t(p.g.peek<uint64_t>(c + cf::off::Chr_Place)) + 8, is); };
    ac6::coopnumbers::table.addedAp = {1.f, 1.3f, 1.3f};
    for (int n = 3; n <= 4; ++n) for (int at = 0; at < 64; at += 7) {
        Squad s(n, at % 3 * .1, unsigned(36 + at), kSoldier, unsigned(n));
        for (auto& p : s.pc) if (p != s.pc[0]) state(*p, p->boss[0], 0x30404);
        s.run(400);
        CHECK(s.pc[0]->ap(s.pc[0]->boss[0]) == 611);
        s.pc[0]->hit(s.pc[0]->boss[0], 500, kOwn);
        s.run(60 + at);
        for (auto& p : s.pc) state(*p, p->boss[0], 0x404);
        s.run(400, [&](int) { for (const auto& p : s.pc) CHECK(p->ap(p->boss[0]) > 0); });
        for (const auto& p : s.pc) CHECK(p->ap(p->boss[0]) == 111 && p->bodies(true).size() == (n == 4 ? 3u : 2u));
    }
    Squad s(3, 0, 37, kSoldier, 3);                              // 1.1 km from two of them, 60 m from the third
    for (auto& p : s.pc) { p->g.place(p->boss[0], {0, 0, 1100}); p->g.poke<mem::Vec3>(kMe + 0x30000 + mem::off::Phys_Position, {0, 0, p == s.pc[0] ? 1040.f : 0.f}); }
    s.run(400);
    for (const auto& p : s.pc) CHECK(p->ap(p->boss[0]) == 611 && p->bodies(true).size() == (p == s.pc[0] ? 2u : 1u));
    s.pc[0]->hit(s.pc[0]->boss[0], 500, kOwn);
    s.run(100);
    for (const auto& p : s.pc) CHECK(p->ap(p->boss[0]) == 111);
    // One of the three goes, and they fly the next part of the map: an enemy that is still there far away has the AP for two at once.
    Squad u(3, 0, 40, kSoldier, 3);
    for (auto& q : u.pc) { q->g.place(q->boss[0], {0, 0, 1100});  }
    u.run(400);
    for (const auto& q : u.pc) CHECK(q->ap(q->boss[0]) == 611);
    for (auto& q : u.pc) { q->trial.squad(2); q->load += 1; }
    u.run(400);
    for (const auto& q : u.pc) CHECK(q->ap(q->boss[0]) == 470);
    // More of them than there is room for copies, all near. The room is that of those that are planned: the first copy takes its time.
    const std::vector<cf::Kind> many(45, kSoldier[0]);
    Squad t(1, 0, 38, many, 3);
    auto& p = *t.pc[0];
    for (size_t k = 0; k < many.size(); ++k) p.g.place(p.boss[k], {float(10 * (k % 9)), 0, float(20 + 10 * (k / 9))});
    p.g.slow = true;
    t.run(260);
    CHECK(p.status.originals == cf::Trial::kMostReplicas);
    for (const auto c : p.boss) CHECK(p.ap(c) == 611);
    ac6::coopnumbers::table = kPinned;
}
// The most AP of an AC comes from its row (coop_foes_native.hpp, PilotRows): two of one row, and one of them comes out later. Each has it once,
// with what it has lost before; alone again they have what they had, and the row says what it said.
void byRow() {
    const std::array two{kPilot[0], kPilot[0]};
    for (const bool stronger : {false, true}) for (const bool gives : {false, true}) {
        Squad s(1, 0, 41, two, 3);
        auto& p = *s.pc[0];
        const auto a = p.boss[0], b = p.boss[1];
        const auto out = [&](bool yes) { p.g.poke<uint32_t>(uintptr_t(p.g.peek<uint64_t>(b + cf::off::Chr_Place)) + 8, yes ? 0x404 : 0x30404); };
        const auto said = [&](int i) { return p.g.peek<int32_t>(p.g.charas + i * 0x400 + cf::off::Chara_Ap); };
        const auto most = [&](uintptr_t c) { return p.g.peek<int32_t>(c + 0x20000 + cf::off::Data_ApMax); };
        p.g.ofParts = 470; p.g.gives = gives; p.g.charaRows({10100000, 10200000, 10800000});
        p.trial.squad(3, stronger); p.opens = s.now + 100;
        out(false);
        p.hit(a, 100, kOwn);
        const int32_t all = stronger ? 1880 : 611, more = all - 470;   // an enemy AC counts as a boss: 4 times for three
        s.run(400, [&](int) { CHECK(p.ap(a) == 370 || p.ap(a) == 370 + more); });
        CHECK(p.ap(a) == 370 + more && most(a) == all && said(1) == all && said(0) == -1 && said(2) == -1 && !p.status.again);
        CHECK(p.ap(b) == (gives ? all : 470));                 // not out yet
        out(true);
        s.run(300);
        CHECK(p.ap(b) == all && most(b) == all && p.ap(a) == 370 + more);
        for (const auto c : p.bodies(true)) CHECK(c == a || p.ap(c) == all);
        CHECK(p.bodies(true).size() == (stronger ? 2u : 4u));
        p.hit(b, 200, kOwn);
        p.trial.squad(1); p.load += 1;                         // the next part of the map, without the friends
        s.run(400);
        CHECK(p.ap(a) == 370 && p.ap(b) == 270 && most(a) == 470 && most(b) == 470 && said(1) == -1);
        p.trial.squad(3, stronger); p.load += 1;               // and with them again
        s.run(400);
        CHECK(p.ap(a) == 370 + more && p.ap(b) == 270 + more && said(1) == all);
        p.boss.clear();                                        // another mission, alone, without them: the row goes back all the same
        for (const auto c : {a, b}) p.g.poke<int32_t>(c + 0x20000 + cf::off::Data_Ap, 0);
        for (const auto c : p.bodies(true)) p.g.poke<int32_t>(c + 0x20000 + cf::off::Data_Ap, 0);
        p.trial.squad(1); p.load += 1;
        s.run(400);
        CHECK(said(1) == -1);
    }
    // The row of the own AC and that of the friends: nothing is written there. And one that has another AP than its row says does not go by it, as its copy does.
    for (const int what : {0, 1, 2}) {
        const std::array one{cf::Kind{0, 10201000, 10201000, what == 1 ? 10800000 : 10200000}};
        Squad s(1, 0, 42, one, 3);
        auto& p = *s.pc[0];
        p.g.ofParts = 470; p.g.charaRows({10200000, 10800000});
        if (what == 0) { p.g.block(kMe + 0xD0000, 0x1690); p.g.poke<uint64_t>(kMe + cf::off::Ac_Pilot, kMe + 0xD0000); p.g.poke<int32_t>(kMe + 0xD0000 + cf::off::Pilot_Chara, 10200000); }
        if (what == 2) p.g.poke<int32_t>(p.g.charas + cf::off::Chara_Ap, 5000), p.g.poke<int32_t>(p.boss[0] + 0xD0000 + cf::off::Pilot_Id, 10000040);
        p.opens = s.now + 100;
        s.run(400);
        CHECK(p.g.peek<int32_t>(p.g.charas + cf::off::Chara_Ap) == (what == 2 ? 6500 : -1) && p.g.peek<int32_t>(p.g.charas + 0x400 + cf::off::Chara_Ap) == -1 && p.ap(p.boss[0]) == 470);
    }
}
// An AC that comes out has another AP at first than its parts give. What it gets is worked out from the AP with its parts, whenever the look falls.
void early() {
    for (const bool stronger : {false, true}) for (int wait = 0; wait < 14; ++wait) {
        Squad s(1, 0, 43, kPilot, 3);
        auto& p = *s.pc[0];
        const auto a = p.boss[0];
        const auto out = [&](bool yes) { p.g.poke<uint32_t>(uintptr_t(p.g.peek<uint64_t>(a + cf::off::Chr_Place)) + 8, yes ? 0x404 : 0x30404); };
        p.g.ofParts = 470; p.g.bare = 400; p.g.charaRows({10100000, 10200000, 10800000});
        p.trial.squad(3, stronger);
        out(false);
        s.run(300 + wait * (stronger ? 1 : 5));                // the looks are 0.1 s and 1 s apart
        CHECK(p.ap(a) == 400 && p.g.peek<int32_t>(p.g.charas + 0x400 + cf::off::Chara_Ap) == -1);
        out(true); p.opens = s.now;                            // its gauge comes with it
        s.run(400);
        const int32_t all = stronger ? 1880 : 611;
        CHECK(p.g.peek<int32_t>(p.g.charas + 0x400 + cf::off::Chara_Ap) == all && p.g.peek<int32_t>(a + 0x20000 + cf::off::Data_ApMax) == all);
        for (const auto c : p.bodies(true)) CHECK(p.ap(c) == all);
    }
}
// The mission needs a place itself: it gets it, and ours goes to the next free one.
void places() {
    Squad s(1, 0, 3, kOne, 2);
    auto& p = *s.pc[0];
    p.opens = s.now + 100;
    s.run(500);
    const auto other = p.g.spawn(30201212, 30, 3020, 900, {5, 0, 60});
    p.open(1, other, 77);
    s.run(3);
    const auto all = *cf::gauge::read(p.g);
    CHECK(all[1].name == 77 && all[1].handle == p.g.peek<uint64_t>(other + cf::off::Chr_Handle) && all[0].name == kName && cf::BossNames::mission(all[2].name) == kName && all[2].handle != all[0].handle);
    p.close();                                                 // all three at once, as the script does it
    s.run(60);
    for (const auto& q : *cf::gauge::read(p.g)) CHECK(q.free());
    // A new map: nothing of ours is left.
    p.open(0, p.boss[0], kName);
    s.run(2);
    CHECK(p.hud().size() >= 2);
    p.load += 1;
    s.run(1);
    CHECK((*cf::gauge::read(p.g))[1].free() && (*cf::gauge::read(p.g))[2].free());
}
// A place that will not be written: the old way, it waits at AP 1 until the other one is down.
void refuses() {
    Squad s(1, 0, 3, kOne, 2);
    auto& p = *s.pc[0];
    p.opens = s.now + 100;
    s.run(500);
    const auto boss = p.boss[0], copy = p.bodies(true).back();
    p.g.refuse = boss + 0x30000 + mem::off::Phys_Position;
    p.hit(boss, 1000, kOwn);
    s.run(300);
    CHECK(!p.handovers && p.ap(boss) == 1 && p.ap(copy) == 470 && !p.won && p.status.waiting == 1);
    p.hit(copy, 1000, kOwn);
    s.run(2);
    p.hit(boss, 1000, kOwn);
    s.run(2);
    CHECK(p.won);
}
// One of these is made stronger as soon as it is out, wherever, and before its gauge is there. What a friend has done to his
// meanwhile waits for that: it falls for nobody before it falls for him.
void sooner() {
    for (int n = 2; n <= 4; ++n) {
        Squad s(n, .1, 21, kLone, unsigned(n));
        const auto out = [](Pc& p, bool yes) { p.g.poke<uint32_t>(uintptr_t(p.g.peek<uint64_t>(p.boss[0] + cf::off::Chr_Place)) + 8, yes ? 0x404 : 0x30404); };
        const int32_t most = std::array{1175, 1880, 2820}[size_t(n - 2)];
        for (auto& p : s.pc) { out(*p, p == s.pc[0]); p->g.place(p->boss[0], {0, 0, 5000}); }
        s.run(300);
        CHECK(s.pc[0]->ap(s.pc[0]->boss[0]) == most && s.pc[0]->hud().empty());
        s.pc[0]->hit(s.pc[0]->boss[0], most - 40, kOwn);
        s.run(60);
        for (auto& p : s.pc) out(*p, true);
        s.run(200, [&](int) { for (const auto& p : s.pc) CHECK(p->ap(p->boss[0]) > 0); });
        for (const auto& p : s.pc) CHECK(p->ap(p->boss[0]) == 40);
        s.pc[1]->hit(s.pc[1]->boss[0], 40, kOwn);
        s.run(200);
        for (const auto& p : s.pc) CHECK(p->bodies().empty() && p->won);
    }
}
// The first pilot meets the boss long before the others, and shoots one of them down before anybody else has seen a gauge.
// Nothing falls for the others before they have it, and then all of them are in the same fight.
void apart() {
    for (int n = 2; n <= 4; ++n) for (unsigned seed = 1; seed <= 4; ++seed) for (const bool repair : {false, true}) {
        Squad s(n, seed % 3 * .15, seed, repair ? std::span<const cf::Kind>(kPilot) : kOne, unsigned(n));
        const size_t each = n == 4 ? 3 : 2;
        const int32_t most = n == 3 ? 611 : 470;
        auto& first = *s.pc[0];
        first.opens = s.now + 100;
        s.run(500);
        CHECK(first.bodies(true).size() == each);
        first.hit(first.boss[0], 5000, kOwn);
        s.run(200, [&](int) { for (int i = 1; i < n; ++i) CHECK(s.pc[i]->ap(s.pc[i]->boss[0]) == 470 && !s.pc[i]->won); });
        CHECK(first.handovers == 1 && !first.won && first.bodies(true).size() == each - 1);
        for (int i = 1; i < n; ++i) s.pc[i]->opens = s.now + 100 + 700 * i;
        s.run(700);
        s.same(each - 1);
        for (const auto& p : s.pc) CHECK(!p->won && p->ap(p->boss[0]) == most);
        for (int guard = 0; guard < 300 && std::any_of(s.pc.begin(), s.pc.end(), [](const auto& p) { return !p->won; }); ++guard)
            s.run(20, [&](int f) { if (const auto i = f % 10; i < n) if (const auto v = s.pc[i]->bodies(true); !v.empty()) s.pc[i]->hit(s.any(v), 30, kOwn); });
        s.run(200);
        for (const auto& p : s.pc) CHECK(p->won && !p->early && p->bodies(true).empty());
    }
}
// A boss whose gauge is on another body: there is one of it, and both have as many times the AP, so the gauge says what is
// left of the boss. For one pilot, and in a mission where the same thing is only scenery, nothing is changed.
void standIn() {
    static constexpr cf::Kind ship[]{{6420, 64200000, 64200000, -1}, {9980, 99801022, 99801000, -1}};
    static constexpr cf::Kind scenery[]{{6420, 64200000, 0, -1}, {9980, 99801022, 99801000, -1}};
    CHECK(cf::isAlone(ship[0]) && !cf::isBoss(scenery[0]) && cf::standsFor(ship[1], ship[0]) && !cf::standsFor(ship[1], scenery[0]));
    for (const unsigned pilots : {1u, 2u, 3u, 4u}) for (const bool harder : {false, true}) {
        Squad s(1, 0, 3, ship, pilots);
        auto& p = *s.pc[0];
        p.trial.squad(pilots, harder);
        p.g.poke(p.boss[1] + cf::off::Chr_Team, cf::Team::None);
        s.run(600);
        const int32_t most = std::array{470, 1175, 1880, 2820}[pilots - 1];
        CHECK(p.bodies().size() == 2 && p.ap(p.boss[0]) == most && p.ap(p.boss[1]) == most);
        if (pilots > 1) {                                      // while it shows parts of the ship, too, and then the boss alone
            const auto shown = p.boss[1] + 0x20000 + cf::off::Data_Ap;
            p.g.poke<int32_t>(shown, most * 3 / 2);
            p.hit(p.boss[0], 100, kOwn);
            s.run(80);
            CHECK(p.ap(p.boss[0]) == most - 100 && p.ap(p.boss[1]) == most * 3 / 2);
            p.g.poke<int32_t>(shown, most);
            s.run(80);
            CHECK(p.ap(p.boss[0]) == most - 100 && p.ap(p.boss[1]) == most - 100);
        }
        Squad t(1, 0, 3, scenery, pilots);
        t.pc[0]->trial.squad(pilots, harder);
        t.run(600);
        CHECK(t.pc[0]->bodies().size() == 2 && t.pc[0]->ap(t.pc[0]->boss[1]) == 470 && t.pc[0]->ap(t.pc[0]->boss[0]) < 470 * 5);
    }
}
void placeIs(Pc& p, uintptr_t c, uint32_t is) { p.g.poke<uint32_t>(uintptr_t(p.g.peek<uint64_t>(c + cf::off::Chr_Place)) + 8, is); }
void pilotAt(Pc& p, float z) { p.g.poke<mem::Vec3>(kMe + 0x30000 + mem::off::Phys_Position, {0, 0, z}); }
constexpr uint32_t kOut = 0x404, kTaken = 0x30404, kFar = 0;   // far: as the game had it at 1118 m (fit-stands-42v)
constexpr cf::Kind kUsual[]{{3020, 30201212, 30, -1}};
// More of them than there is room for copies, all near. The pilot goes away from some of them: the others get the room.
void roomForNear() {
    const std::vector<cf::Kind> many(45, kUsual[0]);
    Squad t(1, 0, 38, many, 3);
    auto& p = *t.pc[0];
    for (size_t k = 0; k < many.size(); ++k) p.g.place(p.boss[k], {float(10 * (k % 9)), 0, float(20 + 10 * (k / 9))});
    p.g.slow = true;
    t.run(260);
    CHECK(p.status.originals == cf::Trial::kMostReplicas);
    for (size_t k = 1; k <= 5; ++k) { p.g.place(p.boss[k], {0, 0, 1100}); placeIs(p, p.boss[k], kFar); }  // the game is making the copy of the first one
    t.run(5 * 63 + 63);
    CHECK(p.status.originals == many.size());
}
// One pilot is a kilometre away for a while: the game has the enemies off on his PC, and the mission has not taken them. When he is back it is the same fight
// as the others'. If the mission does take them, they come back whole, with new copies.
void leftBehind() {
    for (int n = 2; n <= 4; ++n) for (const bool boss : {false, true}) for (const int who : {0, 1}) for (const uint32_t how : {kFar, kTaken}) {
        Squad s(n, 0, 39, boss ? std::span<const cf::Kind>(kOne) : kUsual, unsigned(n));
        const size_t each = n == 4 ? 3 : 2;
        for (auto& p : s.pc) p->opens = boss ? s.now + 100 : 0;
        s.run(600);
        s.same(each);
        const auto some = s.pc[1 - who]->bodies(true)[1];
        s.pc[1 - who]->hit(some, 200, kOwn);
        s.run(100);
        s.same(each);
        for (int i = 0; i < n; ++i) if (how == kTaken || i == who) for (const auto c : s.pc[i]->bodies(true)) placeIs(*s.pc[i], c, how);
        if (how == kFar) pilotAt(*s.pc[who], -1100);
        s.run(320);                                            // 5 s
        if (how == kFar) { s.pc[1 - who]->hit(some, 100, kOwn); s.run(100); }
        for (auto& p : s.pc) for (const auto c : p->bodies(true)) placeIs(*p, c, kOut);
        pilotAt(*s.pc[who], 0);
        if (boss && how == kTaken) for (auto& p : s.pc) p->open(0, p->boss[0], kName);
        s.run(700);
        s.same(each);
        for (const auto& p : s.pc) {
            int32_t least = 10000;
            unsigned last = 0;
            for (const auto c : p->bodies(true)) least = std::min(least, p->ap(c));
            for (const auto& r : p->trial.copies()) last = std::max(last, r.number);
            const int32_t whole = n == 3 ? 611 : 470;          // coop_pinned.hpp
            CHECK(least == (how == kFar ? whole - 300 : whole) && last == (how == kFar ? each - 1 : 2 * (each - 1)));
        }
    }
}
// These are there once, however many pilots there are, and others of the same model are not.
void once() {
    const cf::Reinforcements::Scale three{3, 1.f, 1.f};
    static constexpr cf::Kind one[]{{8145, 81450000, 81450000, -1}, {0, 12300000, 12301000, 12300000}, {0, 12200000, 12201000, 12200000}, {3150, 31501000, 31501011, -1}, {6420, 64200000, 0, -1}};
    static constexpr cf::Kind more[]{{3150, 31500000, 31501010, -1}, {0, 10201000, 10201000, 10200000}, {3020, 30201207, 30201216, -1}};
    for (const auto& k : one) CHECK(cf::Trial::copiesOf(k, three) == 1);
    for (const auto& k : more) CHECK(cf::Trial::copiesOf(k, three) == 3);
}
// Whom the mission's own one fights, its copies fight, from the beginning and when the script changes it.
void sides() {
    Squad s(2, .1, 3, kOne, 4);
    const auto all = [&](cf::Team t) { return std::all_of(s.pc.begin(), s.pc.end(), [&](const auto& p) {
        const auto v = p->bodies(true);
        return v.size() == 3 && std::all_of(v.begin(), v.end(), [&](uintptr_t c) { return p->g.template peek<cf::Team>(c + cf::off::Chr_Team) == t; }); }); };
    for (auto& p : s.pc) { p->opens = s.now + 100; p->g.poke(p->boss[0] + cf::off::Chr_Team, cf::Team::ThirdPower); }
    s.run(500);
    CHECK(all(cf::Team::ThirdPower));
    for (const auto& p : s.pc) for (const auto c : p->bodies(true)) CHECK((c == p->boss[0]) != ((p->g.peek<uint8_t>(c + cf::off::Chr_Changed) & 0x40) != 0));
    for (auto& p : s.pc) p->g.poke(p->boss[0] + cf::off::Chr_Team, cf::Team::Enemy2);
    s.run(80);                                                 // the next look, 1 s at most
    CHECK(all(cf::Team::Enemy2));
}
// The script takes an effect off its own one, as the fight begins. Its copies have it from the start, as it had, and lose it
// then; what else they have, and what it still has, stays.
void effects() {
    Squad s(1, 0, 3, kOne, 4);
    auto& p = *s.pc[0];
    p.opens = s.now + 100;
    s.run(500);
    const auto node = [](uintptr_t c, size_t n) { return c + 0x90000 + 0x100 + n * 0x80; };
    const auto give = [&](uintptr_t c, std::initializer_list<std::pair<int32_t, float>> all) {
        p.g.block(c + 0x90000, 0x100 + all.size() * 0x80);
        p.g.poke<uint64_t>(c + cf::off::Chr_Effects, c + 0x90000);
        p.g.poke<uint64_t>(c + 0x90000 + cf::off::Effects_First, node(c, 0));
        size_t n = 0;
        for (const auto& [id, left] : all) {
            p.g.poke<int32_t>(node(c, n), id); p.g.poke<float>(node(c, n) + cf::off::Effect_Left, left);
            p.g.poke<uint64_t>(node(c, n) + cf::off::Effect_Next, n + 1 < all.size() ? node(c, n + 1) : 0);
            ++n;
        }
    };
    const auto left = [&](uintptr_t c, size_t n) { return p.g.peek<float>(node(c, n) + cf::off::Effect_Left); };
    std::vector<uintptr_t> copies;
    for (const auto c : p.bodies(true)) if (c != p.boss[0]) copies.push_back(c);
    CHECK(copies.size() == 2);
    for (const auto c : copies) give(c, {{77, -1.f}, {2120700, -1.f}, {9995100, 2.f}, {2240500, -1.f}});
    s.run(80);                                                 // the list of its own one cannot be read
    for (const auto c : copies) CHECK(left(c, 1) == -1 && left(c, 3) == -1);
    give(p.boss[0], {{2120700, -1.f}, {2240500, -1.f}});
    s.run(80);
    for (const auto c : copies) CHECK(left(c, 0) == -1 && left(c, 1) == -1 && left(c, 2) == 2 && left(c, 3) == -1);
    give(p.boss[0], {{77, -1.f}});                             // just made anew: they come in a moment
    s.run(62);
    give(p.boss[0], {{2120700, -1.f}, {2240500, -1.f}});
    s.run(80);
    for (const auto c : copies) CHECK(left(c, 1) == -1 && left(c, 3) == -1);
    give(p.boss[0], {{2240500, -1.f}});                        // the order of the script
    s.run(160);
    for (const auto c : copies) CHECK(left(c, 0) == -1 && left(c, 1) == 0 && left(c, 2) == 2 && left(c, 3) == -1);
}
// The mission's own one is gone without having fallen: nobody of it is left behind, and nothing holds it any more. It comes
// back with as many as before, and falls like any other.
void leaves() {
    Squad s(1, 0, 3, kOne, 4);
    auto& p = *s.pc[0];
    p.opens = s.now + 100;
    s.run(500);
    CHECK(p.bodies(true).size() == 3);
    const auto boss = p.boss[0];
    const auto at = p.at(boss);
    const auto held = [&] { return (p.g.peek<uint8_t>(boss + 0x20000 + 0x384) & 1) != 0; };
    const auto copies = [&] { size_t n = 0; for (const auto& r : p.trial.copies()) if (const auto f = cf::read(p.g, r.chr); f && f->handle == r.handle && f->ap > 0) ++n; return n; };
    p.g.place(boss, {std::numeric_limits<float>::quiet_NaN(), 0, 0});
    s.run(150);
    CHECK(p.g.removed.empty() && held());                      // 2.4 s: it may come back
    s.run(600);
    CHECK(p.g.removed.size() == 2 && !held() && !copies());
    p.g.place(boss, at);
    s.run(600);
    CHECK(copies() == 2 && held());
    p.hit(boss, 1000, kOwn);
    s.run(100);
    CHECK(!p.won && p.handovers == 1);
    for (int guard = 0; guard < 20 && !p.won; ++guard) { for (const auto c : p.bodies(true)) p.hit(c, 1000, kOwn); s.run(20); }
    CHECK(p.won && !p.early);
}
// The copy has fallen through the ground. The mission's own one goes on there, and comes back when nobody gets at it.
void lonely() {
    Squad s(1, 0, 3, kOne, 2);
    auto& p = *s.pc[0];
    p.opens = s.now + 100;
    s.run(500);
    const auto boss = p.boss[0], copy = p.bodies(true).back();
    p.g.place(copy, {0, -900, 50});
    p.hit(boss, 1000, kOwn);
    s.run(2);
    CHECK(p.handovers == 1 && p.at(boss).y == -900 && p.ap(boss) == 470);
    s.run(3000);
    p.hit(boss, 10, kOwn);                                     // somebody does get at it: it stays
    s.run(3000);
    CHECK(p.at(boss).y == -900);
    s.now += 600000;                                           // a long pause is no time
    s.run(1000);
    CHECK(p.at(boss).y == -900);
    s.run(3000);
    CHECK(p.at(boss).y == 0 && p.at(boss).z == 50 && p.ap(boss) == 460 && !p.won);
    s.run(8000);
    CHECK(p.at(boss).y == 0);
    p.hit(boss, 1000, kOwn);
    s.run(2);
    CHECK(p.won);
}
// Taken back by the script for three seconds and shown again, while the game is still busy with others: as many as before,
// under numbers that are the same on every PC, wherever each of them was with its work.
void again() {
    for (const int hides : {0, 6, 14, 40, 300}) for (int back = 184; back <= 204; ++back) {   // shown again before, while and after its copies are taken away
        Squad s(2, 0, 3, kOne, 4);
        const auto out = [](Pc& p, bool yes) { p.g.poke<uint32_t>(uintptr_t(p.g.peek<uint64_t>(p.boss[0] + cf::off::Chr_Place)) + 8, yes ? 0x404 : 0x30404); };
        for (auto& p : s.pc) p->opens = s.now + 100;
        s.run(200);
        for (size_t i = 0; i < 2; ++i) for (int k = 0; k < 6; ++k) s.pc[i]->g.spawn(30201212, 30, 3020, 900, {float(20 + 8 * k), 0, 60});
        s.run(int(hides));
        for (auto& p : s.pc) out(*p, false);
        s.run(back);                                           // 2.94 to 3.26 s
        for (auto& p : s.pc) out(*p, true);
        s.run(900);
        for (const auto& p : s.pc) {
            std::set<uint32_t> numbers;
            for (const auto& r : p->trial.copies()) if (r.original == p->g.peek<uint64_t>(p->boss[0] + cf::off::Chr_Handle)) if (const auto f = cf::read(p->g, r.chr); f && f->handle == r.handle && f->ap > 0) numbers.insert(r.number);
            CHECK((numbers == std::set<uint32_t>{3, 4}) || (back < 192 && numbers == std::set<uint32_t>{1, 2}));
        }
    }
}
void shows(Pc& p, bool yes) { p.g.poke<uint32_t>(uintptr_t(p.g.peek<uint64_t>(p.boss[0] + cf::off::Chr_Place)) + 8, yes ? 0x404 : 0x30404); }
// The script of one PC takes the boss back while a friend still fights it, and there it is down by now. It comes back with its
// copy and is fought here, too: the hits of the friend do not bring it down before the copy is there.
void ahead() {
    for (const bool gauge : {true, false}) {
        Squad s(2, 0, 3, kOne, 2);
        auto &a = *s.pc[0], &b = *s.pc[1];
        for (auto& p : s.pc) p->opens = s.now + 100;
        s.run(500);
        shows(a, false);
        s.run(300);
        CHECK(a.bodies(true) == a.boss);                       // its copy is gone
        if (!gauge) a.close();
        for (int guard = 0; guard < 20 && !b.won; ++guard) { for (const auto c : b.bodies(true)) b.hit(c, 1000, kOwn); s.run(20); }
        CHECK(b.won && !b.early);
        s.run(60);
        shows(a, true);
        s.run(120);
        CHECK(!a.won && a.ap(a.boss[0]) > 0);
        if (!gauge) { CHECK(a.bodies(true) == a.boss); a.open(0, a.boss[0], kName); }
        s.run(300);
        CHECK(!a.won && a.bodies(true).size() == 1 + (a.handovers ? 0u : 1u));
        for (int guard = 0; guard < 20 && !a.won; ++guard) { for (const auto c : a.bodies(true)) a.hit(c, 1000, kOwn); s.run(20); }
        CHECK(a.won && !a.early);
    }
    // It never gets its gauge again: after a while it may fall.
    Squad s(2, 0, 3, kOne, 2);
    auto &a = *s.pc[0], &b = *s.pc[1];
    for (auto& p : s.pc) p->opens = s.now + 100;
    s.run(500);
    shows(a, false);
    s.run(300);
    a.close();
    for (int guard = 0; guard < 20 && !b.won; ++guard) { for (const auto c : b.bodies(true)) b.hit(c, 1000, kOwn); s.run(20); }
    shows(a, true);
    s.run(1200);
    CHECK(!a.won);
    s.run(200);
    CHECK(a.won);
}
// Shown again while its copies are being taken away: it goes on for a new one, never for one that is on its way out.
void onItsWay() {
    Squad s(1, 0, 3, kOne, 4);
    auto& p = *s.pc[0];
    p.opens = s.now + 100;
    s.run(500);
    CHECK(p.bodies(true).size() == 3);
    shows(p, false);
    for (int guard = 0; guard < 400 && !p.g.peek<int32_t>(Game::creator + cf::off::Cr_Next); ++guard) s.run(1);
    CHECK(p.g.removed.empty() && p.g.peek<int32_t>(Game::creator + cf::off::Cr_Next));
    shows(p, true);
    s.run(1);
    p.hit(p.boss[0], 1000, kOwn);                              // it is held from the first moment on
    CHECK(p.ap(p.boss[0]) == 1);
    for (int guard = 0; guard < 600 && !p.handovers; ++guard) { CHECK(!p.won); s.run(1); }
    CHECK(p.handovers == 1 && p.g.removed.size() == 2);
    s.run(200);
    CHECK(!p.won && p.bodies(true).size() == 2);
}
// The AC of a friend stands under the handle that a copy had: it is no enemy, whoever still has it in a list.
void friendsAc() {
    Squad s(1, 0, 3, kPilot, 2);
    auto& p = *s.pc[0];
    p.opens = s.now + 100;
    s.run(500);
    CHECK(p.trial.copies().size() == 1);
    const std::array<uint64_t, 1> it{p.trial.copies()[0].handle};
    FoeLink link;
    FoeLink::Frame f{kMission, 5, true, {}, p.trial.copies()};
    link.update(p.g, f, 1000);
    CHECK(link.counts().foes == 2);
    f.friends = it;
    link.update(p.g, f, 1016);
    CHECK(link.counts().foes == 1);
    FoeLink other;
    other.update(p.g, f, 1000);
    CHECK(other.counts().foes == 1);
    // And before it is known whose AC that is: the copy is in the list no more.
    FoeLink third;
    f.friends = {};
    third.update(p.g, f, 1000);
    CHECK(third.counts().foes == 2);
    f.copies = {};
    third.update(p.g, f, 1016);
    CHECK(third.counts().foes == 1);
}
// It cannot be read for a moment, or the map changes and it is still there: it is not held for ever.
void lost() {
    for (const bool map : {false, true}) {
        Squad s(1, 0, 3, kOne, 2);
        auto& p = *s.pc[0];
        p.opens = s.now + 100;
        s.run(500);
        const auto boss = p.boss[0], copy = p.bodies(true).back();
        const auto held = [&] { return (p.g.peek<uint8_t>(boss + 0x20000 + 0x384) & 1) != 0; };
        CHECK(held());
        if (map) { p.load += 1; s.run(1); CHECK(!held()); continue; }
        const auto at = p.at(boss);
        p.g.place(boss, {std::numeric_limits<float>::quiet_NaN(), 0, 0});
        s.run(3);
        p.g.place(boss, at);
        s.run(3);
        p.hit(copy, 1000, kOwn);
        s.run(3);
        CHECK(!held());
        p.hit(boss, 1000, kOwn);
        s.run(2);
        CHECK(p.won);
    }
    // Gone, and something else is in its memory: what looks like our bit there stays, then, as the boss comes back with other
    // memory, and as the map changes.
    Squad s(1, 0, 3, kOne, 2);
    auto& p = *s.pc[0];
    p.opens = s.now + 100;
    s.run(500);
    const auto at = p.boss[0] + 0x20000;
    const auto bit = [&] { return (p.g.peek<uint8_t>(at + 0x384) & 1) != 0; };
    CHECK(bit());
    p.g.poke<uint64_t>(at, 0x1234);
    s.run(300);
    CHECK(bit());
    const auto other = p.boss[0] + 0x90000;
    p.g.block(other, 0x400);
    for (unsigned i = 8; i < 0x400; i += 8) p.g.poke<uint64_t>(other + i, p.g.peek<uint64_t>(at + i));
    p.g.poke<uint64_t>(other, p.g.base() + cf::rva::DataVtable); p.g.poke<uint8_t>(other + 0x384, 0);
    p.g.poke<uint64_t>(p.boss[0] + 0x10000 + mem::off::Mod_Data, other);
    s.run(3);
    CHECK(bit());
    p.load += 1;
    s.run(1);
    CHECK(bit());
}
}  // namespace

int main() {
    CHECK(cf::isAlone(kLone[0]) && !cf::isAlone(kOne[0]) && !cf::isAlone({6250, 62501000, 62500000, -1}));
    for (const auto& k : cf::kBosses) if (k.chara >= 0) CHECK(cf::npcOfMade(k.think, k.chara) == k.npc);  // a copy of an AC says no NpcParam
    names();seen(); alone(); harder(); sooner(); lost(); apart(); lonely(); again(); ahead(); onItsWay(); friendsAc(); places(); refuses(); crowded();
    hardened(); byRow(); early();
    standIn(); once(); sides(); effects(); leaves();
    roomForNear(); leftBehind();
    unsigned fights = 0;
    for (int n = 2; n <= 4; ++n) for (unsigned seed = 1; seed <= 4; ++seed) for (int way = 0; way <= 4; ++way) {
        fight(n, seed, way, kOne, 1); fight(n, seed, way, kPilot, 0); fight(n, seed, way, kTwo, 0);
        // With a shield that comes back: much of it, and so little that every volley breaks it.
        fight(n, seed, way, kOne, 0, 300); fight(n, seed, way, kTwo, 0, 40);
        fight(n, seed, way, kPilot, 0, 0, 470); fight(n, seed, way, kPilot, 0, 0, 470, true);
        fights += 7;
    }
    std::printf("coop foes boss: %u fights of 2 to 4 PCs, all bosses down before the mission goes on ok\n", fights);
}
