// src/shadow_keep.hpp: which shadow maps the second eye may take over from the first.
#include "shadow_keep.hpp"
#include <iostream>
using namespace ac6::shadowkeep;
static int failed;
#define CHECK(x) do { if (!(x)) { std::cout << "FAIL " << __LINE__ << ": " #x "\n"; ++failed; } } while (0)

int main() {
    Maps m;
    const uint64_t sun = 0x1000, lamp = 0x1010, atlas = 0x1020, tiles = 0x1030, late = 0x1040;
    const auto run = [&](int frames, bool use = true) {
        bool changed = false;
        for (int i = 0; i < frames; ++i) {
            m.cleared(sun, 0);
            m.cleared(lamp, 0);
            m.cleared(lamp, 0);                                          // two lights in turn
            for (uint64_t t = 1; t <= 4; ++t) m.cleared(atlas, t);       // four parts, once each
            m.cleared(tiles, 1); m.cleared(tiles, 2); m.cleared(tiles, 1);
            changed |= m.frame(use);
        }
        return changed;
    };
    CHECK(!m.keeps(sun) && !m.keeps(0));
    CHECK(!run(63));
    CHECK(!m.keeps(sun));          // still being watched
    CHECK(run(1));
    CHECK(m.keeps(sun) && m.keeps(atlas) && !m.keeps(lamp) && !m.keeps(tiles) && !m.keeps(late) && !m.keeps(0));
    CHECK((m.count() == std::pair{2, 2}));
    CHECK(!run(200) && m.keeps(sun));
    run(1, false);
    CHECK(!m.keeps(sun));          // its turn to rest
    run(1);
    CHECK(m.keeps(sun));
    // The next frame's lists come early now and then.
    for (int i = 0; i < 256; ++i) { m.cleared(sun, 0); if (i % 16 == 0) m.cleared(sun, 0); m.frame(true); }
    CHECK(m.keeps(sun));
    // From some moment on a map serves two lights: given up, and not taken again.
    for (int i = 0; i < 128; ++i) { m.cleared(sun, 0); m.cleared(sun, 0); m.frame(true); }
    CHECK(!m.keeps(sun));
    run(200);
    CHECK(!m.keeps(sun) && m.keeps(atlas));
    // Another map at the same place starts anew.
    m.made(sun);
    m.made(atlas);
    CHECK(!m.keeps(atlas));
    run(128);
    CHECK(m.keeps(sun) && m.keeps(atlas));
    // More maps than there is room for: the rest is drawn twice.
    Maps many;
    for (int i = 0; i < 64; ++i) { for (uint64_t v = 1; v <= 100; ++v) many.cleared(v, 0); many.frame(true); }
    int kept = 0;
    for (uint64_t v = 1; v <= 100; ++v) kept += many.keeps(v);
    CHECK(kept == 64);
    // A hundred sorties with maps of their own: what is gone makes room, what is in use stays.
    Maps session;
    for (uint64_t sortie = 1; sortie <= 100; ++sortie) {
        for (int i = 0; i < 41 * 64; ++i) {
            session.cleared(7, 0);
            for (uint64_t v = 0; v < 15; ++v) session.cleared(sortie * 100 + v, 0);
            session.frame(true);
        }
        int here = 0;
        for (uint64_t v = 0; v < 15; ++v) here += session.keeps(sortie * 100 + v);
        CHECK(here == 15 && session.keeps(7));
    }
    CHECK(session.count().first <= 31);
    // The same after a pause of ten seconds, with nothing drawn: still known.
    for (int i = 0; i < 900; ++i) session.frame(true);
    CHECK(session.keeps(7));
    std::cout << (failed ? "FAILED\n" : "PASS shadow keep\n");
    return failed != 0;
}
