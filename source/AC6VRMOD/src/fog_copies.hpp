#pragma once
// The fog's volumes that need no copy for each eye.
//
// The second eye is the frame's command lists run again (replay_stereo.cpp). So that each eye reads its own fog of the frame before, every
// 3D texture the game writes is copied four times a frame there (EyeVolume): 168 MB, about a quarter of a millisecond. Only two pairs are
// read in the next frame. The other five are filled anew in every frame before anybody reads them (the game's own shaders, 2026-12-23):
//   two of sums, R32_UINT          ClearDensityAndLightBuffer writes 0 everywhere, then the lamps add to them
//   the fog itself, RGBA16F        SolveVolumetricFog writes every layer, the first to the last
//   two of the sun's shadow, R8    DirLightShadow and DirLightShadowPostFilter write every layer; two layers more than the kept pair
// What they hold between the two eyes, or between two frames, is never looked at.
//
// That is watched, not taken for granted: in every frame the shader that fills a volume has to run while the volume can be written, and
// before it can be read. After 64 such frames in a row its copies are left out; after one that differs they are back.
//
// AC6VR_FOG_COPIES=0 every copy, 1 without those, 1a three seconds each in turn, to compare the times in one run. 2 is a test: what is not
// copied is filled with nonsense before and after the second eye. If anybody read it, the picture would show it.
//
// 3 goes further: the fog is worked out once, for the first eye, and the second eye looks into the same volumes. None of the fog's compute
// passes runs again and none of its nine volumes is copied. The volumes lie in the first eye's view, so the fog stands where it stands for
// that eye, as if it were far away: at 5 m that is less than one of its cells (240 across the picture). 3a: three seconds each in turn.
#include <windows.h>
#include <dxgiformat.h>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <span>
#include <string_view>
#include <vector>
#include "light_level.hpp"

namespace ac6::fogcopies {

inline constexpr int kFirst = 1;   // nobody reads what is left out: nothing to see
inline const light::Own& own() {
    static const light::Own v = light::own(L"AC6VR_FOG_COPIES", 3);
    return v;
}
[[nodiscard]] inline int requested() { return own().value >= 0 ? own().value : kFirst; }
[[nodiscard]] inline bool nonsense() { return requested() == 2; }
[[nodiscard]] inline bool resting(uint64_t milliseconds) { return own().turns && milliseconds / 3000 % 2; }

enum class Pass : uint8_t { None, Clear, Lamps, Shadow, Filter, Scatter, Solve, Inject };
inline constexpr uint32_t kOnce = 0x100;     // beside a Pass in a list's notes: the second eye goes without it
inline std::atomic<bool> once{};             // the lists that are recorded now leave the fog out of the second eye
// By the shader's debug name, path and all.
[[nodiscard]] constexpr Pass passOf(std::string_view name) {
    if (const auto at = name.find_last_of("/\\"); at != name.npos) name.remove_prefix(at + 1);
    name = name.substr(0, name.find_first_of(".["));
    if (name == "GXFogVolume_WriteInjectingDensity") return Pass::Inject;   // clouds of fog that stand in the scene, put into the volumes
    constexpr std::string_view fog = "GXVolumetricFog_";
    if (!name.starts_with(fog)) return Pass::None;
    name.remove_prefix(fog.size());
    if (name == "ClearDensityAndLightBuffer") return Pass::Clear;
    if (name == "DirLightShadow" || name == "DirLightShadowReproj") return Pass::Shadow;
    if (name == "DirLightShadowPostFilter") return Pass::Filter;
    if (name == "SolveVolumetricFog") return Pass::Solve;
    if (name.starts_with("WriteLocal")) return Pass::Lamps;
    if (name.starts_with("WriteInScattering")) return Pass::Scatter;
    return Pass::None;
}

// The pipelines of these shaders: a dozen, looked up at every pipeline change of the recording threads.
class Pipelines {
    static constexpr int slots = 32;
    struct Entry { std::atomic<const void*> pipeline{}; std::atomic<Pass> pass{}; };
    Entry all[slots];
    std::atomic<int> used{};
    std::mutex guard;
public:
    // Every new pipeline: one made at the address of an older one takes its place.
    void made(const void* pipeline, Pass pass) {
        if (!pipeline || (pass == Pass::None && !used.load(std::memory_order_relaxed))) return;
        std::lock_guard lock(guard);
        const int n = used.load(std::memory_order_relaxed);
        Entry* free = nullptr;
        for (int i = 0; i < n; ++i) {
            const void* p = all[i].pipeline.load(std::memory_order_relaxed);
            if (p == pipeline) {
                all[i].pass.store(pass, std::memory_order_release);
                if (pass == Pass::None) all[i].pipeline.store(nullptr, std::memory_order_release);
                return;
            }
            if (!p) free = &all[i];
        }
        if (pass == Pass::None || (!free && n == slots)) return;
        Entry& e = free ? *free : all[n];
        e.pass.store(pass, std::memory_order_relaxed);
        e.pipeline.store(pipeline, std::memory_order_release);
        if (!free) used.store(n + 1, std::memory_order_release);
    }
    [[nodiscard]] Pass of(const void* pipeline) const {
        if (!pipeline) return Pass::None;
        for (int i = 0, n = used.load(std::memory_order_acquire); i < n; ++i)
            if (all[i].pipeline.load(std::memory_order_acquire) == pipeline) return all[i].pass.load(std::memory_order_relaxed);
        return Pass::None;
    }
};
inline Pipelines pipelines;

// A texture the replay keeps for each eye, with the state the last frame left it in.
struct Volume { const void* texture; uint32_t width, height, depth, format, state; };

// Present thread. One frame's transitions and fog passes in the order of its command lists.
class Watch {
public:
    static constexpr int proof = 64;
private:
    enum class Kind : uint8_t { Sums, Fog, Shadow };
    struct Track { const void* texture; Kind kind; uint32_t state; bool filled, wrong; };
    struct Good { const void* texture; int frames; };
    std::vector<Track> now;
    std::vector<Good> good;
    std::vector<const void*> whole;   // every volume of the fog, the kept pairs too
    static constexpr uint32_t canWrite = 0x8, canRead = 0x40 | 0x80 | 0x800;   // D3D12_RESOURCE_STATE_*: UAV; shaders, copy
public:
    void begin(std::span<const Volume> all) {
        now.clear();
        whole.clear();
        const Volume* sums = nullptr;
        for (const Volume& v : all)
            if (v.format == DXGI_FORMAT_R32_UINT && v.depth > 1) {
                if (sums && (sums->width != v.width || sums->height != v.height || sums->depth != v.depth)) { now.clear(); return; }
                sums = &v;
                now.push_back({v.texture, Kind::Sums, v.state, false, false});
            }
        if (now.size() != 2) { now.clear(); return; }   // none, or a second set: which one a pass fills is not known
        for (const Volume& v : all) {
            if (v.width != sums->width || v.height != sums->height || v.depth != sums->depth + 2) continue;
            if (v.format == DXGI_FORMAT_R16G16B16A16_FLOAT) now.push_back({v.texture, Kind::Fog, v.state, false, false});
            else if (v.format == DXGI_FORMAT_R8_UNORM) now.push_back({v.texture, Kind::Shadow, v.state, false, false});
        }
        if (now.size() != 5) { now.clear(); return; }
        for (const Volume& v : all)
            if (v.width == sums->width && v.height == sums->height && (v.depth == sums->depth || v.depth == sums->depth + 2)) whole.push_back(v.texture);
    }
    void moved(const void* texture, uint32_t state) {
        for (Track& t : now)
            if (t.texture == texture) {
                t.state = state;
                if ((state & canRead) && !t.filled) t.wrong = true;
            }
    }
    void ran(Pass pass) {
        for (Track& t : now) {
            const bool fills = t.kind == Kind::Sums ? pass == Pass::Clear : t.kind == Kind::Fog ? pass == Pass::Solve
                                                                          : pass == Pass::Shadow || pass == Pass::Filter;
            if (fills && (t.state & canWrite)) t.filled = true;
            else if (t.kind == Kind::Sums && !t.filled && (pass == Pass::Lamps || pass == Pass::Scatter || pass == Pass::Solve)) t.wrong = true;
        }
    }
    // True when the number of volumes that need no copy has changed.
    bool end() {
        const int before = count();
        std::vector<Good> next;
        for (const Track& t : now) {
            if (!t.filled || t.wrong) continue;
            const auto old = std::find_if(good.begin(), good.end(), [&](const Good& g) { return g.texture == t.texture; });
            next.push_back({t.texture, old == good.end() ? 1 : std::min(old->frames + 1, proof)});
        }
        good.swap(next);
        return count() != before;
    }
    // A texture the game destroyed: one made at its address is a new one.
    void gone(const void* texture) { std::erase_if(good, [&](const Good& g) { return g.texture == texture; }); }
    [[nodiscard]] bool spare(const void* texture) const {
        return std::any_of(good.begin(), good.end(), [&](const Good& g) { return g.texture == texture && g.frames >= proof; });
    }
    [[nodiscard]] bool fog(const void* texture) const { return std::find(whole.begin(), whole.end(), texture) != whole.end(); }
    // The frames are as they are known, all five: the second eye can do without its own.
    [[nodiscard]] bool regular() const { return whole.size() == 9 && count() == 5; }
    [[nodiscard]] int count() const { return int(std::count_if(good.begin(), good.end(), [](const Good& g) { return g.frames >= proof; })); }
};
inline Watch watch;

} // namespace ac6::fogcopies
