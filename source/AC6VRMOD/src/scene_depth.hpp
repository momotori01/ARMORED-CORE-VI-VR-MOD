#pragma once
// How far away the game's picture is, for the eye that is being copied: what a world marker is behind.
//
// The game copies the depth of the finished scene into a plain R32 texture twice a frame, for its blur and focus
// (hud-passes-*.tsv of 2026-12-22: lists 6 and 11, R32G8X24 to R32, the full picture). At that moment the depth buffer is
// readable as a copy source in the game's own list, so one more copy goes there, into a texture of ours, and nothing about
// the game's states has to be known or guessed. The replay records the same command for the right eye. At the Present the
// texture holds the left eye's depth, and after the replay the right one's.
//
// The depth is 1 at the near plane and falls towards 0 (docs/core_hide.md): distance = near / depth. The far plane is
// 490 km away and left out.
//
//   AC6VR_MARKER_BEHIND=<0..100>   what is left of a marker behind something, in per cent. 100 = drawn over everything,
//                                  and no copy is made.
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <new>
#include <vector>

namespace ac6::scenedepth {
inline constexpr float usual = .30f;
[[nodiscard]] constexpr float opacity(const wchar_t* text, unsigned long length) noexcept {
    unsigned long n = 0;
    if (!length || length > 3) return usual;
    for (unsigned long i = 0; i < length; ++i) {
        if (text[i] < L'0' || text[i] > L'9') return usual;
        n = n * 10 + unsigned(text[i] - L'0');
    }
    return n <= 100 ? float(n) * .01f : usual;
}
[[nodiscard]] inline float behind() noexcept {
    static const float value = [] {
        wchar_t text[5]{};
        return opacity(text, GetEnvironmentVariableW(L"AC6VR_MARKER_BEHIND", text, 5));
    }();
    return value;
}
[[nodiscard]] inline bool enabled() noexcept { return behind() < 1.f; }

// What counts as in front. Two things at different distances under one mark are hard on the eyes by the difference of
// their 1/distance, not by metres: a wall at 90 m before a target at 165 m is not noticed, the own arm at 2 m is.
// Below `begins` a mark keeps its full strength, from `full` on it is down to behind(). The enemy's own body must not
// dim its own mark, so everything up to `body` metres before the point is the target itself, and for a large machine as far
// as its own size goes (`own`, targets::girth; never more than half the way to it).
inline constexpr float body = 8.f, begins = .006f, full = .05f;  // m, 1/m, 1/m
[[nodiscard]] inline float reference(float distance, float own = 0) noexcept {  // 1/m
    return distance > 0 && std::isfinite(distance) ? 1.f / std::max(distance - (own > body ? own : body), distance * .5f) : 0.f;
}
// Another matter is a mark that goes away with what it belongs to, so that it does not tell where an unseen enemy is
// (`gone`): a wall 200 m off hides it as well as one at 10 m. Whatever is nearer than the target's own body counts, and
// by `cover` more there is nothing left: for a target at 250 m, 100 m, 40 m that is something nearer than 210, 80, 28 m.
inline constexpr float cover = .15f;
struct Ramp { float from{}, length{}; };  // 1/m: in front from here on, and the whole way down over this much more
[[nodiscard]] inline Ramp ramp(float distance, bool gone, float own = 0) noexcept {
    const float from = reference(distance, own);
    return gone ? Ramp{from, std::max(cover * from, 1e-6f)} : Ramp{from + begins, full - begins};
}
// As the pixel shader does it (marker_overlay.hpp); for tests.
[[nodiscard]] inline float strength(float scene, float distance, float left, bool gone = false, float own = 0) noexcept {
    const auto r = ramp(distance, gone, own);
    const float t = std::clamp((1.f / scene - r.from) / r.length, 0.f, 1.f);
    return 1.f + (left - 1.f) * t * t * (3 - 2 * t);
}

class Store {
    template<class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    struct Picture { Ptr<ID3D12Resource> texture; UINT64 width{}; UINT height{}; uint64_t closed{}; };
    std::atomic<const Picture*> open{};         // recording threads copy into this one
    std::atomic<uint64_t> wanted{}, copied{};   // width << 32 | height ; when the last copy was recorded
    std::atomic<float> nearest{};
    std::atomic<float> across{1}, down{1};
    std::vector<std::unique_ptr<Picture>> all;  // Present thread: the open one last, the others until no list can use them
    bool failed{};
    static constexpr uint64_t fresh = 250, linger = 10000;  // ms
    static constexpr size_t most = 3;                       // textures alive, the closed ones included
public:
    // Where the camera's near plane is, from the thread that writes the camera. The add-on moves it (core_near.hpp).
    void lens(float metres) noexcept { if (metres >= .01f && metres <= 10.f) nearest.store(metres, std::memory_order_relaxed); }
    [[nodiscard]] float lens() const noexcept { return nearest.load(std::memory_order_relaxed); }
    // How much of the texture the world fills, from the upper left corner (narrow_view.hpp). The camera's thread writes it.
    void part(float x, float y) noexcept { across.store(x, std::memory_order_relaxed); down.store(y, std::memory_order_relaxed); }
    [[nodiscard]] float columns() const noexcept { return across.load(std::memory_order_relaxed); }
    [[nodiscard]] float rows() const noexcept { return down.load(std::memory_order_relaxed); }
    // The game does copy its depth, so when ready() has none it is for a moment only. False where it never does.
    [[nodiscard]] bool expected() const noexcept { return enabled() && !failed && lens() > 0 && wanted.load(std::memory_order_relaxed); }
    // Recording threads, at a CopyTextureRegion of the game: our texture when it is the depth of the scene, else null.
    [[nodiscard]] ID3D12Resource* take(const D3D12_TEXTURE_COPY_LOCATION* to, const D3D12_TEXTURE_COPY_LOCATION* from, const D3D12_BOX* box) noexcept {
        if (!to || !from || box || !to->pResource || !from->pResource || to->SubresourceIndex || from->SubresourceIndex ||
            to->Type != D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX || from->Type != D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX) return nullptr;
        const auto d = to->pResource->GetDesc();
        // Wider than high: a shadow map is square.
        if (d.Format != DXGI_FORMAT_R32_TYPELESS || d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.Width < 640 || d.Width <= d.Height ||
            d.SampleDesc.Count != 1) return nullptr;
        const auto s = from->pResource->GetDesc();
        if (s.Format != DXGI_FORMAT_R32G8X24_TYPELESS || !(s.Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL) || s.Width != d.Width ||
            s.Height != d.Height || s.SampleDesc.Count != 1) return nullptr;
        wanted.store(d.Width << 32 | d.Height, std::memory_order_relaxed);
        const auto* p = open.load(std::memory_order_acquire);
        if (!p || p->width != d.Width || p->height != d.Height) return nullptr;
        copied.store(GetTickCount64(), std::memory_order_relaxed);
        return p->texture.Get();
    }
    // Present thread, once a pair, before the first eye. Null when there is no depth for this pair: markers are
    // drawn over everything then. It is in COPY_DEST, and has to be put back into it.
    [[nodiscard]] ID3D12Resource* ready(ID3D12Device* device) noexcept {
        if (!enabled() || failed || !device) return nullptr;
        const uint64_t now = GetTickCount64(), want = wanted.load(std::memory_order_relaxed);
        std::erase_if(all, [now](const auto& p) { return p->closed && now - p->closed > linger; });
        if (!want) return nullptr;
        const Picture* p = open.load(std::memory_order_relaxed);
        // A smaller picture beside it (a preview) does not take its place.
        if (p && now - copied.load(std::memory_order_relaxed) <= fresh && want >> 32 <= p->width)
            return lens() > 0 ? p->texture.Get() : nullptr;
        if ((p && (p->width << 32 | p->height) == want) || all.size() >= most) return nullptr;
        open.store(nullptr, std::memory_order_release);
        if (p) all.back()->closed = now;
        copied.store(now, std::memory_order_relaxed);  // time for the first copy before it counts as stale
        std::unique_ptr<Picture> next(new (std::nothrow) Picture{{}, want >> 32, UINT(want), 0});
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC t{};
        t.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        t.Width = want >> 32;
        t.Height = UINT(want);
        t.DepthOrArraySize = t.MipLevels = 1;
        t.SampleDesc.Count = 1;
        t.Format = DXGI_FORMAT_R32_TYPELESS;
        if (!next || FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &t, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                            IID_PPV_ARGS(&next->texture)))) {
            failed = true;  // the markers go on without it
            return nullptr;
        }
        try { all.push_back(std::move(next)); } catch (...) { failed = true; return nullptr; }
        open.store(all.back().get(), std::memory_order_release);
        return nullptr;     // the game's next frame fills it
    }
    // The device is gone, and every list with it.
    void reset() noexcept {
        open.store(nullptr);
        wanted.store(0);
        copied.store(0);
        all.clear();
        failed = false;
    }
};
inline Store store;
}  // namespace ac6::scenedepth
