// The friends on the game's compass in the normal view on the monitor (marker_plain.hpp): nothing at all without a friend and where the
// compass is not in the picture, else the mark on its line, in the window's own picture.
#include "marker_plain.hpp"
#include <climits>
#include <d3d12sdklayers.h>
#include <dxgi1_4.h>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
using namespace ac6;
using Microsoft::WRL::ComPtr;
#define CHECK(x) do { if (!(x)) { std::cerr << "marker_plain line " << __LINE__ << ": " << #x << "\n"; return 1; } } while (false)
namespace {
constexpr float d = hudaim::kDegree;
constexpr Vec own{100, 20, -40};
// Looks along +Z, turned to the right by `a` degrees, from 27 m behind the own AC, as the game's camera does.
Camera facing(float a) { const float s = std::sin(a * d), c = std::cos(a * d); return {{c, 0, -s}, {0, 1, 0}, {s, 0, c}, {own.x - 27 * s, 30, own.z - 27 * c}}; }
friendtags::Tag flies(const wchar_t* name, float side, float metres, bool down = false, int reboot = -1) {
    friendtags::Tag t;
    t.name = name; t.ap = 5000; t.full = 10000; t.down = down; t.reboot = reboot; t.heard = true;
    t.at = {own.x + std::sin(side * d) * metres, own.y, own.z + std::cos(side * d) * metres};      // as the pilot sees it from the own AC
    return t;
}
std::optional<mem::Vec3> stands(const friendtags::Tag& t) { return t.heard ? std::optional(mem::Vec3{t.at[0], t.at[1], t.at[2]}) : std::nullopt; }
scene::Reading playing() { scene::Reading s; s.known = s.control = true; s.ap = 9000; s.mission = 2030; return s; }
bool close(float a, float b, float by = .01f) { return std::abs(a - b) <= by; }

int scenes() {
    using plainmarks::dial;
    CHECK(dial(playing()));
    CHECK(!dial({}));
    const auto with = [](auto&& change) { auto s = playing(); change(s); return dial(s); };
    CHECK(!with([](auto& s) { s.known = false; }));
    CHECK(!with([](auto& s) { s.control = false; }));
    CHECK(!with([](auto& s) { s.placed = false; }));
    CHECK(!with([](auto& s) { s.loading = true; }));
    CHECK(!with([](auto& s) { s.paused = true; }));
    CHECK(!with([](auto& s) { s.scene = true; }));
    CHECK(!with([](auto& s) { s.cut = true; }));
    CHECK(!with([](auto& s) { s.film = true; }));
    CHECK(!with([](auto& s) { s.mission = scene::garage; }));
    CHECK(!with([](auto& s) { s.mission.reset(); }));
    CHECK(with([](auto& s) { s.guide = true; }));       // a tutorial window is over the left of the HUD only
    plainmarks::Comes c;
    CHECK(c.at(true, 1000) == 0 && c.at(true, 1500) == 0 && close(c.at(true, 1650), .5f) && c.at(true, 1800) == 1 && c.at(true, 90000) == 1);
    CHECK(c.at(false, 90010) == 0 && c.at(true, 90020) == 0 && c.at(true, 90520) == 0 && c.at(true, 90900) == 1);
    plainmarks::Cameras cams;
    CHECK(!cams.before(0) && !cams.before(3));
    const auto add = [&](float a) { const Camera c = facing(a); cams.add(&c); };
    add(1); CHECK(cams.before(1) && close(cams.before(1)->forward.x, std::sin(1 * d), 1e-6f));   // no older one yet
    add(2); cams.add(nullptr); add(3);         // between them a present without a new picture: the camera of nobody
    CHECK(close(cams.before(0)->forward.x, std::sin(3 * d), 1e-6f) && close(cams.before(1)->forward.x, std::sin(2 * d), 1e-6f) && close(cams.before(9)->forward.x, std::sin(1 * d), 1e-6f));
    cams.clear(); CHECK(!cams.before(0));
    return 0;
}
int places() {
    auto painter = std::make_unique<nativemarker::SignPainter>();
    plainmarks::Row row;
    const auto middle = [&](const plainmarks::Spot& s) { return s.x + s.w * .5f; };
    auto p = row({flies(L"ECHO", 0, 200)}, facing(0), own, *painter, stands);
    CHECK(p.count == 1 && p.names == 1 && !p.down && !p.ends && close(middle(p.spot[0]), 960) && close(p.spot[0].y + 45.5f / 1.5f, 1006));
    p = row({flies(L"ECHO", 22.5f, 200)}, facing(0), own, *painter, stands);
    CHECK(p.count == 1 && close(middle(p.spot[0]), 960 + 132.25f, .05f) && close(p.spot[0].y + 45.5f / 1.5f, 1006 + 8.5f * (132.25f / 455) * (132.25f / 455), .02f));
    p = row({flies(L"ECHO", 22.5f, 200)}, facing(45), own, *painter, stands);                     // turned past it: to the left
    CHECK(p.count == 1 && close(middle(p.spot[0]), 960 - 132.25f, .05f));
    for (const float near_ : {30.f, 60.f}) for (const float side : {40.f, -40.f, 65.f}) {         // the closer it is, the more it matters from where
        p = row({flies(L"ECHO", side, near_)}, facing(0), own, *painter, stands);
        CHECK(p.count == 1 && !p.ends && close(middle(p.spot[0]), 960 + side * (132.25f / 22.5f), .2f));
    }
    p = row({flies(L"ECHO", 150, 200)}, facing(0), own, *painter, stands);
    CHECK(p.count == 1 && p.ends == 1 && p.spot[0].sign.end == 1 && p.spot[0].x + p.spot[0].w < 1430);
    p = row({flies(L"ECHO", 3, 100), flies(L"BRAVO", 4, 300, true, 45), flies(L"CLAIRE", -40, 500)}, facing(0), own, *painter, stands);
    CHECK(p.count == 3 && p.names == 2 && p.down == 1);
    CHECK(p.spot[2].who == 1 && !p.spot[2].sign.bare && p.spot[2].sign.down && p.spot[2].sign.part == 45);    // who is shot down is drawn last, with the name
    CHECK(p.spot[1].who == 0 && p.spot[1].sign.bare);
    // The columns that the shader is told to read are the picture's, whatever the name and wherever the friend is.
    for (const wchar_t* const name : {L"", L"i", L"ECHO", L"WWWWWWWWWWWWWWWWWWWWWWWW", L"\u30EC\u30A4\u30F4\u30F3\u30EC\u30A4\u30F4\u30F3\u30EC\u30A4"})
        for (const int part : {-1, 5, 100}) for (float side = -180; side < 180; side += 5) {
            p = row({flies(name, side, 100, part >= 0, part), flies(name, side + 4, 200), {}}, facing(0), own, *painter, stands);
            CHECK(p.count == 2 || (p.count == 1 && p.ends));        // one chevron at an end, for the nearest
            for (size_t i = 0; i < p.count; ++i) {
                const long wide = std::lround(p.spot[i].w * 1.5f);
                CHECK(p.spot[i].left >= 0 && wide >= 1 && p.spot[i].left + wide <= nativemarker::signWide);
            }
        }
    return 0;
}

struct Gpu {
    ComPtr<ID3D12Device> dev;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    UINT64 ticket{};
    ComPtr<ID3D12InfoQueue> info;
    // With the checks of D3D12 that follow every read of a shader: WARP forgives what stops a real card (markers-plain-friends-4).
    bool make() {
        ComPtr<ID3D12Debug1> debug;
        if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) { debug->EnableDebugLayer(); debug->SetEnableGPUBasedValidation(TRUE); }
        else std::cout << "no D3D12 debug layer on this PC: what the shaders read is not checked\n";
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter> warp;
        const D3D12_COMMAND_QUEUE_DESC q{};
        return SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))) &&
            SUCCEEDED(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dev))) && (!debug || SUCCEEDED(dev.As(&info))) && SUCCEEDED(dev->CreateCommandQueue(&q, IID_PPV_ARGS(&queue))) &&
            SUCCEEDED(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))) &&
            SUCCEEDED(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list))) && SUCCEEDED(list->Close()) &&
            SUCCEEDED(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
    }
    // What D3D12 had to say, warnings as well.
    size_t faults() {
        size_t n = 0;
        for (UINT64 i = 0; info && i < info->GetNumStoredMessages(); ++i) {
            SIZE_T size{};
            info->GetMessage(i, nullptr, &size);
            std::vector<uint64_t> room(size / 8 + 1);
            auto* const m = reinterpret_cast<D3D12_MESSAGE*>(room.data());
            if (FAILED(info->GetMessage(i, m, &size)) || m->Severity > D3D12_MESSAGE_SEVERITY_WARNING) continue;
            if (n++ < 3) std::cerr << "D3D12: " << m->pDescription << "\n";
        }
        return n;
    }
    bool run() {
        ID3D12CommandList* job[]{list.Get()};
        if (FAILED(list->Close())) return false;
        queue->ExecuteCommandLists(1, job);
        return idle();
    }
    bool idle() {
        if (FAILED(queue->Signal(fence.Get(), ++ticket))) return false;
        const HANDLE e = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        const bool ok = SUCCEEDED(fence->SetEventOnCompletion(ticket, e)) && WaitForSingleObject(e, 60000) == WAIT_OBJECT_0;
        CloseHandle(e);
        return ok;
    }
    bool begin() { return SUCCEEDED(allocator->Reset()) && SUCCEEDED(list->Reset(allocator.Get(), nullptr)); }
    ComPtr<ID3D12Resource> buffer(UINT64 n, bool up) {
        const D3D12_HEAP_PROPERTIES heap{up ? D3D12_HEAP_TYPE_UPLOAD : D3D12_HEAP_TYPE_READBACK};
        D3D12_RESOURCE_DESC r{};
        r.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        r.Width = n; r.Height = r.DepthOrArraySize = r.MipLevels = 1; r.SampleDesc.Count = 1; r.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> b;
        dev->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &r, up ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&b));
        return b;
    }
};
// The window's picture, with something in it.
struct Screen {
    Gpu& g;
    UINT w, h, pitch;
    ComPtr<ID3D12Resource> picture, back;
    std::vector<uint32_t> before;
    Screen(Gpu& g_, UINT w_, UINT h_, DXGI_FORMAT format, const std::vector<uint32_t>* content = nullptr) : g(g_), w(w_), h(h_), pitch((w_ * 4 + 255) & ~255u) {
        const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC r{};
        r.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        r.Width = w; r.Height = h; r.DepthOrArraySize = r.MipLevels = 1; r.SampleDesc.Count = 1; r.Format = format; r.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        g.dev->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &r, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&picture));
        back = g.buffer(UINT64(pitch) * h, false);
        const auto up = g.buffer(UINT64(pitch) * h, true);
        uint8_t* to{};
        up->Map(0, nullptr, reinterpret_cast<void**>(&to));
        before.resize(size_t(w) * h);
        for (UINT y = 0; y < h; ++y) for (UINT x = 0; x < w; ++x) before[size_t(y) * w + x] = content ? (*content)[size_t(y) * w + x] : 0xC0000000u | (40 + x * 60 / w) | (60 + y * 60 / h) << 8 | (70 + (x + y) % 7) << 16;
        for (UINT y = 0; y < h; ++y) std::memcpy(to + size_t(y) * pitch, before.data() + size_t(y) * w, size_t(w) * 4);
        up->Unmap(0, nullptr);
        g.begin();
        copy(up.Get(), true);
        g.run();
    }
    ~Screen() { g.idle(); }                  // the marks may still be on their way into it
    Screen(const Screen&) = delete;
    void copy(ID3D12Resource* buffer, bool in) {
        D3D12_TEXTURE_COPY_LOCATION t{picture.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX}, b{buffer, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        b.PlacedFootprint.Footprint = {picture->GetDesc().Format, w, h, 1, pitch};
        D3D12_RESOURCE_BARRIER to{};
        to.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        to.Transition = {picture.Get(), 0, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE};
        if (!in) g.list->ResourceBarrier(1, &to);
        g.list->CopyTextureRegion(in ? &t : &b, 0, 0, 0, in ? &b : &t, nullptr);
        to.Transition.StateBefore = in ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COPY_SOURCE;
        to.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
        g.list->ResourceBarrier(1, &to);
    }
    std::vector<uint32_t> now() {
        g.begin();
        copy(back.Get(), false);
        g.run();
        std::vector<uint32_t> out(size_t(w) * h);
        const uint8_t* from{};
        back->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&from)));
        for (UINT y = 0; y < h; ++y) std::memcpy(out.data() + size_t(y) * w, from + size_t(y) * pitch, size_t(w) * 4);
        const D3D12_RANGE none{};
        back->Unmap(0, &none);
        return out;
    }
    struct Area { int l{INT_MAX}, t{INT_MAX}, r{-1}, b{-1}; size_t n{}; };
    Area changed(const std::vector<uint32_t>& a) const {
        Area o;
        for (UINT y = 0; y < h; ++y) for (UINT x = 0; x < w; ++x) if (a[size_t(y) * w + x] != before[size_t(y) * w + x])
            o = {std::min(o.l, int(x)), std::min(o.t, int(y)), std::max(o.r, int(x)), std::max(o.b, int(y)), o.n + 1};
        return o;
    }
};
int pictures(const char* into, const char* from) {
    Gpu g;
    CHECK(g.make());
    uint64_t ms = 1000;
    size_t asked = 0;
    const Camera ahead = facing(0), turned = facing(10);
    const auto foot = [&](const friendtags::Tag& t) { ++asked; return stands(t); };
    const auto here = [&] { ++asked; return std::optional(mem::Vec3{own.x, own.y, own.z}); };
    using F = plainmarks::Friends;
    // Alone: the picture is the game's own to the last bit, and nothing is made or asked. There is not even a device it could use.
    F alone;
    for (int i = 0; i < 200; ++i) CHECK(!alone.draw({}, {}, playing(), true, &ahead, 1, ms += 16, here, foot) && !*alone.news());
    CHECK(!alone.working() && !asked);
    {
        Screen s(g, 1920, 1080, DXGI_FORMAT_R8G8B8A8_UNORM);
        for (int i = 0; i < 60; ++i) CHECK(!alone.draw({g.dev.Get(), g.queue.Get(), s.picture.Get()}, {}, playing(), true, &ahead, 1, ms += 16, here, foot));
        CHECK(!alone.working() && !asked && s.changed(s.now()).n == 0);
    }
    // Until its pipeline is there: some frames of 16 ms.
    const auto comes = [&](F& f, Screen& s, const friendtags::Tags& all) {
        for (int i = 0; i < 2000; ++i) {
            if (f.draw({g.dev.Get(), g.queue.Get(), s.picture.Get()}, all, playing(), true, &ahead, 1, ms += 16, here, foot)) return true;
            Sleep(5);
        }
        return false;
    };
    const auto settled = [&](F& f, UINT w, UINT h, DXGI_FORMAT format, const friendtags::Tags& all, const std::vector<uint32_t>* content = nullptr) {
        auto s = std::make_unique<Screen>(g, w, h, format, content);
        Screen first(g, w, h, format);
        if (!comes(f, first, all)) return std::unique_ptr<Screen>{};
        ms += 1000;                                                                         // the marks have their full strength
        if (!f.draw({g.dev.Get(), g.queue.Get(), s->picture.Get()}, all, playing(), true, &ahead, 1, ms, here, foot)) return std::unique_ptr<Screen>{};
        return s;
    };
    const friendtags::Tags one{flies(L"ECHO", 22.5f, 200)};
    const auto blue = [](uint32_t c) { return int(c >> 16 & 255) > int(c & 255) + 60 && int(c >> 16 & 255) > 150; };
    const auto orange = [](uint32_t c) { return int(c & 255) > int(c >> 16 & 255) + 60 && int(c & 255) > 150; };
    F f;
    auto s = settled(f, 1920, 1080, DXGI_FORMAT_R8G8B8A8_UNORM, one);
    CHECK(s && f.working());
    auto now = s->now();
    auto a = s->changed(now);
    CHECK(a.n > 200 && a.l > 1040 && a.r < 1145 && a.t > 960 && a.b < 1020);                // the name and the mark, and not one pixel beside them
    CHECK(std::abs((a.l + a.r) * .5f - (960 + 132.25f)) < 3);
    int left = INT_MAX, right = -1;                                                          // the mark itself, on the line of the ticks
    for (UINT x = 1040; x < 1145; ++x) if (blue(now[size_t(1007) * 1920 + x])) left = std::min(left, int(x)), right = std::max(right, int(x));
    CHECK(right - left >= 8 && right - left <= 18 && std::abs((left + right) * .5f - (960 + 132.25f)) < 1.5f);
    for (const auto c : now) CHECK((c >> 24) == 0xC0);                                       // the window's alpha stays
    // Shot down: orange, the picture painted anew.
    {
        for (int i = 0; i < 3; ++i) {                                                        // in each of the buffers that take turns
            Screen t(g, 1920, 1080, DXGI_FORMAT_R8G8B8A8_UNORM);
            CHECK(f.draw({g.dev.Get(), g.queue.Get(), t.picture.Get()}, {flies(L"ECHO", 22.5f, 200, true, 45)}, playing(), true, &ahead, 1, ms += 16, here, foot));
            CHECK((std::string(f.news()).find("compass=1 names=1 down=1 ends=0") != std::string::npos) == (i == 0));    // one line for a change
            size_t o = 0, b = 0;
            for (const auto c : t.now()) o += orange(c), b += blue(c);
            CHECK(o > 60 && !b);
        }
    }
    // Where the compass is not in the picture nothing is, from that very frame on, and it takes its time to come back.
    const auto stays = [&](auto&& change, bool play = true) {
        F h;
        auto in = settled(h, 1920, 1080, DXGI_FORMAT_R8G8B8A8_UNORM, one);
        if (!in) return false;
        Screen t(g, 1920, 1080, DXGI_FORMAT_R8G8B8A8_UNORM);
        auto scene = playing();
        change(scene);
        for (int i = 0; i < 20; ++i) if (h.draw({g.dev.Get(), g.queue.Get(), t.picture.Get()}, one, scene, play, &ahead, 1, ms += 100, here, foot)) return false;
        if (h.draw({g.dev.Get(), g.queue.Get(), t.picture.Get()}, one, playing(), true, &ahead, 1, ms += 16, here, foot)) return false;
        return t.changed(t.now()).n == 0;
    };
    CHECK(stays([](auto& r) { r.paused = true; }));
    CHECK(stays([](auto& r) { r.cut = r.scene = true; }));
    CHECK(stays([](auto& r) { r.loading = true; }));
    CHECK(stays([](auto& r) { r.film = true; }));
    CHECK(stays([](auto& r) { r.mission = scene::garage; }));
    CHECK(stays([](auto&) {}, false));
    // Nobody knows where the own AC is: no mark that is somewhere.
    {
        Screen t(g, 1920, 1080, DXGI_FORMAT_R8G8B8A8_UNORM);
        CHECK(!f.draw({g.dev.Get(), g.queue.Get(), t.picture.Get()}, one, playing(), true, &ahead, 1, ms += 16, [] { return std::optional<mem::Vec3>{}; }, foot));
        CHECK(t.changed(t.now()).n == 0);
    }
    // The friend has gone: the game's own picture again.
    {
        Screen t(g, 1920, 1080, DXGI_FORMAT_R8G8B8A8_UNORM);
        asked = 0;
        for (int i = 0; i < 20; ++i) CHECK(!f.draw({g.dev.Get(), g.queue.Get(), t.picture.Get()}, {}, playing(), true, &ahead, 1, ms += 16, here, foot));
        CHECK(!asked && t.changed(t.now()).n == 0);
    }
    // The picture was drawn with the camera of one present before: while the AC turns, the marks go with that one.
    {
        F h;
        CHECK(settled(h, 1920, 1080, DXGI_FORMAT_R8G8B8A8_UNORM, one));
        Screen t(g, 1920, 1080, DXGI_FORMAT_R8G8B8A8_UNORM);
        CHECK(h.draw({g.dev.Get(), g.queue.Get(), t.picture.Get()}, one, playing(), true, &turned, 1, ms += 16, here, foot));
        const auto b = t.changed(t.now());
        CHECK(std::abs((b.l + b.r) * .5f - (960 + 132.25f)) < 3);
    }
    // A wide window: the HUD is a 16:9 in its middle. And HDR, with another format.
    {
        F h;
        const auto wide = settled(h, 3440, 1440, DXGI_FORMAT_R8G8B8A8_UNORM, one);
        CHECK(wide);
        const auto b = wide->changed(wide->now());
        CHECK(std::abs((b.l + b.r) * .5f - (440 + (960 + 132.25f) * 4 / 3)) < 4 && b.t > 960 * 4 / 3 && b.b < 1020 * 4 / 3);
        const auto hdr = settled(h, 1920, 1080, DXGI_FORMAT_R10G10B10A2_UNORM, one);      // the same one goes on
        CHECK(hdr);
        const auto e = hdr->changed(hdr->now());
        CHECK(e.n > 200 && e.l > 1040 && e.r < 1145 && e.t > 960 && e.b < 1020);
    }
    CHECK(g.dev->GetDeviceRemovedReason() == S_OK);
    if (into) {       // <out.ppm> <picture.rgba of 1920x1080>: what it looks like over a picture of the game
        std::vector<uint32_t> content(1920 * 1080);
        std::ifstream(from, std::ios::binary).read(reinterpret_cast<char*>(content.data()), std::streamsize(content.size() * 4));
        F h;
        const auto shown = settled(h, 1920, 1080, DXGI_FORMAT_R8G8B8A8_UNORM, {flies(L"ECHO", 12, 200), flies(L"\u30EC\u30A4\u30F4\u30F3", -31, 420, true, 45), flies(L"Claire", 140, 600)}, &content);
        CHECK(shown);
        std::ofstream o(into, std::ios::binary);
        o << "P6\n1920 1080\n255\n";
        for (const auto c : shown->now()) o.put(char(c)).put(char(c >> 8)).put(char(c >> 16));
    }
    // The first picture of all: a line before it goes to the GPU, nothing in that frame, and one line when the GPU is done, also when nobody is there by then.
    for (const bool stays_ : {true, false}) {
        F h;
        Screen t(g, 1280, 720, DXGI_FORMAT_R8G8B8A8_UNORM);
        int next = 0, done = 0, drawn = 0, before = 0;
        for (int i = 0; i < 2000 && !drawn; ++i) {
            drawn += h.draw({g.dev.Get(), g.queue.Get(), t.picture.Get()}, one, playing(), true, &ahead, 1, ms += 16, here, foot);
            if (const std::string said = h.news(true); !said.empty()) {
                CHECK(said.find("first picture comes next: 1280x720 format=28 friends=1") != std::string::npos && !drawn);
                CHECK(t.changed(t.now()).n == 0);
                ++next;
            }
            if (!next) Sleep(5), ++before;
        }
        CHECK(next == 1 && drawn == 1 && before < 1999 && g.idle());
        for (int i = 0; i < 10; ++i) {
            CHECK(h.draw({g.dev.Get(), g.queue.Get(), t.picture.Get()}, stays_ ? one : friendtags::Tags{}, playing(), true, &ahead, 1, ms += 16, here, foot) == stays_);
            if (const std::string said = h.news(true); !said.empty()) { CHECK(said.find("first picture done, seen 16 ms") != std::string::npos); ++done; }
        }
        CHECK(done == 1);
    }
    // A squad of four, and who leaves in the middle of it: the others stay where they are, and the picture is the game's own when all have gone.
    {
        F h;
        const friendtags::Tags four{flies(L"ECHO", -20, 100), flies(L"BRAVO", 0, 300, true, 45), flies(L"CLAIRE", 20, 500)};
        CHECK(settled(h, 1920, 1080, DXGI_FORMAT_R8G8B8A8_UNORM, four));
        for (int gone = 0; gone < 8; ++gone) {           // each of the ways in which some of them are left
            auto left_ = four;
            int stay = 0;
            for (int i = 0; i < 3; ++i) if (gone & 1 << i) left_[i] = {}; else ++stay;
            for (int turn = 0; turn < 3; ++turn) {
                Screen t(g, 1920, 1080, DXGI_FORMAT_R8G8B8A8_UNORM);
                CHECK(h.draw({g.dev.Get(), g.queue.Get(), t.picture.Get()}, left_, playing(), true, &ahead, 1, ms += 16, here, foot) == (stay != 0));
                const auto p_ = t.now();
                for (int i = 0; i < 3; ++i) {
                    const int middle = 960 + int(std::lround((i - 1) * 20 * (132.25f / 22.5f)));
                    size_t n = 0;
                    for (int y = 960; y < 1040; ++y) for (int x = middle - 30; x < middle + 30; ++x) n += p_[size_t(y) * 1920 + x] != t.before[size_t(y) * 1920 + x];
                    if (gone & 1 << i ? n != 0 : n < 100) { std::cerr << "gone " << gone << " friend " << i << ": " << n << " pixels\n"; return 1; }
                }
            }
            CHECK(settled(h, 1280, 720, DXGI_FORMAT_R8G8B8A8_UNORM, four));       // and they are back
        }
    }
    // All around, with long names, in a window that is tiny (a pixel is many texels) and one that is large.
    for (const UINT high : {240u, 2160u}) {
        F h;
        Screen t(g, high * 16 / 9, high, DXGI_FORMAT_R8G8B8A8_UNORM);
        friendtags::Tags all{flies(L"WWWWWWWWWWWWWWWWWWWWWWWW", 0, 100), flies(L"i", 0, 300, true, 100), flies(L"\u30EC\u30A4\u30F4\u30F3\u30EC\u30A4\u30F4\u30F3\u30EC\u30A4", 0, 500, true, 5)};
        CHECK(comes(h, t, all));
        ms += 1000;
        for (float side = -180; side < 180; side += high > 1000 ? 45.f : 7.5f) {
            all[0].at = flies(L"", side, 100).at; all[1].at = flies(L"", side * 2 + 9, 300).at; all[2].at = flies(L"", side + 120, 500).at;
            CHECK(h.draw({g.dev.Get(), g.queue.Get(), t.picture.Get()}, all, playing(), true, &ahead, 1, ms += 16, here, foot));
        }
        CHECK(t.changed(t.now()).n > 100);
    }
    // Every place that a picture can have, up to the last one's edges, at three sizes of the window.
    for (const UINT high : {1080u, 1440u, 720u}) {
        F h;
        const friendtags::Tags three{flies(L"ECHO", 3, 100), flies(L"BRAVO", 33, 300, true, 45), flies(L"CLAIRE", -40, 500)};
        const auto shown = settled(h, high * 16 / 9, high, DXGI_FORMAT_R8G8B8A8_UNORM, three);
        CHECK(shown);
        for (int i = 0; i < 7; ++i) CHECK(h.draw({g.dev.Get(), g.queue.Get(), shown->picture.Get()}, three, playing(), true, &ahead, 1, ms += 16, here, foot));
        CHECK(shown->changed(shown->now()).n > 600);
    }
    CHECK(g.idle() && !g.faults());
    return 0;
}
}
int main(int argc, char** argv) {
    if (scenes() || places() || pictures(argc > 2 ? argv[1] : nullptr, argc > 2 ? argv[2] : nullptr)) return 1;
    std::cout << "PASS the friends on the compass of the normal view: nothing alone, nothing without the compass, else on its line\n";
    return 0;
}
