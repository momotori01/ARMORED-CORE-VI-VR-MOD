// The time between the shutdown and the menu of MISSION FAILED (page_wait.hpp), with the times of a real failure
// (12-27, mission 2080: down at 0, the menu supposed after 1.0 s, its page 15.75 s after the shutdown).
#include "controllers.hpp"
#include "page_wait.hpp"
#include <iostream>
using namespace ac6;
static int bad;
static void check(bool ok, const char* what) { if (!ok) { ++bad; std::cerr << "WRONG: " << what << "\n"; } }
int main() {
    const auto run = [](bool tells, uint64_t page, uint64_t until, auto&& each) {
        controllers::Menus menus;PageWait wait;
        for (uint64_t t = 0; t <= until; t += 16) {
            scene::Reading r;r.known = r.control = true;
            if (!t) r.ap = 1;                                        // up to here the AC lives
            const bool end = page && t >= page, menu = menus.step(r, 100000 + t, end);
            each(t, menu, wait.step(menu, end, tells && !end, 100000 + t));
        }
    };
    int supposed = 0, held = 0, early = 0, late = 0;
    run(true, 15750, 20000, [&](uint64_t t, bool menu, bool waits) {
        if (menu && t < 15750) ++supposed, held += waits;
        early += menu && !waits && t < 15750;
        late += t >= 15750 && (waits || !menu);
    });
    check(supposed > 900 && held == supposed && !early, "nothing between the shutdown and the page");
    check(!late, "the page, from its first picture on");
    int hidden = 0;
    run(false, 0, 20000, [&](uint64_t, bool, bool waits) { hidden += waits; });
    check(!hidden, "a mission without such a word (the arena): as it was");
    uint64_t opened = 0;
    run(true, 0, 40000, [&](uint64_t t, bool menu, bool waits) { if (menu && !waits && !opened) opened = t; });
    check(opened >= 30000 && opened < 32000, "never told: seen after half a minute");
    PageWait w;
    check(w.step(true, false, true, 5000) && !w.step(true, true, true, 5016), "the pause menu is seen at once");
    check(w.step(true, false, true, 40000), "and what comes after it waits anew");
    check(!w.step(false, false, true, 40016), "no menu, nothing to wait for");
    if (bad) return 1;
    std::cout << "PASS page wait: " << supposed << " pictures of a failure without the UI, the menu at 15.75 s\n";
}
