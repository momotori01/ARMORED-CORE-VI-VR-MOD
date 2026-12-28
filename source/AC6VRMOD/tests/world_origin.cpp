// tests/world_origin.cpp: src/ac6_origin.hpp against a world laid out as it was read in the game on 2026-12-23.
#include "../src/ac6_origin.hpp"
#include <cstdio>
#include <cstring>
#include <vector>
using namespace ac6;
namespace {
int failed = 0;
void check(bool ok, const char* what) { if (!ok) { std::printf("FAILED: %s\n", what); ++failed; } }
constexpr uintptr_t kBase = 0x140000000, kField = 0x7FF410000000, kWorld = 0x7FF420000000, kTable = 0x7FF430000000, kInfos = 0x7FF440000000;
struct Fake final : mem::Memory {
    struct Piece { uintptr_t at; std::vector<uint8_t> bytes; };
    std::vector<Piece> pieces;
    void add(uintptr_t at, size_t size) { pieces.push_back({at, std::vector<uint8_t>(size)}); }
    uint8_t* find(uintptr_t a, size_t n) { for (auto& p : pieces) if (a >= p.at && a + n <= p.at + p.bytes.size()) return p.bytes.data() + (a - p.at); return nullptr; }
    bool read(uintptr_t a, void* out, size_t n) const noexcept override { const auto* p = const_cast<Fake*>(this)->find(a, n); if (p) std::memcpy(out, p, n); return p != nullptr; }
    bool write(uintptr_t a, const void* in, size_t n) const noexcept override { auto* p = const_cast<Fake*>(this)->find(a, n); if (p) std::memcpy(p, in, n); return p != nullptr; }
    uintptr_t base() const noexcept override { return kBase; }
    template<class T> void set(uintptr_t a, T v) { check(write(a, &v, sizeof v), "the fake has that place"); }
};
}  // namespace
int main() {
    Fake m; m.add(kBase + 0x4E139A8, 8); m.add(kField, 0x2C0); m.add(kWorld, 0x43D8); m.add(kTable, 56 * 0x740); m.add(kInfos, 56 * 0x100);
    check(!origin::now(m), "no field area, no origin");
    m.set(kBase + 0x4E139A8, kField); m.set(kField + 0x18, kWorld); m.set<int32_t>(kWorld + 0x43C8, 56); m.set(kWorld + 0x43D0, kTable);
    for (uint32_t i = 0; i < 56; ++i) { m.set(kTable + 0x740 * i + 8, kInfos + 0x100 * i); m.set<uint32_t>(kInfos + 0x100 * i + 8, i << 16); }
    m.set<uint32_t>(kField + 0x28, ~0u); check(!origin::now(m), "no block, no origin");
    m.set<uint32_t>(kField + 0x28, 30u << 16); check(!origin::now(m), "a block that is not loaded says nothing");
    const uintptr_t info = kInfos + 0x100 * 30; m.set<uint8_t>(info + 0xA1, 1);
    auto o = origin::now(m); check(o && o->x == 0 && o->y == 0 && o->z == 0, "loaded, not moved");
    // Mission 7920 as recorded: the own AC starts at (8035, 2824, -6934) on the map and is read at (99, 8, -22) in memory.
    m.set(info + 0x60, mem::Vec3{-31 * 256.F, -11 * 256.F, 27 * 256.F}); o = origin::now(m);
    check(o && 99 + o->x == 8035 && 8 + o->y == 2824 && -22 + o->z == -6934, "memory + now() = the place on the map");
    m.set<uint32_t>(kField + 0x28, 5u << 16); m.set<uint8_t>(kInfos + 0x500 + 0xA1, 1); o = origin::now(m); check(o && o->x == 0, "another mission, another block");
    m.set<uint32_t>(kField + 0x28, 30u << 16); m.set(info + 0x60, mem::Vec3{100, 0, 0}); check(!origin::now(m), "not a step of the game's");
    m.set(info + 0x60, mem::Vec3{std::nanf(""), 0, 0}); check(!origin::now(m), "not a number");
    m.set(info + 0x60, mem::Vec3{256, 0, 0}); m.set<int32_t>(kWorld + 0x43C8, 1 << 20); check(!origin::now(m), "a count that cannot be");
    if (!failed) std::puts("world_origin ok");
    return failed != 0;
}
