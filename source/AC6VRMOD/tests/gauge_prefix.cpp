#include "gauge_prefix_probe.hpp"
#include <vector>
// Synthetic WARP test only. No game device, hooks, process, runtime or assets.
#include <windows.h>
#include <dxgi1_4.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#undef assert
#define assert(test) do{ if(!(test)){ std::fprintf(stderr,"failed at %d %s\n",__LINE__,#test);std::exit(3); } }while(false)
#include <cstring>
using Microsoft::WRL::ComPtr;
#define ok(hr) check((hr),__LINE__)
static void check(HRESULT hr,int line) {
    if(FAILED(hr)){std::fprintf(stderr,"hr=%08lx line=%d\n",hr,line);std::exit(4);}
}
static constexpr char hlsl[]=R"(
struct V { float4 p : SV_Position; };
V vs(uint id : SV_VertexID){
    V o;
    o.p=float4(id==1 ? 3 : -1,id==2 ? 3 : -1,0,1);
    return o;
}
float4 ps(V i) : SV_Target {return float4(1,0,0,0);}
)";
ComPtr<ID3DBlob> compile(const char* entry,const char* target){
    ComPtr<ID3DBlob> out,err;
    auto hr=D3DCompile(hlsl,sizeof(hlsl)-1,nullptr,nullptr,nullptr,entry,target,0,0,&out,&err);
    if(err) std::fputs(static_cast<char*>(err->GetBufferPointer()),stderr);
    ok(hr);return out;
}
constexpr auto direct=D3D12_COMMAND_LIST_TYPE_DIRECT;

int main(int argc,char** argv){
    if(argc!=2 || std::strcmp(argv[1],"--warp-gauge-prefix"))return 2;
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> warp;
    ComPtr<ID3D12Device> d;
    ok(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory)));
    ok(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
    ok(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&d)));
    auto make=[&](D3D12_HEAP_TYPE heap,UINT64 bytes,D3D12_RESOURCE_STATES state,bool target=false){
        D3D12_HEAP_PROPERTIES h{};h.Type=heap;h.CreationNodeMask=h.VisibleNodeMask=1;
        D3D12_RESOURCE_DESC b{};
        b.Dimension=target?D3D12_RESOURCE_DIMENSION_TEXTURE2D:D3D12_RESOURCE_DIMENSION_BUFFER;
        b.Layout=target?D3D12_TEXTURE_LAYOUT_UNKNOWN:D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        b.Width=bytes;b.Height=target?1080u:1u;b.MipLevels=b.DepthOrArraySize=1;b.SampleDesc.Count=1;
        if(target){b.Format=DXGI_FORMAT_R8G8B8A8_UNORM;b.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;}
        ComPtr<ID3D12Resource> out;
        ok(d->CreateCommittedResource(&h,D3D12_HEAP_FLAG_NONE,&b,state,nullptr,IID_PPV_ARGS(&out)));
        return out;
    };
    auto upload=make(D3D12_HEAP_TYPE_UPLOAD,228*2,D3D12_RESOURCE_STATE_GENERIC_READ);
    auto rt=make(D3D12_HEAP_TYPE_DEFAULT,1920,D3D12_RESOURCE_STATE_RENDER_TARGET,true);
    void* p=nullptr;D3D12_RANGE none{};
    ok(upload->Map(0,&none,&p));
    unsigned short tri[228]={0,1,2};
    std::memcpy(p,tri,sizeof(tri));upload->Unmap(0,nullptr);
    auto heap=[&](D3D12_DESCRIPTOR_HEAP_TYPE type,D3D12_DESCRIPTOR_HEAP_FLAGS flags){
        D3D12_DESCRIPTOR_HEAP_DESC desc{type,3,flags,0};
        ComPtr<ID3D12DescriptorHeap> result;
        ok(d->CreateDescriptorHeap(&desc,IID_PPV_ARGS(&result)));return result;
    };

    auto rtvHeap=heap(D3D12_DESCRIPTOR_HEAP_TYPE_RTV,D3D12_DESCRIPTOR_HEAP_FLAG_NONE);

    auto target=rtvHeap->GetCPUDescriptorHandleForHeapStart();
    d->CreateRenderTargetView(rt.Get(),nullptr,target);
    D3D12_ROOT_SIGNATURE_DESC rs{};
    ComPtr<ID3DBlob> sig;
    ok(D3D12SerializeRootSignature(&rs,D3D_ROOT_SIGNATURE_VERSION_1,&sig,nullptr));
    ComPtr<ID3D12RootSignature> root;
    ok(d->CreateRootSignature(0,sig->GetBufferPointer(),sig->GetBufferSize(),IID_PPV_ARGS(&root)));
    auto vs=compile("vs","vs_5_0"),ps=compile("ps","ps_5_0");
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};
    pd.pRootSignature=root.Get();
    pd.VS={vs->GetBufferPointer(),vs->GetBufferSize()};pd.PS={ps->GetBufferPointer(),ps->GetBufferSize()};
    pd.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;pd.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
    pd.RasterizerState.DepthClipEnable=TRUE;
    pd.BlendState.RenderTarget[0].RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
    pd.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pd.NumRenderTargets=1;pd.RTVFormats[0]=DXGI_FORMAT_R8G8B8A8_UNORM;pd.SampleDesc.Count=1;
    pd.SampleMask=0xffffffff;
    ComPtr<ID3D12PipelineState> pipeline;
    ok(d->CreateGraphicsPipelineState(&pd,IID_PPV_ARGS(&pipeline)));
    ComPtr<ID3D12CommandQueue> q;
    D3D12_COMMAND_QUEUE_DESC qd{};
    ok(d->CreateCommandQueue(&qd,IID_PPV_ARGS(&q)));
    ComPtr<ID3D12CommandAllocator> a;
    ComPtr<ID3D12GraphicsCommandList> cmd;
    ok(d->CreateCommandAllocator(direct,IID_PPV_ARGS(&a)));
    using namespace huddelta::prefix;
    auto dark=make(D3D12_HEAP_TYPE_DEFAULT,1920,D3D12_RESOURCE_STATE_RENDER_TARGET,true);
    auto light=make(D3D12_HEAP_TYPE_DEFAULT,1920,D3D12_RESOURCE_STATE_RENDER_TARGET,true);
    auto step=d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    auto black=target,white=target;black.ptr+=step;white.ptr+=2*step;
    d->CreateRenderTargetView(dark.Get(),nullptr,black);
    d->CreateRenderTargetView(light.Get(),nullptr,white);
    Stamp stamp{821,12,61,1,12345,40};
    // Synthetic data is not tagged with an observed game frame.
    std::vector<unsigned char> scratch(bytes);
    Result result{};
    assert(!summarize(scratch.data(),bytes,stamp,result));
    std::memset(scratch.data()+whiteBefore*block,255,block);
    std::memset(scratch.data()+whiteAfter*block,255,block);
    assert(!summarize(scratch.data(),bytes-1,stamp,result));
    assert(summarize(scratch.data(),bytes,stamp,result));
    assert(!result.acs.original.changed && !result.boost.second.changed);
    scratch[blackAfter*block+3]=12;
    scratch[whiteAfter*block+zones[1].offset]=0;
    assert(summarize(scratch.data(),bytes,stamp,result));
    assert(result.acs.second.alpha==1 && !result.acs.second.rgb && result.acs.dark.changed==1 &&
           !result.acs.light.changed && !result.boost.dark.changed && result.boost.light.rgb==1);
    std::puts("PASS blank, truncated, missing white clear, alpha-only and white-only");
    enum Fault { valid,blank,boost,dirty,stopped,missing,order,wrongRank,wrongSource,wrongClock,wrongList,
                 bound,inPass,queries,predicated,badState,unleased,badPublication,recovered };
    for(unsigned n=0;n<=recovered;++n){
        ++stamp.recording;++stamp.frame;++stamp.qpc;
        ok(a->Reset());
        ok(d->CreateCommandList(0,direct,a.Get(),pipeline.Get(),IID_PPV_ARGS(&cmd)));
        Capture probe;
        auto invalid=stamp;invalid.firstDraw=0;
        assert(!probe.open(invalid,q.Get(),cmd.Get(),rt.Get(),dark.Get(),light.Get()));
        assert(!probe.open(stamp,q.Get(),cmd.Get(),rt.Get(),dark.Get(),dark.Get()));
        assert(probe.open(stamp,q.Get(),cmd.Get(),rt.Get(),dark.Get(),light.Get()));
        auto read=[&](Step stage,ID3D12Resource* source,unsigned rank){
            Capture::Proof proof{stamp,cmd.Get(),source,rank,true,true,true,true,true,true};
            if(stage==originalAfter){
                if(n==wrongRank)++proof.rank;
                if(n==wrongClock)--proof.stamp.qpc;
                if(n==wrongList)++proof.stamp.recording;
                if(n==wrongSource)proof.resource=dark.Get();
                if(n==bound)proof.unbound=false;
                if(n==inPass)proof.passClosed=false;
                if(n==queries)proof.clearOfQueries=false;
                if(n==predicated)proof.unpredicated=false;
                if(n==badState)proof.stateRT=false;
                if(n==unleased)proof.isolated=false;
                if(n==order)stage=blackBefore;
            }
            return probe.visit(stage,proof);
        };
        const float zero[4]{},ones[4]{1,1,1,1};
        const D3D12_RECT existing{755,900,760,901};
        cmd->ClearRenderTargetView(target,zero,0,nullptr);
        cmd->ClearRenderTargetView(target,ones,1,&existing);
        assert(read(originalBefore,rt.Get(),1));
        cmd->SetGraphicsRootSignature(root.Get());
        D3D12_VIEWPORT vp{0,0,1920,1080,0,1};
        cmd->RSSetViewports(1,&vp);
        cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        D3D12_INDEX_BUFFER_VIEW ib{upload->GetGPUVirtualAddress(),228*2,DXGI_FORMAT_R16_UINT};
        cmd->IASetIndexBuffer(&ib);
        cmd->OMSetRenderTargets(1,&target,FALSE,nullptr);
        D3D12_RECT stray{100,900,400,920}; // AP region is outside both probes.
        D3D12_RECT one=n==blank?stray:D3D12_RECT{750,900,770,904};
        cmd->RSSetScissorRects(1,&one);
        cmd->DrawIndexedInstanced(228,1,0,0,0);
        cmd->ClearRenderTargetView(black,zero,0,nullptr);
        cmd->ClearRenderTargetView(white,n==dirty?zero:ones,0,nullptr);
        assert(read(whiteBefore,light.Get(),2));
        cmd->OMSetRenderTargets(1,&white,FALSE,nullptr);
        bool okSequence=read(originalAfter,rt.Get(),2);
        assert(okSequence==(n<order || n>unleased));
        if(okSequence)assert(read(blackBefore,dark.Get(),2));
        D3D12_RECT two=n==blank?stray:n==boost?D3D12_RECT{1458,928,1463,932}:D3D12_RECT{765,902,775,906};
        cmd->RSSetScissorRects(1,&two);
        cmd->DrawInstanced(6,1,0,0);
        cmd->OMSetRenderTargets(1,&black,FALSE,nullptr);
        cmd->DrawInstanced(6,1,0,0);
        if(okSequence)assert(read(whiteAfter,light.Get(),3));
        cmd->OMSetRenderTargets(1,&white,FALSE,nullptr);
        if(okSequence && n!=missing)assert(read(blackAfter,dark.Get(),3));
        // Later writes must not be attributed to #1 or #2.
        cmd->ClearRenderTargetView(black,ones,0,nullptr);
        cmd->ClearRenderTargetView(target,zero,0,nullptr);
        ok(cmd->Close());
        if(n==stopped)probe.cancel();
        assert(probe.submitted(stamp.recording,q.Get())==(okSequence && n!=missing && n!=stopped));
        ID3D12CommandList* batch[]{cmd.Get()};
        q->ExecuteCommandLists(1,batch);
        Result report{};
        assert(!probe.safe() && !probe.poll(stamp,report));
        probe.retired(stamp.recording-1);
        assert(!probe.safe());
        ComPtr<ID3D12CommandAllocator> fresh;
        ok(d->CreateCommandAllocator(direct,IID_PPV_ARGS(&fresh)));
        ok(cmd->Reset(fresh.Get(),nullptr));ok(cmd->Close());
        probe.retired(stamp.recording);
        auto saved=stamp;if(n==badPublication)++saved.frame;
        const auto started=GetTickCount64();
        bool success=false;
        while(!probe.safe()){
            assert(GetTickCount64()-started<4000);
            success=probe.poll(saved,report);
            if(!probe.safe())Sleep(1);
        }
        assert(!probe.poll(saved,report));
        assert(success==(n==valid || n==blank || n==boost || n==recovered));
        if(!success){assert(!report.stamp.valid());continue;}
        auto& acs=report.acs;auto& alt=report.boost;
        assert(report.stamp==stamp && acs.prior==5);
        assert(acs.original.changed==(n==blank?0u:80u));
        if(n==blank)assert(!acs.second.changed && !alt.second.changed);
        if(n==boost)assert(alt.second.changed==20 && alt.second.right==1463 && alt.second.bottom==932 &&
                           !alt.overlap && !acs.second.changed);
        if(n==valid || n==recovered)assert(acs.original.left==750 && acs.original.bottom==904 &&
          acs.original.alpha==5 && acs.second.changed==40 && acs.dark.changed==40 && acs.light.changed==40 &&
          acs.overlap==10 && !alt.second.changed && !alt.original.changed);
    }
    ok(d->GetDeviceRemovedReason());
    std::printf("PASS WARP 19 cases, 2 windows, 6 states, %u bytes, synthetic first=80 second=40 shared=10\n",bytes);
    return 0;
}
