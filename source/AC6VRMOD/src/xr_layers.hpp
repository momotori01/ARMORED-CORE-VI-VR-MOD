#pragma once
// What the headset was shown last, with everything xrEndFrame's layers point at, so that it can be shown once more.
//
// A refresh for which there is no picture (the change between the flat panel and stereo, an eye that could not be copied)
// got no layer at all until 41t: one black frame, seen as a flash. Fourteen of them in one trip from the garage to AC TEST
// and back (2026-12-23). Now the last picture stays for a moment. That needs its images untouched: an image that was begun
// for an incomplete picture is not released but used for the next one (Display::blitImage, `kept`).
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>

namespace ac6 {

struct Layers {
    static constexpr int64_t patience = 100'000'000;   // ns: longer without a picture is dark, not a frozen world
    // Unless it was only this many frames. When the game itself is slow (85 to 213 ms a frame, 2026-12-23) two frames
    // without a picture are already longer than that, and the change back from dark is a flash.
    static constexpr unsigned few = 3;
    // A mission's world is being taken down (world_ends.hpp): no picture for 0.2 to 0.8 s, and then the flat one for certain. It
    // was dark in between (20 to 150 ms, perf-ends-42k-2, 2026-12-24). Not for ever: the flat picture may fail to come.
    static constexpr int64_t farewell = 1'000'000'000;
    static inline std::atomic<bool> leaving{false};
    // Without a picture for so many frames and ns: is it time for the dark?
    [[nodiscard]] static bool dark(unsigned missing, int64_t since) noexcept {
        return missing > few && since > (leaving.load(std::memory_order_relaxed) ? farewell : patience);
    }
    XrCompositionLayerProjection projection{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    std::array<XrCompositionLayerProjectionView, 2> views{};
    XrCompositionLayerQuad quad{XR_TYPE_COMPOSITION_LAYER_QUAD};
    bool eyes{}, panel{};
    [[nodiscard]] bool any() const noexcept { return eyes || panel; }
    // Does this picture come from an image of the chain?
    [[nodiscard]] bool uses(XrSwapchain chain) const noexcept {
        return (eyes && (views[0].subImage.swapchain == chain || views[1].subImage.swapchain == chain)) ||
               (panel && quad.subImage.swapchain == chain);
    }
    // False when it is not one of Display's own shapes: both eyes, a panel, or both in this order.
    bool take(const XrFrameEndInfo& info) noexcept {
        *this = {};
        for (uint32_t i = 0; i < info.layerCount; ++i) {
            if (info.layers[i]->type == XR_TYPE_COMPOSITION_LAYER_PROJECTION) {
                projection = *reinterpret_cast<const XrCompositionLayerProjection*>(info.layers[i]);
                if (projection.viewCount != 2) return false;
                std::copy_n(projection.views, 2, views.begin());
                eyes = true;
            } else if (info.layers[i]->type == XR_TYPE_COMPOSITION_LAYER_QUAD) {
                quad = *reinterpret_cast<const XrCompositionLayerQuad*>(info.layers[i]);
                panel = true;
            } else return false;
        }
        return true;
    }
    XrResult end(XrSession session, XrTime time) {
        const XrCompositionLayerBaseHeader* list[2]{};
        XrFrameEndInfo info{XR_TYPE_FRAME_END_INFO};
        info.displayTime = time;
        info.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
        info.layers = list;
        if (eyes) {
            projection.views = views.data();
            list[info.layerCount++] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&projection);
        }
        if (panel) list[info.layerCount++] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&quad);
        return xrEndFrame(session, &info);
    }
};

// The direct loop's xrEndFrame. The pump (xr_pace.hpp) keeps its own.
class LastPicture {
    Layers shown;
    XrTime at{};
    unsigned missing{};     // frames without a picture since then
public:
    void forget() noexcept { *this = {}; }
    // `visible`: the headset shows this refresh at all, and the connection is good.
    XrResult end(XrSession session, const XrFrameEndInfo& info, bool visible) {
        if (info.layerCount) {
            at = shown.take(info) ? info.displayTime : 0;
            missing = 0;
            return xrEndFrame(session, &info);
        }
        if (visible && at && shown.any() && !Layers::dark(++missing, info.displayTime - at))
            return shown.end(session, info.displayTime);
        forget();
        return xrEndFrame(session, &info);
    }
};

}  // namespace ac6
