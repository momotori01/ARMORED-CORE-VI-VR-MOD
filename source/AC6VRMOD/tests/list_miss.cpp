// list_miss_test
// AC6VR_LIST_MISS (src/present_lean.hpp): a thread remembers that a command list has no copy for the second eye. Here: the table of
// the copies and the threads' memories as the generated ac6_replay.cpp keeps them (ShadowOf, ShadowBegin, ShadowSubmitted - rebuilt
// below, with the same order of steps), driven by made-up resets, submissions and calls on several threads in turn. After every step
// the remembered answer has to be the one the table gives. No device, no window, one real thread.
#include "present_lean.hpp"
#include <cstdio>
#include <map>
#include <memory>
#include <random>
#include <vector>
using namespace ac6;

struct Shadow { int list{}; const void* owner{}; uint32_t gen{}; };
struct Thread { const void* lastGame{}; Shadow* lastShadow{}; uint32_t lastGen{}; uint64_t missEpoch{}; };
static std::map<const void*, Shadow*> table;                // g_shadowOf
static std::vector<std::unique_ptr<Shadow>> all;            // never freed here: a memory may still point at one
static uint32_t gens;
static size_t asked, remembered;
static int bad;
static void check(bool ok, const char* what) { if (!ok) { ++bad; printf("FAIL %s\n", what); } }

static Shadow* plain(const void* game) {   // what the table says
    const auto it = table.find(game);
    Shadow* s = it != table.end() ? it->second : nullptr;
    return s && s->owner == game ? s : nullptr;
}
static Shadow* shadowOf(Thread& t, const void* game) {   // ShadowOf
    Shadow* c = t.lastShadow;
    if (game == t.lastGame && c && c->owner == game && c->gen == t.lastGen) return c;
    const uint64_t epoch = lean::listEpoch.load(std::memory_order_acquire);
    if (lean::stillNone(game == t.lastGame, !c, t.missEpoch, epoch)) { ++remembered; return nullptr; }
    ++asked;
    Shadow* s = plain(game);
    t.lastGame = game; t.lastShadow = s; t.lastGen = s ? s->gen : 0; t.missEpoch = s ? 0 : epoch;
    return s;
}
static void begin(Thread& t, const void* game, bool want) {   // ShadowBegin
    if (const auto old = table.find(game); old != table.end()) {
        old->second->owner = nullptr;   // ShadowFreeLocked, or submitted before: nobody records into it again
        table.erase(old);
    }
    Shadow* s = nullptr;
    if (want) {
        all.push_back(std::make_unique<Shadow>());
        s = all.back().get();
        s->owner = game;
        s->gen = ++gens;
        table[game] = s;
        lean::listEpoch.fetch_add(1, std::memory_order_release);
    }
    t.lastGame = game; t.lastShadow = s; t.lastGen = s ? s->gen : 0;
}
static void submitted(Thread& t, const void* game) {   // ShadowSubmitted, one list
    if (const auto it = table.find(game); it != table.end()) it->second->owner = nullptr;
    t.lastGame = nullptr; t.lastShadow = nullptr;
}

static void run(bool on, unsigned seed) {
    table.clear();
    lean::listMissOn.store(on);
    Thread threads[4];
    int lists[12]{};
    std::mt19937 r(seed);
    for (int step = 0; step < 200000; ++step) {
        Thread& t = threads[r() % 4];
        const void* game = &lists[r() % 12];
        switch (r() % 16) {
        case 0: begin(t, game, true); break;
        case 1: begin(t, game, false); break;    // reset inside the present, or a copy list: no copy for it
        case 2: submitted(t, game); break;
        default: break;
        }
        // a few calls on lists, as a recording thread and the present do: the same list several times
        Thread& u = threads[r() % 4];
        const void* list = &lists[r() % 12];
        for (int k = 0; k < 3; ++k) check(shadowOf(u, list) == plain(list), on ? "the remembered answer, on" : "the answer, off");
    }
}

int main() {
    asked = remembered = 0;
    run(false, 1);
    check(remembered == 0, "off: nothing is remembered");
    const size_t off = asked;
    asked = remembered = 0;
    run(true, 1);
    check(remembered > 0 && asked < off, "on: the table is asked less often");
    printf("list_miss: the table asked %zu times instead of %zu, %zu answers remembered\n", asked, off, remembered);
    // The present's case: no list gets a copy meanwhile, one list of our own, many calls - one question.
    table.clear();
    lean::listMissOn.store(true);
    Thread present;
    int own{};
    asked = 0;
    for (int i = 0; i < 1000; ++i) check(shadowOf(present, &own) == nullptr, "a list of our own has no copy");
    check(asked == 1, "one question for a thousand calls");
    // ... and the count's step makes it ask again, once.
    int game{};
    Thread worker;
    begin(worker, &game, true);
    for (int i = 0; i < 10; ++i) check(shadowOf(present, &own) == nullptr, "still none");
    check(asked == 2, "asked again after a list was given a copy");
    // A list handed over: reset on one thread while another remembers "none" for it.
    check(shadowOf(present, &game) == plain(&game) && plain(&game), "the worker's list has its copy");
    submitted(worker, &game);
    check(shadowOf(present, &game) == nullptr, "submitted: no more recording into it");
    begin(worker, &game, true);
    check(shadowOf(present, &game) == plain(&game) && plain(&game), "reset again elsewhere: seen at once");
    printf("list_miss: %d failures\n", bad);
    return bad ? 1 : 0;
}
