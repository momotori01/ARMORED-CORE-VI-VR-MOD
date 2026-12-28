#pragma once
#include "coop_garage_invite.hpp"
#include "ac6_blit.h"
#include <d3dcompiler.h>
#include <wrl/client.h>

namespace ac6 {
// Borrowed only for this synchronous finish(). The local producer must compare
// the current native root, ownership and layout *after* pumping callbacks.
struct GaragePass {
    const CoopGarageInvite& owner;
    CoopGarageRow::Sample observed;
    ID3D12Resource* source{};
    bool nativeHighlightSuppressed{},panelClear{};
};

// Last draw on the flat menu quad. No texture loads, no HUD readback and no
// modifications to the native UI resources. PSO lifetime belongs to Display.
class GarageLayer {
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
    Ptr<ID3D12RootSignature> root;
    Ptr<ID3D12PipelineState> pipeline;
    ID3D12Device* device{};
    DXGI_FORMAT format{};
    float flags[4]{};
    static constexpr char shader[]=R"(
cbuffer Params : register(b0) { float selected, guest, enabled, checked; }
float4 vs(uint i : SV_VertexID) : SV_POSITION {
    float2 corner=float2(i==1 || i==2 || i==4, i==2 || i==4 || i==5);
    float2 p=float2(113,450)+corner*float2(330,48);
    return float4(p/float2(960,-540)+float2(-1,1),0,1);
}
float box(float2 p,float x,float y,float w,float h,float radius) {
    float2 q=abs(p-float2(x,y))-float2(w,h)+radius;
    return length(max(q,0))+min(max(q.x,q.y),0)-radius;
}
float bar(float2 p,float x,float y,float X,float Y) {
    float2 a=p-float2(x,y), b=float2(X-x,Y-y);
    return length(a-b*saturate(dot(a,b)/dot(b,b)))-0.93;
}
float oval(float2 p, float x) {
    return max(box(p,x,8,9.38,7.52,4.65),-box(p,x,8,6.28,5.22,2.6));
}
float coop(float2 p) {
    float d=max(oval(p,9.1),-box(p,18,8,4,2.83,0));
    d=min(d,oval(p,30.1));
    d=min(d,oval(p,51.1));
    d=min(d,max(box(p,72.2,5.38,8.47,4.93,3.17),-box(p,72.2,5.38,5.35,2.62,1.43)));
    return min(d,box(p,65.28,8,1.55,7.52,0));
}
float ready(float2 p) {
    float d=abs(box(p,5.8,5,5,4,2.8))-0.94;
    d=min(d,bar(p,0.8,2,0.8,15)); d=min(d,bar(p,6,9,11,15));
    float e=abs(box(p,19,10.3,4.5,4.8,3.6))-0.91;
    d=min(d,max(e,-box(p,24,12.1,2.5,1.55,0)));
    d=min(d,bar(p,15,10,23.5,10));
    d=min(d,abs(box(p,31,12,4.1,3,2.5))-0.91);
    d=min(d,bar(p,28,6,33,6)); d=min(d,bar(p,33,6,35,8)); d=min(d,bar(p,35,8,35,15));
    d=min(d,abs(box(p,43.6,10.3,4.4,4.7,3.4))-0.91);
    d=min(d,bar(p,48,1,48,15));
    d=min(d,bar(p,52,6,56.4,15)); d=min(d,bar(p,61,6,55,19)); d=min(d,bar(p,55,19,52,19));
    return d;
}
// Premultiplied linear light. sRGB target conversion is performed by the RTV.
float4 ps(float4 pos : SV_POSITION) : SV_TARGET {
    float2 p=pos.xy;
    // One 330x48 slot. Only the selected entrance owns a focus band.
    // The guest's Ready indicator is a status readout, not a second cursor.
    float alpha=(guest>0 ? 0 : selected)*(0.73-0.28*(p.x-113)/330);
    float3 bg=float3(0.123,0.235,0.283);
    float d=coop(p-float2(154,466.35));
    d=min(d,max(416.78-p.x,0.575*(p.x-425.82)+0.818*abs(p.y-474.35)));
    float3 color=float3(0.7156935,0.8631572,0.8962694);
    if(guest>0 && p.x>265 && p.x<408){
        d=min(ready(p-float2(321,466)),abs(box(p,302,474.5,8,8,0.2))-0.9);
        if(checked>0) d=min(d,min(bar(p,297.5,474,301,478),bar(p,301,478,307,470)));
        if(enabled<=0) color*=0.58;
        if(enabled<0){
            float2 q=p-float2(395,475);
            d=min(d,length(float2(q.x-clamp(round(q.x/5),-1,1)*5,q.y))-1.2);
        }
    }
    float a=saturate(0.5-d);
    return float4(color*a+bg*alpha*(1-a),a+alpha*(1-a));
}
)";
    bool ensure(ID3D12Device* dev,DXGI_FORMAT fmt){
        if(pipeline) return dev==device && fmt==format;
        if(device) return false; // do not retry shader compilation every frame
        device=dev;
        format=fmt;
        D3D12_ROOT_PARAMETER constants{};
        constants.ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        constants.Constants={0,0,4};
        constants.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC desc{1,&constants};
        Ptr<ID3DBlob> bytes,vs,ps;
        if(FAILED(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&bytes,nullptr)) ||
           FAILED(dev->CreateRootSignature(0,bytes->GetBufferPointer(),bytes->GetBufferSize(),IID_PPV_ARGS(&root))) ||
           FAILED(D3DCompile(shader,sizeof(shader)-1,nullptr,nullptr,nullptr,"vs","vs_5_0",0,0,&vs,nullptr)) ||
           FAILED(D3DCompile(shader,sizeof(shader)-1,nullptr,nullptr,nullptr,"ps","ps_5_0",0,0,&ps,nullptr))) return false;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
        p.pRootSignature=root.Get();
        p.VS={vs->GetBufferPointer(),vs->GetBufferSize()};
        p.PS={ps->GetBufferPointer(),ps->GetBufferSize()};
        p.NumRenderTargets=1;
        p.RTVFormats[0]=fmt;
        p.SampleDesc.Count=1;
        p.SampleMask=UINT_MAX;
        p.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        p.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;
        p.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
        p.RasterizerState.DepthClipEnable=TRUE;
        auto& b=p.BlendState.RenderTarget[0];
        b.BlendEnable=TRUE;
        b.SrcBlend=b.SrcBlendAlpha=D3D12_BLEND_ONE;
        b.DestBlend=b.DestBlendAlpha=D3D12_BLEND_INV_SRC_ALPHA;
        b.BlendOp=b.BlendOpAlpha=D3D12_BLEND_OP_ADD;
        b.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
        return SUCCEEDED(dev->CreateGraphicsPipelineState(&p,IID_PPV_ARGS(&pipeline)));
    }
public:
    bool bind(ervr::BlitParams& bp,ID3D12Device* dev,ID3D12Resource* source,
              int width,int height,std::int64_t time,const GaragePass& pass){
        // Source and destination validated independently. Requiring linearizeSrc
        // excludes the blitter's CopyResource shortcut, which has no callback.
        if(!dev || !source || pass.source!=source || width!=1920 || height!=1080 ||
           !bp.linearizeSrc || bp.overlay || bp.src2 || bp.eyeWarp || bp.blendOver ||
           bp.alphaMode!=ervr::BlitParams::Alpha::Opaque) return false;
        auto desc=source->GetDesc();
        // The archived garage ends on the 10-bit SDR backbuffer (format 24).
        // Its two RGBA8 UI intermediates (28) are NOT flat-menu inputs.
        if(desc.Width!=1920 || desc.Height!=1080 || desc.Format!=DXGI_FORMAT_R10G10B10A2_UNORM ||
           desc.SampleDesc.Count!=1 || desc.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D) return false;
        auto ink=pass.owner.garageInk(pass.observed,time,pass.nativeHighlightSuppressed,pass.panelClear);
        if(!ink || !ensure(dev,bp.dstFormat)) return false;
        flags[0]=float(ink->selected);
        flags[1]=float(ink->guest);
        flags[2]=ink->pending?-1.f:float(ink->enabled);
        flags[3]=float(ink->checked);
        bp.context=this;
        bp.overlay=[](void* ctx,ID3D12GraphicsCommandList* list,D3D12_CPU_DESCRIPTOR_HANDLE,int){
            auto& g=*static_cast<GarageLayer*>(ctx);
            list->SetGraphicsRootSignature(g.root.Get());
            list->SetPipelineState(g.pipeline.Get());
            list->SetGraphicsRoot32BitConstants(0,4,g.flags,0);
            list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            list->DrawInstanced(6,1,0,0);
        };
        return true;
    }
};
} // namespace ac6
