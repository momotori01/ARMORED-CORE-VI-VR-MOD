#pragma once
// Smoke, flames, sparks and glare, shaded in blocks of 2x2 pixels (variable rate shading).
//
// They lie over the picture in many see-through layers, so each pixel is worked out again and again: in a mission the slowest frames are the
// ones with much smoke near the eye. They are soft by nature. Their outlines and what stands before them stay exact, for depth is still
// tested at every pixel. What does change: fine grain inside of a flame, and the soft edge where smoke meets a wall.
//
// A pipeline counts when it draws see-through into the lit picture, writes no depth, and its shader is one of the effects (folder Ffx) or has
// no name at all. Lamps, fog and glass are drawn in the same way and keep every pixel: they have names of their own.
//
// AC6VR_COARSE_EFFECTS=0 off (as long as nobody has compared the pictures), 1 on, 1a three seconds each in turn. Works with unseen_rate.hpp,
// and only on the picture itself.
#include <windows.h>
#include <d3d12.h>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string_view>
#include "light_level.hpp"

namespace ac6::effectrate {

inline constexpr int kFirst = 0;
inline const light::Own& own() {
    static const light::Own v = light::own(L"AC6VR_COARSE_EFFECTS", 1);
    return v;
}
[[nodiscard]] inline int requested() { return own().value >= 0 ? own().value : kFirst; }
inline std::atomic<bool> now{};   // for the lists that are recorded from here on
// Once a frame. True while it is on.
inline bool frame(uint64_t milliseconds) {
    const bool on = requested() && !(own().turns && milliseconds / 3000 % 2);
    now.store(on, std::memory_order_relaxed);
    return on;
}

// name: the pixel shader's debug name, path and all.
[[nodiscard]] inline bool effect(std::string_view name, UINT targets, const DXGI_FORMAT* formats, const D3D12_BLEND_DESC* blend, const D3D12_DEPTH_STENCIL_DESC* depth) {
    if (!targets || !formats || formats[0] != DXGI_FORMAT_R11G11B10_FLOAT || !blend || !blend->RenderTarget[0].BlendEnable) return false;
    if (!depth || (depth->DepthEnable && depth->DepthWriteMask != D3D12_DEPTH_WRITE_MASK_ZERO)) return false;   // none given: tested and written
    return name.empty() || name.find("Ffx\\") != name.npos || name.find("Ffx/") != name.npos;
}

// The pipelines that count, asked at every pipeline change of the recording threads: a table that is read without a lock.
class Pipelines {
    static constexpr uint32_t slots = 1u << 14;
    static constexpr uintptr_t gone = 1;
    std::unique_ptr<std::atomic<uintptr_t>[]> all{std::make_unique<std::atomic<uintptr_t>[]>(slots)};
    std::atomic<uint32_t> used{};   // slots that are not empty any more
    std::mutex guard;
    static uint32_t first(uintptr_t k) { return uint32_t((uint64_t(k >> 4) * 0x9E3779B97F4A7C15ull) >> 50); }
public:
    // Every new pipeline: one made at the address of an older one takes its place.
    void made(const void* pipeline, bool counts) {
        const auto k = reinterpret_cast<uintptr_t>(pipeline);
        if (k <= gone || (!counts && !used.load(std::memory_order_acquire))) return;
        std::lock_guard lock(guard);
        uint32_t free = slots;
        for (uint32_t n = 0, i = first(k); n < slots; ++n, i = (i + 1) & (slots - 1)) {
            const auto v = all[i].load(std::memory_order_relaxed);
            if (v == k) { if (!counts) all[i].store(gone, std::memory_order_release); return; }
            if (v == gone && free == slots) free = i;
            if (v) continue;
            if (free == slots) free = i;
            break;
        }
        if (!counts || free == slots) return;
        if (!all[free].load(std::memory_order_relaxed)) {
            if (used.load(std::memory_order_relaxed) >= slots / 2) return;   // full enough: the rest keeps every pixel
            used.fetch_add(1, std::memory_order_release);
        }
        all[free].store(k, std::memory_order_release);
    }
    [[nodiscard]] bool has(const void* pipeline) const {
        const auto k = reinterpret_cast<uintptr_t>(pipeline);
        if (k <= gone || !used.load(std::memory_order_acquire)) return false;
        for (uint32_t i = first(k);; i = (i + 1) & (slots - 1)) {
            const auto v = all[i].load(std::memory_order_acquire);
            if (v == k) return true;
            if (!v) return false;
        }
    }
    [[nodiscard]] uint32_t size() const { return used.load(std::memory_order_relaxed); }
};
inline Pipelines pipelines;
// Does a draw with this pipeline get the coarse rate?
[[nodiscard]] inline bool coarse(const void* pipeline) { return now.load(std::memory_order_relaxed) && pipelines.has(pipeline); }

} // namespace ac6::effectrate
