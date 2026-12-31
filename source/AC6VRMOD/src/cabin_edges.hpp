#pragma once
// The outlines of the cabin, the gloves and the pilot, softened as the game softens its own (docs/cockpit_light.md).
//
// The cabin is drawn without multisampling: a hard staircase beside the game's smooth picture. This pass runs behind the
// last glove, over the pixels of the cabin alone, and only where its depth has a step or a crease. Printed writing and the
// instruments have neither: they stay as sharp as they were.
//
// A softened pixel is a mixture of itself and one neighbour. The first pass reads the eye itself and leaves the neighbour's
// colour with its share, in .a, in a picture of its own; the second lays that over the eye. A copy of the whole eye for it, as
// it was until 42e, cost more than all the rest.
//
//   AC6VR_CABIN_SMOOTH=0   every pixel as before
//   AC6VR_CABIN_SMOOTH=2   from a copy, to compare. So it is as well where the eye may not be read
#include "log.h"
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

namespace ac6 {
class CabinEdges {
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
    ID3D12Device* device{};
    Ptr<ID3D12RootSignature> root;
    Ptr<ID3D12PipelineState> pipeline,marks,over;
    Ptr<ID3D12DescriptorHeap> heap,dsv,rtvs;
    UINT increment{},depthStep{};
    ID3D12Resource* rightDepth{};     // the depth of the right eye, where it has one of its own
    static constexpr UINT slots=3;
    D3D12_CPU_DESCRIPTOR_HANDLE depthView(ID3D12Resource* depth) const {
        auto at=dsv->GetCPUDescriptorHandleForHeapStart();
        if(rightDepth && depth==rightDepth) at.ptr+=depthStep;
        return at;
    }
    static constexpr char shader[]=R"hlsl(
cbuffer Size:register(b0){float2 texel;float encoded;float near_;};
Texture2D<float4> picture:register(t0);
Texture2D<float> depth:register(t1);
SamplerState taps:register(s0);
float4 vs(uint id:SV_VertexID):SV_Position{
    // Just before the far end: only what the cabin has covered lies in front of it.
    return float4(id==1?3:-1,id==2?3:-1,.999999,1);
}
float bright(float3 c){float y=dot(c,float3(.299,.587,.114));return encoded>.5?y:sqrt(y);}
float at(int2 p){return depth.Load(int3(p,0));}
float4 soft(float4 pos,bool share){
    int2 p=int2(pos.xy);
    // 1/z is flat over a plane in the picture: what is left is a step or a crease. d = k(1-n/z).
    float d=at(p),w=at(p-int2(1,0)),e=at(p+int2(1,0)),n=at(p-int2(0,1)),s=at(p+int2(0,1));
    float bend=max(abs(w+e-2*d),abs(n+s-2*d));
    if(bend<(1.0026-d)*.004) discard;
    float m=bright(picture.Load(int3(p,0)).rgb);
    float L=bright(picture.Load(int3(p-int2(1,0),0)).rgb),R=bright(picture.Load(int3(p+int2(1,0),0)).rgb);
    float T=bright(picture.Load(int3(p-int2(0,1),0)).rgb),B=bright(picture.Load(int3(p+int2(0,1),0)).rgb);
    float high=max(m,max(max(L,R),max(T,B))),low=min(m,min(min(L,R),min(T,B)));
    float range=high-low;
    if(range<max(.022,high*.09)) discard;
    float a=bright(picture.Load(int3(p+int2(-1,-1),0)).rgb),b=bright(picture.Load(int3(p+int2(1,-1),0)).rgb);
    float c=bright(picture.Load(int3(p+int2(-1,1),0)).rgb),g=bright(picture.Load(int3(p+int2(1,1),0)).rgb);
    float across=abs(a+c-2*L)+2*abs(T+B-2*m)+abs(b+g-2*R),along=abs(a+b-2*T)+2*abs(L+R-2*m)+abs(c+g-2*B);
    bool flat=across>=along;               // the outline runs from side to side
    float one=flat?T:L,two=flat?B:R;
    bool up=abs(one-m)>=abs(two-m);
    float2 step=flat?float2(0,up?-texel.y:texel.y):float2(up?-texel.x:texel.x,0);
    float other=up?one:two,mid=.5*(other+m),slope=abs(other-m)*.25;
    float2 uv=pos.xy*texel,walk=flat?float2(texel.x,0):float2(0,texel.y),edge=uv+step*.5;
    static const float reach[7]={1,1.5,2,2,3,4,8};
    float2 at0=edge,at1=edge;
    float e0=0,e1=0;
    bool end0=false,end1=false;
    [loop] for(int i=0;i<7 && !(end0 && end1);++i){
        if(!end0){at0-=walk*reach[i];e0=bright(picture.SampleLevel(taps,at0,0).rgb)-mid;end0=abs(e0)>=slope;}
        if(!end1){at1+=walk*reach[i];e1=bright(picture.SampleLevel(taps,at1,0).rgb)-mid;end1=abs(e1)>=slope;}
    }
    float2 q0=(edge-at0)/texel,q1=(at1-edge)/texel;
    float far0=flat?q0.x:q0.y,far1=flat?q1.x:q1.y;
    bool first=far0<far1;
    float ends=first?e0:e1;
    float shift=((m-mid)<0)!=(ends<0)?.5-min(far0,far1)/(far0+far1):0;
    // A thin edge that is one pixel wide has no long outline: a little of its surroundings instead.
    float round=(2*(L+R+T+B)+a+b+c+g)/12;
    float dot_=smoothstep(0,1,saturate(abs(round-m)/range));
    shift=max(shift,dot_*dot_*.35);
    if(!share) return float4(picture.SampleLevel(taps,uv+step*shift,0).rgb,1);
    if(shift<.002) discard;
    return float4(picture.SampleLevel(taps,uv+step,0).rgb,shift);
}
float4 ps(float4 pos:SV_Position):SV_Target{return soft(pos,false);}
float4 mark(float4 pos:SV_Position):SV_Target{return soft(pos,true);}
float4 lay(float4 pos:SV_Position):SV_Target{ // picture: what mark() left
    float4 c=picture.Load(int3(pos.xy,0));
    if(c.a==0) discard;
    return c;
}
)hlsl";
public:
    static bool wanted(){
        wchar_t v[4]{};
        return !(GetEnvironmentVariableW(L"AC6VR_CABIN_SMOOTH",v,4)==1 && v[0]==L'0');
    }
    bool ready() const {return pipeline!=nullptr;}
    // depth: R32_TYPELESS. The colours come from a copy of the eye that the cabin keeps for its emergency camera.
    bool open(ID3D12Device* d,DXGI_FORMAT format,ID3D12Resource* depth,ID3D12Resource* ofRight=nullptr){
        device=d;
        marks.Reset();over.Reset();
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,2,0,0,0};
        D3D12_ROOT_PARAMETER p[2]{};
        p[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;p[0].Constants={0,0,4};p[0].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        p[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;p[1].DescriptorTable={1,&range};p[1].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_STATIC_SAMPLER_DESC s{};
        s.Filter=D3D12_FILTER_MIN_MAG_MIP_LINEAR;s.AddressU=s.AddressV=s.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        s.MaxLOD=D3D12_FLOAT32_MAX;s.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC desc{2,p,1,&s,D3D12_ROOT_SIGNATURE_FLAG_NONE};
        Ptr<ID3DBlob> data,error,vs,ps,first,second;
        if(FAILED(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&data,&error)) ||
           FAILED(d->CreateRootSignature(0,data->GetBufferPointer(),data->GetBufferSize(),IID_PPV_ARGS(&root)))) return false;
        if(FAILED(D3DCompile(shader,sizeof(shader)-1,"cabin edges",nullptr,nullptr,"vs","vs_5_0",0,0,&vs,&error)) ||
           FAILED(D3DCompile(shader,sizeof(shader)-1,"cabin edges",nullptr,nullptr,"ps","ps_5_0",0,0,&ps,&error)) ||
           FAILED(D3DCompile(shader,sizeof(shader)-1,"cabin edges",nullptr,nullptr,"mark","ps_5_0",0,0,&first,&error)) ||
           FAILED(D3DCompile(shader,sizeof(shader)-1,"cabin edges",nullptr,nullptr,"lay","ps_5_0",0,0,&second,&error))){
            LOGE("Cabin edges shader: %s",error?static_cast<char*>(error->GetBufferPointer()):"error");
            return false;
        }
        increment=d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        D3D12_DESCRIPTOR_HEAP_DESC h{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,4*slots,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
        if(FAILED(d->CreateDescriptorHeap(&h,IID_PPV_ARGS(&heap)))) return false;
        h={D3D12_DESCRIPTOR_HEAP_TYPE_DSV,2,D3D12_DESCRIPTOR_HEAP_FLAG_NONE};
        if(FAILED(d->CreateDescriptorHeap(&h,IID_PPV_ARGS(&dsv)))) return false;
        h={D3D12_DESCRIPTOR_HEAP_TYPE_RTV,1,D3D12_DESCRIPTOR_HEAP_FLAG_NONE};
        if(FAILED(d->CreateDescriptorHeap(&h,IID_PPV_ARGS(&rtvs)))) return false;
        D3D12_DEPTH_STENCIL_VIEW_DESC view{};
        view.Format=DXGI_FORMAT_D32_FLOAT;view.ViewDimension=D3D12_DSV_DIMENSION_TEXTURE2D;view.Flags=D3D12_DSV_FLAG_READ_ONLY_DEPTH;
        d->CreateDepthStencilView(depth,&view,dsv->GetCPUDescriptorHandleForHeapStart());
        rightDepth=ofRight;
        depthStep=d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
        if(rightDepth) d->CreateDepthStencilView(rightDepth,&view,depthView(rightDepth));
        D3D12_GRAPHICS_PIPELINE_STATE_DESC g{};
        g.pRootSignature=root.Get();
        g.VS={vs->GetBufferPointer(),vs->GetBufferSize()};g.PS={ps->GetBufferPointer(),ps->GetBufferSize()};
        g.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;g.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
        g.BlendState.RenderTarget[0].RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
        g.DepthStencilState.DepthEnable=TRUE;g.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
        g.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_GREATER;
        g.DSVFormat=DXGI_FORMAT_D32_FLOAT;g.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        g.SampleMask=UINT_MAX;g.SampleDesc.Count=g.NumRenderTargets=1;g.RTVFormats[0]=format;
        if(FAILED(d->CreateGraphicsPipelineState(&g,IID_PPV_ARGS(&pipeline)))) return false;
        wchar_t v[4]{};
        if(GetEnvironmentVariableW(L"AC6VR_CABIN_SMOOTH",v,4)==1 && v[0]==L'2') return true;
        g.PS={first->GetBufferPointer(),first->GetBufferSize()};
        Ptr<ID3D12PipelineState> one,two;
        auto two_=g;
        two_.PS={second->GetBufferPointer(),second->GetBufferSize()};
        auto& mix=two_.BlendState.RenderTarget[0];
        mix.BlendEnable=TRUE;
        mix.SrcBlend=D3D12_BLEND_SRC_ALPHA;mix.DestBlend=D3D12_BLEND_INV_SRC_ALPHA;mix.BlendOp=mix.BlendOpAlpha=D3D12_BLEND_OP_ADD;
        mix.SrcBlendAlpha=D3D12_BLEND_ZERO;mix.DestBlendAlpha=D3D12_BLEND_ONE;
        mix.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_RED|D3D12_COLOR_WRITE_ENABLE_GREEN|D3D12_COLOR_WRITE_ENABLE_BLUE;
        if(SUCCEEDED(d->CreateGraphicsPipelineState(&g,IID_PPV_ARGS(&one))) && SUCCEEDED(d->CreateGraphicsPipelineState(&two_,IID_PPV_ARGS(&two)))){
            marks=one;over=two;
        }
        return true;
    }
    // Both may be: the eye read, and `own` drawn to.
    // The share needs its eight bits.
    bool direct(ID3D12Resource* eye,ID3D12Resource* own,DXGI_FORMAT format) const {
        return marks && over && eye && own && (format==DXGI_FORMAT_R8G8B8A8_UNORM || format==DXGI_FORMAT_R8G8B8A8_UNORM_SRGB ||
               format==DXGI_FORMAT_B8G8R8A8_UNORM || format==DXGI_FORMAT_B8G8R8A8_UNORM_SRGB || format==DXGI_FORMAT_R16G16B16A16_FLOAT) && !(eye->GetDesc().Flags&D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE) &&
               (own->GetDesc().Flags&D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
    }
    // eye: RENDER_TARGET before and after. own: a picture of the same size and format that nobody needs now, in the state `rest`;
    // PIXEL_SHADER_RESOURCE afterwards. The depth comes and goes as DEPTH_WRITE. rtv is the eye, bound again at the end.
    void lay(ID3D12GraphicsCommandList* l,int slot,D3D12_CPU_DESCRIPTOR_HANDLE rtv,ID3D12Resource* eye,ID3D12Resource* own,
             D3D12_RESOURCE_STATES& rest,DXGI_FORMAT format,ID3D12Resource* depth,bool encoded){
        if(!direct(eye,own,format) || slot<0 || slot>=int(slots)) return;
        constexpr auto target=D3D12_RESOURCE_STATE_RENDER_TARGET,pixel=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        const auto size=eye->GetDesc();
        auto cpu=heap->GetCPUDescriptorHandleForHeapStart();
        cpu.ptr+=SIZE_T(slot)*4*increment;
        D3D12_SHADER_RESOURCE_VIEW_DESC v{};
        v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;v.Texture2D.MipLevels=1;
        for(auto* from:{eye,own}){
            v.Format=format;device->CreateShaderResourceView(from,&v,cpu);cpu.ptr+=increment;
            v.Format=DXGI_FORMAT_R32_FLOAT;device->CreateShaderResourceView(depth,&v,cpu);cpu.ptr+=increment;
        }
        D3D12_RENDER_TARGET_VIEW_DESC t{};
        t.Format=format;t.ViewDimension=D3D12_RTV_DIMENSION_TEXTURE2D;
        const auto to=rtvs->GetCPUDescriptorHandleForHeapStart();
        device->CreateRenderTargetView(own,&t,to);
        D3D12_RESOURCE_BARRIER b[3]{};
        UINT n=0;
        const auto move=[&](ID3D12Resource* r,D3D12_RESOURCE_STATES from,D3D12_RESOURCE_STATES next){
            if(from!=next) b[n++].Transition={r,0,from,next};
        };
        move(depth,D3D12_RESOURCE_STATE_DEPTH_WRITE,D3D12_RESOURCE_STATE_DEPTH_READ|pixel);move(eye,target,pixel);move(own,rest,target);
        l->ResourceBarrier(n,b);
        const float nothing[4]{};
        l->ClearRenderTargetView(to,nothing,0,nullptr);
        const auto ds=depthView(depth);
        l->OMSetRenderTargets(1,&to,FALSE,&ds);
        l->SetPipelineState(marks.Get());
        l->SetGraphicsRootSignature(root.Get());
        ID3D12DescriptorHeap* heaps[]{heap.Get()};
        l->SetDescriptorHeaps(1,heaps);
        const float c[4]{1.f/float(size.Width),1.f/float(size.Height),encoded?1.f:0.f,0};
        l->SetGraphicsRoot32BitConstants(0,4,c,0);
        auto gpu=heap->GetGPUDescriptorHandleForHeapStart();
        gpu.ptr+=UINT64(slot)*4*increment;
        l->SetGraphicsRootDescriptorTable(1,gpu);
        l->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        l->DrawInstanced(3,1,0,0);
        n=0;
        move(eye,pixel,target);move(own,target,pixel);
        l->ResourceBarrier(n,b);
        rest=pixel;
        l->OMSetRenderTargets(1,&rtv,FALSE,&ds);
        l->SetPipelineState(over.Get());
        gpu.ptr+=UINT64(2)*increment;
        l->SetGraphicsRootDescriptorTable(1,gpu);
        l->DrawInstanced(3,1,0,0);
        n=0;
        move(depth,D3D12_RESOURCE_STATE_DEPTH_READ|pixel,D3D12_RESOURCE_STATE_DEPTH_WRITE);
        l->ResourceBarrier(n,b);
    }
    // copy: the eye as it is now, PIXEL_SHADER_RESOURCE. The depth comes and goes as DEPTH_WRITE; the target stays bound.
    void draw(ID3D12GraphicsCommandList* l,int slot,D3D12_CPU_DESCRIPTOR_HANDLE rtv,ID3D12Resource* copy,DXGI_FORMAT format,
              ID3D12Resource* depth,bool encoded){
        if(!ready() || slot<0 || slot>=int(slots)) return;
        const auto size=copy->GetDesc();
        auto cpu=heap->GetCPUDescriptorHandleForHeapStart();
        cpu.ptr+=SIZE_T(slot)*4*increment;
        D3D12_SHADER_RESOURCE_VIEW_DESC v{};
        v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;v.Texture2D.MipLevels=1;
        v.Format=format;device->CreateShaderResourceView(copy,&v,cpu);cpu.ptr+=increment;
        v.Format=DXGI_FORMAT_R32_FLOAT;device->CreateShaderResourceView(depth,&v,cpu);
        D3D12_RESOURCE_BARRIER b{};
        b.Transition={depth,0,D3D12_RESOURCE_STATE_DEPTH_WRITE,D3D12_RESOURCE_STATE_DEPTH_READ|D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
        l->ResourceBarrier(1,&b);
        const auto ds=depthView(depth);
        l->OMSetRenderTargets(1,&rtv,FALSE,&ds);
        l->SetPipelineState(pipeline.Get());
        l->SetGraphicsRootSignature(root.Get());
        ID3D12DescriptorHeap* heaps[]{heap.Get()};
        l->SetDescriptorHeaps(1,heaps);
        const float c[4]{1.f/float(size.Width),1.f/float(size.Height),encoded?1.f:0.f,0};
        l->SetGraphicsRoot32BitConstants(0,4,c,0);
        auto gpu=heap->GetGPUDescriptorHandleForHeapStart();
        gpu.ptr+=UINT64(slot)*4*increment;
        l->SetGraphicsRootDescriptorTable(1,gpu);
        l->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        l->DrawInstanced(3,1,0,0);
        std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
        l->ResourceBarrier(1,&b);
    }
};
}
