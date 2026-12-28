#pragma once
// Puts the lobby's list (coop_lobby_panel.hpp) into the finished picture of the garage, before it is presented: so it is
// on the monitor and, as the garage reaches the headset as this same picture, there too.
// Own command lists on the game's queue; the picture comes and goes in the state of a present. Nothing of the game's
// device state changes.
#include "gpu_wait.hpp"
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>

namespace ac6::coopnative {
class LobbyDraw {
    template <class T> using Ptr = Microsoft::WRL::ComPtr<T>;
public:
    // What the numbers of the picture mean: as on a normal monitor, HDR10, or linear light with 1 = 80 nits.
    enum class Light : int { Srgb, Pq, Linear };
    struct Place { int x, y, w, h; };                          // in the 1920x1080 of the menu
    // `rgba`: w * h of straight alpha, sRGB; `version` changes with it. False: not drawn, and never again after a failure.
    bool draw(ID3D12CommandQueue* queue, ID3D12Resource* target, Light light, const void* rgba, unsigned version, Place at) {
        if (broken || !queue || !target || !rgba || !version) return false;
        const auto desc = target->GetDesc();
        if (desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || desc.SampleDesc.Count != 1 || !desc.Width || !desc.Height) return false;
        if (!prepare(queue, desc.Format, at)) { broken = true; return false; }
        slot = (slot + 1) % kSlots;
        auto& s = slots[slot];
        // By the fence, not by the event alone: a wait that has given up leaves a signal behind, and the next one would take it for its own.
        if (fence->GetCompletedValue() < s.fence && !gpuWait(fence.Get(), s.fence, event, 200).done) return false;
        const size_t bytes = size_t(at.w) * at.h * 4;
        if (s.version != version) {
            void* to{};
            const D3D12_RANGE none{};
            if (FAILED(s.pixels->Map(0, &none, &to))) return false;
            std::memcpy(to, rgba, bytes);
            s.pixels->Unmap(0, nullptr);
            s.version = version;
        }
        if (FAILED(s.allocator->Reset()) || FAILED(list->Reset(s.allocator.Get(), pipeline.Get()))) { broken = true; return false; }
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition = {target, 0, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET};
        list->ResourceBarrier(1, &b);
        D3D12_CPU_DESCRIPTOR_HANDLE rtv = heap->GetCPUDescriptorHandleForHeapStart();
        rtv.ptr += SIZE_T(slot) * step;
        D3D12_RENDER_TARGET_VIEW_DESC view{};
        view.Format = format;
        view.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
        device->CreateRenderTargetView(target, &view, rtv);
        const float w = float(desc.Width), h = float(desc.Height), scale = std::min(w / 1920, h / 1080), left = (w - 1920 * scale) / 2, top = (h - 1080 * scale) / 2;
        const D3D12_VIEWPORT port{0, 0, w, h, 0, 1};
        const D3D12_RECT all{0, 0, LONG(w), LONG(h)};
        const struct { float box[4]; int size[2]; int light; } to{{(left + at.x * scale) / w, (top + at.y * scale) / h, at.w * scale / w, at.h * scale / h}, {at.w, at.h}, int(light)};
        list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        list->RSSetViewports(1, &port);
        list->RSSetScissorRects(1, &all);
        list->SetGraphicsRootSignature(root.Get());
        list->SetGraphicsRootShaderResourceView(0, s.pixels->GetGPUVirtualAddress());
        list->SetGraphicsRoot32BitConstants(1, 7, &to, 0);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->DrawInstanced(6, 1, 0, 0);
        std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
        list->ResourceBarrier(1, &b);
        if (FAILED(list->Close())) { broken = true; return false; }
        ID3D12CommandList* one[]{list.Get()};
        queue->ExecuteCommandLists(1, one);
        s.fence = ++count;
        if (FAILED(queue->Signal(fence.Get(), count))) { broken = true; return false; }
        return true;
    }
    [[nodiscard]] bool failed() const noexcept { return broken; }
    // Before the device goes, or before the target is made anew: waits for what is still on its way.
    void release() {
        if (fence && event) (void)gpuWait(fence.Get(), count, event, 1000);
        if (event) CloseHandle(event);
        event = nullptr;
        for (auto& s : slots) s = {};
        list.Reset(); pipeline.Reset(); root.Reset(); heap.Reset(); fence.Reset(); device.Reset();
        count = 0;
        broken = false;
    }
    LobbyDraw() = default;
    ~LobbyDraw() { release(); }
    LobbyDraw(const LobbyDraw&) = delete;
    LobbyDraw& operator=(const LobbyDraw&) = delete;
private:
    static constexpr unsigned kSlots = 3;
    struct Slot { Ptr<ID3D12CommandAllocator> allocator; Ptr<ID3D12Resource> pixels; uint64_t fence{}; unsigned version{}; };
    std::array<Slot, kSlots> slots;
    Ptr<ID3D12Device> device;
    Ptr<ID3D12GraphicsCommandList> list;
    Ptr<ID3D12RootSignature> root;
    Ptr<ID3D12PipelineState> pipeline;
    Ptr<ID3D12DescriptorHeap> heap;
    Ptr<ID3D12Fence> fence;
    HANDLE event{};
    DXGI_FORMAT format{};
    UINT step{};
    unsigned slot{};
    uint64_t count{};
    bool broken{};
    static constexpr char shader[] = R"(
ByteAddressBuffer rgba : register(t0);
cbuffer Place : register(b0) { float4 box; int2 size; int light; };
struct V { float4 pos:SV_POSITION; float2 at:TEXCOORD0; };
V vs(uint i:SV_VertexID) {
    float2 v=float2(i==1 || i==2 || i==4,i==2 || i==4 || i==5);
    V o;
    o.pos=float4((box.xy+v*box.zw)*float2(2,-2)+float2(-1,1),0,1);
    o.at=v*size;
    return o;
}
float4 one(int2 p) {
    p=clamp(p,0,size-1);
    uint c=rgba.Load(4*(p.y*size.x+p.x));
    float4 f=float4(c&255,(c>>8)&255,(c>>16)&255,c>>24)/255.;
    return float4(f.rgb*f.a,f.a);
}
float4 ps(V i):SV_TARGET {
    float2 p=i.at-.5;
    int2 c=int2(floor(p));
    float2 f=p-c;
    float4 o=lerp(lerp(one(c),one(c+int2(1,0)),f.x),lerp(one(c+int2(0,1)),one(c+int2(1,1)),f.x),f.y);
    if(!light || o.a<=0) return o;
    float3 s=saturate(o.rgb/o.a);
    float3 l=lerp(s/12.92,pow((s+.055)/1.055,2.4),step(.04045,s))*200;   // nits
    if(light==1) {
        l=mul(float3x3(.6274,.3293,.0433,.0691,.9195,.0114,.0164,.0880,.8956),l);
        float3 y=pow(l/10000,.1593017578);
        l=pow((.8359375+18.8515625*y)/(1+18.6875*y),78.84375);
    } else l/=80;
    return float4(l*o.a,o.a);
}
)";
    [[nodiscard]] static DXGI_FORMAT viewed(DXGI_FORMAT f) {
        switch (f) {
        case DXGI_FORMAT_R10G10B10A2_TYPELESS: return DXGI_FORMAT_R10G10B10A2_UNORM;
        case DXGI_FORMAT_R8G8B8A8_TYPELESS: return DXGI_FORMAT_R8G8B8A8_UNORM;
        case DXGI_FORMAT_B8G8R8A8_TYPELESS: return DXGI_FORMAT_B8G8R8A8_UNORM;
        case DXGI_FORMAT_R16G16B16A16_TYPELESS: return DXGI_FORMAT_R16G16B16A16_FLOAT;
        default: return f;
        }
    }
    // The device of the queue, not of the picture: with ReShade the picture answers with ReShade's wrapper, whose lists are
    // not the game's queue's ("native device match: queue=1 buffer=0"). That took the device from the game.
    bool prepare(ID3D12CommandQueue* queue, DXGI_FORMAT raw, const Place& at) {
        Ptr<ID3D12Device> dev;
        if (FAILED(queue->GetDevice(IID_PPV_ARGS(&dev)))) return false;
        if (device && (device != dev || format != viewed(raw))) release();
        if (device) return true;
        device = dev;
        format = viewed(raw);
        D3D12_ROOT_PARAMETER param[2]{};
        param[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        param[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        param[1].Constants.Num32BitValues = 7;
        const D3D12_ROOT_SIGNATURE_DESC desc{2, param};
        Ptr<ID3DBlob> sig, vs, ps;
        if (FAILED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &sig, nullptr)) ||
            FAILED(dev->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), IID_PPV_ARGS(&root))) ||
            FAILED(D3DCompile(shader, sizeof(shader) - 1, nullptr, nullptr, nullptr, "vs", "vs_5_0", 0, 0, &vs, nullptr)) ||
            FAILED(D3DCompile(shader, sizeof(shader) - 1, nullptr, nullptr, nullptr, "ps", "ps_5_0", 0, 0, &ps, nullptr))) return false;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
        p.pRootSignature = root.Get();
        p.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        p.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        p.NumRenderTargets = 1;
        p.RTVFormats[0] = format;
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
        const D3D12_DESCRIPTOR_HEAP_DESC h{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, kSlots};
        if (FAILED(dev->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&pipeline))) || FAILED(dev->CreateDescriptorHeap(&h, IID_PPV_ARGS(&heap))) ||
            FAILED(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)))) return false;
        step = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        const D3D12_HEAP_PROPERTIES upload{D3D12_HEAP_TYPE_UPLOAD};
        D3D12_RESOURCE_DESC r{};
        r.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        r.Width = UINT64(at.w) * at.h * 4;
        r.Height = r.DepthOrArraySize = r.MipLevels = 1;
        r.SampleDesc.Count = 1;
        r.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        for (auto& s : slots)
            if (FAILED(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&s.allocator))) ||
                FAILED(dev->CreateCommittedResource(&upload, D3D12_HEAP_FLAG_NONE, &r, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&s.pixels)))) return false;
        return event && SUCCEEDED(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, slots[0].allocator.Get(), nullptr, IID_PPV_ARGS(&list))) && SUCCEEDED(list->Close());
    }
};
}  // namespace ac6::coopnative
