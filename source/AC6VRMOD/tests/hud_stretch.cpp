// The HUD stays out of the game's picture over a hitch, and is back in it for a flat stretch as fast as before.
#include "hud_stretch.hpp"
#include <cstdio>
#include <initializer_list>

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { std::printf("FAIL %s\n", what); ++failures; }
}
using ac6::hudstretch::Do;
using ac6::hudstretch::Stretch;
// hud.cpp as it is: it looks once a picture, after what it is told, and holds for half a second.
struct Hud {
    Stretch rule;
    bool with = true;       // false: as it was before
    uint64_t noted = 0;
    bool out = false;       // of the picture the game draws next
    bool picture(uint64_t now, bool pair, bool flat, bool off = false) {
        const bool was = out;
        const Do what = with ? rule.step(now, pair, flat, off) : pair ? Do::keep : off ? Do::leave : Do::nothing;
        if (what == Do::keep) noted = now;
        if (what == Do::leave) noted = 0;
        out = noted && now - noted <= 500;
        return was;         // whether this picture came without the HUD in it
    }
};
Hud playing(bool with) {
    Hud h;
    h.with = with;
    for (uint64_t t = 1000; t <= 2000; t += 13) (void)h.picture(t, true, false);
    return h;
}
}  // namespace

int main() {
    // A hitch: one long picture that is no pair, then pairs again.
    for (const uint64_t gap : {260, 499, 560, 640, 1400, 5000}) {
        Hud now = playing(true), before = playing(false);
        uint64_t t = 1988 + gap;
        check(now.picture(t, false, false), "the long picture itself");
        (void)before.picture(t, false, false);
        for (int i = 0; i < 40; ++i) check(now.picture(t += 13, true, false), "no pair after a hitch has the HUD in the game's picture");
        if (gap > 500) check(!before.picture(t = 1988 + gap + 13, true, false), "it had before");
    }
    // Several long ones in a row, and some that are not long.
    {
        Hud h = playing(true);
        uint64_t t = 1988;
        for (const int step : {300, 320, 13, 700, 13, 13}) check(h.picture(t += step, false, false), "in a row");
        check(h.picture(t += 13, true, false), "the pair after them");
    }
    // Nothing comes any more and nothing is shown whole either: it does not stay out for ever.
    {
        Hud h = playing(true);
        uint64_t t = 1988;
        int n = 0;
        while (h.picture(t += 13, false, false) && n < 1000) ++n;
        check(n > 8 && n < 60, "given up");
        for (int i = 0; i < 100; ++i) check(!h.picture(t += 13, false, false), "stays given up");
    }
    // A flat stretch: the picture shown whole has the HUD in it after the same time as before, with a hitch at its start or not.
    for (const uint64_t first : {13, 200, 480, 560, 2000}) for (const int empty : {0, 1, 5}) {
        Hud now = playing(true), before = playing(false);
        uint64_t t = 1988 + first - 13;
        for (int i = 0; i < empty; ++i) { t += 13; (void)now.picture(t, false, false); (void)before.picture(t, false, false); }
        int a = -1, b = -1;
        for (int i = 0; i < 100; ++i) {
            t += 13;
            if (!now.picture(t, false, true) && a < 0) a = i;
            if (!before.picture(t, false, true) && b < 0) b = i;
        }
        check(a >= 0 && b >= 0 && a <= b + 1, "a flat picture waits no longer for its HUD than before");
    }
    // One flat picture between pairs, right after a short gap: nothing jumps.
    {
        Hud h = playing(true);
        check(h.picture(2100, false, false) && h.picture(2113, false, true) && h.picture(2126, true, false) && h.picture(2139, true, false), "one flat picture");
    }
    // The monitor with the game's own view: at once, as before. And nothing is taken out before the first pair.
    {
        Hud h = playing(true);
        (void)h.picture(2001, false, false, true);
        check(!h.picture(2014, false, false, true), "the game's own view");
        check(!h.picture(2027, false, false), "a hitch there");
        Hud fresh;
        for (uint64_t t = 5000; t < 6000; t += 13) check(!fresh.picture(t, false, false), "before the first pair");
    }
    std::printf(failures ? "%d failures\n" : "hud_stretch PASS\n", failures);
    return failures != 0;
}
