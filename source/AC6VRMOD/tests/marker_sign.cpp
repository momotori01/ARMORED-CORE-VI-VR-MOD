// What is written about a friend: on the game's compass, and over the AC after a scan of the pilot's own. What the pictures say, where they
// stand, and the way from the co-op's board to both eyes.
// A folder as the argument: the pictures, for a human.
#include "marker_native.hpp"
#include "marker_fake_lists.hpp"
#include <dxgi1_4.h>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
using Microsoft::WRL::ComPtr;
using namespace ac6;
namespace nm = ac6::nativemarker;
#define CHECK(x) do { if (!(x)) { std::cerr << "marker_sign line " << __LINE__ << ": " << #x << "\n"; return 1; } } while (false)
namespace {
using Picture = nm::SignPainter::Picture;
constexpr int W = nm::signWide, H = nm::signTall;
struct Rgba { int r, g, b, a; };
Rgba at(const Picture& t, int x, int y) { const auto p = t[size_t(y) * W + size_t(x)]; return {int(p & 255), int(p >> 8 & 255), int(p >> 16 & 255), int(p >> 24)}; }
template <class Is> int count(const Picture& t, Is is, int top, int bottom) {
    int n = 0;
    for (int y = top; y < bottom; ++y) for (int x = 0; x < W; ++x) n += is(at(t, x, y));
    return n;
}
bool white(Rgba p) { return p.a > 200 && p.r > 200 && p.b > 200; }
bool blue(Rgba p) { return p.a > 200 && p.b > 200 && p.r < 140; }
bool amber(Rgba p) { return p.a > 200 && p.r > 200 && p.b < 90; }
bool ink(Rgba p) { return p.a > 0; }
bool dark(Rgba p) { return p.a > 90 && p.r < 40 && p.g < 40 && p.b < 40; }
friendtags::Tag tag(std::wstring name, int ap, int full) { friendtags::Tag t{}; t.chr = 1; t.handle = 2; t.name = std::move(name); t.ap = ap; t.full = full; return t; }
Pair pairAt(XrTime time) {
    Pair pair{time};
    for (unsigned i = 0; i < 2; ++i) {
        Eye& eye = pair.eye[i];
        eye.optical.position.x = i ? .032f : -.032f;
        eye.l = eye.d = -1;
        eye.r = eye.u = 1;
        eye.sampledAt = time;
    }
    return pair;
}
struct FakeDisplay {
    std::vector<WorldMarker> seen;
    ID3D12Resource* texture{};
    bool prepareMarkers(const Pair&, ID3D12Resource* t, std::span<const WorldMarker> all) { texture = t; seen.assign(all.begin(), all.end()); markerTally.eyes += 2; return true; }
};
constexpr uint64_t mate = 0x10000777;
uintptr_t resolver(const mem::Memory& m, uint64_t handle) noexcept { return targets::confirmed(m, markertest::Fake::enemyChr, handle); }
std::vector<std::string> lines;
void keep(const char* line) noexcept { const std::string l(line); if (l.starts_with("markers: first") || l.starts_with("markers: friends") || l.starts_with("markers: scan")) lines.push_back(l); }
int64_t clockNow = 100'000;
int64_t ticking() noexcept { return clockNow; }
void save(const std::string& folder, const std::string& name, const Picture& p) {   // over a dark wall and a bright sky
    std::ofstream f(folder + "/" + name + ".ppm", std::ios::binary);
    f << "P6\n" << W * 2 << " " << H << "\n255\n";
    for (int y = 0; y < H; ++y) for (int ground = 0; ground < 2; ++ground) for (int x = 0; x < W; ++x) {
        const auto c = at(p, x, y);
        const int back[2][3]{{40, 38, 36}, {190, 200, 205}}, own[3]{c.r, c.g, c.b};
        for (int k = 0; k < 3; ++k) f.put(char(std::min(255, own[k] + back[ground][k] * (255 - c.a) / 255)));
    }
}
}  // namespace

int main(int argc, char** argv) {
    {   // what is said
        auto t = tag(L"\u7345\u5B50\u4E38\n\u202E" L"01", 8520, 10330);
        auto s = nm::sign(t);
        CHECK(s.there && std::wstring(s.name.data()) == L"\u7345\u5B50\u4E38" L"01" && s.part == 820 && !s.down && !s.silent && !s.compass);
        auto c = nm::onCompass(t);
        CHECK(c.there && c.compass && c.name == s.name && c.part == -1 && !c.end && !c.bare);                    // no AP there
        t.name = std::wstring(32, L'\u8AAD');
        CHECK(std::wstring(nm::sign(t).name.data()).size() == 32);
        CHECK(nm::sign(tag(L"a", 1, 10330)).part == 10 && nm::sign(tag(L"a", 0, 10330)).part == 0 && nm::sign(tag(L"a", -5, 10330)).part == 0 && nm::sign(tag(L"a", 20000, 10330)).part == 1000);
        CHECK(nm::sign(tag(L"a", 4000, 0)).part == -1);                           // full not known: no bar
        t.down = true;
        CHECK(nm::sign(t).part == -1 && nm::onCompass(t).part == -1 && nm::onCompass(t).down);                   // the share of the reboot is not sent yet
        t.reboot = 45;
        CHECK(nm::sign(t).part == 450 && nm::onCompass(t).part == 45);
        t.reboot = 300;
        CHECK(nm::sign(t).part == 1000 && nm::onCompass(t).part == 100);
    }
    auto painter = std::make_unique<nm::SignPainter>();
    const auto picture = [&](const nm::Sign& s, size_t slot = 0) { auto p = std::make_unique<Picture>(); painter->paint(*p, s, slot); return p; };
    const auto edges = [&](const nm::Sign& s, size_t slot = 0) {                  // nothing outside what extent() says, and nothing at the edge
        const auto q = picture(s, slot);
        const auto e = painter->extent(s, slot);
        if (e.left < 0 || e.right > W || e.width() <= 0) return false;
        for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
            const auto c = at(*q, x, y);
            if (c.r > c.a || c.g > c.a || c.b > c.a) return false;
            if (c.a && (!y || y == H - 1 || !x || x == W - 1 || x < e.left || x >= e.right)) return false;
        }
        return true;
    };
    const auto columns = [&](const Picture& p, auto is, int top, int bottom) {    // the first and the last column with that ink
        std::pair<int, int> out{W, -1};
        for (int y = top; y < bottom; ++y) for (int x = 0; x < W; ++x) if (is(at(p, x, y))) out = {std::min(out.first, x), std::max(out.second, x)};
        return out;
    };
    {   // over the AC: the name, and a thin bar
        const auto s = nm::sign(tag(L"\u7345\u5B50\u4E38", 8520, 10330));
        const auto p = picture(s);
        CHECK(edges(s) && painter->extent(s, 0).width() >= 100 && painter->extent(s, 0).width() <= 112);         // the bar and its rims
        CHECK(count(*p, white, 20, 55) > 250 && !count(*p, white, 56, H) && !count(*p, blue, 0, 56));
        CHECK(count(*p, blue, 57, 61) > 280 && count(*p, blue, 57, 61) < 340 && !count(*p, amber, 0, H));
        {   // The rim goes two texels out from the ink on every side, and no further: seen at the bar.
            const int first = (W - 96) / 2;
            CHECK(at(*p, first - 2, 59).a && !at(*p, first - 3, 59).a && at(*p, first - 1, 62).a && !at(*p, first - 3, 62).a);
        }
        CHECK(*picture(nm::sign(tag(L"\u7345\u5B50\u4E38", 8521, 10330))) == *p);  // no number: one AP more is the same picture
        for (const auto c : {L'\u8AAD', L'W', L'i'}) {                            // 32 wide letters: no wider than the picture, cut with dots; 32 narrow ones as well
            const auto l = nm::sign(tag(std::wstring(32, c), 99999, 99999));
            CHECK(edges(l, 1) && count(*picture(l, 1), white, 20, 56) > 150);
        }
        const auto none = nm::sign(tag(L"", 8520, 10330));
        CHECK(!count(*picture(none), white, 0, H) && count(*picture(none), blue, 57, 61) > 280);
        const auto nameOnly = nm::sign(tag(L"Heron", 100, 0));
        CHECK(edges(nameOnly) && count(*picture(nameOnly), white, 20, 56) > 200 && !count(*picture(nameOnly), ink, 58, H));
        const nm::Sign nobody{};
        CHECK(!painter->extent(nobody, 0).width() && !count(*picture(nobody), ink, 0, H));
        auto t = tag(L"Heron", 0, 10330);
        t.down = true;
        CHECK(!count(*picture(nm::sign(t)), ink, 58, H) && !count(*picture(nm::sign(t)), blue, 0, H));           // shot down, the reboot not known: the name alone
        t.reboot = 45;
        CHECK(count(*picture(nm::sign(t)), amber, 57, 61) > 160 && count(*picture(nm::sign(t)), amber, 57, 61) < 190);
        {   // the name and the per cent beside it, both amber as on the compass; also with a name that is too long
            const auto d = nm::sign(t);
            auto bare = d; bare.part = -1;
            CHECK(!count(*picture(d), white, 0, H) && count(*picture(d), amber, 20, 55) > count(*picture(bare), amber, 20, 55) + 100 && edges(d));
            for (const int part : {0, 5, 45, 100}) { auto l = tag(std::wstring(32, L'\u8AAD'), 0, 1); l.down = true; l.reboot = part; const auto q = columns(*picture(nm::sign(l), 1), amber, 20, 55); CHECK(edges(nm::sign(l), 1) && q.first >= 3 && q.second <= W - 4 && q.second > W - 60); }
        }
        t.down = false; t.ap = 8520; t.silent = true;
        CHECK(!count(*picture(nm::sign(t)), white, 0, H) && !count(*picture(nm::sign(t)), blue, 0, H) && count(*picture(nm::sign(t)), ink, 0, H) > 500);
        if (argc > 1) { save(argv[1], "1-over", *p); save(argv[1], "2-over-long", *picture(nm::sign(tag(std::wstring(12, L'\u8AAD') + L"0123456789", 12010, 12010)), 1)); }
    }
    {   // on the compass
        constexpr int line = int(nm::SignPainter::markLine);
        auto t = tag(L"\u7345\u5B50\u4E38", 8520, 10330);
        auto s = nm::onCompass(t);
        const auto p = picture(s, 3);
        const auto e = painter->extent(s, 3);
        CHECK(edges(s, 3) && e.anchor == W / 2 && e.left + e.right == W);
        CHECK(count(*p, blue, 4, 33) > 150 && !count(*p, white, 0, H) && !count(*p, amber, 0, H) && !count(*p, ink, line + 14, H));
        const auto mark = columns(*p, blue, 34, 58), name = columns(*p, blue, 0, 32);
        CHECK(mark.first == 118 && mark.second == 137 && name.second - name.first > 60 && std::abs(name.first + name.second - 255) <= 4);  // both about the middle
        CHECK(at(*p, 128, line).b > 200 && at(*p, 128 - 7, line).b < 60 && at(*p, 128 - 9, line).b > 200);       // a square in a frame, as an enemy's
        CHECK(count(*p, dark, 4, 33) > 100 && count(*p, dark, 34, 60) > 60);                                    // the rim, or a white sky would eat it
        CHECK(painter->said(s, 3) > 60 && painter->said(s, 3) < 90);
        for (const auto c : {L'\u8AAD', L'W', L'i'}) for (const int reboot : {-1, 100}) for (const int end : {-1, 0, 1}) {
            auto l = tag(std::wstring(32, c), 1, 1);
            l.down = reboot >= 0; l.reboot = reboot;
            auto q = nm::onCompass(l);
            q.end = end;
            CHECK(edges(q, 4) && painter->said(q, 4) <= (reboot < 0 ? 176 : 248));                             // the name gives way, never the per cent
        }
        t.down = true;
        const auto waits = picture(nm::onCompass(t), 3);
        CHECK(count(*waits, amber, 4, 33) > 150 && count(*waits, amber, 34, 58) > 100 && !count(*waits, blue, 0, H));
        const int bare = painter->said(nm::onCompass(t), 3);
        t.reboot = 45;
        const auto part = picture(nm::onCompass(t), 3);
        CHECK(painter->said(nm::onCompass(t), 3) > bare + 30 && *part != *waits);
        t.reboot = 46;
        CHECK(*picture(nm::onCompass(t), 3) != *part);
        t.down = false; t.reboot = -1;
        // Further round: a chevron that points outwards, at the end that extent() names, and the name inwards of it.
        for (const int end : {-1, 1}) {
            auto q = nm::onCompass(t);
            q.end = end;
            const auto r = picture(q, 3);
            const auto x = painter->extent(q, 3);
            CHECK(edges(q, 3) && (end > 0 ? x.right == W && x.anchor > W - 20 : x.left == 0 && x.anchor < 20));
            const auto tip = columns(*r, blue, line - 1, line + 2), arm = columns(*r, blue, line - 9, line - 6), text = columns(*r, blue, 0, 32);
            CHECK(end > 0 ? tip.second > arm.second + 4 && text.second <= tip.second + 6 && text.first < tip.first - 40 : tip.first < arm.first - 4 && text.first >= tip.first - 6 && text.second > tip.second + 40);
            if (argc > 1) save(argv[1], end > 0 ? "6-right" : "5-left", *r);
            q.bare = true;
            CHECK(edges(q, 3) && !count(*picture(q, 3), ink, 0, 30) && painter->extent(q, 3).width() < 40 && !painter->said(q, 3));
        }
        s.bare = true;
        CHECK(edges(s, 3) && !count(*picture(s, 3), ink, 0, 30) && count(*picture(s, 3), blue, 34, 58) == count(*p, blue, 34, 58));
        t.silent = true;
        CHECK(!count(*picture(nm::onCompass(t), 3), blue, 0, H) && count(*picture(nm::onCompass(t), 3), ink, 0, H) > 500);
        {   // How long a new name takes, and a new number: this runs between two frames. For the log, no check: other work runs beside the tests.
            Picture scratch;
            LARGE_INTEGER from{}, to{}, each{};
            QueryPerformanceFrequency(&each);
            double least[2]{1e9, 1e9};
            for (int i = 0; i < 200; ++i) {
                auto n = tag(L"\u7345\u5B50\u4E38" + std::to_wstring(i / 100), 1, 1);
                n.down = true; n.reboot = i % 100;
                QueryPerformanceCounter(&from);
                painter->paint(scratch, nm::onCompass(n), 3);
                QueryPerformanceCounter(&to);
                auto& l = least[i % 100 != 0];
                l = std::min(l, double(to.QuadPart - from.QuadPart) * 1e3 / double(each.QuadPart));
            }
            std::cout << "a new name: " << least[0] << " ms, a new number: " << least[1] << " ms\n";
        }
        if (argc > 1) {
            save(argv[1], "3-compass", *p); save(argv[1], "4-down", *part);
            auto l = tag(std::wstring(12, L'\u8AAD'), 1, 1); save(argv[1], "7-long", *picture(nm::onCompass(l), 4));
            l = tag(L"Raven_621", 1, 1); save(argv[1], "8-latin", *picture(nm::onCompass(l), 4));
        }
    }
    {   // the place
        const Pair eyes = pairAt(1);
        const auto slope = [](float y, float z) { return y / z; };
        std::array<nm::SignPlace, 3> all{};
        all[0] = {{0, 0, 100}, 128};
        nm::placeSigns(all, {}, eyes);
        CHECK(all[0].placed && !all[1].placed && all[0].point.x == 0 && all[0].point.z == 100);
        const auto low = [&](const nm::SignPlace& s) { return slope(s.point.y, s.point.z) - s.span.y * .5f; };
        CHECK(std::abs(low(all[0]) - .115f) < 1e-5f && std::abs(all[0].span.x - .07f) < 1e-5f && std::abs(all[0].span.y - .035f) < 1e-5f);
        all[0].foot = {0, 0, 1000};
        nm::placeSigns(all, {}, eyes);
        CHECK(all[0].placed && std::abs(low(all[0]) - .0115f) < 1e-5f && all[0].span.x < .07f && all[0].span.x > .055f);
        // Over the ring of a lock at the same AC, and not over one at another AC.
        const nm::Round ring{{0, 5, 1000}, .02f}, far_{{0, 5, 700}, .02f};
        nm::placeSigns(all, {&ring, 1}, eyes);
        CHECK(std::abs(low(all[0]) - .025f) < 1e-5f);
        nm::placeSigns(all, {&far_, 1}, eyes);
        CHECK(std::abs(low(all[0]) - .0115f) < 1e-5f);
        // Three friends in one line: one over the other. Side by side: each at its own height.
        all[1] = {{4, 0, 800}, 200}; all[2] = {{-3, 2, 900}, 128};
        nm::placeSigns(all, {}, eyes);
        for (int i = 0; i < 3; ++i) for (int j = 0; j < i; ++j)
            CHECK(all[i].placed && std::abs(slope(all[i].point.y, all[i].point.z) - slope(all[j].point.y, all[j].point.z)) > (all[i].span.y + all[j].span.y) * .5f - 1e-5f);
        all[1].foot.x = 300; all[2].foot.x = -300;
        nm::placeSigns(all, {}, eyes);
        for (const auto& s : all) CHECK(std::abs(low(s) - (s.foot.y + nm::signOverHead) / s.foot.z) < 1e-5f);
        all[0].foot = {0, 0, -100};
        nm::placeSigns(all, {}, eyes);
        CHECK(!all[0].placed && all[1].placed);
        // No bigger than the common limit, so nothing is made smaller on the way to the eyes.
        CHECK(nm::signSpan <= .14f);
        const Rect a = nm::signRect(0), b = nm::signRect(1, 78, 178), c = nm::signRect(5);
        CHECK(a.left == 0 && a.right == .5f && std::abs(a.top - 4 / 6.f) < 1e-6f && std::abs(a.bottom - 4.5f / 6) < 1e-6f && c.left == .5f && std::abs(c.top - 5 / 6.f) < 1e-6f && b.left > .5f && b.right < 1);
    }

    ComPtr<IDXGIFactory4> factory; ComPtr<IDXGIAdapter> warp; ComPtr<ID3D12Device> device; ComPtr<ID3D12CommandQueue> queue; ComPtr<ID3D12Fence> fence;
    const D3D12_COMMAND_QUEUE_DESC q{};
    CHECK(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))) &&
          SUCCEEDED(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))) && SUCCEEDED(device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue))) &&
          SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))));
    uint64_t mark = 0;
    const auto drain = [&] {
        const HANDLE done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        const bool ok = done && SUCCEEDED(queue->Signal(fence.Get(), ++mark)) && SUCCEEDED(fence->SetEventOnCompletion(mark, done)) && WaitForSingleObject(done, 10000) == WAIT_OBJECT_0;
        if (done) CloseHandle(done);
        return ok;
    };
    // The texels of one sign as the eyes find them.
    const auto read = [&](ID3D12Resource* texture, size_t slot, Picture& out) {
        ComPtr<ID3D12Resource> back; ComPtr<ID3D12CommandAllocator> allocator; ComPtr<ID3D12GraphicsCommandList> list;
        constexpr UINT pitch = nm::tile * nm::columns * 4, tall = nm::tile * nm::rows;
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_READBACK};
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; d.Width = UINT64(pitch) * tall; d.Height = d.DepthOrArraySize = d.MipLevels = 1; d.SampleDesc.Count = 1; d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&back))) ||
            FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))) ||
            FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list)))) return false;
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Transition = {texture, 0, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE};
        list->ResourceBarrier(1, &barrier);
        D3D12_TEXTURE_COPY_LOCATION from{}, to{};
        from.pResource = texture; to.pResource = back.Get(); to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        to.PlacedFootprint = {0, {DXGI_FORMAT_R8G8B8A8_UNORM, nm::tile * nm::columns, tall, 1, pitch}};
        list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        list->ResourceBarrier(1, &barrier);
        if (FAILED(list->Close())) return false;
        ID3D12CommandList* one[]{list.Get()};
        queue->ExecuteCommandLists(1, one);
        void* p{};
        if (!drain() || FAILED(back->Map(0, nullptr, &p))) return false;
        const Rect r = nm::signRect(slot);
        const size_t x = size_t(std::lround(r.left * nm::tile * nm::columns)), y = size_t(std::lround(r.top * tall));
        for (size_t i = 0; i < size_t(H); ++i) std::memcpy(out.data() + i * W, static_cast<const uint8_t*>(p) + (y + i) * pitch + x * 4, size_t(W) * 4);
        const D3D12_RANGE none{};
        back->Unmap(0, &none);
        return true;
    };
    {   // from the board to the eyes
        markertest::Fake game;
        game.game();
        game.player({0, 0, 0});
        game.camera({1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 0}, .785f);
        game.writable = true;
        (void)game.hud();
        markertest::code(game);
        markertest::Tree gauges{game, hudlist::Kind::gauge, 0x7FF410000000};
        gauges.set({});
        const uintptr_t chr = game.character(mate, 800, 1000), physics = 0x7FF400740000;
        game.poke<uint64_t>(markertest::Fake::enemyModules + mem::off::Mod_Physics, physics);
        game.poke(physics + mem::off::Phys_Orientation, mem::Quat{});
        const auto stand = [&](mem::Vec3 at_) { game.vec(physics + mem::off::Phys_Position, at_); };
        stand({6, 0, 200});
        // The scan module of the pilot's own AC.
        namespace sc = ac6::scan;
        constexpr uintptr_t module = 0x7FF400760000;
        for (const auto& k : sc::kSites) for (uint8_t i = 0; i < k.size; ++i) game.bytes[game.image + k.rva + i] = k.bytes[i];
        game.poke<uint64_t>(markertest::Fake::playerModules + sc::off::Mod_Scan, module);
        game.poke<uint64_t>(module, game.image + sc::rva::Vtable);
        game.poke<uint64_t>(module + sc::off::Mod_Owner, markertest::Fake::playerChr);
        const auto scanner = [&](float left, float wait) {
            game.poke<uint8_t>(module + sc::off::Kind, 0); game.poke(module + sc::off::Left, left); game.poke(module + sc::off::Wait, wait);
            game.poke<int>(module + sc::off::Cone, 120); game.poke(module + sc::off::Range, 500.f);
        };
        scanner(0, 0);
        game.poke(markertest::Fake::playerPhysics + mem::off::Phys_Orientation, mem::Quat{0, 1, 0, 0});            // an AC faces -Z of its own: here +Z
        nm::Source source(resolver, nullptr, nm::sideOf);
        source.logTo(keep, ticking);
        FakeDisplay display;
        XrTime now = 1'000'000'000;
        bool dial = true;
        std::optional<markercompass::Plane> plane;
        const auto eyes = [&] {
            Pair p = pairAt(now);
            for (auto& e : p.eye) { e.view.pose.orientation = {0, 0, 0, 1}; e.view.pose.position = e.optical.position; }
            p.panel = {{0, 0, 0, 1}, {0, 0, -2}};
            return p;
        };
        const auto turn = [&] {
            now += 13'333'333; clockNow += 13;
            source.capture(game, now);
            display.seen.clear();
            plane = dial ? markercompass::onBoard(eyes()) : std::nullopt;
            return source.prepare(display, eyes(), device.Get(), queue.Get(), plane);
        };
        const auto over = [&](size_t slot) { const auto top = nm::signRect(slot).top; std::vector<WorldMarker> out; for (const auto& m : display.seen) if (m.kind == MarkerKind::distance && m.image.crop.top == top && (m.image.crop.left >= .5f) == (slot % 2 == 1)) out.push_back(m); return out; };
        CHECK(!turn() && display.seen.empty());                                   // nobody flies with us
        friendtags::Tags tags{};
        tags[1] = tag(L"\u7345\u5B50\u4E38", 8520, 10330);
        tags[1].chr = chr; tags[1].handle = mate;
        friendtags::board().put(tags);
        // One mark, on the compass, in the friend's direction. At the AC nothing.
        CHECK(turn() && display.seen.size() == 1 && over(1).size() == 1);
        auto m = display.seen[0];
        const auto spot = [&](const WorldMarker& w) {                             // where on the compass its middle is, pixels
            const auto uv = eyes().eye[0].project(w.point), zero = eyes().eye[0].project(plane->at), one = eyes().eye[0].project(plus(plane->at, plane->across));
            return (uv->x - zero->x) / (one->x - zero->x);
        };
        CHECK(m.kind == MarkerKind::distance && m.id && m.over == 1 && m.hangs() && std::abs(spot(m) - std::atan2(6.f, 200.f) / hudaim::kDegree * markercompass::degree) < .1f);
        MarkerFrame frame;
        frame.build(eyes(), display.seen);
        CHECK(frame.draws(now, 0).size() == 1 && frame.draws(now, 1).size() == 1 && frame.draws(now, 0)[0].over == 1);
        auto got = std::make_unique<Picture>();
        CHECK(read(display.texture, 1, *got) && *got == *picture(nm::onCompass(tags[1]), 1));
        for (const size_t i : {0, 2, 3, 4, 5}) CHECK(read(display.texture, i, *got) && !count(*got, ink, 0, H));
        // No compass to be seen: nothing at all.
        dial = false;
        CHECK(!turn() && display.seen.empty());
        dial = true;
        // It goes with the AC in the same frame, near or far. The AP is not said, and changes nothing.
        stand({-4, 12, 5});
        tags[1].ap = 3000;
        friendtags::board().put(tags);
        CHECK(turn() && display.seen.size() == 1 && std::abs(spot(display.seen[0]) - std::atan2(-4.f, 5.f) / hudaim::kDegree * markercompass::degree) < .1f);
        CHECK(read(display.texture, 1, *got) && *got == *picture(nm::onCompass(tags[1]), 1));
        // Behind the pilot: at the end, with a chevron, in the same frame.
        stand({30, 0, -100});
        CHECK(turn() && display.seen.size() == 1 && spot(display.seen[0]) > 380 && spot(display.seen[0]) < markercompass::edge);
        auto ended = nm::onCompass(tags[1]);
        ended.end = 1;
        CHECK(read(display.texture, 1, *got) && *got == *picture(ended, 1));
        // Shot down: amber, and the per cent as soon as it is known.
        stand({6, 0, 200});
        tags[1].down = true;
        friendtags::board().put(tags);
        CHECK(turn() && display.seen.size() == 1 && read(display.texture, 1, *got) && *got == *picture(nm::onCompass(tags[1]), 1) && count(*got, amber, 0, H) > 200);
        tags[1].reboot = 45;
        friendtags::board().put(tags);
        CHECK(turn() && display.seen.size() == 1 && read(display.texture, 1, *got) && *got == *picture(nm::onCompass(tags[1]), 1));
        tags[1].down = false; tags[1].reboot = -1; tags[1].ap = 8520;
        friendtags::board().put(tags);
        // A scan of the pilot's own: the name and the bar over the AC, and gone when the scan is.
        const auto scanned = [&](float wait, float shows, bool automatic) {       // how many frames it was there, and the strongest
            std::pair<int, float> out{};
            for (float left = shows; left > -.3f;) {
                scanner(std::max(left, 0.f), std::max(wait, 0.f));
                if (automatic) source.autoScan();
                (void)turn();
                for (const auto& s : over(friendtags::kMost + 1)) { ++out.first; out.second = std::max(out.second, s.over); }
                (wait > 0 ? wait : left) -= .013f;
            }
            return out;
        };
        CHECK(turn() && display.seen.size() == 1);
        auto told = scanned(.4f, 3, false);
        CHECK(told.first > 215 && told.first < 235 && told.second == 1);
        CHECK(turn() && display.seen.size() == 1);
        CHECK(!scanned(.4f, 3, true).first);                                      // AUTO SCAN's own
        clockNow += 2000;
        CHECK(scanned(.4f, 3, false).first > 215);
        // Its AC is not in this game, but its owner tells where it is: on the compass as before, and the scan writes nothing in the air.
        {
            auto away = tags;
            away[1].chr = 0; away[1].heard = true; away[1].at = {6, 0, 200};
            friendtags::board().put(away);
            CHECK(turn() && display.seen.size() == 1 && over(1).size() == 1 && std::abs(spot(display.seen[0]) - std::atan2(6.f, 200.f) / hudaim::kDegree * markercompass::degree) < .1f);
            CHECK(!scanned(.4f, 3, false).first && display.seen.size() == 1);
            friendtags::board().put(tags);
        }
        stand({6, 0, 600});
        CHECK(!scanned(.4f, 3, false).first);                                     // too far
        stand({6, 0, 200});
        scanner(3, 0);
        for (int i = 0; i < 20; ++i) CHECK(turn());
        CHECK(over(friendtags::kMost + 1).size() == 1);
        m = over(friendtags::kMost + 1)[0];
        CHECK(!m.hangs() && m.over == 1 && std::abs(m.point.x - 6) < 1e-3f && std::abs(m.point.z - 200) < 1e-3f && std::abs(m.point.y / 200 - m.span.y * .5f - nm::signOverHead / 200) < 1e-5f);
        CHECK(read(display.texture, friendtags::kMost + 1, *got) && *got == *picture(nm::sign(tags[1]), 0));
        // Locked with the button on: over the ring that stands there. The blue ring is the first mark.
        allylock::board().friends({mate, 0, 0});
        CHECK(allylock::board().press());
        stand({0, 0, 400});
        game.lockOn(mate, {0, 5, 400});
        for (int i = 0; i < 3; ++i) CHECK(turn());
        CHECK(display.seen.size() == 3 && display.seen[0].kind == MarkerKind::enemyLock);
        CHECK(std::abs(display.seen[2].point.y / 400 - display.seen[2].span.y * .5f - (5.f / 400 + nm::clearance(display.seen[0]))) < 1e-5f);
        game.release();
        allylock::board().off();
        scanner(0, 0);
        for (int i = 0; i < 3; ++i) CHECK(turn());
        // Another character at the address, gone from the board: nothing.
        game.character(mate + 1, 800, 1000);
        CHECK(!turn() && display.seen.empty());
        game.character(mate, 800, 1000);
        CHECK(turn());
        {   // ALLY TAG: the name is there without a scan, as large near by as far away, and fainter behind what the scene has before it.
            const auto one = [&] { return over(friendtags::kMost + 1); };
            const auto settle = [&](mem::Vec3 at_) { stand(at_); for (int i = 0; i < 20; ++i) (void)turn(); const auto all = one(); return all.size() == 1 ? all[0] : WorldMarker{}; };
            CHECK(!settle({60, 0, 200}).id);
            source.allyTags(true);
            int until = 0;
            for (float last = 0; until < 40 && last < 1; ++until) { CHECK(turn() && one().size() <= 1); if (one().size() == 1) { CHECK(one()[0].dim > last && !one()[0].over); last = one()[0].dim; } }
            CHECK(until > 12 && until < 19);                                      // a fifth of a second
            const auto a = settle({60, 0, 200}), b = settle({900, 0, 3000});
            CHECK(a.id && a.dim == 1 && !a.over && !a.hangs() && a.image.visible[0] && a.image.visible[1] && b.dim == 1 && std::abs(a.span.x - b.span.x) < 1e-6f && std::abs(a.span.y - .8f * nm::signSpan * H / W) < 1e-6f);
            MarkerFrame both;
            both.build(eyes(), display.seen);
            for (int e : {0, 1}) { const auto d = both.draws(now, e); CHECK(std::count_if(d.begin(), d.end(), [&](const MarkerDraw& x) { return x.id == b.id && x.dim == 1 && !x.over; }) == 1); }
            CHECK(std::abs(settle({0, 0, 300}).dim - .6f) < .01f);                // in the middle of the pilot's circle
            CHECK(std::abs(settle({9, -8, 9}).dim - .6f) < .1f);  // right beside the pilot
            CHECK(settle({60, 0, 200}).dim == 1);
            scanner(3, 0);                                                        // his own scan: through everything, and no larger
            for (int i = 0; i < 20; ++i) CHECK(turn());
            CHECK(one().size() == 1 && one()[0].over == 1 && one()[0].span.x == a.span.x);
            scanner(0, 0);
            CHECK(turn() && one().size() == 1 && !one()[0].over && one()[0].dim == 1);
            auto shot = tags;
            shot[1].down = true; shot[1].reboot = 45;
            friendtags::board().put(shot);
            for (int i = 0; i < 3; ++i) CHECK(turn());
            CHECK(one().size() == 1 && read(display.texture, friendtags::kMost + 1, *got) && *got == *picture(nm::sign(shot[1]), 1));
            dial = false;                                                         // a film, a menu, before the sortie: at once, and from the start again
            CHECK(!turn() && display.seen.empty());
            dial = true;
            CHECK(turn() && one().size() == 1 && one()[0].dim < .1f);
            shot[1].chr = 0; shot[1].heard = true; shot[1].at = {60, 0, 200};      // no AC of it here
            friendtags::board().put(shot);
            for (int i = 0; i < 3; ++i) CHECK(turn() && one().empty());
            friendtags::board().put(tags);
            CHECK(settle({60, 0, 200}).dim == 1);
            source.allyTags(false);
            for (int i = 0; i < 17; ++i) CHECK(turn());
            CHECK(one().empty() && display.seen.size() == 1);
            CHECK(nm::quiet(200, 1, 1) == 1 && nm::quiet(200, -.01f, 1) == .4f && nm::quiet(200, .01f, 1) > .6f && nm::quiet(200, .02f, 1) == 1 && nm::quiet(5, 1, 1) == .6f && nm::quiet(200, 1, 0) == .6f);
        }
        {   // Two more in the same frame: one picture is drawn a frame, and nobody is seen with a picture that is not theirs.
            auto more = tags;
            for (const size_t i : {size_t(0), size_t(2)}) { more[i] = tag(i ? L"Finch" : L"Heron", 5000, 9000); more[i].chr = chr; more[i].handle = mate; }
            friendtags::board().put(more);
            size_t before = 1;
            for (int n = 0; n < 6; ++n) {
                CHECK(turn() && display.seen.size() >= before && display.seen.size() <= before + 1);
                before = display.seen.size();
                for (const size_t i : {size_t(0), size_t(1), size_t(2)}) for (const auto& s : over(i)) {
                    auto bare = nm::onCompass(more[i]);
                    bare.bare = s.across.x < 20 * plane->across.x;
                    CHECK(read(display.texture, i, *got) && *got == *picture(bare, i));
                }
            }
            CHECK(display.seen.size() == 3);                                      // all in one place: one name, three marks
            int names = 0;
            for (const auto& s : display.seen) names += s.across.x > 30 * plane->across.x;
            CHECK(names == 1);
        }
        friendtags::board().put({});
        CHECK(!turn() && display.seen.empty());
        const auto has = [&](const char* what) { return std::any_of(lines.begin(), lines.end(), [&](const auto& l) { return l.find(what) != std::string::npos; }); };
        CHECK(has("kind=friend") && has("scan by=pilot range=500 cone=120 kind=0 wait=0.40 shows=3.0 friends=1") && has("scan by=auto") && has("friends compass=1 names=1 down=0 ends=1 over=0") && has("compass=1 names=1 down=1") && has("over=1"));
        CHECK(drain());
    }
    std::cout << "marker_sign ok\n";
}
