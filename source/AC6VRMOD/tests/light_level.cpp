// src/light_level.hpp and what hangs on it: the player's choice, the variables for measurements before it, and a change
// while the game runs.
#include "unseen_rate.hpp"
#include "shadow_keep.hpp"
#include "dark_eye.hpp"
#include <cstdlib>
#include <iostream>
#include <string>
using namespace ac6;
static int failed;
#define CHECK(x) do { if (!(x)) { std::cout << "FAIL " << __LINE__ << ": " #x "\n"; ++failed; } } while (0)

// Everything reads its variable once: one case for each run of this program.
int main(int argc, char** argv) {
    const std::string part = argc > 1 ? argv[1] : "";
    if (part.empty()) {
        static_assert(light::parse(L"0", 1).level == light::Off && light::parse(L"2", 1).level == light::Light && light::parse(L"a", 1).turns);
        static_assert(light::parse(L"3", 1).level == light::kFirst && light::parse(L"1a", 2).level == light::kFirst && light::parse(L"", 0).level == light::kFirst);
        static_assert(light::kFirst == light::Standard);   // what no eye sees is never drawn in full, unless a measurement asks for it
        static_assert(light::next(light::Off) == light::Standard && light::next(light::Light) == light::Off);
        {   // dark_eye.hpp: black before the start and only then
            float view[60]{};
            CHECK(darkeye::black(view, false) && !darkeye::black(view, true));
            view[11] = 1; CHECK(darkeye::black(view, false));          // low AP: the panels, not the monitor
            for (const auto& [at, to] : {std::pair{11, 2.f}, {11, -1.f}, {48, .035f}, {50, .001f}, {51, .001f}}) {
                const float was = view[at];
                view[at] = to; CHECK(!darkeye::black(view, false)); view[at] = was;
            }
        }
        const std::string me = std::string("\"\"") + argv[0] + "\" ";
        const auto with = [&](const char* name, const char* value, const char* what) {
            SetEnvironmentVariableA(name, value);
            const int code = std::system((me + what + "\"").c_str());
            SetEnvironmentVariableA(name, nullptr);
            if (code) std::cout << "FAIL " << name << "=" << value << " " << what << "\n", ++failed;
        };
        with("AC6VR_LIGHT", "0", "off");
        with("AC6VR_LIGHT", "1", "standard");
        with("AC6VR_LIGHT", "2", "light");
        with("AC6VR_LIGHT", "a", "turns");
        with("AC6VR_LIGHT", "7", "first");
        SetEnvironmentVariableA("AC6VR_LIGHT", "2");
        with("AC6VR_COARSE_UNSEEN", "0", "no-unseen");
        with("AC6VR_KEEP_SHADOWS", "0", "no-shadows");
        with("AC6VR_COARSE_EDGES", "0", "no-edges");
        with("AC6VR_DARK_EYE", "0", "no-dark-eye");
        SetEnvironmentVariableA("AC6VR_LIGHT", "0");
        with("AC6VR_COARSE_UNSEEN", "2a", "measured");
        with("AC6VR_KEEP_SHADOWS", "1a", "measured-shadows");
        with("AC6VR_DARK_EYE", "1a", "measured-dark-eye");
        std::cout << (failed ? "FAILED\n" : "PASS light level\n");
        return failed != 0;
    }
    lens::Eye eye;
    eye.set(lens::round(52));
    const lens::Fov fov{-1.2f, 1.f, 1.f, -1.2f};
    const auto coarse = [&] { return eye.at(fov).within(.02f, .5f, .03f, .51f) != lens::Need::full; };
    const auto turn = [&] { (void)eye.at(fov); return eye.turn(); };
    if (part == "off" || part == "first") {
        CHECK(light::level() == (part == "first" ? int(light::kFirst) : int(light::Off)));
        if (light::level() == light::Off) CHECK(!darkeye::wanted(0) && !unseen::requested() && !shadowkeep::requested() && !shadowkeep::wanted() && !lens::edgeStep());
        light::choose(light::Standard);   // in the pause menu: the shadows wait for the next start
        CHECK(unseen::requested() == unseen::kPasses);
        if (part == "off") CHECK(!shadowkeep::requested() && !shadowkeep::wanted());
    } else if (part == "no-dark-eye") {
        CHECK(light::level() == light::Light && !darkeye::wanted(0) && unseen::requested());
    } else if (part == "measured-dark-eye") {
        CHECK(light::level() == light::Off && darkeye::wanted(0) && !darkeye::wanted(3000) && darkeye::wanted(6000));
    } else if (part == "standard") {
        CHECK(darkeye::wanted(0) && darkeye::wanted(3000));
        CHECK(unseen::requested() == unseen::kPasses && shadowkeep::requested() == 1 && shadowkeep::wanted() && !lens::edgeStep());
        const auto before = turn();
        light::choose(light::Light);
        CHECK(lens::edgeStep() == 1 && turn() != before);
        light::choose(light::Standard);
        CHECK(turn() == before);
        light::choose(light::Off);
        CHECK(!unseen::requested() && shadowkeep::requested() == 1 && !shadowkeep::wanted() && turn() == before);
        light::choose(9);
        light::choose(-1);
        CHECK(light::level() == light::Off);
        eye.set(lens::round(40));
        CHECK(turn() != before);
        light::step(6000);
        CHECK(light::level() == light::Off);   // takes no turns
    } else if (part == "light") {
        CHECK(unseen::requested() == unseen::kPasses && shadowkeep::wanted() && lens::edgeStep() == 1 && lens::kEdges[1] == 42.f);
        const bool edge = coarse();
        light::choose(light::Standard);
        CHECK(edge || !coarse());
    } else if (part == "turns") {
        CHECK(shadowkeep::requested() == 1);
        for (int i = 0; i < 6; ++i) { light::step(uint64_t(i) * 3000 + 10); CHECK(light::level() == i % 3); }
    } else if (part == "no-unseen") CHECK(!unseen::requested() && shadowkeep::wanted());
    else if (part == "no-shadows") CHECK(!shadowkeep::requested() && !shadowkeep::wanted() && unseen::requested());
    else if (part == "no-edges") CHECK(!lens::edgeStep() && unseen::requested());
    else if (part == "measured") CHECK(unseen::requested() == 2 && !unseen::resting(100) && unseen::resting(3100) && !shadowkeep::requested());
    else if (part == "measured-shadows") CHECK(shadowkeep::requested() == 2 && shadowkeep::wanted() && shadowkeep::resting(3100) && !unseen::requested());
    else CHECK(!"known");
    return failed != 0;
}
