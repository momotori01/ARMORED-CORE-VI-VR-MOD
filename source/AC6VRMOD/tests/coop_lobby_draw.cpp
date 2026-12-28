// The lobby's list drawn into a picture as the game's (WARP, no window): the right place, blended as it should be, in
// each of the formats a finished picture can have, and nothing outside of it changes.
#include "coop_lobby_draw.hpp"
#include <dxgi1_4.h>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>
#pragma comment(lib,"d3d12.lib")
#pragma comment(lib,"dxgi.lib")
#pragma comment(lib,"d3dcompiler.lib")
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"lobby draw line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
namespace {
template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
using ac6::coopnative::LobbyDraw;
struct Gpu {
    Ptr<ID3D12Device> dev;Ptr<ID3D12CommandQueue> queue;Ptr<ID3D12CommandAllocator> alloc;Ptr<ID3D12GraphicsCommandList> list;Ptr<ID3D12Fence> fence;uint64_t at=0;
    Gpu(){
        Ptr<IDXGIFactory4> f;Ptr<IDXGIAdapter> a;
        CHECK(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&f))) && SUCCEEDED(f->EnumWarpAdapter(IID_PPV_ARGS(&a))) && SUCCEEDED(D3D12CreateDevice(a.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&dev))));
        const D3D12_COMMAND_QUEUE_DESC q{};
        CHECK(SUCCEEDED(dev->CreateCommandQueue(&q,IID_PPV_ARGS(&queue))) && SUCCEEDED(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&alloc))) &&
              SUCCEEDED(dev->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,alloc.Get(),nullptr,IID_PPV_ARGS(&list))) && SUCCEEDED(list->Close()) && SUCCEEDED(dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence))));
    }
    void run(){CHECK(SUCCEEDED(list->Close()));ID3D12CommandList* l[]{list.Get()};queue->ExecuteCommandLists(1,l);queue->Signal(fence.Get(),++at);while(fence->GetCompletedValue()<at) Sleep(1);}
    Ptr<ID3D12Resource> picture(DXGI_FORMAT f,UINT w,UINT h){
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=w;d.Height=h;
        d.DepthOrArraySize=d.MipLevels=1;d.Format=f;d.SampleDesc.Count=1;d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        Ptr<ID3D12Resource> r;CHECK(SUCCEEDED(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&r))));
        Ptr<ID3D12DescriptorHeap> rtv;const D3D12_DESCRIPTOR_HEAP_DESC h1{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,1};CHECK(SUCCEEDED(dev->CreateDescriptorHeap(&h1,IID_PPV_ARGS(&rtv))));
        dev->CreateRenderTargetView(r.Get(),nullptr,rtv->GetCPUDescriptorHandleForHeapStart());
        alloc->Reset();list->Reset(alloc.Get(),nullptr);const float grey[]{.25f,.25f,.25f,1};list->ClearRenderTargetView(rtv->GetCPUDescriptorHandleForHeapStart(),grey,0,nullptr);
        D3D12_RESOURCE_BARRIER b{};b.Transition={r.Get(),0,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_PRESENT};list->ResourceBarrier(1,&b);run();return r;
    }
    std::vector<uint8_t> read(ID3D12Resource* r,UINT& pitch){
        const auto d=r->GetDesc();D3D12_PLACED_SUBRESOURCE_FOOTPRINT foot{};UINT64 size=0;dev->GetCopyableFootprints(&d,0,1,0,&foot,nullptr,nullptr,&size);pitch=foot.Footprint.RowPitch;
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_READBACK};D3D12_RESOURCE_DESC b{};b.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;b.Width=size;b.Height=b.DepthOrArraySize=b.MipLevels=1;b.SampleDesc.Count=1;b.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        Ptr<ID3D12Resource> to;CHECK(SUCCEEDED(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&b,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&to))));
        alloc->Reset();list->Reset(alloc.Get(),nullptr);D3D12_RESOURCE_BARRIER x{};x.Transition={r,0,D3D12_RESOURCE_STATE_PRESENT,D3D12_RESOURCE_STATE_COPY_SOURCE};list->ResourceBarrier(1,&x);
        D3D12_TEXTURE_COPY_LOCATION a{to.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT},s{r,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};a.PlacedFootprint=foot;list->CopyTextureRegion(&a,0,0,0,&s,nullptr);
        std::swap(x.Transition.StateBefore,x.Transition.StateAfter);list->ResourceBarrier(1,&x);run();
        void* p{};CHECK(SUCCEEDED(to->Map(0,nullptr,&p)));std::vector<uint8_t> out(static_cast<uint8_t*>(p),static_cast<uint8_t*>(p)+size);to->Unmap(0,nullptr);return out;
    }
};
}
int main(){
    Gpu g;constexpr LobbyDraw::Place at{852,82,544,366};
    // Left half opaque red-ish, right half half-transparent white, the last rows empty.
    std::vector<uint32_t> art(size_t(at.w)*at.h);
    const auto fill=[&](uint32_t left){for(int y=0;y<at.h;++y) for(int x=0;x<at.w;++x) art[size_t(y)*at.w+x]=y>=300?0u:x<at.w/2?left:0x80FFFFFFu;};
    fill(0xFF2040C0u);                                   // a b g r
    LobbyDraw draw;
    const auto ten=[&](UINT w,UINT h,unsigned version){
        const auto t=g.picture(DXGI_FORMAT_R10G10B10A2_UNORM,w,h);CHECK(draw.draw(g.queue.Get(),t.Get(),LobbyDraw::Light::Srgb,art.data(),version,at));
        UINT pitch=0;const auto px=g.read(t.Get(),pitch);const float s=std::min(w/1920.f,h/1080.f),ox=(w-1920*s)/2,oy=(h-1080*s)/2;
        const auto see=[&](float x,float y,float r,float gr,float b){uint32_t c;std::memcpy(&c,px.data()+size_t(oy+y*s)*pitch+size_t(ox+x*s)*4,4);
            const float v[]{(c&1023)/1023.f,((c>>10)&1023)/1023.f,((c>>20)&1023)/1023.f};const bool ok=std::abs(v[0]-r)<.01f && std::abs(v[1]-gr)<.01f && std::abs(v[2]-b)<.01f;
            if(!ok) std::fprintf(stderr,"%ux%u at %.0f,%.0f: %.3f %.3f %.3f\n",w,h,x,y,v[0],v[1],v[2]);return ok;};
        const float l=float(art[0]&255)/255;
        CHECK(see(900,120,l,64/255.f,32/255.f) && see(1300,120,.25f+.75f*128/255,.25f+.75f*128/255,.25f+.75f*128/255) && see(900,420,.25f,.25f,.25f));
        for(const auto [x,y]:{std::pair{845.f,200.f},{1402.f,200.f},{1000.f,76.f},{1000.f,455.f},{20.f,20.f}}) CHECK(see(x,y,.25f,.25f,.25f));
    };
    ten(1920,1080,1);ten(1920,1080,1);fill(0xFF204040u);ten(1920,1080,2);ten(2560,1440,2);ten(3440,1440,2);ten(1280,720,2);
    {   // Linear light, and an 8 bit picture.
        const auto t=g.picture(DXGI_FORMAT_R16G16B16A16_FLOAT,1920,1080);fill(0xFFFFFFFFu);CHECK(draw.draw(g.queue.Get(),t.Get(),LobbyDraw::Light::Linear,art.data(),3,at));
        UINT pitch=0;const auto px=g.read(t.Get(),pitch);uint16_t half;std::memcpy(&half,px.data()+120*pitch+900*8,2);CHECK(half==0x4100);   // 2.5 = 200 nits
        const auto e=g.picture(DXGI_FORMAT_R8G8B8A8_UNORM,1920,1080);CHECK(draw.draw(g.queue.Get(),e.Get(),LobbyDraw::Light::Srgb,art.data(),3,at));const auto p8=g.read(e.Get(),pitch);CHECK(p8[120*pitch+900*4]==255 && p8[20*pitch+20*4]==64);
        const auto q=g.picture(DXGI_FORMAT_R10G10B10A2_UNORM,1920,1080);CHECK(draw.draw(g.queue.Get(),q.Get(),LobbyDraw::Light::Pq,art.data(),3,at));const auto pq=g.read(q.Get(),pitch);
        uint32_t c;std::memcpy(&c,pq.data()+120*pitch+900*4,4);CHECK(std::abs((c&1023)/1023.f-.579f)<.01f);   // 200 nits
    }
    {   // As in the game: the picture answers GetDevice with somebody else's (ReShade's), and nobody may work with that one.
        const auto t=g.picture(DXGI_FORMAT_R10G10B10A2_UNORM,1920,1080);auto*& table=*reinterpret_cast<void***>(t.Get());void** const was=table;
        static bool asked=false;std::array<void*,64> own;std::memcpy(own.data(),was,sizeof own);
        own[7]=reinterpret_cast<void*>(+[](ID3D12DeviceChild*,REFIID,void** out)->HRESULT{asked=true;if(out) *out=nullptr;return E_NOINTERFACE;});
        LobbyDraw fresh;table=own.data();Ptr<ID3D12Device> none;CHECK(FAILED(t->GetDevice(IID_PPV_ARGS(&none))) && asked);asked=false;
        const bool drawn=fresh.draw(g.queue.Get(),t.Get(),LobbyDraw::Light::Srgb,art.data(),3,at);table=was;
        CHECK(drawn && !asked && !fresh.failed());
        UINT pitch=0;const auto px=g.read(t.Get(),pitch);uint32_t c;std::memcpy(&c,px.data()+120*pitch+900*4,4);CHECK((c&1023)==1023);
    }
    {   // The GPU is held up. A picture is given up, and what it waited for is done a moment later: that signal is not taken for the next one, whose memory the GPU still
        // needs. Nor does release() take it.
        const auto t=g.picture(DXGI_FORMAT_R10G10B10A2_UNORM,1920,1080);Ptr<ID3D12Fence> gate;CHECK(SUCCEEDED(g.dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&gate))));
        LobbyDraw held;const auto next=[&]{return held.draw(g.queue.Get(),t.Get(),LobbyDraw::Light::Srgb,art.data(),3,at);};
        const auto stuck=[&](uint64_t n){   // three pictures on their way: the first behind gate n, the others behind n+1; and one given up
            CHECK(SUCCEEDED(g.queue->Wait(gate.Get(),n)) && next() && SUCCEEDED(g.queue->Signal(g.fence.Get(),++g.at)));
            CHECK(SUCCEEDED(g.queue->Wait(gate.Get(),n+1)) && next() && next() && !next() && !held.failed());
            CHECK(SUCCEEDED(gate->Signal(n)));while(g.fence->GetCompletedValue()<g.at) Sleep(1);Sleep(20);};
        stuck(1);CHECK(!next() && !held.failed());
        CHECK(SUCCEEDED(gate->Signal(2)));for(int i=0;i<6;) if(next()) ++i;else CHECK(!held.failed());
        g.queue->Signal(g.fence.Get(),++g.at);while(g.fence->GetCompletedValue()<g.at) Sleep(1);
        stuck(3);const auto begin=GetTickCount64();
        std::thread later([&]{Sleep(300);gate->Signal(4);});held.release();const auto took=GetTickCount64()-begin;later.join();CHECK(took>=250);
    }
    CHECK(!draw.draw(g.queue.Get(),nullptr,LobbyDraw::Light::Srgb,art.data(),3,at) && !draw.failed());
    const auto t=g.picture(DXGI_FORMAT_R10G10B10A2_UNORM,1920,1080);const auto begin=GetTickCount64();
    unsigned left=0;
    for(unsigned i=0;i<200;++i) for(unsigned again=0;;++again){
        LARGE_INTEGER rate,from,to;QueryPerformanceFrequency(&rate);QueryPerformanceCounter(&from);
        if(draw.draw(g.queue.Get(),t.Get(),LobbyDraw::Light::Srgb,art.data(),4+i%2,at)) break;
        QueryPerformanceCounter(&to);
        // Left out: the GPU was 200 ms behind (a busy PC). Nothing else may be the reason, and it goes on with the next call.
        CHECK(!draw.failed() && (to.QuadPart-from.QuadPart)*1000>=rate.QuadPart*180 && again<100);++left;
    }
    std::printf("200 pictures %llu ms, %u left out on the way\n",GetTickCount64()-begin,left);
    fill(0xFF204080u);draw.release();ten(1920,1080,9);
    CHECK(SUCCEEDED(g.dev->GetDeviceRemovedReason()));
    std::puts("lobby draw: place, blending, sizes, formats and light ok");
}
