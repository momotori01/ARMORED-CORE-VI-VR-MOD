#include "hud_delta.hpp"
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
#include <cstring>
using Microsoft::WRL::ComPtr;
#define ok(hr) check((hr),__LINE__)
static void check(HRESULT hr,int line) {
    if(FAILED(hr)){std::fprintf(stderr,"hr=%08lx line=%d\n",hr,line);std::abort();}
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

static void testReticleLayer(){
    using namespace huddelta::reticle;
    static unsigned calls=0;
    auto sink=[](const View& view) noexcept {
        ++calls;
        assert(view.frame==123 && view.qpc==456 && view.width==5 && view.height==3);
        assert(view.first==2 && view.second==1 && view.additive==1 && view.rgba.size()==15);
        for(unsigned i=0;i<15;i++){
            uint32_t c=i==0?0x00000080u:i==7?0x80000080u:i==14?0x40400000u:0u;
            assert(view.rgba[i]==c);
        }
    };
    constexpr unsigned pitch=32,plane=128;
    for(int fault=0;fault<=14;++fault){
        Draft draft;assert(draft.begin(123,456,5,3));
        std::array<unsigned char,2*plane> raw{};
        std::memset(raw.data()+plane,255,plane);
        auto add=[&](unsigned x,unsigned y,uint32_t a,uint32_t b,uint32_t c){
            draft.note(x,y,a,b,c);
            std::memcpy(raw.data()+y*pitch+4*x,&c,4);
        };
        draft.lines(123,5,3,0,1);
        add(0,0,fault==1?0xff00u:0u,0x80,0x80);
        draft.lines(123,5,3,1,3);
        // A delayed previous-batch write can still have a sorted index.
        add(2,fault==13?0:1,0,0x80000080u,fault==2?0x44000044u:0x80000080u);
        add(4,2,0,0,0x40400000u);
        Final final{123,5,3,pitch,456,plane,raw};
        if(fault==3)raw[0]^=1;
        if(fault==4)raw[plane+pitch+8]=0;
        if(fault==5)final.frame++;
        if(fault==6)final.qpc++;
        if(fault==7)final.plane=10;
        if(fault==8)draft.cancel();
        if(fault==9)draft.lines(123,5,3,1,2);
        if(fault==10)final.bytes=final.bytes.first(plane);
        if(fault==11)final.pitch=8;
        if(fault==14){raw[0]^=1;raw[pitch+8]^=1;raw[plane+pitch+8]^=1;}
        auto state=draft.finish(final,fault==12?3:2,1,sink);
        assert((state==Status::ready)==(fault==0));
        if(fault==13)assert(state==Status::incomplete);
        const auto e=draft.evidence();
        assert(e.compared==(fault==0 || fault==3 || fault==4 || fault==14?3u:0u));
        assert(e.blackMismatch==(fault==3?1u:fault==14?2u:0u));
        assert(e.whiteMismatch==unsigned(fault==4 || fault==14));
        assert(e.whiteVsOver==(e.compared?2u:0u));
        draft.finish(final,2,1,sink);
        assert(e.compared==draft.evidence().compared);
        assert(calls==1);
    }
    std::puts("PASS isolated RGBA, 14 failed joins/overlaps/cancellation/stale rows, dual evidence, one-shot sink");
}

int main(int argc,char** argv){
    const bool joint=argc==2 && std::strcmp(argv[1],"--joint")==0;
    testReticleLayer();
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
        b.Width=bytes;b.Height=target?359u:1u;b.MipLevels=b.DepthOrArraySize=1;b.SampleDesc.Count=1;
        if(target){b.Format=DXGI_FORMAT_R8G8B8A8_UNORM;b.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;}
        ComPtr<ID3D12Resource> out;
        ok(d->CreateCommittedResource(&h,D3D12_HEAP_FLAG_NONE,&b,state,nullptr,IID_PPV_ARGS(&out)));
        return out;
    };
    auto upload=make(D3D12_HEAP_TYPE_UPLOAD,750*2,D3D12_RESOURCE_STATE_GENERIC_READ);
    auto rt=make(D3D12_HEAP_TYPE_DEFAULT,641,D3D12_RESOURCE_STATE_RENDER_TARGET,true);
    void* p=nullptr;D3D12_RANGE none{};
    ok(upload->Map(0,&none,&p));
    unsigned short tri[750]={0,1,2};
    std::memcpy(p,tri,sizeof(tri));upload->Unmap(0,nullptr);
    auto heap=[&](D3D12_DESCRIPTOR_HEAP_TYPE type,D3D12_DESCRIPTOR_HEAP_FLAGS flags){
        D3D12_DESCRIPTOR_HEAP_DESC desc{type,2,flags,0};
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
    ok(d->CreateCommandList(0,direct,a.Get(),pipeline.Get(),IID_PPV_ARGS(&cmd)));
    using namespace huddelta;
    {
        Retirement life;
        assert(life.record(1,2));life.cancel();assert(life.next()==Retirement::hold);
        assert(!life.externallyDrained());
        life.reset(1);assert(life.next()==Retirement::signal);
        life.queued(false);assert(life.next()==Retirement::quarantine && life.discard);
        assert(life.externallyDrained() && life.next()==Retirement::release);
        life={};assert(life.record(1,2));assert(!life.notify(1,3));
        life.reset(1);assert(life.next()==Retirement::quarantine);
        life={};assert(life.record(1,2));assert(life.notify(1,2));life.reset(1);
        life.queued(true);life.completed(UINT64_MAX);
        assert(life.next()==Retirement::quarantine && life.discard);
        life={};assert(life.record(1,2));assert(life.notify(1,2));assert(!life.notify(1,2));
        life.reset(1);life.queued(true);life.completed(0);assert(!life.safe);life.completed(1);
        assert(life.next()==Retirement::release && life.discard);
        std::puts("PASS wrong queue, repeated submit, failed signal, removed device, no release before retirement");
    }
    // Canonical full frame, alpha-only and RGB-only changes at different
    // scan positions including the row boundary and last pixel.
    Change full;
    for(unsigned y=0;y<1080;++y)for(unsigned x=0;x<1920;++x){
        const unsigned i=y*1920+x;
        full.note(0,(i==0 || i==1919)?0xff000000u:(i==1920 || i==2073599)?1:0,x,y);
    }
    assert(full.mask==0x40d70bd45830aa89ull && full.changed==4 && full.rgb==2 && full.alpha==2);
    assert(full.left==0 && full.top==0 && full.right==1920 && full.bottom==1080);
    std::printf("PASS row-major 1920x1080 alpha/rgb edges key=%016llx\n",full.mask);
    Once sample,group,missing,distance;
    assert(distance.prepare(q.Get(),rt.Get(),76,d.Get(),Mode::distanceProbe));
    assert(sample.prepare(q.Get(),rt.Get(),76));
    assert(group.prepare(q.Get(),rt.Get(),76,d.Get(),Mode::group));
    assert(missing.prepare(q.Get(),rt.Get(),76,d.Get(),Mode::group));
    Draw x{76,94,684,1,1234,230,true,true,true,true,true,true,0,0,15};
    auto bad=x;
    bad.passClosed=false;assert(!bad.accepts(94));
    bad=x;bad.stencil=1;assert(!bad.accepts(94));
    bad=x;bad.otherBound=false;assert(!bad.accepts(94));
    bad=x;bad.instances=4;assert(!bad.accepts(94));
    bad=x;bad.count=750;assert(!bad.accepts(94));
    auto white=rtvHeap->GetCPUDescriptorHandleForHeapStart();
    white.ptr+=d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    auto whiteTex=make(D3D12_HEAP_TYPE_DEFAULT,641,D3D12_RESOURCE_STATE_RENDER_TARGET,true);
    d->CreateRenderTargetView(whiteTex.Get(),nullptr,white);
    const float existing[]={0,0.125f,0,1};
    constexpr float transparent[4]{};
    D3D12_RECT sentinel{0,0,2,2};
    cmd->ClearRenderTargetView(target,transparent,0,nullptr);
    cmd->ClearRenderTargetView(target,existing,1,&sentinel);
    // Corresponding point in NoteDraw: white already bound, outside a render pass.
    cmd->OMSetRenderTargets(1,&white,FALSE,nullptr);
    assert(sample.visit(cmd.Get(),rt.Get(),x));
    assert(group.visit(cmd.Get(),rt.Get(),x));
    assert(missing.visit(cmd.Get(),rt.Get(),x));
    cmd->OMSetRenderTargets(1,&target,FALSE,nullptr);
    D3D12_VIEWPORT vp{0,0,641,359,0,1}; D3D12_RECT rect{21,39,122,99};
    cmd->SetGraphicsRootSignature(root.Get());
    cmd->RSSetViewports(1,&vp);cmd->RSSetScissorRects(1,&rect);
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    D3D12_INDEX_BUFFER_VIEW ib{upload->GetGPUVirtualAddress(),750*2,DXGI_FORMAT_R16_UINT};
    cmd->IASetIndexBuffer(&ib);
    cmd->DrawIndexedInstanced(684,1,0,0,0); // first of two simulated game draws
    cmd->OMSetRenderTargets(1,&white,FALSE,nullptr);
    x.ordinal=95;x.count=750;
    assert(sample.visit(cmd.Get(),rt.Get(),x));
    assert(group.visit(cmd.Get(),rt.Get(),x));
    cmd->OMSetRenderTargets(1,&target,FALSE,nullptr);
    D3D12_RECT secondRect{80,77,180,170};
    cmd->RSSetScissorRects(1,&secondRect);
    cmd->DrawIndexedInstanced(750,1,0,0,0);
    cmd->OMSetRenderTargets(1,&white,FALSE,nullptr);
    Draw edge=x;edge.ordinal=96;edge.count=30;edge.instances=4;
    assert(edge.accepts(96) && !edge.accepts(95));
    bad=edge;bad.instances=1;assert(!bad.accepts(96));
    bad=edge;bad.stencil=1;assert(!bad.accepts(96));
    assert(sample.visit(cmd.Get(),rt.Get(),edge));
    assert(group.visit(cmd.Get(),rt.Get(),edge));
    assert(!missing.visit(cmd.Get(),rt.Get(),edge)); // skipped #95 must not be inferred
    // #96 is one four-instance draw. Its combined area is counted only once.
    cmd->OMSetRenderTargets(1,&target,FALSE,nullptr);
    D3D12_RECT thirdRect{250,40,290,60};
    cmd->RSSetScissorRects(1,&thirdRect);
    cmd->DrawIndexedInstanced(30,4,0,0,0);
    cmd->OMSetRenderTargets(1,&white,FALSE,nullptr);
    Draw last=edge;last.ordinal=97;last.instances=1;
    assert(last.accepts(97) && !edge.accepts(97));
    bad=last;bad.stencil=1;assert(!bad.accepts(97));
    assert(group.visit(cmd.Get(),rt.Get(),last));
    assert(!sample.visit(cmd.Get(),rt.Get(),last));
    Draw text=x;text.ordinal=110;text.count=114;
    Once paired,missedWhite,gauge,bands,stages,lacking,tail,shortTail,noBudget;
    constexpr UINT64 budget=18ull*8388608;
    assert(!noBudget.prepare(q.Get(),rt.Get(),76,d.Get(),Mode::distanceProbe,false,nullptr,budget,true));
    assert(!noBudget.prepare(q.Get(),rt.Get(),76,d.Get(),Mode::gaugeBands,true,nullptr,budget,true));
    assert(!noBudget.prepare(q.Get(),rt.Get(),76,d.Get(),Mode::distanceProbe,true,nullptr,1,true));
    assert(tail.prepare(q.Get(),rt.Get(),76,d.Get(),Mode::distanceProbe,true,nullptr,budget,true));
    assert(shortTail.prepare(q.Get(),rt.Get(),76,d.Get(),Mode::distanceProbe,true,nullptr,budget,true));
    static GaugeStages details;
    details.joint=joint;
    assert(!lacking.prepare(q.Get(),rt.Get(),76,d.Get(),Mode::gaugeBands,true,&details,1));
    assert(lacking.released() && !lacking.device() && !details.size);
    assert(!stages.prepare(q.Get(),rt.Get(),76,d.Get(),Mode::distanceProbe,true,&details));
    assert(!stages.prepare(q.Get(),rt.Get(),76,d.Get(),Mode::gaugeBands,false,&details));
    assert(stages.prepare(q.Get(),rt.Get(),76,d.Get(),Mode::gaugeBands,true,&details));
    unsigned nextStage=23;
    assert(!bands.prepare(q.Get(),rt.Get(),76,d.Get(),Mode::gaugeBands));
    assert(bands.prepare(q.Get(),rt.Get(),76,d.Get(),Mode::gaugeBands,true));
    assert(!gauge.prepare(q.Get(),rt.Get(),76,d.Get(),Mode::gaugeText));
    assert(gauge.prepare(q.Get(),rt.Get(),76,d.Get(),Mode::gaugeText,true));
    assert(paired.prepare(q.Get(),rt.Get(),76,d.Get(),Mode::distanceProbe,true));
    assert(missedWhite.prepare(q.Get(),rt.Get(),76,d.Get(),Mode::distanceProbe,true));
    assert(!missedWhite.visit(cmd.Get(),rt.Get(),text) && missedWhite.released());
    const float opaque[]{1,1,1,1};
    const float attenuated[]{.6f,.6f,.6f,.6f};
    const float opaqueGlyph[]{.85f,.75f,.65f,.4f};
    cmd->ClearRenderTargetView(white,opaque,0,nullptr);
    auto boundary=[&](){
        cmd->OMSetRenderTargets(1,&target,FALSE,nullptr);
        auto g=text;g.ordinal-=79;g.count=g.ordinal==33?312:30;
        assert(!g.accepts(g.ordinal,Mode::distanceProbe));
        auto band=g;band.ordinal=g.ordinal==31?23:g.ordinal==32?28:31;band.count=30;
        while(nextStage<=band.ordinal){
            auto stage=band;stage.ordinal=nextStage++;
            if(joint && (stage.ordinal==24 || stage.ordinal==25))continue;
            stage.directIndexed=!gaugeDirect(stage.ordinal);
            stage.count=!stage.directIndexed?6:stage.ordinal==26 || stage.ordinal==27?12:30;
            assert(stage.acceptsStage(stage.ordinal));
            auto wrong=stage;wrong.directIndexed=!stage.directIndexed;
            assert(!wrong.acceptsStage(stage.ordinal));
            assert(!lacking.visit(cmd.Get(),whiteTex.Get(),stage,true));
            cmd->OMSetRenderTargets(1,&target,FALSE,nullptr);
            assert(stages.visit(cmd.Get(),whiteTex.Get(),stage,true));
            cmd->OMSetRenderTargets(1,&white,FALSE,nullptr);
            assert(stages.visit(cmd.Get(),rt.Get(),stage));
        }
        cmd->OMSetRenderTargets(1,&target,FALSE,nullptr);
        assert(bands.visit(cmd.Get(),whiteTex.Get(),band,true));
        assert(gauge.visit(cmd.Get(),whiteTex.Get(),g,true));
        assert(paired.visit(cmd.Get(),whiteTex.Get(),text,true));
        assert(tail.visit(cmd.Get(),whiteTex.Get(),text,true));
        assert(shortTail.visit(cmd.Get(),whiteTex.Get(),text,true));
        cmd->OMSetRenderTargets(1,&white,FALSE,nullptr);
        assert(bands.visit(cmd.Get(),rt.Get(),band));
        assert(gauge.visit(cmd.Get(),rt.Get(),g));
        assert(paired.visit(cmd.Get(),rt.Get(),text));
        assert(tail.visit(cmd.Get(),rt.Get(),text));
        assert(shortTail.visit(cmd.Get(),rt.Get(),text));
    };
    assert(!text.accepts(110) && !last.accepts(97,Mode::distanceProbe));
    boundary();
    assert(distance.visit(cmd.Get(),rt.Get(),text));
    cmd->OMSetRenderTargets(1,&target,FALSE,nullptr);
    D3D12_RECT under{300,60,312,76};cmd->RSSetScissorRects(1,&under);
    cmd->DrawIndexedInstanced(114,1,0,0,0);
    cmd->OMSetRenderTargets(1,&white,FALSE,nullptr);
    // White dimmer extends beyond the black-visible portion; the recorder
    // must not discard these alpha-only transmission witnesses.
    D3D12_RECT shadow{300,60,340,76};
    cmd->ClearRenderTargetView(white,attenuated,1,&shadow);
    text.ordinal=111;text.count=24;
    boundary();
    assert(distance.visit(cmd.Get(),rt.Get(),text));
    cmd->OMSetRenderTargets(1,&target,FALSE,nullptr);
    D3D12_RECT glyph{306,60,340,76};cmd->RSSetScissorRects(1,&glyph);
    cmd->DrawIndexedInstanced(24,1,0,0,0);
    cmd->OMSetRenderTargets(1,&white,FALSE,nullptr);
    cmd->ClearRenderTargetView(white,opaqueGlyph,1,&glyph);
    text.ordinal=112;text.count=102;
    boundary();
    assert(distance.visit(cmd.Get(),rt.Get(),text));
    if(joint){
        for(unsigned n:{32u,33u}){
            Draw next=x;next.ordinal=n;next.count=n==32?30:312;
            assert(!next.acceptsStage(n) && next.acceptsStage(n,true));
            D3D12_RECT test{321,65,322,66};
            cmd->ClearRenderTargetView(white,n==32?attenuated:opaqueGlyph,1,&test);
            cmd->OMSetRenderTargets(1,&target,FALSE,nullptr);
            assert(stages.visit(cmd.Get(),whiteTex.Get(),next,true));
            cmd->OMSetRenderTargets(1,&white,FALSE,nullptr);
            assert(stages.visit(cmd.Get(),rt.Get(),next));
        }
    }
    // Separate synthetic change after #112, with one overlap on both previous draws.
    const D3D12_RECT mark{316,60,320,64};
    auto end=text;end.ordinal=113;end.count=60;
    assert(!end.accepts(113,Mode::distanceProbe) && end.accepts(113,Mode::distanceProbe,true));
    cmd->OMSetRenderTargets(1,&white,FALSE,nullptr);
    cmd->ClearRenderTargetView(white,existing,1,&mark);
    cmd->OMSetRenderTargets(1,&target,FALSE,nullptr);
    cmd->ClearRenderTargetView(target,existing,1,&mark);
    assert(tail.visit(cmd.Get(),whiteTex.Get(),end,true));
    assert(shortTail.visit(cmd.Get(),whiteTex.Get(),end,true));
    cmd->OMSetRenderTargets(1,&white,FALSE,nullptr);
    assert(tail.visit(cmd.Get(),rt.Get(),end));
    // The original HUD can immediately use its black surface again, unchanged in state.
    cmd->OMSetRenderTargets(1,&target,FALSE,nullptr);
    cmd->ClearRenderTargetView(target,existing,0,nullptr);
    ok(cmd->Close());
    assert(paired.matches(rt.Get(),whiteTex.Get()) && !paired.matches(rt.Get()) &&
           !paired.matches(whiteTex.Get(),rt.Get()) && !paired.matches(rt.Get(),rt.Get()));
    assert(stages.submission(x.recording,q.Get(),16));
    assert(bands.submission(x.recording,q.Get(),16));
    assert(gauge.submission(x.recording,q.Get(),16));
    assert(tail.submission(x.recording,q.Get(),16));
    assert(!shortTail.submission(x.recording,q.Get(),16));
    assert(paired.submission(x.recording,q.Get(),16));
    assert(distance.submission(x.recording,q.Get(),16));
    assert(sample.submission(x.recording,q.Get(),16));
    assert(group.submission(x.recording,q.Get(),16));
    assert(!missing.submission(x.recording,q.Get(),16));
    ID3D12CommandList* work[]={cmd.Get()};
    q->ExecuteCommandLists(1,work);
    assert(stages.present(q.Get(),76,9737,true));
    assert(bands.present(q.Get(),76,9737,true));
    assert(gauge.present(q.Get(),76,9737,true));
    assert(tail.present(q.Get(),76,9737,true));
    assert(paired.present(q.Get(),76,9737,true));
    assert(distance.present(q.Get(),76,9737,true));
    assert(sample.present(q.Get(),76,9737,true));
    assert(group.present(q.Get(),76,9737,true));
    Report r;
    assert(sample.poll(r)==Phase::pending);
    // A recording can be reset after Execute even though the allocator cannot.
    ComPtr<ID3D12CommandAllocator> next;
    ok(d->CreateCommandAllocator(direct,IID_PPV_ARGS(&next)));
    ok(cmd->Reset(next.Get(),nullptr));ok(cmd->Close());
    sample.retire(x.recording);distance.retire(x.recording);
    stages.retire(x.recording);
    bands.retire(x.recording);
    gauge.retire(x.recording);
    tail.retire(x.recording);shortTail.retire(x.recording);
    paired.retire(x.recording);
    group.retire(x.recording);
    missing.retire(x.recording);
    auto start=GetTickCount64();
    assert(sample.poll(r,false)==Phase::pending && !sample.released() && !r.frame);
    while(sample.poll(r)==Phase::pending){assert(GetTickCount64()-start<3000);Sleep(1);}
    assert(sample.poll(r)==Phase::done);
    assert(r.frame==9737 && r.epoch==76 && r.list==16);
    const Change& one=r.first;const Change& two=r.second;
    assert(one.left==21 && one.top==39 && one.right==122 && one.bottom==99);
    assert(one.rgb==6060 && one.changed==6060 && !one.alpha);
    assert(two.left==80 && two.top==77 && two.right==180 && two.bottom==170);
    // Already red in the overlap. Only the 8376 new pixels count for #95.
    assert(two.rgb==8376 && two.changed==8376 && !two.alpha);
    assert(one.mask==0x2a836edc6b9513cbull && two.mask==0xdc17f9f5782b76c3ull);
    assert(sample.released() && !sample.device());
    assert(r.mode==Mode::pair);
    GlyphChanges changes,preceding;
    Report glyphReport;
    auto phase=distance.poll(glyphReport,true,nullptr,&changes,&preceding);
    while(phase==Phase::pending){
        assert(GetTickCount64()-start<3000);
        phase=distance.poll(glyphReport,true,nullptr,&changes,&preceding);
    }
    assert(phase==Phase::done && glyphReport.mode==Mode::distanceProbe && distance.released());
    assert(glyphReport.first.changed==12*16 && glyphReport.second.changed==28*16);
    assert(preceding.complete(glyphReport.first.changed));
    for(unsigned i=0;i<preceding.size;++i){
        auto c=preceding.cells[i];
        assert(!c.before && c.after && c.index==(60+i/12)*641+300+i%12);
    }
    preceding.note(0,0,1);
    assert(!preceding.complete(12*16));
    std::puts("PASS rank 110 has separate before/after on existing readback, isolation on invalidation");
    assert(changes.complete(28*16) && !changes.complete(28*16+1));
    for(unsigned i=0;i<changes.size;++i){
        auto c=changes.cells[i];
        assert(!c.before && c.after && c.index==(60+i/28)*641+312+i%28);
    }
    changes.note(changes.cells[0].index,0,1);assert(!changes.complete(28*16));
    std::puts("PASS distance probe: 192 underlay, 448 independent changes, identical overlap excluded");
    static GlyphChanges blackA,blackB,whiteA,whiteB;
    Report stageReport;
    while(stages.poll(stageReport,true)==Phase::pending)
        {assert(GetTickCount64()-start<3000);Sleep(1);}
    assert(stages.poll(stageReport)==Phase::done && stages.released() && details.complete());
    assert(details.size==640+544+(joint?2:0) && details.counts[0]==640 && details.counts[joint?3:5]==544);
    if(joint)assert(details.counts[6]==1 && details.counts[7]==1);
    unsigned previous=0;
    for(unsigned i=0;i<details.size;++i){
        const auto& change=details.events[i];
        assert(change.rank==23 || change.rank==28 || (joint && (change.rank==31 || change.rank==32)));
        unsigned key=change.index*10+(change.rank-23);
        assert(!i || previous<key);previous=key;
    }
    std::puts("PASS stage trace: budget rejection before redirect, nine ordered dual snapshots and sparse stage deltas");
    Report bandsReport;
    while(bands.poll(bandsReport,true,nullptr,&blackB,&blackA,&whiteA,&whiteB)==Phase::pending)
        {assert(GetTickCount64()-start<3000);Sleep(1);}
    assert(bands.poll(bandsReport)==Phase::done && bands.released() && bandsReport.mode==Mode::gaugeBands);
    assert(bandsReport.first.changed==192 && bandsReport.second.changed==448 &&
           bandsReport.whiteFirst.changed==640 && bandsReport.whiteSecond.changed==544);
    assert(!bandsReport.bands[0].size && !bandsReport.bands[1].size);
    assert(stageReport.first.mask==bandsReport.first.mask && stageReport.second.mask==bandsReport.second.mask &&
           stageReport.whiteFirst.mask==bandsReport.whiteFirst.mask && stageReport.whiteSecond.mask==bandsReport.whiteSecond.mask);
    GaugeRuns runs;
    for(unsigned y=0;y<5;++y)for(unsigned x=0;x<1920;++x)
        runs.note(x,y,1920,x<63 || (x>=80 && x<144 && y!=2) || x>=1820);
    assert(!runs.overflow && runs.size==3 && runs.spans[0].left==80 && runs.spans[0].right==144 &&
           runs.spans[0].bottom==2 && runs.spans[1].bottom==5 && runs.spans[1].right==1920 &&
           runs.spans[2].top==3 && runs.spans[2].bottom==5 && !runs.length);
    for(unsigned y=5;y<75;++y)for(unsigned x=0;x<200;++x)runs.note(x,y,200,x<100+y);
    assert(runs.overflow && runs.size==64);
    assert(!blackA.size && !blackB.size && !whiteA.size && !whiteB.size);
    std::puts("PASS WARP bands #23/28/31, separated spans and overflow, zero glyph exports");
    static GaugePixels gaugePixels;
    Report gaugeReport;
    while(gauge.poll(gaugeReport,true,nullptr,&blackB,&blackA,&whiteA,&whiteB,&gaugePixels)==Phase::pending)
        {assert(GetTickCount64()-start<3000);Sleep(1);}
    assert(gauge.poll(gaugeReport)==Phase::done && gauge.released() && gaugeReport.mode==Mode::gaugeText);
    assert(gaugeReport.first.changed==192 && gaugeReport.second.changed==448 &&
           gaugeReport.whiteFirst.changed==640 && gaugeReport.whiteSecond.changed==544);
    assert(gaugeReport.gauge[0].runs()==1 && gaugeReport.gauge[1].runs()==1);
    assert(!gaugePixels.overflow && gaugePixels.size && gaugePixels.counts[0]==192 &&
           gaugePixels.counts[1]==640 && gaugePixels.counts[2]==448 && gaugePixels.counts[3]==544);
    static GaugePixels over;
    for(unsigned z=0;z<8193;++z)over.note(z,0,0,0,0xffffffff,0x99999999,0x99999999);
    assert(over.overflow && over.size==8192 && !over.counts[0] && over.counts[1]==8192);
    GaugeColumns testColumns;
    for(unsigned x:{0u,31u,32u,35u,37u,1919u,1920u,2500u})testColumns.note(x);
    assert(testColumns.runs()==5);
    assert(!blackA.size && !blackB.size && !whiteA.size && !whiteB.size);
    std::puts("PASS WARP gauge text command counts on both backgrounds, zero glyph exports");
    Report pairReport;
    while(paired.poll(pairReport,true,nullptr,&blackB,&blackA,&whiteA,&whiteB)==Phase::pending)
        {assert(GetTickCount64()-start<3000);Sleep(1);}
    assert(paired.poll(pairReport)==Phase::done && paired.released());
    Report extra{},stopped{};
    while(shortTail.poll(stopped)==Phase::discarding){assert(GetTickCount64()-start<3000);Sleep(1);}
    assert(shortTail.poll(stopped)==Phase::rejected && shortTail.released() && !stopped.frame);
    static CompassTrace trace;
    while(tail.poll(extra,true,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,&trace)==Phase::pending){
        assert(GetTickCount64()-start<3000);Sleep(1);
    }
    assert(tail.poll(extra)==Phase::done && tail.released());
    assert(extra.first.mask==pairReport.first.mask && extra.second.mask==pairReport.second.mask &&
           extra.whiteFirst.mask==pairReport.whiteFirst.mask && extra.whiteSecond.mask==pairReport.whiteSecond.mask);
    assert(extra.black112.changed==16 && extra.white112.changed==16 && extra.union112==16 &&
           extra.overlap110==16 && extra.overlap111==16 && extra.black112.left==316 && extra.black112.bottom==64);
    assert(extra.bands112==1 && extra.rows112[0].count==16 && extra.rows112[0].right==320);
    assert(trace.complete(extra) && !trace.complete(pairReport) && !trace.complete(stopped));
    for(unsigned i=0;i<trace.size;++i){
        const auto& c=trace.cells[i];
        assert(c.index==(60+i/4)*641+316+i%4 && c.before!=c.after &&
               c.whiteBefore!=c.whiteAfter && c.after==c.whiteAfter);
    }
    trace.note(trace.cells[15].index,0,1,0,1);
    assert(trace.overflow && !trace.complete(extra));
    trace={};
    trace.note(0,1,1,2,2);
    trace.note(1,1,1,2,3);
    trace.note(2,2,3,1,1);
    assert(trace.size==2 && trace.dark==1 && trace.light==1);
    for(unsigned i=3;i<=4097;++i)trace.note(i,0,1,1,1);
    assert(trace.overflow && trace.size==4096);
    std::puts("PASS #112 before/after pairs, one-sided changes, duplicate, overflow and cancellation");
    extra.note112(4,65);extra.note112(8,66);
    assert(extra.bands112==2 && extra.rows112[1].left==4 && extra.rows112[1].bottom==67);
    for(unsigned i=0;i<32;++i)extra.note112(10,70+2*i);
    assert(extra.overflow112 && extra.bands112==32);
    std::puts("PASS #112 eight copies, masks unchanged, overlap, separated bands, overflow, incomplete pair retired");
    assert(blackA.complete(12*16) && blackB.complete(28*16) &&
           whiteA.complete(40*16) && whiteB.complete(34*16));
    assert(pairReport.whiteFirst.changed==640 && pairReport.whiteSecond.changed==544);
    for(unsigned i=0;i<whiteA.size;++i){
        auto c=whiteA.cells[i];
        assert(c.index==(60+i/40)*641+300+i%40 && c.before==0xffffffff && c.after==0x99999999);
    }
    for(unsigned i=0;i<whiteB.size;++i){
        auto c=whiteB.cells[i];
        assert(c.index==(60+i/34)*641+306+i%34 && c.before==0x99999999 && (c.after>>24)==102);
    }
    std::puts("PASS ordered white+black capture: white 640/544, black 192/448; missing white veto and pair identity");
    Report combined;
    start=GetTickCount64();
    reticle::Draft layer;
    assert(layer.begin(9737,44,641,359));
    assert(group.matchesSource(rt.Get()) && !group.matchesSource(whiteTex.Get()));
    while(group.poll(combined,true,&layer)==Phase::pending){assert(GetTickCount64()-start<3000);Sleep(1);}
    assert(group.poll(combined)==Phase::done && combined.mode==Mode::group);
    assert(group.released() && combined.first.changed==14436 && combined.second.changed==800);
    Change expectedFirst,expectedSecond;
    for(unsigned y=0;y<359;++y)for(unsigned col=0;col<641;++col){
        bool ab=(col>=21 && col<122 && y>=39 && y<99) || (col>=80 && col<180 && y>=77 && y<170);
        expectedFirst.note(0,ab,col,y);
        expectedSecond.note(0,col>=250 && col<290 && y>=40 && y<60,col,y);
    }
    assert(combined.first.mask==expectedFirst.mask && combined.second.mask==expectedSecond.mask);
    assert(combined.first.left==21 && combined.first.right==180 && combined.first.top==39 && combined.first.bottom==170);
    assert(combined.second.left==250 && combined.second.right==290 && combined.second.top==40 && combined.second.bottom==60);
    constexpr unsigned finalPitch=2816;
    constexpr size_t finalPlane=finalPitch*359;
    std::vector<unsigned char> finalRGBA(2*finalPlane,255);
    std::memset(finalRGBA.data(),0,finalPlane);
    for(unsigned y=0;y<359;++y)for(unsigned col=0;col<641;++col){
        bool marked=(col>=21 && col<122 && y>=39 && y<99) || (col>=80 && col<180 && y>=77 && y<170)
            || (col>=250 && col<290 && y>=40 && y<60);
        const uint32_t rgba=marked?0x000000ffu:(col<2 && y<2?0xff002000u:0u);
        std::memcpy(finalRGBA.data()+y*finalPitch+4*col,&rgba,4);
    }
    static bool delivered=false;
    auto observed=[](const reticle::View& v) noexcept {
        assert(!delivered && v.first==14436 && v.second==800 && v.additive==15236);
        assert(v.rgba.size()==641*359 && v.rgba[0]==0);
        for(unsigned y=0;y<359;++y)for(unsigned col=0;col<641;++col){
            bool marked=(col>=21 && col<122 && y>=39 && y<99) || (col>=80 && col<180 && y>=77 && y<170)
                || (col>=250 && col<290 && y>=40 && y<60);
            assert(v.rgba[y*641+col]==(marked?0x000000ffu:0u));
        }
        delivered=true;
    };
    reticle::Final finalCheck{9737,641,359,finalPitch,44,finalPlane,finalRGBA};
    assert(layer.finish(finalCheck,combined.first.changed,combined.second.changed,observed)==reticle::Status::ready);
    assert(delivered && !group.matchesSource(rt.Get()));
    std::puts("PASS WARP private RGBA layer from 3 existing copies, 15236 pixels, unrelated sentinel excluded");
    Report discarded;
    while(missing.poll(discarded)==Phase::discarding){assert(GetTickCount64()-start<3000);Sleep(1);}
    assert(missing.poll(discarded)==Phase::rejected && missing.released() && !discarded.frame);
    std::puts("PASS WARP group #94+#95 union, #96 four instances counted once, missing boundary rejected");
    {
        Once race;
        assert(race.prepare(q.Get(),rt.Get(),76,d.Get()));
        auto lease=race.device();
        assert(lease.Get()==d.Get());
        race.cancel();
        assert(!race.device() && race.released() && lease.Get()==d.Get());
        assert(!race.visit(cmd.Get(),rt.Get(),x));
        assert(!race.submission(x.recording,q.Get(),16));
        lease.Reset();
        std::puts("PASS owner device released on success and rejection, late white lease cannot reopen");
    }
    for(unsigned i=0;i<11;++i){
        Once cancelled;assert(cancelled.prepare(q.Get(),rt.Get(),76));
        if(!i){cancelled.cancel();assert(cancelled.released());continue;}
        ComPtr<ID3D12CommandAllocator> alloc,spare;
        ComPtr<ID3D12GraphicsCommandList> list;
        ok(d->CreateCommandAllocator(direct,IID_PPV_ARGS(&alloc)));
        ok(d->CreateCommandAllocator(direct,IID_PPV_ARGS(&spare)));
        ok(d->CreateCommandList(0,direct,alloc.Get(),nullptr,IID_PPV_ARGS(&list)));
        list->OMSetRenderTargets(1,&white,FALSE,nullptr);
        Draw first=x;first.ordinal=94;first.count=684;
        assert(cancelled.visit(list.Get(),rt.Get(),first));
        if(i!=1)assert(cancelled.visit(list.Get(),rt.Get(),x));
        if((i>=3 && i<=7) || i==10)assert(cancelled.visit(list.Get(),rt.Get(),edge));
        if(i==8 || i==9){
            auto invalid=edge;
            if(i==8)invalid.recording++;else invalid.target++;
            assert(!cancelled.visit(list.Get(),rt.Get(),invalid));
        }
        ok(list->Close());
        if(i<=3)cancelled.cancel();
        if(i>=2){
            assert(cancelled.submission(first.recording,q.Get(),16)==((i>=4 && i<=7) || i==10));
            ID3D12CommandList* send[]={list.Get()};q->ExecuteCommandLists(1,send);
            if(i==4)cancelled.cancel();
            if(i==5)assert(!cancelled.present(q.Get(),76,9737,false));
            if(i==6 || i==7)assert(cancelled.present(q.Get(),76,9737,true));
            if(i==10)assert(!cancelled.submission(first.recording,q.Get(),16));
        }
        cancelled.retire(999);assert(!cancelled.released() && cancelled.device());
        Report untouched{};untouched.frame=777;
        cancelled.poll(untouched);assert(!cancelled.released());
        ok(list->Reset(spare.Get(),nullptr));ok(list->Close());cancelled.retire(first.recording);
        if(i==6 || i==7){
            assert(cancelled.poll(untouched)==Phase::pending);
            if(i==7){
                // Independent WARP test only. Force completion before first row group.
                ComPtr<ID3D12Fence> checkpoint;
                ok(d->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&checkpoint)));
                ok(q->Signal(checkpoint.Get(),1));
                start=GetTickCount64();
                while(!checkpoint->GetCompletedValue()){assert(GetTickCount64()-start<3000);Sleep(1);}
                assert(cancelled.poll(untouched)==Phase::pending && untouched.frame==777);
            }
            cancelled.cancel();
        }
        start=GetTickCount64();
        while(cancelled.poll(untouched)==Phase::discarding){assert(GetTickCount64()-start<3000);Sleep(1);}
        assert(cancelled.poll(untouched)==Phase::rejected && cancelled.released() && untouched.frame==777);
    }
    std::puts("PASS WARP 11 cancellations including 1/2/3 copies, wrong recording/RT, repeated submit, late cancellation in CPU scan");
    std::printf("PASS WARP synthetic two original draws pitch padded width=%u RGB=%u,%u masks=%016llx,%016llx\n",
        r.width,one.changed,two.changed,one.mask,two.mask);
}


