#pragma once
// Text, bars and pictures over the HUD panel, after everything else in it: what the pages of this MOD in the pause menu are drawn
// with (pause_menu_layer.hpp). The panel is premultiplied linear colour with alpha.
//
// A page is a list of quads in the 1920x1080 of the game's menus. Text is coverage, one strip for each text, kept in one buffer in
// system memory; a picture is kept there as it is. All that takes time - the shader, the letters (GDI into memory, no window),
// reading a picture - is done on a thread of its own: Present only writes the quads. Video memory is taken for pictures alone,
// with the first one.
#include "ac6_blit.h"
#include <Windows.h>
#include <d3dcompiler.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <vector>

#pragma comment(lib, "windowscodecs.lib")

namespace ac6::canvas {
struct Rgba { uint8_t r, g, b, a = 255; };  // straight alpha, sRGB
struct Box { float x, y, w, h; };
enum class Kind : uint32_t { fill, text, picture, disc, ring, left, right, frame, under };     // under: a fill behind what is there already. These come first
struct Quad {
    Box box;
    Rgba from, to;       // across from the left edge to the right
    Kind kind{};
    uint32_t at{};       // byte offset of the text or the picture
    uint32_t wide{}, high{};
    uint32_t unused[2]{};
};
static_assert(sizeof(Quad) == 48);

struct Strip {  // one text, or one picture
    std::atomic<bool> ready{};
    uint32_t at{}, wide{}, high{};  // wide 0: it could not be made
    float scale{1};                 // its pixels in one of the menu's
    bool sent{};                    // Present thread: a picture that is on its way to the GPU
};
struct Style { int size, weight; bool japanese; auto operator<=>(const Style&) const = default; };

// Letters as coverage, 0..255, three times finer than wanted and averaged.
inline bool letters(std::wstring_view text, Style style, float scale, std::vector<uint8_t>& out, uint32_t& wide, uint32_t& high) {
    constexpr int fine = 3;
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return false;
    const auto font = CreateFontW(-int(std::lround(style.size * scale * fine)), 0, 0, 0, style.weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                  CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, style.japanese ? L"Yu Gothic UI" : L"Segoe UI");
    const auto prior = SelectObject(dc, font);
    SIZE dim{};
    bool ok = font && GetTextExtentPoint32W(dc, text.data(), int(text.size()), &dim) && dim.cx > 0 && dim.cx < 1920 * 2 * fine;
    wide = uint32_t(dim.cx / fine + 3);
    high = uint32_t(dim.cy / fine + 1);
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), LONG(wide * fine), -LONG(high * fine), 1, 32, BI_RGB};
    void* bits = nullptr;
    const auto bmp = ok ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
    const auto old = bmp ? SelectObject(dc, bmp) : nullptr;
    ok = old && bits && PatBlt(dc, 0, 0, int(wide) * fine, int(high) * fine, BLACKNESS) && SetTextColor(dc, RGB(255, 255, 255)) != CLR_INVALID &&
         SetBkMode(dc, TRANSPARENT) && TextOutW(dc, fine, 0, text.data(), int(text.size())) && GdiFlush();
    if (ok) {
        out.assign(size_t(wide) * high, 0);
        const auto* from = static_cast<const uint8_t*>(bits);
        const size_t row = size_t(wide) * fine * 4;
        for (uint32_t y = 0; y < high; ++y)
            for (uint32_t x = 0; x < wide; ++x) {
                unsigned sum = 0;
                for (int j = 0; j < fine; ++j)
                    for (int k = 0; k < fine; ++k) sum += from[(size_t(y) * fine + j) * row + (size_t(x) * fine + k) * 4 + 1];
                out[size_t(y) * wide + x] = uint8_t(sum / (fine * fine));
            }
    }
    if (old) SelectObject(dc, old);
    if (bmp) DeleteObject(bmp);
    SelectObject(dc, prior);
    if (font) DeleteObject(font);
    DeleteDC(dc);
    return ok;
}
// A picture as RGBA: <folder><name>.jpg, or without a folder the resource of that name in the module this code is in. The thread has COM.
// offline/guide/ for offline/addons/AC6VR.addon64. The pictures are files of their own, not a part of this GPL program: they show bought
// models, which have other terms (docs/release_licenses.md 3-4).
inline std::wstring beside() {
    HMODULE self{};
    static const char here{};
    wchar_t at[1024]{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&here), &self)) return {};
    const auto n = GetModuleFileNameW(self, at, 1024);
    std::wstring path(at, n < 1024 ? n : 0);
    for (int up = 0; up < 2; ++up) path.resize(path.find_last_of(L"\\/") == path.npos ? 0 : path.find_last_of(L"\\/"));
    return path + L"\\guide\\";
}
inline bool picture(const std::wstring& name, const std::wstring& folder, std::vector<uint8_t>& out, uint32_t& wide, uint32_t& high) {
    Microsoft::WRL::ComPtr<IWICImagingFactory> factory;
    Microsoft::WRL::ComPtr<IWICBitmapDecoder> decoder;
    Microsoft::WRL::ComPtr<IWICBitmapFrameDecode> frame;
    Microsoft::WRL::ComPtr<IWICFormatConverter> plain;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) return false;
    const auto file = (folder.empty() ? beside() : folder) + name + L".jpg";
    if (FAILED(factory->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) ||
        FAILED(factory->CreateFormatConverter(&plain)) ||
        FAILED(plain->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
        FAILED(plain->GetSize(&wide, &high)) || !wide || !high || wide > 4096 || high > 4096) return false;
    out.resize(size_t(wide) * high * 4);
    return SUCCEEDED(plain->CopyPixels(nullptr, wide * 4, UINT(out.size()), out.data()));
}

class Canvas {
    template <class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    static constexpr UINT slots = 3, kQuads = 256;
    static constexpr uint32_t kPictures = 36u << 20;
    struct Store {  // upload memory that is filled once from the front
        Ptr<ID3D12Resource> buffer;
        uint8_t* to{};
        uint32_t used{}, size{};
        bool make(ID3D12Device* dev, uint32_t bytes) {
            D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_UPLOAD};
            D3D12_RESOURCE_DESC r{};
            r.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            r.Width = bytes;
            r.Height = r.DepthOrArraySize = r.MipLevels = 1;
            r.SampleDesc.Count = 1;
            r.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            const D3D12_RANGE none{};
            size = bytes;
            return SUCCEEDED(dev->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &r, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&buffer))) &&
                   SUCCEEDED(buffer->Map(0, &none, reinterpret_cast<void**>(&to)));
        }
        bool put(const std::vector<uint8_t>& data, Strip& s) {      // false: no room
            const uint32_t n = uint32_t(data.size() + 3) & ~3u;
            if (!to || data.empty() || n > size - used) { s.wide = 0; return false; }
            std::memcpy(to + used, data.data(), data.size());
            s.at = used;
            used += n;
            return true;
        }
    };
    struct Shared {
        Ptr<ID3D12Device> device;
        DXGI_FORMAT format{};
        uint32_t room{};                 // for the letters
        Ptr<ID3D12RootSignature> root;
        Ptr<ID3D12PipelineState> pipeline, below;
        Store quads, text, pictures;
        Ptr<ID3D12Resource> onGpu;      // the pictures, where the GPU reads them
        std::atomic<bool> drawable{}, stop{};
        std::atomic<uint32_t> lost{};    // texts without room
        std::mutex lock;
        std::condition_variable wake;
        std::deque<std::function<void()>> work;
        std::map<std::tuple<std::wstring, Style, int>, Strip> strips;  // Present thread; a job has the address of its own
        std::map<std::wstring, Strip> files;
    };
    std::shared_ptr<Shared> all;
    const uint32_t room;
    std::vector<Quad> list;
    decltype(ervr::BlitParams::overlay) before{};
    void* context{};
    float width{}, height{};
    bool asIs{};  // the target takes sRGB values as they are
    struct Window {  // for paint(): a list of its own
        struct Slot { Ptr<ID3D12CommandAllocator> allocator; UINT64 done{}; };
        std::array<Slot, slots> slot;
        Ptr<ID3D12GraphicsCommandList> list;
        Ptr<ID3D12DescriptorHeap> rtv;
        Ptr<ID3D12Fence> fence;
        UINT64 ticket{};
        UINT next{};
        bool failed{};
    } window;
    static constexpr char shader[] = R"(
ByteAddressBuffer quads : register(t0);
ByteAddressBuffer text : register(t1);
ByteAddressBuffer pictures : register(t2);
cbuffer Place : register(b0) { float2 grow, move; float dots; uint asIs; };
struct V { float4 pos:SV_POSITION; float2 at:TEXCOORD0; nointerpolation float2 box:TEXCOORD1; nointerpolation uint q:TEXCOORD2; };
V vs(uint i:SV_VertexID,uint n:SV_InstanceID) {
    float2 v=float2(i==1 || i==2 || i==4,i==2 || i==4 || i==5);
    float4 b=asfloat(quads.Load4(n*48));
    V o;
    o.pos=float4((b.xy+v*b.zw)*grow+move,0,1);
    o.at=v; o.box=b.zw; o.q=n*48;
    return o;
}
float4 colour(uint c) { return float4(c&255,(c>>8)&255,(c>>16)&255,c>>24)/255.; }
float3 light(float3 c) { return lerp(c/12.92,pow((c+.055)/1.055,2.4),step(.04045,c)); }
float cover(uint at,int2 p,int2 size) {
    p=clamp(p,0,size-1);
    uint b=at+uint(p.y*size.x+p.x);
    return ((text.Load(b&~3u)>>(8*(b&3)))&255)/255.;
}
float4 dot4(uint at,int2 p,int2 size) { p=clamp(p,0,size-1); return colour(pictures.Load(at+4*uint(p.y*size.x+p.x))); }
float edge(float d) { return saturate(.5-d*dots); }
float4 ps(V i):SV_TARGET {
    uint4 k=quads.Load4(i.q+16);
    uint2 h=quads.Load2(i.q+32);
    float4 c=lerp(colour(k.x),colour(k.y),i.at.x);
    int2 size=int2(h);
    float2 p=i.at*size-.5,f=frac(p),m=(i.at-.5)*i.box;
    int2 a=int2(floor(p));
    float r=min(i.box.x,i.box.y)*.5;
    switch(k.z) {
    case 1: c.a*=lerp(lerp(cover(k.w,a,size),cover(k.w,a+int2(1,0),size),f.x),lerp(cover(k.w,a+int2(0,1),size),cover(k.w,a+int2(1,1),size),f.x),f.y); break;
    case 2: c*=lerp(lerp(dot4(k.w,a,size),dot4(k.w,a+int2(1,0),size),f.x),lerp(dot4(k.w,a+int2(0,1),size),dot4(k.w,a+int2(1,1),size),f.x),f.y); break;
    case 3: c.a*=edge(length(m)-r+.5); break;
    case 4: c.a*=edge(abs(length(m)-r+1.5)-1); break;
    case 5: case 6: { float x=k.z==5?-m.x:m.x; c.a*=edge((abs(m.y)*2+x-r)*.4472); break; }
    case 7: { float2 d=i.box*.5-abs(m); c.a*=edge(min(d.x,d.y)-float(h.x)); break; }
    }
    return float4((asIs?c.rgb:light(c.rgb))*c.a,c.a);
}
)";
    static void build(Shared& s) {
        D3D12_ROOT_PARAMETER param[4]{};
        for (UINT i = 0; i < 3; ++i) {
            param[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
            param[i].Descriptor.ShaderRegister = i;
        }
        param[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        param[3].Constants.Num32BitValues = 6;
        D3D12_ROOT_SIGNATURE_DESC desc{4, param};
        Ptr<ID3DBlob> sig, vs, ps;
        if (FAILED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &sig, nullptr)) ||
            FAILED(s.device->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), IID_PPV_ARGS(&s.root))) ||
            FAILED(D3DCompile(shader, sizeof(shader) - 1, nullptr, nullptr, nullptr, "vs", "vs_5_0", 0, 0, &vs, nullptr)) ||
            FAILED(D3DCompile(shader, sizeof(shader) - 1, nullptr, nullptr, nullptr, "ps", "ps_5_0", 0, 0, &ps, nullptr)) ||
            !s.quads.make(s.device.Get(), slots * kQuads * sizeof(Quad)) || !s.text.make(s.device.Get(), s.room)) return;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
        p.pRootSignature = s.root.Get();
        p.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        p.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        p.NumRenderTargets = 1;
        p.RTVFormats[0] = s.format;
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
        s.drawable = SUCCEEDED(s.device->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&s.pipeline)));
        b.SrcBlend = b.SrcBlendAlpha = D3D12_BLEND_INV_DEST_ALPHA;
        b.DestBlend = b.DestBlendAlpha = D3D12_BLEND_ONE;
        s.drawable = s.drawable && SUCCEEDED(s.device->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&s.below)));
    }
    static void run(std::shared_ptr<Shared> s) {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        build(*s);
        for (;;) {
            std::function<void()> next;
            {
                std::unique_lock hold(s->lock);
                s->wake.wait(hold, [&] { return s->stop || !s->work.empty(); });
                if (s->stop) break;
                next = std::move(s->work.front());
                s->work.pop_front();
            }
            next();
        }
        if (com) CoUninitialize();
    }
    void ask(std::function<void()> job) {
        { std::lock_guard hold(all->lock); all->work.push_back(std::move(job)); }
        all->wake.notify_one();
    }
    void draw(ID3D12GraphicsCommandList* to, D3D12_CPU_DESCRIPTOR_HANDLE rtv, int slot) {
        if (slot < 0 || slot >= int(slots) || list.empty()) return;
        // The blitter has waited for this slot of its ring already.
        const auto n = UINT(std::min<size_t>(list.size(), kQuads));
        const UINT64 at = UINT64(slot) * kQuads * sizeof(Quad);
        std::memcpy(all->quads.to + at, list.data(), n * sizeof(Quad));
        const float grow = std::min(width / 1920, height / 1080);  // the menus stay in the middle of a window that is not 16:9
        const D3D12_VIEWPORT view{0, 0, width, height, 0, 1};
        const D3D12_RECT whole{0, 0, LONG(width), LONG(height)};
        const float place[5]{2 * grow / width, -2 * grow / height, -1920 * grow / width, 1080 * grow / height, grow};
        send(to);
        const auto pictures = all->onGpu ? all->onGpu.Get() : all->text.buffer.Get();
        to->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        to->RSSetViewports(1, &view);
        to->RSSetScissorRects(1, &whole);
        to->SetGraphicsRootSignature(all->root.Get());
        to->SetPipelineState(all->pipeline.Get());
        to->SetGraphicsRootShaderResourceView(0, all->quads.buffer->GetGPUVirtualAddress() + at);
        to->SetGraphicsRootShaderResourceView(1, all->text.buffer->GetGPUVirtualAddress());
        to->SetGraphicsRootShaderResourceView(2, pictures->GetGPUVirtualAddress());
        to->SetGraphicsRoot32BitConstants(3, 5, place, 0);
        to->SetGraphicsRoot32BitConstant(3, asIs, 5);
        to->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        UINT behind = 0;
        while (behind < n && list[behind].kind == Kind::under) ++behind;
        if (behind) {
            to->SetPipelineState(all->below.Get());
            to->DrawInstanced(6, behind, 0, 0);
            to->SetPipelineState(all->pipeline.Get());
            to->SetGraphicsRootShaderResourceView(0, all->quads.buffer->GetGPUVirtualAddress() + at + behind * sizeof(Quad));
        }
        if (n > behind) to->DrawInstanced(6, n - behind, 0, 0);
    }
    [[nodiscard]] bool waited(UINT64 ticket) {
        const HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        const bool ok = event && SUCCEEDED(window.fence->SetEventOnCompletion(ticket, event)) && WaitForSingleObject(event, 500) == WAIT_OBJECT_0;
        if (event) CloseHandle(event);
        return ok;
    }
    std::vector<const Strip*> fresh;  // pictures to copy with the next draw
    void send(ID3D12GraphicsCommandList* to) {
        if (fresh.empty()) return;
        if (!all->onGpu) {
            D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
            auto r = all->pictures.buffer->GetDesc();
            if (FAILED(all->device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &r, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&all->onGpu)))) return;
        }
        // A buffer goes back to COMMON after every list.
        for (const auto* s : fresh) to->CopyBufferRegion(all->onGpu.Get(), s->at, all->pictures.buffer.Get(), s->at, UINT64(s->wide) * s->high * 4);
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition = {all->onGpu.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
        to->ResourceBarrier(1, &b);
        fresh.clear();
    }
public:
    // `letters`: bytes for all texts that are ever asked for, in the memory of the PC. What does not fit is not drawn and counts in textLost().
    explicit Canvas(uint32_t letters = 8u << 20) : room(letters) {}
    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;
    ~Canvas() { release(); }
    // Asks for everything that this device needs. True once it can draw.
    [[nodiscard]] bool ready(ID3D12Device* dev, DXGI_FORMAT format) {
        if (!dev) return false;
        if (all && (all->device.Get() != dev || all->format != format)) release();
        if (!all) {
            all = std::make_shared<Shared>();
            all->device = dev;
            all->format = format;
            all->room = room;
            try { std::thread(run, all).detach(); } catch (...) { return false; }
        }
        return all->drawable;
    }
    // After ready(). nullptr: asked for, and not there yet.
    [[nodiscard]] const Strip* text(std::wstring_view what, Style style, float panelHeight) {
        const float scale = std::clamp(panelHeight / 1080, 1.f, 1.5f);
        const std::tuple key{std::wstring(what), style, int(scale * 100)};
        auto [it, first] = all->strips.try_emplace(key);
        auto& s = it->second;
        if (first) {
            s.scale = scale;
            ask([shared = all, &s, what = std::wstring(what), style] {
                std::vector<uint8_t> data;
                if (!letters(what, style, s.scale, data, s.wide, s.high)) s.wide = 0;
                else if (!shared->text.put(data, s)) ++shared->lost;
                s.ready.store(true, std::memory_order_release);
            });
        }
        return s.ready.load(std::memory_order_acquire) ? &s : nullptr;
    }
    [[nodiscard]] const Strip* picture(const std::wstring& name, const std::wstring& folder) {
        auto [it, first] = all->files.try_emplace(name);
        auto& s = it->second;
        if (first) ask([shared = all, &s, name, folder] {
            std::vector<uint8_t> data;
            if ((shared->pictures.buffer || shared->pictures.make(shared->device.Get(), kPictures)) && canvas::picture(name, folder, data, s.wide, s.high)) shared->pictures.put(data, s);
            else s.wide = 0;
            s.ready.store(true, std::memory_order_release);
        });
        if (!s.ready.load(std::memory_order_acquire)) return nullptr;
        if (s.wide && !s.sent) s.sent = true, fresh.push_back(&s);
        return &s;
    }
    // After ready(). `quads` is copied.
    void bind(ervr::BlitParams& bp, unsigned w, unsigned h, const std::vector<Quad>& quads) {
        list = quads;
        width = float(w);
        height = float(h);
        asIs = false;
        before = bp.overlay;
        context = bp.context;
        bp.context = this;
        bp.overlay = [](void* self, ID3D12GraphicsCommandList* to, D3D12_CPU_DESCRIPTOR_HANDLE rtv, int slot) {
            auto& c = *static_cast<Canvas*>(self);
            if (c.before) c.before(c.context, to, rtv, slot);
            c.draw(to, rtv, slot);
        };
    }
    // After ready() with the format of `target`: over a picture that is finished, on its own list. The window of the game, where
    // no panel goes through a blitter. Its values are sRGB. One Canvas is used either with bind() or with this.
    bool paint(ID3D12CommandQueue* queue, ID3D12Resource* target, D3D12_RESOURCE_STATES state, const std::vector<Quad>& quads) {
        auto& k = window;
        auto* const dev = all->device.Get();
        if (k.failed || quads.empty()) return false;
        if (!k.list) {
            D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, slots};
            k.failed = FAILED(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&k.fence))) || FAILED(dev->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&k.rtv)));
            for (auto& s : k.slot) k.failed = k.failed || FAILED(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&s.allocator)));
            k.failed = k.failed || FAILED(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, k.slot[0].allocator.Get(), nullptr, IID_PPV_ARGS(&k.list))) || FAILED(k.list->Close());
            if (k.failed) return false;
        }
        auto& s = k.slot[k.next];
        if (k.fence->GetCompletedValue() < s.done && !waited(s.done)) return false;
        if (FAILED(s.allocator->Reset()) || FAILED(k.list->Reset(s.allocator.Get(), nullptr))) return false;
        const auto size = target->GetDesc();
        auto rtv = k.rtv->GetCPUDescriptorHandleForHeapStart();
        rtv.ptr += SIZE_T(k.next) * dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        dev->CreateRenderTargetView(target, nullptr, rtv);
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition = {target, 0, state, D3D12_RESOURCE_STATE_RENDER_TARGET};
        if (state != D3D12_RESOURCE_STATE_RENDER_TARGET) k.list->ResourceBarrier(1, &b);
        list = quads;
        width = float(size.Width);
        height = float(size.Height);
        asIs = true;
        draw(k.list.Get(), rtv, int(k.next));
        std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
        if (state != D3D12_RESOURCE_STATE_RENDER_TARGET) k.list->ResourceBarrier(1, &b);
        if (FAILED(k.list->Close())) { k.failed = true; return false; }
        ID3D12CommandList* job[]{k.list.Get()};
        queue->ExecuteCommandLists(1, job);
        s.done = ++k.ticket;
        k.next = (k.next + 1) % slots;
        return SUCCEEDED(queue->Signal(k.fence.Get(), k.ticket));
    }
    [[nodiscard]] uint32_t textBytes() const noexcept { return all ? all->text.used : 0; }
    [[nodiscard]] uint32_t textLost() const noexcept { return all ? all->lost.load(std::memory_order_relaxed) : 0; }
    // The GPU has finished with it: the owner waits before it lets go, as for its blitter.
    void release() {
        if (window.list && !window.failed) (void)waited(window.ticket);
        window = {};
        if (all) {
            { std::lock_guard hold(all->lock); all->stop = true; }
            all->wake.notify_one();
        }
        all.reset();
        list.clear();
        fresh.clear();
    }
};
}  // namespace ac6::canvas
