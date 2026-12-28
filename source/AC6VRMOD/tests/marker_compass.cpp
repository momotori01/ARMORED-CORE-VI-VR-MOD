// The friends on the game's compass (marker_compass.hpp): where a mark stands, whose name is written, where the compass is in the picture of
// each eye. And the pilot's own scan (ac6_scan.hpp): whom it reaches, how long, and that AUTO SCAN writes no names.
#include "ac6_scan.hpp"
#include "desktop_view.hpp"
#include "marker_compass.hpp"
#include <cstring>
#include <iostream>
#include <map>
using namespace ac6;
namespace mc = ac6::markercompass;
#define CHECK(x) do { if (!(x)) { std::cerr << "marker_compass line " << __LINE__ << ": " << #x << "\n"; return 1; } } while (false)
namespace {
constexpr float d = hudaim::kDegree;
bool close(float a, float b, float by = 1e-4f) { return std::abs(a - b) <= by; }
Rot about(Vec axis, float a) { const float s = std::sin(.5f * a); return {axis.x * s, axis.y * s, axis.z * s, std::cos(.5f * a)}; }
struct Room final : mem::Memory {
    static constexpr uintptr_t image = 0x140000000, chr = 0x7FF400000000, modules = 0x7FF400001000, scan_ = 0x7FF400002000;
    std::map<uintptr_t, uint8_t> bytes;
    bool read(uintptr_t a, void* out, size_t n) const noexcept override {
        for (size_t i = 0; i < n; ++i) { const auto b = bytes.find(a + i); if (b == bytes.end()) return false; static_cast<uint8_t*>(out)[i] = b->second; }
        return true;
    }
    bool write(uintptr_t, const void*, size_t) const noexcept override { return false; }
    uintptr_t base() const noexcept override { return image; }
    template <class T> void poke(uintptr_t a, const T& v) { const auto* p = reinterpret_cast<const uint8_t*>(&v); for (size_t i = 0; i < sizeof v; ++i) bytes[a + i] = p[i]; }
};
int scans() {
    namespace s = ac6::scan;
    Room m;
    CHECK(!s::supported(m) && !s::read(m, Room::chr));
    for (const auto& k : s::kSites) for (uint8_t i = 0; i < k.size; ++i) m.bytes[Room::image + k.rva + i] = k.bytes[i];
    CHECK(s::supported(m));
    m.bytes[Room::image + s::kSites[1].rva + 3] ^= 1;
    CHECK(!s::supported(m));
    m.poke(Room::chr + mem::off::Chr_Modules, uint64_t(Room::modules));
    m.poke(Room::modules + s::off::Mod_Scan, uint64_t(Room::scan_));
    m.poke(Room::scan_, uint64_t(Room::image + s::rva::Vtable));
    m.poke(Room::scan_ + s::off::Mod_Owner, uint64_t(Room::chr));
    const auto set = [&](uint8_t kind, float left, float wait, int cone, float range) {
        m.poke(Room::scan_ + s::off::Kind, kind); m.poke(Room::scan_ + s::off::Left, left); m.poke(Room::scan_ + s::off::Wait, wait);
        m.poke(Room::scan_ + s::off::Cone, cone); m.poke(Room::scan_ + s::off::Range, range);
    };
    set(0, 6.f, .5f, 120, 500.f);
    auto r = s::read(m, Room::chr);
    CHECK(r && r->left == 6 && r->wait == .5f && r->cone == 120 && r->range == 500 && !r->kind && !r->shows());
    set(0, 6.f, 0, 120, 500.f); CHECK(s::read(m, Room::chr)->shows());
    set(0, 0, 0, 120, 500.f); CHECK(!s::read(m, Room::chr)->shows());
    set(2, 6.f, 0, 120, 500.f); CHECK(!s::read(m, Room::chr));
    set(0, NAN, 0, 120, 500.f); CHECK(!s::read(m, Room::chr));
    set(0, 6.f, 0, 120, 500.f);
    m.poke(Room::scan_ + s::off::Mod_Owner, uint64_t(Room::chr + 16)); CHECK(!s::read(m, Room::chr));       // of another one
    m.poke(Room::scan_ + s::off::Mod_Owner, uint64_t(Room::chr));
    m.poke(Room::scan_, uint64_t(Room::image)); CHECK(!s::read(m, Room::chr));                                // no scan module
    // How far and how wide. An AC faces -Z of its own; turned by a, it faces (-sin a, -cos a).
    const s::Reading wide{1, 0, 5, 0, 500, 120};
    for (const float a : {0.f, .7f, 2.5f, -1.9f}) {
        const mem::Pose own{{0, std::sin(.5f * a), 0, std::cos(.5f * a)}, {100, 20, -50}};
        const auto at = [&](float side, float far_, float up) { const float b = a - side * d; return mem::Vec3{100 - std::sin(b) * far_, 20 + up, -50 - std::cos(b) * far_}; };
        CHECK(s::reaches(wide, own, at(0, 400, 0)) && s::reaches(wide, own, at(59, 400, 0)) && s::reaches(wide, own, at(-59, 400, 0)));
        CHECK(!s::reaches(wide, own, at(61, 400, 0)) && !s::reaches(wide, own, at(-61, 400, 0)) && !s::reaches(wide, own, at(180, 40, 0)));
        CHECK(!s::reaches(wide, own, at(0, 501, 0)) && !s::reaches(wide, own, at(0, 400, 310)) && s::reaches(wide, own, at(0, 400, 290)));    // through the air, not over the ground
        CHECK(s::reaches({1, 0, 5, 0, 500, 360}, own, at(180, 40, 0)));
    }
    // A scan from its press to its end. Whom it shows, and how strongly.
    using Near = std::array<bool, friendtags::kMost>;
    const auto run = [&](uint8_t kind, std::optional<int64_t> automatic, auto each) {
        s::Echo echo;
        s::Reading now{1, kind, 0, 0, 500, 120};
        int64_t ms = 10'000;
        for (int i = 0; i < 3; ++i) { (void)echo.step(now, ms, automatic, {}); ms += 16; }
        now.left = 4; now.wait = .5f;
        const int64_t press = ms;
        for (; ms < press + 6000; ms += 16) {
            const auto near_ = each(-1, float(ms - press), s::Echo::Each{});
            const auto out = echo.step(now, ms, automatic, now.shows() ? near_ : Near{});
            if (echo.begun() != (ms == press)) return false;
            if (!each(1, float(ms - press), out)[0]) return false;
            if (now.wait > 0) now.wait -= .016f; else now.left = std::max(0.f, now.left - .016f);
        }
        return true;
    };
    const Near yes{true, true, true}, no{};
    // The first is always near, the second comes into it after a second, the third never. A scanner that goes on searching finds the second then.
    const auto near_ = [](float t) { return Near{true, t > 1500, false}; };
    CHECK(run(0, {}, [&](int what, float t, const s::Echo::Each& o) -> Near {
        if (what < 0) return near_(t);
        const bool good = t < 480 ? !o[0] && !o[1] : t > 4560 ? !o[0] : t > 800 && t < 3900 ? o[0] == 1 && (t < 1490) == (o[1] == 0) : o[0] >= 0 && o[0] <= 1;
        return good && !o[2] ? yes : no;
    }));
    CHECK(run(1, {}, [&](int what, float t, const s::Echo::Each& o) -> Near {
        if (what < 0) return near_(t);
        return (t < 800 || t > 3900 || o[0] == 1) && !o[1] && !o[2] ? yes : no;                               // one that searches once does not
    }));
    // It comes and goes softly.
    float last = 0, most = 0;
    CHECK(run(0, {}, [&](int what, float, const s::Echo::Each& o) -> Near {
        if (what < 0) return yes;
        const bool soft = std::abs(o[0] - last) < .13f;
        last = o[0]; most = std::max(most, last);
        return soft ? yes : no;
    }));
    CHECK(most == 1 && last == 0);
    // AUTO SCAN has pressed just before, or long ago.
    CHECK(run(0, 9'900, [&](int what, float, const s::Echo::Each& o) -> Near { return what < 0 || !o[0] ? yes : no; }));
    CHECK(run(0, 5'000, [&](int what, float t, const s::Echo::Each& o) -> Near { return what < 0 || t < 800 || t > 3900 || o[0] == 1 ? yes : no; }));
    // The add-on meets a scan that is on already, and another AC: nothing.
    s::Echo echo;
    CHECK(!echo.step(s::Reading{1, 0, 3, 0, 500, 120}, 1, {}, yes)[0] && !echo.step(s::Reading{1, 0, 2.9f, 0, 500, 120}, 100, {}, yes)[0]);
    CHECK(!echo.step(s::Reading{2, 0, 5, 0, 500, 120}, 200, {}, yes)[0] && !echo.step({}, 300, {}, yes)[0]);
    return 0;
}
int places() {
    // As the game counts: the camera looks along (sin a, cos a), and what is to its right is to the right on the compass.
    for (const float a : {0.f, 1.f, -2.6f, 3.1f}) for (const float tilt : {0.f, .5f, -1.2f}) {
        Camera game;
        game.position = {10, 500, -30};
        game.right = {std::cos(a), 0, -std::sin(a)};
        game.forward = {std::sin(a) * std::cos(tilt), std::sin(tilt), std::cos(a) * std::cos(tilt)};
        game.up = cross(game.forward, game.right);
        CHECK(game.usable());
        for (const float b : {0.f, 30.f, -75.f, 179.f, -120.f})
            for (const Vec own : {game.position, plus(game.position, scale(game.forward, 27))})      // wherever that camera is
                CHECK(close(mc::bearing(game, own, plus(own, {std::sin(a + b * d) * 300, -480, std::cos(a + b * d) * 300})), b, .01f));
    }
    // A run of the game (markers-friends-1): the camera's place and heading in four pictures, and where the game had its own mark on that friend, 60 m away.
    struct Seen { Vec camera; float heading, mark; };
    for (const Seen& s : {Seen{{467.3f, 1738.2f, 1176.7f}, 134.8f, 68.6f}, Seen{{481.1f, 1738.2f, 1184.1f}, 168.5f, 34.7f},
                          Seen{{508.9f, 1738.2f, 1172.7f}, -123.8f, -32.3f}, Seen{{513.5f, 1738.2f, 1158.4f}, -91.5f, -64.5f}}) {
        Camera game;
        const float a = s.heading * d;
        game.position = s.camera;
        game.right = {std::cos(a), 0, -std::sin(a)};
        game.forward = {std::sin(a), 0, std::cos(a)};
        CHECK(close(mc::bearing(game, {486.6f, 1734.6f, 1157.7f}, {463.f, 1744.f, 1103.2f}), s.mark, 1.f));
    }
    mc::Order order;
    const auto put = [&](std::array<mc::Mark, 3> m) { order(m); return m; };
    const auto one = [](float bearing, float metres, float name = 60, bool down = false) { return mc::Mark{true, down, bearing, metres, name}; };
    auto m = put({one(22.5f, 100), {}, one(-45, 200)});
    CHECK(m[0].shown && m[0].named && close(m[0].at, 132.25f) && !m[1].shown && m[2].named && close(m[2].at, -264.5f) && m[0].rank < m[2].rank);
    m = put({one(0, 100), one(5, 60), one(40, 300)});                                                        // two names in one place: the nearer one's
    CHECK(!m[0].named && m[0].shown && m[1].named && m[2].named && m[1].rank == 0);
    m = put({one(0, 100, 60, true), one(5, 60), one(40, 300)});                                              // shot down goes before
    CHECK(m[0].named && !m[1].named && m[1].shown && m[0].rank == 0);
    m = put({one(120, 100), one(150, 60), one(-179, 300)});                                                  // at the ends
    CHECK(m[1].shown && m[1].named && m[1].end == 1 && m[1].at == mc::edge && !m[0].shown && m[2].end == -1 && m[2].named && m[2].at == -mc::edge);
    order = {};
    m = put({one(74.7f, 100), {}, {}}); CHECK(!m[0].end);
    m = put({one(74.95f, 100), {}, {}}); CHECK(m[0].end == 1);
    m = put({one(74.2f, 100), {}, {}}); CHECK(m[0].end == 1);                                                // it does not go to and fro there
    m = put({one(73.4f, 100), {}, {}}); CHECK(!m[0].end && close(m[0].at, 73.4f * mc::degree, .01f));
    m = put({one(180, 100), {}, {}}); CHECK(m[0].end == 1);
    m = put({one(-180, 100), {}, {}}); CHECK(m[0].end == -1);
    order = {};
    m = put({one(0, 100), one(3, 101), {}}); CHECK(m[0].named);
    m = put({one(0, 102), one(3, 101), {}}); CHECK(m[0].named);                                              // nor do two names
    m = put({one(0, 120), one(3, 101), {}}); CHECK(m[1].named);
    // A name at the end reaches inwards, and one beside it knows that.
    m = put({one(100, 50, 100), one(62, 90, 60), one(40, 95, 60)}); CHECK(m[0].named && !m[1].named && m[2].named);
    m = put({one(NAN, 50), one(10, NAN), one(0, 1, 0)}); CHECK(!m[0].shown && !m[1].shown && m[2].shown && !m[2].named);
    return 0;
}
int planes() {
    // In the window: the pixels of the game's compass, by the way that window_mirror.hpp's pins go.
    for (const float aspect : {16 / 9.f, 21 / 9.f, 16 / 10.f, 4 / 3.f}) {
        XrView eyes[2];
        desktop::place(eyes, about({0, 1, 0}, .3f), aspect);
        Pair pair{};
        for (int i = 0; i < 2; ++i) {
            auto& e = pair.eye[i];
            e.view = eyes[i];
            e.optical.position = {5, 6, 7};
            e.r = std::tan(eyes[i].fov.angleRight); e.l = -e.r; e.u = std::tan(eyes[i].fov.angleUp); e.d = -e.u;
        }
        const auto& e = pair.eye[0];
        const auto pins = desktop::pins(false, (e.r - e.l) / (e.u - e.d));
        const auto stage = HudStage::of(uint32_t(std::lround(aspect * 1080)), 1080);
        const auto p = mc::onWindow(pair, pins.part[pins.count - 1], pins.lift);
        CHECK(p && !p->glass);
        for (const float x : {-455.f, 0.f, 200.f}) for (const float y : {0.f, 30.f, -40.f}) {
            const auto uv = e.project(p->point(x, y));
            CHECK(uv && close(uv->x, (stage.left + (960 + x) / 1920 * stage.width) / (aspect * 1080), 1e-3f) && close(uv->y, (stage.top + (1006 - y) / 1080 * stage.height) / 1080 - pins.lift, 1e-3f));
        }
    }
    CHECK(!mc::onWindow(Pair{}, {.2f, .8f, .8f, .9f}, 0));
    // It gives way to the circle, and only there.
    hudaim::Spot rest;
    for (const float x : {-440.f, 0.f, 440.f}) CHECK(mc::clear(rest, x) == 1);
    rest.at.up = 18 * d;
    CHECK(mc::clear(rest, 0) == 0 && mc::clear(rest, 440) == 1);
    return 0;
}
}  // namespace
int main() {
    if (scans() || places() || planes()) return 1;
    std::cout << "marker_compass ok\n";
}
