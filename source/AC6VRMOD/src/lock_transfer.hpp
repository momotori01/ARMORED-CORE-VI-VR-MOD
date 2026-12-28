#pragma once
#include "xr.hpp"
#include "actor_identity.hpp"
#include "marker_sources.hpp"
#include "reticle_layer.hpp"
#include "lock_blend.hpp"
#include <memory>

// Internal present-thread handoff only. No actor inference, stale file replay
// or public API. The retired AC TEST sink must NEVER call this handoff.
namespace ac6 {
class LiveLock {
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
    static constexpr unsigned dimension=128;
    struct Data {
        MarkerAnchor anchor;
        Ptr<ID3D12Resource> black,white;
        Ptr<ID3D12CommandQueue> queue;
        unsigned width{},height{},count{};
        bool measured{};
        std::array<D3D12_RECT,1024> strokes{};
        std::array<uint32_t,dimension*dimension> tile{};
        bool accept(const huddelta::reticle::View& v,LONG centreX,LONG centreY){
            if(v.width!=width || v.height!=height || !v.first || !v.second ||
               !v.additive || v.additive>=v.changed.size() ||
               centreX<64 || centreY<64 || centreX>LONG(width)-64 || centreY>LONG(height)-64) return false;
            for(auto i:v.changed){
                LONG x=LONG(i%width),y=LONG(i/width);
                LONG u=x-centreX+64,t=y-centreY+64;
                // Keep a fully transparent texel border for bilinear filtering.
                if(u<1 || u>=127 || t<1 || t>=127)return false;
                uint32_t px=v.rgba[i];
                // Reject unknown blend signatures for the entire widget.
                // The original changed indices come exclusively from Draft.
                // At measured #94, stored alpha is zero and red already
                // includes source-alpha weighting. At #95/96 red equals
                // alpha, so red + D.r * (1-alpha) equals screen blending.
                // Filter both coefficients together, never threshold alpha.
                if(!(px&255u) || (px&0x00ffff00u) || ((px>>24) && (px>>24)!=(px&255u)))return false;
                tile[t*dimension+u]=measured?px:(px&0xffffffu);
                if(count && strokes[count-1].top==y && strokes[count-1].right==x)
                    ++strokes[count-1].right;
                else{
                    if(count==strokes.size())return false;
                    strokes[count++]={x,y,x+1,y+1};
                }
            }
            return count>0;
        }
    };
    XrTime ticket{},latest{};
    uint64_t generation{},update{};
    std::unique_ptr<Data> ready;
    bool attempted{};
public:
    // Fully owned through the synchronous first-eye call. MarkerPass retains
    // the staging buffer and texture in its existing fenced slots afterwards.
    struct Lease {
        Ptr<ID3D12Resource> atlas,upload;
        std::unique_ptr<Data> data;
        WorldMarker world{};
        MarkerInk proof{};
        HudTransfer packet{};
        bool allocate(ID3D12Device* device){
            D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
            D3D12_RESOURCE_DESC d{};
            d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            d.Width=d.Height=dimension;
            d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;
            d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
            if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,
                D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&atlas))))return false;
            heap.Type=D3D12_HEAP_TYPE_UPLOAD;
            d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
            d.Format=DXGI_FORMAT_UNKNOWN;
            d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            d.Height=1;d.Width=sizeof(data->tile);
            if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,
                D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&upload))))return false;
            D3D12_RANGE none{};
            void* p{};
            if(FAILED(upload->Map(0,&none,&p)))return false;
            std::memcpy(p,data->tile.data(),sizeof(data->tile));
            upload->Unmap(0,nullptr);
            return true;
        }
    };
    void open(XrTime t) noexcept{
        ready.reset();attempted=false;
        ticket=t>latest?t:0;
        if(ticket) latest=ticket;
    }
    // Both the draw and the target must carry the same independently read
    // widget key. A post-retirement diagnostic View cannot enter this API.
    struct Widget {
        MarkerKey key;
        unsigned coreFrame{};
        int64_t qpc{};
        LONG centreX{},centreY{}; // Original widget pivot, not the mask bounds.
        bool exclusive{};
        std::optional<LockBlend> blend{};
    };
    bool observe(actor_identity::Revision now,const actor_identity::Snapshot& snapshot,
                 const MarkerAnchor& anchor,const Widget& drawn,
                 ID3D12CommandQueue* queue,const ervr::HudFrame& captured,
                 huddelta::reticle::Draft& draft,const huddelta::reticle::Final& final,
                 unsigned first,unsigned second) noexcept{
        if(!ticket || now.ticket!=ticket)return false;
        ready.reset();
        if(attempted)return false;
        attempted=true;
        if(now.generation<generation || (now.generation==generation && now.update<=update))return false;
        auto resolved=actor_identity::resolve(now,snapshot);
        if(!resolved)return false;
        // Even a release, occlusion or failed HUD proof retires this verified
        // simulation revision. A later XR ticket cannot revive its old point.
        generation=now.generation;update=now.update;
        if(!resolved->acceptsLock(drawn.key) ||
           !queue || queue->GetDesc().Type!=D3D12_COMMAND_LIST_TYPE_DIRECT ||
           !captured.valid || !captured.tex || !captured.texOverWhite || captured.tex==captured.texOverWhite ||
           captured.format!=DXGI_FORMAT_R8G8B8A8_UNORM || captured.width!=final.width ||
           captured.height!=final.height || !drawn.exclusive || drawn.coreFrame!=final.frame ||
           drawn.qpc!=final.qpc || anchor.key!=drawn.key || anchor.visible!=3 ||
           !finite(anchor.point))return false;
        auto data=std::unique_ptr<Data>(new(std::nothrow) Data{});
        if(!data)return false;
        if(drawn.blend){
            if(!drawn.blend->matches(final.frame,final.qpc))return false;
            data->measured=true;
        }
        data->width=captured.width;data->height=captured.height;
        data->anchor=anchor;
        data->queue=queue;
        data->black=captured.tex;data->white=captured.texOverWhite;
        bool accepted=false;
        auto status=draft.finishInto(final,first,second,[&](const huddelta::reticle::View& v) noexcept {
            accepted=data->accept(v,drawn.centreX,drawn.centreY);
        });
        if(status!=huddelta::reticle::Status::ready || !accepted)return false;
        ready=std::move(data);
        return true;
    }
    std::unique_ptr<Lease> take(const Pair& pair,const ervr::Dx12Frame& f,const ervr::HudFrame& hud,
                                bool isolated) noexcept{
        auto data=std::move(ready);
        const auto t=std::exchange(ticket,0);
        if(!t || t!=pair.time || isolated || !data || !hud.valid ||
           !f.device || !f.backBuffer || data->queue.Get()!=f.queue ||
           data->black.Get()!=hud.tex || data->white.Get()!=hud.texOverWhite ||
           hud.tex==f.backBuffer || hud.texOverWhite==f.backBuffer ||
           data->width!=hud.width || data->height!=hud.height ||
           f.width!=hud.width || f.height!=hud.height || hud.format!=DXGI_FORMAT_R8G8B8A8_UNORM)
            return {};
        for(auto tex:{hud.tex,hud.texOverWhite}){
            Ptr<ID3D12Device> owner;
            auto desc=tex->GetDesc();
            if(FAILED(tex->GetDevice(IID_PPV_ARGS(&owner))) || owner.Get()!=f.device ||
               desc.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
               desc.Width!=f.width || desc.Height!=f.height || desc.Format!=hud.format ||
               desc.DepthOrArraySize!=1 || desc.SampleDesc.Count!=1)return {};
        }
        auto lease=std::unique_ptr<Lease>(new(std::nothrow) Lease{});
        if(!lease)return {};
        const auto& a=data->anchor;
        Rect tile{0,0,1,1};
        lease->world={a.key.kind,a.key.target,a.point,{t,tile,{true,true}}};
        MarkerFrame projected;
        projected.build(pair,std::span(&lease->world,1));
        float depth=0;
        for(int i=0;i<2;++i){
            auto draws=projected.draws(t,i);
            if(draws.size()!=1)return {};
            auto uv=draws[0].quad.sourceUV;
            if(uv.left!=0 || uv.top!=0 || uv.right!=1 || uv.bottom!=1)return {};
            auto& c=pair.eye[i].optical;
            float z=dot(minus(a.point,c.position),c.forward);
            if(!(z>0) || !std::isfinite(z))return {};
            depth+=.5f*z;
        }
        lease->proof={a.key.kind,a.key.target,tile,t,depth,true,
            std::span(data->strokes).first(data->count),data->measured};
        lease->data=std::move(data);
        if(!lease->allocate(f.device))return {};
        lease->packet={hud,{t,hud.tex,f.width,f.height,true},lease->atlas.Get(),
            {&lease->proof,1},{&lease->world,1},{},lease->upload.Get()};
        return lease;
    }
};
inline LiveLock liveLock;
inline void openMarkerWindow(MarkerSources& markers,XrTime t){
    markers.open(t);
    liveLock.open(t);
}
} // namespace ac6
