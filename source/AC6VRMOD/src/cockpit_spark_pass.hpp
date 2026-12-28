#pragma once
// Draws SparkFx over the finished cabin of one eye: added to it (smoke
// covers a little), tested against the cabin's own depth, never written into
// it. The pictures are the game's, from a local file made by tools/cockpit_spark_sheets.py; without the
// file SparkFx never reports ready and nothing else changes.
#include "cockpit_spark_fx.hpp"
#include "log.h"
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

namespace ac6 {
class SparkPass {
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
    static constexpr UINT slots=3,layers=2,maxMips=7,sheetSize=1024;
    static constexpr UINT slotBytes=SparkFx::maxCards*UINT(sizeof(SparkFx::Card));
    Ptr<ID3D12RootSignature> signature;
    Ptr<ID3D12PipelineState> pipeline;
    Ptr<ID3D12DescriptorHeap> heap;
    Ptr<ID3D12Resource> texture,upload,cards;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT parts[layers*maxMips]{};
    UINT count{};
    char* mapped{};
    bool copied{};

    static constexpr char shader[]=R"(
cbuffer View:register(b0){float4 rightAxis,upAxis,forwardAxis,origin,frustum;};
Texture2DArray arcs:register(t0);
SamplerState smooth:register(s0);
struct Card {
    float3 centre:CENTRE;float3 across:ACROSS;float3 along:ALONG;
    float4 cell:CELL;float3 light:LIGHT;float kind:KIND;
};
struct Varying {
    float4 clip:SV_Position;float2 at:AT;float2 uv:TEXCOORD0;
    nointerpolation float3 light:LIGHT;nointerpolation float kind:KIND;
};
Varying vs(Card c,uint id:SV_VertexID){
    Varying v;
    v.at=float2(id&1,id>>1)*2-1;
    float3 delta=c.centre+c.across*v.at.x+c.along*v.at.y-origin.xyz;
    float z=dot(delta,forwardAxis.xyz),x=dot(delta,rightAxis.xyz),y=dot(delta,upAxis.xyz);
    // The cabin's own projection (cockpit.cpp), or the depths do not compare.
    v.clip=float4((2*x-(frustum.y+frustum.x)*z)/(frustum.y-frustum.x),
                  (2*y-(frustum.z+frustum.w)*z)/(frustum.z-frustum.w),
                  (z-.025)*1.00250627,z);
    v.uv=lerp(c.cell.xy,c.cell.zw,.5+.5*v.at);
    v.light=c.light;v.kind=c.kind;
    return v;
}
float4 ps(Varying v):SV_Target {
    float a;
    if(v.kind<1.5) a=arcs.Sample(smooth,float3(v.uv,v.kind)).r;
    else if(v.kind<2.5){
        float side=1-abs(v.at.x);
        a=side*side*saturate(2*(1-abs(v.at.y)))*(.55+.45*v.at.y); // bright head
    }else if(v.kind<3.5){
        a=saturate(1-length(v.at));
        a*=a*a;
    }else{
        // Smoke covers a little of what is behind it; all else only adds light.
        a=arcs.Sample(smooth,float3(v.uv,0)).r*(v.kind-4);
        float3 grey=v.light*a;
        if(origin.w<.5) grey=pow(v.light,1/2.2)*a;
        return float4(grey,a);
    }
    // Over-bright light turns white in the core and stays blue at the edge.
    float3 c=1-exp(-v.light*a);
    if(origin.w<.5) c=pow(c,1/2.2);
    return float4(c,0);
}
)";
    static bool make(ID3D12Device* d,UINT64 bytes,ID3D12Resource** out){
        D3D12_HEAP_PROPERTIES props{D3D12_HEAP_TYPE_UPLOAD};
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width=bytes;desc.Height=1;
        desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
        desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        return SUCCEEDED(d->CreateCommittedResource(&props,D3D12_HEAP_FLAG_NONE,&desc,
            D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(out)));
    }
    bool sheets(ID3D12Device* d,const std::filesystem::path& file){
        std::ifstream in(file,std::ios::binary);
        char tag[8]{};
        UINT head[3]{};
        if(!in.read(tag,8) || std::memcmp(tag,"AC6SPK02",8) || !in.read(reinterpret_cast<char*>(head),sizeof(head)) ||
           head[0]!=sheetSize || head[1]!=layers || !head[2] || head[2]>maxMips) return false;
        const UINT mips=head[2];
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width=desc.Height=sheetSize;
        desc.DepthOrArraySize=layers;
        desc.MipLevels=UINT16(mips);
        desc.SampleDesc.Count=1;
        desc.Format=DXGI_FORMAT_R8_UNORM;
        D3D12_HEAP_PROPERTIES local{D3D12_HEAP_TYPE_DEFAULT};
        if(FAILED(d->CreateCommittedResource(&local,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,
                  nullptr,IID_PPV_ARGS(&texture)))) return false;
        count=layers*mips;
        UINT rows[layers*maxMips]{};
        UINT64 widths[layers*maxMips]{},total{};
        d->GetCopyableFootprints(&desc,0,count,0,parts,rows,widths,&total);
        if(!make(d,total,&upload)) return false;
        char* to{};
        D3D12_RANGE none{};
        if(FAILED(upload->Map(0,&none,reinterpret_cast<void**>(&to)))) return false;
        for(UINT i=0;i<count;++i) for(UINT y=0;y<rows[i];++y)
            in.read(to+parts[i].Offset+UINT64(y)*parts[i].Footprint.RowPitch,std::streamsize(widths[i]));
        upload->Unmap(0,nullptr);
        return bool(in);
    }
public:
    // Creates everything or nothing. Never fails the cockpit.
    bool open(ID3D12Device* d,DXGI_FORMAT format,const std::filesystem::path& file){
        if(pipeline) return true;
        if(!sheets(d,file)) return false;
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,0,0,0};
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants={0,0,20};
        params[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable={1,&range};
        params[1].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter=D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        sampler.MaxLOD=D3D12_FLOAT32_MAX;
        sampler.AddressU=sampler.AddressV=sampler.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.ComparisonFunc=D3D12_COMPARISON_FUNC_ALWAYS;
        sampler.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC root{2,params,1,&sampler,D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
        Ptr<ID3DBlob> data,error,vs,ps;
        if(FAILED(D3D12SerializeRootSignature(&root,D3D_ROOT_SIGNATURE_VERSION_1,&data,&error)) ||
           FAILED(d->CreateRootSignature(0,data->GetBufferPointer(),data->GetBufferSize(),IID_PPV_ARGS(&signature)))) return false;
        if(FAILED(D3DCompile(shader,sizeof(shader)-1,"sparks",nullptr,nullptr,"vs","vs_5_0",0,0,&vs,&error)) ||
           FAILED(D3DCompile(shader,sizeof(shader)-1,"sparks",nullptr,nullptr,"ps","ps_5_0",0,0,&ps,&error))){
            LOGE("Spark shader: %s",error?static_cast<char*>(error->GetBufferPointer()):"error");
            return false;
        }
        constexpr auto each=D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA;
        D3D12_INPUT_ELEMENT_DESC attrs[]={
            {"CENTRE",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,each,1},{"ACROSS",0,DXGI_FORMAT_R32G32B32_FLOAT,0,12,each,1},
            {"ALONG",0,DXGI_FORMAT_R32G32B32_FLOAT,0,24,each,1},{"CELL",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,36,each,1},
            {"LIGHT",0,DXGI_FORMAT_R32G32B32_FLOAT,0,52,each,1},{"KIND",0,DXGI_FORMAT_R32_FLOAT,0,64,each,1}};
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
        p.InputLayout={attrs,UINT(std::size(attrs))};
        p.pRootSignature=signature.Get();
        p.VS={vs->GetBufferPointer(),vs->GetBufferSize()};
        p.PS={ps->GetBufferPointer(),ps->GetBufferSize()};
        p.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;
        p.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
        p.RasterizerState.DepthClipEnable=TRUE;
        auto& mix=p.BlendState.RenderTarget[0];
        mix.BlendEnable=TRUE;
        mix.SrcBlend=D3D12_BLEND_ONE;mix.DestBlend=D3D12_BLEND_INV_SRC_ALPHA;
        mix.SrcBlendAlpha=D3D12_BLEND_ZERO;mix.DestBlendAlpha=D3D12_BLEND_ONE;
        mix.BlendOp=mix.BlendOpAlpha=D3D12_BLEND_OP_ADD;
        mix.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
        p.DepthStencilState.DepthEnable=TRUE;
        p.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
        p.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_LESS;
        p.DSVFormat=DXGI_FORMAT_D32_FLOAT;
        p.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        p.SampleMask=UINT_MAX;
        p.SampleDesc.Count=p.NumRenderTargets=1;
        p.RTVFormats[0]=format;
        D3D12_DESCRIPTOR_HEAP_DESC table{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,1,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
        D3D12_RANGE none{};
        if(!make(d,UINT64(slotBytes)*slots,&cards) || FAILED(cards->Map(0,&none,reinterpret_cast<void**>(&mapped))) ||
           FAILED(d->CreateDescriptorHeap(&table,IID_PPV_ARGS(&heap)))) return false;
        d->CreateShaderResourceView(texture.Get(),nullptr,heap->GetCPUDescriptorHandleForHeapStart());
        return SUCCEEDED(d->CreateGraphicsPipelineState(&p,IID_PPV_ARGS(&pipeline)));
    }
    // After the cabin and the hands, with their target and depth still bound.
    // `view` starts with the cabin's 20 camera constants. The blitter has
    // already waited for this slot. Leaves its own pipeline and heap bound.
    void draw(ID3D12GraphicsCommandList* l,int slot,const float* view,const SparkFx& fx,SparkFx::Time now){
        if(!pipeline || slot<0 || slot>=int(slots)) return;
        if(!copied){
            for(UINT i=0;i<count;++i){
                D3D12_TEXTURE_COPY_LOCATION src{},dst{};
                src.pResource=upload.Get();src.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;src.PlacedFootprint=parts[i];
                dst.pResource=texture.Get();dst.SubresourceIndex=i;
                l->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
            }
            D3D12_RESOURCE_BARRIER b{};
            b.Transition={texture.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                          D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
            l->ResourceBarrier(1,&b);
            copied=true;
        }
        if(!fx.live(now)) return;
        auto* to=reinterpret_cast<SparkFx::Card*>(mapped+UINT64(slot)*slotBytes);
        const UINT n=fx.cards(now,{view[12],view[13],view[14]},{to,SparkFx::maxCards});
        if(!n) return;
        l->SetPipelineState(pipeline.Get());
        l->SetGraphicsRootSignature(signature.Get());
        ID3D12DescriptorHeap* heaps[]={heap.Get()};
        l->SetDescriptorHeaps(1,heaps);
        l->SetGraphicsRoot32BitConstants(0,20,view,0);
        l->SetGraphicsRootDescriptorTable(1,heap->GetGPUDescriptorHandleForHeapStart());
        const UINT stride=UINT(sizeof(SparkFx::Card));
        D3D12_VERTEX_BUFFER_VIEW vb{cards->GetGPUVirtualAddress()+UINT64(slot)*slotBytes,n*stride,stride};
        l->IASetVertexBuffers(0,1,&vb);
        l->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        l->DrawInstanced(4,n,0,0);
    }
};
} // namespace ac6
