#pragma once
// The game's window while the headset is on (BACKLOG 51, docs/desktop_cockpit.md): what one eye sees, with its HUD, for
// a stream or for people in the room. Without this the window holds the game's bare picture of the second eye.
//
//   AC6VR.cockpit.ini MIRROR=0 the left eye, 1 the right one; the launcher hands it over as AC6VR_MIRROR. Left at first.
//   AC6VR_MIRROR=-   nothing is drawn, as before: to compare. AC6VR_MIRROR=a: with and without it, three seconds each.
//
// Part one is the geometry, without a GPU: which part of the eye's picture fills the window. Part two draws it in one
// pass, on the game's queue, before the runtime gets the images back. Nothing here waits for the GPU.
#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include "stereo.hpp"
#include "lens_mask.hpp"

namespace ac6::mirror {

using Grid = std::array<float, 9>;   // (u, v, 1) of the window to a point times its third part, row by row

// A map that is linear in (u, v, 1), from what it does to three points.
template <class Of>
[[nodiscard]] Grid grid(Of&& of) {
    const Vec o = of(0.f, 0.f), x = minus(of(1.f, 0.f), o), y = minus(of(0.f, 1.f), o);
    return {x.x, y.x, o.x, x.y, y.y, o.y, x.z, y.z, o.z};
}
[[nodiscard]] inline Vec through(const Grid& g, float u, float v) {
    return {g[0] * u + g[1] * v + g[2], g[3] * u + g[4] * v + g[5], g[6] * u + g[7] * v + g[8]};
}

// Tangents along the head's own view, not along an eye's: the eyes of some headsets look outwards.
struct Crop {
    float l{}, r{}, u{}, d{};
    float up{}, down{};             // how far it can go up and down with nothing in it that the eye's picture does not have
    [[nodiscard]] bool usable() const { return r > l && u > d; }
    [[nodiscard]] Crop moved(float by) const { return {l, r, u + by, d + by, up - by, down + by}; }
};

[[nodiscard]] inline Rot headOf(const Rot& a, const Rot& b) {
    const float s = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0 ? -1.f : 1.f;
    const Rot q{a.x + s * b.x, a.y + s * b.y, a.z + s * b.z, a.w + s * b.w};
    const float n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return n > .1f ? Rot{q.x / n, q.y / n, q.z / n, q.w / n} : a;
}
// Where a ray of the head's view (tangents) meets the eye's picture: u, v, both times the third part.
[[nodiscard]] inline Vec inEye(const Eye& e, const Rot& head, float x, float y) {
    const Vec p = rotate(inverse(e.view.pose.orientation), rotate(head, {x, y, -1}));
    return {(p.x + e.l * p.z) / (e.r - e.l), (-e.u * p.z - p.y) / (e.u - e.d), -p.z};
}

struct Framing {
    // The VR mirror favours the upper view. Straight ahead is 55% down the window.
    // An eye sees less towards the nose, so allow a horizontal offset for a wider frame.
    float side = .12f, height = .55f;
    float widest = 1.43f;            // tangent to either side, 55 degrees: beyond it the edges are drawn out too far
};
// The largest part of the window's shape with nothing in it that the eye's picture does not have or the lens hides.
[[nodiscard]] inline Crop frame(const Pair& pair, int eye, float aspect, const lens::Needs* needs = nullptr, Framing f = {}) {
    if (!(aspect > .2f && aspect < 8) || eye < 0 || eye > 1) return {};
    const Eye& e = pair.eye[eye];
    if (!(e.r - e.l > .1f) || !(e.u - e.d > .1f)) return {};
    const Rot head = headOf(pair.eye[0].view.pose.orientation, pair.eye[1].view.pose.orientation);
    const auto seen = [&](float x, float y) {
        const Vec p = inEye(e, head, x, y);
        if (!(p.z > .05f)) return false;
        const float u = p.x / p.z, v = p.y / p.z;
        if (!(u >= 0 && u <= 1 && v >= 0 && v <= 1)) return false;
        // The cell of the point, and the ones half a cell beside it: what is hidden is drawn coarsely (unseen_rate.hpp),
        // and the filter of the pass must not mix it in at the window's rim.
        constexpr float beside = .5f / lens::Needs::side;
        for (const float a : {-beside, beside}) for (const float b : {-beside, beside}) {
            const float x0 = std::clamp(u + a, 0.f, .999f), y0 = std::clamp(v + b, 0.f, .999f);
            if (needs && needs->within(x0, y0, x0 + 1e-5f, y0 + 1e-5f) == lens::Need::none) return false;
        }
        return true;
    };
    if (!seen(0, 0)) return {};
    const auto most = [](float high, auto&& good) {
        if (good(high)) return high;
        float low = 0;
        for (int i = 0; i < 18; ++i) { const float mid = .5f * (low + high); (good(mid) ? low : high) = mid; }
        return low;
    };
    const float left = most(f.widest, [&](float t) { return seen(-t, 0); }), right = most(f.widest, [&](float t) { return seen(t, 0); });
    if (!(left + right > .1f)) return {};
    const float at = std::clamp(left / (left + right), .5f - f.side, .5f + f.side);
    const auto cut = [&](float wide) {
        const float high = wide / aspect;
        return Crop{-at * wide, (1 - at) * wide, f.height * high, (f.height - 1) * high};
    };
    const auto whole = [&](const Crop& c) {
        constexpr int n = lens::Needs::side;   // a step is never longer than a cell of the lens
        for (int i = 0; i <= n; ++i) {
            const float t = float(i) / n, x = c.l + t * (c.r - c.l), y = c.d + t * (c.u - c.d);
            if (!seen(x, c.u) || !seen(x, c.d) || !seen(c.l, y) || !seen(c.r, y)) return false;
        }
        return true;
    };
    const float wide = most(2 * f.widest, [&](float w) { return whole(cut(w)); });
    if (!(wide > .1f)) return {};
    Crop c = cut(wide);
    c.up = most(c.u - c.d, [&](float by) { return whole(c.moved(by)); });
    c.down = most(c.u - c.d, [&](float by) { return whole(c.moved(-by)); });
    return c;
}

// Keep the upper view even when the instruments are below it. Follow the compass or boss gauge
// only when it would leave the top of the window. The headset and the desktop cockpit use their own views.
struct Reach {
    float top = .385f, topSide = .30f, boss = .465f, bossSide = .24f;
    float margin = .025f, most = .70f;  // shares of the window height
};
// `boss`: how much of a boss gauge there is, 0 to 1.
[[nodiscard]] inline Crop follow(const Crop& c, const Pair& pair, float boss = 0, Reach r = {}) {
    if (!c.usable()) return c;
    const Rot head = headOf(pair.eye[0].view.pose.orientation, pair.eye[1].view.pose.orientation), back = inverse(head);
    // Highest visible HUD mark in the head's view, in tangent units.
    const auto upper = [&](Rot cabin) {
        const Vec ahead = rotate(inverse(cabin), rotate(head, {0, 0, -1}));
        // Turned to the side with the head: only its nod and its lean count.
        const float side = std::hypot(ahead.x, ahead.z) > .05f ? std::atan2(ahead.x, -ahead.z) : 0, cs = std::cos(side), ss = std::sin(side);
        const auto high = [&](float x, float t) {
            const Vec p = rotate(back, rotate(cabin, {x * cs + ss, t, x * ss - cs}));
            return p.y / std::max(-p.z, .15f);
        };
        const auto ends = [&](float x, float t) { return std::array{high(-x, t), high(x, t)}; };
        const auto hud = ends(r.topSide, r.top), gauge = ends(r.bossSide, r.boss);
        const float top = std::max(hud[0], hud[1]), over = std::max({top, gauge[0], gauge[1]});
        return top + (over - top) * std::clamp(boss, 0.f, 1.f);
    };
    const float tall = c.u - c.d, level = upper(pair.panel.orientation);
    const float board = pair.tilted() ? upper(pair.board().orientation) : level;
    // PITCH LOCK can raise the HUD further on slopes. Leave the head's forward ray inside.
    const float limit = std::min(.92f * tall, r.most * tall + std::max(0.f, board - level));
    const float wanted = std::min(board + r.margin * tall, limit);
    return c.moved(std::clamp(wanted - c.u, 0.f, c.up));
}

// From the window to the eye's picture, and to the HUD's panel as that eye sees it.
[[nodiscard]] inline Grid eyeGrid(const Pair& pair, int eye, const Crop& c) {
    const Rot head = headOf(pair.eye[0].view.pose.orientation, pair.eye[1].view.pose.orientation);
    return grid([&](float u, float v) { return inEye(pair.eye[eye], head, c.l + u * (c.r - c.l), c.u - v * (c.u - c.d)); });
}
[[nodiscard]] inline Grid panelGrid(const Pair& pair, int eye, const Crop& c, const XrPosef& panel, XrExtent2Df size) {
    const Rot head = headOf(pair.eye[0].view.pose.orientation, pair.eye[1].view.pose.orientation), back = inverse(panel.orientation);
    const Vec o = rotate(back, minus(pair.eye[eye].view.pose.position, panel.position));   // the eye, seen from the panel
    return grid([&](float u, float v) {
        const Vec p = rotate(back, rotate(head, {c.l + u * (c.r - c.l), c.u - v * (c.u - c.d), -1}));
        return Vec{(o.z * p.x - o.x * p.z) / size.width - .5f * p.z, (o.y * p.z - o.z * p.y) / size.height - .5f * p.z, -p.z};
    });
}

// The frame of the eye that was worked out last, kept while headset and window stay the same.
class Frame {
    Crop crop;
    std::array<float, 10> key{};
    uint32_t mask{};
    bool known{};
public:
    [[nodiscard]] const Crop& at(const Pair& pair, int eye, float aspect, const lens::Needs* needs, uint32_t turn, bool* fresh = nullptr) {
        const Eye& e = pair.eye[eye];
        const auto head = headOf(pair.eye[0].view.pose.orientation, pair.eye[1].view.pose.orientation);
        const auto ahead = rotate(inverse(e.view.pose.orientation), rotate(head, {0, 0, -1})), up = rotate(inverse(e.view.pose.orientation), rotate(head, {0, 1, 0}));
        const std::array<float, 10> now{e.l, e.r, e.u, e.d, aspect, ahead.x, ahead.y, up.x, float(eye), needs ? 1.f : 0.f};
        bool same = known && mask == turn;
        for (size_t i = 0; i < now.size() && same; ++i) same = std::abs(now[i] - key[i]) < 2e-3f;
        if (fresh) *fresh = !same;
        if (!same) { crop = frame(pair, eye, aspect, needs); key = now; mask = turn; known = true; }
        return crop;
    }
};
// A boss gauge comes and goes; the frame takes a second for its way.
class Ease {
    float is{};
    uint64_t last{};
public:
    float to(bool on, uint64_t ms) {
        const float step = last ? float(std::min<uint64_t>(ms - last, 100)) / 1000 : 0;
        last = ms;
        is = std::clamp(is + (on ? step : -step), 0.f, 1.f);
        return is * is * (3 - 2 * is);
    }
};

// Parts of the panel that do not go where `panel` has them: each stands at its own place in the window, pixel for pixel, and
// is missing from the rest. The last one is higher up by `lift` of the window. Shares of the panel's picture, which has the
// window's size: left, top, right, bottom.
struct Pins {
    static constexpr unsigned most = 8;
    std::array<std::array<float, 4>, most> part{};
    unsigned count{};
    float lift{};
};

// What the setting says. shown(): whether this frame's window gets the eye.
struct Choice {
    enum class Kind : uint8_t { on, off, turns } kind{Kind::on};
    int eye{};
    [[nodiscard]] static Choice parse(const wchar_t* text) {
        if (text && text[0] && !text[1]) switch (text[0]) {
            case L'1': return {Kind::on, 1};
            case L'-': return {Kind::off, 0};
            case L'a': return {Kind::turns, 0};
        }
        return {};
    }
    [[nodiscard]] bool shown(uint64_t ms) const { return kind == Kind::on || (kind == Kind::turns && ms / 3000 % 2 == 0); }
};
[[nodiscard]] inline Choice chosen() {
    static const Choice c = [] {
        wchar_t text[4]{};
        const auto n = GetEnvironmentVariableW(L"AC6VR_MIRROR", text, 4);
        return Choice::parse(n && n < 4 ? text : nullptr);
    }();
    return c;
}

// The pass. The window's picture is drawn into a copy of it at the same time: a frame that did not reach both eyes shows
// that one again, not a flash of the game's bare picture.
class Window {
    template <class T> using Com = Microsoft::WRL::ComPtr<T>;
    static constexpr UINT ring = 4;
    struct Constants { float eye[12], panel[12]; uint32_t flags, pinned; float lift, none; float part[Pins::most][4]; };
    static_assert(sizeof(Constants) == 240);    // 60 of the 63 that fit beside the table
    ID3D12Device* device{};          // the game's, only compared
    Com<ID3D12RootSignature> root;
    Com<ID3D12PipelineState> pipeline;
    Com<ID3D12DescriptorHeap> views, targets;
    std::array<Com<ID3D12CommandAllocator>, ring> allocators;
    Com<ID3D12GraphicsCommandList> list;
    Com<ID3D12Fence> fence;
    Com<ID3D12Resource> kept, before;   // before: of another size, until the GPU is done with it
    std::array<uint64_t, ring> used{};
    uint64_t value{}, drawn{};
    UINT next{}, viewStep{}, targetStep{};
    DXGI_FORMAT format{DXGI_FORMAT_UNKNOWN};
    bool full{}, broken{};

    static constexpr char shader[] = R"(
cbuffer C : register(b0) { float4 eyeRow[3]; float4 panelRow[3]; uint flags; uint pinned; float lift; float none; float4 part[8]; };
Texture2D eyeTex : register(t0); Texture2D panelTex : register(t1);
SamplerState smooth : register(s0);
struct P { float4 at : SV_Position; float2 uv : TEXCOORD0; };
P vs(uint i : SV_VertexID) { P o; o.uv = float2((i << 1) & 2, i & 2); o.at = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1); return o; }
float3 stored(float3 c) { c = saturate(c); return lerp(c * 12.92, 1.055 * pow(max(c, 1e-6), 1 / 2.4) - .055, step(.0031308, c)); }
bool within(float2 h, float4 r) { return all(h >= r.xy) && all(h < r.zw); }
struct T { float4 window : SV_Target0; float4 kept : SV_Target1; };
T ps(P p) {
    float3 w = float3(p.uv, 1);
    float3 q = float3(dot(eyeRow[0].xyz, w), dot(eyeRow[1].xyz, w), dot(eyeRow[2].xyz, w));
    float3 c = eyeTex.SampleLevel(smooth, q.xy / q.z, 0).rgb;
    if (flags & 1) {
        q = float3(dot(panelRow[0].xyz, w), dot(panelRow[1].xyz, w), dot(panelRow[2].xyz, w));
        float2 h = q.xy / q.z, x = ddx(h) * .25, y = ddy(h) * .25;
        float4 u = 0;
        bool here = q.z > 0 && all(h > 0) && all(h < 1);
        [unroll] for (uint i = 0; i < 8; ++i) if (i < pinned && within(h, part[i])) here = false;
        [branch] if (here)
            u = .25 * (panelTex.SampleLevel(smooth, h + x + y, 0) + panelTex.SampleLevel(smooth, h + x - y, 0) +
                       panelTex.SampleLevel(smooth, h - x + y, 0) + panelTex.SampleLevel(smooth, h - x - y, 0));
        [unroll] for (uint k = 0; k < 8; ++k) {
            float2 g = p.uv + float2(0, k + 1 == pinned ? lift : 0);
            [branch] if (k < pinned && within(g, part[k])) {
                float4 t = panelTex.SampleLevel(smooth, g, 0);
                u = t + u * (1 - saturate(t.a));
            }
        }
        c = u.rgb + c * (1 - saturate(u.a));
    }
    if (flags & 2) c = stored(c);
    T o; o.window = o.kept = float4(c, 1); return o;
}
)";

    [[nodiscard]] bool fail() { broken = true; return false; }
    bool make(ID3D12Device* d, DXGI_FORMAT back) {
        if (broken) return false;
        if (pipeline && device == d && format == back) return true;
        if (pipeline) {    // HDR switched on or off in the game's settings: all of it anew, once the GPU is done with the old
            if (fence->GetCompletedValue() < value) return false;
            pipeline.Reset(); kept.Reset(); before.Reset(); list.Reset();
            used = {};
            value = next = 0;
            full = false;
        }
        device = d;
        format = back;
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 0, 0, 0};
        D3D12_ROOT_PARAMETER at[2]{};
        at[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        at[0].DescriptorTable = {1, &range};
        at[0].ShaderVisibility = at[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        at[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        at[1].Constants = {0, 0, sizeof(Constants) / 4};
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.MaxLOD = D3D12_FLOAT32_MAX;
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        const D3D12_ROOT_SIGNATURE_DESC rs{2, at, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        Com<ID3DBlob> blob, vs, ps;
        if (FAILED(D3D12SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr)) ||
            FAILED(d->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root))) ||
            FAILED(D3DCompile(shader, sizeof(shader) - 1, "window_mirror", nullptr, nullptr, "vs", "vs_5_0", 0, 0, &vs, nullptr)) ||
            FAILED(D3DCompile(shader, sizeof(shader) - 1, "window_mirror", nullptr, nullptr, "ps", "ps_5_0", 0, 0, &ps, nullptr))) return fail();
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
        p.pRootSignature = root.Get();
        p.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        p.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        for (auto& t : p.BlendState.RenderTarget) t.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        p.SampleMask = UINT_MAX;
        p.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        p.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        p.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        p.NumRenderTargets = 2;
        p.RTVFormats[0] = p.RTVFormats[1] = back;
        p.SampleDesc.Count = 1;
        const D3D12_DESCRIPTOR_HEAP_DESC sv{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 2 * ring, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0},
                                         rt{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 2 * ring, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
        if (FAILED(d->CreateDescriptorHeap(&sv, IID_PPV_ARGS(&views))) || FAILED(d->CreateDescriptorHeap(&rt, IID_PPV_ARGS(&targets))) ||
            FAILED(d->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)))) return fail();
        for (auto& a : allocators) if (FAILED(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&a)))) return fail();
        if (FAILED(d->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocators[0].Get(), nullptr, IID_PPV_ARGS(&list))) || FAILED(list->Close())) return fail();
        viewStep = d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        targetStep = d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        return SUCCEEDED(d->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&pipeline))) || fail();
    }
    bool keep(UINT64 width, UINT height) {
        if (kept) {
            const auto had = kept->GetDesc();
            if (had.Width == width && had.Height == height) return true;
            if (before && fence->GetCompletedValue() < value) return false;   // two changes at once: the next frame
            before = kept;
            kept.Reset();
        }
        full = false;
        D3D12_RESOURCE_DESC t{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, width, height, 1, 1, format, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET};
        const D3D12_HEAP_PROPERTIES h{D3D12_HEAP_TYPE_DEFAULT};
        return SUCCEEDED(device->CreateCommittedResource(&h, D3D12_HEAP_FLAG_NONE, &t, D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr, IID_PPV_ARGS(&kept)));
    }
    static D3D12_RESOURCE_BARRIER change(ID3D12Resource* r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
        D3D12_RESOURCE_BARRIER b{};
        b.Transition = {r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
        return b;
    }
    // A list that the GPU is done with, or none: a frame without the mirror is better than a wait here.
    bool begin() {
        if (fence->GetCompletedValue() < used[next] || FAILED(allocators[next]->Reset())) return false;
        return SUCCEEDED(list->Reset(allocators[next].Get(), nullptr));
    }
    bool submit(ID3D12CommandQueue* queue) {
        if (FAILED(list->Close())) return fail();
        ID3D12CommandList* lists[]{list.Get()};
        queue->ExecuteCommandLists(1, lists);
        used[next] = ++value;
        next = (next + 1) % ring;
        return SUCCEEDED(queue->Signal(fence.Get(), value));
    }

public:
    // How long the last picture may stand for one that did not come. After that the game's own picture is the better one:
    // it moves.
    static constexpr uint64_t hold = 300;
    // The images are render targets and stay so. `shown` is the format they are read as: linear light comes out.
    struct Source { ID3D12Resource* eye{}; ID3D12Resource* panel{}; DXGI_FORMAT shown{DXGI_FORMAT_UNKNOWN}; };
    struct Target { ID3D12Device* device{}; ID3D12CommandQueue* queue{}; ID3D12Resource* back{}; DXGI_FORMAT format{DXGI_FORMAT_UNKNOWN}; };

    // The shaders and the copy ahead of the first picture, while a menu is up: not a hitch in the first moment of a sortie.
    bool prepare(const Target& to) {
        if (!to.device || !to.back || !make(to.device, to.format)) return false;
        const auto size = to.back->GetDesc();
        return keep(size.Width, size.Height);
    }
    bool draw(const Target& to, const Source& from, const Grid& eye, const Grid& panel, const Pins& pins = {}) {
        if (!to.device || !to.queue || !to.back || !from.eye) return false;
        const auto size = to.back->GetDesc();
        if ((from.eye->GetDesc().Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE) || (from.panel && (from.panel->GetDesc().Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE))) return false;
        if (!make(to.device, to.format) || !keep(size.Width, size.Height) || !begin()) return false;
        auto view = views->GetCPUDescriptorHandleForHeapStart(), target = targets->GetCPUDescriptorHandleForHeapStart();
        auto table = views->GetGPUDescriptorHandleForHeapStart();
        view.ptr += SIZE_T(2 * next) * viewStep;
        table.ptr += UINT64(2 * next) * viewStep;
        target.ptr += SIZE_T(2 * next) * targetStep;
        D3D12_SHADER_RESOURCE_VIEW_DESC s{from.shown, D3D12_SRV_DIMENSION_TEXTURE2D, D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, {}};
        s.Texture2D.MipLevels = 1;
        device->CreateShaderResourceView(from.eye, &s, view);
        device->CreateShaderResourceView(from.panel ? from.panel : from.eye, &s, {view.ptr + viewStep});
        device->CreateRenderTargetView(to.back, nullptr, target);
        device->CreateRenderTargetView(kept.Get(), nullptr, {target.ptr + targetStep});
        D3D12_RESOURCE_BARRIER b[3]{change(to.back, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET),
                                    change(from.eye, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
                                    change(from.panel, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)};
        const UINT n = from.panel ? 3 : 2;
        list->ResourceBarrier(n, b);
        list->OMSetRenderTargets(2, &target, TRUE, nullptr);
        const D3D12_VIEWPORT port{0, 0, float(size.Width), float(size.Height), 0, 1};
        const D3D12_RECT all{0, 0, LONG(size.Width), LONG(size.Height)};
        list->RSSetViewports(1, &port);
        list->RSSetScissorRects(1, &all);
        list->SetGraphicsRootSignature(root.Get());
        list->SetPipelineState(pipeline.Get());
        ID3D12DescriptorHeap* heaps[]{views.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootDescriptorTable(0, table);
        Constants c{};
        for (size_t i = 0; i < 9; ++i) { c.eye[i / 3 * 4 + i % 3] = eye[i]; c.panel[i / 3 * 4 + i % 3] = panel[i]; }
        c.flags = (from.panel ? 1u : 0u) | (gamma(to.format) ? 2u : 0u);
        c.pinned = std::min(pins.count, Pins::most);
        c.lift = pins.lift;
        for (unsigned i = 0; i < c.pinned; ++i) std::copy(pins.part[i].begin(), pins.part[i].end(), c.part[i]);
        list->SetGraphicsRoot32BitConstants(1, sizeof(c) / 4, &c, 0);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->DrawInstanced(3, 1, 0, 0);
        for (auto& x : b) std::swap(x.Transition.StateBefore, x.Transition.StateAfter);
        list->ResourceBarrier(n, b);
        drawn = GetTickCount64();
        return full = submit(to.queue);
    }
    // The last one again.
    bool again(const Target& to, uint64_t now = GetTickCount64()) {
        if (!full || broken || !kept || !to.back || !to.queue) return false;
        if (now - drawn > hold) { forget(); return false; }
        const auto size = to.back->GetDesc(), had = kept->GetDesc();
        if (size.Width != had.Width || size.Height != had.Height || to.format != format || !begin()) return false;
        D3D12_RESOURCE_BARRIER b[2]{change(to.back, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_DEST),
                                    change(kept.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE)};
        list->ResourceBarrier(2, b);
        list->CopyResource(to.back, kept.Get());
        for (auto& x : b) std::swap(x.Transition.StateBefore, x.Transition.StateAfter);
        list->ResourceBarrier(2, b);
        return submit(to.queue);
    }
    // The flat panel is up: the window is the game's own again, and what comes after it is a new picture.
    void forget() { full = false; }
    [[nodiscard]] static bool gamma(DXGI_FORMAT f) {   // a window that takes light as it is stored, not linear
        return f == DXGI_FORMAT_R8G8B8A8_UNORM || f == DXGI_FORMAT_B8G8R8A8_UNORM || f == DXGI_FORMAT_R10G10B10A2_UNORM;
    }
};
}  // namespace ac6::mirror
