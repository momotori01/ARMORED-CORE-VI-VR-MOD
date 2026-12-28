// A fade of the game's UI goes on past the edge of its board (view_surround.hpp): where the board is in an eye, and the picture
// on WARP. No window and no game.
#include "view_surround.hpp"
#include "view_screen.hpp"
#include <dxgi1_4.h>
#include <cstdio>
#include <functional>
#include <random>
#include <vector>
using namespace ac6;
using Microsoft::WRL::ComPtr;
static int failures;
#define CHECK(x) do{if(!(x)){std::printf("FAILED line %d: %s\n",__LINE__,#x);++failures;}}while(0)
#define HR(x) do{const HRESULT r_=(x);if(FAILED(r_)){std::printf("FAILED line %d: %s %08lx\n",__LINE__,#x,(unsigned long)r_);return false;}}while(0)

static XrView eyeAt(Vec at,Rot q,float half=.7853982f){
    XrView v{XR_TYPE_VIEW};
    v.pose={q,at};
    v.fov={-half,half,half,-half};
    return v;
}
static Rot turned(Vec axis,float a){
    const float n=std::sqrt(dot(axis,axis)),s=std::sin(.5f*a)/n;
    return {axis.x*s,axis.y*s,axis.z*s,std::cos(.5f*a)};
}
static void geometry(){
    // Straight ahead at 50 m, half as wide as an eye of 90 degrees: the middle half of the picture.
    const XrPosef ahead{{0,0,0,1},{0,0,-50}};
    const auto m=viewsurround::board(eyeAt({},{0,0,0,1}),ahead,{50,25});
    CHECK(m);
    if(m){
        CHECK(m->contains(.5f,.5f) && m->contains(.251f,.5f) && !m->contains(.249f,.5f) && m->contains(.749f,.5f) && !m->contains(.751f,.5f));
        CHECK(m->contains(.5f,.376f) && !m->contains(.5f,.374f) && m->contains(.5f,.624f) && !m->contains(.5f,.626f));
    }
    // It lies on what the game's own picture covers (view_screen.hpp).
    Pair pair{};
    pair.panel={{0,0,0,1},{0,0,-2}};
    pair.gameFov=.9f;
    const auto screen=viewscreen::place(pair);
    const auto own=viewsurround::board(eyeAt({},{0,0,0,1}),screen.pose,{screen.width,screen.width*9/16});
    const float up=std::tan(.45f);
    CHECK(own && own->contains(.5f,.5f-.5f*up*.999f) && !own->contains(.5f,.5f-.5f*up*1.001f) &&
          own->contains(.5f+.5f*up*16/9*.999f,.5f) && !own->contains(.5f+.5f*up*16/9*1.001f,.5f));
    // Turned away, and from behind.
    const auto back=viewsurround::board(eyeAt({},turned({0,1,0},3.1415927f)),ahead,{50,25});
    for(int i=0;i<=20;++i) for(int k=0;k<=20;++k) CHECK(back && !back->contains(i*.05f,k*.05f));
    CHECK(!viewsurround::board(eyeAt({0,0,-60},{0,0,0,1}),ahead,{50,25}) && !viewsurround::board(eyeAt({},{0,0,0,1}),ahead,{0,25}));
    // Any eye and any board: a point of the board's plane is inside when it is on the board.
    std::mt19937 rnd(7);
    std::uniform_real_distribution<float> one(-1,1);
    int inside=0,outside=0;
    for(int n=0;n<4000;++n){
        const auto eye=eyeAt({one(rnd)*.2f,one(rnd)*.2f,one(rnd)*.2f},turned({one(rnd),one(rnd),one(rnd)+2},one(rnd)));
        const XrPosef pose{turned({one(rnd),one(rnd)+2,one(rnd)},.4f*one(rnd)),{one(rnd)*5,one(rnd)*5,-20-20*one(rnd)*.5f}};
        const XrExtent2Df size{8+4*one(rnd),5+3*one(rnd)};
        const auto mask=viewsurround::board(eye,pose,size);
        const float x=1.5f*one(rnd),y=1.5f*one(rnd);
        if(!mask || std::abs(std::abs(x)-1)<.002f || std::abs(std::abs(y)-1)<.002f) continue;
        const Vec world=plus(pose.position,rotate(pose.orientation,{x*.5f*size.width,y*.5f*size.height,0}));
        const Vec seen=rotate(inverse(eye.pose.orientation),minus(world,eye.pose.position));
        if(!(seen.z<-.1f)) continue;
        const bool on=std::abs(x)<1 && std::abs(y)<1;
        CHECK(mask->contains(.5f+.5f*seen.x/-seen.z,.5f-.5f*seen.y/-seen.z)==on);
        ++(on?inside:outside);
    }
    CHECK(inside>500 && outside>500);
}

constexpr UINT N=256,W=640,H=360;
struct Gpu {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Resource> eye,black,white,read;
    ComPtr<ID3D12DescriptorHeap> heap;
    ComPtr<ID3D12Fence> fence;
    UINT64 at{};
    UINT step{};
    D3D12_CPU_DESCRIPTOR_HANDLE view(int i){auto h=heap->GetCPUDescriptorHandleForHeapStart();h.ptr+=SIZE_T(i)*step;return h;}
    bool open(){
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter> warp;
        HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
        HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
        HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
        D3D12_COMMAND_QUEUE_DESC q{};
        HR(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
        HR(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&alloc)));
        HR(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,alloc.Get(),nullptr,IID_PPV_ARGS(&list)));
        HR(list->Close());
        HR(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
        D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,3};
        HR(device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&heap)));
        step=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        int k=0;
        for(ID3D12Resource** r:{eye.ReleaseAndGetAddressOf(),black.ReleaseAndGetAddressOf(),white.ReleaseAndGetAddressOf()}){
            D3D12_HEAP_PROPERTIES p{D3D12_HEAP_TYPE_DEFAULT};
            D3D12_RESOURCE_DESC d{};
            d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            d.Width=k?W:N;d.Height=k?H:N;
            d.DepthOrArraySize=d.MipLevels=1;d.SampleDesc.Count=1;
            d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            HR(device->CreateCommittedResource(&p,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(r)));
            device->CreateRenderTargetView(*r,nullptr,view(k++));
        }
        D3D12_HEAP_PROPERTIES p{D3D12_HEAP_TYPE_READBACK};
        D3D12_RESOURCE_DESC d{};
        d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;d.Width=N*N*4;d.Height=d.DepthOrArraySize=d.MipLevels=1;
        d.SampleDesc.Count=1;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        HR(device->CreateCommittedResource(&p,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&read)));
        return true;
    }
    // The eye is grey (128). `ui` paints the two captures.
    bool draw(viewsurround::Surround& s,const CinemaMask& where,const CinemaMask* only,bool gamma,int slot,
              const std::function<void(ID3D12GraphicsCommandList*)>& ui,std::vector<uint32_t>& out){
        HR(alloc->Reset());
        HR(list->Reset(alloc.Get(),nullptr));
        const float grey[4]{128/255.f,128/255.f,128/255.f,1};
        const float none[4]{0,0,0,0},full[4]{1,1,1,1};
        list->ClearRenderTargetView(view(0),none,0,nullptr);
        list->ClearRenderTargetView(view(1),none,0,nullptr);
        list->ClearRenderTargetView(view(2),full,0,nullptr);
        ui(list.Get());
        ervr::BlitParams bp{};
        // What was to be drawn before it still is, and first.
        bp.context=(void*)grey;
        bp.overlay=[](void* c,ID3D12GraphicsCommandList* l,D3D12_CPU_DESCRIPTOR_HANDLE rtv,int){l->ClearRenderTargetView(rtv,(const float*)c,0,nullptr);};
        if(!s.bind(bp,device.Get(),DXGI_FORMAT_R8G8B8A8_UNORM,N,N,where,{black.Get(),white.Get(),DXGI_FORMAT_R8G8B8A8_UNORM,W,H,gamma},only)){
            std::printf("FAILED: not bound\n");return false;
        }
        bp.overlay(bp.context,list.Get(),view(0),slot);
        D3D12_RESOURCE_BARRIER b{};
        b.Transition={eye.Get(),0,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE};
        list->ResourceBarrier(1,&b);
        D3D12_TEXTURE_COPY_LOCATION to{read.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT},from{eye.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        to.PlacedFootprint.Footprint={DXGI_FORMAT_R8G8B8A8_UNORM,N,N,1,N*4};
        list->CopyTextureRegion(&to,0,0,0,&from,nullptr);
        std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
        list->ResourceBarrier(1,&b);
        HR(list->Close());
        ID3D12CommandList* all[]{list.Get()};
        queue->ExecuteCommandLists(1,all);
        HR(queue->Signal(fence.Get(),++at));
        HR(fence->SetEventOnCompletion(at,nullptr));
        HR(device->GetDeviceRemovedReason());
        void* data{};
        HR(read->Map(0,nullptr,&data));
        out.assign((const uint32_t*)data,(const uint32_t*)data+N*N);
        read->Unmap(0,nullptr);
        return true;
    }
};
static bool picture(){
    Gpu g;
    if(!g.open()) return false;
    viewsurround::Surround s;
    const XrPosef ahead{{0,0,0,1},{0,0,-50}};
    const auto board=*viewsurround::board(eyeAt({},{0,0,0,1}),ahead,{50,25});          // x 64..191, y 96..159
    const auto opening=*viewsurround::board(eyeAt({},{0,0,0,1}),ahead,{75,50});        // x 32..223, y 64..191
    std::vector<uint32_t> px;
    const auto red=[&](int x,int y){return int(px[size_t(y)*N+x]&255);};
    const auto green=[&](int x,int y){return int(px[size_t(y)*N+x]>>8&255);};
    const auto near_=[](int a,int b){return std::abs(a-b)<=1;};
    const auto fill=[&](std::array<float,3> b,std::array<float,3> w,int corners=15){
        return [=,&g](ID3D12GraphicsCommandList* l){
            const float cb[4]{b[0],b[1],b[2],1},cw[4]{w[0],w[1],w[2],1};
            for(int i=0;i<4;++i) if(corners>>i&1){
                const LONG x=i&1?W/2:0,y=i&2?H/2:0;
                const D3D12_RECT part{x,y,x+LONG(W/2),y+LONG(H/2)};
                l->ClearRenderTargetView(g.view(1),cb,1,&part);
                l->ClearRenderTargetView(g.view(2),cw,1,&part);
            }
        };
    };
    const auto everywhere=[&](auto&& want){
        bool ok=true;
        for(int y=0;y<int(N);++y) for(int x=0;x<int(N);++x) ok&=near_(red(x,y),want(x,y));
        return ok;
    };
    const auto onBoard=[](int x,int y){return x>=64 && x<192 && y>=96 && y<160;};
    // Nothing of the UI in the corners: the picture as it was.
    CHECK(g.draw(s,board,nullptr,false,0,[](auto*){},px) && everywhere([](int,int){return 128;}));
    // Black, and halfway there. The board's own place is left to the board.
    CHECK(g.draw(s,board,nullptr,false,1,fill({0,0,0},{0,0,0}),px) && everywhere([&](int x,int y){return onBoard(x,y)?128:0;}));
    CHECK(g.draw(s,board,nullptr,true,2,fill({0,0,0},{.5f,.5f,.5f}),px) && everywhere([&](int x,int y){return onBoard(x,y)?128:64;}));
    // Three corners are not the whole screen, whichever is missing.
    for(int miss=0;miss<4;++miss)
        CHECK(g.draw(s,board,nullptr,false,miss%3,fill({0,0,0},{0,0,0},15&~(1<<miss)),px) && everywhere([](int,int){return 128;}));
    // A red veil: half covered, its own red at .2.
    CHECK(g.draw(s,board,nullptr,false,0,fill({.1f,0,0},{.6f,.5f,.5f}),px) && near_(red(5,5),90) && near_(green(5,5),64) && red(128,128)==128);
    // Colour in the sRGB curve, as the capture stores it.
    CHECK(g.draw(s,board,nullptr,true,1,fill({.5f,.5f,.5f},{.5f,.5f,.5f}),px) && near_(red(5,5),55) && red(128,128)==128);
    // In a scene only inside of its opening: what is around that stays as it is.
    CHECK(g.draw(s,board,&opening,false,2,fill({0,0,0},{0,0,0}),px) &&
          everywhere([&](int x,int y){return onBoard(x,y) || x<32 || x>=224 || y<64 || y>=192?128:0;}));
    // Nothing to read, nothing to draw.
    ervr::BlitParams bp{};
    CHECK(!s.bind(bp,g.device.Get(),DXGI_FORMAT_R8G8B8A8_UNORM,N,N,board,{g.black.Get(),nullptr,DXGI_FORMAT_R8G8B8A8_UNORM,W,H,false}) && !bp.overlay);
    return true;
}
int main(){
    geometry();
    CHECK(picture());
    std::printf(failures?"%d failed\n":"ok\n",failures);
    return failures?1:0;
}
