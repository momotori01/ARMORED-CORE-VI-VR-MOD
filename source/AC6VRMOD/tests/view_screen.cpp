// Where the HUD of the game's own view hangs, and how far apart the eyes see a sign and what it belongs to.
#include "view_screen.hpp"
#include "view_trial.hpp"
#include <cstdio>
#include <cstdlib>
using namespace ac6;
static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); ++failures; } } while (0)
static bool close(float a, float b, float by) { return std::abs(a - b) <= by; }

int main() {
    constexpr float degree = 3.14159265f / 180;
    Pair pair{};
    pair.panel = {{0, 0, 0, 1}, {0, 0, -2}};                       // straight ahead of the recentred head
    pair.gameFov = 45 * degree;
    auto p = viewscreen::place(pair);
    CHECK(close(p.pose.position.x, 0, 1e-5f) && close(p.pose.position.y, 0, 1e-5f) && close(p.pose.position.z, -50, 1e-3f));
    CHECK(close(p.width, 73.63f, .05f));
    // What the game draws at the edge of its picture is seen at the edge of its field of view.
    CHECK(close(std::atan(.5f * p.width * 9 / 16 / 50), 22.5f * degree, 1e-4f));
    // The size follows the field of view and nothing else.
    CHECK(close(viewscreen::place(pair, 10).width, p.width / 5, .01f));
    pair.gameFov = 60 * degree;
    CHECK(viewscreen::place(pair).width > p.width);
    for (const float odd : {0.f, -1.f, 3.2f, NAN}) { pair.gameFov = odd; CHECK(close(viewscreen::place(pair).width, p.width, .01f)); }
    pair.gameFov = 5 * degree;
    CHECK(close(viewscreen::place(pair).width, 2 * 50 * std::tan(.26f) * 16 / 9, .01f));   // held at the narrow end
    // A head recentred to the right and up: along its own line, not the room's.
    pair.gameFov = 45 * degree;
    pair.panel = {{0, -.70710678f, 0, .70710678f}, {3, 1, 0}};     // looks along +x from (1,1,0)
    p = viewscreen::place(pair);
    CHECK(close(p.pose.position.x, 51, 1e-3f) && close(p.pose.position.y, 1, 1e-4f) && close(p.pose.position.z, 0, 1e-3f));
    // The two eyes: degrees between the sign and its thing, one eye against the other.
    const auto apart = [&](float thing, float screen) { return std::abs(.064f * (1 / thing - 1 / screen)) / degree; };
    CHECK(apart(192, 50) < .06f && apart(1e6f, 50) < .08f && apart(60, 50) < .02f && apart(27, 50) < .07f && apart(15, 50) < .18f);
    CHECK(apart(192, 2) > 1.5f);
    std::printf("apart at 50 m: 15 m %.3f, 27 m %.3f, 60 m %.3f, 192 m %.3f, sky %.3f deg; at 2 m: 192 m %.2f deg\n",
                apart(15, 50), apart(27, 50), apart(60, 50), apart(192, 50), apart(1e6f, 50), apart(192, 2));
    using viewmode::View;
    static_assert(viewmode::turnAt(0, 6) == View::cockpit && viewmode::turnAt(6000, 6) == View::normal && viewmode::turnAt(12000, 6) == View::cockpit);
    static_assert(viewmode::turnAt(99999, 0) == View::cockpit);
    std::printf(failures ? "%d failed\n" : "ok\n", failures);
    return failures ? 1 : 0;
}
