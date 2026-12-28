// The bosses of a squad (coop_foes_boss.cpp: two to four PCs, each with the fake game, the mission's script, copies, gauges, forms,
// shields and a bad line) with the AIs of the leader's PC alone (coop_foes_lead.hpp). The mission still goes on, on every PC, when
// all of them are down there, and never before; nobody stays behind; and what falls is flown until it falls.
//   coop_foes_flown [FIRST LAST]
#define main bosses_main
#include "coop_foes_boss.cpp"
#undef main
#include "coop_foes_lead.hpp"

namespace {
namespace cp = cooppartner;
using cf::LeadLink;
using cf::Wish;
uint64_t clockMs_ = 0;
uint64_t clockMs() { return clockMs_; }

// One PC's part of it. The controllers lie in the memory of its fake game, at addresses that no other PC has: a Puppet is found by them.
struct Flown {
    static constexpr size_t kRequest = 0x33480;
    static inline uintptr_t free_ = 0x7FF600000000;
    static inline std::map<uintptr_t, Flown*> whose;           // by controller
    Pc& p;
    const unsigned number;
    std::unique_ptr<LeadLink> link = std::make_unique<LeadLink>(&clockMs, &empty);
    std::map<uintptr_t, cp::Controls> parts;                   // by body
    std::set<uintptr_t> puppets;                               // flown from outside in the last update
    unsigned most = 0, fell = 0, asked = 0;                    // flown at once; fallen while it was flown; updates of a puppet
    Flown(Pc& pc, unsigned n) : p(pc), number(n) {
        const auto table = p.g.base() + cp::rva::AiControllerVt - 8;
        p.g.block(table, cp::off::Vt_Size + 8);
        p.also = [this](uint64_t now, bool leads) { step(now, leads); };
        p.flown = [this](uintptr_t c) { return link->flies(c); };
    }
    // The puppets go with their map: nothing of the program knows them any more.
    ~Flown() {
        link->update(p.g, {kMission, p.load + 1}, clockMs_);
        for (const auto& [c, k] : parts) whose.erase(k.controller);
        p.also = {}; p.flown = {};
    }
    // As the game's own ones: 0x1407113E0, and the end of every update.
    static void empty(void* controller) {
        const auto at = reinterpret_cast<uintptr_t>(controller);
        const auto w = whose.find(at);
        CHECK(w != whose.end());
        auto& g = w->second->p.g;
        const auto req = at + 0x1000;
        g.poke(at + 0x10, std::array<uint8_t, 0x20>{});
        for (const auto to : cf::off::Ctl_States) g.poke(at + to, std::array<float, 4>{});
        g.poke<uint8_t>(at + cf::off::Ctl_Orders, 0);
        g.poke(req + cp::off::Req_Before, g.peek<std::array<uint64_t, 5>>(req + cp::off::Req_Now));
        g.poke(req + cp::off::Req_Now, std::array<uint64_t, 5>{});
        g.poke(req + cf::off::Req_Numbers, Wish{}.numbers);
    }
    static void ends(void*, const cp::Puppet::Seconds*) {}
    void wire(uintptr_t c) {
        auto& g = p.g;
        const cp::Controls k{free_, free_ + 0x1000, c};
        free_ += 0x40000;
        g.block(k.controller, 0x300); g.block(k.request, kRequest);
        g.poke<uint64_t>(k.controller, g.base() + cp::rva::AiControllerVt); g.poke<uint64_t>(k.request, g.base() + cp::rva::RequestVt);
        g.poke<uint64_t>(c + 0x10000 + cp::off::Mod_Request, k.request);
        const auto ctrl = c + 0x50000, steps = c + 0x60000, turn = c + 0x78000;
        g.block(ctrl, 0x700); g.block(steps, 0xA0); g.block(turn, 0x100);
        g.poke<uint64_t>(ctrl, g.base() + (g.peek<uint64_t>(c) == g.base() + cf::rva::EnemyVtable ? cp::rva::EnemyCtrlVt : mem::rva::ChrCtrlVtable)); g.poke<uint64_t>(ctrl + mem::off::Ctrl_Owner, c);
        g.poke<uint64_t>(ctrl + mem::off::Ctrl_MoveCtrl, k.controller); g.poke<uint64_t>(ctrl + cp::off::Ctrl_Steps, steps);
        g.poke<uint8_t>(ctrl + cf::off::Ctrl_Runs, 0xF);
        g.poke<uint64_t>(c + 0x10000 + mem::off::Mod_Turn, turn); g.poke<uint64_t>(turn, g.base() + mem::rva::TurnVtable);
        g.poke<float>(turn + mem::off::Turn_BaseSpeed, 90.f);
        g.poke(c + 0x30000 + mem::off::Phys_Orientation, std::array<float, 4>{0, 0, 0, 1});
        parts[c] = k;
        whose[k.controller] = this;
    }
    [[nodiscard]] bool ownAi(uintptr_t c) const { return p.g.peek<uint64_t>(parts.at(c).controller) == p.g.base() + cp::rva::AiControllerVt; }
    // The bodies that stand, as every PC names them. Whose AP a body has goes with its part (Bosses::takeOver), what it does with the
    // body: two PCs may differ for the moment between one hit and its word, not for long.
    [[nodiscard]] std::set<std::pair<uint64_t, uint32_t>> stand() const {
        std::set<std::pair<uint64_t, uint32_t>> is;
        for (const auto c : p.bodies(true)) {
            const auto handle = p.g.peek<uint64_t>(c + cf::off::Chr_Handle);
            const auto& all = p.trial.copies();
            const auto r = std::find_if(all.begin(), all.end(), [&](const auto& x) { return x.handle == handle; });
            if (r == all.end()) is.emplace(handle, 0); else is.emplace(r->original, r->number);
        }
        return is;
    }
    uint64_t unlike{}, longest{};                              // since when another one stands here than at the leader's
    // Inside the update of the own AC, after the copies are made and before FoeLink, as addon.cpp has it. Then the enemies' own updates.
    void step(uint64_t now, bool leads) {
        auto& g = p.g;
        clockMs_ = now;
        const auto all = p.bodies(true);
        for (const auto c : all) if (!parts.contains(c)) wire(c);
        for (const auto c : puppets) if (std::find(all.begin(), all.end(), c) == all.end()) ++fell;
        const LeadLink::Pilot own[]{{1000 + number, kMe}};
        link->update(g, {kMission, p.load, leads, p.trial.copies(), own, [](const cf::Foe& f) { return cf::rankOf(kMission, f.kind, 3); }}, now);
        puppets.clear();
        for (const auto c : all) {
            const auto& k = parts.at(c);
            if (ownAi(c)) {                                    // its AI: in a circle, another one on every PC, and it shoots now and then
                const float way = float(now % 1000000) * .0005f + float(number) * 2 + float((c >> 20) & 15);
                const mem::Vec3 dir{std::cos(way), 0, std::sin(way)};
                const auto at = g.place(c);
                g.place(c, {at.x + dir.x * .08f, at.y, at.z + dir.z * .08f});
                Wish w;
                w.move = {dir.x, 0, dir.z, 0}; w.states = {w.move, w.move};
                if (now / 16 % 90 < 3) { w.bits[2] = 1ull << 20; w.numbers[20] = uint8_t(1 + now / 1440 % 200); }
                empty(reinterpret_cast<void*>(k.controller));
                CHECK(cp::ask(g, k, w.intent()) && cf::askMore(g, k, w));
            } else {
                puppets.insert(c); ++asked;
                reinterpret_cast<void(**)(void*, float)>(g.peek<uint64_t>(k.controller))[cp::off::Vt_Update / 8](reinterpret_cast<void*>(k.controller), 1 / 60.f);
            }
        }
        CHECK(!leads || puppets.empty());
        most = std::max(most, unsigned(puppets.size()));
    }
};
struct Pilot { double strength{}, every{}, nextFall{1e9}, upAt{}, cutAt{1e9}, cutEnd{}, rate{1}, owed{}, stall{}, shot{}; int likes{}; bool down{}; };

struct Told { bool bad{}; double apart{}, unlike{}; unsigned flown{}, fell{}, odd{}, handovers{}; float far_{}; };
Told evening(unsigned seed) {
    std::mt19937 r(seed * 7919);
    const auto of = [&](double a, double b) { return std::uniform_real_distribution<>(a, b)(r); };
    const auto yes = [&](double part) { return of(0, 1) < part; };
    const int n = 2 + int(r() % 3), what = int(r() % 3);
    const auto kinds = what == 0 ? std::span<const cf::Kind>(kOne) : what == 1 ? std::span<const cf::Kind>(kTwo) : std::span<const cf::Kind>(kPilot);
    Squad s(n, of(0, .35), seed, kinds, unsigned(n));
    std::vector<std::unique_ptr<Flown>> fly;
    std::vector<Pilot> who(static_cast<size_t>(n));
    const auto start = s.now;
    const int forms = what == 0 && yes(.5) ? 1 : 0;
    const float shield = yes(.3) ? float(of(20, 200)) : 0.f;
    for (int i = 0; i < n; ++i) {
        auto& p = *s.pc[size_t(i)];
        auto& w = who[size_t(i)];
        fly.push_back(std::make_unique<Flown>(p, unsigned(i)));
        p.opens = s.now + 200 + uint64_t(of(0, yes(.2) ? 9000 : 1500));
        p.forms = forms; p.most = shield;
        w.strength = yes(.15) ? 0 : of(8, 60); w.every = of(.05, .6); w.likes = int(r() % 4);
        w.rate = yes(.3) ? of(.4, .9) : 1; w.nextFall = yes(.5) ? of(3, 60) : 1e9; w.cutAt = yes(.4) ? of(1, 40) : 1e9;
    }
    if (std::all_of(who.begin(), who.end(), [](const Pilot& w) { return w.strength < 20; })) who[0].strength = 40;
    Told told;
    double t = 0, ended = -1;
    const auto done = [&] { return std::all_of(s.pc.begin(), s.pc.end(), [](const auto& p) { return p->won && !p->forms; }); };
    for (; t < 600 && (ended < 0 || t < ended + 5); s.now += 16) {
        t = double(s.now - start) / 1000;
        if (ended < 0 && done()) ended = t;
        for (int i = 0; i < n; ++i) {
            auto& p = *s.pc[size_t(i)];
            auto& w = who[size_t(i)];
            if (t >= w.cutAt) { w.cutEnd = t + of(.3, 7); w.cutAt = w.cutEnd + of(5, 60); }
            if (t < w.cutEnd) std::erase_if(s.mail, [i](const Mail& m) { return m.from == i || m.to == i; });
            if (w.stall > 0) { w.stall -= .016; continue; }
            if (r() % 700 == 0) w.stall = of(.05, .6);
            if ((w.owed += w.rate) < 1) continue;              // a slow PC has fewer pictures
            w.owed -= 1;
            if (w.down ? t >= w.upAt : t >= w.nextFall) { w.down = !w.down; if (w.down) w.upAt = t + of(4, 20); else w.nextFall = t + of(8, 60); }
            if (const auto v = p.bodies(true); !v.empty() && !p.opens && t > 3) {
                if (!w.down && w.strength > 0 && t >= w.shot) {
                    w.shot = t + w.every;
                    const auto own = std::find_if(v.begin(), v.end(), [&](uintptr_t c) { return std::find(p.boss.begin(), p.boss.end(), c) != p.boss.end(); });
                    const auto c = w.likes == 0 && own != v.end() ? *own : w.likes == 1 ? v.back() : w.likes == 2 ? v.front() : v[r() % v.size()];
                    p.hit(c, std::max(1, int32_t(w.strength * of(.5, 1.5))), kOwn);
                }
                if (r() % 60 == 0) p.hit(v[r() % v.size()], 11, kFriend);
            }
            p.update(s.now, i == 0);
            auto out = p.link.packets(p.load, s.now);
            for (auto& b : fly[size_t(i)]->link->packets(s.now)) out.push_back(std::move(b));
            for (const auto& b : out) for (int k = 0; k < n; ++k) if (k != i && s.chance() >= s.loss) s.mail.push_back({s.now + 20 + s.rng() % 160, i, k, b});
        }
        for (size_t k = 0; k < s.mail.size();) if (s.mail[k].due <= s.now) {
            const auto& m = s.mail[k];
            const int takers = int(s.pc[size_t(m.to)]->link.hear(100 + uint64_t(m.from), m.from == 0, m.bytes, s.now)) + int(fly[size_t(m.to)]->link->hear(100 + uint64_t(m.from), m.from == 0, m.bytes, s.now));
            CHECK(takers <= 1);                                // no packet is for two of them
            s.mail[k] = std::move(s.mail.back()); s.mail.pop_back();
        } else ++k;
        if (s.now / 16 % 10 == 0) {
            const auto first = fly[0]->stand();
            for (int i = 1; i < n; ++i) {
                auto& f = *fly[size_t(i)];
                const auto here = f.stand();
                // As many of them, but others: that is a mix-up. Fewer or more is a hit that is still on its way.
                if (here.size() != first.size() || here == first) f.unlike = 0; else if (!f.unlike) f.unlike = s.now;
                if (f.unlike) f.longest = std::max(f.longest, s.now - f.unlike);
            }
        }
        for (int i = 1; i < n; ++i) told.far_ = std::max(told.far_, fly[size_t(i)]->link->counts().apart);
    }
    uint64_t a = ~0ull, b = 0;
    unsigned open = 0, early = 0, bodies = 0, gauges = 0;
    for (const auto& p : s.pc) {
        if (!p->won || p->forms) ++open; else { a = std::min(a, p->won); b = std::max(b, p->won); }
        early += p->early; told.handovers += p->handovers;
        if (p->won) { bodies += unsigned(p->bodies(true).size()); gauges += unsigned(p->hud().size()); }
    }
    for (int i = 1; i < n; ++i) { told.flown += fly[size_t(i)]->most > 0; told.fell += fly[size_t(i)]->fell; told.odd += fly[size_t(i)]->link->counts().odd; }
    for (int i = 1; i < n; ++i) told.unlike = std::max(told.unlike, double(fly[size_t(i)]->longest) / 1000);
    told.bad = open || early || bodies || gauges || told.flown != unsigned(n - 1) || !told.fell;
    if (told.bad) {
        std::printf("BAD seed %u: %d PCs, kind %d, loss %.2f, shield %.0f%s: %u not over, %u stood too early, %u bodies and %u gauges left; flown on %u, fell flown %u\n", seed, n, what, s.loss, shield, forms ? ", two forms" : "", open, early, bodies, gauges, told.flown, told.fell);
        for (int i = 0; i < n; ++i) {
            const auto& p = *s.pc[size_t(i)];
            std::printf("    PC %d: strength %.0f rate %.2f won %.1f early %u handovers %u stopped %d AP", i, who[size_t(i)].strength, who[size_t(i)].rate, p.won ? double(p.won - start) / 1000 : -1., p.early, p.handovers, p.status.stopped);
            for (const auto c : p.bodies(true)) std::printf(" %d%s%s", p.ap(c), std::find(p.boss.begin(), p.boss.end(), c) != p.boss.end() ? "*" : "", fly[size_t(i)]->ownAi(c) ? "" : " flown");
            std::printf("\n");
        }
        std::fflush(stdout);
    } else told.apart = double(b - a) / 1000;
    fly.clear();                                               // before the games they are in
    return told;
}
}  // namespace

int main(int argc, char** argv) {
    const unsigned from = argc > 2 ? unsigned(std::atoi(argv[1])) : 1, to = argc > 2 ? unsigned(std::atoi(argv[2])) : 24;
    cp::Puppet::ends() = &Flown::ends;                         // in the game: found by the first attach
    unsigned bad = 0, fell = 0, odd = 0, handovers = 0;
    double apart = 0, unlike = 0;
    float far_ = 0;
    for (unsigned seed = from; seed <= to; ++seed) {
        const auto t = evening(seed);
        bad += t.bad; fell += t.fell; odd += t.odd; handovers += t.handovers;
        apart = std::max(apart, t.apart); far_ = std::max(far_, t.far_); unlike = std::max(unlike, t.unlike);
    }
    std::printf("seeds %u to %u: %u BAD; %u fell while flown, %u given back, %u handovers; the end apart %.1f s at most, a flown one %.0f m, other bodies than the leader's for %.1f s\n", from, to, bad, fell, odd, handovers, apart, far_, unlike);
    if (!bad) std::puts("coop foes flown: ok");
    return bad ? 1 : 0;
}
