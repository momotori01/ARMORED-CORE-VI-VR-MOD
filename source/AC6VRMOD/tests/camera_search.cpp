// The order in which a picture's constant blocks are asked for its camera (src/camera_search.hpp).
#include "../src/camera_search.hpp"
#include <cstdlib>
#include <cstring>
#include <vector>

using namespace ac6::camerasearch;
static void check(bool ok, const char* what) { if (!ok) { std::printf("camera_search: %s\n", what); std::exit(1); } }

struct Block { uint32_t bytes; bool camera; };
// A picture and one who asks: satisfied with the sixth camera, and no longer looking after the 96th.
struct Picture {
    std::vector<Block> blocks;
    int shared{};        // cameras in the constants the passes share
    int hits{6};         // satisfied with so many; 0: none of them is his
    int walks{}, scenes{}, read{};
    int ask(Order& o, bool on = true) {
        walks = scenes = read = 0;
        return o([&](const auto& wanted) {
            ++walks;
            Got g;
            for (const Block& b : blocks) {
                if (!wanted(b.bytes)) continue;
                ++g.read;
                if (!b.camera) continue;
                ++g.given;
                if ((hits && g.given >= hits) || g.given >= 96) { g.enough = b.bytes; break; }
            }
            read += g.read;
            return g;
        }, [&] { ++scenes; Got g; g.given = shared; g.read = 3; return g; }, on);
    }
};
static Picture picture(int plain, int cameras, int shared = 0) {
    Picture p;
    for (int i = 0; i < plain; ++i) p.blocks.push_back({256u + 256u * uint32_t(i % 7), false});   // 256 to 1792
    for (int i = 0; i < cameras; ++i) p.blocks.push_back({1024, true});
    p.shared = shared;
    return p;
}

int main() {
    {   // a full picture teaches the size; a quiet one is then read in its blocks of that size alone
        Order o;
        check(!o.knows(), "knows nothing at first");
        Picture full = picture(700, 20);
        check(full.ask(o) == 6 && full.walks == 1 && full.read == 706 && o.has(1024) && o.knows(), "learnt from the first");
        check(full.ask(o) == 6 && full.read == 106, "blocks of that size alone");
        Picture quiet = picture(3500, 3);
        check(quiet.ask(o) == 3 && quiet.walks == 1 && quiet.read == 503 && quiet.scenes == 0, "fewer than six: no walk over all");
        check(quiet.ask(o, false) == 3 && quiet.read == 3503, "switched off: every block, the same cameras");
    }
    {   // nothing is learnt from cameras he did not take for his, nor from few
        Order o;
        Picture quiet = picture(100, 3);
        check(quiet.ask(o) == 3 && !o.knows() && quiet.ask(o) == 3 && quiet.read == 103, "too few to be sure: all of them again");
        Picture other = picture(100, 200);
        other.hits = 0;
        check(other.ask(o) == 96 && !o.knows(), "ninety-six of another's");
    }
    {   // the scene's constants come before the walk over all
        Order o;
        picture(10, 10).ask(o);
        Picture p = picture(3000, 0, 2);
        check(p.ask(o) == 2 && p.walks == 1 && p.scenes == 1, "from the scene's constants");
        Order fresh;
        check(p.ask(fresh) == 2 && p.walks == 1 && p.read == 3000, "size unknown: all first, as before");
        check(p.ask(fresh) == 2 && p.walks == 0, "and not in every picture");
    }
    {   // the game keeps its camera in a block of another size: found by the walk over all, and learnt
        Order o;
        picture(10, 10).ask(o);
        Picture p;
        for (int i = 0; i < 8; ++i) p.blocks.push_back({768, true});
        check(p.ask(o) == 6 && p.walks == 2 && o.has(768) && o.has(1024), "another size");
        check(p.ask(o) == 6 && p.walks == 1, "known from now on");
    }
    {   // dark for a while: the walk over all grows rare, and the first picture with a camera is read at once
        Order o;
        picture(10, 10).ask(o);
        Picture dark = picture(2000, 0);
        int whole = 0, longest = 0, since = 0;
        for (int i = 0; i < 1000; ++i) {
            check(dark.ask(o) == 0, "no camera");
            since = dark.walks == 2 ? 0 : since + 1;
            whole += dark.walks == 2, longest = longest > since ? longest : since;
        }
        check(whole >= 15 && whole <= 25 && longest == 63, "rare");
        Picture light = picture(2000, 1);
        check(light.ask(o) == 1 && light.walks == 1, "at once");
        check(dark.ask(o) == 0 && dark.walks == 2, "and the count begins anew");
        // the same as every block in every picture finds, in whatever order pictures come
        check(dark.ask(o, false) == 0 && dark.walks == 1 && dark.scenes == 1, "off: one walk and the scene, always");
    }
    {   // pictures with a scene, but no thing in it (scene_step.hpp, Stage)
        Order o;
        Picture full = picture(700, 20), empty = picture(300, 0, 2), dark = picture(300, 0), one = picture(300, 1);
        check(empty.ask(o) == 2 && empty.ask(o) == 2 && o.bare() == 0, "no size is known: nobody can tell");
        check(full.ask(o) == 6 && o.bare() == 0, "full");
        for (unsigned i = 1; i <= 50; ++i) check(empty.ask(o) == 2 && o.bare() == i, "one after the other");
        check(one.ask(o) == 1 && o.bare() == 0, "one thing ends it");
        check(empty.ask(o) == 2 && o.bare() == 1 && dark.ask(o) == 0 && o.bare() == 0, "no camera at all is no empty scene");
        check(empty.ask(o) == 2 && o.bare() == 1 && empty.ask(o, false) == 2 && o.bare() == 0, "switched off: nobody can tell");
        Order two;                          // things of another size: found by the walk over all
        Picture other;
        for (int i = 0; i < 8; ++i) other.blocks.push_back({768, true});
        check(full.ask(two) == 6 && empty.ask(two) == 2 && two.bare() == 1 && other.ask(two) == 6 && two.bare() == 0, "another size");
    }
    {   // the line for the log
        Order o;
        char line[320];
        check(!o.text(line, sizeof line), "nothing asked");
        picture(693, 7).ask(o);
        picture(700, 2).ask(o);
        check(o.text(line, sizeof line) && std::strstr(line, "2 pictures, 1 from blocks of the known sizes (1024 0 0 0 B), 1 after a walk over all") &&
              std::strstr(line, "most 699"), line);
        check(!o.text(line, sizeof line), "counted once");
    }
    std::printf("camera_search: ok\n");
}
