#pragma once
// The last ten seconds before the VR bug report's button is pressed (docs/pause_button.md): small pictures of both eyes
// and of the HUD panel in the GPU's own memory, written over again and again. Nothing reaches the CPU or the disk until
// the player presses the button. The pictures after the press go through the same places on their way to the files.
// Off as long as nobody asks for it (AC6VR_REPORT_RING, addon.cpp): then the places are made for a report and given back after it.
//
// Weight: 40 eye pictures of 1.12 million pixels at most and 4 of the panel, 188 MB, and a strip of the source at a time
// instead of a copy of it. Two pairs a second. The Present thread never waits: a picture that finds the GPU behind, or its
// place not yet written to the disk, is left out.
#include "hmd_record.hpp"
#include <d3dcompiler.h>
#include <cmath>
#include <deque>
#include <utility>

namespace ac6::report {
using hmdrecord::Shot;

// Which pictures, and when. Milliseconds of any steady clock.
class Beat {
    uint64_t pairAt{}, panelAt{}, eyesAt{};
    int64_t pairTime{};
public:
    static constexpr uint64_t kPairMs = 500, kPairAfterMs = 1000, kPanelMs = 2500;
    // `after`: the button has been pressed. The right eye follows its own left one only.
    [[nodiscard]] bool want(Shot shot, uint64_t now, int64_t time, bool after) noexcept {
        if (!now || time <= 0) return false;
        if (shot == Shot::left) {
            eyesAt = now;
            if (pairAt && now - pairAt < (after ? kPairAfterMs : kPairMs)) return false;
            pairAt = now;
            pairTime = time;
            return true;
        }
        if (shot == Shot::right) return std::exchange(pairTime, 0) == time;
        // The flat screen counts while there are no eyes.
        if ((shot == Shot::menu && eyesAt && now - eyesAt < 1000) || (panelAt && now - panelAt < kPanelMs)) return false;
        panelAt = now;
        return true;
    }
    void again() noexcept { *this = {}; }
};

class Ring {
    template <class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    static constexpr DXGI_FORMAT kFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    static constexpr UINT kRows = 128, kFlights = 4;  // of the small picture, drawn from one strip of the source
public:
    static constexpr int kPairs = 20, kPanels = 4, kAll = kPairs * 2 + kPanels;
    static constexpr double kEyePixels = 1.12e6, kPanelPixels = .53e6;
    static constexpr uint64_t kKeepMs = 10500;
private:
    struct Place {
        Ptr<ID3D12Resource> texture;
        uint64_t at{};
        int64_t time{};
        Shot shot{};
        bool held{}, queued{};
        char name[32]{};
    };
    std::array<Place, kAll> places;
    std::deque<int> queue;  // on the way to the disk, first come first served
    struct Flight { Ptr<ID3D12CommandAllocator> allocator; Ptr<ID3D12GraphicsCommandList> list; uint64_t ticket{}; };
    std::array<Flight, kFlights> flights;
    struct Strip { Ptr<ID3D12Resource> texture; DXGI_FORMAT format{}; UINT width{}, height{}; bool fresh{}; };
    std::array<Strip, 2> strips;  // eyes, panel
    Ptr<ID3D12Device> device;
    Ptr<ID3D12RootSignature> root;
    Ptr<ID3D12PipelineState> pipeline;
    Ptr<ID3D12DescriptorHeap> srvs, rtvs;
    Ptr<ID3D12Fence> fence;
    UINT srvStride{};
    uint64_t ticket{}, memory{};
    Beat beat;
    int pair{kPairs - 1}, panel{kPanels - 1};
    unsigned eyesAfter{}, hudAfter{}, menuAfter{};
    int64_t lastTime{};
    bool broken{};
    static constexpr char shader[] = R"(
Texture2D picture : register(t0);
SamplerState smooth : register(s0);
cbuffer Place : register(b0) { float2 by; float first; float encoded; float2 inverse; };
float4 vs(uint i:SV_VertexID) : SV_POSITION { return float4(i==1?3:-1,i==2?-3:1,0,1); }
float3 one(float2 at) {
    float3 c=saturate(picture.SampleLevel(smooth,at*inverse,0).rgb);
    return encoded>0 ? lerp(c/12.92,pow((c+.055)/1.055,2.4),step(.04045,c)) : c;
}
float4 ps(float4 p:SV_POSITION) : SV_TARGET {
    float2 at=p.xy*by-float2(0,first),q=by*.25;
    return float4((one(at-q)+one(at+q)+one(at+float2(q.x,-q.y))+one(at+float2(-q.x,q.y)))/4,1);
}
)";
    static DXGI_FORMAT typed(DXGI_FORMAT f) {
        switch (f) {
        case DXGI_FORMAT_R10G10B10A2_TYPELESS: return DXGI_FORMAT_R10G10B10A2_UNORM;
        case DXGI_FORMAT_R8G8B8A8_TYPELESS: return DXGI_FORMAT_R8G8B8A8_UNORM;
        case DXGI_FORMAT_B8G8R8A8_TYPELESS: return DXGI_FORMAT_B8G8R8A8_UNORM;
        case DXGI_FORMAT_R16G16B16A16_TYPELESS: return DXGI_FORMAT_R16G16B16A16_FLOAT;
        default: return f;
        }
    }
    bool prepare(ID3D12CommandQueue* q) {
        if (broken || pipeline) return !broken;
        broken = true;
        if (FAILED(q->GetDevice(IID_PPV_ARGS(&device)))) return false;
        const D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1};
        D3D12_ROOT_PARAMETER param[2]{};
        param[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        param[0].DescriptorTable = {1, &range};
        param[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        param[1].Constants.Num32BitValues = 6;
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        const D3D12_ROOT_SIGNATURE_DESC desc{2, param, 1, &sampler};
        Ptr<ID3DBlob> sig, vs, ps;
        if (FAILED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &sig, nullptr)) ||
            FAILED(device->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), IID_PPV_ARGS(&root))) ||
            FAILED(D3DCompile(shader, sizeof(shader) - 1, nullptr, nullptr, nullptr, "vs", "vs_5_0", 0, 0, &vs, nullptr)) ||
            FAILED(D3DCompile(shader, sizeof(shader) - 1, nullptr, nullptr, nullptr, "ps", "ps_5_0", 0, 0, &ps, nullptr))) return false;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
        p.pRootSignature = root.Get();
        p.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        p.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        p.NumRenderTargets = 1;
        p.RTVFormats[0] = kFormat;
        p.SampleDesc.Count = 1;
        p.SampleMask = UINT_MAX;
        p.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        p.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        p.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        p.RasterizerState.DepthClipEnable = TRUE;
        p.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        const D3D12_DESCRIPTOR_HEAP_DESC views{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, UINT(strips.size()), D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
        const D3D12_DESCRIPTOR_HEAP_DESC targets{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1};
        srvStride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        broken = FAILED(device->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&pipeline))) || FAILED(device->CreateDescriptorHeap(&views, IID_PPV_ARGS(&srvs))) ||
                 FAILED(device->CreateDescriptorHeap(&targets, IID_PPV_ARGS(&rtvs))) || FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
        for (auto& f : flights)
            broken = broken || FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&f.allocator))) ||
                     FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, f.allocator.Get(), nullptr, IID_PPV_ARGS(&f.list))) || FAILED(f.list->Close());
        return !broken;
    }
    Ptr<ID3D12Resource> texture(DXGI_FORMAT format, UINT w, UINT h, D3D12_RESOURCE_FLAGS flags) {
        const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        d.Width = w;
        d.Height = h;
        d.Format = format;
        d.DepthOrArraySize = d.MipLevels = 1;
        d.SampleDesc.Count = 1;
        d.Flags = flags;
        Ptr<ID3D12Resource> out;
        if (SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&out))))
            memory += device->GetResourceAllocationInfo(0, 1, &d).SizeInBytes;
        return out;
    }
    [[nodiscard]] bool idle() const { return !fence || fence->GetCompletedValue() >= ticket; }
    bool shrink(ID3D12CommandQueue* q, ID3D12Resource* src, D3D12_RESOURCE_STATES state, Place& to, bool flat) {
        const auto from = src->GetDesc();
        const UINT sw = UINT(from.Width), sh = from.Height;
        if (from.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || from.SampleDesc.Count != 1 || sw < 64 || sh < 64) return false;
        // Half the size, or as much smaller as the memory asks for.
        const double by = std::max(2., std::sqrt(double(sw) * sh / (flat ? kPanelPixels : kEyePixels)));
        const UINT w = UINT(sw / by), h = UINT(sh / by);
        if (!to.texture && !(to.texture = texture(kFormat, w, h, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET))) { broken = true; return false; }
        const auto size = to.texture->GetDesc();
        if (size.Width != w || size.Height != h) {  // another size of the source: rare, and not while the GPU has the old one
            if (!idle()) return false;
            memory -= std::min(memory, device->GetResourceAllocationInfo(0, 1, &size).SizeInBytes);
            to.texture.Reset();
            return false;
        }
        auto& s = strips[flat];
        const auto format = typed(from.Format);
        const float step[2]{float(sw) / float(w), float(sh) / float(h)};
        const UINT need = UINT(std::ceil(kRows * step[1])) + 6;
        if (!s.texture || s.format != format || s.width != sw || s.height < need) {
            if (s.texture && !idle()) return false;
            if (s.texture) {
                const auto old = s.texture->GetDesc();
                memory -= std::min(memory, device->GetResourceAllocationInfo(0, 1, &old).SizeInBytes);
            }
            s = {texture(format, sw, need, D3D12_RESOURCE_FLAG_NONE), format, sw, need, true};
            if (!s.texture) { broken = true; return false; }
            D3D12_SHADER_RESOURCE_VIEW_DESC v{};
            v.Format = format;
            v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            v.Texture2D.MipLevels = 1;
            auto at = srvs->GetCPUDescriptorHandleForHeapStart();
            at.ptr += SIZE_T(flat) * srvStride;
            device->CreateShaderResourceView(s.texture.Get(), &v, at);
        }
        Flight* f = nullptr;
        for (auto& each : flights) if (fence->GetCompletedValue() >= each.ticket) f = &each;
        if (!f || FAILED(f->allocator->Reset()) || FAILED(f->list->Reset(f->allocator.Get(), pipeline.Get()))) return false;
        auto* l = f->list.Get();
        const auto turn = [l](ID3D12Resource* r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) {
            if (a == b) return;
            D3D12_RESOURCE_BARRIER b1{};
            b1.Transition = {r, 0, a, b};
            l->ResourceBarrier(1, &b1);
        };
        constexpr auto read = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, copy = D3D12_RESOURCE_STATE_COPY_DEST;
        const auto rtv = rtvs->GetCPUDescriptorHandleForHeapStart();
        device->CreateRenderTargetView(to.texture.Get(), nullptr, rtv);
        turn(src, state, D3D12_RESOURCE_STATE_COPY_SOURCE);
        turn(to.texture.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_RENDER_TARGET);
        ID3D12DescriptorHeap* heaps[]{srvs.Get()};
        l->SetDescriptorHeaps(1, heaps);
        l->SetGraphicsRootSignature(root.Get());
        auto view = srvs->GetGPUDescriptorHandleForHeapStart();
        view.ptr += UINT64(flat) * srvStride;
        l->SetGraphicsRootDescriptorTable(0, view);
        l->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        l->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        const D3D12_VIEWPORT all{0, 0, float(w), float(h), 0, 1};
        l->RSSetViewports(1, &all);
        for (UINT y = 0; y < h; y += kRows) {
            const UINT end = std::min(h, y + kRows);
            const int top = std::max(0, int(std::floor(y * step[1])) - 2);
            const UINT below = std::min(sh, UINT(std::ceil(end * step[1])) + 2);
            D3D12_TEXTURE_COPY_LOCATION into{}, of{};
            into.pResource = s.texture.Get();
            into.Type = of.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            of.pResource = src;
            const D3D12_BOX box{0, UINT(top), 0, sw, below, 1};
            turn(s.texture.Get(), std::exchange(s.fresh, false) ? D3D12_RESOURCE_STATE_COMMON : read, copy);
            l->CopyTextureRegion(&into, 0, 0, 0, &of, &box);
            turn(s.texture.Get(), copy, read);
            const D3D12_RECT part{0, LONG(y), LONG(w), LONG(end)};
            const float place[6]{step[0], step[1], float(top), ervr::Dx12Blitter::StorageIsGammaEncoded(from.Format) ? 1.f : 0.f, 1.f / float(sw), 1.f / float(s.height)};
            l->RSSetScissorRects(1, &part);
            l->SetGraphicsRoot32BitConstants(1, 6, place, 0);
            l->DrawInstanced(3, 1, 0, 0);
        }
        turn(to.texture.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COMMON);
        turn(src, D3D12_RESOURCE_STATE_COPY_SOURCE, state);
        if (FAILED(l->Close())) { broken = true; return false; }
        ID3D12CommandList* job[]{l};
        q->ExecuteCommandLists(1, job);
        f->ticket = ++ticket;
        if (FAILED(q->Signal(fence.Get(), ticket))) broken = true;
        return !broken;
    }
    void enqueue(int i) { places[size_t(i)].queued = true; queue.push_back(i); }
public:
    enum class Mode : uint8_t { rest, roll, after };  // the pause; play; the button has been pressed
    Mode mode{Mode::rest};
    unsigned taken{}, left{};
    // Present thread, after a picture is drawn and before the runtime gets it back.
    void see(ID3D12CommandQueue* q, ID3D12Resource* src, D3D12_RESOURCE_STATES state, Shot shot, uint64_t now, int64_t time) noexcept {
        if (mode == Mode::rest || broken || !q || !src || !beat.want(shot, now, time, mode == Mode::after)) return;
        try {
            const bool flat = shot == Shot::hud || shot == Shot::menu;
            if (shot == Shot::left) pair = (pair + 1) % kPairs;
            if (flat) panel = (panel + 1) % kPanels;
            const int index = flat ? kPairs * 2 + panel : pair * 2 + (shot == Shot::right);
            auto& p = places[size_t(index)];
            if (p.queued || !prepare(q)) { ++left; return; }
            p.held = false;
            if (!shrink(q, src, state, p, flat)) { ++left; return; }
            p.at = now;
            p.time = time;
            p.shot = shot;
            p.held = true;
            ++taken;
            if (mode != Mode::after) return;
            if (!flat && std::exchange(lastTime, time) != time) ++eyesAfter;
            std::snprintf(p.name, sizeof p.name, shot == Shot::hud ? "hud-%04u.jpg" : shot == Shot::menu ? "menu-%04u.jpg" : shot == Shot::left ? "eye-%04u-L.jpg" : "eye-%04u-R.jpg",
                          shot == Shot::hud ? ++hudAfter : shot == Shot::menu ? ++menuAfter : eyesAfter);
            enqueue(index);
        } catch (...) { broken = true; }
    }
    // The button: what is held goes to the disk, oldest first.
    unsigned press() {
        std::vector<int> held;
        uint64_t last = 0;
        for (int i = 0; i < kAll; ++i) if (places[size_t(i)].held && !places[size_t(i)].queued) held.push_back(i), last = std::max(last, places[size_t(i)].at);
        std::erase_if(held, [&](int i) { return last - places[size_t(i)].at > kKeepMs; });
        std::sort(held.begin(), held.end(), [&](int a, int b) { return places[size_t(a)].at != places[size_t(b)].at ? places[size_t(a)].at < places[size_t(b)].at : a < b; });
        unsigned eyes = 0, flat = 0;
        int64_t time = 0;
        for (const int i : held) {
            auto& p = places[size_t(i)];
            const bool eye = p.shot == Shot::left || p.shot == Shot::right;
            if (eye && std::exchange(time, p.time) != p.time) ++eyes;
            std::snprintf(p.name, sizeof p.name, p.shot == Shot::hud ? "before-hud-%02u.jpg" : p.shot == Shot::menu ? "before-menu-%02u.jpg" : p.shot == Shot::left ? "before-%02u-L.jpg" : "before-%02u-R.jpg", eye ? eyes : ++flat);
            enqueue(i);
        }
        eyesAfter = hudAfter = menuAfter = 0;
        lastTime = 0;
        beat.again();
        return unsigned(held.size());
    }
    // Once a frame: one picture more on its way to the disk.
    void hand(hmdrecord::Recorder& to, ID3D12CommandQueue* q) noexcept {
        if (queue.empty()) return;
        auto& p = places[size_t(queue.front())];
        if (!to.active()) forget();
        else if (to.keep(q, p.texture.Get(), p.name, p.at, p.time)) {
            queue.pop_front();
            p.queued = p.held = false;
        }
    }
    [[nodiscard]] bool empty() const noexcept { return queue.empty(); }
    void forget() noexcept {
        for (const int i : queue) places[size_t(i)].queued = places[size_t(i)].held = false;
        queue.clear();
    }
    [[nodiscard]] uint64_t bytes() const noexcept { return memory; }
    [[nodiscard]] bool failed() const noexcept { return broken; }
    // A report is finished and the ring does not roll: the GPU has its memory again. Not while it still works on a picture.
    void release() noexcept {
        if (broken || !queue.empty() || !idle()) return;
        const auto t = taken, l = left;
        *this = Ring{};
        taken = t;
        left = l;
    }
    // Device teardown: waits for the GPU at most a second.
    void close() noexcept {
        for (int i = 0; i < 100 && !idle() && fence->GetCompletedValue() != UINT64_MAX; ++i) Sleep(10);
        if (idle()) *this = Ring{};
        else for (auto& p : places) (void)p.texture.Detach();
        broken = true;
    }
};

// The state lines of the same ten seconds.
class Rows {
    std::deque<std::pair<uint64_t, std::string>> last;
public:
    void push(uint64_t now, std::string line) {
        last.emplace_back(now, std::move(line));
        while (last.size() > 110) last.pop_front();
    }
    void give(hmdrecord::Recorder& to) {
        for (const auto& [now, line] : last) to.row(now, line);
        last.clear();
    }
};
}  // namespace ac6::report
