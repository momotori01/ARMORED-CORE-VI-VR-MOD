#include "pad_plan.hpp"
#include <cstdio>
#include <cstdlib>
#include <string>

using namespace ac6::padplan;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); ++failures; } } while (0)

int main() {
    // A typical strafe follow-up: boost toggle, a long hold, backwards, R3, right stick.
    const auto p = parse("key:LSHIFT:120;wait:500;key:A:1500;wait:400;key:S+D:1200;"
                         "pad:btn=RS:120;wait:800;pad:rx=24000,ly=-32768:1000;pad:btn=LB|0x0200:50");
    CHECK(!p);  // a named and a numeric button cannot be mixed in one btn=
    const auto q = parse("key:LSHIFT:120;wait:500;key:A:1500;wait:400;key:S+D:1200;"
                         "pad:btn=RS:120;wait:800;pad:rx=24000,ly=-32768:1000;pad:btn=0x0300,lt=255:50");
    CHECK(q && q->count == 9);
    if (q) {
        CHECK(q->steps[0].kind == Kind::key && q->steps[0].keys[0] == 0x2A && q->steps[0].ms == 120);
        CHECK(q->steps[1].kind == Kind::wait && q->steps[1].ms == 500);
        CHECK(q->steps[4].keys[0] == 0x1F && q->steps[4].keys[1] == 0x20 && q->steps[4].keys[2] == 0);
        CHECK(q->steps[5].kind == Kind::pad && q->steps[5].pad.buttons == 0x0080);
        CHECK(q->steps[7].pad.rx == 24000 && q->steps[7].pad.ly == -32768 && !q->steps[7].pad.buttons);
        CHECK(q->steps[8].pad.buttons == 0x0300 && q->steps[8].pad.lt == 255);
        CHECK(q->total == 120 + 500 + 1500 + 400 + 1200 + 120 + 800 + 1000 + 50);
        Player play(*q);
        CHECK(!play.started() && play.at(0) == q->count);
        play.start(1000);
        CHECK(play.at(1000) == 0 && play.at(1119) == 0 && play.at(1120) == 1);
        CHECK(play.at(1000 + q->total - 1) == 8 && play.finished(1000 + q->total));
    }
    CHECK(parse("pad:btn=A|B|X|Y|LB|RB|LS|RS|UP|DOWN|LEFT|RIGHT|START|BACK:10")->steps[0].pad.buttons == 0xF3FF);
    CHECK(parse("key:0x2A:10")->steps[0].keys[0] == 0x2A);
    // Refused: empty, unknown kinds or names, out of range, neutral pad, too long.
    CHECK(!parse(""));
    CHECK(!parse(";;"));
    CHECK(!parse("jump:100"));
    CHECK(!parse("key:NOPE:100"));
    CHECK(!parse("key::100"));
    CHECK(!parse("key:A+B+C+D+E:100"));
    CHECK(!parse("key:A:9"));
    CHECK(!parse("key:A:5001"));
    CHECK(!parse("pad:lx=0:100"));
    CHECK(!parse("pad:lx=40000:100"));
    CHECK(!parse("pad:lt=256:100"));
    CHECK(!parse("pad:zz=1:100"));
    CHECK(!parse("wait:5000;wait:5000;wait:5000;wait:5000;wait:10"));  // over 20000 ms
    {
        std::string many;
        for (int i = 0; i < 33; ++i) many += "wait:10;";
        CHECK(!parse(many));
    }
    CHECK(parse("wait:5000;wait:5000;wait:5000;wait:5000")->total == 20000);
    // Mouse steps: speed in counts per second and buttons.
    const auto m = parse("mouse:dy=-3000:1500;mouse:dx=200,dy=3000,btn=L|R:2000;mouse:btn=M:100");
    CHECK(m && m->count == 3 && m->total == 3600);
    if (m) {
        CHECK(m->steps[0].kind == Kind::mouse && m->steps[0].mouse.dy == -3000 && !m->steps[0].mouse.buttons);
        CHECK(m->steps[1].mouse.dx == 200 && m->steps[1].mouse.buttons == 3 && m->steps[2].mouse.buttons == 4);
        CHECK(std::string(name(Kind::mouse)) == "mouse" && m->steps[1].pad.neutral());
    }
    // Keys held during a mouse step.
    const auto both = parse("mouse:dx=1500,keys=W+A:900;mouse:keys=D,btn=M:100;key:W:100");
    CHECK(both && both->count == 3);
    if (both) {
        CHECK(both->steps[0].kind == Kind::mouse && both->steps[0].mouse.dx == 1500);
        CHECK(both->steps[0].keys[0] == 0x11 && both->steps[0].keys[1] == 0x1E && !both->steps[0].keys[2]);
        CHECK(both->steps[1].keys[0] == 0x20 && both->steps[1].mouse.buttons == 4);
        CHECK(both->steps[2].kind == Kind::key && both->steps[2].mouse.neutral());
    }
    CHECK(m && !m->steps[0].keys[0]);
    CHECK(!parse("mouse:keys=W:100"));            // no mouse part: that is a key step
    CHECK(!parse("mouse:dx=100,keys=:100"));
    CHECK(!parse("mouse:dx=100,keys=NOPE:100"));
    CHECK(!parse("mouse:dx=100,keys=W,keys=A:100"));
    CHECK(!parse("mouse:dx=100,keys=W+A+S+D+Q:100"));
    CHECK(!parse("mouse:dx=0:100"));
    CHECK(!parse("mouse:dx=20001:100"));
    CHECK(!parse("mouse:btn=X:100"));
    CHECK(!parse("mouse:rx=5:100"));
    CHECK(!parse("mouse::100"));
    {
        // 1 s at 1000 counts/s read every 7 ms: whole counts add up, both signs.
        MouseFeed feed;
        Mouse v;
        v.dx = 1000;
        v.dy = -333;
        int x = 0, y = 0;
        for (uint64_t t = 0; t <= 994000; t += 7000) { const auto c = feed.read(1, v, 5000000 + t); x += c.x; y += c.y; }
        CHECK(x == 994 && (y == -331 || y == -330));
        CHECK(feed.read(2, v, 5994000).x == 0);        // a new step starts from rest
        CHECK(feed.read(2, v, 9000000).x == 100);      // a stall is capped at 100 ms
    }
    if (failures) return 1;
    std::puts("PASS pad plan: keys, pad states, mouse, waits, limits");
    return 0;
}
