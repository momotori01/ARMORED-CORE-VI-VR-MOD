#pragma once
// Pictures the game keeps from one frame to the next, one set for each eye.
//
// The second eye is the frame's command lists run again (replay_stereo.cpp), so a picture the frame reads before it
// writes it holds the other eye's version by then: the left eye blends in what the right eye left, the right eye
// what the left one just made. ERVR keeps the fog's 3D volumes apart (EyeVolume). These are the flat ones, found in
// the recorded frames by who writes them (2026-12-23, docs/eye_differences.md):
//   ScreenSpaceAO2_*ReProj   the ambient occlusion: its result is copied and blended into the next frame's
//   TempAA*                  the antialiased picture, two textures in turn (off in a headset session, unless AC6VR switches it on)
//   StencilAndMotionVectorPreprocess  what TempAA reads of the frame before: the stencil, and the movement of every point.
//                            Two pictures at once, both kept.
//   ToneMap_BrightPassTemporal  what glows (bloom). It draws two pictures at once: what is bright enough, and the whole
//                            blend that the next frame's reads. Only the second is kept.
// The eye adaptation (ToneMap_AdaptedLuminance) stays shared on purpose: apart, the eyes would settle on
// different brightness.
//
// A pipeline is known by its pixel shader's debug name when it is made; the texture is the target bound when it
// draws. The rest is EyeVolume's: contents swapped before the replay and back after it.
// AC6VR_EYE_HISTORY=0 leaves them shared, to compare.
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string_view>
#include <unordered_map>

namespace ac6::eyehistory {

inline bool enabled() {
    static const bool on = [] {
        wchar_t v[4]{};
        return !(GetEnvironmentVariableW(L"AC6VR_EYE_HISTORY", v, 4) == 1 && v[0] == L'0');
    }();
    return on;
}

// The shader's debug name, path and all: "...\ScreenSpaceAO2_SeparatedReProj.ppo.pdb".
[[nodiscard]] inline bool writesHistory(std::string_view name) {
    if (const auto at = name.find_last_of("/\\"); at != name.npos) name.remove_prefix(at + 1);
    return name.starts_with("TempAA") || name.starts_with("StencilAndMotionVectorPreprocess") || (name.starts_with("ScreenSpaceAO2_") && name.find("ReProj") != name.npos);
}

// The same for a shader whose second target is the one that is kept.
[[nodiscard]] inline bool writesSecond(std::string_view name) {
    if (const auto at = name.find_last_of("/\\"); at != name.npos) name.remove_prefix(at + 1);
    return name.starts_with("ToneMap_BrightPassTemporal") || name.starts_with("StencilAndMotionVectorPreprocess");
}
// The second target of OMSetRenderTargets, 0 without one. `range`: the call gives the first only, the rest lie `step` apart.
template <class Handle>
[[nodiscard]] uint64_t secondTarget(unsigned n, const Handle* all, bool range, unsigned step) {
    if (n < 2 || !all) return 0;
    return !range ? all[1].ptr : all[0].ptr && step ? all[0].ptr + step : 0;
}
// Two targets of one draw are of one size. What is not is an old entry of Views: the game filled that view by copying another.
template <class Desc>
[[nodiscard]] bool together(const Desc& first, const Desc& second) {
    return first.Dimension == second.Dimension && first.Width == second.Width && first.Height == second.Height && first.DepthOrArraySize == second.DepthOrArraySize;
}

// Pipelines that draw such a picture: a handful, looked up at every pipeline change of the recording threads.
class Pipelines {
    static constexpr int slots = 16;
    std::atomic<const void*> all[slots]{};
    std::atomic<int> used{};
    std::mutex guard;
public:
    // Every new pipeline: one made at the address of an older one takes its place.
    void made(const void* pipeline, bool history) {
        if (!pipeline || (!history && !used.load(std::memory_order_relaxed))) return;
        std::lock_guard lock(guard);
        const int n = used.load(std::memory_order_relaxed);
        int empty = -1;
        for (int i = 0; i < n; ++i) {
            const void* p = all[i].load(std::memory_order_relaxed);
            if (p == pipeline) {
                if (!history) all[i].store(nullptr, std::memory_order_release);
                return;
            }
            if (!p) empty = i;
        }
        if (!history) return;
        if (empty >= 0) all[empty].store(pipeline, std::memory_order_release);
        else if (n < slots) {
            all[n].store(pipeline, std::memory_order_relaxed);
            used.store(n + 1, std::memory_order_release);
        }
    }
    [[nodiscard]] bool has(const void* pipeline) const {
        if (!pipeline) return false;
        for (int i = 0, n = used.load(std::memory_order_acquire); i < n; ++i)
            if (all[i].load(std::memory_order_relaxed) == pipeline) return true;
        return false;
    }
};
inline Pipelines pipelines, seconds;       // whose first target is kept, and whose second
inline std::atomic<unsigned> viewStep{};    // bytes from one render target view of a heap to the next

// What a render target view shows, as it was made last. A texture that is destroyed goes from here as well: the game
// can also fill a view by copying descriptors, which is not seen here, and the old entry would lead to nothing.
template <class Resource>
class Views {
    std::unordered_map<uint64_t, Resource*> at;
    std::mutex guard;
public:
    void made(uint64_t view, Resource* r) {
        std::lock_guard lock(guard);
        if (r) at[view] = r;
        else at.erase(view);
    }
    void gone(const Resource* r) {
        std::lock_guard lock(guard);
        std::erase_if(at, [r](const auto& entry) { return entry.second == r; });
    }
    [[nodiscard]] Resource* find(uint64_t view) {
        std::lock_guard lock(guard);
        const auto i = at.find(view);
        return i == at.end() ? nullptr : i->second;
    }
};

// One recording of one command list, with its shadow.
struct List {
    bool history{};     // the pipeline bound now draws a kept picture
    uint64_t target{};  // the first render target bound now
    bool second{};      // it draws one into its second target
    uint64_t other{};   // the second render target bound now
};

} // namespace ac6::eyehistory
