#pragma once
// The game's window while the headset is on (BACKLOG 51, docs/desktop_cockpit.md): what the player sees, with the HUD, for
// a stream or for people in the room. Without this the window holds the game's bare picture of the second eye.
//
//   AC6VR.cockpit.ini MIRROR=0 the left eye, 1 the right one, 2 the view from between them, made of both (BACKLOG 235); the
//   launcher hands it over as AC6VR_MIRROR. 2 where nobody has chosen.
//   AC6VR_MIRROR=-   nothing is drawn, as before: to compare. AC6VR_MIRROR=a: with and without it, three seconds each.
//
// Fit the complete eye projection inside the window. Part two draws it and the HUD together in one
// pass, on the game's queue, before the runtime gets the images back. Nothing here waits for the GPU.
#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include "stereo.hpp"

namespace ac6::mirror {

using Grid = std::array<float, 9>;   // (u, v, 1) of the viewport to a point times its third part, row by row

// A map that is linear in (u, v, 1), from what it does to three points.
template <class Of>
[[nodiscard]] Grid grid(Of&& of) {
    const Vec o = of(0.f, 0.f), x = minus(of(1.f, 0.f), o), y = minus(of(0.f, 1.f), o);
    return {x.x, y.x, o.x, x.y, y.y, o.y, x.z, y.z, o.z};
}
[[nodiscard]] inline Vec through(const Grid& g, float u, float v) {
    return {g[0] * u + g[1] * v + g[2], g[3] * u + g[4] * v + g[5], g[6] * u + g[7] * v + g[8]};
}

// The entire projection as submitted to OpenXR. Its aspect comes from the
// frustum, not the resolution chosen by the runtime for its texture.
[[nodiscard]] inline float eyeAspect(const Eye& e) {
    const float width = e.r - e.l, height = e.u - e.d;
    if (!(width > 0 && height > 0)) return 0;
    const float aspect = width / height;
    return std::isfinite(aspect) ? aspect : 0;
}

// One axis fills the target. Round only the other axis to the nearest
// pixel. An odd pixel of spare space goes on the right or the bottom.
[[nodiscard]] inline D3D12_RECT fit(LONG width, LONG height, float aspect) {
    if (width <= 0 || height <= 0) return {};
    if (!(aspect > 0)) return {0, 0, width, height}; // non-VR desktop
    LONG w = width, h = height;
    if (height * aspect < width) w = std::max(1L, std::lround(height * aspect));
    else h = std::max(1L, std::lround(width / aspect));
    const LONG x = (width - w) / 2, y = (height - h) / 2;
    return {x, y, x + w, y + h};
}

// One-to-one eye UVs, including the periphery. Project the HUD from the
// same optical pose even on a headset with outward-canted displays.
inline constexpr Grid fullEye{1, 0, 0, 0, 1, 0, 0, 0, 1};
[[nodiscard]] inline Grid panelGrid(const Eye& e, const XrPosef& panel, XrExtent2Df size) {
    const Rot back = inverse(panel.orientation);
    const Vec o = rotate(back, minus(e.view.pose.position, panel.position));
    return grid([&](float u, float v) {
        const Vec ray{e.l + u * (e.r - e.l), e.u - v * (e.u - e.d), -1};
        const Vec p = rotate(back, rotate(e.view.pose.orientation, ray));
        return Vec{(o.z * p.x - o.x * p.z) / size.width - .5f * p.z, (o.y * p.z - o.z * p.y) / size.height - .5f * p.z, -p.z};
    });
}

// Parts of the panel that do not go where `panel` has them: each stands at its own place in the window, pixel for pixel, and
// is missing from the rest. The last one is higher up by `lift` of the window. Shares of the panel's picture, which has the
// window's size: left, top, right, bottom.
struct Pins {
    static constexpr unsigned most = 8;
    std::array<std::array<float, 4>, most> part{};
    unsigned count{};
    float lift{};
};

// The view from between the eyes (BACKLOG 235). No third picture of the game: the world is so far away that both eyes see the same
// of it, and the cabin, 3 cm beside where it is seen from here, is moved by its own depth. The left eye gives all that it sees; what
// is hidden from it, and what lies beyond its edge at the nose, comes from the right one.
inline constexpr float kOwnUntil = .60f, kOtherFrom = .70f;    // to the right of straight ahead, tangents: outside of the HUD. Between them both are mixed
inline constexpr float kNearest = 3;                           // 1/metres: what comes closer to the eyes than 33 cm is moved as if it were there
// The depth of the cabin (cockpit.cpp, main()): d = far*(1 - near/z).
inline constexpr float kNearPlane = .025f, kFarFactor = 1.00250627f;

[[nodiscard]] inline Rot halfway(Rot a, Rot b) {
    const float s = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0 ? -1.f : 1.f;
    const Rot q{a.x + s * b.x, a.y + s * b.y, a.z + s * b.z, a.w + s * b.w};
    const float n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return n > 1e-6f ? Rot{q.x / n, q.y / n, q.z / n, q.w / n} : a;
}
// As wide as both eyes together and as high as both of them see. Never wider than the window: that would only make it lower.
[[nodiscard]] inline Eye between(const Pair& pair, float widest) {
    const auto& a = pair.eye[0];
    const auto& b = pair.eye[1];
    Eye c = a;
    c.view.pose = {halfway(a.view.pose.orientation, b.view.pose.orientation), scale(plus(a.view.pose.position, b.view.pose.position), .5f)};
    const Rot back = inverse(c.view.pose.orientation);
    c.l = 9; c.r = -9; c.u = 9; c.d = -9;
    for (const auto& e : pair.eye) {
        const auto corner = [&](float x, float y) {     // displays that are turned outwards: what is left of their picture without its slanting edges
            const Vec p = rotate(back, rotate(e.view.pose.orientation, {x, y, -1}));
            const float z = std::max(-p.z, .15f);
            return XrVector2f{p.x / z, p.y / z};
        };
        const auto lu = corner(e.l, e.u), ld = corner(e.l, e.d), ru = corner(e.r, e.u), rd = corner(e.r, e.d);
        c.l = std::min(c.l, std::max(lu.x, ld.x));
        c.r = std::max(c.r, std::min(ru.x, rd.x));
        c.u = std::min({c.u, lu.y, ru.y});
        c.d = std::max({c.d, ld.y, rd.y});
    }
    if (widest > 0 && c.r - c.l > widest * (c.u - c.d) && c.u > c.d) {
        const float part = widest * (c.u - c.d) / (c.r - c.l);
        c.l *= part;
        c.r *= part;
    }
    c.view.fov = {std::atan(c.l), std::atan(c.r), std::atan(c.u), std::atan(c.d)};
    return c;
}
// (u, v, 1) of the view `c` to the place in the picture of the eye `e` times its third part; the fourth column times 1/z, z the
// distance ahead of `c`, for what is not endlessly far away. That third part times z is the distance ahead of `e`.
[[nodiscard]] inline std::array<float, 12> seenBy(const Eye& c, const Eye& e) {
    const Rot back = inverse(e.view.pose.orientation);
    const auto of = [&](Vec p) { return Vec{(p.x + e.l * p.z) / (e.r - e.l), (-e.u * p.z - p.y) / (e.u - e.d), -p.z}; };
    const Grid g = grid([&](float u, float v) {
        return of(rotate(back, rotate(c.view.pose.orientation, {c.l + u * (c.r - c.l), c.u - v * (c.u - c.d), -1})));
    });
    const Vec t = of(rotate(back, minus(c.view.pose.position, e.view.pose.position)));
    return {g[0], g[1], g[2], t.x, g[3], g[4], g[5], t.y, g[6], g[7], g[8], t.z};
}

// What the setting says. shown(): whether this frame's window gets the eye.
struct Choice {
    static constexpr int centre = 2;
    enum class Kind : uint8_t { on, off, turns } kind{Kind::on};
    int eye{centre};
    [[nodiscard]] static Choice parse(const wchar_t* text) {
        if (text && text[0] && !text[1]) switch (text[0]) {
            case L'0': return {Kind::on, 0};
            case L'1': return {Kind::on, 1};
            case L'-': return {Kind::off, centre};
            case L'a': return {Kind::turns, centre};
        }
        return {};
    }
    [[nodiscard]] bool shown(uint64_t ms) const { return kind == Kind::on || (kind == Kind::turns && ms / 3000 % 2 == 0); }
    [[nodiscard]] bool between() const { return kind != Kind::off && eye == centre; }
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

    // The view from between the eyes: a pass of its own, so that the other one stays as it was.
    struct Both { float from[2][12], panel[12]; uint32_t flags; float widthOwn, widthOther, nearest; float size[2][2]; };
    static_assert(sizeof(Both) == 176);
    Com<ID3D12RootSignature> rootBoth;
    Com<ID3D12PipelineState> pipelineBoth;
    Com<ID3D12DescriptorHeap> viewsBoth;
    static constexpr char shaderBoth[] = R"(
cbuffer C : register(b0) { float4 from[6]; float4 panelRow[3]; uint flags; float own; float other; float nearest; float4 size; };
Texture2D eyeTex[2] : register(t0); Texture2D panelTex : register(t2); Texture2D<float> depthTex[2] : register(t3);
SamplerState smooth : register(s0);
struct P { float4 at : SV_Position; float2 uv : TEXCOORD0; };
float3 stored(float3 c) { c = saturate(c); return lerp(c * 12.92, 1.055 * pow(max(c, 1e-6), 1 / 2.4) - .055, step(.0031308, c)); }
bool within(float2 h) { return all(h >= 0) && all(h <= 1); }
struct Way { float3 at, on; };          // where a ray of the window goes in an eye's picture: at + on/z
Way way(uint e, float3 w) {
    Way o;
    o.at = float3(dot(from[e * 3].xyz, w), dot(from[e * 3 + 1].xyz, w), dot(from[e * 3 + 2].xyz, w));
    o.on = float3(from[e * 3].w, from[e * 3 + 1].w, from[e * 3 + 2].w);
    return o;
}
// 1/z of the cabin where the point 1/z = n of the ray is in the eye's picture, along the window's way ahead; 0: no cabin there.
float cabin(uint e, Way r, float n) {
    float3 q = r.at + r.on * n;
    float2 full = e ? size.zw : size.xy;
    float d = depthTex[e].Load(int3(int2(clamp(q.xy / q.z * full, 0, full - 1)), 0));
    return d >= 1 ? 0 : min((1 - d / FAR) / NEAR * q.z, nearest);     // closer than that: as if it were there
}
#define STEPS 12
struct Seen { float n; uint what; };    // what: 0 hidden from this eye, 1 seen, 2 seen, but the ray went behind something on its way
Seen look(uint e, Way r) {
    Seen o; o.n = 0; o.what = 0;
    float before = nearest;
    bool front = true, doubt = false;
    [loop] for (uint i = 1; i <= STEPS; ++i) {
        float n = nearest * (1 - i / float(STEPS));
        float s = cabin(e, r, n);
        if (s > n + .01) {
            if (front) {
                float a = before, b = n;                // in front of the cabin at a, behind it at b
                [unroll] for (uint k = 0; k < 4; ++k) {
                    float m = .5 * (a + b), t = cabin(e, r, m);
                    if (t > m) { b = m; s = t; } else a = m;
                }
                if (s - b < .03 * b + .02) { o.n = b; o.what = doubt ? 2 : 1; return o; }
                front = false;                          // no surface but an edge: behind it
                doubt = true;
            }
        } else front = true;
        before = n;
    }
    if (front) o.what = doubt ? 2 : 1;
    return o;
}
// Far away, right beside the cabin: the picture has the cabin's soft outline there, where the eye sees it, and not where it is seen from
// here. So the colour of what is behind is taken two pixels further from the cabin.
Way aside(uint e, Way r) {
    float2 full = e ? size.zw : size.xy, h = clamp(r.at.xy / r.at.z * full, 0, full), first = floor(h - .5), v = 0, whole;
    depthTex[e].GetDimensions(whole.x, whole.y);
    [unroll] for (uint i = 0; i < 4; ++i) {
        float2 mid = first + 2 * float2(i & 1, i >> 1);       // between four pixels: 4 x 4 in all
        float4 near = depthTex[e].Gather(smooth, mid / whole) < 1 ? 1 : 0;
        v += dot(near, 1) * (h - mid) + .5 * float2(near.x + near.w - near.y - near.z, near.z + near.w - near.x - near.y);
    }
    float m = length(v);
    [branch] if (m > .25) {
        float2 to = clamp(h + v / m * 2, 0, full);
        if (depthTex[e].Load(int3(int2(min(to, full - 1)), 0)) >= 1) r.at.xy = to / full * r.at.z;
    }
    return r;
}
float3 colour(uint e, Way r, float n) { float3 q = r.at + r.on * n; return eyeTex[e].SampleLevel(smooth, q.xy / q.z, 0).rgb; }
bool inside(Way r, float n) { float3 q = r.at + r.on * n; return q.z > 0 && within(q.xy / q.z); }
struct T { float4 window : SV_Target0; float4 kept : SV_Target1; };
T ps(P p) {
    float3 w = float3(p.uv, 1);
    Way l = way(0, w), r = way(1, w);
    // How much of the pixel is the right eye's: none in the middle, all of it beyond the left one's edge at the nose.
    float share = !inside(l, 0) ? 1 : !inside(r, 0) ? 0 : saturate((p.uv.x - own) / (other - own));
    float3 c = 0;
    if (flags & 4) {
        Seen a, b;
        a.n = b.n = 0; a.what = b.what = 0;
        [branch] if (share < 1) { a = look(0, l); if (!inside(l, a.n)) a.what = 0; }
        [branch] if (share > 0 || a.what != 1) { b = look(1, r); if (!inside(r, b.n)) b.what = 0; }
        [branch] if (share == 1 && b.what != 1) { a = look(0, l); if (!inside(l, a.n)) a.what = 0; }
        // Seen by one alone: that one. By both, and one of them went behind something: what is nearer has it.
        if (!a.what && b.what) share = 1;
        else if (a.what && !b.what) share = 0;
        else if (a.what && b.what && a.what + b.what > 2 && abs(a.n - b.n) > .05 * max(a.n, b.n)) share = b.n > a.n ? 1 : 0;
        [branch] if (share < 1) { [branch] if (a.n <= 0) l = aside(0, l); c = colour(0, l, a.n); }
        [branch] if (share > 0) { [branch] if (b.n <= 0) r = aside(1, r); c = lerp(c, colour(1, r, b.n), share); }
    } else {
        [branch] if (share < 1) c = colour(0, l, 0);
        [branch] if (share > 0) c = lerp(c, colour(1, r, 0), share);
    }
    if (flags & 1) {
        float3 q = float3(dot(panelRow[0].xyz, w), dot(panelRow[1].xyz, w), dot(panelRow[2].xyz, w));
        float2 h = q.xy / q.z, x = ddx(h) * .25, y = ddy(h) * .25;
        [branch] if (q.z > 0 && all(h > 0) && all(h < 1)) {
            float4 u = .25 * (panelTex.SampleLevel(smooth, h + x + y, 0) + panelTex.SampleLevel(smooth, h + x - y, 0) +
                              panelTex.SampleLevel(smooth, h - x + y, 0) + panelTex.SampleLevel(smooth, h - x - y, 0));
            c = u.rgb + c * (1 - saturate(u.a));
        }
    }
    if (flags & 2) c = stored(c);
    T o; o.window = o.kept = float4(c, 1); return o;
}
)";
    bool makeBoth() {
        if (pipelineBoth) return true;
        const D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 5, 0, 0, 0};
        D3D12_ROOT_PARAMETER at[2]{};
        at[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        at[0].DescriptorTable = {1, &range};
        at[0].ShaderVisibility = at[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        at[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        at[1].Constants = {0, 0, sizeof(Both) / 4};
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.MaxLOD = D3D12_FLOAT32_MAX;
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        const D3D12_ROOT_SIGNATURE_DESC rs{2, at, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        const auto text = [](float v) { char s[32]; snprintf(s, sizeof(s), "%.9g", v); return std::string(s); };
        const auto nearText = text(kNearPlane), farText = text(kFarFactor);
        const D3D_SHADER_MACRO set[]{{"NEAR", nearText.c_str()}, {"FAR", farText.c_str()}, {}};
        Com<ID3DBlob> blob, vs, ps;
        if (FAILED(D3D12SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr)) ||
            FAILED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&rootBoth))) ||
            FAILED(D3DCompile(shader, sizeof(shader) - 1, "window_mirror", nullptr, nullptr, "vs", "vs_5_0", 0, 0, &vs, nullptr)) ||
            FAILED(D3DCompile(shaderBoth, sizeof(shaderBoth) - 1, "window_mirror both", set, nullptr, "ps", "ps_5_0", 0, 0, &ps, nullptr))) return false;
        auto p = state(vs.Get(), ps.Get(), rootBoth.Get());
        const D3D12_DESCRIPTOR_HEAP_DESC sv{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 5 * ring, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
        return SUCCEEDED(device->CreateDescriptorHeap(&sv, IID_PPV_ARGS(&viewsBoth))) && SUCCEEDED(device->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&pipelineBoth)));
    }
    bool brokenBoth{};

    [[nodiscard]] bool fail() { broken = true; return false; }
    D3D12_GRAPHICS_PIPELINE_STATE_DESC state(ID3DBlob* vs, ID3DBlob* ps, ID3D12RootSignature* with) const {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
        p.pRootSignature = with;
        p.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        p.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        for (auto& t : p.BlendState.RenderTarget) t.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        p.SampleMask = UINT_MAX;
        p.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        p.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        p.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        p.NumRenderTargets = 2;
        p.RTVFormats[0] = p.RTVFormats[1] = format;
        p.SampleDesc.Count = 1;
        return p;
    }
    bool make(ID3D12Device* d, DXGI_FORMAT back) {
        if (broken) return false;
        if (pipeline && device == d && format == back) return true;
        if (pipeline) {    // HDR switched on or off in the game's settings: all of it anew, once the GPU is done with the old
            if (fence->GetCompletedValue() < value) return false;
            pipeline.Reset(); pipelineBoth.Reset(); kept.Reset(); before.Reset(); list.Reset();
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
        const auto p = state(vs.Get(), ps.Get(), root.Get());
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
    // Both pictures as targets, the black bars beside the part that is drawn, and that part as the viewport.
    void frame(ID3D12Resource* back, LONG width, LONG height, float aspect) {
        auto target = targets->GetCPUDescriptorHandleForHeapStart();
        target.ptr += SIZE_T(2 * next) * targetStep;
        device->CreateRenderTargetView(back, nullptr, target);
        device->CreateRenderTargetView(kept.Get(), nullptr, {target.ptr + targetStep});
        list->OMSetRenderTargets(2, &target, TRUE, nullptr);
        const auto box = fit(width, height, aspect);
        // Keep the black bars in the cached frame too. Clear only the strips:
        // the game has already drawn a different picture under this pass.
        D3D12_RECT bars[2]{};
        UINT count = 0;
        if (box.left > 0) bars[count++] = {0, 0, box.left, height};
        if (box.right < width) bars[count++] = {box.right, 0, width, height};
        if (box.top > 0) bars[count++] = {0, 0, width, box.top};
        if (box.bottom < height) bars[count++] = {0, box.bottom, width, height};
        if (count) {
            constexpr float black[]{0, 0, 0, 1};
            list->ClearRenderTargetView(target, black, count, bars);
            list->ClearRenderTargetView({target.ptr + targetStep}, black, count, bars);
        }
        const D3D12_VIEWPORT port{float(box.left), float(box.top), float(box.right - box.left), float(box.bottom - box.top), 0, 1};
        list->RSSetViewports(1, &port);
        list->RSSetScissorRects(1, &box);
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
    bool prepare(const Target& to, bool both = false) {
        if (!to.device || !to.back || !make(to.device, to.format)) return false;
        if (both && !brokenBoth) brokenBoth = !makeBoth();
        const auto size = to.back->GetDesc();
        return keep(size.Width, size.Height);
    }
    [[nodiscard]] bool oneEyeOnly() const { return brokenBoth; }       // the pass for both was refused by the driver
    // The view from between the eyes. Without the depth of the cabin, or before there is one: as if everything were far away.
    struct Eyes { ID3D12Resource* eye[2]{}; ID3D12Resource* depth[2]{}; ID3D12Resource* panel{}; DXGI_FORMAT shown{DXGI_FORMAT_UNKNOWN}; };
    // False: nothing was drawn, and one eye alone has to do.
    bool drawBetween(const Target& to, Eyes from, const Pair& pair, const Eye& centre, const XrPosef& pose, XrExtent2Df size) {
        const float aspect = eyeAspect(centre);
        if (!(aspect > 0) || !to.device || !to.queue || !to.back || !from.eye[0] || !from.eye[1]) return false;
        if (!(size.width > 0 && size.height > 0)) from.panel = nullptr;
        const auto readable = [](ID3D12Resource* r) { return !r || !(r->GetDesc().Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE); };
        if (!readable(from.eye[0]) || !readable(from.eye[1]) || !readable(from.panel)) return false;
        const auto fits = [&](int i) { return from.depth[i] && readable(from.depth[i]) && from.depth[i]->GetDesc().Format == DXGI_FORMAT_R32_TYPELESS; };
        const bool deep = fits(0) && fits(1);
        const auto whole = to.back->GetDesc();
        if (!make(to.device, to.format)) return false;
        if (!pipelineBoth && !brokenBoth) brokenBoth = !makeBoth();
        if (brokenBoth || !keep(whole.Width, whole.Height) || !begin()) return false;
        Both c{};
        for (int i = 0; i < 2; ++i) {
            const auto m = seenBy(centre, pair.eye[i]);
            std::copy(m.begin(), m.end(), c.from[i]);
            const auto d = from.eye[i]->GetDesc();
            c.size[i][0] = float(d.Width);
            c.size[i][1] = float(d.Height);
            if (deep) {    // one depth for two eyes of different sizes: as large as the larger one (cockpit.cpp, fit())
                const auto z = from.depth[i]->GetDesc();
                c.size[i][0] = std::min(c.size[i][0], float(z.Width));
                c.size[i][1] = std::min(c.size[i][1], float(z.Height));
            }
        }
        if (from.panel) {
            const auto g = panelGrid(centre, pose, size);
            for (size_t i = 0; i < 9; ++i) c.panel[i / 3 * 4 + i % 3] = g[i];
        }
        c.flags = (from.panel ? 1u : 0u) | (gamma(to.format) ? 2u : 0u) | (deep ? 4u : 0u);
        c.widthOwn = (kOwnUntil - centre.l) / (centre.r - centre.l);
        c.widthOther = (kOtherFrom - centre.l) / (centre.r - centre.l);
        c.nearest = kNearest;
        const UINT step = 5 * next;
        auto view = viewsBoth->GetCPUDescriptorHandleForHeapStart();
        auto table = viewsBoth->GetGPUDescriptorHandleForHeapStart();
        view.ptr += SIZE_T(step) * viewStep;
        table.ptr += UINT64(step) * viewStep;
        D3D12_SHADER_RESOURCE_VIEW_DESC s{from.shown, D3D12_SRV_DIMENSION_TEXTURE2D, D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, {}};
        s.Texture2D.MipLevels = 1;
        D3D12_RESOURCE_BARRIER b[6];
        UINT n = 0;
        const auto take = [&](ID3D12Resource* r, D3D12_RESOURCE_STATES rests) { if (r) b[n++] = change(r, rests, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE); };
        b[n++] = change(to.back, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
        for (auto* r : {from.eye[0], from.eye[1], from.panel}) {
            device->CreateShaderResourceView(r, &s, view);     // none: a view of nothing
            view.ptr += viewStep;
            take(r, D3D12_RESOURCE_STATE_RENDER_TARGET);
        }
        s.Format = DXGI_FORMAT_R32_FLOAT;
        for (auto* r : from.depth) {
            device->CreateShaderResourceView(deep ? r : nullptr, &s, view);
            view.ptr += viewStep;
            if (deep) take(r, D3D12_RESOURCE_STATE_DEPTH_WRITE);
        }
        list->ResourceBarrier(n, b);
        frame(to.back, LONG(whole.Width), LONG(whole.Height), aspect);
        list->SetGraphicsRootSignature(rootBoth.Get());
        list->SetPipelineState(pipelineBoth.Get());
        ID3D12DescriptorHeap* heaps[]{viewsBoth.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootDescriptorTable(0, table);
        list->SetGraphicsRoot32BitConstants(1, sizeof(c) / 4, &c, 0);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->DrawInstanced(3, 1, 0, 0);
        for (UINT i = 0; i < n; ++i) std::swap(b[i].Transition.StateBefore, b[i].Transition.StateAfter);
        list->ResourceBarrier(n, b);
        drawn = GetTickCount64();
        return full = submit(to.queue);
    }
    bool drawEye(const Target& to, Source from, const Eye& e, const XrPosef& pose, XrExtent2Df size) {
        const float aspect = eyeAspect(e);
        if (!(aspect > 0)) return false;
        if (!(size.width > 0 && size.height > 0)) from.panel = nullptr;
        return draw(to, from, fullEye, from.panel ? panelGrid(e, pose, size) : Grid{}, {}, aspect);
    }
    bool draw(const Target& to, const Source& from, const Grid& eye, const Grid& panel, const Pins& pins = {}, float aspect = 0) {
        if (!to.device || !to.queue || !to.back || !from.eye) return false;
        const auto size = to.back->GetDesc();
        if ((from.eye->GetDesc().Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE) || (from.panel && (from.panel->GetDesc().Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE))) return false;
        if (!make(to.device, to.format) || !keep(size.Width, size.Height) || !begin()) return false;
        auto view = views->GetCPUDescriptorHandleForHeapStart();
        auto table = views->GetGPUDescriptorHandleForHeapStart();
        view.ptr += SIZE_T(2 * next) * viewStep;
        table.ptr += UINT64(2 * next) * viewStep;
        D3D12_SHADER_RESOURCE_VIEW_DESC s{from.shown, D3D12_SRV_DIMENSION_TEXTURE2D, D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, {}};
        s.Texture2D.MipLevels = 1;
        device->CreateShaderResourceView(from.eye, &s, view);
        device->CreateShaderResourceView(from.panel ? from.panel : from.eye, &s, {view.ptr + viewStep});
        D3D12_RESOURCE_BARRIER b[3]{change(to.back, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET),
                                    change(from.eye, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
                                    change(from.panel, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)};
        const UINT n = from.panel ? 3 : 2;
        list->ResourceBarrier(n, b);
        frame(to.back, LONG(size.Width), LONG(size.Height), aspect);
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
