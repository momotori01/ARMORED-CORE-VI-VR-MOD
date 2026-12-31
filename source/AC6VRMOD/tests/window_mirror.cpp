// The window beside the headset (window_mirror.hpp): the part of the eye's picture that is shown, the maps to the eye
// and to the HUD's panel, and the pass itself on the software renderer.
#include "window_mirror.hpp"
#include "lens_mask.hpp"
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

static int geometry() {
    const Rot turned = times(about({0, 1, 0}, .7f), times(about({1, 0, 0}, -.4f), about({0, 0, 1}, .2f)));
    for (const float cant : {0.f, .0873f, .2f}) for (int eye = 0; eye < 2; ++eye) {
        const auto p = optics(cant, turned, {3, -1, 2});
        const auto& e = p.eye[eye];
        const float aspect = mirror::eyeAspect(e);
        CHECK(std::abs(aspect - (e.r - e.l) / (e.u - e.d)) < 1e-6f);
        const auto hidden = lens::round(48);
        const lens::Needs mask(&hidden, {e.l, e.r, e.u, e.d}, 0);
        CHECK(mask.hidden() > .02f);
        for (const auto [w, h] : {std::array{1920L, 1080L}, std::array{1920L, 1200L}, std::array{3440L, 1440L},
                                  std::array{5120L, 1440L}, std::array{801L, 801L}, std::array{721L, 1281L}}) {
            const auto box = mirror::fit(w, h, aspect);
            const LONG width = box.right - box.left, height = box.bottom - box.top;
            CHECK(box.left >= 0 && box.top >= 0 && box.right <= w && box.bottom <= h);
            CHECK(std::abs(w - box.right - box.left) <= 1 && std::abs(h - box.top - box.bottom) <= 1);
            if (w >= h * aspect) CHECK(height == h && std::abs(width - h * aspect) <= .501f);
            else CHECK(width == w && std::abs(height - w / aspect) <= .501f);
            // Every lens-visible cell, and all four texture corners even with no visibility mask.
            constexpr int n = lens::Needs::side;
            for (int j = 0; j <= n; ++j) for (int i = 0; i <= n; ++i) {
                const float u = float(i) / n, v = float(j) / n;
                if (i && i != n && j && j != n && mask.within(u, v, u + 1.f/n, v + 1.f/n) == lens::Need::none) continue;
                const float x = box.left + u * width, y = box.top + v * height;
                CHECK(x >= 0 && x <= w && y >= 0 && y <= h);
                const Vec ray = mirror::through(mirror::fullEye, (x - box.left) / width, (y - box.top) / height);
                CHECK(std::abs(ray.x / ray.z - u) < 1e-5f && std::abs(ray.y / ray.z - v) < 1e-5f);
            }
        }
        // Verify HUD registration independently from the eye rays, including head tilt,
        // an asymmetric frustum and a panel turned relative to the head.
        const XrExtent2Df size{2.8f, 1.575f};
        for (float pitch : {-.35f, 0.f, .35f}) {
            auto panel = p.panel;
            panel.orientation = times(turned, about({1, 0, 0}, pitch));
            const auto g = mirror::panelGrid(e, panel, size);
            for (const float a : {0.f, .3f, 1.f}) for (const float b : {0.f, .8f, 1.f}) {
                const Vec point = plus(panel.position, rotate(panel.orientation, {(a - .5f) * size.width, (.5f - b) * size.height, 0}));
                const Vec d = rotate(inverse(e.view.pose.orientation), minus(point, e.view.pose.position));
                const Vec m = mirror::through(g, (-d.x / d.z - e.l) / (e.r - e.l), (e.u + d.y / d.z) / (e.u - e.d));
                CHECK(m.z > 0 && std::abs(m.x / m.z - a) < 1e-3f && std::abs(m.y / m.z - b) < 1e-3f);
            }
        }
    }
    CHECK(mirror::eyeAspect(Eye{}) == 0 && mirror::fit(0, 720, 1.f).right == 0);
    CHECK(mirror::fit(1920, 1080, 0).right == 1920 && mirror::fit(1920, 1080, 0).bottom == 1080);
    std::printf("window_mirror: entire optical field, centred without stretching, either eye, six aspects, HUD aligned\n");
    using C = mirror::Choice;
    // Nobody has chosen, or something that does not exist: from between the eyes. Who has chosen an eye keeps it.
    CHECK(C::parse(nullptr).eye == 2 && C::parse(L"0").eye == 0 && C::parse(L"1").eye == 1 && C::parse(L"2").eye == 2 && C::parse(L"7").eye == 2 && C::parse(L"11").eye == 2);
    CHECK(C::parse(nullptr).between() && C::parse(L"2").between() && !C::parse(L"0").between() && !C::parse(L"1").between() && !C::parse(L"-").between());
    CHECK(C::parse(L"1").shown(0) && C::parse(L"2").shown(0) && !C::parse(L"-").shown(0) && C::parse(L"a").shown(100) && !C::parse(L"a").shown(3100));
    return 0;
}

// The view from between the eyes: where it stands, how much it sees, and where a point of the cabin is in each eye.
static int between() {
    const Rot turned = times(about({0, 1, 0}, .7f), times(about({1, 0, 0}, -.4f), about({0, 0, 1}, .2f)));
    for (const float cant : {0.f, .0873f, .2f}) for (const float widest : {16.f / 9, 32.f / 9, 1.f}) {
        const auto p = optics(cant, turned, {3, -1, 2});
        const auto c = mirror::between(p, widest);
        const Vec apart = minus(p.eye[1].view.pose.position, p.eye[0].view.pose.position), way = minus(c.view.pose.position, p.eye[0].view.pose.position);
        CHECK(std::abs(way.x - apart.x / 2) + std::abs(way.y - apart.y / 2) + std::abs(way.z - apart.z / 2) < 1e-5f);
        const Vec ahead = rotate(inverse(turned), rotate(c.view.pose.orientation, {0, 0, -1}));
        CHECK(std::abs(ahead.x) < 1e-5f && std::abs(ahead.y) < 1e-5f && ahead.z < -.9999f);
        CHECK((c.r - c.l) / (c.u - c.d) <= widest + 1e-3f && c.l < -.8f && c.r > .8f && c.u > .8f && c.d < -1.1f);
        if (!cant && widest > 1.5f) CHECK(std::abs(c.l - p.eye[0].l) < 1e-4f && std::abs(c.r - p.eye[1].r) < 1e-4f && std::abs(c.u - p.eye[1].u) < 1e-4f && std::abs(c.d - p.eye[0].d) < 1e-4f);
        // All that it shows is in one eye at least, and straight ahead is in both.
        for (int j = 0; j <= 20; ++j) for (int i = 0; i <= 20; ++i) {
            bool in[2]{};
            for (int e = 0; e < 2; ++e) {
                const auto m = mirror::seenBy(c, p.eye[e]);
                const float u = i / 20.f, v = j / 20.f, z = m[8] * u + m[9] * v + m[10];
                const float x = (m[0] * u + m[1] * v + m[2]) / z, y = (m[4] * u + m[5] * v + m[6]) / z;
                in[e] = z > 0 && x > -1e-3f && x < 1.001f && y > -1e-3f && y < 1.001f;
            }
            CHECK(in[0] || in[1]);
            if (i == 10 && j == 10) CHECK(in[0] && in[1]);
        }
        for (int e = 0; e < 2; ++e) for (const Vec at : {Vec{-.2f, -.3f, -.7f}, Vec{.1f, .05f, -.35f}, Vec{.4f, -.4f, -2}}) {
            const auto& o = p.eye[e];
            const Vec point = plus(c.view.pose.position, rotate(c.view.pose.orientation, at));
            const Vec d = rotate(inverse(o.view.pose.orientation), minus(point, o.view.pose.position));
            const float u = (-at.x / at.z - c.l) / (c.r - c.l), v = (c.u + at.y / at.z) / (c.u - c.d), n = -1 / at.z;
            const auto m = mirror::seenBy(c, o);
            const float z = m[8] * u + m[9] * v + m[10] + m[11] * n;
            CHECK(std::abs(z / n + d.z) < 1e-3f);                       // the distance ahead of that eye, too
            CHECK(std::abs((m[0] * u + m[1] * v + m[2] + m[3] * n) / z - (-d.x / d.z - o.l) / (o.r - o.l)) < 1e-3f);
            CHECK(std::abs((m[4] * u + m[5] * v + m[6] + m[7] * n) / z - (o.u + d.y / d.z) / (o.u - o.d)) < 1e-3f);
        }
    }
    std::printf("window_mirror: from between the eyes, as wide as both, never wider than the window\n");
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
        if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) {
            debug->EnableDebugLayer();
            ComPtr<ID3D12Debug1> deep;                      // the shaders' reads, too: WARP alone lets a bad one pass
            if (SUCCEEDED(debug.As(&deep))) deep->SetEnableGPUBasedValidation(TRUE);
        }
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
    // The depth of the cabin, as it is handed over: DEPTH_WRITE.
    template <class Of>
    ComPtr<ID3D12Resource> depth(UINT w, UINT h, Of&& of) {
        ComPtr<ID3D12Resource> r;
        const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        const D3D12_RESOURCE_DESC t{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, w, h, 1, 1, DXGI_FORMAT_R32_TYPELESS, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL};
        D3D12_CLEAR_VALUE clear{DXGI_FORMAT_D32_FLOAT, {}};
        clear.DepthStencil = {1, 0};
        if (FAILED(d->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &t, D3D12_RESOURCE_STATE_COPY_DEST, &clear, IID_PPV_ARGS(&r)))) return {};
        auto up = buffer(uint64_t(row(w)) * h, true);
        uint8_t* p{};
        up->Map(0, nullptr, reinterpret_cast<void**>(&p));
        for (UINT y = 0; y < h; ++y) for (UINT x = 0; x < w; ++x) { const float v = of(x, y); std::memcpy(p + size_t(y) * row(w) + x * 4, &v, 4); }
        up->Unmap(0, nullptr);
        D3D12_TEXTURE_COPY_LOCATION to{r.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}}, from{up.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
        from.PlacedFootprint.Footprint = {DXGI_FORMAT_R32_TYPELESS, w, h, 1, row(w)};
        l->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        change(r.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_DEPTH_WRITE);
        run();
        return r;
    }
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

// A made-up cabin of flat pieces before a world far away, as each eye sees it, and the view from between them against the one that an
// eye there would have. Pieces: across, up and down, metres from the resting head, how far ahead.
struct Piece { float l, r, d, u, z; };
static constexpr Piece cabinPieces[]{{-.30f, .30f, -.52f, -.20f, .72f}, {-.36f, -.33f, -.60f, .70f, .85f}, {.33f, .36f, -.60f, .70f, .85f},
                                     {-.10f, .00f, -.22f, -.10f, .45f}, {.42f, .60f, -.60f, -.25f, .55f}, {-.60f, -.42f, -.60f, -.25f, .55f}};
struct Look { float r, g, b, z; };       // z: the distance ahead of who looks, 0 far away
static Look looks(const XrPosef& eye, Vec ray) {
    const Vec way = rotate(eye.orientation, ray);
    const float n = std::sqrt(way.x * way.x + way.y * way.y + way.z * way.z);
    Look o{.5f + .4f * way.x / n, .5f + .4f * way.y / n, .1f, 0};
    float best = 1e9f;
    for (const auto& c : cabinPieces) {
        if (way.z > -1e-4f) continue;
        const float t = (-c.z - eye.position.z) / way.z, x = eye.position.x + t * way.x, y = eye.position.y + t * way.y;
        if (t <= 0 || t >= best || x < c.l || x > c.r || y < c.d || y > c.u) continue;
        best = t;
        o = {.2f + .6f * (x - c.l) / (c.r - c.l), .2f + .6f * (y - c.d) / (c.u - c.d), .8f, t};      // ray.z is -1
    }
    return o;
}
// Whether this eye has it in its picture: what the one in the middle sees along `ray` (z -1).
static bool has(const Eye& e, const XrPosef& middle, Vec ray, const Look& it) {
    const Vec way = rotate(middle.orientation, ray);
    const Vec to = rotate(inverse(e.view.pose.orientation), it.z > 0 ? minus(plus(middle.position, scale(way, it.z)), e.view.pose.position) : way);
    if (to.z > -1e-4f) return false;
    const float x = to.x / -to.z, y = to.y / -to.z;
    if (x < e.l || x > e.r || y < e.d || y > e.u) return false;
    const float z = looks(e.view.pose, {x, y, -1}).z;
    return it.z > 0 ? std::abs(z + to.z) < .01f : z == 0;
}
static uint32_t packed(const Look& c) {
    const auto k = [](float v) { return uint32_t(std::lround(std::clamp(v, 0.f, 1.f) * 255)); };
    return k(c.r) | k(c.g) << 8 | k(c.b) << 16 | 255u << 24;
}
static int middle() {
    Gpu gpu;
    CHECK(gpu.open());
    const auto srgb = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    const auto target = D3D12_RESOURCE_STATE_RENDER_TARGET, present = D3D12_RESOURCE_STATE_PRESENT;
    struct { float cant; Vec head; float nod; UINT side[2]; } const cases[]{{0, {}, 0, {700, 700}}, {0, {.05f, -.04f, .06f}, -.25f, {700, 700}}, {.0873f, {}, -.1f, {700, 640}}};
    for (const auto& c : cases) for (const auto format : {DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM}) {
        const auto p = optics(c.cant, about({1, 0, 0}, c.nod), c.head);
        const UINT deepest = std::max(c.side[0], c.side[1]);
        ComPtr<ID3D12Resource> eye[2], depth[2];
        for (int i = 0; i < 2; ++i) {
            const auto& e = p.eye[i];
            const UINT side = c.side[i];
            const auto at = [&](UINT x, UINT y) { return looks(e.view.pose, {e.l + (x + .5f) / side * (e.r - e.l), e.u - (y + .5f) / side * (e.u - e.d), -1}); };
            eye[i] = gpu.image(side, side, DXGI_FORMAT_R8G8B8A8_TYPELESS, target, [&](UINT x, UINT y) { return packed(at(x, y)); });
            depth[i] = gpu.depth(deepest, deepest, [&](UINT x, UINT y) {
                const float z = x < side && y < side ? at(x, y).z : 0;
                return z > 0 ? mirror::kFarFactor * (1 - mirror::kNearPlane / z) : 1.f;
            });
            CHECK(eye[i] && depth[i]);
        }
        const bool ten = format == DXGI_FORMAT_R10G10B10A2_UNORM;
        const auto part = [&](uint32_t v, int k) { return ten ? float(v >> (10 * k) & 1023) / 1023 : float(v >> (8 * k) & 255) / 255; };
        for (const auto [w, h] : {std::array{640u, 360u}, std::array{300u, 420u}}) {
            const auto centre = mirror::between(p, float(w) / h);
            const auto box = mirror::fit(LONG(w), LONG(h), mirror::eyeAspect(centre));
            auto back = gpu.image(w, h, format, present, [](UINT, UINT) { return 0xFFFFFFFFu; });
            const mirror::Window::Target to{gpu.d.Get(), gpu.q.Get(), back.Get(), format};
            mirror::Window window;
            CHECK(window.prepare(to, true) && !window.oneEyeOnly());
            unsigned wrong[2]{}, cabin = 0, all = 0, none = 0;      // none: neither eye has it
            for (const bool flat : {true, false}) {
                mirror::Window::Eyes from{{eye[0].Get(), eye[1].Get()}, {depth[0].Get(), depth[1].Get()}, nullptr, srgb};
                if (flat) from.depth[0] = from.depth[1] = nullptr;
                CHECK(window.drawBetween(to, from, p, centre, {}, {}));
                const auto got = gpu.read(back.Get(), present);
                cabin = all = none = 0;
                for (LONG y = 0; y < LONG(h); ++y) for (LONG x = 0; x < LONG(w); ++x) {
                    const uint32_t v = got[size_t(y) * w + x];
                    if (x < box.left || x >= box.right || y < box.top || y >= box.bottom) { CHECK(v == (ten ? 0xC0000000u : 0xFF000000u)); continue; }
                    const auto ray = [&](float dx, float dy) {
                        const float u = (x - box.left + dx) / (box.right - box.left), t = (y - box.top + dy) / (box.bottom - box.top);
                        return Vec{centre.l + u * (centre.r - centre.l), centre.u - t * (centre.u - centre.d), -1};
                    };
                    const auto seen = [&](float dx, float dy) { return looks(centre.view.pose, ray(dx, dy)); };
                    const auto want = seen(.5f, .5f);
                    // Not on an edge: there a pixel is a mixture.
                    bool edge = false;
                    for (const float dx : {-1.f, 2.f}) for (const float dy : {-1.f, 2.f}) { const auto n = seen(dx, dy); edge |= std::abs(n.b - want.b) > .1f || std::abs(n.z - want.z) > .05f; }
                    if (edge) continue;
                    const bool off = std::abs(part(v, 0) - want.r) > .03f || std::abs(part(v, 1) - want.g) > .03f || std::abs(part(v, 2) - want.b) > .05f;
                    if (!has(p.eye[0], centre.view.pose, ray(.5f, .5f), want) && !has(p.eye[1], centre.view.pose, ray(.5f, .5f), want)) { ++none; continue; }
                    ++all;
                    cabin += want.z > 0;
                    wrong[!flat] += off;
                }
            }
            std::printf("window_mirror: between the eyes %ux%u, cant %.2f: of %u pixels, %u of the cabin, wrong %u by its depth, %u as if it were far away; neither eye has %u more\n",
                        w, h, c.cant, all, cabin, wrong[1], wrong[0], none);
            CHECK(cabin > 5000 && wrong[1] * 50 < cabin && wrong[0] * 2 > cabin && none * 50 < all);   // hardly anything by its depth; without it most of the cabin
            // The last one again, at once: it is not kept for longer than `hold`, and the reading takes its time.
            auto next = gpu.image(w, h, format, present, [](UINT, UINT) { return 0u; });
            CHECK(window.drawBetween(to, {{eye[0].Get(), eye[1].Get()}, {depth[0].Get(), depth[1].Get()}, nullptr, srgb}, p, centre, {}, {}));
            CHECK(window.again({gpu.d.Get(), gpu.q.Get(), next.Get(), format}));
            const auto last = gpu.read(back.Get(), present);
            CHECK(gpu.read(next.Get(), present) == last);
            // The HUD's panel where it stands for the one who looks from there.
            auto hud = gpu.image(256, 144, DXGI_FORMAT_R8G8B8A8_TYPELESS, target, [](UINT, UINT) { return 0xFF00FF00u; });
            CHECK(window.drawBetween(to, {{eye[0].Get(), eye[1].Get()}, {depth[0].Get(), depth[1].Get()}, hud.Get(), srgb}, p, centre, p.panel, {1.2f, .675f}));
            const auto on = gpu.read(back.Get(), present);
            const auto g = mirror::panelGrid(centre, p.panel, {1.2f, .675f});
            unsigned green = 0;
            for (LONG y = box.top; y < box.bottom; ++y) for (LONG x = box.left; x < box.right; ++x) {
                const auto n = mirror::through(g, (x - box.left + .5f) / (box.right - box.left), (y - box.top + .5f) / (box.bottom - box.top));
                const float a = n.x / n.z, b = n.y / n.z;
                const uint32_t v = on[size_t(y) * w + x];
                if (n.z > 0 && a > .03f && a < .97f && b > .05f && b < .95f) { ++green; CHECK(part(v, 1) > .99f && part(v, 0) < .01f); }
                else if (n.z <= 0 || a < -.03f || a > 1.03f || b < -.05f || b > 1.05f) CHECK(v == last[size_t(y) * w + x]);
            }
            CHECK(green > 200);
        }
    }
    CHECK(!gpu.errors());
    return 0;
}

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
        const auto eyeMap = mirror::fullEye, panelMap = mirror::panelGrid(p.eye[0], p.panel, {2.8f, 1.575f});
        // Whole-eye mode: sample the actual pass, including the bars on a non-black
        // previous frame. Both render targets must contain the same black border.
        for (const auto& e : p.eye) for (const auto [width, height] : {std::array{w, h}, std::array{641u, 180u}, std::array{181u, 319u}}) {
            mirror::Window fitted;
            auto bg = gpu.image(width, height, format, present, [](UINT, UINT) { return 0xFFFFFFFFu; });
            const mirror::Window::Target out{gpu.d.Get(), gpu.q.Get(), bg.Get(), format};
            const auto box = mirror::fit(width, height, mirror::eyeAspect(e));
            const auto panel = mirror::panelGrid(e, p.panel, {2.8f, 1.575f});
            CHECK(fitted.drawEye(out, {eye.Get(), nullptr, srgb}, e, {}, {}));
            const auto plainEye = gpu.read(bg.Get(), present);
            CHECK(fitted.drawEye(out, {eye.Get(), hud.Get(), srgb}, e, p.panel, {2.8f, 1.575f}));
            const auto withHud = gpu.read(bg.Get(), present);
            unsigned outside = 0, inside = 0, marks = 0;
            for (LONG y = 0; y < LONG(height); ++y) for (LONG x = 0; x < LONG(width); ++x) {
                const auto i = size_t(y) * width + x;
                const auto a = plainEye[i], b = withHud[i];
                if (x < box.left || x >= box.right || y < box.top || y >= box.bottom) {
                    CHECK(a == (ten ? 0xC0000000u : 0xFF000000u) && b == a);
                    ++outside;
                    continue;
                }
                ++inside;
                const float u = (x - box.left + .5f) / (box.right - box.left), v = (y - box.top + .5f) / (box.bottom - box.top);
                CHECK(std::abs(part(a, 0) - u) < .009f && std::abs(part(a, 1) - v) < .009f && std::abs(part(a, 2) - 100.f / 255) < .004f);
                const auto n = mirror::through(panel, u, v);
                const auto hu = n.x / n.z, hv = n.y / n.z;
                if (hu > .27f && hu < .73f && hv > .36f && hv < .64f) {
                    CHECK(std::abs(part(b, 1) - stored(.5f + linear(part(a, 1)) * (1 - 128.f / 255))) < .008f);
                    ++marks;
                } else if (hu < .23f || hu > .77f || hv < .31f || hv > .69f) CHECK(a == b);
            }
            CHECK(outside && inside && marks > inside / 40);
            auto next = gpu.image(width, height, format, present, [](UINT, UINT) { return 0xFFFFFFFFu; });
            CHECK(fitted.again({gpu.d.Get(), gpu.q.Get(), next.Get(), format}) && gpu.read(next.Get(), present) == withHud);
        }
        // Existing full-window desktop path, pins, HUD blend and resize handling.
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
    if (const int bad = between()) return bad;
    if (const int bad = middle()) return bad;
    const auto p = optics(0);
    for (int eye = 0; eye < 2; ++eye) {
        const auto& c = p.eye[eye];
        const auto fit = mirror::fit(1920, 1080, mirror::eyeAspect(c));
        std::printf("window_mirror: eye %d at 1920x1080 occupies %ld x %ld, bars %ld, %ld\n", eye,
                    fit.right - fit.left, fit.bottom - fit.top, fit.left, 1920L - fit.right);
        std::printf("window_mirror: eye %d shows %.1f degrees to the left, %.1f right, %.1f up, %.1f down\n", eye,
                    std::atan(-c.l) * 57.2958, std::atan(c.r) * 57.2958, std::atan(c.u) * 57.2958, std::atan(-c.d) * 57.2958);
    }
    return pass();
}
