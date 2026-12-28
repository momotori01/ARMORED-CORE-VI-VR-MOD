// src/lens_mask.hpp and its use in src/unseen_rate.hpp: nothing the lens shows may lose a pixel.
#include "unseen_rate.hpp"
#include <chrono>
#include <iostream>
#include <random>
using namespace ac6;
static int failed;
#define CHECK(x) do { if (!(x)) { std::cout << "FAIL " << __LINE__ << ": " #x "\n"; ++failed; } } while (0)

int main() {
    const lens::Fov fov{-1.42f, .97f, 1.02f, -1.33f};
    constexpr float deg = .01745329252f;
    const auto mesh = lens::round(50);
    CHECK(mesh.usable());
    const auto begin = std::chrono::steady_clock::now();
    const lens::Needs needs(&mesh, fov, 0, true);   // the corners coarse, as with AC6VR_COARSE_CORNERS=1
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
    CHECK(needs.any() && needs.hidden() > .05f && needs.hidden() < .5f);
    CHECK(ms < 50);
    // Everything within the lens is needed in full, and the corner is not.
    const float r = std::tan(50 * deg);
    int bad = 0, seen = 0;
    std::mt19937 random{7};
    std::uniform_real_distribution<float> any(0, 1);
    for (int i = 0; i < 200'000; ++i) {
        const float u = any(random), v = any(random), x = fov.l + u * (fov.r - fov.l), y = fov.u - v * (fov.u - fov.d);
        if (x * x + y * y > r * r) continue;
        ++seen;
        bad += needs.within(u, v, u + 1e-4f, v + 1e-4f) != lens::Need::full;
    }
    CHECK(seen > 100'000 && !bad);
    CHECK(needs.within(0, .98f, .02f, 1) == lens::Need::none);
    CHECK(needs.within(0, 0, 1, 1) == lens::Need::full);
    CHECK(needs.within(1.2f, .4f, 1.4f, .5f) == lens::Need::none);     // beside the picture
    CHECK(needs.within(-.5f, .4f, .5f, .5f) == lens::Need::full);
    // The share is that of the area beyond the circle, less the rim of one cell.
    int out = 0;
    for (int i = 0; i < 1000; ++i) for (int j = 0; j < 1000; ++j) {
        const float x = fov.l + (float(i) + .5f) / 1000 * (fov.r - fov.l), y = fov.u - (float(j) + .5f) / 1000 * (fov.u - fov.d);
        out += x * x + y * y > r * r;
    }
    CHECK(needs.hidden() <= float(out) / 1e6f && needs.hidden() > float(out) / 1e6f - .05f);

    // No mask, a broken one, broken angles: everything in full.
    lens::Mesh broken = mesh;
    broken.index.back() = 60'000;
    CHECK(!broken.usable() && !lens::Needs(&broken, fov, 0).any() && !lens::Needs(nullptr, fov, 0).any() && !lens::Needs().any());
    broken = mesh; broken.at[3][0] = NAN;
    CHECK(!lens::Needs(&broken, fov, 0).any());
    CHECK(!lens::Needs(&mesh, {0, 0, 1, -1}, 0).any() && lens::Needs().within(0, 0, 1, 1) == lens::Need::full);
    // The rim: 2x2 from there on, never inside of it.
    const lens::Needs rim(&mesh, fov, 40, true);
    CHECK(rim.full() < needs.full() && std::abs(rim.hidden() - needs.hidden()) < 1e-6f);
    const float q = std::tan(40 * deg);
    bad = 0;
    for (int i = 0; i < 200'000; ++i) {
        const float u = any(random), v = any(random), x = fov.l + u * (fov.r - fov.l), y = fov.u - v * (fov.u - fov.d);
        const auto n = rim.within(u, v, u + 1e-4f, v + 1e-4f);
        if (x * x + y * y < q * q) bad += n != lens::Need::full;
        else if (x * x + y * y < r * r) bad += n == lens::Need::none;
    }
    CHECK(!bad);

    // The headset's picture: tiles that touch the lens are fine.
    const unseen::Size eye{2804, 2804}, game{2560, 1440};
    const auto own = unseen::plan(needs, eye, 16, D3D12_SHADING_RATE_4X4);
    CHECK(own.size() == 176 * 176);
    // The game's picture, seen through a turned eye: a warp with perspective.
    const unseen::Warp w{.02f, -.05f, 1.f, 0, .52f, .03f, .12f, 0, -.02f, 1.08f, .05f, 0};
    const auto plain = unseen::plan(w, game, 16, 64, D3D12_SHADING_RATE_4X4), both = unseen::plan(w, game, 16, 64, D3D12_SHADING_RATE_4X4, &needs);
    bad = 0;
    int finer = 0, near_ = 0;
    for (size_t i = 0; i < plain.size(); ++i) finer += both[i] < plain[i];
    CHECK(!finer);
    for (int i = 0; i < 300'000; ++i) {
        const float u = any(random), v = any(random), x = fov.l + u * (fov.r - fov.l), y = fov.u - v * (fov.u - fov.d);
        if (x * x + y * y > r * r) continue;
        bad += own[size_t(v * 2804 / 16) * 176 + size_t(u * 2804 / 16)] != 0;
        const float h = w[2] + u * w[6] + v * w[10], px = (w[0] + u * w[4] + v * w[8]) / h * 2560, py = (w[1] + u * w[5] + v * w[9]) / h * 1440;
        // The seen pixel and what lies up to a border away from it.
        for (const auto [dx, dy] : {std::pair{0.f, 0.f}, {60.f, 0.f}, {-60.f, 0.f}, {0.f, 60.f}, {0.f, -60.f}}) {
            const float a = px + dx, b = py + dy;
            if (a >= 0 && a < 2560 && b >= 0 && b < 1440) near_ += both[size_t(b / 16) * 160 + size_t(a / 16)] != 0;
        }
    }
    CHECK(!bad && !near_);
    const auto share = [](const auto& p) { return 100. * double(std::count(p.begin(), p.end(), uint8_t(0))) / double(p.size()); };
    CHECK(share(both) < share(plain));
    // As it is played: the lens is known to those who ask, and nothing of the eye's picture is coarse for it.
    const lens::Needs played(&mesh, fov, 0);
    CHECK(played.any() && !played.coarser() && played.hidden() == needs.hidden());
    CHECK(played.within(0, .98f, .02f, 1) == lens::Need::none && played.drawn(0, .98f, .02f, 1) == lens::Need::full);
    const auto whole = unseen::plan(played, eye, 16, D3D12_SHADING_RATE_4X4), same = unseen::plan(w, game, 16, 64, D3D12_SHADING_RATE_4X4, &played);
    CHECK(std::all_of(whole.begin(), whole.end(), [](uint8_t x) { return !x; }) && same == plain);
    // With the rim of the view: 2x2 also behind the lens's edge, never 4x4 in the eye's picture.
    const lens::Needs light(&mesh, fov, 40);
    CHECK(light.coarser() && light.drawn(0, .98f, .02f, 1) == lens::Need::half && light.drawn(0, 0, 1, 1) == lens::Need::full);
    const auto rimmed = unseen::plan(light, eye, 16, D3D12_SHADING_RATE_4X4);
    CHECK(std::count(rimmed.begin(), rimmed.end(), uint8_t(D3D12_SHADING_RATE_2X2)) > 0 &&
          std::none_of(rimmed.begin(), rimmed.end(), [](uint8_t x) { return x == D3D12_SHADING_RATE_4X4; }));
    // The cache follows the angles and the mask.
    lens::Eye e;
    e.set(mesh);
    CHECK(e.at(fov).any() && !e.at(fov).coarser() && &e.at(fov) == &e.at(fov));
    e.set({});
    CHECK(!e.at(fov).any());
    {   // the same lenses once more, after a connection that broke; and others
        lens::Eye eye;
        const auto none = eye.turn();
        eye.set({});
        const auto empty = eye.turn();
        eye.set({});
        CHECK(empty != none && eye.turn() == empty);
        eye.set(lens::round(50));
        const auto fifty = eye.turn();
        const auto* made = &eye.at(fov);
        const float share = made->hidden();
        eye.set(lens::round(50));
        CHECK(fifty != empty && eye.turn() == fifty && eye.at(fov).hidden() == share && share > 0);
        eye.set(lens::round(40));
        CHECK(eye.turn() != fifty && eye.at(fov).hidden() > share);
    }
    std::cout << "needs worked out in " << ms << " ms, hidden " << 100 * needs.hidden() << " % of " << 100. * out / 1e6 << " %; the headset's picture in full "
              << share(own) << " %, the game's " << share(plain) << " -> " << share(both) << " %\n";
    std::cout << (failed ? "FAILED\n" : "PASS lens mask\n");
    return failed != 0;
}
