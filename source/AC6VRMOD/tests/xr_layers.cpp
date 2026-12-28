// xr_layers.hpp: the last picture stays while there is no new one, and for no longer than that.
#include <openxr/openxr.h>
#include "xr_layers.hpp"
#include <cstdio>
#include <cstdlib>
#include <vector>

#define REQUIRE(x) do { if (!(x)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); std::exit(1); } } while (0)

namespace {
struct Ended { XrTime time; uint32_t count; XrSwapchain left, right, quad; float x; };
std::vector<Ended> seen;
XrSwapchain chain(uintptr_t n) { return reinterpret_cast<XrSwapchain>(n); }
const auto session = reinterpret_cast<XrSession>(uintptr_t{7});
constexpr XrTime ms = 1'000'000;
}

extern "C" XRAPI_ATTR XrResult XRAPI_CALL xrEndFrame(XrSession s, const XrFrameEndInfo* info) {
    REQUIRE(s == session && info->type == XR_TYPE_FRAME_END_INFO && info->environmentBlendMode == XR_ENVIRONMENT_BLEND_MODE_OPAQUE);
    Ended e{info->displayTime, info->layerCount};
    for (uint32_t i = 0; i < info->layerCount; ++i) {
        if (info->layers[i]->type == XR_TYPE_COMPOSITION_LAYER_PROJECTION) {
            const auto& p = *reinterpret_cast<const XrCompositionLayerProjection*>(info->layers[i]);
            REQUIRE(i == 0 && p.viewCount == 2);
            e.left = p.views[0].subImage.swapchain;
            e.right = p.views[1].subImage.swapchain;
            e.x = p.views[1].pose.position.x;
        } else e.quad = reinterpret_cast<const XrCompositionLayerQuad*>(info->layers[i])->subImage.swapchain;
    }
    seen.push_back(e);
    return XR_SUCCESS;
}

int main() {
    ac6::LastPicture last;
    const auto show = [&](XrTime t, bool eyes, bool panel, float x = 0) {
        // Everything here dies with the call: what is kept must be a copy.
        XrCompositionLayerProjectionView v[2]{{XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW}, {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW}};
        v[0].subImage.swapchain = chain(1);
        v[1].subImage.swapchain = chain(2);
        v[1].pose.position.x = x;
        XrCompositionLayerProjection p{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
        p.viewCount = 2;
        p.views = v;
        XrCompositionLayerQuad q{XR_TYPE_COMPOSITION_LAYER_QUAD};
        q.subImage.swapchain = chain(3);
        const XrCompositionLayerBaseHeader* list[2]{};
        XrFrameEndInfo info{XR_TYPE_FRAME_END_INFO};
        info.displayTime = t;
        info.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
        info.layers = list;
        if (eyes) list[info.layerCount++] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&p);
        if (panel) list[info.layerCount++] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&q);
        ac6::Layers l;
        REQUIRE(l.take(info) && l.uses(chain(1)) == eyes && l.uses(chain(2)) == eyes && l.uses(chain(3)) == panel && !l.uses(chain(4)));
        REQUIRE(last.end(session, info, true) == XR_SUCCESS);
        return seen.back();
    };
    const auto nothing = [&](XrTime t, bool visible = true) {
        XrFrameEndInfo info{XR_TYPE_FRAME_END_INFO};
        info.displayTime = t;
        info.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
        REQUIRE(last.end(session, info, visible) == XR_SUCCESS);
        REQUIRE(seen.back().time == t);
        return seen.back().count;
    };
    REQUIRE(nothing(1000 * ms) == 0);                       // never a picture yet
    auto e = show(1013 * ms, true, true, .5f);
    REQUIRE(e.count == 2 && e.left == chain(1) && e.right == chain(2) && e.quad == chain(3));
    REQUIRE(nothing(1026 * ms) == 2 && seen.back().left == chain(1) && seen.back().quad == chain(3) && seen.back().x == .5f);
    REQUIRE(nothing(1039 * ms) == 2 && nothing(1052 * ms) == 2);
    REQUIRE(nothing(1113 * ms) == 2);                       // 100 ms
    REQUIRE(nothing(1114 * ms) == 0);                       // and dark
    REQUIRE(nothing(1100 * ms) == 0);                       // it does not come back
    show(1200 * ms, true, false);                           // the game itself is slow: 213 ms a frame (2026-12-23)
    REQUIRE(nothing(1413 * ms) == 1 && nothing(1626 * ms) == 1 && nothing(1839 * ms) == 1);
    REQUIRE(nothing(1852 * ms) == 0);                       // a fourth one: dark
    show(1900 * ms, true, false);
    REQUIRE(nothing(1913 * ms) == 1);
    show(1926 * ms, true, false);                           // counted from the last picture
    REQUIRE(nothing(1939 * ms) == 1 && nothing(1952 * ms) == 1 && nothing(1965 * ms) == 1 && nothing(1978 * ms) == 1);
    show(2000 * ms, true, false);
    e = show(2013 * ms, false, true);
    REQUIRE(e.count == 1 && !e.left && e.quad == chain(3));
    REQUIRE(nothing(2026 * ms) == 1 && !seen.back().left);  // the panel, not the eyes before it
    REQUIRE(nothing(2040 * ms, false) == 0);                // the connection broke
    REQUIRE(nothing(2041 * ms) == 0);
    show(3000 * ms, true, false);
    last.forget();
    REQUIRE(nothing(3013 * ms) == 0);
    // The end of a mission as recorded (perf-ends-42k-2, a restart and a close): the last picture stays until the flat one is there.
    for (const auto& gaps : {std::vector<XrTime>{47, 24, 8, 8, 12, 13, 64}, std::vector<XrTime>{39, 78, 67, 37, 40, 39, 37, 89},
                             std::vector<XrTime>{44, 47, 41, 41, 76, 78, 67, 37, 40, 39, 37, 89}}) {   // the map's step asked: some pictures earlier
        ac6::Layers::leaving = false;
        XrTime t = 4000 * ms;
        show(t, true, true);
        ac6::Layers::leaving = true;
        for (const auto g : gaps) REQUIRE(nothing(t += g * ms) == 2);
        e = show(t += 36 * ms, false, true);
        REQUIRE(e.count == 1 && !e.left);
    }
    ac6::Layers::leaving = true;                            // the flat picture never comes: dark after 1 s
    show(6000 * ms, true, false);
    for (XrTime t = 6013; t <= 7000; t += 13) REQUIRE(nothing(t * ms) == 1);
    REQUIRE(nothing(7001 * ms) == 0);
    ac6::Layers::leaving = false;                           // and in play as before
    show(8000 * ms, true, false);
    REQUIRE(nothing(8013 * ms) == 1 && nothing(8026 * ms) == 1 && nothing(8039 * ms) == 1 && nothing(8101 * ms) == 0);
    XrCompositionLayerBaseHeader odd{XR_TYPE_COMPOSITION_LAYER_CYLINDER_KHR};
    const XrCompositionLayerBaseHeader* list[]{&odd};
    XrFrameEndInfo info{XR_TYPE_FRAME_END_INFO};
    info.layerCount = 1;
    info.layers = list;
    ac6::Layers l;
    REQUIRE(!l.take(info));
    std::puts("xr_layers ok");
}
