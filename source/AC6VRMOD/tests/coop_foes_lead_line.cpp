// The enemies that the leader's PC flies for the squad, as a pilot of another PC sees them, over a bad line: two PCs, and four of
// them with FoeLink beside it as addon.cpp has the two. Each check was a fault that a review of 2026-12-27 has shown.
#define main lead_main
#include "coop_foes_lead.cpp"
#undef main
#include "coop_foes_link.hpp"

namespace {
void stands(Pc& p, uintptr_t c, const mem::Vec3& at) { p.w.poke(c + 0x30000 + coopplace::off::Now, at); p.w.poke(c + 0x30000 + mem::off::Phys_Position, at); p.w.solid[c] = at; }
constexpr int32_t kFlyer = 41000100, kFlyerModel = 4100;

// 1. It flies at 60 m/s, and the same body goes a part slower on the other PC: how big are the single corrections that a pilot sees?
struct Seen { float most{}; double big{}; float apart{}; };
Seen smooth(bool ac, float speed, float part) {
    Two t;
    auto [h, g] = std::tie(t.host, t.guest);
    const auto a = h.foe({0, 30, 0}, ac ? kNpc : kFlyer, false, ac ? 0 : kFlyerModel), b = g.foe({0, 30, 0}, ac ? kNpc : kFlyer, false, ac ? 0 : kFlyerModel);
    unsigned frame = 0;
    const auto ai = [&] {
        const float p = float(++frame) * .016f * speed / 100;
        stands(h, a, {100 * std::sin(p), 30, 100 * std::cos(p) - 100});
        cp::Intent i; i.move = {std::cos(p), 0, -std::sin(p), 0};
        h.wants(a, i); lockOn(h, a, h.pilots[1].chr);
    };
    Seen s;
    std::optional<mem::Vec3> was;
    unsigned big = 0, all = 0;
    const auto look = [&] {
        const auto at = g.w.place(b);
        if (was && frame > 300) { const auto d = between(at, *was); s.most = std::max(s.most, d); big += d > .5f; ++all; s.apart = std::max(s.apart, g.link.counts().apart); }
        const auto i = cp::intent(g.w, b);
        mem::Vec3 to = at;                                     // its own way, by what it is asked for
        if (g.link.flies(b)) { to.x += i->move[0] * speed * part * .014f; to.z += i->move[2] * speed * part * .014f; }
        stands(g, b, to); was = to;
    };
    t.run(25000, ai, look);
    s.big = all ? big / (all * .014) : 0;
    return s;
}
// 2. A motion that is asked for once while nothing comes through for `hole` ms: does the other PC ever play it?
bool playsLater(uint64_t hole, uint64_t in) {
    Two t; t.loss = 0;
    auto [h, g] = std::tie(t.host, t.guest);
    const auto a = h.foe({0, 0, 0}, kFlyer, false, kFlyerModel), b = g.foe({0, 0, 0}, kFlyer, false, kFlyerModel);
    uint64_t press = ~0ull;
    bool seen = false;
    const auto ai = [&] {
        Wish w; w.move = {0, 0, .001f * float(nowMs % 900), 0}; w.states = {w.move, w.move};
        if (nowMs >= press && nowMs < press + 48) { w.bits[2] = 1ull << 20; w.numbers[20] = 77; }
        h.asks(a, w);
    };
    const auto look = [&] { if (const auto w = cf::wishOf(g.w, b)) seen |= w->pulls(20) && w->numbers[20] == 77; };
    t.run(2000, ai, look); CHECK(g.link.flies(b));
    press = nowMs + in; t.cut = true; t.run(hole, ai, look);
    t.cut = false; t.run(4000, ai, look);
    CHECK(g.link.flies(b));
    return seen;
}
// 3. The leader has begun the mission again. `later`: ms until the other PC is in its new world, too; it plays on in the old one for the first 3 s.
struct Again { bool mixed{}; float jump{}; uint64_t alone{}; };
Again again(uint64_t later) {
    Two t; t.loss = 0;
    auto [h, g] = std::tie(t.host, t.guest);
    const auto a = h.foe({0, 0, 0}, kFlyer, false, kFlyerModel), b = g.foe({0, 0, 0}, kFlyer, false, kFlyerModel);
    const auto ai = [&] { Wish w; w.move = {0, 0, 1, 0}; w.states = {w.move, w.move}; h.asks(a, w); };
    t.run(3000, ai); CHECK(g.link.flies(b));
    h.load = 101; h.body(a, kFlyerModel); stands(h, a, {400, 0, 0});
    const auto before = g.w.place(b);
    t.run(3000, ai);
    Again r;
    r.jump = between(before, g.w.place(b)); r.mixed = g.link.flies(b);
    g.playing = false; t.run(later - 3000, ai);
    g.load = 201; g.playing = true; g.body(b, kFlyerModel); stands(g, b, {0, 0, 0});
    const auto from = nowMs;
    t.run(300, ai);                                            // what it was in the old world is over by then
    while (!g.link.flies(b) && nowMs < from + 60000) t.run(50, ai);
    r.alone = nowMs - from;
    return r;
}
// 4. The other PC's enemies are not updated for a while (a film there) and the leader's shoots on: what is asked for in the first update after that?
int storm() {
    Two t; t.loss = 0;
    auto [h, g] = std::tie(t.host, t.guest);
    const auto a = h.foe({0, 0, 0}, kFlyer, false, kFlyerModel), b = g.foe({0, 0, 0}, kFlyer, false, kFlyerModel);
    unsigned frame = 0;
    const auto ai = [&] {
        Wish w; w.move = {0, 0, 1, 0}; w.states = {w.move, w.move};
        const unsigned n = ++frame / 40 % 8;                   // eight attacks, one after the other, 0.6 s apart
        if (frame % 40 < 3) { w.bits[2] = 1ull << n; w.numbers[n] = uint8_t(n + 1); }
        h.asks(a, w);
    };
    t.run(3000, ai); CHECK(g.link.flies(b));
    t.next[1] = nowMs + 5000;                                  // the network goes on
    int most = 0;
    t.run(6000, ai, [&] { if (const auto w = cf::wishOf(g.w, b)) most = std::max(most, std::popcount(w->bits[2] & 0xFFFFFFFF)); });
    return most;
}
// 7. The place that it is flown to, as the other PC works it out: at 60 m/s it should go on by .84 m in every 14 ms.
struct Even { double stops{}, jumps{}; float most{}; double delay{}; };
Even even(double loss, unsigned spread, int foes) {
    Two t; t.loss = 1;                                         // the other PC is only listened to here
    auto& h = t.host;
    std::vector<uintptr_t> all;
    for (int i = 0; i < foes; ++i) all.push_back(h.foe({0, 30, float(i) * 50}, kFlyer + i, false, kFlyerModel));
    std::mt19937 dice{9};
    struct Mail { uint64_t at; std::vector<uint8_t> bytes; };
    std::vector<Mail> way;
    cf::WishPlayback play;
    std::optional<float> was;
    unsigned frame = 0, steps = 0, stops = 0, jumps = 0;
    Even e;
    uint64_t next = nowMs, shown = nowMs;
    for (const auto end = nowMs + 30000; nowMs < end; ++nowMs) {
        if (nowMs >= next) {
            next += 16; ++frame;
            for (size_t i = 0; i < all.size(); ++i) { stands(h, all[i], {float(frame) * .96f, 30, float(i) * 50}); Wish w; w.move = {1, 0, 0, 0}; w.states = {w.move, w.move}; h.asks(all[i], w); }
            h.step(true);
            for (auto& b : h.link.packets(nowMs)) if (std::uniform_real_distribution<>(0, 1)(dice) >= loss) way.push_back({nowMs + 40 + dice() % spread, std::move(b)});
        }
        for (size_t i = 0; i < way.size();) if (way[i].at <= nowMs) {
            if (const auto p = cf::wishwire::decode(way[i].bytes)) for (const auto& l : p->lines) if (l.key.npc == kFlyer) (void)play.receive(l, nowMs);
            way.erase(way.begin() + ptrdiff_t(i));
        } else ++i;
        if (nowMs < shown) continue;
        shown += 14;
        const auto s = play.step(nowMs);
        if (!s.stand) { was.reset(); continue; }
        const float x = s.stand->at[0];
        if (was && frame > 600) { const float d = x - *was; ++steps; stops += d < .1f; jumps += d > 1.7f; e.most = std::max(e.most, d); }
        was = x;
    }
    e.stops = 100. * stops / steps; e.jumps = 100. * jumps / steps; e.delay = play.delay();
    return e;
}
// Some PCs with FoeLink, too, as addon.cpp has the two. Who leads is what each of them takes for the leader.
struct Many {
    std::vector<Pc*> pc;
    std::vector<std::unique_ptr<cf::FoeLink>> foes;
    std::vector<size_t> leader;
    std::vector<bool> here;
    std::vector<uint64_t> next;
    struct Mail { uint64_t at; size_t from, to; std::vector<uint8_t> bytes; };
    std::vector<Mail> way;
    std::mt19937 dice{5};
    bool lead = true, quiet = false;                           // quiet: the datagrams of LeadLink are lost
    explicit Many(size_t n) : leader(n, 0), here(n, true), next(n, 0) {
        for (size_t i = 0; i < n; ++i) {
            auto& p = *pc.emplace_back(new Pc);
            p.self = 7001 + i; p.load = 100 * uint32_t(i + 1);
            p.pilot(p.self, World::me, {float(i) * 20, 0, 50}, uint32_t(i));
            for (size_t k = 0; k < n; ++k) if (k != i) p.pilot(7001 + k, 0x7FF4F1000000 + k * 0x1000000, {float(k) * 20, 0, 50}, uint32_t(k));
            foes.push_back(std::make_unique<cf::FoeLink>());
        }
    }
    void run(uint64_t ms, const std::function<void(size_t)>& ai, const std::function<void(size_t)>& seen) {
        for (const auto end = nowMs + ms; nowMs < end; ++nowMs) {
            for (size_t k = 0; k < way.size();) if (way[k].at <= nowMs) {
                const auto m = std::move(way[k]); way.erase(way.begin() + ptrdiff_t(k));
                if (!here[m.to]) continue;
                const bool from = leader[m.to] == m.from;
                (void)foes[m.to]->hear(7001 + m.from, from, m.bytes, nowMs);
                if (lead) (void)pc[m.to]->link.hear(7001 + m.from, from, m.bytes, nowMs);
            } else ++k;
            for (size_t i = 0; i < pc.size(); ++i) if (here[i] && nowMs >= next[i]) {
                next[i] = nowMs + 15 + i;
                auto& p = *pc[i];
                ai(i);
                const bool leads = leader[i] == i;
                if (lead) p.link.update(p.w, {kMission, p.load, leads, {}, p.pilots, p.leads}, nowMs);
                std::vector<uint64_t> friends;
                for (const auto& f : p.pilots) if (f.id != p.self) friends.push_back(p.w.peek<uint64_t>(f.chr + cf::off::Chr_Handle));
                cf::FoeLink::Frame f; f.mission = kMission; f.load = p.load; f.leader = leads; f.friends = friends; f.self = p.self;
                if (lead) f.flown = [&p](uintptr_t c) { return p.link.flies(c); };
                foes[i]->update(p.w, f, nowMs);
                for (const auto c : p.foes) p.w.think(c);
                p.w.update();
                auto out = foes[i]->packets(p.load, nowMs);
                if (lead) for (auto& b : p.link.packets(nowMs)) if (!quiet) out.push_back(std::move(b));
                for (const auto& b : out) for (size_t k = 0; k < pc.size(); ++k) if (k != i && here[k]) way.push_back({nowMs + 40 + dice() % 25, i, k, b});
                if (seen) seen(i);
            }
        }
    }
};
// 5. The friend has fought it 300 m away from its post, the leader was too far off to have it out. Now the leader comes: where does the friend's go?
float comes(bool lead) {
    Many s(2); s.lead = lead;
    const mem::Vec3 post{0, 0, 0}, fight{300, 0, 0};
    const auto a = s.pc[0]->foe(post, kFlyer, false, kFlyerModel), b = s.pc[1]->foe(fight, kFlyer, false, kFlyerModel);
    CHECK(a == b);
    const auto out = [&](bool is) { auto& w = s.pc[0]->w; w.poke<uint8_t>(w.peek<uint64_t>(a + cf::off::Chr_Place) + cf::off::Place_State, is ? 4 : 2); };
    out(false);
    const auto ai = [&](size_t i) { Wish w; w.move = {0, 0, 1, 0}; w.states = {w.move, w.move}; s.pc[i]->asks(a, w); };
    s.run(4000, ai, {});
    CHECK(!s.pc[1]->link.flies(b));
    out(true);
    float most = 0;
    s.run(8000, ai, [&](size_t i) { if (i == 1) most = std::max(most, between(s.pc[1]->w.place(b), fight)); });
    if (lead) CHECK(s.pc[1]->link.flies(b));
    return most;
}
// 6. The leader goes in the middle of the fight; the two others hear of the new one 0.2 s and `late` ms later.
struct Change { uint64_t still{}; float jump{}; bool flown{}; };
Change changes(uint64_t late) {
    Many s(3);
    uintptr_t c{};
    for (auto* p : s.pc) c = p->foe({0, 0, 0});               // ACs: those are put nearer smoothly
    const auto ai = [&](size_t i) { Wish w; w.move = {0, 0, 1, 0}; w.states = {w.move, w.move}; s.pc[i]->asks(c, w); if (s.leader[i] == i) { auto at = s.pc[i]->w.place(c); at.z += .3f; stands(*s.pc[i], c, at); } };
    s.run(4000, ai, {});
    CHECK(s.pc[1]->link.flies(c) && s.pc[2]->link.flies(c));
    s.here[0] = false;
    const auto from = nowMs;
    Change r;
    uint64_t moved = nowMs;
    auto was = s.pc[2]->w.place(c);
    s.run(late + 6000, ai, [&](size_t i) {
        if (nowMs >= from + 200) s.leader[1] = 1;
        if (nowMs >= from + late) s.leader[2] = 1;
        if (i != 2) return;
        const auto at = s.pc[2]->w.place(c), d = mem::Vec3{at.x - was.x, at.y - was.y, at.z - was.z};
        const auto by = std::hypot(d.x, d.y, d.z);
        r.jump = std::max(r.jump, by);
        const auto w = cf::wishOf(s.pc[2]->w, c);
        if (!w || w->move[2] == 0) r.still = std::max(r.still, nowMs - moved); else moved = nowMs;
        was = at;
    });
    r.flown = s.pc[2]->link.flies(c) && !s.pc[1]->link.flies(c);
    return r;
}
// 8. The leader's word of it is gone, or the leader does not want this: FoeLink has it, near the leader's. And it is flown when there is one again.
void withoutWord() {
    for (const bool off : {false, true}) {
        Many s(4);
        uintptr_t c{};
        for (auto* p : s.pc) c = p->foe({0, 20, 0}, kFlyer, false, kFlyerModel);
        if (off) s.pc[0]->leads = [](const cf::Foe&) { return Rank::No; };
        float at = 0, most = 0, apart = 0;
        std::vector<std::optional<mem::Vec3>> was(4);
        const auto ai = [&](size_t i) {
            Wish w; w.move = {1, 0, 0, 0}; w.states = {w.move, w.move}; s.pc[i]->asks(c, w);
            if (!i) { at += .5f; stands(*s.pc[0], c, {at, 20, 0}); }
        };
        bool counts = false;
        const auto look = [&](size_t i) {
            if (!i) return;
            const auto is = s.pc[i]->w.place(c);
            if (counts) { if (was[i]) most = std::max(most, between(is, *was[i])); apart = std::max(apart, between(is, s.pc[0]->w.place(c))); }
            was[i] = is;
        };
        s.run(4000, ai, look);
        for (size_t i = 1; i < 4; ++i) CHECK(s.pc[i]->link.flies(c) == !off);
        counts = true;
        s.quiet = !off;                                        // only 0x5C is lost
        s.run(6000, ai, look);
        for (size_t i = 1; i < 4; ++i) CHECK(!s.pc[i]->link.flies(c) && s.pc[i]->ownAi(c) && !s.pc[i]->link.counts().odd);
        s.quiet = false;
        s.run(4000, ai, look);
        for (size_t i = 1; i < 4; ++i) CHECK(s.pc[i]->link.flies(c) == !off);
        std::printf("8. four PCs, %s: one update moves it %.1f m at most, %.1f m from the leader's\n", off ? "switched off by the leader" : "its word lost for 6 s", most, apart);
        CHECK(most < 6 && apart < 60);
    }
}
// 9. Which try of the squad it is, goes first: the leader's load is another number in each, and the squad's the same.
void rounds() {
    Two t; t.loss = 0;
    auto [h, g] = std::tie(t.host, t.guest);
    const auto a = h.foe({0, 0, 0}, kFlyer, false, kFlyerModel), b = g.foe({0, 0, 0}, kFlyer, false, kFlyerModel);
    const auto ai = [&] { Wish w; w.move = {0, 0, 1, 0}; w.states = {w.move, w.move}; h.asks(a, w); };
    h.round = g.round = 1;
    t.run(3000, ai); CHECK(g.link.flies(b));
    // The leader is in the next try, 400 m away. Here it is still the one before.
    h.load = 101; h.round = 2; h.body(a, kFlyerModel); stands(h, a, {400, 0, 0});
    t.run(3000, ai);
    CHECK(!g.link.flies(b) && std::fabs(g.w.place(b).x) < 1);
    // Here, too, long after: at once.
    g.playing = false; t.run(27000, ai);
    g.load = 201; g.round = 2; g.playing = true; g.body(b, kFlyerModel); stands(g, b, {0, 0, 0});
    t.run(600, ai);
    CHECK(g.link.flies(b) && std::fabs(g.w.place(b).x - 400) < 5);
    // This PC alone has loaded it once more, and it is the same try.
    g.load = 202; g.body(b, kFlyerModel); stands(g, b, {0, 0, 0});
    t.run(600, ai);
    CHECK(g.link.flies(b));
}
void effects(Pc& p, uintptr_t c, const std::vector<int32_t>& ids) {
    constexpr uintptr_t list = 0x7FF403000000;                 // of the only one on this PC
    if (!p.w.at(list, 8)) p.w.block(list, 0x1000);
    p.w.poke<uint64_t>(c + cf::off::Chr_Effects, list);
    p.w.poke<uint64_t>(list + cf::off::Effects_First, ids.empty() ? 0 : list + 0x100);
    for (size_t i = 0; i < ids.size(); ++i) {
        p.w.poke(list + 0x100 * (i + 1), ids[i]);
        p.w.poke<uint64_t>(list + 0x100 * (i + 1) + cf::off::Effect_Next, i + 1 < ids.size() ? list + 0x100 * (i + 2) : 0);
    }
}
// 10. A boss that dashes at up to `dash` m/s, climbs, and stands, while its body on the other PC does `part` of that by itself and sinks:
// how far from the way of the leader's is it there, a little later? In the game it was 5 m while it climbed, and up to 50 m in a dash.
struct Rides { float middle{}, most95{}, bend{}, own{}; int late{}; };
Rides rides(float part, double loss, float dash) {
    Two t; t.loss = loss;
    auto [h, g] = std::tie(t.host, t.guest);
    const auto a = h.foe({0, 30, 0}, kFlyer, false, kFlyerModel), b = g.foe({40, 30, 0}, kFlyer, false, kFlyerModel);
    std::vector<std::pair<uint64_t, mem::Vec3>> way, seen;
    mem::Vec3 at{0, 30, 0};
    float speed = 0;
    unsigned frame = 0;
    const auto ai = [&] {
        const unsigned k = ++frame % 300;                      // of 4.8 s: a dash, a climb, a dash back, and down
        const float want = k < 50 ? dash : k < 150 ? 9.f : k < 200 ? dash : 0.f, side = k < 150 ? 1.f : -1.f, up = k >= 50 && k < 150 ? 1.f : 0.f;
        speed += std::clamp(want - speed, -dash / 13, dash / 13);
        at.x += side * (1 - up) * speed * .016f; at.y += up * speed * .016f;
        if (k >= 200 && at.y > 30) at.y = std::max(30.f, at.y - .5f);  // down again
        stands(h, a, at); way.push_back({nowMs, at});
        Wish w; w.move = {side, 0, 0, 0}; w.states = {w.move, w.move}; h.asks(a, w);
    };
    t.run(30000, ai, [&] {
        auto is = g.w.place(b);
        CHECK(!frame || frame < 60 || g.link.flies(b));
        seen.push_back({nowMs, is});
        if (way.size() > 20) { const auto &p = way[way.size() - 14].second, &q = way[way.size() - 15].second; is.x += (p.x - q.x) * part; is.y += (p.y - q.y) * part - .05f; }
        stands(g, b, is);
    });
    const auto per = [](std::vector<float> v, double p) { std::sort(v.begin(), v.end()); return v[size_t(double(v.size() - 1) * p)]; };
    Rides r; r.middle = 1e9f;
    for (int lag = 40; lag < 700; lag += 10) {
        std::vector<float> d; size_t k = 0;
        for (const auto& [ms, x] : seen) if (ms > way.front().first + 3000) { while (k + 1 < way.size() && way[k + 1].first <= ms - uint64_t(lag)) ++k; d.push_back(between(x, way[k].second)); }
        if (const auto e = per(d, .95); r.middle > 1e8f || e < r.most95) r = {per(d, .5), e, 0, 0, lag};
    }
    std::vector<float> bends, owns;
    for (size_t k = 300; k < seen.size(); ++k) bends.push_back(between(seen[k].second, seen[k - 1].second));
    for (size_t k = 300; k < way.size(); ++k) owns.push_back(between(way[k].second, way[k - 1].second) * 14 / 16);
    r.bend = per(bends, 1); r.own = per(owns, 1);
    CHECK(!g.link.counts().odd);
    return r;
}
// 11. The shield of a boss (cf::kShieldMarks) breaks on one PC a moment before the other, or on one of them alone, or the word of the
// motion that raises it is lost. It is flown all the time; and told to raise it when only the leader's has it for long.
void shields() {
    const auto mark = cf::kShieldMarks[0];
    Two t; t.loss = 0;
    auto [h, g] = std::tie(t.host, t.guest);
    const auto a = h.foe({0, 0, 0}, kFlyer, false, kFlyerModel), b = g.foe({0, 0, 0}, kFlyer, false, kFlyerModel);
    bool fights = false;
    const auto ai = [&] { Wish w; w.move = {0, 0, 1, 0}; w.states = {w.move, w.move}; if (fights) { w.bits[2] = 1ull << 20; w.numbers[20] = 7; } h.asks(a, w); };
    unsigned told = 0; bool was = false; uint64_t held = 0, since = 0;
    const auto look = [&] {
        CHECK(!since || g.link.flies(b));
        const auto w = cf::wishOf(g.w, b);
        const bool is = w && w->pulls(mark.trigger) && w->numbers[mark.trigger] == mark.number;
        if (is && !was) { ++told; held = nowMs; }
        if (!is && was) CHECK(nowMs - held <= 80);             // a press as short as the AI's own
        was = is;
    };
    const auto shield = [&](Pc& p, uintptr_t c, bool up) { effects(p, c, up ? std::vector<int32_t>{8, mark.effect, 7} : std::vector<int32_t>{8, 7}); };
    shield(h, a, true); shield(g, b, true);
    t.run(2000, ai, look); since = nowMs;
    CHECK(h.link.counts().shields == 1 && g.link.counts().shields == 1 && !told);
    for (int n = 0; n < 4; ++n) {                              // it breaks on both, half a second apart, and is raised on both: nothing to tell
        shield(n % 2 ? h : g, n % 2 ? a : b, false); t.run(500, ai, look); shield(n % 2 ? g : h, n % 2 ? b : a, false);
        t.run(9000, ai, look); CHECK(!g.link.counts().shields);
        shield(h, a, true); t.run(400, ai, look); shield(g, b, true); t.run(1000, ai, look);
    }
    CHECK(!told);
    shield(h, a, false); t.run(9000, ai, look); CHECK(!told); shield(h, a, true);  // only the leader's broke: the one here keeps its own
    shield(g, b, false); fights = true; t.run(4000, ai, look); CHECK(!told);  // the leader's attacks go first
    fights = false; t.run(400, ai, look); CHECK(told == 1);
    t.run(10000, ai, look); CHECK(told == 3);                  // it did not take it: again, now and then
    shield(g, b, true); t.run(10000, ai, look); CHECK(told == 3 && g.link.counts().shields == 1 && !g.link.counts().odd);
}
}  // namespace

// The leader brakes during a burst of lost datagrams at full boss
// speed. Do not pop back by the distance predicted during that burst.
void bossBrakes(){
    for(unsigned missing:{8u,12u,16u}){
        Two t;t.loss=0;t.spread=1;
        auto& h=t.host;auto& g=t.guest;
        auto a=h.foe({0,30,0},kFlyer,false,kFlyerModel);
        auto b=g.foe({0,30,0},kFlyer,false,kFlyerModel);
        const int taken=g.w.taken;
        unsigned frame=0;
        float pos=0,old=0,peak=0;
        t.run(4700,[&]{
            ++frame;
            t.cut=frame>=125 && frame<125+missing;
            if(frame>60 && frame<125)pos+=10.56f;
            stands(h,a,{pos,30,0});
            Wish w;w.move={1,0,0,0};w.states={w.move,w.move};h.asks(a,w);
        },[&]{
            const float x=g.w.place(b).x;
            if(frame>76)peak=std::max(peak,std::abs(x-old));
            old=x;
        });
        std::printf("braking boss: missing %u frames, biggest step %.2f m, puts %d, off %.2f\n",missing,double(peak),g.w.taken-taken,double(std::abs(pos-old)));
        CHECK(peak<18 && std::abs(pos-old)<.1f && g.w.taken==taken);
    }
}

int main() {
    cp::Puppet::ends() = &Pc::ends;
    bossBrakes();
    for (const bool ac : {true, false}) for (const float part : {1.f, .95f, .85f, .7f}) {
        const auto s = smooth(ac, 60, part);
        std::printf("1. %s, 60 m/s, %2.0f %% of the speed here: the longest correction %.2f m, %.1f a second over 0.5 m, apart %.1f m at most\n", ac ? "an AC  " : "a boss ", part * 100, s.most, s.big, s.apart);
        CHECK(s.big < .2 && s.most < 1 && s.apart < 12);
    }
    for (const uint64_t hole : {100, 200}) CHECK(playsLater(hole, hole / 3));
    // An attack that was asked for in a longer hole is lost: known.
    for (const uint64_t later : {9000, 19000}) {
        const auto r = again(later);
        std::printf("3. without the number of the try, here %llu s later: in the old world %.0f m, on its own for %.1f s in the new one\n", static_cast<unsigned long long>(later / 1000), r.jump, double(r.alone) / 1000);
        CHECK(r.alone < 2000);
    }
    rounds();
    const int n = storm();
    std::printf("4. attacks in one update after five seconds without one: %d\n", n);
    CHECK(n <= 1);
    const float without = comes(false), with = comes(true);
    std::printf("5. the leader comes to a fight of a friend: moved %.0f m without this part, %.0f m with it\n", without, with);
    CHECK(with <= without + 20);
    for (const uint64_t late : {200, 1500}) {
        const auto r = changes(late);
        std::printf("6. another leader, heard of after %llu ms: stands for %.1f s at most, one update moves it %.1f m at most\n", static_cast<unsigned long long>(late), double(r.still) / 1000, r.jump);
        CHECK(r.flown && r.still < late + 1500 && r.jump < 5);
    }
    for (const auto& [loss, spread, foes, stops] : {std::tuple{0., 1u, 1, 1.}, {0., 25u, 1, 1.}, {.1, 25u, 1, 3.}, {0., 25u, 4, 2.}, {.1, 25u, 4, 5.}}) {
        const auto e = even(loss, spread, foes);
        std::printf("7. loss %2.0f %%, way 40 to %u ms, %d flown at 60 m/s: the place stands still in %.1f %% of the updates, goes too far in %.1f %%, %.1f m at most, delay %.0f ms\n", loss * 100, 40 + spread, foes, e.stops, e.jumps, e.most, e.delay);
        CHECK(e.stops <= stops);
    }
    withoutWord();
    // 660 m/s: in the game it was left up to 70 m behind in such a dash, and then put there at once (fit-lead6-2055-boss).
    for (const auto& [part, loss, dash] : {std::tuple{1.f, 0., 330.f}, {.5f, .1, 330.f}, {0.f, .1, 330.f}, {1.f, 0., 660.f}, {.5f, .1, 660.f}, {0.f, .1, 660.f}}) {
        const auto r = rides(part, loss, dash);
        std::printf("10. a boss, dashes of %.0f m/s, %3.0f %% of it by itself, loss %2.0f %%: %d ms later %.1f m off in the middle, %.1f at 95 %%; one update moves it %.1f m at most, the leader's %.1f\n", dash, part * 100, loss * 100, r.late, r.middle, r.most95, r.bend, r.own);
        // On a bad line the way back in time comes and goes by some 50 ms: 16 m at 330 m/s, along the way and not beside it.
        CHECK(r.middle < 2 && r.most95 < (loss > 0 ? 16.f : 4.f) * dash / 330 && r.late < 300 && r.bend < 2.5f * r.own);
    }
    shields();
    std::puts("coop foes lead line: ok");
}
