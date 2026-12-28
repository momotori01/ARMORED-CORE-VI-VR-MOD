// What stands at an ally that may be locked (BACKLOG 55): blue and ALLY while the button is on, nothing while it is off, and
// the game's own sight never comes back to the flat HUD in between. A folder as the argument: the pictures, for a human.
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
#define CHECK(x) do { if (!(x)) { std::cerr << "marker_ally line " << __LINE__ << ": " << #x << "\n"; return 1; } } while (false)
namespace {
using Tile = std::array<uint32_t, nm::tile * nm::tile>;
struct Rgba { int r, g, b, a; };
Rgba at(const Tile& t, int x, int y) { const auto p = t[size_t(y) * nm::tile + size_t(x)]; return {int(p & 255), int(p >> 8 & 255), int(p >> 16 & 255), int(p >> 24)}; }
std::unique_ptr<Tile> painted(const nm::Widget& w) { auto t = std::make_unique<Tile>(); nm::paint(*t, w); return t; }
bool red(Rgba p) { return p.a > 120 && p.r > 150 && p.b < 110; }
bool blue(Rgba p) { return p.a > 200 && p.b > 200 && p.r < 90; }
template <class Is> int count(const Tile& t, Is is, int left, int top, int right, int bottom) {
    int n = 0;
    for (int y = top; y < bottom; ++y) for (int x = left; x < right; ++x) n += is(at(t, x, y));
    return n;
}
constexpr int full = int(nm::tile), c = full / 2;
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
    unsigned calls{};
    bool prepareMarkers(const Pair&, ID3D12Resource*, std::span<const WorldMarker> all) { ++calls; seen.assign(all.begin(), all.end()); markerTally.eyes += 2; return true; }
};
constexpr uint64_t foe = 0x10001234, ally = 0x10000777, second = 0x10000778;
uintptr_t resolver(const mem::Memory& m, uint64_t handle) noexcept { return targets::confirmed(m, markertest::Fake::enemyChr, handle); }
std::vector<std::string> lines;
void keep(const char* line) noexcept { if (std::string(line).starts_with("markers: now ")) lines.emplace_back(line); }
void save(const std::string& folder, const char* name, const nm::Widget& w) {   // over a dark red, as the screen of the switch
    const auto t = painted(w);
    std::ofstream f(folder + "/" + name + ".ppm", std::ios::binary);
    f << "P6\n" << full * 2 << " " << full << "\n255\n";
    for (int y = 0; y < full; ++y) for (int ground = 0; ground < 2; ++ground) for (int x = 0; x < full; ++x) {
        const auto p = at(*t, x, y);
        const int back[2][3]{{70, 12, 10}, {150, 160, 170}}, own[3]{p.r, p.g, p.b};
        for (int k = 0; k < 3; ++k) f.put(char(std::min(255, own[k] + back[ground][k] * (255 - p.a) / 255)));
    }
}
}  // namespace

int main(int argc, char** argv) {
    {   // the pictures
        nm::Widget w{700, -1};
        const auto enemyTile = painted(w);
        w.ally = true;
        const auto t = painted(w);
        w.locks = 12;
        const auto many = painted(w);
        nm::Widget pip{400, -1, nm::Look::other};
        const auto pale = painted(pip);
        pip.ally = true;
        const auto other = painted(pip);
        pip.locks = 3;
        const auto otherMany = painted(pip);
        for (const auto* p : {t.get(), many.get(), other.get(), otherMany.get()}) {
            for (int i = 0; i < full; ++i) CHECK(!at(*p, i, 0).a && !at(*p, i, full - 1).a && !at(*p, 0, i).a && !at(*p, full - 1, i).a);
            for (const auto v : *p) CHECK((v & 255) <= v >> 24 && (v >> 8 & 255) <= v >> 24 && (v >> 16 & 255) <= v >> 24);
        }
        CHECK(count(*enemyTile, red, 0, 0, full, full) > 200 && !count(*enemyTile, blue, 0, c + 38, full, full));
        CHECK(!count(*t, red, 0, 0, full, full) && !count(*other, red, 0, 0, full, full));
        const int d = int(nm::ringRadius * .7071f), r = int(nm::ringRadius);
        for (auto [x, y] : {std::pair{c + d, c - d}, {c - d - 1, c + d}, {c + r, c}, {c, c - r - 1}, {c, c}}) CHECK(blue(at(*t, x, y)));
        // The word, in place of the lowest tick, clear of the ring.
        CHECK(count(*t, blue, 0, c + 40, full, c + 61) > 350 && !at(*t, c, c + r).a);
        CHECK(!count(*t, blue, 0, c + 62, full, full));
        // Whatever is not the ring or the word is the same as at an enemy: the AP arc.
        for (int y = 1; y < c - 46; ++y) for (int x = 1; x < full - 1; ++x) CHECK((*t)[size_t(y) * nm::tile + size_t(x)] == (*enemyTile)[size_t(y) * nm::tile + size_t(x)]);
        // With a number beside it both can be read: a column without ink between them.
        CHECK(count(*many, red, 88, c + 34, full, full) > 60 && !count(*many, red, 0, c + 34, 86, full));
        CHECK(!count(*many, blue, 87, c + 47, full, full) && count(*many, blue, 0, c + 47, 86, full) > 200);
        CHECK(blue(at(*other, c, c)) && !blue(at(*pale, c, c)) && count(*other, blue, 0, c + 12, full, c + 33) > 350);
        CHECK(count(*otherMany, red, 0, c + 10, full, c + 31) > 40 && count(*otherMany, blue, 0, c + 36, full, c + 57) > 350);
    }
    auto& board = allylock::board();
    CHECK(nm::sideOf(foe) == nm::Side::enemy && nm::sideOf(ally) == nm::Side::enemy);     // no squad: nobody is an ally
    board.friends({ally, second, 0});
    CHECK(nm::sideOf(foe) == nm::Side::enemy && nm::sideOf(ally) == nm::Side::gone && nm::sideOf(0) == nm::Side::enemy);
    CHECK(board.press() && nm::sideOf(ally) == nm::Side::ally && nm::sideOf(second) == nm::Side::ally && nm::sideOf(foe) == nm::Side::enemy);
    board.off();

    ComPtr<IDXGIFactory4> factory; ComPtr<IDXGIAdapter> warp; ComPtr<ID3D12Device> device; ComPtr<ID3D12CommandQueue> queue; ComPtr<ID3D12Fence> fence;
    const D3D12_COMMAND_QUEUE_DESC q{};
    CHECK(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))) &&
          SUCCEEDED(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))) && SUCCEEDED(device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue))) &&
          SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))));
    markertest::Fake game;
    game.game();
    game.player({0, 0, 0});
    game.camera({1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 0}, .785f);
    game.writable = true;
    (void)game.hud();
    markertest::code(game);
    markertest::Tree gauges{game, hudlist::Kind::gauge, 0x7FF410000000};
    gauges.set({});
    markertest::Candidates sight{game};
    using lockhud::State;
    {
        nm::Source source(resolver, nullptr, nm::sideOf);
        source.logTo(keep);
        source.hideFlatSight(true);
        FakeDisplay display;
        XrTime now = 1'000'000'000;
        const auto turn = [&] { now += 13'333'333; source.capture(game, now); display.seen.clear(); return source.prepare(display, pairAt(now), device.Get(), queue.Get()); };
        const auto tile = [&] { const auto e = source.take(now); return e ? nm::Source::lockTile(*e) : nm::Widget{}; };
        // An enemy, as ever. Two frames prove that the way to the eyes is there: the game's own sight goes.
        game.lockOn(foe, {0, 2, 150});
        for (int i = 0; i < 3; ++i) CHECK(turn() && display.seen.size() == 1 && !tile().ally);
        CHECK(source.flatSight() == State::hidden);
        // An ally with the switch on: the same place and the same way, in blue.
        board.press();
        game.lockOn(ally, {5, 2, 90});
        CHECK(turn() && display.seen.size() == 1 && display.seen[0].kind == MarkerKind::enemyLock && display.seen[0].point.x == 5 && tile().ally);
        CHECK(source.flatSight() == State::hidden && game.hudFrame(true, 960, 545, 90) == 0);
        // Off: gone with the next frame, while the game still holds the lock. No red ring, and nothing on the flat HUD.
        board.off();
        for (int i = 0; i < 20; ++i) CHECK(!turn() && display.seen.empty() && source.flatSight() == State::hidden && game.hudFrame(true, 960, 545, 90) == 0);
        // The game lets go, and locks an enemy: there at once.
        game.release();
        CHECK(!turn());
        game.lockOn(foe, {0, 2, 150});
        CHECK(turn() && display.seen.size() == 1 && !tile().ally && source.flatSight() == State::hidden);
        CHECK(lines.size() >= 4 && lines[0].find(" side=") == std::string::npos);
        CHECK(std::any_of(lines.begin(), lines.end(), [](const auto& l) { return l.find(" side=ally tick=") != std::string::npos; }) &&
              std::any_of(lines.begin(), lines.end(), [](const auto& l) { return l.find(" side=ally-off tick=") != std::string::npos; }));
        // Not locked, but in the fire control's list, which an ally only is while the switch is on.
        game.release();
        game.character(ally, 800, 1000);
        sight.set({{ally, {-8, 1, 120}, 120}});
        CHECK(!turn() && source.take(now)->others == 1);                      // off: known, and not drawn
        board.press();
        CHECK(turn() && display.seen.size() == 1 && display.seen[0].kind == MarkerKind::health);
        const auto e = source.take(now);
        CHECK(e && e->others == 1 && e->other[0].side == nm::Side::ally && nm::otherWidget(e->other[0]).ally && nm::otherWidget(e->other[0]).armor == 800);
        // How large it is goes along with the mark, for what stands before it: nothing for an AC, the game's own radius for a machine.
        CHECK(e->other[0].body == 0 && display.seen[0].body == 0);
        game.machine(25);
        CHECK(turn() && display.seen[0].kind == MarkerKind::health && display.seen[0].body == 25);
        game.lockOn(ally, {5, 2, 90});
        CHECK(turn() && display.seen[0].kind == MarkerKind::enemyLock && display.seen[0].body == 25);
        const auto chr = resolver(game, ally);
        CHECK(chr && targets::girth(game, chr) == 25 && targets::girth(game, 0) == 0);
        for (const float off : {0.f, -1.f, 301.f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
            game.machine(off);
            CHECK(targets::girth(game, chr) == 0);
        }
        game.machine(25);
        game.poke<int32_t>(chr + targets::off::Chr_NpcId, 1);                 // the row belongs to another one
        CHECK(targets::girth(game, chr) == 0 && turn() && display.seen[0].body == 0);
        game.machine(25);
        game.poke<uint64_t>(chr, game.image + mem::rva::PlayerInsVtable);
        CHECK(targets::girth(game, chr) == 0);
        game.release();
        // The ally leaves the squad: another character of that number is nobody's friend.
        board.friends({});
        CHECK(turn() && display.seen.size() == 1 && source.take(now)->other[0].side == nm::Side::enemy);
        CHECK(SUCCEEDED(queue->Signal(fence.Get(), 1)));
        const HANDLE done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        CHECK(done && SUCCEEDED(fence->SetEventOnCompletion(1, done)) && WaitForSingleObject(done, 10000) == WAIT_OBJECT_0);
        CloseHandle(done);
    }
    {   // A waypoint at the locked enemy: above the ring and its arcs, at the same distance, the same in both eyes.
        const Pair eyes = pairAt(5'000'000'000);
        const auto place = [&](Vec at, bool way) {
            WorldMarker m{way ? MarkerKind::goal : MarkerKind::enemyLock, 9, at, {eyes.time, nm::tileRect(way ? nm::goalTile : 0), {true, true}}};
            const float size = way ? nm::goalSpan : nm::span(at.z);
            m.span = {size, size};
            return m;
        };
        const auto above = [](const WorldMarker& m) { return m.point.y / m.point.z; };
        for (const float far_ : {30.f, 140.f, 900.f}) {
            const auto lock = place({0, 0, far_}, false);
            const float half = lock.span.y * .5f, clear = half * (nm::staggerRadius + 4) / 64;
            CHECK(clear < half && clear > half * nm::staggerRadius / 64);
            auto way = place({0, 0, far_}, true);
            nm::standClear(way, lock, eyes);
            CHECK(std::abs(above(way) - clear) < 1e-5f && way.point.x == 0 && way.point.z == far_ && way.span.y == nm::goalSpan);
            way = place({clear * .6f * far_, -.004f * far_, far_}, true);       // aside of the middle: on the circle
            nm::standClear(way, lock, eyes);
            CHECK(std::abs(above(way) - clear * .8f) < 1e-5f && std::abs(way.point.x - clear * .6f * far_) < 1e-4f);
            for (const Vec at : {Vec{0, clear * 1.5f * far_, far_}, Vec{clear * 1.1f * far_, 0, far_}, Vec{0, -clear * 1.1f * far_, far_}, Vec{0, 0, -far_}}) {
                way = place(at, true);                                          // above it already, elsewhere, behind: left alone
                nm::standClear(way, lock, eyes);
                CHECK(way.point.x == at.x && way.point.y == at.y && way.point.z == at.z);
            }
        }
    }
    {   // The same in the add-on's own path. The lock is where the waypoint is; one far aside stays at its place.
        game.release();
        gauges.set({});
        sight.set({});
        markertest::wayCode(game);
        game.player({0, 0, 0});
        markertest::Tree list{game, hudlist::Kind::waypoint, 0x7FF440000000};
        list.set({{1, {0, 2, 150}}, {2, {90, 2, 150}}});
        markertest::Way at{game, list.entry(0), 101, 1, 1, 0}, aside{game, list.entry(1), 101, 1, 1, 0};
        nm::Source source(resolver, nullptr, nm::sideOf);
        source.placeWith(markertest::fakePlace);
        FakeDisplay display;
        const XrTime now = 9'000'000'000;
        const auto turn = [&](XrTime time) { source.capture(game, time); display.seen.clear(); return source.prepare(display, pairAt(time), device.Get(), queue.Get()); };
        CHECK(turn(now) && display.seen.size() == 2 && display.seen[0].point.y == 2 && display.seen[1].point.x == 90);
        game.lockOn(foe, {0, 2, 150});
        CHECK(turn(now + 13'333'333) && display.seen.size() == 3 && display.seen[0].kind == MarkerKind::enemyLock);
        const float half = display.seen[0].span.y * .5f;
        CHECK(display.seen[1].point.y / 150 > 2.f / 150 + half * .9f && display.seen[1].point.y / 150 < 2.f / 150 + half && display.seen[1].point.x == 0 && display.seen[1].point.z == 150);
        CHECK(display.seen[2].point.x == 90 && display.seen[2].point.y == 2);
        // Not locked: clear of the smaller gauge in the same way. An enemy far behind it, in the same direction, has nothing to do with it.
        game.release();
        game.character(foe, 800, 1000);
        game.machine(3);
        sight.set({{foe, {0, 2, 150}, 150}});
        CHECK(turn(now + 2 * 13'333'333) && display.seen.size() == 3 && display.seen[0].kind == MarkerKind::health && display.seen[1].kind == MarkerKind::goal);
        const float less = display.seen[0].span.y * .5f;                      // `small` is a word of windows.h
        CHECK(less < half && display.seen[1].point.y / 150 > 2.f / 150 + less * .9f && display.seen[1].point.y / 150 < 2.f / 150 + less && display.seen[1].point.z == 150);
        CHECK(display.seen[2].point.x == 90 && display.seen[2].point.y == 2);
        sight.set({{foe, {0, 4, 300}, 300}});
        CHECK(turn(now + 3 * 13'333'333) && display.seen.size() == 3 && display.seen[0].point.z == 300 && display.seen[1].point.y == 2);
        const std::array<WorldMarker, 2> two{WorldMarker{MarkerKind::health, 1, {0, 0, 100}}, WorldMarker{MarkerKind::health, 2, {0, 0, 130}, {}, {}, 30}};
        CHECK(nm::markAt({0, 5, 100}, two) == &two[0] && nm::markAt({0, 20, 118}, two) == &two[1] && !nm::markAt({0, 0, 170}, two) && !nm::markAt({}, {}));
        CHECK(SUCCEEDED(queue->Signal(fence.Get(), 2)));
        const HANDLE done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        CHECK(done && SUCCEEDED(fence->SetEventOnCompletion(2, done)) && WaitForSingleObject(done, 10000) == WAIT_OBJECT_0);
        CloseHandle(done);
    }
    if (argc > 1) {
        nm::Widget w{700, -1}; w.stagger = 300;
        save(argv[1], "1-enemy", w); w.ally = true; save(argv[1], "2-ally", w); w.locks = 4; w.next = 600; save(argv[1], "3-ally-multi", w);
        nm::Widget o{400, -1, nm::Look::other}; save(argv[1], "4-enemy-free", o); o.ally = true; save(argv[1], "5-ally-free", o); o.locks = 2; save(argv[1], "6-ally-free-multi", o);
    }
    std::cout << "marker_ally ok\n";
}
