// src/fog_copies.hpp: which of the fog's volumes the replay need not copy.
#include "fog_copies.hpp"
#include <functional>
#include <iostream>
using namespace ac6::fogcopies;
static int failed;
#define CHECK(x) do { if (!(x)) { std::cout << "FAIL " << __LINE__ << ": " #x "\n"; ++failed; } } while (0)

constexpr uint32_t W = 0x8, R = 0x40, P = 0xC0;
static char mem[32];
static const void* at(int i) { return &mem[i]; }
enum { Lut, Fog, SumA, SumB, SunNow, SunOld, SunRaw, SunSoft, FogNow, FogOld, Ao, Kept };

static std::vector<Volume> set() {
    return {{at(Lut), 16, 16, 16, 10, P}, {at(Fog), 240, 136, 50, 10, P}, {at(SumA), 240, 136, 48, 42, W}, {at(SumB), 240, 136, 48, 42, W},
            {at(SunNow), 240, 136, 48, 61, P}, {at(SunOld), 240, 136, 48, 61, P}, {at(SunRaw), 240, 136, 50, 61, P}, {at(SunSoft), 240, 136, 50, 61, P},
            {at(FogNow), 240, 136, 48, 54, P}, {at(FogOld), 240, 136, 48, 54, P}, {at(Ao), 1280, 720, 1, 28, P}};
}
struct Step { int what; uint32_t state; Pass pass; };
static std::vector<Step> frame() {
    const auto to = [](int v, uint32_t s) { return Step{v, s, Pass::None}; };
    const auto run = [](Pass p) { return Step{-1, 0, p}; };
    return {run(Pass::Clear), to(SunNow, W), to(SunRaw, W), run(Pass::Shadow), to(SunNow, R), to(SunRaw, P), to(SunSoft, W), run(Pass::Filter), to(SunSoft, P),
            run(Pass::Lamps), run(Pass::Lamps), to(FogNow, W), run(Pass::Scatter), to(FogNow, R), to(Fog, W), run(Pass::Solve), to(Fog, P)};
}
static bool play(Watch& w, const std::vector<Step>& steps, int frames = 1, std::vector<Volume> all = set()) {
    bool changed = false;
    for (int i = 0; i < frames; ++i) {
        w.begin(all);
        for (const Step& s : steps) s.what < 0 ? w.ran(s.pass) : w.moved(at(s.what), s.state);
        changed |= w.end();
    }
    return changed;
}

int main() {
    CHECK(passOf("N:\\x\\SkySimulation\\GXVolumetricFog_ClearDensityAndLightBuffer.cpo.pdb") == Pass::Clear);
    CHECK(passOf("SkySimulation/GXVolumetricFog_DirLightShadowReproj") == Pass::Shadow);
    CHECK(passOf("GXVolumetricFog_DirLightShadow[A].cpo.pdb") == Pass::Shadow);
    CHECK(passOf("GXVolumetricFog_DirLightShadowPostFilter.cpo") == Pass::Filter);
    CHECK(passOf("GXVolumetricFog_WriteLocalLightSpot") == Pass::Lamps && passOf("GXVolumetricFog_WriteLocalDensityBox") == Pass::Lamps);
    CHECK(passOf("GXVolumetricFog_WriteInScatteringPreShadowed") == Pass::Scatter && passOf("GXVolumetricFog_SolveVolumetricFog") == Pass::Solve);
    CHECK(passOf("GXVolumetricFog_SceneComposite.ppo.pdb") == Pass::None && passOf("") == Pass::None && passOf("a/ClearDensityAndLightBuffer") == Pass::None);
    CHECK(passOf("SkySimulation/GXFogVolume_WriteInjectingDensity.cpo.pdb") == Pass::Inject && passOf("SkySimulation/GXFogVolume.ppo.pdb") == Pass::None);
    CHECK(!(uint32_t(Pass::Inject) & kOnce) && Pass((uint32_t(Pass::Solve) | kOnce) & 0xFF) == Pass::Solve);

    Pipelines p;
    p.made(at(1), Pass::None);
    CHECK(p.of(at(1)) == Pass::None && p.of(nullptr) == Pass::None);
    p.made(at(1), Pass::Clear); p.made(at(2), Pass::Solve);
    CHECK(p.of(at(1)) == Pass::Clear && p.of(at(2)) == Pass::Solve && p.of(at(3)) == Pass::None);
    p.made(at(1), Pass::None);                       // another pipeline at the same address
    CHECK(p.of(at(1)) == Pass::None && p.of(at(2)) == Pass::Solve);
    p.made(at(2), Pass::Filter); p.made(at(3), Pass::Lamps);
    CHECK(p.of(at(2)) == Pass::Filter && p.of(at(3)) == Pass::Lamps);

    const std::vector<int> spares{Fog, SumA, SumB, SunRaw, SunSoft};
    const auto spared = [&](const Watch& w) { std::vector<int> v; for (int i = 0; i < Kept; ++i) if (w.spare(at(i))) v.push_back(i); return v; };
    Watch w;
    CHECK(!play(w, frame(), Watch::proof - 1) && spared(w).empty());
    CHECK(!w.regular());
    CHECK(play(w, frame()) && spared(w) == spares && w.count() == 5);
    CHECK(w.regular() && !w.fog(at(Lut)) && !w.fog(at(Ao)));
    for (int i : {Fog, SumA, SumB, SunNow, SunOld, SunRaw, SunSoft, FogNow, FogOld}) CHECK(w.fog(at(i)));
    {   // clouds put in anywhere change nothing about the copies
        auto f = frame(); f.insert(f.begin(), Step{-1, 0, Pass::Inject}); f.push_back({-1, 0, Pass::Inject});
        CHECK(!play(w, f, 3) && w.regular());
    }
    CHECK(!play(w, frame(), 200) && spared(w) == spares);

    // One frame that differs brings the copies back, and the proof starts again. Each case: what is changed, and who is copied after it.
    const auto differs = [&](const char* name, const std::function<void(std::vector<Step>&)>& change, std::vector<int> stay) {
        Watch v;
        play(v, frame(), Watch::proof);
        auto f = frame(); change(f);
        play(v, f);
        if (spared(v) != stay) { std::cout << "FAIL case: " << name << "\n"; ++failed; }
        play(v, frame(), Watch::proof - 1);
        if (spared(v) != stay) { std::cout << "FAIL case, too early again: " << name << "\n"; ++failed; }
        play(v, frame());
        if (spared(v) != spares) { std::cout << "FAIL case, not again: " << name << "\n"; ++failed; }
    };
    const auto drop = [](Pass pass) { return [pass](std::vector<Step>& f) { std::erase_if(f, [&](const Step& s) { return s.what < 0 && s.pass == pass; }); }; };
    differs("no fog at all", [](auto& f) { f.clear(); }, {});
    differs("sums not cleared", drop(Pass::Clear), {Fog, SunRaw, SunSoft});
    differs("fog not solved", drop(Pass::Solve), {SumA, SumB, SunRaw, SunSoft});
    differs("shadow not made", drop(Pass::Shadow), {Fog, SumA, SumB, SunSoft});
    differs("shadow not filtered", drop(Pass::Filter), {Fog, SumA, SumB, SunRaw});
    differs("a lamp before the clear", [](auto& f) { f.insert(f.begin(), Step{-1, 0, Pass::Lamps}); }, {Fog, SunRaw, SunSoft});
    differs("last frame's fog read first", [](auto& f) { f.insert(f.begin(), Step{Fog, R, Pass::None}); }, {SumA, SumB, SunRaw, SunSoft});
    differs("sums copied out first", [](auto& f) { f.insert(f.begin(), {{SumA, 0x800, Pass::None}, {SumA, W, Pass::None}}); }, {Fog, SumB, SunRaw, SunSoft});
    differs("solved into something else", [](auto& f) { std::erase_if(f, [](const Step& s) { return s.what == Fog; }); }, {SumA, SumB, SunRaw, SunSoft});

    // A second set of volumes, or part of one: every copy.
    auto two = set();
    two.push_back({at(20), 160, 96, 32, 42, W}); two.push_back({at(21), 160, 96, 32, 42, W});
    CHECK(play(w, frame(), 1, two) && w.count() == 0 && !w.regular() && !w.fog(at(Fog)));
    CHECK(!play(w, frame(), 200, two) && w.count() == 0);
    auto less = set();
    less.erase(less.begin() + Fog);
    CHECK(!play(w, frame(), 200, less) && w.count() == 0);
    CHECK(!play(w, frame(), 200, {}) && w.count() == 0);

    // A texture that is destroyed: the next one at its address has to prove itself.
    play(w, frame(), Watch::proof);
    CHECK(w.count() == 5);
    w.gone(at(Fog));
    CHECK(w.count() == 4 && !w.spare(at(Fog)));
    play(w, frame());
    CHECK(w.count() == 4);

    CHECK(!resting(0) && !resting(3000));            // no variable: no turns
    CHECK(requested() == kFirst && !nonsense());
    std::cout << (failed ? "fog_copies: FAILED\n" : "fog_copies: ok\n");
    return failed != 0;
}
