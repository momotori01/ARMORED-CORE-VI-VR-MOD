// The window beside the headset (window_mirror.hpp): the part of the eye's picture that is shown, the maps to the eye
// and to the HUD's panel, and the pass itself on the software renderer.
#include "window_mirror.hpp"
#include "unseen_rate.hpp"
#include <dxgi1_4.h>
#include <d3d12sdklayers.h>
#include <cstdio>
#include <vector>
#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "d3dcompiler.lib")
using namespace ac6;
using Microsoft::WRL::ComPtr;
#define CHECK(...) do { if (!(__VA_ARGS__)) { std::printf("window_mirror check failed at %d: %s\n", __LINE__, #__VA_ARGS__); return 1; } } while (false)
#define HR(...) CHECK(SUCCEEDED(__VA_ARGS__))

static Rot about(Vec a, float t) { const float s = std::sin(t / 2); return {a.x * s, a.y * s, a.z * s, std::cos(t / 2)}; }
static Rot times(Rot a, Rot b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
// The Index as its runtime gave it (tests/paced_runtime.cpp), optionally with both eyes turned outwards, any head.
static Pair optics(float outwards, Rot head = {0, 0, 0, 1}, Vec at = {}) {
    Pair p{7};
    for (int i = 0; i < 2; ++i) {
        auto& e = p.eye[i];
        e.sampledAt = 7;
        e.view = {XR_TYPE_VIEW};
        e.view.pose = {times(head, about({0, 1, 0}, i ? -outwards : outwards)), plus(at, rotate(head, {i ? .032f : -.032f, 0, 0}))};
        e.view.fov = i ? XrFovf{-.742f, .950f, .759f, -.933f} : XrFovf{-.959f, .735f, .769f, -.925f};
        e.l = std::tan(e.view.fov.angleLeft); e.r = std::tan(e.view.fov.angleRight);
        e.u = std::tan(e.view.fov.angleUp); e.d = std::tan(e.view.fov.angleDown);
    }
    p.panel = {head, plus(at, rotate(head, {0, 0, -2}))};
    return p;
}
static float wide(const mirror::Crop& c) { return c.r - c.l; }

// What the lens hides stays out of the window, and with it whatever is drawn in blocks of 4x4 (unseen_rate.hpp): beside the
// eye's part of the game's picture, and in its corners where they are coarse, too (AC6VR_COARSE_CORNERS). Every pixel of
// the window, and the neighbours that the filter mixes in.
static int nothingHidden() {
    constexpr uint32_t tile = 16;
    constexpr auto coarse = uint8_t(D3D12_SHADING_RATE_4X4);
    const unseen::Size own{1402, 1402}, game{2560, 1440};
    unsigned blocks = 0;
    for (const float degrees : {42.f, 46.f, 50.f, 52.f, 56.f}) for (const float outwards : {0.f, .0873f}) for (int eye = 0; eye < 2; ++eye) {
        const auto p = optics(outwards);
        const auto& e = p.eye[eye];
        lens::Eye glass;
        glass.set(lens::round(degrees));
        const auto& needs = glass.at({e.l, e.r, e.u, e.d});
        const auto rates = unseen::plan(needs, own, tile, coarse);
        // The game's one wide picture, 16:9, and where this eye's lies in it.
        const float tx = 1.75f, ty = tx * 9 / 16;
        const unseen::Warp warp{(e.l + tx) / (2 * tx), (ty - e.u) / (2 * ty), 1, 0, (e.r - e.l) / (2 * tx), 0, 0, 0, 0, (e.u - e.d) / (2 * ty), 0, 0};
        const auto wide = unseen::plan(warp, game, tile, float(game.width) / 40, coarse, &needs);
        CHECK(needs.hidden() > .02f);
        blocks += unsigned(std::count(wide.begin(), wide.end(), coarse));
        const auto rate = [&](const std::vector<uint8_t>& r, const unseen::Size& z, float x, float y) {   // a pixel's
            const auto at = [](float v, uint32_t n) { return std::min(uint32_t(std::max(v, 0.f)), n - 1) / tile; };
            return r[size_t(at(y, z.height)) * ((z.width + tile - 1) / tile) + at(x, z.width)];
        };
        for (const float aspect : {16.f / 9, 16.f / 10, 21.f / 9, 32.f / 9}) {
            const auto c = mirror::frame(p, eye, aspect, &needs);
            CHECK(c.usable() && std::abs((c.r - c.l) / (c.u - c.d) - aspect) < 1e-3f && c.up >= 0 && c.down >= 0);
            // As far up and down as it may go with the head's nod, too.
            for (const float by : {0.f, c.up, -c.down}) if (by == 0 || aspect == 16.f / 9) {
            const auto g = mirror::eyeGrid(p, eye, c.moved(by));
            for (int k = 0; k <= 270; ++k) for (int i = 0; i <= 480; ++i) {
                const Vec m = mirror::through(g, float(i) / 480, float(k) / 270);
                const float u = m.x / m.z, v = m.y / m.z;
                for (const float d : {-.5f, .5f}) {
                    const float x = std::clamp(u + d / own.width, 0.f, .999f), y = std::clamp(v + d / own.height, 0.f, .999f);
                    CHECK(needs.within(x, y, x + 1e-5f, y + 1e-5f) != lens::Need::none);
                    CHECK(rate(rates, own, u * own.width + d, v * own.height + d) != coarse);
                }
                CHECK(rate(wide, game, (warp[0] + u * warp[4]) * game.width, (warp[1] + v * warp[9]) * game.height) != coarse);
            }
            }
        }
    }
    CHECK(blocks > 1000);
    std::printf("window_mirror: nothing in the window that a lens hides, or of the %u coarse tiles\n", blocks);
    return 0;
}

// Where a direction of the cabin (tangents from the recentred head) is in the window, 0 to 1 while it is in it.
static std::array<float, 2> inWindow(const Pair& p, const mirror::Crop& c, float x, float y) {
    const Vec d = rotate(inverse(p.eye[0].view.pose.orientation), rotate(p.board().orientation, Vec{x, y, -1}));
    if (!(d.z < 0)) return {-9, -9};
    return {(-d.x / d.z - c.l) / wide(c), (c.u + d.y / d.z) / (c.u - c.d)};
}
// Bias the mirror upwards and keep the upper HUD when the player nods (follow()).
static int follows() {
    const Rot aside = about({0, 1, 0}, 1.1f);      // the cabin does not look where the runtime's room does
    const auto held = [&](float up, float lean, float turn) {
        auto p = optics(0, times(aside, times(about({0, 1, 0}, -turn / 57.2958f), times(about({1, 0, 0}, up / 57.2958f), about({0, 0, 1}, lean / 57.2958f)))));
        p.panel.orientation = aside;
        return p;
    };
    const auto in = [](std::array<float, 2> a) { return a[0] >= 0 && a[0] <= 1 && a[1] >= 0 && a[1] <= 1; };
    for (int eye = 0; eye < 2; ++eye) {
        const auto rest = mirror::frame(held(0, 0, 0), eye, 16.f / 9);
        CHECK(wide(rest) > 2.3f && rest.up > .2f && rest.down > .4f);
        CHECK(std::abs(rest.u / (rest.u - rest.d) - .55f) < 1e-5f);
        CHECK(std::abs(mirror::follow(rest, held(0, 0, 0)).u - rest.u) < 1e-5f);
        for (float up = -14; up <= 6; up += .5f) for (const float turn : {-8.f, 0.f, 8.f}) for (const float lean : {-3.f, 0.f, 3.f}) {
            const auto p = held(up, lean, turn);
            const auto c = mirror::follow(rest, p);
            CHECK(std::abs(wide(c) - wide(rest)) < 1e-6f && std::abs((c.u - c.d) - (rest.u - rest.d)) < 1e-5f);      // moved and nothing else
            for (const float x : {-.38f, .38f}) CHECK(in(inWindow(p, c, x, lean == 0 && turn == 0 ? .38f : .34f)));    // the compass
            for (const float x : {-.365f, .365f}) CHECK(in(inWindow(p, c, x, .3165f)));                               // the COM
            CHECK(c.u >= rest.u && c.u > -c.d);
            for (const float x : {-.42f, .40f}) CHECK(in(inWindow(p, c, x, -.35f))); // upper instruments
        }
        // Keep the boss gauge and the reticle.
        for (float up = -12; up <= 2; up += 1) {
            const auto p = held(up, 0, 0);
            CHECK(in(inWindow(p, mirror::follow(rest, p, 1), 0, .455f)) && in(inWindow(p, mirror::follow(rest, p, 1), 0, 0.f)));
        }
        // At a deep nod the gauge would leave the frame without the extra headroom.
        const auto nod = held(-16, 0, 0);
        CHECK(!in(inWindow(nod, rest, 0, .455f)));
        CHECK(in(inWindow(nod, mirror::follow(rest, nod, 1), 0, .455f)));
        CHECK(mirror::follow(rest, nod, 1).u > mirror::follow(rest, nod).u);
        // Never beyond what the eye has, wherever the head turns, and no jump on the way.
        float before = mirror::follow(rest, held(-89, 5, 0)).u;
        for (float up = -89; up <= 89; up += .25f) {
            const auto c = mirror::follow(rest, held(up, 5, 0));
            CHECK(c.up > -1e-4f && c.down > -1e-4f && std::abs(c.u - before) < .03f && c.u > .2f * (c.u - c.d) && c.d < 0);
            before = c.u;
        }
        for (const float up : {-30.f, -8.f, 0.f, 20.f}) {
            before = mirror::follow(rest, held(up, -4, -180)).u;
            for (float turn = -180; turn <= 180; turn += 1) {
                const auto c = mirror::follow(rest, held(up, -4, turn));
                CHECK(std::abs(c.u - before) < .002f);          // a turn of the head alone moves nothing
                before = c.u;
            }
        }
    }
    // PITCH LOCK: the cabin leans, and it is the cabin that is followed.
    auto p = held(-5, 0, 0);
    p.tilt = about({1, 0, 0}, -.2f);
    auto q = held(-5, 0, 0);
    q.panel.orientation = p.board().orientation;
    const auto rest = mirror::frame(p, 1, 16.f / 9);
    CHECK(std::abs(mirror::follow(rest, p).u - mirror::follow(rest, q).u) < 1e-4f && std::abs(mirror::follow(rest, p).u - mirror::follow(rest, held(-5, 0, 0)).u) > .02f);
    // On a slope the HUD can push the crop higher but the instrument panel never pulls it down.
    const auto slope = [&](float nose, float up) { auto s = held(up, 0, 0); s.tilt = about({1, 0, 0}, -nose / 57.2958f); return s; };
    const auto all = [&](const Pair& s, const mirror::Crop& c) {
        for (const float x : {-.38f, .38f}) if (!in(inWindow(s, c, x, .375f))) return false;
        for (const float x : {-.42f, .40f}) if (!in(inWindow(s, c, x, 0.f))) return false;
        return true;
    };
    for (float nose = -17; nose <= 12; nose += 1) for (const float up : {-9.f, -6.f}) CHECK(all(slope(nose, up), mirror::follow(rest, slope(nose, up))));
    const auto seen = mirror::follow(rest, slope(-16, -6));
    CHECK(std::abs(seen.u - rest.u) < 1e-5f && seen.u > -seen.d);
    // No jump while it leans, straight ahead never leaves the window, and a seat that does not lean has the frame that it had.
    for (const float up : {-30.f, -6.f, 0.f, 20.f}) {
        float before = mirror::follow(rest, slope(-60, up)).u;
        for (float nose = -60; nose <= 60; nose += .25f) {
            const auto c = mirror::follow(rest, slope(nose, up));
            CHECK(c.up > -1e-4f && c.down > -1e-4f && std::abs(c.u - before) < .03f && c.u >= rest.u && c.d < 0);
            before = c.u;
        }
    }
    // A lens that leaves no room above and below: the frame stays where it is.
    lens::Eye glass;
    glass.set(lens::round(46));
    const auto& e = p.eye[1];
    const auto tight = mirror::frame(p, 1, 16.f / 9, &glass.at({e.l, e.r, e.u, e.d}));
    const auto c = mirror::follow(tight, held(-20, 0, 0));
    CHECK(tight.usable() && c.u <= tight.u + tight.up + 1e-5f && c.d >= tight.d - tight.down - 1e-5f);
    CHECK(!mirror::follow({}, p).usable());
    mirror::Ease ease;
    CHECK(ease.to(true, 1000) == 0);
    float last = 0;
    for (uint64_t t = 1011; t < 2100; t += 11) { const float now = ease.to(true, t); CHECK(now >= last && now - last < .03f); last = now; }
    CHECK(last == 1 && ease.to(false, 9000) > .9f);             // a long gap is not a jump
    std::printf("window_mirror: upper view and HUD stay in the window while the head nods from -14 to 6 degrees\n");
    return 0;
}

static int geometry() {
    const auto turned = times(about({0, 1, 0}, .7f), times(about({1, 0, 0}, -.4f), about({0, 0, 1}, .2f)));
    for (const float outwards : {0.f, .0873f}) for (int eye = 0; eye < 2; ++eye) for (const float aspect : {16.f / 9, 16.f / 10, 21.f / 9}) {
        const auto p = optics(outwards), q = optics(outwards, turned, {3, -1, 2});
        const auto c = mirror::frame(p, eye, aspect), same = mirror::frame(q, eye, aspect);
        CHECK(c.usable());
        CHECK(std::abs(wide(c) / (c.u - c.d) - aspect) < 1e-3f);                      // nothing is stretched
        CHECK(std::abs(c.l - same.l) < 2e-3f && std::abs(c.u - same.u) < 2e-3f);         // however the head is held
        const float ahead = -c.l / wide(c), high = c.u / (c.u - c.d);
        CHECK(ahead > .37f && ahead < .63f && std::abs(high - .55f) < 1e-3f);
        CHECK(eye ? ahead <= .5f : ahead >= .5f);                                        // more of the side the eye sees more of
        if (aspect < 1.8f) CHECK(wide(c) > 1.6f);                                        // at least 78 degrees
        const auto g = mirror::eyeGrid(p, eye, c);
        for (int i = 0; i <= 20; ++i) for (int k = 0; k <= 20; ++k) {
            const float u = float(i) / 20, v = float(k) / 20;
            const Vec m = mirror::through(g, u, v);
            const float s = m.x / m.z, t = m.y / m.z;
            CHECK(m.z > 0 && s > -1e-3f && s < 1.001f && t > -1e-3f && t < 1.001f);      // never beside the eye's picture
            // The same ray the long way: a point far ahead of the head, seen by the turned eye.
            const Vec ray = rotate(inverse(p.eye[eye].view.pose.orientation), Vec{c.l + u * wide(c), c.u - v * (c.u - c.d), -1});
            CHECK(std::abs(p.eye[eye].l + s * (p.eye[eye].r - p.eye[eye].l) + ray.x / ray.z) < 1e-3f);
            CHECK(std::abs(p.eye[eye].u - t * (p.eye[eye].u - p.eye[eye].d) + ray.y / ray.z) < 1e-3f);
        }
        // The HUD's panel: its corners, seen from this eye.
        const XrExtent2Df size{2.8f, 1.575f};
        const auto h = mirror::panelGrid(q, eye, c, q.panel, size);
        for (const float a : {0.f, .3f, 1.f}) for (const float b : {0.f, .8f, 1.f}) {
            const Vec point = plus(q.panel.position, rotate(q.panel.orientation, {(a - .5f) * size.width, (.5f - b) * size.height, 0}));
            const Vec d = rotate(inverse(turned), minus(point, q.eye[eye].view.pose.position));
            const Vec m = mirror::through(h, (-d.x / d.z - c.l) / wide(c), (c.u + d.y / d.z) / (c.u - c.d));
            CHECK(m.z > 0 && std::abs(m.x / m.z - a) < 1e-3f && std::abs(m.y / m.z - b) < 1e-3f);
        }
    }
    // A lens that hides the corners: the window stays inside of it, and is as large as that allows.
    const auto p = optics(0);
    lens::Mesh hidden;
    const auto& e = p.eye[0];
    for (const auto& [x, y, a, b] : {std::array{e.l, e.u, .9f, -.7f}, std::array{e.r, e.u, -.5f, -.7f}, std::array{e.l, e.d, .9f, .9f}, std::array{e.r, e.d, -.6f, 1.f}}) {
        const auto n = uint32_t(hidden.at.size());
        hidden.at.insert(hidden.at.end(), {{x, y}, {x + a, y}, {x, y + b}});
        hidden.index.insert(hidden.index.end(), {n, n + 1, n + 2});
    }
    const lens::Needs needs(&hidden, {e.l, e.r, e.u, e.d}, 0);
    const auto whole = mirror::frame(p, 0, 16.f / 9), inside = mirror::frame(p, 0, 16.f / 9, &needs);
    CHECK(needs.hidden() > .05f && inside.usable() && wide(inside) < wide(whole) - .02f && wide(inside) > .7f * wide(whole));
    const auto dark = [&](float x, float y) { const float u = (x - e.l) / (e.r - e.l), v = (e.u - y) / (e.u - e.d); return needs.within(u, v, u + .001f, v + .001f) == lens::Need::none; };
    for (int i = 0; i <= 50; ++i) for (int k = 0; k <= 50; ++k)
        CHECK(!dark(inside.l + wide(inside) * float(i) / 50, inside.d + (inside.u - inside.d) * float(k) / 50));
    // Worked out once, not in every frame; again when something changes.
    mirror::Frame f;
    bool fresh = false;
    (void)f.at(p, 0, 16.f / 9, nullptr, 0, &fresh); CHECK(fresh);
    (void)f.at(optics(0, turned), 0, 16.f / 9, nullptr, 0, &fresh); CHECK(!fresh);
    (void)f.at(p, 0, 16.f / 9, &needs, 1, &fresh); CHECK(fresh);
    (void)f.at(p, 1, 16.f / 9, &needs, 1, &fresh); CHECK(fresh);
    CHECK(!mirror::frame(p, 0, 0).usable() && !mirror::frame(p, 2, 1.7f).usable());
    using C = mirror::Choice;
    CHECK(C::parse(nullptr).eye == 0 && C::parse(L"0").eye == 0 && C::parse(L"1").eye == 1 && C::parse(L"7").eye == 0 && C::parse(L"11").eye == 0);
    CHECK(C::parse(L"1").shown(0) && !C::parse(L"-").shown(0) && C::parse(L"a").shown(100) && !C::parse(L"a").shown(3100));
    return 0;
}

struct Gpu {
    ComPtr<ID3D12Device> d;
    ComPtr<ID3D12CommandQueue> q;
    ComPtr<ID3D12CommandAllocator> a;
    ComPtr<ID3D12GraphicsCommandList> l;
    ComPtr<ID3D12Fence> f;
    ComPtr<ID3D12InfoQueue> said;
    uint64_t n{};
    bool open() {
        ComPtr<ID3D12Debug> debug;
        if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) debug->EnableDebugLayer();
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter> warp;
        const D3D12_COMMAND_QUEUE_DESC desc{};
        if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || FAILED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))) ||
            FAILED(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&d))) || FAILED(d->CreateCommandQueue(&desc, IID_PPV_ARGS(&q))) ||
            FAILED(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&a))) ||
            FAILED(d->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, a.Get(), nullptr, IID_PPV_ARGS(&l))) || FAILED(d->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&f)))) return false;
        (void)d.As(&said);
        return true;
    }
    void run() {
        l->Close();
        ID3D12CommandList* lists[]{l.Get()};
        q->ExecuteCommandLists(1, lists);
        q->Signal(f.Get(), ++n);
        while (f->GetCompletedValue() < n) Sleep(0);
        a->Reset();
        l->Reset(a.Get(), nullptr);
    }
    ComPtr<ID3D12Resource> buffer(uint64_t size, bool up) {
        ComPtr<ID3D12Resource> r;
        const D3D12_HEAP_PROPERTIES h{up ? D3D12_HEAP_TYPE_UPLOAD : D3D12_HEAP_TYPE_READBACK};
        const D3D12_RESOURCE_DESC b{D3D12_RESOURCE_DIMENSION_BUFFER, 0, size, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
        d->CreateCommittedResource(&h, D3D12_HEAP_FLAG_NONE, &b, up ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&r));
        return r;
    }
    static UINT row(UINT w) { return (w * 4 + 255) & ~255u; }
    // An image whose pixels come from paint(x, y), in the state it is handed over in.
    template <class Paint>
    ComPtr<ID3D12Resource> image(UINT w, UINT h, DXGI_FORMAT format, D3D12_RESOURCE_STATES state, Paint&& paint) {
        ComPtr<ID3D12Resource> r;
        const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        const D3D12_RESOURCE_DESC t{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, w, h, 1, 1, format, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET};
        if (FAILED(d->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &t, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&r)))) return {};
        auto up = buffer(uint64_t(row(w)) * h, true);
        uint8_t* p{};
        up->Map(0, nullptr, reinterpret_cast<void**>(&p));
        for (UINT y = 0; y < h; ++y) for (UINT x = 0; x < w; ++x) { const uint32_t c = paint(x, y); std::memcpy(p + size_t(y) * row(w) + x * 4, &c, 4); }
        up->Unmap(0, nullptr);
        D3D12_TEXTURE_COPY_LOCATION to{r.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}}, from{up.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
        from.PlacedFootprint.Footprint = {format, w, h, 1, row(w)};
        l->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        change(r.Get(), D3D12_RESOURCE_STATE_COPY_DEST, state);
        run();
        return r;
    }
    void change(ID3D12Resource* r, D3D12_RESOURCE_STATES a0, D3D12_RESOURCE_STATES b0) {
        D3D12_RESOURCE_BARRIER b{};
        b.Transition = {r, 0, a0, b0};
        l->ResourceBarrier(1, &b);
    }
    std::vector<uint32_t> read(ID3D12Resource* r, D3D12_RESOURCE_STATES state) {
        const auto t = r->GetDesc();
        const auto w = UINT(t.Width), h = t.Height;
        auto back = buffer(uint64_t(row(w)) * h, false);
        change(r, state, D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION from{r, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}}, to{back.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
        to.PlacedFootprint.Footprint = {t.Format, w, h, 1, row(w)};
        l->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        change(r, D3D12_RESOURCE_STATE_COPY_SOURCE, state);
        run();
        const uint8_t* p{};
        back->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&p)));
        std::vector<uint32_t> out(size_t(w) * h);
        for (UINT y = 0; y < h; ++y) std::memcpy(out.data() + size_t(y) * w, p + size_t(y) * row(w), size_t(w) * 4);
        back->Unmap(0, nullptr);
        return out;
    }
    unsigned errors() {
        unsigned bad = 0;
        if (said) for (UINT64 i = 0; i < said->GetNumStoredMessages(); ++i) {
            SIZE_T size{};
            said->GetMessage(i, nullptr, &size);
            std::vector<uint8_t> raw(size);
            auto* m = reinterpret_cast<D3D12_MESSAGE*>(raw.data());
            if (SUCCEEDED(said->GetMessage(i, m, &size)) && m->Severity <= D3D12_MESSAGE_SEVERITY_ERROR) { ++bad; std::printf("D3D12: %s\n", m->pDescription); }
        }
        return bad;
    }
};
static float linear(float c) { return c <= .04045f ? c / 12.92f : std::pow((c + .055f) / 1.055f, 2.4f); }
static float stored(float c) { return c <= .0031308f ? c * 12.92f : 1.055f * std::pow(c, 1 / 2.4f) - .055f; }

static int pass() {
    Gpu gpu;
    CHECK(gpu.open());
    constexpr UINT side = 512, w = 320, h = 180;
    const auto srgb = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    const auto target = D3D12_RESOURCE_STATE_RENDER_TARGET, present = D3D12_RESOURCE_STATE_PRESENT;
    // The eye: stored red goes with u, stored green with v, blue 100.
    auto eye = gpu.image(side, side, DXGI_FORMAT_R8G8B8A8_TYPELESS, target, [](UINT x, UINT y) { return x / 2 | (y / 2) << 8 | 100u << 16 | 255u << 24; });
    // The HUD: a green bar in its middle, half covering; stored as the panel's image is, linear light times cover.
    const auto half = uint32_t(std::lround(stored(.5f) * 255));
    auto hud = gpu.image(256, 144, DXGI_FORMAT_R8G8B8A8_TYPELESS, target, [&](UINT x, UINT y) { return x >= 64 && x < 192 && y >= 48 && y < 96 ? half << 8 | 128u << 24 : 0u; });
    for (const auto format : {DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM}) {
        const bool ten = format == DXGI_FORMAT_R10G10B10A2_UNORM;
        const auto part = [&](uint32_t c, int k) { return ten ? float(c >> (10 * k) & 1023) / 1023 : float(c >> (8 * k) & 255) / 255; };
        auto back = gpu.image(w, h, format, present, [](UINT, UINT) { return 0xC0000000u; });
        const auto bare = gpu.read(back.Get(), present);
        const auto p = optics(.0873f);
        const auto c = mirror::frame(p, 0, float(w) / h);
        const auto eyeMap = mirror::eyeGrid(p, 0, c), panelMap = mirror::panelGrid(p, 0, c, p.panel, {2.8f, 1.575f});
        mirror::Window window;
        const mirror::Window::Target to{gpu.d.Get(), gpu.q.Get(), back.Get(), format};
        CHECK(!window.again(to));                                    // nothing yet
        CHECK(window.draw(to, {eye.Get(), nullptr, srgb}, eyeMap, panelMap));
        const auto plain = gpu.read(back.Get(), present);
        CHECK(window.draw(to, {eye.Get(), hud.Get(), srgb}, eyeMap, panelMap));
        const auto both = gpu.read(back.Get(), present);
        unsigned covered = 0;
        for (UINT y = 0; y < h; ++y) for (UINT x = 0; x < w; ++x) {
            const float u = (x + .5f) / w, v = (y + .5f) / h;
            const Vec m = mirror::through(eyeMap, u, v), n = mirror::through(panelMap, u, v);
            const uint32_t a = plain[size_t(y) * w + x], b = both[size_t(y) * w + x];
            const float red = std::floor(m.x / m.z * side / 2) / 255, green = std::floor(m.y / m.z * side / 2) / 255;
            CHECK(std::abs(part(a, 0) - red) < .008f && std::abs(part(a, 1) - green) < .008f && std::abs(part(a, 2) - 100.f / 255) < .004f);
            const float hu = n.x / n.z, hv = n.y / n.z;
            if (hu > .27f && hu < .73f && hv > .36f && hv < .64f) {   // the compositor's sum, in linear light
                ++covered;
                CHECK(std::abs(part(b, 1) - stored(.5f + linear(part(a, 1)) * (1 - 128.f / 255))) < .008f);
                CHECK(std::abs(part(b, 0) - stored(linear(part(a, 0)) * (1 - 128.f / 255))) < .008f);
            } else if (hu < .23f || hu > .77f || hv < .31f || hv > .69f) CHECK(a == b);
        }
        CHECK(covered > w * h / 40);
        // Parts of the panel that stand at places of their own: the left of the bar where it is in the panel's own picture, its
        // right end a fifth of the window higher. Nothing of them is left on the panel.
        mirror::Pins pins;
        pins.count = 2;
        pins.part[0] = {.20f, .30f, .40f, .70f};
        pins.part[1] = {.60f, .30f, .80f, .70f};
        pins.lift = .2f;
        CHECK(window.draw(to, {eye.Get(), hud.Get(), srgb}, eyeMap, panelMap, pins));
        const auto parted = gpu.read(back.Get(), present);
        unsigned stand = 0;
        for (UINT y = 0; y < h; ++y) for (UINT x = 0; x < w; ++x) {
            const float u = (x + .5f) / w, v = (y + .5f) / h;
            const Vec n = mirror::through(panelMap, u, v);
            const float hu = n.x / n.z, hv = n.y / n.z;
            const auto inside = [](float a, float b, float l, float r) { return a > l && a < r && b > .345f && b < .655f; };
            const auto beside = [](float a, float b, float l, float r) { return a < l || a > r || b < .32f || b > .68f; };
            const bool on = inside(hu, hv, .41f, .59f) || inside(u, v, .26f, .395f) || inside(u, v + .2f, .605f, .74f);
            const bool off = beside(hu, hv, .39f, .61f) && beside(u, v, .24f, .405f) && beside(u, v + .2f, .595f, .76f);
            const uint32_t a = plain[size_t(y) * w + x], b = parted[size_t(y) * w + x];
            if (on) { ++stand; CHECK(part(b, 1) > part(a, 1) + .05f || part(a, 1) > .75f); }
            if (off) CHECK(a == b);
        }
        CHECK(stand > w * h / 20);
        // As many as there can be: the first and the last of them are these two, the others are empty.
        std::swap(pins.part[1], pins.part[mirror::Pins::most - 1]);
        pins.count = mirror::Pins::most;
        CHECK(window.draw(to, {eye.Get(), hud.Get(), srgb}, eyeMap, panelMap, pins) && gpu.read(back.Get(), present) == parted);
        // Without parts of its own the pass gives what it gave before, to the bit: the headset's window has none.
        CHECK(window.draw(to, {eye.Get(), hud.Get(), srgb}, eyeMap, panelMap) && gpu.read(back.Get(), present) == both);
        // A frame that did not reach both eyes: the game has drawn over the window, and the last picture comes back.
        back = gpu.image(w, h, format, present, [](UINT, UINT) { return 0xFFFFFFFFu; });
        const mirror::Window::Target later{gpu.d.Get(), gpu.q.Get(), back.Get(), format};
        CHECK(window.again(later) && gpu.read(back.Get(), present) == both);
        // Not for long: the game's own picture moves, a held one does not.
        CHECK(!window.again(later, GetTickCount64() + mirror::Window::hold + 1000) && !window.again(later));
        CHECK(window.draw(later, {eye.Get(), hud.Get(), srgb}, eyeMap, panelMap));
        window.forget();
        CHECK(!window.again(later));
        // Many in a row, and another size of the window between them.
        auto little = gpu.image(200, 112, format, present, [](UINT, UINT) { return 0u; });
        const mirror::Window::Target other{gpu.d.Get(), gpu.q.Get(), little.Get(), format};
        for (int i = 0; i < 12; ++i) {
            CHECK(window.draw(i % 4 == 3 ? other : later, {eye.Get(), hud.Get(), srgb}, eyeMap, panelMap));
            gpu.run();
        }
        CHECK(!window.again(later) && window.again(other));
        gpu.run();
        // No image: the window is left as it was.
        back = gpu.image(w, h, format, present, [](UINT, UINT) { return 0xC0000000u; });
        CHECK(!window.draw({gpu.d.Get(), gpu.q.Get(), back.Get(), format}, {nullptr, nullptr, srgb}, eyeMap, panelMap) && gpu.read(back.Get(), present) == bare);
    }
    {   // HDR switched on and off in the game's settings: the same window goes on in the other format.
        mirror::Window window;
        const mirror::Grid whole{1, 0, 0, 0, 1, 0, 0, 0, 1};
        for (const auto format : {DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM}) {
            auto back = gpu.image(w, h, format, present, [](UINT, UINT) { return 0u; });
            const mirror::Window::Target to{gpu.d.Get(), gpu.q.Get(), back.Get(), format};
            CHECK(window.prepare(to) && !window.again(to) && window.draw(to, {eye.Get(), nullptr, srgb}, whole, whole));
            const auto got = gpu.read(back.Get(), present);
            const uint32_t blue = format == DXGI_FORMAT_R10G10B10A2_UNORM ? (got[w * h / 2] >> 20 & 1023) / 4 : got[w * h / 2] >> 16 & 255;
            CHECK(blue >= 99 && blue <= 101);
        }
    }
    CHECK(!gpu.errors());
    std::printf("window_mirror: GPU pass right%s\n", gpu.said ? ", debug layer quiet" : "");
    return 0;
}

int main() {
    if (const int bad = geometry()) return bad;
    if (const int bad = follows()) return bad;
    if (const int bad = nothingHidden()) return bad;
    const auto p = optics(0);
    for (int eye = 0; eye < 2; ++eye) {
        const auto c = mirror::frame(p, eye, 16.f / 9);
        std::printf("window_mirror: eye %d shows %.1f degrees to the left, %.1f right, %.1f up, %.1f down\n", eye,
                    std::atan(-c.l) * 57.2958, std::atan(c.r) * 57.2958, std::atan(c.u) * 57.2958, std::atan(-c.d) * 57.2958);
    }
    return pass();
}
