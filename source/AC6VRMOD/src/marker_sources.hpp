#pragma once
#include "marker_frame.hpp"
#include "marker_device.hpp"
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <mutex>
#include <type_traits>
#include <utility>

namespace ac6 {
// In-process V1, x64 only. A widget instance is joined to its own scene
// anchor, never to a screen position, a model number or the nearest actor.
struct MarkerStamp {
    XrTime time{};
    uint64_t generation{},update{}; // Monotonic world epoch and simulation revision.
    bool operator==(const MarkerStamp&) const=default;
};
struct MarkerKey {
    MarkerStamp stamp;
    uint64_t element{},target{}; // Nonzero instance IDs in this world epoch.
    MarkerKind kind{};
    bool operator==(const MarkerKey&) const=default;
};
struct MarkerLayer {
    MarkerKey key;
    D3D12_RECT texels{}; // Integer texels on a dedicated atlas, never HUD coordinates.
    // The game widget renderer drew the complete element into this tile
    // instead of the flat HUD. No alpha/color inference is performed here.
    static constexpr UINT originalWidget=1,removedFromHud=2,premultiplied=4;
    static constexpr UINT isolated=originalWidget|removedFromHud|premultiplied;
    UINT proof{};
};
struct MarkerAnchor {
    MarkerKey key;
    Vec point{}; // Actual game-world point, including this widget's attachment offset.
    UINT visible{}; // Bit 0 left, bit 1 right. Unknown eyes must be clear.
};
struct MarkerSubmission {
    UINT size{},count{}; // sizeof(MarkerSubmission) and common length of both lists
    MarkerStamp stamp;
    ID3D12Resource* atlas{}; // Immutable PSR through GPU completion, ready on the eye queue.
    const MarkerLayer* layers{};
    const MarkerAnchor* anchors{}; // Order need not match layers.
};
static_assert(sizeof(MarkerSubmission)==56 && sizeof(MarkerLayer)==72 && sizeof(MarkerAnchor)==64);
static_assert(std::is_trivially_copyable_v<MarkerSubmission>);

class MarkerSources {
    struct Batch {
        Microsoft::WRL::ComPtr<ID3D12Resource> atlas;
        std::array<WorldMarker,MarkerFrame::maxTargets> markers{};
        UINT count{};
    };
    std::mutex mutex;
    XrTime current{},latest{};
    uint64_t generation{},update{};
    bool claimed{};
    Batch pending{};

    static bool collect(const MarkerSubmission& s,Batch& batch){
        if(!s.atlas || !s.layers || !s.anchors || !s.count || s.count>MarkerFrame::maxTargets ||
           !s.stamp.generation || !s.stamp.update) return false;
        auto d=s.atlas->GetDesc();
        if(d.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D || !d.Width || !d.Height ||
           d.Width>D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION || d.Height>D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION ||
           d.DepthOrArraySize!=1 || d.MipLevels!=1 || d.SampleDesc.Count!=1 ||
           (d.Flags&D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE) ||
           (d.Format!=DXGI_FORMAT_R8G8B8A8_UNORM && d.Format!=DXGI_FORMAT_R16G16B16A16_FLOAT)) return false;
        for(UINT i=0;i<s.count;++i){
            const auto& layer=s.layers[i];
            const auto& k=layer.key;
            // A target lock requires the same isolated tile, instance ID,
            // matched scene point and eye visibility as the other widgets.
            // Never accept a vehicle sight through the target stream.
            if(k.stamp!=s.stamp || !k.element || !k.target || layer.proof!=MarkerLayer::isolated ||
               !worldMarkerKind(k.kind))
                return false;
            auto tile=layer.texels;
            if(tile.left<0 || tile.top<0 || tile.left>=tile.right || tile.top>=tile.bottom ||
               UINT(tile.right)>d.Width || UINT(tile.bottom)>d.Height) return false;
            for(UINT j=0;j<i;++j){
                const auto& prior=s.layers[j];
                if(prior.key.element==k.element ||
                   (prior.key.target==k.target && prior.key.kind==k.kind)) return false;
                auto p=prior.texels;
                if(tile.left<p.right && p.left<tile.right && tile.top<p.bottom && p.top<tile.bottom)
                    return false; // One atlas tile per composited widget instance.
            }
            const MarkerAnchor* a=nullptr;
            for(UINT j=0;j<s.count;++j) if(s.anchors[j].key==k){
                if(a) return false;
                a=&s.anchors[j];
            }
            if(!a || !finite(a->point) || a->visible>3) return false;
            if(!a->visible) continue;
            float w=float(d.Width),h=float(d.Height);
            Rect uv{tile.left/w,tile.top/h,tile.right/w,tile.bottom/h};
            batch.markers[batch.count++]={k.kind,k.target,a->point,
                {k.stamp.time,uv,{bool(a->visible&1),bool(a->visible&2)}}};
        }
        // A valid, fully hidden batch still retires its simulation revision.
        // No atlas or points are retained for that case.
        if(batch.count) batch.atlas=s.atlas;
        return true;
    }
public:
    void open(XrTime time){
        Batch retired; // Release COM resources outside the lock.
        std::lock_guard lock(mutex);
        retired=std::move(pending);
        pending={};
        current=time>latest?time:0;
        if(current) latest=current;
        claimed=false;
    }
    XrTime ticket(){
        std::lock_guard lock(mutex);
        return claimed?0:current;
    }
    // One independent producer supplies a complete batch. The first attempt
    // consumes the ticket even when invalid. An old attempt cannot claim it.
    bool submit(const MarkerSubmission& s){
        if(s.size!=sizeof(s) || !s.stamp.time) return false;
        {
            std::lock_guard lock(mutex);
            if(current!=s.stamp.time || claimed) return false;
            claimed=true;
            if(s.stamp.generation<generation ||
               (s.stamp.generation==generation && s.stamp.update<=update)) return false;
        }
        Batch candidate;
        if(!collect(s,candidate)) return false;
        std::lock_guard lock(mutex);
        if(current!=s.stamp.time) return false; // Already presented, cancelled, or superseded.
        generation=s.stamp.generation;
        update=s.stamp.update;
        if(!candidate.count) return false;
        pending=std::move(candidate);
        return true;
    }
    template<class Display>
    bool prepare(Display& display,const Pair& pair,ID3D12Device* device,ID3D12Resource* back,
                 ID3D12Resource* hud,ID3D12Resource* white){
        Batch ready;
        {
            std::lock_guard lock(mutex);
            if(!current || current!=pair.time) return false;
            current=0;
            ready=std::move(pending);
            pending={};
        }
        auto atlas=ready.atlas.Get();
        if(!device || !back || !atlas || atlas==back || atlas==hud || atlas==white) return false;
        if(!ownedBy(atlas,device)) return false;
        return display.prepareMarkers(pair,atlas,std::span(ready.markers).first(ready.count));
    }
};
} // namespace ac6

// Define once in the add-on. Calls are local and synchronous. The caller
// owns the records and a live reference to the texture for the entire call.
#ifdef AC6VR_MARKER_BRIDGE
namespace ac6 { inline MarkerSources markerSources; }
extern "C" __declspec(dllexport) XrTime AC6VRWorldMarkerTicketV1() noexcept {
    try{return ac6::markerSources.ticket();}catch(...){return 0;}
}
extern "C" __declspec(dllexport) BOOL AC6VRSubmitWorldMarkersV1(const ac6::MarkerSubmission* packet) noexcept {
    try{return packet && ac6::markerSources.submit(*packet)?TRUE:FALSE;}catch(...){return FALSE;}
}
#endif
