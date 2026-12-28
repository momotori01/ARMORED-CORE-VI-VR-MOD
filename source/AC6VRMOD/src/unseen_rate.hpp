#pragma once
// The parts of the game's picture that an eye never sees, shaded in blocks of 4x4 pixels (variable rate shading).
//
// Both eyes are drawn with one wide projection, and an eye uses only its own part of that picture: with the Index 41 %
// of the pixels, 57 % with AC6VR_FIT_PROJECTION. The rest is worked out and thrown away. Leaving it empty would change
// what the game reads back from its picture (exposure, bloom), so it is still drawn, with one pixel shader call for 16
// pixels. Around the seen part a border of full pixels stays, then one of 2x2: ambient occlusion, reflections and blur
// look a little beyond the edge. Depth and the outlines of triangles stay exact everywhere.
//
// What the lens hides within an eye's picture is drawn in full: a late picture is turned after the head, and shows it
// (lens_mask.hpp). The rim of the view (level "light") is coarse there and in the picture for the headset alike.
//
// On from the level "standard" of light_level.hpp. For measurements AC6VR_COARSE_UNSEEN=0 off, 1 passes on the whole
// picture, 2 passes at half its size too. Needs a device with variable
// rate shading of tier 2 (a shading rate for each tile of the picture); without it nothing changes. "1a", "2a": three
// seconds on, three seconds off, to compare in one run.
#include <windows.h>
#include <d3d12.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>
#include "lens_mask.hpp"
#include "light_level.hpp"

namespace ac6::unseen {

struct Size {
    uint32_t width{}, height{};
    bool operator==(const Size&) const = default;
};
using Warp = std::array<float, 12>;   // Eye::warp of stereo.hpp: eye picture (u,v,1) -> game picture, homogeneous

inline uint8_t rate(lens::Need n, uint8_t coarse) {
    return n == lens::Need::full ? uint8_t(D3D12_SHADING_RATE_1X1) : n == lens::Need::half ? uint8_t(D3D12_SHADING_RATE_2X2) : coarse;
}
// The way back: game picture -> eye picture. False when there is none.
inline bool inverse(const Warp& w, std::array<float, 9>& out) {
    // Columns: origin, u step, v step. (x,y,h) = o + u*a + v*b
    const float o[3]{w[0], w[1], w[2]}, a[3]{w[4], w[5], w[6]}, b[3]{w[8], w[9], w[10]};
    const auto cross = [](const float* p, const float* q) { return std::array<float, 3>{p[1] * q[2] - p[2] * q[1], p[2] * q[0] - p[0] * q[2], p[0] * q[1] - p[1] * q[0]}; };
    const auto ab = cross(a, b), bo = cross(b, o), oa = cross(o, a);
    const float det = o[0] * ab[0] + o[1] * ab[1] + o[2] * ab[2];
    if (!(std::abs(det) > 1e-9f)) return false;
    for (size_t i = 0; i < 3; ++i) { out[i] = bo[i] / det; out[i + 3] = oa[i] / det; out[i + 6] = ab[i] / det; }   // u, v, weight
    return true;
}

// The picture for the headset: a byte for each tile.
inline std::vector<uint8_t> plan(const lens::Needs& needs, Size picture, uint32_t tile, uint8_t coarse) {
    const uint32_t cols = (picture.width + tile - 1) / tile, rows = (picture.height + tile - 1) / tile;
    std::vector<uint8_t> out(size_t(cols) * rows, uint8_t(D3D12_SHADING_RATE_1X1));
    const float w = float(picture.width), h = float(picture.height), t = float(tile);
    for (uint32_t r = 0; r < rows; ++r) for (uint32_t c = 0; c < cols; ++c)
        out[size_t(r) * cols + c] = rate(needs.drawn(float(c) * t / w, float(r) * t / h, float(c + 1) * t / w, float(r + 1) * t / h), coarse);
    return out;
}

// One byte for each tile of the picture. border: pixels around the seen part that stay fine, and as many again of 2x2.
inline std::vector<uint8_t> plan(const Warp& w, Size picture, uint32_t tile, float border, uint8_t coarse, const lens::Needs* needs = nullptr) {
    const uint32_t cols = (picture.width + tile - 1) / tile, rows = (picture.height + tile - 1) / tile;
    std::vector<uint8_t> out(size_t(cols) * rows, uint8_t(D3D12_SHADING_RATE_1X1));
    struct P { float x, y; } q[4];
    const float at[4][2]{{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    for (int k = 0; k < 4; ++k) {
        float h[3];
        for (int i = 0; i < 3; ++i) h[i] = w[size_t(i)] + at[k][0] * w[size_t(i + 4)] + at[k][1] * w[size_t(i + 8)];
        if (!(h[2] > .02f)) return out;   // not a view: everything fine
        q[k] = {h[0] / h[2] * float(picture.width), h[1] / h[2] * float(picture.height)};
        if (!std::isfinite(q[k].x) || !std::isfinite(q[k].y)) return out;
    }
    float area = 0;
    for (int k = 0; k < 4; ++k) area += q[k].x * q[(k + 1) % 4].y - q[(k + 1) % 4].x * q[k].y;
    if (!(std::abs(area) > 2.f * float(tile * tile))) return out;
    const float side = area > 0 ? 1.f : -1.f;
    std::array<float, 9> back{};
    const bool lens = needs && needs->coarser() && inverse(w, back);
    // Where a box of the game's picture lies in the eye's, and what is needed there.
    const auto asked = [&](float x0, float y0, float x1, float y1) {
        float u0 = 1e9f, v0 = 1e9f, u1 = -1e9f, v1 = -1e9f;
        for (int k = 0; k < 4; ++k) {
            const float x = (k & 1 ? x1 : x0) / float(picture.width), y = (k & 2 ? y1 : y0) / float(picture.height);
            const float h = back[6] * x + back[7] * y + back[8];
            if (!(h > 1e-4f)) return lens::Need::full;
            const float u = (back[0] * x + back[1] * y + back[2]) / h, v = (back[3] * x + back[4] * y + back[5]) / h;
            u0 = std::min(u0, u); u1 = std::max(u1, u); v0 = std::min(v0, v); v1 = std::max(v1, v);
        }
        return needs->drawn(u0, v0, u1, v1);
    };
    for (uint32_t r = 0; r < rows; ++r)
        for (uint32_t c = 0; c < cols; ++c) {
            // How far the tile lies outside of the seen quadrilateral, at least: over its four sides.
            const float x0 = float(c * tile), y0 = float(r * tile), x1 = x0 + float(tile), y1 = y0 + float(tile);
            float away = 0;
            for (int k = 0; k < 4; ++k) {
                const P a = q[k], b = q[(k + 1) % 4];
                const float ex = b.x - a.x, ey = b.y - a.y, length = std::sqrt(ex * ex + ey * ey);
                if (!(length > 1)) return std::vector<uint8_t>(out.size(), uint8_t(D3D12_SHADING_RATE_1X1));
                const float nx = -ey * side / length, ny = ex * side / length;   // inwards
                const float inside = std::max(nx * (x0 - a.x), nx * (x1 - a.x)) + std::max(ny * (y0 - a.y), ny * (y1 - a.y));
                away = std::max(away, -inside);
            }
            auto& to = out[size_t(r) * cols + c];
            if (away > 2 * border) { to = coarse; continue; }
            if (away > border) to = uint8_t(D3D12_SHADING_RATE_2X2);
            if (lens) to = std::max(to, rate(asked(x0 - 1.5f * border, y0 - 1.5f * border, x1 + 1.5f * border, y1 + 1.5f * border), coarse));
        }
    return out;
}

inline const light::Own& own() {
    static const light::Own v = light::own(L"AC6VR_COARSE_UNSEEN", 2);
    return v;
}
inline constexpr int kPasses = 1;   // what the levels ask for
// May change from frame to frame, with the level.
inline int requested() { return own().value >= 0 ? own().value : light::level() >= light::Standard ? kPasses : 0; }
// The other half of "1a" now?
inline bool resting(uint64_t milliseconds) { return own().turns && milliseconds / 3000 % 2; }

class Rates {
    static constexpr int eyes = 2, scales = 2;   // the picture itself, and passes at half its size
    static constexpr int most = 16;              // different views at a time. A headset whose lenses are moved asks for a new one in every frame
    static constexpr uint64_t rest = 1000;       // frames a set has not been used for until it may go: no list on its way has it any more
    struct Key {
        std::array<Warp, eyes> shape{};
        Size picture{};
        Size drawn{};                        // the part of it that the world is drawn into, from the upper left (narrow_view.hpp)
        std::array<Size, eyes> shown{};
        std::array<lens::Fov, eyes> angles{};
        std::array<uint32_t, eyes> turns{};
        [[nodiscard]] bool same(const Key& o) const {
            for (size_t e = 0; e < eyes; ++e) for (size_t i = 0; i < shape[e].size(); ++i)
                if (!(std::abs(shape[e][i] - o.shape[e][i]) < 1e-3f)) return false;
            return picture == o.picture && drawn == o.drawn && shown == o.shown && angles == o.angles && turns == o.turns;
        }
    };
    struct Set {
        Key key;
        std::array<Size, scales> size{};
        std::array<std::array<ID3D12Resource*, scales>, eyes> image{};
        std::array<ID3D12Resource*, eyes> own{};   // for the pictures the headset takes
        std::array<std::array<float, 2>, eyes> fine{};
        uint64_t used{};                           // the last frame with it
    };
    uint64_t frames{};
    static constexpr int kinds = scales + 1;
    std::vector<std::unique_ptr<Set>> sets;
    std::atomic<const Set*> now{};
    Set* made{};
    ID3D12CommandAllocator* allocator{};
    ID3D12GraphicsCommandList* list{};
    ID3D12Resource* upload{};
    ID3D12Fence* fence{};
    uint64_t value{};
    uint32_t tile{};
    uint8_t coarse{};
    bool tried{}, usable{};
    std::array<std::array<std::vector<uint8_t>, kinds>, eyes> bytes;   // the last one: the headset's picture

    static constexpr UINT pitch = 1024, block = pitch * 1024;   // room for one image of up to 1024 x 1024 tiles

    bool create(ID3D12Device* d) {
        D3D12_FEATURE_DATA_D3D12_OPTIONS6 o{};
        if (FAILED(d->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS6, &o, sizeof(o))) ||
            o.VariableShadingRateTier < D3D12_VARIABLE_SHADING_RATE_TIER_2 || !o.ShadingRateImageTileSize) return false;
        tile = o.ShadingRateImageTileSize;
        coarse = uint8_t(o.AdditionalShadingRatesSupported ? D3D12_SHADING_RATE_4X4 : D3D12_SHADING_RATE_2X2);
        D3D12_HEAP_PROPERTIES h{D3D12_HEAP_TYPE_UPLOAD};
        D3D12_RESOURCE_DESC b{D3D12_RESOURCE_DIMENSION_BUFFER, 0, uint64_t(block) * eyes * kinds, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0},
                              D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
        const auto type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        return SUCCEEDED(d->CreateCommittedResource(&h, D3D12_HEAP_FLAG_NONE, &b, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload))) &&
               SUCCEEDED(d->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))) &&
               SUCCEEDED(d->CreateCommandAllocator(type, IID_PPV_ARGS(&allocator))) &&
               SUCCEEDED(d->CreateCommandList(0, type, allocator, nullptr, IID_PPV_ARGS(&list))) && SUCCEEDED(list->Close());
    }
    static float share(const std::vector<uint8_t>& b) {
        return b.empty() ? 1.f : float(std::count(b.begin(), b.end(), uint8_t(D3D12_SHADING_RATE_1X1))) / float(b.size());
    }
    static void release(Set& s) {
        for (auto& e : s.image) for (auto* r : e) if (r) r->Release();
        for (auto* r : s.own) if (r) r->Release();
    }
    // Room for one more: the set that has not been used for longest goes.
    bool room() {
        if (int(sets.size()) < most) return true;
        const auto old = std::min_element(sets.begin(), sets.end(), [](const auto& a, const auto& b) { return a->used < b->used; });
        if (frames - (*old)->used < rest) return false;
        release(**old);
        sets.erase(old);
        return true;
    }
    template <class Execute>
    bool send(Execute&& execute, ID3D12Device* d, ID3D12CommandQueue* q, const Key& key) {
        auto s = std::make_unique<Set>();
        s->key = key;
        for (size_t e = 0; e < eyes; ++e) s->fine[e] = {share(bytes[e][0]), share(bytes[e][scales])};
        unsigned char* to{};
        D3D12_RANGE none{};
        if (FAILED(allocator->Reset()) || FAILED(list->Reset(allocator, nullptr)) || FAILED(upload->Map(0, &none, reinterpret_cast<void**>(&to)))) return false;
        bool ok = true;
        for (int e = 0; e < eyes; ++e)
            for (int k = 0; k < kinds && ok; ++k) {
                const bool own = k == scales;
                if (own && bytes[size_t(e)][size_t(k)].empty()) continue;
                const Size z = own ? key.shown[size_t(e)] : Size{std::max(1u, key.picture.width >> k), std::max(1u, key.picture.height >> k)};
                const UINT cols = (z.width + tile - 1) / tile, rows = (z.height + tile - 1) / tile;
                if (!own) s->size[size_t(k)] = {std::max(1u, key.drawn.width >> k), std::max(1u, key.drawn.height >> k)};
                D3D12_HEAP_PROPERTIES h{D3D12_HEAP_TYPE_DEFAULT};
                D3D12_RESOURCE_DESC t{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, cols, rows, 1, 1, DXGI_FORMAT_R8_UINT, {1, 0},
                                      D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_NONE};
                auto& image = own ? s->own[size_t(e)] : s->image[size_t(e)][size_t(k)];
                ok = cols <= pitch && rows <= 1024 &&
                     SUCCEEDED(d->CreateCommittedResource(&h, D3D12_HEAP_FLAG_NONE, &t, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&image)));
                if (!ok) break;
                const uint64_t offset = uint64_t(e * kinds + k) * block;
                const auto& from = bytes[size_t(e)][size_t(k)];
                for (UINT r = 0; r < rows; ++r) std::memcpy(to + offset + size_t(r) * pitch, from.data() + size_t(r) * cols, cols);
                D3D12_TEXTURE_COPY_LOCATION dst{image, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}}, src{upload, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
                dst.SubresourceIndex = 0;
                src.PlacedFootprint = {offset, {DXGI_FORMAT_R8_UINT, cols, rows, 1, pitch}};
                list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
                D3D12_RESOURCE_BARRIER b{D3D12_RESOURCE_BARRIER_TYPE_TRANSITION, D3D12_RESOURCE_BARRIER_FLAG_NONE, {}};
                b.Transition = {image, 0, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_SHADING_RATE_SOURCE};
                list->ResourceBarrier(1, &b);
            }
        upload->Unmap(0, nullptr);
        ok = SUCCEEDED(list->Close()) && ok;
        if (ok) {
            ID3D12CommandList* l[]{list};
            execute(q, 1, l);
            ok = SUCCEEDED(q->Signal(fence, ++value));
        }
        if (!ok) {   // never used by a list
            release(*s);
            return false;
        }
        made = s.get();
        sets.push_back(std::move(s));
        return true;
    }

public:
    // What the lenses need (null: every pixel) and the size of the pictures for the headset.
    struct Lenses {
        std::array<const lens::Needs*, eyes> needs{};
        std::array<lens::Fov, eyes> fov{};
        std::array<Size, eyes> size{};
        std::array<uint32_t, eyes> turn{};   // another number for another mask
    };
    // `drawn`: the part of the pictures that the world is drawn into, when that is not all of them; the passes have a viewport of that size.
    // On the presenting thread, for a frame drawn for both eyes. Lists recorded from now on use the rates of this view.
    template <class Execute>
    bool view(Execute&& execute, ID3D12Device* d, ID3D12CommandQueue* q, const Warp& left, const Warp& right, Size p, const Lenses& lenses = {}, Size drawn = {}) {
        if (!requested()) { off(); return false; }
        if (!tried) { tried = true; usable = create(d); }
        if (!usable || !p.width || !p.height) return false;
        if (!drawn.width || !drawn.height) drawn = p;
        const Key key{{left, right}, p, drawn, lenses.size, lenses.fov, lenses.turn};
        if (made && !made->key.same(key)) made = nullptr;
        for (size_t i = 0; i < sets.size() && !made; ++i) if (sets[i]->key.same(key)) made = sets[i].get();   // a level chosen again
        ++frames;
        if (made) { made->used = frames; now.store(made, std::memory_order_release); return true; }
        if (fence->GetCompletedValue() < value || !room()) { off(); return false; }
        for (int e = 0; e < eyes; ++e) {
            const auto* needs = lenses.needs[size_t(e)];
            for (int k = 0; k < scales; ++k) {
                const Size z{std::max(1u, p.width >> k), std::max(1u, p.height >> k)};
                bytes[size_t(e)][size_t(k)] = plan(key.shape[size_t(e)], z, tile, float(z.width) / 40, coarse, needs);
            }
            auto& own = bytes[size_t(e)][size_t(scales)];
            own.clear();
            if (needs && needs->coarser() && key.shown[size_t(e)].width && key.shown[size_t(e)].height) own = plan(*needs, key.shown[size_t(e)], tile, coarse);
        }
        if (!send(execute, d, q, key)) { usable = false; off(); return false; }
        made->used = frames;
        now.store(made, std::memory_order_release);
        return true;
    }
    // The frame is shown whole, on a screen: every pixel counts.
    void off() { now.store(nullptr, std::memory_order_release); }
    [[nodiscard]] int count() const { return int(sets.size()); }
    [[nodiscard]] bool on() const { return now.load(std::memory_order_relaxed) != nullptr; }
    [[nodiscard]] uint32_t tileSize() const { return tile; }
    // The share that is drawn in full for an eye: of the game's picture, or of the headset's.
    [[nodiscard]] float fine(int eye, bool own = false) const { return made ? made->fine[size_t(eye)][own] : 1.f; }

    // For the add-on's own drawing on the headset's picture of one eye, null when all of it is seen.
    [[nodiscard]] ID3D12Resource* own(int eye) const {
        const Set* s = now.load(std::memory_order_acquire);
        return s && eye >= 0 && eye < eyes ? s->own[size_t(eye)] : nullptr;
    }
    // The image for a pass whose viewport has this size, null when it has none.
    [[nodiscard]] ID3D12Resource* image(bool second, UINT n, const D3D12_VIEWPORT* v) const {
        const Set* s = now.load(std::memory_order_acquire);
        if (!s || !n || !v || v->TopLeftX != 0 || v->TopLeftY != 0) return nullptr;
        for (size_t k = 0; k < size_t(requested()); ++k)
            if (v->Width == float(s->size[k].width) && v->Height == float(s->size[k].height)) return s->image[second][k];
        return nullptr;
    }
};
inline Rates rates;

// What was set on a list last, so that unchanged rates cost nothing.
struct List {
    ID3D12Resource* set{};
    bool effect{};
};
// setRate, setImage: the list's own functions, as they were before any hook.
template <class SetRate, class SetImage>
inline void apply(List& state, ID3D12GraphicsCommandList* list, ID3D12Resource* image, bool effect, SetRate&& setRate, SetImage&& setImage) {
    effect = effect && image;   // smoke and flames (effect_rate.hpp): 2x2 at least, on the picture itself only
    if (state.set == image && state.effect == effect) return;
    const D3D12_SHADING_RATE_COMBINER with[]{D3D12_SHADING_RATE_COMBINER_PASSTHROUGH,
                                             effect ? D3D12_SHADING_RATE_COMBINER_MAX : image ? D3D12_SHADING_RATE_COMBINER_OVERRIDE : D3D12_SHADING_RATE_COMBINER_PASSTHROUGH};
    setRate(list, effect ? D3D12_SHADING_RATE_2X2 : D3D12_SHADING_RATE_1X1, with);
    if (state.set != image) setImage(list, image);
    state = {image, effect};
}

// One recording of a game's list and of its copy for the second eye. The rates are settled at a draw: by then the
// viewport and the target are known, in whichever order they came.
struct Recording {
    List game, second;
    D3D12_VIEWPORT port{};
    bool any{}, changed{}, effect{};
    void viewport(UINT n, const D3D12_VIEWPORT* v) {
        any = n && v;
        if (any) port = *v;
        changed = true;
    }
    // A new pipeline: does it draw smoke or flames?
    void pipeline(bool counts) {
        changed = changed || counts != effect;
        effect = counts;
    }
    // ui: the list draws the UI, which is shown whole on a panel.
    template <class SetRate, class SetImage>
    void draw(ID3D12GraphicsCommandList* own, ID3D12GraphicsCommandList* copy, bool ui, SetRate&& setRate, SetImage&& setImage) {
        if (!changed) return;
        changed = false;
        const UINT n = any && !ui;
        apply(game, own, rates.image(false, n, &port), effect, setRate, setImage);
        if (copy) apply(second, copy, rates.image(true, n, &port), effect, setRate, setImage);
    }
};

} // namespace ac6::unseen
