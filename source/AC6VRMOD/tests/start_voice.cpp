// src/start_voice.hpp against a pretended sound engine: the machine's line is said once as the monitor of a dark cabin begins to come up,
// and the game's own, which comes too soon, is stopped. And the cabin's own clock (ignition.hpp): that moment is the one in which the start sound begins.
#include "start_voice.hpp"
#include "ignition.hpp"
#include <iostream>
#include <vector>
using namespace ac6;
#define CHECK(x) do{if(!(x)){std::cerr<<"start_voice line "<<__LINE__<<"  " #x "\n";std::exit(1);}}while(0)
namespace fake {
struct Post { uint32_t event; uint64_t object; bool on; float gain; };
static std::vector<Post> posts;
static uint32_t last;                 // the engine's count
static bool awake = true, takes = true;
static float loud = 1;
static bool initialized() { return awake; }
static int registerObject(uint64_t, const char*) { return 1; }
static int listeners(uint64_t, uint64_t*, uint32_t& n) { n = 1; return 1; }
static uint32_t post(uint32_t event, uint64_t object, uint32_t flags, void* callback, void*, uint32_t externals, void*, uint32_t) {
    CHECK(!flags && !callback && !externals);
    if (!takes) return 0;
    posts.push_back({event, object, true, loud});
    return last = uint32_t(posts.size());
}
static void stop(uint32_t p, int32_t fade, int) { CHECK(!fade && p && p <= posts.size()); posts[p - 1].on = false; }
static uint32_t eventOf(uint32_t p) { return p && p <= posts.size() && posts[p - 1].on ? posts[p - 1].event : 0; }
static int defaultListeners(uint64_t) { loud = 1; return 1; }
static int gain(uint64_t, uint64_t listener, float g) { CHECK(listener == ~0ull); loud = g; return 1; }
static const boot::Engine engine{initialized, registerObject, listeners, post, stop, eventOf, defaultListeners, gain, nullptr};
static uint32_t game(uint32_t event) { return post(event, 0xd6391f47, 0, nullptr, nullptr, 0, nullptr, 0); }
static int lines() { int n = 0; for (const auto& p : posts) n += p.on && p.event == startvoice::kLine; return n; }
}  // namespace fake
using Player = startvoice::Player;
using Said = Player::Said;
int main() {
    constexpr uint32_t line = startvoice::kLine, other = 1639226652u;
    constexpr Player::In dark{true, false, false}, up{}, begins{true, true, false}, away{false, false, true};
    uint64_t t = 1000;
    const auto quiet = [&](Player& p, Player::In in, int frames) { for (int i = 0; i < frames; ++i) CHECK(p.frame(t += 11, in).what == Said::Nothing); };
    const auto ends = [&](Player& p, Player::In in) {     // the line has been heard to its end
        fake::posts.back().on = false;
        CHECK(p.frame(t += 11, in).what == Said::Ended);
    };
    {   // The game says it in the dark: stopped in the frame after, whatever came with it. Said once when the monitor comes.
        Player p(fake::engine, &fake::last);
        CHECK(p.usable() && p.stops());
        quiet(p, dark, 1);
        fake::game(other); const auto id = fake::game(line); fake::game(other);
        const auto s = p.frame(t += 11, dark);
        CHECK(s.what == Said::Held && s.playing == id && p.waits() && !fake::lines() && fake::posts[id - 2].on && fake::posts[id].on);
        quiet(p, dark, 9000);              // the pilot takes his time
        const auto n = fake::posts.size();
        fake::game(other);
        const auto now = p.frame(t += 11, begins);
        CHECK(now.what == Said::Started && now.ms == 9001 * 11 && fake::posts.size() == n + 2 && fake::lines() == 1 && !p.waits());
        CHECK(fake::posts.back().event == line && fake::posts.back().object != 0xd6391f47 && fake::posts.back().gain == startvoice::kGain);
        quiet(p, dark, 20);                // the first light of the monitor is a moment later
        quiet(p, up, 200);                 // ours is not taken for the game's
        CHECK(fake::posts.back().on);
        fake::posts.back().on = false;
        const auto e = p.frame(t += 11, up);
        CHECK(e.what == Said::Ended && e.ms == 221 * 11);
        quiet(p, up, 100);
        CHECK(fake::posts.size() == n + 2);
    }
    {   // The game says nothing (AC TEST, some missions): said all the same, at each start.
        Player p(fake::engine, &fake::last);
        for (int k = 0; k < 3; ++k) {
            quiet(p, dark, 500);
            const auto n = fake::posts.size();
            const auto s = p.frame(t += 11, begins);
            CHECK(s.what == Said::Started && !s.ms && fake::posts.size() == n + 1 && fake::lines() == 1);
            quiet(p, up, 300);
            ends(p, up);
        }
    }
    {   // Started while the opening still runs: the game's own comes after ours, and is stopped. Much later it is another one.
        Player p(fake::engine, &fake::last);
        quiet(p, dark, 1);
        CHECK(p.frame(t += 11, begins).what == Said::Started);
        const auto ours = fake::posts.size();
        quiet(p, up, 100);
        fake::game(line);
        CHECK(p.frame(t += 11, up).what == Said::Twice && fake::lines() == 1 && fake::posts[ours - 1].on && !p.waits());
        fake::posts[ours - 1].on = false;
        CHECK(p.frame(t += 11, up).what == Said::Ended);
        quiet(p, up, 100);
        t += startvoice::kSameStart;
        fake::game(line);
        CHECK(p.frame(t += 11, up).what == Said::Left && fake::lines() == 1);
        fake::posts.back().on = false;
        // In one frame with the start: once.
        fake::game(line);
        CHECK(p.frame(t += 11, begins).what == Said::Started && fake::lines() == 1);
        // The next mission within that time begins with the power on: the game's own.
        ends(p, away);
        fake::game(line);
        CHECK(p.frame(t += 11, up).what == Said::Left && fake::lines() == 1);
        fake::posts.back().on = false;
    }
    {   // The cabin is up, as after REBOOT too (it never counts as dark, and nothing begins): the game's own, where the game has it.
        Player p(fake::engine, &fake::last);
        quiet(p, up, 1);
        fake::game(line);
        const auto n = fake::posts.size();
        CHECK(p.frame(t += 11, up).what == Said::Left && fake::lines() == 1 && fake::posts.size() == n);
        quiet(p, up, 100);
        CHECK(fake::lines() == 1 && fake::posts.size() == n);
        fake::posts.back().on = false;
    }
    {   // Stopped in the dark, and then the cabin is up without a start: said there.
        Player p(fake::engine, &fake::last);
        quiet(p, dark, 1);
        fake::game(line);
        CHECK(p.frame(t += 11, dark).what == Said::Held && p.frame(t += 11, up).what == Said::Started && fake::lines() == 1);
        ends(p, up);
    }
    {   // The mission is given up in the dark: nothing of it in the garage or the next one.
        Player p(fake::engine, &fake::last);
        quiet(p, dark, 1);
        fake::game(line);
        CHECK(p.frame(t += 11, dark).what == Said::Held);
        const auto n = fake::posts.size();
        CHECK(p.frame(t += 11, {true, false, true}).what == Said::Dropped && !p.waits());
        quiet(p, dark, 50);
        quiet(p, up, 50);
        CHECK(fake::posts.size() == n && !fake::lines());
    }
    {   // Twice in the dark: once.
        Player p(fake::engine, &fake::last);
        quiet(p, dark, 1);
        for (int i = 0; i < 2; ++i) { fake::game(line); CHECK(p.frame(t += 11, dark).what == Said::Held); }
        const auto n = fake::posts.size();
        CHECK(p.frame(t += 11, begins).what == Said::Started && fake::posts.size() == n + 1);
        quiet(p, up, 100);
        ends(p, up);
    }
    {   // What it finds playing at its own start is not its business; the count may run over; a leap is not looked through.
        fake::game(line);
        Player p(fake::engine, &fake::last);
        CHECK(p.frame(t += 5000, dark).what == Said::Nothing && fake::lines() == 1);
        fake::posts.back().on = false;
        fake::last += startvoice::kMostNew + 1;
        quiet(p, dark, 1);
        uint32_t count = 0xFFFFFFFE;
        Player o(fake::engine, &count);
        quiet(o, dark, 1);
        count = 3;
        quiet(o, dark, 1);
        fake::last = uint32_t(fake::posts.size());
    }
    {   // The engine says no: once, and the game goes on. Without the count the game's own is not stopped, but ours is said.
        Player p(fake::engine, &fake::last);
        quiet(p, dark, 1);
        fake::game(line);
        CHECK(p.frame(t += 11, dark).what == Said::Held);
        fake::takes = false;
        CHECK(p.frame(t += 11, begins).what == Said::Refused && !p.waits());
        quiet(p, up, 5);
        fake::takes = true;
        Player none(fake::engine, nullptr), silent(boot::Engine{}, &fake::last);
        fake::game(line);
        CHECK(none.usable() && !none.stops() && !silent.usable() && !silent.stops());
        quiet(none, dark, 3);
        quiet(silent, begins, 3);
        CHECK(fake::lines() == 1);
        fake::posts.back().on = false;
        CHECK(none.frame(t += 11, begins).what == Said::Started && fake::lines() == 1);
        ends(none, up);
        fake::awake = false;
        quiet(p, begins, 1);
    }
    {   // The count is read from the game that was looked at, and from no other.
        std::vector<uint8_t> exe(startvoice::Count::Value + 64);
        CHECK(!startvoice::Count::of(exe.data(), exe.size()) && !startvoice::Count::of(nullptr, 0));
        std::memcpy(exe.data() + startvoice::Count::Code, startvoice::Count::kBytes, sizeof startvoice::Count::kBytes);
        exe[startvoice::Count::Value] = 77;
        const auto at = startvoice::Count::of(exe.data(), exe.size());
        CHECK(at && *at == 77 && !startvoice::Count::of(exe.data(), startvoice::Count::Value));
        // The address in the instruction is the one that is read.
        int32_t to{};
        std::memcpy(&to, startvoice::Count::kBytes + 4, 4);
        CHECK(startvoice::Count::Code + sizeof startvoice::Count::kBytes + to == startvoice::Count::Value);
    }
    {   // The moment: the update in which the start sound begins is the first one in which the cabin counts as lit (Cockpit::coldStarts).
        for (const float dt : {1 / 72.f, 1 / 90.f, 1 / 30.f, .2f}) {
            ac6::Ignition g;
            const auto lit = [&] { return g.powered && g.seconds >= 0; };
            CHECK(!lit());
            g.powered = true;
            g.seconds = -g.lead;            // as the starter sets it
            CHECK(!lit());
            int n = 0, relays = 0;
            while (!lit() && ++n < 1000) { CHECK(!g.sounds); g.animate(dt); relays += g.relay >= 0; }
            CHECK(g.sounds && g.reveal < 1 && std::abs(n * dt - g.lead) <= dt + .001f);
            CHECK(dt > .1f || relays == g.relays);   // every lamp of the panel is there
        }
    }
    std::puts("start voice: once with every start from the dark, the game's own stopped there and left where the cabin is up OK");
}
