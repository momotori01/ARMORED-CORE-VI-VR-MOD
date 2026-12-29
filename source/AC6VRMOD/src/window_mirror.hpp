#pragma once
// The game's window while the headset is on (BACKLOG 51, docs/desktop_cockpit.md): what one eye sees, with its HUD, for
// a stream or for people in the room. Without this the window holds the game's bare picture of the second eye.
//
//   AC6VR.cockpit.ini MIRROR=0 the left eye, 1 the right one; the launcher hands it over as AC6VR_MIRROR. Left at first.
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
#include <cstring>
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
        const LONG width = LONG(size.Width), height = LONG(size.Height);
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
