// src/shadow_fit.hpp: the shape of the camera of a shadow map from the seat.
#include "shadow_fit.hpp"
#include "stereo.hpp"
#include <array>
#include <iostream>
using namespace ac6;
static int failed;
#define CHECK(x) do { if (!(x)) { std::cout << "FAIL " << __LINE__ << ": " #x "\n"; ++failed; } } while (0)

struct Camera1 {
    std::array<unsigned char, 0xd0> b{};
    Camera1(float vertical, uint32_t w, uint32_t h, float shape = 0) { put(0x50, vertical); put(0x54, .1f); put(0x58, 10.f); put(0x5c, w); put(0x60, h); put(0x6c, shape); }
    template<class T> void put(size_t at, T v) { std::memcpy(b.data() + at, &v, sizeof v); }
    float f(size_t at) const { float v; std::memcpy(&v, b.data() + at, 4); return v; }
};
struct Registers { uint64_t rcx, rdx; };

static XrView eye(float x, float l, float r, float u, float d, float turn = 0) {
    XrView v{XR_TYPE_VIEW};
    v.pose.orientation = {0, std::sin(turn / 2), 0, std::cos(turn / 2)};
    v.pose.position = {x, 0, 0};
    v.fov = {l, r, u, d};
    return v;
}

int main() {
    // The simulated Index in a picture of 16:9.
    const XrView index[2] = {eye(-.032f, -.959f, .735f, .769f, -.925f), eye(.032f, -.742f, .950f, .759f, -.933f)};
    Seat seat;
    const auto p = seat.locate(1, Camera{}, index, 16.f / 9);
    CHECK(p.has_value());
    if (!p) return 1;
    const float need = std::tan(.959f) / std::tan(.933f);          // half width over half height
    CHECK(std::abs(p->verticalFov() - 1.866f) < 1e-3f);
    CHECK(std::abs(shadowfit::share(*p) * 16 / 9 - need) < 1e-3f);
    const auto v = shadowfit::view(*p, 16.f / 9);
    CHECK(v.vertical == p->verticalFov() && std::abs(v.shape - need * 1.03f) < 1e-3f);

    // Eyes that are turned outwards see more to the sides: never narrower than the corners need.
    const XrView canted[2] = {eye(-.032f, -.87f, .82f, .769f, -.925f, .087f), eye(.032f, -.82f, .87f, .759f, -.933f, -.087f)};
    Seat other;
    const auto q = other.locate(1, Camera{}, canted, 16.f / 9);
    CHECK(q.has_value());
    if (q) {
        const auto w = shadowfit::view(*q, 16.f / 9);
        CHECK(w.shape == 0 || w.shape * std::tan(w.vertical / 2) >= std::tan(.87f + .087f));
    }
    // A picture that is no wider than the lenses stays as it is.
    Seat third;
    const auto n = third.locate(1, Camera{}, index, 1.f);
    CHECK(n && shadowfit::view(*n, 1.f).vertical == 0);
    CHECK(shadowfit::view(*p, 0).vertical == 0 && shadowfit::view(*p, NAN).vertical == 0);
    auto broken = *p;
    broken.eye[1].warp[2] = -1;
    CHECK(shadowfit::share(broken) == 1 && shadowfit::view(broken, 16.f / 9).vertical == 0);

    // The camera of one map: only the shape changes, once, and only the seat's own view.
    Camera1 c(v.vertical, 2560, 1440);
    const auto before = c;
    CHECK(shadowfit::narrow(c.b.data(), v) && c.f(0x6c) == v.shape);
    CHECK(!shadowfit::narrow(c.b.data(), v) && c.f(0x6c) == v.shape);   // the same camera comes twice in a frame
    c.put(0x6c, 0.f);
    CHECK(c.b == before.b);
    Camera1 set(v.vertical, 2560, 1440, 1.7778f);
    CHECK(shadowfit::narrow(set.b.data(), v) && set.f(0x6c) == v.shape);
    Camera1 flat(.75f, 2560, 1440);
    CHECK(!shadowfit::narrow(flat.b.data(), v) && flat.f(0x6c) == 0);
    Camera1 square(v.vertical, 1024, 1024);
    CHECK(!shadowfit::narrow(square.b.data(), v) && square.f(0x6c) == 0);
    Camera1 empty(v.vertical, 0, 0);
    CHECK(!shadowfit::narrow(empty.b.data(), v));
    Camera1 bad(v.vertical, 2560, 1440, NAN);
    CHECK(!shadowfit::narrow(bad.b.data(), v));
    CHECK(!shadowfit::narrow(nullptr, v) && !shadowfit::narrow(set.b.data(), {}));

    // The hook: off until the seat's view is known, counts what it changed.
    Camera1 h(v.vertical, 2560, 1440);
    Registers r{0, reinterpret_cast<uint64_t>(h.b.data())};
    shadowfit::enter(&r, nullptr);
    CHECK(h.f(0x6c) == 0 && shadowfit::narrowed == 0);
    shadowfit::wanted = v;
    shadowfit::enter(&r, nullptr);
    CHECK(h.f(0x6c) == v.shape && shadowfit::narrowed == 1);

    CHECK(shadowfit::requested() == 0);                                // off unless asked for
    CHECK(!shadowfit::resting(1, 3000) && !shadowfit::resting(2, 2999) && shadowfit::resting(2, 3000) && !shadowfit::resting(2, 6000));
    std::cout << (failed ? "shadow_fit FAILED\n" : "shadow_fit ok\n");
    return failed != 0;
}
