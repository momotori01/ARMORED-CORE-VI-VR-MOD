#pragma once
#include "marker_frame.hpp"
#include "marker_device.hpp"
#include "scene_depth.hpp"
#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>

namespace ac6 {
// What is left of a mark behind something, 0..1. The FCS sight is no thing in the world. The gauge of an enemy that is not
// locked goes away with the enemy. A waypoint is behind the ground or a building most of the time and has to be found all
// the same. `behind`: the locked target's share (scene_depth.hpp).
[[nodiscard]] constexpr float leftBehind(MarkerKind kind,float behind) noexcept {
    return kind==MarkerKind::sight?1.f:kind==MarkerKind::health?0.f:kind==MarkerKind::goal?std::max(behind,.7f):behind;
}

// Nothing is left of it: it must not show where something unseen is.
[[nodiscard]] constexpr bool goesAway(MarkerKind kind) noexcept { return leftBehind(kind,1.f)==0.f; }

// The caller owns the active eye RTV and a frame-local SRV for an isolated,
// premultiplied HUD. Resource transitions, descriptor lifetimes and submission
// belong to the blit pass. No CPU upload or wait is needed when recording.
class MarkerOverlay {
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
    Ptr<ID3D12RootSignature> root;
    Ptr<ID3D12PipelineState> pipeline;
    UINT stride{};
    bool usesDepth{};
    static constexpr char shader[]=R"hlsl(
        cbuffer Marker : register(b0) {
            float4 destination; float4 crop; float4 tile;
#ifdef AC6_SCENE_DEPTH
            float4 corner,acrossU,acrossV;  // Eye::warp. In the fourth ones: MarkerDraw::slant, slope and dim
            float4 limits;                  // 1/m from where on something is in front, 1/near, what is left behind it, 1/m of the ramp
#else
            float4 lean;                    // MarkerDraw::slant and slope, and what is left of it
#endif
        };
        Texture2D<float4> hud : register(t0);
        SamplerState bilinear : register(s0);
#ifdef AC6_SCENE_DEPTH
        Texture2D<float> scene : register(t1);
        // docs/marker_world.md: the depth is near/distance, so its product with 1/near is 1/distance.
        float seen(float2 at) {
            float3 h=corner.xyz+at.x*acrossU.xyz+at.y*acrossV.xyz;
            if(!(h.z>0)) return acrossV.w;
            uint w,t;
            scene.GetDimensions(w,t);
            float2 texel=h.xy/h.z*float2(w,t)-.5;
            int2 base=int2(floor(texel));
            float2 part=texel-base;
            float4 weights=float4((1-part.x)*(1-part.y),part.x*(1-part.y),(1-part.x)*part.y,part.x*part.y);
            float left=0;
            for(int i=0;i<4;++i){
                float d=scene.Load(int3(clamp(base+int2(i&1,i>>1),0,int2(w,t)-1),0));
                left+=weights[i]*lerp(1,limits.z,smoothstep(0,1,(d*limits.y-limits.x)*limits.w));
            }
            return left*acrossV.w;
        }
#else
        float seen(float2 at) { return lean.z; }
#endif
        struct Vertex { float4 pos : SV_POSITION; float2 uv : TEXCOORD0; float2 at : TEXCOORD1; };
        Vertex vs(uint i : SV_VertexID) {
            Vertex v;
            float2 at = float2(i & 1, i >> 1);
            float2 xy = lerp(destination.xy, destination.zw, at);
#ifdef AC6_SCENE_DEPTH
            xy += float2((at.y-.5)*corner.w,(at.x-.5)*acrossU.w);
#else
            xy += float2((at.y-.5)*lean.x,(at.x-.5)*lean.y);
#endif
            v.pos = float4(xy*float2(2,-2)+float2(-1,1),0,1);
            v.uv = lerp(crop.xy, crop.zw, at);
            v.at = xy;
            return v;
        }
        float4 ps(Vertex v) : SV_TARGET {
            uint w,h;
            hud.GetDimensions(w,h);
            // Only the original tile has integer texel boundaries. Rounding
            // recovers them on non-power-of-two atlases (e.g. 16/61*61 < 16).
            // The visible crop can be an arbitrarily thin fractional sliver.
            float2 size = float2(w,h);
            float2 first = round(tile.xy*size)+0.5;
            float2 last = round(tile.zw*size)-0.5;
            // The atlas has one mip. Resolve the narrow strokes over the destination pixel (red attenuation keeps both
            // red and attenuation): a small mark far away has two to four texels to a pixel, and its lines crawl otherwise.
            float2 span=fwidth(v.uv)*size;
            float2 offset=.25*span*step(1.01,span);
            if(any(first>last)) return 0;
            [branch] if(any(offset>0)){
                float2 a=offset,b=float2(offset.x,-offset.y);
                float2 p=v.uv*size;
                return .25*(hud.SampleLevel(bilinear,clamp(p-a,first,last)/size,0)
                           +hud.SampleLevel(bilinear,clamp(p+a,first,last)/size,0)
                           +hud.SampleLevel(bilinear,clamp(p-b,first,last)/size,0)
                           +hud.SampleLevel(bilinear,clamp(p+b,first,last)/size,0))*seen(v.at);
            }
            return hud.SampleLevel(bilinear,clamp(v.uv*size,first,last)/size,0)*seen(v.at);
        }
    )hlsl";
public:
    struct Atlas {
        XrTime time;
        ID3D12DescriptorHeap* heap;
        D3D12_GPU_DESCRIPTOR_HANDLE srv;
    };
    // The scene's depth for this eye, in the atlas's heap. For an overlay made with `depth`.
    struct Scene {
        D3D12_GPU_DESCRIPTOR_HANDLE srv;
        float nearest,behind;
        float columns=1,rows=1;  // the part of it that the world fills
    };
    bool init(ID3D12Device* device,DXGI_FORMAT format,bool redOnly=false,bool depth=false){
        if(!device || format==DXGI_FORMAT_UNKNOWN || (redOnly && depth)) return false;
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,0,0,0};
        D3D12_DESCRIPTOR_RANGE second{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,1,0,0};
        D3D12_ROOT_PARAMETER params[3]{};
        params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants={0,0,depth?28u:16u};
        params[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable={1,&range};
        params[1].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        params[2]=params[1];
        params[2].DescriptorTable={1,&second};
        D3D12_STATIC_SAMPLER_DESC s{};
        s.Filter=D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        s.AddressU=s.AddressV=s.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        s.ComparisonFunc=D3D12_COMPARISON_FUNC_ALWAYS;
        s.MaxAnisotropy=1;
        s.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC sig{depth?3u:2u,params,1,&s,D3D12_ROOT_SIGNATURE_FLAG_NONE};
        Ptr<ID3DBlob> data,vs,ps;
        Ptr<ID3D12RootSignature> newRoot;
        Ptr<ID3D12PipelineState> newPipeline;
        if(FAILED(D3D12SerializeRootSignature(&sig,D3D_ROOT_SIGNATURE_VERSION_1,&data,nullptr)) ||
           FAILED(device->CreateRootSignature(0,data->GetBufferPointer(),data->GetBufferSize(),
                                             IID_PPV_ARGS(&newRoot)))) return false;
        auto compile=[redOnly,depth](const char* entry,const char* profile,ID3DBlob** code){
            const D3D_SHADER_MACRO defs[]={{redOnly?"AC6_RED_ATTENUATION":"AC6_SCENE_DEPTH","1"},{nullptr,nullptr}};
            return D3DCompile(shader,sizeof(shader)-1,"marker_overlay",redOnly || depth?defs:nullptr,nullptr,
                              entry,profile,D3DCOMPILE_ENABLE_STRICTNESS,0,code,nullptr);
        };
        if(FAILED(compile("vs","vs_5_0",&vs)) || FAILED(compile("ps","ps_5_0",&ps))) return false;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
        p.pRootSignature=newRoot.Get();
        p.VS={vs->GetBufferPointer(),vs->GetBufferSize()};
        p.PS={ps->GetBufferPointer(),ps->GetBufferSize()};
        p.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        p.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;
        p.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
        p.RasterizerState.DepthClipEnable=TRUE;
        p.SampleMask=UINT_MAX;
        p.SampleDesc.Count=1;
        p.NumRenderTargets=1;
        p.RTVFormats[0]=format;
        auto& blend=p.BlendState.RenderTarget[0];
        blend.BlendEnable=TRUE;
        blend.SrcBlend=blend.SrcBlendAlpha=D3D12_BLEND_ONE;
        blend.DestBlend=blend.DestBlendAlpha=D3D12_BLEND_INV_SRC_ALPHA;
        blend.BlendOp=blend.BlendOpAlpha=D3D12_BLEND_OP_ADD;
        blend.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_RED|D3D12_COLOR_WRITE_ENABLE_GREEN|
                                    D3D12_COLOR_WRITE_ENABLE_BLUE;
        // Red emission with independent red attenuation. Keep G, B and
        // the destination alpha byte-for-byte, including on filtered edges.
        if(redOnly)blend.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_RED;
        if(FAILED(device->CreateGraphicsPipelineState(&p,IID_PPV_ARGS(&newPipeline)))) return false;
        root.Swap(newRoot);
        pipeline.Swap(newPipeline);
        stride=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        usesDepth=depth;
        return true;
    }

    // `blind`: the scene's depth is missing for the moment, so what goes away behind something is not drawn.
    // Leaves the command list configured for this pass. The next pass must
    // bind its own root signature, descriptor heaps, pipeline and draw state.
    bool record(ID3D12GraphicsCommandList* cmd,D3D12_CPU_DESCRIPTOR_HANDLE target,
                UINT width,UINT height,const Atlas& atlas,const MarkerFrame& frame,
                XrTime time,unsigned eye,bool inheritViewport=false,const Scene* scene=nullptr,bool blind=false) const {
        if(usesDepth!=(scene!=nullptr) || (scene && (!scene->srv.ptr || !(scene->nearest>0)))) return false;
        if(!frame.current(time) || eye>1 || atlas.time!=time || !pipeline || !cmd ||
           (!inheritViewport && (!width || !height)) || width>D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION ||
           height>D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION) return false;
        auto draws=frame.draws(time,eye);
        if(draws.empty()) return true;
        if(!target.ptr || !atlas.heap || !atlas.srv.ptr) return false;
        auto desc=atlas.heap->GetDesc();
        if(desc.Type!=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV ||
           !(desc.Flags&D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE)) return false;
        auto start=atlas.heap->GetGPUDescriptorHandleForHeapStart().ptr;
        if(!stride || atlas.srv.ptr<start || (atlas.srv.ptr-start)%stride ||
           (atlas.srv.ptr-start)/stride>=desc.NumDescriptors) return false;
        D3D12_VIEWPORT view{0,0,float(width),float(height),0,1};
        D3D12_RECT clip{0,0,LONG(width),LONG(height)};
        cmd->OMSetRenderTargets(1,&target,FALSE,nullptr);
        // The two eye viewports may differ from the common depth buffer.
        if(!inheritViewport){
            cmd->RSSetViewports(1,&view);
            cmd->RSSetScissorRects(1,&clip);
        }
        cmd->SetPipelineState(pipeline.Get());
        cmd->SetGraphicsRootSignature(root.Get());
        cmd->SetDescriptorHeaps(1,&atlas.heap);
        cmd->SetGraphicsRootDescriptorTable(1,atlas.srv);
        if(scene) cmd->SetGraphicsRootDescriptorTable(2,scene->srv);
        cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        static_assert(sizeof(Rect)==4*sizeof(float));
        for(auto it=draws.begin();it!=draws.end();++it){
            const auto& draw=*it;
            if(blind && goesAway(draw.kind) && !(draw.over>0)) continue;
            // Keep distinct IDs in the observation list, but blend one copy
            // per visible world/image tuple. Screen overlap alone is valid.
            if(std::any_of(draws.begin(),it,[&](const MarkerDraw& prior){
                return prior.kind==draw.kind && prior.point.x==draw.point.x &&
                       prior.point.y==draw.point.y && prior.point.z==draw.point.z &&
                       prior.tile.left==draw.tile.left && prior.tile.top==draw.tile.top &&
                       prior.tile.right==draw.tile.right && prior.tile.bottom==draw.tile.bottom;
            })) continue;
            Rect constants[]{draw.quad.destinationUV,draw.quad.sourceUV,draw.tile};
            cmd->SetGraphicsRoot32BitConstants(0,12,constants,0);
            if(scene){
                const auto& seenFrom=frame.view(eye);
                const auto ramp=scenedepth::ramp(seenFrom.distance(draw.point),goesAway(draw.kind),draw.body);
                // `over`: behind everything, and that much of it left.
                const bool plain=draw.over>0;
                const float limits[]{plain?-1.f:ramp.from,plain?0.f:1/scene->nearest,plain?std::min(draw.over,1.f):leftBehind(draw.kind,scene->behind),plain?1.f:1/ramp.length};
                auto place=seenFrom.warp;
                place[3]=draw.slant; place[7]=draw.slope; place[11]=plain?1.f:draw.dim;
                for(int i:{0,4,8}){ place[i]*=scene->columns; place[i+1]*=scene->rows; }
                cmd->SetGraphicsRoot32BitConstants(0,12,place.data(),12);
                cmd->SetGraphicsRoot32BitConstants(0,4,limits,24);
            }else{
                const float lean[]{draw.slant,draw.slope,draw.over>0?std::min(draw.over,1.f):draw.dim,0};
                cmd->SetGraphicsRoot32BitConstants(0,4,lean,12);
            }
            cmd->DrawInstanced(4,1,0,0);
        }
        return true;
    }
};

// Opt-in only for a fresh, identified battle HUD. The source is borrowed
// until the caller submits the flat layer. It is never a render target here.
struct MarkerHud {
    XrTime time{};
    ID3D12Resource* source{};
    UINT width{},height{};
    bool battle{};
    bool operator==(const MarkerHud&) const=default;
};
struct MarkerInk {
    MarkerKind kind{};
    uint64_t id{};
    Rect tile{}; // Atlas tile, not coordinates on the flat HUD.
    XrTime depthTime{};
    float depth{};
    // Only supply pixels proven to belong exclusively to this icon.
    // Rectangles use exact, half-open HUD pixel coordinates. Do not infer
    // these from a bounding box, colour match, or potential reticle alone.
    bool exclusive{};
    std::span<const D3D12_RECT> pixels{};
    bool measuredRed{};
};

// The blitter fences each of its three command allocator slots before
// the cockpit callback may write new descriptors for that slot.
class MarkerPass {
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
    MarkerOverlay overlay,redOverlay,depthOverlay;
    bool redReady{},useRed{},depthReady{},depthAsked{},blind{};
    Ptr<ID3D12Resource> scene;                    // the depth texture of this pair, null without one
    std::array<Ptr<ID3D12Resource>,3> scenes;     // as inFlight
    MarkerFrame frame;
    Ptr<ID3D12DescriptorHeap> heap;
    Ptr<ID3D12Resource> pending,upload;
    std::array<Ptr<ID3D12Resource>,3> copies;
    std::array<Ptr<ID3D12Resource>,3> inFlight;
    XrTime time{},latest{};
    UINT stride{};
    unsigned drawn{},attemptedTransfer{};
    MarkerHud flat{};
    std::array<D3D12_RECT,1024> ink{};
    UINT inkCount{};
public:
    void begin(XrTime stamp){
        pending.Reset(); upload.Reset();useRed=false;
        scene.Reset();depthAsked=blind=false;
        flat={};
        inkCount=0;
        // Re-entering an old display time must not re-arm its eye mask.
        // begin(0) cancels the pair on a tracking reset.
        time=stamp && (!latest || stamp>latest)?stamp:0;
        if(time) latest=time;
        drawn=attemptedTransfer=0;
    }
    bool set(ID3D12Device* device,DXGI_FORMAT format,XrTime stamp,
             const MarkerFrame& marks,ID3D12Resource* atlas){
        auto refuse=[](const char* why){markerTally.refused=why;return false;};
        if(!device || !atlas || !stamp || stamp!=time) return refuse("not this pair");
        if(pending || drawn) return refuse("already set or drawn");
        if(marks.draws(stamp,0).empty() && marks.draws(stamp,1).empty()) return refuse(markerOutside);
        auto d=atlas->GetDesc();
        if(d.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.DepthOrArraySize!=1 ||
           d.MipLevels!=1 || d.SampleDesc.Count!=1 || (d.Flags&D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE) ||
           (d.Format!=DXGI_FORMAT_R8G8B8A8_UNORM && d.Format!=DXGI_FORMAT_R16G16B16A16_FLOAT)) return refuse("atlas format");
        if(!ownedBy(atlas,device)) return refuse("atlas on another device");
        if(!heap){
            D3D12_DESCRIPTOR_HEAP_DESC desc{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
                UINT(inFlight.size())*2,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE}; // atlas and depth
            if(!overlay.init(device,format) ||
               FAILED(device->CreateDescriptorHeap(&desc,IID_PPV_ARGS(&heap)))) return refuse("no pipeline");
            stride=device->GetDescriptorHandleIncrementSize(desc.Type);
            // Without it the markers are drawn over everything, as before.
            depthReady=scenedepth::enabled() && depthOverlay.init(device,format,false,true);
        }
        frame=marks;
        pending=atlas;
        markerTally.refused=nullptr;
        return true;
    }
    // Alternative to set() when the original icons also exist on the quad.
    // No match means no extra world draw and no edit to the flat layer.
    bool setFromHud(ID3D12Device* device,DXGI_FORMAT format,const MarkerFrame& marks,
                    ID3D12Resource* atlas,MarkerHud hud,std::span<const MarkerInk> proofs,ID3D12Resource* source=nullptr){
        if(!time || time!=hud.time || !marks.current(time) || pending || drawn || !atlas ||
           !hud.battle || !hud.source || hud.source==atlas || !hud.width || !hud.height ||
           proofs.empty() || proofs.size()>MarkerFrame::maxTargets+1) return false;
        auto src=hud.source->GetDesc();
        if(src.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
           src.Width!=hud.width || src.Height!=hud.height || src.DepthOrArraySize!=1 ||
           src.SampleDesc.Count!=1) return false;
        auto tex=atlas->GetDesc();
        if(tex.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D) return false;
        // A second owner, including an unprojected icon, vetoes the entire
        // conflicting pair of masks. Never remove just half of a shared icon.
        std::array<bool,MarkerFrame::maxTargets+1> conflict{};
        size_t total=0;
        for(const auto& proof:proofs){
            if(proof.pixels.size()>ink.size()-total) return false;
            total+=proof.pixels.size();
        }
        for(size_t i=0;i<proofs.size();++i) for(size_t j=0;j<i;++j){
            const auto& a=proofs[i];
            const auto& b=proofs[j];
            bool clash=a.kind==b.kind && a.id==b.id;
            for(auto r:a.pixels){
                if(clash) break;
                clash=std::any_of(b.pixels.begin(),b.pixels.end(),[&](D3D12_RECT t){
                    return r.left<t.right && r.right>t.left && r.top<t.bottom && r.bottom>t.top;
                });
            }
            if(clash) conflict[i]=conflict[j]=true;
        }
        UINT used=0;
        auto stereo=marks.paired(time,[&](const MarkerDraw& d){
            auto found=std::find_if(proofs.begin(),proofs.end(),[&](const MarkerInk& entry){
                return entry.kind==d.kind && entry.id==d.id;
            });
            if(found==proofs.end() || conflict[found-proofs.begin()] ||
               !found->exclusive || found->depthTime!=time ||
               !(found->depth>0) || !std::isfinite(found->depth) ||
               found->pixels.empty() || found->pixels.size()>ink.size()-used) return false;
            auto tile=found->tile;
            if(tile.left!=d.tile.left || tile.top!=d.tile.top ||
               tile.right!=d.tile.right || tile.bottom!=d.tile.bottom) return false;
            // Mirror the pixel shader's texel-centre guard. An empty or
            // fractional atlas tile cannot prove a successful transfer.
            auto aligned=[](float lo,float hi,float size){
                float a=lo*size,b=hi*size;
                return std::abs(a-std::round(a))<.002f && std::abs(b-std::round(b))<.002f &&
                       std::round(a)<std::round(b);
            };
            if(!aligned(tile.left,tile.right,float(tex.Width)) ||
               !aligned(tile.top,tile.bottom,float(tex.Height))) return false;
            for(auto r:found->pixels)
                if(r.left<0 || r.top<0 || r.left>=r.right || r.top>=r.bottom ||
                   UINT(r.right)>hud.width || UINT(r.bottom)>hud.height) return false;
            for(auto r:found->pixels) ink[used++]=r;
            return true;
        });
        if(source){
            auto b=source->GetDesc();
            D3D12_HEAP_PROPERTIES props{};
            D3D12_HEAP_FLAGS flags{};
            if(b.Dimension!=D3D12_RESOURCE_DIMENSION_BUFFER || b.Width<128u*128u*4u ||
               tex.Width!=128 || tex.Height!=128 || tex.Format!=DXGI_FORMAT_R8G8B8A8_UNORM ||
               FAILED(source->GetHeapProperties(&props,&flags)) || props.Type!=D3D12_HEAP_TYPE_UPLOAD ||
               !ownedBy(source,device)) return false;
        }
        const bool measured=std::any_of(proofs.begin(),proofs.end(),
            [](const MarkerInk& p){return p.measuredRed;});
        if(measured){
            if(!source || proofs.size()!=1 || proofs[0].kind!=MarkerKind::enemyLock)return false;
            if(!redReady) redReady=redOverlay.init(device,format,true);
            if(!redReady)return false;
        }
        if(!used || !set(device,format,time,stereo,atlas)) return false;
        useRed=measured;
        upload=source;
        flat=hud;
        inkCount=used;
        return true;
    }
    // Call from the private XR quad's post-alpha overlay, after both eye
    // copies succeeded. A fresh quad is composed every frame. A failed or
    // absent transfer therefore needs no restore texture or previous mask.
    bool suppressFlat(ID3D12GraphicsCommandList* cmd,ID3D12Resource* quad,
                      D3D12_CPU_DESCRIPTOR_HANDLE quadRtv,MarkerHud hud){
        if(!inkCount || !pending || drawn!=3 || hud!=flat || !cmd || !quad || !quadRtv.ptr ||
           quad==flat.source || quad==pending.Get()) return false;
        auto desc=quad->GetDesc();
        if(desc.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
           !(desc.Flags&D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) ||
           desc.Width!=flat.width || desc.Height!=flat.height) return false;
        constexpr float transparent[4]{};
        cmd->ClearRenderTargetView(quadRtv,transparent,inkCount,ink.data());
        inkCount=0;
        return true;
    }
    bool draw(ID3D12Device* device,ID3D12GraphicsCommandList* cmd,D3D12_CPU_DESCRIPTOR_HANDLE rtv,
              int slot,unsigned eye,ID3D12Resource* instruments){
        if(eye>1) return false;
        // A failed flat transfer cannot be retried on a different list or
        // destination for the same eye. Only begin() can open another pair.
        // Standalone atlas draws have no flat edit and retain their old API.
        if(inkCount){
            const unsigned bit=1u<<eye;
            if(attemptedTransfer&bit) return false;
            attemptedTransfer|=bit;
        }
        if(unsigned(slot)>=inFlight.size() || !device || !cmd || !rtv.ptr) return false;
        if(!pending){
            // If either eye already passed without input, late data would
            // create a spurious monocular marker. Seal this pair instead.
            drawn|=1u<<eye;
            // A quiet frame also reclaims the old atlas after the slot fence.
            inFlight[slot].Reset(); copies[slot].Reset(); scenes[slot].Reset();
            return false;
        }
        if(instruments==pending.Get() ||
           (drawn&(1u<<eye)) || frame.draws(time,eye).empty()) return false;
        auto cpu=heap->GetCPUDescriptorHandleForHeapStart();
        auto gpu=heap->GetGPUDescriptorHandleForHeapStart();
        cpu.ptr+=SIZE_T(slot)*2*stride;
        gpu.ptr+=UINT64(slot)*2*stride;
        // Asked once, so that both eyes of a pair are treated alike.
        if(!depthAsked){
            depthAsked=true;
            if(depthReady && !useRed) scene=scenedepth::store.ready(device);
            blind=depthReady && !useRed && !scene && scenedepth::store.expected();
        }
        scenes[slot]=scene;
        // This blitter slot is fenced by the owner before reuse. Stage once
        // on the same direct list, with no extra queue, CPU wait or file I/O.
        inFlight[slot]=pending;
        if(!drawn)copies[slot].Reset();
        if(upload){
            D3D12_TEXTURE_COPY_LOCATION src{},dst{};
            src.pResource=upload.Get();src.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            src.PlacedFootprint={0,{DXGI_FORMAT_R8G8B8A8_UNORM,128,128,1,512}};
            dst.pResource=pending.Get();
            cmd->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Transition={pending.Get(),0,D3D12_RESOURCE_STATE_COPY_DEST,
                                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
            cmd->ResourceBarrier(1,&barrier);
            copies[slot]=std::move(upload);
        }
        device->CreateShaderResourceView(pending.Get(),nullptr,cpu);
        bool done=false;
        if(scene){
            D3D12_SHADER_RESOURCE_VIEW_DESC view{};
            view.Format=DXGI_FORMAT_R32_FLOAT;
            view.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
            view.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            view.Texture2D.MipLevels=1;
            cpu.ptr+=stride;
            device->CreateShaderResourceView(scene.Get(),&view,cpu);
            D3D12_RESOURCE_BARRIER turn{};
            turn.Transition={scene.Get(),0,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
            cmd->ResourceBarrier(1,&turn);
            const MarkerOverlay::Scene depth{{gpu.ptr+stride},scenedepth::store.lens(),scenedepth::behind(),scenedepth::store.columns(),scenedepth::store.rows()};
            done=depthOverlay.record(cmd,rtv,0,0,{time,heap.Get(),gpu},frame,time,eye,true,&depth);
            std::swap(turn.Transition.StateBefore,turn.Transition.StateAfter);
            cmd->ResourceBarrier(1,&turn);
            if(done) ++markerTally.shaded;
        }else done=(useRed?redOverlay:overlay).record(cmd,rtv,0,0,{time,heap.Get(),gpu},frame,time,eye,true,nullptr,blind);
        if(!done) return false;
        drawn|=1u<<eye;
        ++markerTally.eyes;
        return true;
    }
};
}
