// The requests of a pilot over a bad line: every press once, in order, at other update rates on the two PCs.
#include "coop_partner_stream.hpp"
#include <cstdio>
#include <cstdlib>
#include <random>
using namespace ac6::cooppartner;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "partner stream line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

namespace {
constexpr uint64_t bit(int n) { return 1ULL << n; }
struct Line { double loss, twice; int least, most; };           // of the way between the PCs, ms
struct Result { int presses{}, holds{}, longest{}; double worst{}, delay{}, rate{}; int stood{}; };

// The sender presses bit 4 of word 3 for one update now and then, holds bit 7 of word 0 for a while, and turns all the time.
Result play(unsigned seed, double sendRate, double showRate, Line line, int seconds) {
    std::mt19937 rng(seed);
    const auto chance = [&](double p) { return std::uniform_real_distribution<>(0, 1)(rng) < p; };
    const auto way = [&] { return std::uniform_int_distribution<>(line.least, line.most)(rng); };
    Recorder from;
    Playback to;
    size_t bytes = 0;
    struct Mail { double due; std::vector<uint8_t> bytes; };
    std::vector<Mail> mail;
    std::vector<double> pressed, held;                          // times of the sender
    int untilPress = 40, untilHold = 30;
    bool hold = false, last = false, lastHold = false;
    int early = 0, down = 0, keeps = 0;
    Result r;
    std::vector<double> shown, begun;
    const double shift = 5000000;                               // the clocks of the PCs have nothing to do with each other
    double sendAt = 0, showAt = 3.1;
    int run = 0;
    while (std::min(sendAt, showAt) < seconds * 1000.) {
        if (sendAt <= showAt) {
            Intent i;
            i.move = {0, 0, -1, 0};
            i.turn = {float(std::sin(sendAt * .001)), 0, float(std::cos(sendAt * .001)), 0};
            const bool quiet = sendAt > seconds * 1000. - 600;  // everything has arrived at the end
            if (!--untilPress) { if (!quiet) { i.request[3] |= bit(4); i.press[3] |= bit(4); early = 4; pressed.push_back(sendAt); } untilPress = std::uniform_int_distribution<>(2, 60)(rng); }
            if (!--untilHold) { hold = !hold && !quiet; if (hold) held.push_back(sendAt); untilHold = std::uniform_int_distribution<>(3, 80)(rng); }
            if (hold) i.request[0] |= bit(7), i.press[0] |= bit(7);  // a gun: pressed as long as it is held
            if (early && --early) i.press[1] |= bit(9);        // and one that came too early, kept for three updates
            from.add(uint32_t(sendAt), i);
            if (const auto p = from.packet({{float(sendAt * .05), 1, 2}, float(std::remainder(sendAt * .001, 6.2831853)), 9000, 11510})) {
                CHECK(p->size() <= motion::kMost); bytes += p->size();
                if (!chance(line.loss)) mail.push_back({sendAt + way(), *p});
                if (chance(line.twice)) mail.push_back({sendAt + way(), *p});
            }
            sendAt += 1000 / sendRate;
        } else {
            for (size_t k = 0; k < mail.size();) if (mail[k].due <= showAt) { (void)to.receive(mail[k].bytes, uint64_t(showAt + shift)); mail.erase(mail.begin() + ptrdiff_t(k)); } else ++k;
            const auto s = to.step(uint64_t(showAt + shift));
            const bool now = (s.intent.request[3] & bit(4)) != 0, h = (s.intent.request[0] & bit(7)) != 0;
            CHECK(s.live || (!now && !h && s.intent.move[2] == 0));
            CHECK((s.intent.request[3] & ~bit(4)) == 0 && (s.intent.request[0] & ~bit(7)) == 0 && !s.intent.request[1] && !s.intent.request[2] && !s.intent.request[4]);
            // Pressed in the updates in which it shows, once; held as long as it is held; and what is only pressed is not down.
            CHECK(((s.intent.press[3] & bit(4)) != 0) == now && (!(s.intent.press[0] & bit(7)) || h) && !(s.intent.press[0] & ~bit(7)));
            down = h ? down + 1 : 0;
            CHECK(line.loss > 0 || down < 8 || (s.intent.press[0] & bit(7)));
            keeps += (s.intent.press[1] & bit(9)) != 0;
            CHECK(!s.intent.press[2] && !s.intent.press[4] && !(s.intent.press[1] & ~bit(9)));
            run = now ? run + 1 : 0;
            r.longest = std::max(r.longest, run);
            if (now && !last) shown.push_back(showAt);
            if (h && !lastHold) begun.push_back(showAt);
            last = now; lastHold = h;
            if (s.live) {
                CHECK(s.place && s.place->ap == 9000);
                r.worst = std::max(r.worst, showAt - s.place->at[0] / .05);
            } else ++r.stood;
            showAt += 1000 / showRate;
        }
    }
    CHECK(keeps >= int(pressed.size()) * 3 / 4);               // two presses close together share one
    r.presses = int(shown.size()) - int(pressed.size());
    r.holds = int(begun.size()) - int(held.size());
    r.delay = to.delay(); r.rate = double(bytes) / seconds;
    return r;
}
}  // namespace

// Two consecutive 40 ms messages disappear, then an old copy arrives.
// Linear flight remains continuous, stale positions never run indefinitely.
void lostFlight(){
    // When a queue empties, several packets arrive together and the
    // measured minimum delay drops. Keep a continuous playback clock.
    {
        Recorder r; Playback p; float last=0,peak=0;
        std::vector<std::vector<uint8_t>> mail;
        for(uint32_t t=1000;t<=2700;t+=10){
            r.add(t,{});
            if(auto b=r.packet({{.14f*t,3,0},0,9000,9000,2010}))mail.push_back(*b);
            const auto now=t+5000;
            while(!mail.empty() && motion::decode(mail.front())->moments.back().ms+(t<2000?140:20)<=t){
                CHECK(p.receive(mail.front(),now));mail.erase(mail.begin());
            }
            const auto s=p.step(now);
            if(!s.place)continue;
            if(t>1600)peak=std::max(peak,s.place->at[0]-last);
            last=s.place->at[0];
        }
        std::printf("queue drains: biggest step %.2f m\n",double(peak));
        CHECK(peak<1.7f);
    }
    for(int gap:{40,80}){
        Recorder r;Playback p;float old=0,peak=0,atGap=0;int held=0;
        std::vector<uint8_t> late;
        for(uint32_t t=1000;t<=2800;t+=10){
            r.add(t,{});
            if(auto b=r.packet({{.14f*t,3,0},0,9000,9000,2010})){
                if(t>=1800 && t<1800+gap)late=*b;
                else CHECK(p.receive(*b,t+5000));
            }
            if(t==1930) CHECK(p.receive(late,t+5000));
            const auto s=p.step(t+5000);
            if(!s.place)continue;
            const float x=s.place->at[0];
            if(t>1700){
                peak=std::max(peak,x-old);
                held+=x==old;
                CHECK(x>=old-.01f);
            }
            old=x;
            if(t==1830)atGap=x;
        }
        std::printf("missing %d ms: held %d frames, largest step %.2f m\n",gap,held,double(peak));
        CHECK(atGap>249 && (gap!=40 || (held==0 && peak<1.6f)) && peak<4);
        CHECK(!p.step(8500).live);
    }
}

int main() {
    lostFlight();
    // A good line, and one that is late by up to 60 ms, loses 5 of 100 packets and brings some twice.
    bool bad_ = false; double worst[2]{}, rate = 0;
    const Line good{0, 0, 20, 22}, bad{.05, .05, 30, 90};
    for (const double send : {60., 90., 120.}) for (const double show : {60., 72., 90., 120.}) for (unsigned seed = 1; seed <= 6; ++seed) for (const Line& l : {good, bad}) {
        const auto r = play(seed, send, show, l, 40);
        if (r.presses || r.holds || r.longest != 1) std::fprintf(stderr, "send %.0f show %.0f seed %u bad %d: presses %+d holds %+d longest %d worst %.0f delay %.0f\n", send, show, seed, l.loss > 0, r.presses, r.holds, r.longest, r.worst, r.delay);
        bad_ |= r.presses || r.holds || r.longest != 1;
        CHECK(r.worst < (l.loss > 0 ? 330 : 90));
        worst[l.loss > 0] = std::max(worst[l.loss > 0], r.worst);
        rate = std::max(rate, r.rate);
    }
    std::fprintf(stderr, "worst delay good %.0f bad %.0f ms, at most %.1f kB/s to each PC\n", worst[0], worst[1], rate / 1000);
    CHECK(!bad_);
    {   // Every way to break a packet is refused, and nothing is read past its end.
        Recorder from;
        Intent i; i.turn = {1, 0, 0, 0};
        for (uint32_t t = 100; t < 160; t += 10) { i.request[0] ^= 1; i.move[0] += 1; i.press = {i.request[0], 0, 0, 0, t % 20 ? 5u : 0u}; from.add(t, i); }
        const auto whole = from.packet({{1, 2, 3}, 0, 5, 10});
        CHECK(whole && motion::decode(*whole) && motion::decode(*whole)->moments.size() == 6 && motion::decode(*whole)->moments.back().intent.request == i.request);
        for (uint32_t t = 100; t < 160; t += 10) CHECK((motion::decode(*whole)->moments[(t - 100) / 10].intent.press == std::array<uint64_t, 5>{t / 10 % 2 ? 0u : 1u, 0, 0, 0, t % 20 ? 5u : 0u}));
        for (size_t n = 0; n < whole->size(); ++n) CHECK(!motion::decode({whole->data(), n}));
        auto more = *whole; more.push_back(0); CHECK(!motion::decode(more));
        std::mt19937 rng(9);
        for (int k = 0; k < 20000; ++k) {
            auto b = *whole;
            for (int c = 0; c < 3; ++c) b[rng() % b.size()] = uint8_t(rng());
            if (const auto p = motion::decode(b)) { CHECK(p->place.sane()); for (const auto& m : p->moments) CHECK(m.intent.sane()); }
            Playback to; (void)to.receive(b, 1000); (void)to.step(1030); (void)to.step(1060);
        }
        CHECK(!from.packet({{1, 2, 3}, 0, 11, 10}) && !from.packet({{NAN, 2, 3}, 0, 5, 10}));
    }
    {   // The pilot is not heard any more: the AC stands, and goes on with what is new when the pilot is back.
        Recorder from; Playback to; Intent i; i.request[0] = bit(7); i.move = {0, 0, -1, 0};
        uint64_t t = 1000; int moving = 0;
        const auto both = [&](bool send) { from.add(uint32_t(t), i); if (const auto p = from.packet({}); p && send) (void)to.receive(*p, t + 20); const auto s = to.step(t + 20); t += 10; return s; };
        for (int k = 0; k < 50; ++k) moving += both(true).live;
        CHECK(moving > 40);
        for (int k = 0; k < 29; ++k) (void)both(false);
        for (int k = 0; k < 30; ++k) { const auto s = both(false); if (k > 5) CHECK(!s.live && !s.intent.request[0] && !s.place && s.intent.move[2] == 0); }
        i.request[0] = 0; i.request[1] = 2;
        for (int k = 0; k < 40; ++k) { const auto s = both(true); CHECK(!s.live || !s.intent.request[0] || k < 30); if (k > 30) CHECK(s.live && s.intent.request[1] == 2 && !s.intent.request[0]); }
    }
    {   // Another sortie: what is still under way from the old one does not come back.
        Recorder from; Playback to; Intent i; i.request[2] = 1;
        for (uint32_t t = 0; t < 100; t += 10) from.add(t, i);
        const auto old = from.packet({}); from.clear(); i.request[2] = 2;
        for (uint32_t t = 200; t < 300; t += 10) from.add(t, i);
        const auto fresh = from.packet({});
        CHECK(old && fresh && motion::decode(*fresh)->first > motion::decode(*old)->first + 9);
        CHECK(to.receive(*fresh, 5000)); for (uint64_t t = 5000; t < 5200; t += 10) (void)to.step(t);
        (void)to.receive(*old, 5200); CHECK(to.step(5210).intent.request[2] == 2);
    }
    std::puts("partner stream: every press once at every rate, bad lines, broken packets, silence and a new sortie ok");
}
