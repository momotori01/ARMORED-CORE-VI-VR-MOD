#pragma once
// The friends on the game's own compass in the normal view on the monitor (BACKLOG 188, docs/marker_world.md): the same marks and names
// as in the cabin (marker_compass.hpp, marker_sign.hpp), over the game's picture in its window. The game's HUD stays as it is, and
// without a friend on the co-op's board nothing of this runs: no memory is read, nothing is made on the GPU, the picture is not touched.
#include "friend_tags.hpp"
#include "hud_stage.hpp"
#include "marker_compass.hpp"
#include "marker_sign.hpp"
#include "scene_step.hpp"
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <atomic>
#include <cstdio>
#include <memory>
#include <new>
#include <thread>

namespace ac6::plainmarks {
inline constexpr size_t most = friendtags::kMost;
using nativemarker::Sign, nativemarker::SignPainter, nativemarker::onCompass, nativemarker::signWide, nativemarker::signTall;
// Is the game's compass in the picture? Only while the pilot has the AC in a mission: not in the garage, not under the pause menu, not in
// a load, a film or a cutscene, whose way in and out the HUD is gone for as well.
[[nodiscard]] constexpr bool dial(const scene::Reading& s) noexcept {
    return s.known && s.control && s.placed && !s.loading && !s.paused && !s.scene && !s.cut && !s.film && s.mission && *s.mission != scene::garage;
}
// The marks come a moment after the compass, which the game fades in, and go at once.
class Comes {
    uint64_t since{};
public:
    static constexpr uint64_t kWaits = 500, kFades = 300;   // ms
    [[nodiscard]] float at(bool shows, uint64_t ms) noexcept {
        if (!shows) { since = 0; return 0; }
        if (!since) since = std::max<uint64_t>(ms, 1);
        return std::clamp(float(int64_t(ms - since) - int64_t(kWaits)) / float(kFades), 0.f, 1.f);
    }
};
// A picture on the monitor was drawn with the camera of an earlier present, and so was its compass (picture_pose.hpp: usually one before).
class Cameras {
    std::array<Camera, 4> last{};
    size_t n{};
public:
    void clear() noexcept { n = 0; }
    void add(const Camera* c) noexcept {
        if (!c || !c->usable()) return;     // no new picture
        for (size_t i = last.size(); --i;) last[i] = last[i - 1];
        last[0] = *c;
        n = std::min(n + 1, last.size());
    }
    [[nodiscard]] const Camera* before(unsigned presents) const noexcept { return n ? &last[std::min<size_t>(presents, n - 1)] : nullptr; }
};
struct Spot {
    size_t who{};                    // on the board, and in the pictures
    Sign sign;
    float x{}, y{}, w{}, h{};        // pixels of the game's picture of 1920x1080, from its left upper corner
    int left{};                      // the first texel column of it
};
struct Placed { std::array<Spot, most> spot; size_t count{}; unsigned names{}, down{}, ends{}; };
// Where the friends stand on the compass of a camera, for the AC at `here`. The one that matters most comes last, over the others.
class Row {
    markercompass::Order order;
public:
    template <class Foot> [[nodiscard]] Placed operator()(const friendtags::Tags& all, const Camera& game, Vec here, SignPainter& painter, Foot&& foot) {
        std::array<markercompass::Mark, most> on{};
        std::array<Sign, most> sign{};
        for (size_t i = 0; i < most; ++i) if (const std::optional<mem::Vec3> at = foot(all[i])) {
            const Vec p{at->x, at->y, at->z}, to = minus(p, here);
            sign[i] = onCompass(all[i]);
            on[i] = {true, all[i].down, markercompass::bearing(game, here, p), std::sqrt(dot(to, to)), float(painter.said(sign[i], i)) * SignPainter::fine};
        }
        order(on);
        Placed out;
        for (int rank = int(most); rank-- > 0;) for (size_t i = 0; i < most; ++i) {
            if (!on[i].shown || on[i].rank != rank) continue;
            auto& s = out.spot[out.count++];
            s.who = i;
            s.sign = sign[i];
            s.sign.end = on[i].end;
            s.sign.bare = !on[i].named;
            const auto e = painter.extent(s.sign, i);
            constexpr float fine = SignPainter::fine;
            s.left = e.left;
            s.x = markercompass::middle + on[i].at + (float(e.left) - e.anchor) * fine;
            s.y = markercompass::line + markercompass::falls(on[i].at) - SignPainter::markLine * fine;
            s.w = float(e.width()) * fine;
            s.h = float(signTall) * fine;
            out.names += on[i].named; out.down += on[i].down; out.ends += on[i].end != 0;
        }
        return out;
    }
};

// The pictures over the window's own. Present thread; the pipeline is made on a thread of its own, the marks wait for it.
class Board {
    template <class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    static constexpr UINT slots = 3, bytes = signWide * signTall * 4;
    struct Made {
        Ptr<ID3D12Device> device;
        DXGI_FORMAT format{};
        Ptr<ID3D12RootSignature> root;
        Ptr<ID3D12PipelineState> pipeline;
        Ptr<ID3D12Resource> buffer;
        uint8_t* to{};
        std::atomic<int> state{};    // 1: ready, -1: it cannot be made
    };
    struct Slot { Ptr<ID3D12CommandAllocator> allocator; UINT64 done{}; std::array<Sign, most> holds; };
    std::shared_ptr<Made> made;
    std::array<Slot, slots> slot;
    Ptr<ID3D12GraphicsCommandList> list;
    Ptr<ID3D12DescriptorHeap> rtv;
    Ptr<ID3D12Fence> fence;
    UINT64 ticket{};
    UINT next{};
    bool failed{};
    static constexpr char shader[] = R"(
ByteAddressBuffer texels : register(t0);
cbuffer Place : register(b0) { float4 box; int first, wide, at; float strength; };
struct V { float4 pos:SV_POSITION; float2 at:TEXCOORD0; };
V vs(uint i:SV_VertexID) {
    float2 v=float2(i==1 || i==2 || i==4,i==2 || i==4 || i==5);
    V o;
    o.pos=float4((box.xy+v*box.zw)*float2(2,-2)+float2(-1,1),0,1);
    o.at=float2(first+v.x*wide,v.y*64);
    return o;
}
float4 one(int2 p) {
    // Inside before the read. An `if` around it is no help: the compiler reads first and picks afterwards, and what a root descriptor
    // points at has no bounds. The row above the first picture was 4 GB behind the buffer, and the card stopped.
    int2 q=clamp(p,int2(first,0),int2(first+wide-1,63));
    uint c=texels.Load(at+4*(q.y*256+q.x));
    return any(p!=q)?float4(0,0,0,0):float4(c&255,(c>>8)&255,(c>>16)&255,c>>24)/255.;
}
float4 smooth_(float2 p) {
    p-=.5;
    int2 c=int2(floor(p));
    float2 f=p-c;
    return lerp(lerp(one(c),one(c+int2(1,0)),f.x),lerp(one(c+int2(0,1)),one(c+int2(1,1)),f.x),f.y);
}
float4 ps(V i):SV_TARGET {
    float2 q=float2(ddx(i.at.x),ddy(i.at.y))*.25;     // a pixel of a small window is more than a texel
    return (smooth_(i.at+q)+smooth_(i.at-q)+smooth_(i.at+q*float2(1,-1))+smooth_(i.at-q*float2(1,-1)))*.25*strength;
}
)";
    static bool build(Made& m) {
        D3D12_ROOT_PARAMETER param[2]{};
        param[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        param[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        param[1].Constants.Num32BitValues = 8;
        const D3D12_ROOT_SIGNATURE_DESC desc{2, param};
        Ptr<ID3DBlob> sig, vs, ps;
        if (FAILED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &sig, nullptr)) ||
            FAILED(m.device->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), IID_PPV_ARGS(&m.root))) ||
            FAILED(D3DCompile(shader, sizeof(shader) - 1, nullptr, nullptr, nullptr, "vs", "vs_5_0", 0, 0, &vs, nullptr)) ||
            FAILED(D3DCompile(shader, sizeof(shader) - 1, nullptr, nullptr, nullptr, "ps", "ps_5_0", 0, 0, &ps, nullptr))) return false;
        const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_UPLOAD};
        D3D12_RESOURCE_DESC r{};
        r.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        r.Width = UINT64(bytes) * most * slots;
        r.Height = r.DepthOrArraySize = r.MipLevels = 1;
        r.SampleDesc.Count = 1;
        r.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        const D3D12_RANGE none{};
        if (FAILED(m.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &r, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&m.buffer))) ||
            FAILED(m.buffer->Map(0, &none, reinterpret_cast<void**>(&m.to)))) return false;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
        p.pRootSignature = m.root.Get();
        p.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        p.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        p.NumRenderTargets = 1;
        p.RTVFormats[0] = m.format;
        p.SampleDesc.Count = 1;
        p.SampleMask = UINT_MAX;
        p.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        p.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        p.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        p.RasterizerState.DepthClipEnable = TRUE;
        auto& b = p.BlendState.RenderTarget[0];
        b.BlendEnable = TRUE;
        b.SrcBlend = D3D12_BLEND_ONE;
        b.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        b.SrcBlendAlpha = D3D12_BLEND_ZERO;          // the window's own alpha stays
        b.DestBlendAlpha = D3D12_BLEND_ONE;
        b.BlendOp = b.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        b.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        return SUCCEEDED(m.device->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&m.pipeline)));
    }
    [[nodiscard]] bool waited(UINT64 until) {
        if (!fence || fence->GetCompletedValue() >= until) return true;
        const HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        const bool ok = event && SUCCEEDED(fence->SetEventOnCompletion(until, event)) && WaitForSingleObject(event, 500) == WAIT_OBJECT_0;
        if (event) CloseHandle(event);
        return ok;
    }
    bool lists(ID3D12Device* dev) {
        if (list) return true;
        const D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, slots};
        if (FAILED(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))) || FAILED(dev->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&rtv)))) return false;
        for (auto& s : slot) if (FAILED(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&s.allocator)))) return false;
        return SUCCEEDED(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, slot[0].allocator.Get(), nullptr, IID_PPV_ARGS(&list))) && SUCCEEDED(list->Close());
    }
public:
    Board() = default;
    Board(const Board&) = delete;
    Board& operator=(const Board&) = delete;
    ~Board() { release(); }
    // Also after HDR was switched: another format, another pipeline.
    [[nodiscard]] bool ready(ID3D12Device* dev, DXGI_FORMAT format) {
        if (!dev || failed) return false;
        if (made && (made->device.Get() != dev || made->format != format)) release();
        if (!made) {
            made = std::make_shared<Made>();
            made->device = dev;
            made->format = format;
            try { std::thread([m = made] { m->state = build(*m) ? 1 : -1; }).detach(); } catch (...) { made->state = -1; }
        }
        return made->state == 1;
    }
    // `paint(sign, who)` gives the texels. True: the marks are on their way into the picture.
    template <class Paint> bool draw(ID3D12CommandQueue* queue, ID3D12Resource* picture, D3D12_RESOURCE_STATES state, const Placed& all, float strength, Paint&& paint) {
        if (failed || !all.count || !(strength > 0)) return false;
        auto* const dev = made->device.Get();
        if (!lists(dev)) { failed = true; return false; }
        auto& s = slot[next];
        if (!waited(s.done)) return false;
        if (FAILED(s.allocator->Reset()) || FAILED(list->Reset(s.allocator.Get(), nullptr))) { failed = true; return false; }
        const auto size = picture->GetDesc();
        const auto stage = HudStage::of(uint32_t(size.Width), size.Height);
        auto view = rtv->GetCPUDescriptorHandleForHeapStart();
        view.ptr += SIZE_T(next) * dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        dev->CreateRenderTargetView(picture, nullptr, view);
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition = {picture, 0, state, D3D12_RESOURCE_STATE_RENDER_TARGET};
        if (state != D3D12_RESOURCE_STATE_RENDER_TARGET) list->ResourceBarrier(1, &b);
        const D3D12_VIEWPORT port{0, 0, float(size.Width), float(size.Height), 0, 1};
        const D3D12_RECT whole{0, 0, LONG(size.Width), LONG(size.Height)};
        list->OMSetRenderTargets(1, &view, FALSE, nullptr);
        list->RSSetViewports(1, &port);
        list->RSSetScissorRects(1, &whole);
        list->SetGraphicsRootSignature(made->root.Get());
        list->SetPipelineState(made->pipeline.Get());
        list->SetGraphicsRootShaderResourceView(0, made->buffer->GetGPUVirtualAddress());
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        for (size_t i = 0; i < all.count; ++i) {
            const auto& q = all.spot[i];
            const int wide = int(std::lround(q.w / SignPainter::fine));
            if (q.who >= most || q.left < 0 || wide < 1 || q.left + wide > signWide) continue;     // the shader reads just these columns
            const size_t at = size_t(bytes) * (next * most + q.who);
            if (!(s.holds[q.who] == q.sign)) {
                std::memcpy(made->to + at, paint(q.sign, q.who).data(), bytes);
                s.holds[q.who] = q.sign;
            }
            struct { float box[4]; int first, wide, at; float strength; } place{
                {(stage.left + q.x / 1920 * stage.width) / port.Width, (stage.top + q.y / 1080 * stage.height) / port.Height,
                 q.w / 1920 * stage.width / port.Width, q.h / 1080 * stage.height / port.Height},
                q.left, wide, int(at), strength};
            static_assert(sizeof place == 32);
            list->SetGraphicsRoot32BitConstants(1, 8, &place, 0);
            list->DrawInstanced(6, 1, 0, 0);
        }
        std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
        if (state != D3D12_RESOURCE_STATE_RENDER_TARGET) list->ResourceBarrier(1, &b);
        if (FAILED(list->Close())) { failed = true; return false; }
        ID3D12CommandList* job[]{list.Get()};
        queue->ExecuteCommandLists(1, job);
        s.done = ++ticket;
        next = (next + 1) % slots;
        return SUCCEEDED(queue->Signal(fence.Get(), ticket));
    }
    // How far the GPU is: how many pictures it has finished, and none left when the device is gone.
    [[nodiscard]] UINT64 finished() const noexcept { return fence ? fence->GetCompletedValue() : 0; }
    [[nodiscard]] HRESULT device() const noexcept { return made && made->device ? made->device->GetDeviceRemovedReason() : S_OK; }
    void release() {
        if (!waited(ticket)) {           // the GPU still has them: they stay for good, what it reads must not go
            for (auto& s : slot) (void)s.allocator.Detach();
            (void)list.Detach(); (void)rtv.Detach(); (void)fence.Detach();
            (void)new (std::nothrow) std::shared_ptr<Made>(made);
        }
        slot = {};
        list.Reset(); rtv.Reset(); fence.Reset();
        ticket = next = 0;
        made.reset();
    }
};

// Present thread, once a frame of the normal view on the monitor, before the MOD's own lines and pages.
class Friends {
    // Everything that costs something, from the first friend on.
    struct Works {
        SignPainter painter;
        std::array<SignPainter::Picture, most> picture;
        std::array<Sign, most> painted;
        Row row;
        Board board;
    };
    std::unique_ptr<Works> works;
    Cameras cameras;
    Comes comes;
    std::array<unsigned, 5> told{};
    unsigned lines{};
    void say(std::array<unsigned, 5> now) {      // drawn, marks, names, down, ends: when one of them changes
        if (now == told || lines >= 200) return;
        told = now;
        ++lines;
        std::snprintf(line, sizeof line, "markers: plain view friends compass=%u names=%u down=%u ends=%u dial=%u tick=%llu", now[1], now[2], now[3], now[4], now[0], GetTickCount64());
    }
    char line[160]{};
    // The very first picture with a pipeline: a line before it goes to the GPU, and one when that is done with it (or gone).
    enum class First { none, told, sent, done } first{};
    DXGI_FORMAT with{};
    uint64_t sentAt{};
    char milestone[200]{};
    void watch(uint64_t ms) {
        if (first != First::sent) return;
        const UINT64 n = works->board.finished();
        if (!n) return;
        first = First::done;
        if (n == UINT64_MAX) std::snprintf(milestone, sizeof milestone, "markers: plain view first picture LOST, device 0x%08lX, %llu ms after it was sent", static_cast<unsigned long>(works->board.device()), ms - sentAt);
        else std::snprintf(milestone, sizeof milestone, "markers: plain view first picture done, seen %llu ms after it was sent", ms - sentAt);
    }
public:
    struct Frame {
        ID3D12Device* device{};
        ID3D12CommandQueue* queue{};
        ID3D12Resource* picture{};
        D3D12_RESOURCE_STATES state{D3D12_RESOURCE_STATE_PRESENT};
    };
    // `game`: the game's own camera as it was read since the last present, none when it was not. `behind`: how many presents before
    // the picture its camera was written. `own`: where the own AC stands, `foot`: where a friend's does. True: something was drawn.
    template <class Own, class Foot> bool draw(const Frame& f, const friendtags::Tags& all, const scene::Reading& scene, bool play, const Camera* game, unsigned behind, uint64_t ms, Own&& own, Foot&& foot) {
        line[0] = milestone[0] = 0;
        watch(ms);
        const bool any = std::any_of(all.begin(), all.end(), [](const auto& t) { return t.chr || t.heard; });
        if (!any) {
            if (works) { cameras.clear(); (void)comes.at(false, ms); say({}); }
            return false;
        }
        cameras.add(game);
        const bool shows = play && dial(scene);
        const float strength = comes.at(shows, ms);
        const Camera* const from = cameras.before(behind);
        if (!shows || !from) { say({}); return false; }
        if (!works) works.reset(new (std::nothrow) Works);
        if (!works) return false;
        const auto size = f.picture->GetDesc();
        if (with != size.Format) { with = size.Format; first = First::none; }
        if (!works->board.ready(f.device, size.Format) || !(strength > 0)) return false;
        auto& w = *works;
        const std::optional<mem::Vec3> here = own();
        if (!here) { say({}); return false; }
        const Placed placed = w.row(all, *from, {here->x, here->y, here->z}, w.painter, foot);
        if (placed.count && first == First::none) {        // the next frame draws it, when this line is on the disk
            first = First::told;
            std::snprintf(milestone, sizeof milestone, "markers: plain view first picture comes next: %llux%u format=%d friends=%zu left=%d wide=%d tick=%llu", size.Width, size.Height, int(size.Format),
                          placed.count, placed.spot[0].left, int(std::lround(placed.spot[0].w / SignPainter::fine)), GetTickCount64());
            return false;
        }
        const bool drawn = w.board.draw(f.queue, f.picture, f.state, placed, strength, [&](const Sign& s, size_t who) -> const SignPainter::Picture& {
            if (!(w.painted[who] == s)) { w.painter.paint(w.picture[who], s, who); w.painted[who] = s; }
            return w.picture[who];
        });
        if (drawn && first == First::told) first = First::sent, sentAt = ms;
        say({1, unsigned(placed.count), placed.names, placed.down, placed.ends});
        return drawn;
    }
    [[nodiscard]] const char* news() const noexcept { return line; }     // of the last draw(), for the log
    [[nodiscard]] const char* news(bool ofFirst) const noexcept { return ofFirst ? milestone : line; }      // the first picture's: onto the disk at once
    [[nodiscard]] bool working() const noexcept { return works != nullptr; }
};
}  // namespace ac6::plainmarks
