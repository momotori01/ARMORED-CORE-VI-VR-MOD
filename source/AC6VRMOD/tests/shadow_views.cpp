// src/shadow_views.hpp: the places of the shadow maps, over a session that makes and drops them again and again.
#include "shadow_views.hpp"
#include <atomic>
#include <iostream>
#include <thread>
#include <vector>
using ac6::shadowviews::Views;
static int failed;
#define CHECK(x) do { if (!(x)) { std::cout << "FAIL " << __LINE__ << ": " #x "\n"; ++failed; } } while (0)

int main() {
    Views v;
    CHECK(!v.has(0) && !v.has(1) && !v.count());
    v.note(0, true);
    v.note(5, false);
    CHECK(!v.count() && !v.has(0) && !v.has(5));
    v.note(5, true); v.note(5, true); v.note(6, true);
    CHECK(v.count() == 2 && v.has(5) && v.has(6) && !v.has(7));
    v.note(5, false);
    CHECK(v.count() == 1 && !v.has(5) && !v.has(1) && v.has(6));   // (1 was what the replay wrote into a place that had ended)
    // Fifteen maps come and go over a thousand sorties, at the same places: what ran full after five of them.
    for (int sortie = 0; sortie < 1000; ++sortie) {
        for (uint64_t i = 0; i < 15; ++i) v.note(100 + i, true);
        int here = 0;
        for (uint64_t i = 0; i < 15; ++i) here += v.has(100 + i);
        CHECK(here == 15);
        for (uint64_t i = 0; i < 15; ++i) v.note(100 + i, false);
    }
    CHECK(v.count() == 1 && v.has(6) && !v.gave());
    // Heaps that are dropped without a word, new places every time: the newest are always known.
    for (uint64_t sortie = 1; sortie < 100; ++sortie) {
        for (uint64_t i = 0; i < 15; ++i) v.note(sortie * 1000 + i, true);
        v.note(6, true);                                           // this one is made anew each time and stays
        int here = 0;
        for (uint64_t i = 0; i < 15; ++i) here += v.has(sortie * 1000 + i);
        CHECK(here == 15 && v.has(6));
    }
    CHECK(v.count() == Views::most && v.gave() == 99 * 15 + 1 - Views::most);
    // Read by eleven threads meanwhile: a map that stays is never missed.
    Views busy;
    busy.note(42, true);
    std::atomic<bool> end{};
    std::atomic<int> missed{};
    std::vector<std::thread> t;
    for (int k = 0; k < 11; ++k) t.emplace_back([&] { while (!end) if (!busy.has(42)) ++missed; });
    for (uint64_t i = 0; i < 200000; ++i) { busy.note(1000 + i % 40, i % 80 < 40); }
    end = true;
    for (auto& x : t) x.join();
    CHECK(!missed && busy.has(42));
    std::cout << (failed ? "FAILED\n" : "PASS shadow views\n");
    return failed != 0;
}
