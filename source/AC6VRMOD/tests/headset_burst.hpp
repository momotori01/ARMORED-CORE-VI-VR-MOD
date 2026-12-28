#pragma once
// Every picture the headset gets for some seconds, both eyes, for faults that last one frame (docs/frame_pacing.md). The GPU makes them small (a square of
// `step` pixels becomes one, averaged), they stay in memory, and a thread of its own writes the file when the burst is over: BURST header, one record per frame,
// then the pictures, RGBX, left and right. build/tmp/ws-bodycam/tools/burst.py reads it. For tests/paced_runtime.cpp only, on its frame loop.
#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>
#pragma comment(lib,"d3d12.lib")
#pragma comment(lib,"d3dcompiler.lib")

class HeadsetBurst {
    template<class T> using Com=Microsoft::WRL::ComPtr<T>;
public:
    struct Frame { uint32_t index{},serial{},kind{};int32_t picture{-1};int64_t display{},meant{},end{}; };   // picture: which of the file's, -1 = none was taken
    struct Eye { ID3D12Resource* image{};DXGI_FORMAT format{}; };
    // `most` pictures at a time, 0 = never.
    HeadsetBurst(UINT most,UINT step):most(std::min(most,400u)),step_(std::clamp(step,1u,32u)){}
    ~HeadsetBurst(){finish();}
    // Once per frame, before `value` is signalled. `wanted`: the burst goes on. The eyes are in RENDER_TARGET, before and after.
    void step(ID3D12Device* device,ID3D12CommandQueue* queue,ID3D12Fence* fence,const std::array<Eye,2>& eyes,Frame now,uint64_t value,bool wanted,const std::string& stem){
        if(!most || broken) return;
        if(!wanted && !frames.empty()) over=ended=true;   // full and still wanted: the next one begins after "wanted" was off once
        if(over){
            if(written){
                if(ended){written=writing=over=ended=false;frames.clear();taken=0;}
            }else if(!writing && fence->GetCompletedValue()>=last){
                if(writer.joinable()) writer.join();
                writing=true;
                writer=std::thread([this,stem]{write(stem);written=true;});
            }
            return;
        }
        if(!wanted) return;
        if(eyes[0].image && eyes[1].image && taken<most){
            if(!root && !prepare(device,eyes)){broken=true;return;}
            if(take(queue,fence,eyes,value)){now.picture=int32_t(taken++);last=value;}
        }
        frames.push_back(now);
        if(taken==most || frames.size()>=size_t(4)*most) over=true;
    }
    void finish(){if(writer.joinable()) writer.join();}
private:
    static constexpr UINT turns=8;
    struct Turn { Com<ID3D12CommandAllocator> allocator;Com<ID3D12GraphicsCommandList> list;uint64_t used{}; };
    const UINT most,step_;
    UINT w{},h{},taken{},turn{};
    bool broken{},over{},ended{};
    std::atomic<bool> writing{},written{};
    uint64_t last{};
    Com<ID3D12RootSignature> root;
    Com<ID3D12PipelineState> state;
    Com<ID3D12DescriptorHeap> heap;
    Com<ID3D12Resource> work,back;
    Com<ID3D12Device> made;
    const uint8_t* bytes{};
    UINT stride{};
    std::array<Turn,turns> ring;
    std::vector<Frame> frames;
    std::thread writer;

    UINT64 whole() const {return UINT64(2)*w*h*4;}
    static bool srgb(DXGI_FORMAT f){return f==DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || f==DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;}
    bool prepare(ID3D12Device* device,const std::array<Eye,2>& eyes){
        const auto d=eyes[0].image->GetDesc();
        w=UINT(d.Width)/step_;h=d.Height/step_;
        if(!w || !h || d.SampleDesc.Count!=1) return false;
        static constexpr char code[]=R"(
Texture2D<float4> eye:register(t0);
RWByteAddressBuffer to:register(u0);
cbuffer C:register(b0){uint every,w,h,at,encode;};
[numthreads(8,8,1)] void main(uint3 id:SV_DispatchThreadID){
    if(id.x>=w || id.y>=h) return;
    float3 s=0;float n=0;
    for(uint y=0;y<every;y+=2) for(uint x=0;x<every;x+=2){s+=eye.Load(int3(id.xy*every+uint2(x,y),0)).rgb;++n;}
    s=saturate(s/n);
    if(encode) s=pow(s,1/2.2);
    const uint3 v=uint3(s*255+.5);
    to.Store(at+4*(id.y*w+id.x),v.r|v.g<<8|v.b<<16|0xFF000000u);
})";
        Com<ID3DBlob> cs,blob,why;
        if(FAILED(D3DCompile(code,sizeof(code)-1,nullptr,nullptr,nullptr,"main","cs_5_0",0,0,&cs,&why))) return false;
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,0,0,0};
        std::array<D3D12_ROOT_PARAMETER,3> p{};
        p[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;p[0].Constants={0,0,5};
        p[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;p[1].DescriptorTable={1,&range};
        p[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;p[2].Descriptor={0,0};
        D3D12_ROOT_SIGNATURE_DESC rd{UINT(p.size()),p.data(),0,nullptr,D3D12_ROOT_SIGNATURE_FLAG_NONE};
        Com<ID3D12RootSignature> r;
        if(FAILED(D3D12SerializeRootSignature(&rd,D3D_ROOT_SIGNATURE_VERSION_1,&blob,&why)) ||
           FAILED(device->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&r)))) return false;
        D3D12_COMPUTE_PIPELINE_STATE_DESC pd{};
        pd.pRootSignature=r.Get();pd.CS={cs->GetBufferPointer(),cs->GetBufferSize()};
        D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,turns*2,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,0};
        if(FAILED(device->CreateComputePipelineState(&pd,IID_PPV_ARGS(&state))) || FAILED(device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&heap)))) return false;
        const auto buffer=[&](D3D12_HEAP_TYPE type,UINT64 size,D3D12_RESOURCE_FLAGS flags,D3D12_RESOURCE_STATES begin,Com<ID3D12Resource>& to){
            D3D12_HEAP_PROPERTIES hp{type};
            D3D12_RESOURCE_DESC b{};
            b.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;b.Width=size;b.Height=b.DepthOrArraySize=b.MipLevels=1;
            b.SampleDesc.Count=1;b.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;b.Flags=flags;
            return SUCCEEDED(device->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&b,begin,nullptr,IID_PPV_ARGS(&to)));
        };
        void* at{};
        if(!buffer(D3D12_HEAP_TYPE_DEFAULT,whole(),D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COMMON,work) ||
           !buffer(D3D12_HEAP_TYPE_READBACK,whole()*most,D3D12_RESOURCE_FLAG_NONE,D3D12_RESOURCE_STATE_COPY_DEST,back) || FAILED(back->Map(0,nullptr,&at))) return false;
        bytes=static_cast<const uint8_t*>(at);
        for(auto& t:ring) if(FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&t.allocator))) ||
            FAILED(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,t.allocator.Get(),nullptr,IID_PPV_ARGS(&t.list))) || FAILED(t.list->Close())) return false;
        stride=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        made=device;root=r;
        return true;
    }
    bool take(ID3D12CommandQueue* queue,ID3D12Fence* fence,const std::array<Eye,2>& eyes,uint64_t value){
        const UINT n=turn%turns;
        auto& t=ring[n];
        if(fence->GetCompletedValue()<t.used || FAILED(t.allocator->Reset()) || FAILED(t.list->Reset(t.allocator.Get(),state.Get()))) return false;
        auto* list=t.list.Get();
        ID3D12DescriptorHeap* heaps[]{heap.Get()};
        list->SetDescriptorHeaps(1,heaps);
        list->SetComputeRootSignature(root.Get());
        list->SetComputeRootUnorderedAccessView(2,work->GetGPUVirtualAddress());
        const auto change=[&](ID3D12Resource* r,D3D12_RESOURCE_STATES a,D3D12_RESOURCE_STATES b){
            D3D12_RESOURCE_BARRIER x{};
            x.Transition={r,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,a,b};
            list->ResourceBarrier(1,&x);
        };
        change(work.Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        for(UINT e=0;e<2;++e){
            const UINT slot=(n*2+e)*stride;
            auto cpu=heap->GetCPUDescriptorHandleForHeapStart();cpu.ptr+=slot;
            auto gpu=heap->GetGPUDescriptorHandleForHeapStart();gpu.ptr+=slot;
            D3D12_SHADER_RESOURCE_VIEW_DESC v{eyes[e].format,D3D12_SRV_DIMENSION_TEXTURE2D,D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING};
            v.Texture2D.MipLevels=1;
            made->CreateShaderResourceView(eyes[e].image,&v,cpu);
            change(eyes[e].image,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            const UINT c[]{step_,w,h,e*w*h*4,UINT(srgb(eyes[e].format))};
            list->SetComputeRoot32BitConstants(0,5,c,0);
            list->SetComputeRootDescriptorTable(1,gpu);
            list->Dispatch((w+7)/8,(h+7)/8,1);
            change(eyes[e].image,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
        }
        change(work.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->CopyBufferRegion(back.Get(),whole()*taken,work.Get(),0,whole());
        change(work.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_COMMON);
        if(FAILED(list->Close())) return false;
        ID3D12CommandList* lists[]{list};
        queue->ExecuteCommandLists(1,lists);
        t.used=value;++turn;
        return true;
    }
    void write(const std::string& stem) const {
        if(!taken || frames.empty()) return;
        char tail[40];
        sprintf_s(tail,"-burst-%06u.bin",frames[0].index);
        const auto name=stem+tail,part=name+".part";
        FILE* f{};
        if(fopen_s(&f,part.c_str(),"wb") || !f) return;
        const uint32_t head[8]{0x54535242,1,w,h,taken,uint32_t(frames.size()),step_,uint32_t(sizeof(Frame))};   // "BRST"
        bool ok=fwrite(head,sizeof(head),1,f)==1 && fwrite(frames.data(),sizeof(Frame),frames.size(),f)==frames.size();
        for(UINT i=0;ok && i<taken;++i) ok=fwrite(bytes+whole()*i,size_t(whole()),1,f)==1;
        ok=!fclose(f) && ok;
        if(ok) MoveFileExA(part.c_str(),name.c_str(),MOVEFILE_REPLACE_EXISTING); else DeleteFileA(part.c_str());
    }
};
