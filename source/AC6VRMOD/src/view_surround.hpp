#pragma once
// What the game's UI lays over the whole screen (a fade to black, the dark behind a question or a lesson, the red of a plasma
// burn), carried on past the edge of the board the HUD hangs on. On the monitor the board is all there is. In the headset it
// covers a quarter to a half of an eye in the game's own view, and less than the opening of a scene with a wide lens: the rest
// would stay bright around a black rectangle.
//
// The colour is that of the UI's four corners: the one that covers least, so nothing happens unless all four are covered. Of
// the game's UI only what fills the screen reaches a corner; a sign that follows an enemy covers one at most.
// Drawn into the eye's picture, after everything else in it, and not where the board is.
#include "ac6_blit.h"
#include "cinema.hpp"
#include "hud_stage.hpp"
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstring>

namespace ac6::viewsurround {
// Where a board is in an eye's picture, in the form of CinemaMask: contains(u, v) is "the board is there".
[[nodiscard]] inline std::optional<CinemaMask> board(const XrView& eye, const XrPosef& pose, XrExtent2Df size) noexcept {
    const Rot back = inverse(pose.orientation);
    const Vec p = rotate(back, minus(eye.pose.position, pose.position));
    if (!valid(eye) || !finite(p) || !(p.z > .01f) || !(size.width > 0 && size.height > 0)) return {};
    CinemaMask out{};
    // Ray against plane, times the ray's depth: linear in the eye's UV, also where the board is behind the head.
    const auto column = [&](int at, Vec ray) {
        const Vec d = rotate(back, rotate(eye.pose.orientation, ray));
        out.warp[at] = (d.x * p.z - p.x * d.z) / (.5f * size.width);
        out.warp[at + 1] = (d.y * p.z - p.y * d.z) / (.5f * size.height);
        out.warp[at + 2] = -d.z;
    };
    const float l = std::tan(eye.fov.angleLeft), r = std::tan(eye.fov.angleRight), u = std::tan(eye.fov.angleUp), d = std::tan(eye.fov.angleDown);
    column(0, {l, u, -1});
    column(4, {r - l, 0, 0});
    column(8, {0, d - u, 0});
    return out;
}
// The UI over black and over white, as the capture leaves them: render targets of one size and format.
struct Picture { ID3D12Resource *black{}, *white{}; DXGI_FORMAT format{}; uint32_t width{}, height{}; bool gamma{}; };

class Surround {
    template <class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    static constexpr UINT slots = 3;        // the blitter's ring
    struct Constants { float board[12], open[12]; int corner[4]; int gamma; };
    static_assert(sizeof(Constants) == 29 * 4);
    Ptr<ID3D12RootSignature> root;
    Ptr<ID3D12PipelineState> pipeline;
    Ptr<ID3D12DescriptorHeap> heap;
    ID3D12Device* device{};
    DXGI_FORMAT format{};
    UINT step{};
    bool broken{};
    Constants now{};
    Picture ui;
    D3D12_VIEWPORT view{};
    decltype(ervr::BlitParams::overlay) before{};
    void* context{};
    static constexpr char shader[] = R"(
Texture2D<float4> onBlack : register(t0);
Texture2D<float4> onWhite : register(t1);
cbuffer Place : register(b0) { float4 board[3]; float4 open[3]; int4 corner; int gamma; };
struct V { float4 pos:SV_POSITION; float2 uv:TEXCOORD0; nointerpolation float4 colour:COLOR0; };
// As the blitter does it for the board (Alpha::Dual), or the two would not meet.
float4 at(int2 p) {
    float3 b=onBlack.Load(int3(p,0)).rgb;
    float3 clear=saturate(onWhite.Load(int3(p,0)).rgb-b);
    float a=saturate(1-min(clear.r,min(clear.g,clear.b)));
    float3 s=a>.003?saturate(b/a):0;
    if(gamma) s=lerp(pow((s+.055)/1.055,2.4),s/12.92,step(s,.04045));
    return float4(s*a,a);
}
float4 less(float4 a,float4 b) { return a.a<=b.a?a:b; }
V vs(uint i:SV_VertexID) {
    V o;
    o.uv=float2((i<<1)&2,i&2);
    o.colour=less(less(at(corner.xy),at(corner.zy)),less(at(corner.xw),at(corner.zw)));
    o.pos=o.colour.a<.006?float4(2,2,0,1):float4(o.uv*float2(2,-2)+float2(-1,1),0,1);
    return o;
}
bool within(float4 m[3],float2 uv) {
    float3 h=m[0].xyz+uv.x*m[1].xyz+uv.y*m[2].xyz;
    return h.z>0 && all(abs(h.xy)<=h.z);
}
float4 ps(V i):SV_TARGET {
    if(within(board,i.uv) || !within(open,i.uv)) discard;
    return i.colour;
}
)";
    bool prepare(ID3D12Device* dev, DXGI_FORMAT target) {
        if (pipeline) return device == dev && format == target;
        if (broken) return false;
        broken = true;
        device = dev;
        format = target;
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 0, 0, 0};
        D3D12_ROOT_PARAMETER param[2]{};
        param[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        param[0].DescriptorTable = {1, &range};
        param[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
        param[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        param[1].Constants.Num32BitValues = sizeof(Constants) / 4;
        const D3D12_ROOT_SIGNATURE_DESC desc{2, param};
        Ptr<ID3DBlob> sig, vs, ps;
        D3D12_DESCRIPTOR_HEAP_DESC all{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 2 * slots, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
        if (FAILED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &sig, nullptr)) ||
            FAILED(dev->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), IID_PPV_ARGS(&root))) ||
            FAILED(D3DCompile(shader, sizeof(shader) - 1, nullptr, nullptr, nullptr, "vs", "vs_5_0", 0, 0, &vs, nullptr)) ||
            FAILED(D3DCompile(shader, sizeof(shader) - 1, nullptr, nullptr, nullptr, "ps", "ps_5_0", 0, 0, &ps, nullptr)) ||
            FAILED(dev->CreateDescriptorHeap(&all, IID_PPV_ARGS(&heap)))) return false;
        step = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
        p.pRootSignature = root.Get();
        p.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        p.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        p.NumRenderTargets = 1;
        p.RTVFormats[0] = target;
        p.SampleDesc.Count = 1;
        p.SampleMask = UINT_MAX;
        p.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        p.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        p.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        p.RasterizerState.DepthClipEnable = TRUE;
        auto& b = p.BlendState.RenderTarget[0];
        b.BlendEnable = TRUE;
        b.SrcBlend = b.SrcBlendAlpha = D3D12_BLEND_ONE;
        b.DestBlend = b.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
        b.BlendOp = b.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        b.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        broken = FAILED(dev->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&pipeline)));
        return !broken;
    }
    void draw(ID3D12GraphicsCommandList* list, D3D12_CPU_DESCRIPTOR_HANDLE rtv, int slot) {
        if (slot < 0 || slot >= int(slots)) return;
        auto cpu = heap->GetCPUDescriptorHandleForHeapStart();
        auto gpu = heap->GetGPUDescriptorHandleForHeapStart();
        cpu.ptr += SIZE_T(slot) * 2 * step;
        gpu.ptr += UINT64(slot) * 2 * step;
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = ui.format;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MipLevels = 1;
        D3D12_RESOURCE_BARRIER to[2]{}, from[2]{};
        for (int i : {0, 1}) {
            auto* r = i ? ui.white : ui.black;
            device->CreateShaderResourceView(r, &srv, cpu);
            cpu.ptr += step;
            to[i].Transition = {r, 0, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};
            from[i].Transition = {r, 0, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET};
        }
        ID3D12DescriptorHeap* heaps[]{heap.Get()};
        const D3D12_RECT all{0, 0, LONG(view.Width), LONG(view.Height)};
        list->ResourceBarrier(2, to);
        list->SetDescriptorHeaps(1, heaps);
        list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        list->RSSetViewports(1, &view);
        list->RSSetScissorRects(1, &all);
        list->SetGraphicsRootSignature(root.Get());
        list->SetPipelineState(pipeline.Get());
        list->SetGraphicsRootDescriptorTable(0, gpu);
        list->SetGraphicsRoot32BitConstants(1, sizeof(now) / 4, &now, 0);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->DrawInstanced(3, 1, 0, 0);
        list->ResourceBarrier(2, from);
    }
public:
    // `target`, `w`, `h`: the eye's picture. `open`: only inside of this (the opening of a scene), none: everywhere.
    // `picture` has to stay until the copy is recorded.
    bool bind(ervr::BlitParams& bp, ID3D12Device* dev, DXGI_FORMAT target, unsigned w, unsigned h, const CinemaMask& where, const Picture& picture,
              const CinemaMask* open = nullptr) {
        if (!dev || !w || !h || !picture.black || !picture.white || picture.width < 64 || picture.height < 64 || !prepare(dev, target)) return false;
        std::memcpy(now.board, where.warp.data(), sizeof(now.board));
        std::memset(now.open, 0, sizeof(now.open));
        if (open) std::memcpy(now.open, open->warp.data(), sizeof(now.open));
        else now.open[2] = 1;
        const auto s = HudStage::of(picture.width, picture.height);
        const float in = s.height * 8 / 1080;    // off the rim, where a filtered edge may lie
        now.corner[0] = int(s.left + in);
        now.corner[1] = int(s.top + in);
        now.corner[2] = int(s.left + s.width - 1 - in);
        now.corner[3] = int(s.top + s.height - 1 - in);
        now.gamma = picture.gamma;
        ui = picture;
        view = {0, 0, float(w), float(h), 0, 1};
        before = bp.overlay;
        context = bp.context;
        bp.context = this;
        bp.overlay = [](void* self, ID3D12GraphicsCommandList* list, D3D12_CPU_DESCRIPTOR_HANDLE rtv, int slot) {
            auto& o = *static_cast<Surround*>(self);
            if (o.before) o.before(o.context, list, rtv, slot);
            o.draw(list, rtv, slot);
        };
        return true;
    }
};
}  // namespace ac6::viewsurround
