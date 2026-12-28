// The world is shown larger (world_scale.hpp), the cabin is not: for both eyes, wherever the head is, not one pixel of the cabin may change with that
// number. The cabin is everything that is drawn before the picture of the game: walls, console, instruments, hands and body, the frame of the monitor and
// the lines between its plates. The covers over the roots of the AC's parts lie in the picture and go with the AC; they may not touch the cabin.
// WARP only: no window, no headset, no game.
//   cabin_size_test <cockpit.ac6mesh> [UI.dds] [folder for the pictures]
#include "cockpit.hpp"
#include "world_scale.hpp"
#include "seat_fixture.hpp"
#include <dxgi1_4.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>
using namespace ac6;
using Microsoft::WRL::ComPtr;
#define CHECK(c) do{if(!(c)){std::cerr<<"cabin size line "<<__LINE__<<" "<<#c<<"\n";return 1;}}while(0)
#define HR(c) CHECK(SUCCEEDED(c))
namespace {
constexpr UINT side=512;
constexpr auto fmt=DXGI_FORMAT_R8G8B8A8_UNORM;
using Picture=std::vector<uint32_t>;
struct Screen {
    ComPtr<ID3D12Device> d;
    ComPtr<ID3D12CommandQueue> q;
    ComPtr<ID3D12Resource> target,read;
    ComPtr<ID3D12DescriptorHeap> heap;
    int open(){
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter> warp;
        HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
        HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
        HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&d)));
        D3D12_COMMAND_QUEUE_DESC qd{};
        HR(d->CreateCommandQueue(&qd,IID_PPV_ARGS(&q)));
        D3D12_HEAP_PROPERTIES where{D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC t{D3D12_RESOURCE_DIMENSION_TEXTURE2D,0,side,side,1,1,fmt,{1,0},D3D12_TEXTURE_LAYOUT_UNKNOWN,D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET};
        HR(d->CreateCommittedResource(&where,D3D12_HEAP_FLAG_NONE,&t,D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&target)));
        D3D12_DESCRIPTOR_HEAP_DESC h{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,1};
        HR(d->CreateDescriptorHeap(&h,IID_PPV_ARGS(&heap)));
        d->CreateRenderTargetView(target.Get(),nullptr,heap->GetCPUDescriptorHandleForHeapStart());
        where.Type=D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC b{D3D12_RESOURCE_DIMENSION_BUFFER,0,UINT64(pitch)*side,1,1,1,DXGI_FORMAT_UNKNOWN,{1,0},D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
        HR(d->CreateCommittedResource(&where,D3D12_HEAP_FLAG_NONE,&b,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&read)));
        return 0;
    }
    // The cockpit over a picture of the game that is all one grey.
    int draw(Cockpit& cockpit,const Eye& eye,int i,ID3D12Resource* hud,float grey,Picture& out){
        ComPtr<ID3D12CommandAllocator> alloc;
        ComPtr<ID3D12GraphicsCommandList> l;
        HR(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&alloc)));
        HR(d->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,alloc.Get(),nullptr,IID_PPV_ARGS(&l)));
        const auto rtv=heap->GetCPUDescriptorHandleForHeapStart();
        const D3D12_VIEWPORT port{0,0,side,side,0,1};
        const D3D12_RECT all{0,0,side,side};
        l->RSSetViewports(1,&port);l->RSSetScissorRects(1,&all);
        const float c[4]{grey,grey,grey,1};
        l->ClearRenderTargetView(rtv,c,0,nullptr);
        ervr::BlitParams bp{};
        cockpit.bind(bp,eye,hud,i,target.Get());
        CHECK(bp.overlay);
        bp.overlay(bp.context,l.Get(),rtv,i);
        D3D12_RESOURCE_BARRIER to{D3D12_RESOURCE_BARRIER_TYPE_TRANSITION};
        to.Transition={target.Get(),0,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE};
        l->ResourceBarrier(1,&to);
        D3D12_TEXTURE_COPY_LOCATION a{target.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX},b{read.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        b.PlacedFootprint={0,{fmt,side,side,1,pitch}};
        l->CopyTextureRegion(&b,0,0,0,&a,nullptr);
        std::swap(to.Transition.StateBefore,to.Transition.StateAfter);
        l->ResourceBarrier(1,&to);
        HR(l->Close());
        ID3D12CommandList* one[]{l.Get()};
        q->ExecuteCommandLists(1,one);
        ComPtr<ID3D12Fence> fence;
        HR(d->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
        HR(q->Signal(fence.Get(),1));
        HR(fence->SetEventOnCompletion(1,nullptr));
        HR(d->GetDeviceRemovedReason());
        const char* px{};
        HR(read->Map(0,nullptr,reinterpret_cast<void**>(const_cast<char**>(&px))));
        out.resize(size_t(side)*side);
        for(UINT y=0;y<side;++y) memcpy(out.data()+size_t(y)*side,px+size_t(y)*pitch,side*4);
        read->Unmap(0,nullptr);
        return 0;
    }
    static constexpr UINT pitch=(side*4+255)&~255u;
};
Rot about(Vec axis,float degrees){const float a=degrees*.00872664626f,s=std::sin(a);return {axis.x*s,axis.y*s,axis.z*s,std::cos(a)};}
Rot times(Rot a,Rot b){
    const Vec v=plus(plus(scale({b.x,b.y,b.z},a.w),scale({a.x,a.y,a.z},b.w)),cross({a.x,a.y,a.z},{b.x,b.y,b.z}));
    return {v.x,v.y,v.z,a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z};
}
void views(XrView (&v)[2],Vec at,float left,float up){
    const Rot head=times(about({0,1,0},left),about({1,0,0},up));
    for(int i=0;i<2;++i){
        v[i]={XR_TYPE_VIEW};
        v[i].pose.orientation=times(head,about({0,1,0},i?-5.f:5.f));
        v[i].pose.position=plus(at,rotate(head,{i?.032f:-.032f,0,0}));
        v[i].fov=i?XrFovf{-.742f,.950f,.759f,-.933f}:XrFovf{-.959f,.735f,.769f,-.925f};
    }
}
bool save(const std::string& file,const Picture (&p)[2]){
    std::ofstream f(file,std::ios::binary);
    f<<"P6\n"<<side*2<<" "<<side<<"\n255\n";
    for(UINT y=0;y<side;++y) for(const auto& e:p) for(UINT x=0;x<side;++x) f.write(reinterpret_cast<const char*>(&e[size_t(y)*side+x]),3);
    return bool(f);
}
}
int main(int argc,char** argv){
    CHECK(argc>1);
    Screen screen;
    if(screen.open()) return 1;
    SeatFixture fixture;
    ID3D12Resource* hud=argc>2 && fixture.create(screen.d.Get(),screen.q.Get(),argv[2])?fixture.hud.Get():nullptr;
    const std::string folder=argc>3?argv[3]:"";
    // One cabin is drawn for both in the same instant: whatever moves in it stands still in between.
    Cockpit c;
    Seat seats[2];
    const float scales[2]{1,worldscale::kShown};
    CHECK(scales[1]>1);
    CHECK(c.open(screen.d.Get(),side,side,fmt,std::filesystem::path(argv[1]).wstring()));
    std::puts("the cabin is ready");std::fflush(stdout);
    c.showPilot=true;
    c.damage=0;c.enableIgnition(false);c.ignition.running();
    const auto anchored=[](Vec seat){return Vec{seat.x,seat.y-eyePoint.y,2+eyePoint.z-seat.z-2};};
    // Flat plates and a curved display, narrow necks and wide ones: neck over and ahead of the eye (docs/core_seats.md).
    const struct{unsigned id,arms,legs,head;float up,ahead;} cores[]={{8070,1080,4010,1080,.571f,-.04f},{1010,2010,1010,1010,.946f,-.05f},{8010,8010,8010,8010,.774f,-.113f}};
    const struct{const char* name;Vec at;float left,up;} heads[]={
        {"ahead",{0,0,0},0,0},{"lean",{.17f,.05f,-.12f},14,24},{"up",{-.08f,-.10f,.05f},0,62},{"down",{-.12f,.08f,-.20f},8,-52},{"side",{-.18f,-.04f,-.06f},-62,6}};
    const XrTime begin=XrTime(100)*1'000'000'000;
    XrTime time=begin;
    size_t cabin=0,cover[2]{},moved=0,all=0;
    for(size_t n=0;n<9;++n){
        const auto& core=cores[n/3];
        const auto& head=heads[(n*2+n/3)%5];     // every head on at least one core, "up" and "lean" on more
        CoreCover::arms=core.arms;CoreCover::legs=core.legs;CoreCover::head=core.head;
        time+=XrTime(11'111'111);
        Picture with[2][2],without[2][2],bright[2];
        for(int k=0;k<2;++k){
            Limits limits;
            limits.world=scales[k];
            XrView v[2];
            views(v,{},0,0);
            if(!n) CHECK(seats[k].locate(begin,Camera{},v,16/9.f,limits));   // upright: the middle of the seat
            views(v,head.at,head.left,head.up);
            auto pair=seats[k].locate(time,Camera{},v,16/9.f,limits);
            CHECK(pair && pair->eye[0].units==1/scales[k]);
            auto lining=CoreCover::fromJoints(plus(eyePoint,{0,core.up,core.ahead}),plus(eyePoint,{0,core.up+.2f,core.ahead+.05f}),
                                              plus(eyePoint,{-1.7f,.38f,-.3f}),plus(eyePoint,{1.7f,.38f,-.3f}));
            lining.core=core.id;
            lining.waist=plus(eyePoint,{0,-1.2f,-.15f});
            pair->lining=static_cast<const Lining&>(lining);
            HandInput hands[2]{};
            for(int i=0;i<2;++i){
                hands[i].tracked=true;
                hands[i].position=anchored({i?.42f:-.42f,.62f,.16f});
            }
            c.track(hands,*pair);
            CHECK(c.cover && c.cover->valid() && c.cover->shown==1/pair->eye[0].units);
            for(int i=0;i<2;++i) CHECK(!screen.draw(c,pair->eye[i],i,hud,.09f,with[k][i]));
            c.cover.reset();
            c.seamCore=core.id;
            for(int i=0;i<2;++i) CHECK(!screen.draw(c,pair->eye[i],i,hud,.09f,without[k][i]));
            if(!k) for(int i=0;i<2;++i) CHECK(!screen.draw(c,pair->eye[i],i,hud,.75f,bright[i]));
        }
        size_t wrong=0,touched=0,here=0;
        for(int i=0;i<2;++i) for(size_t p=0;p<bright[i].size();++p){
            wrong+=without[0][i][p]!=without[1][i][p];                       // nothing but the covers may know the number
            const bool own=without[0][i][p]==bright[i][p];                   // the picture of the game does not show here
            here+=own;
            if(own) touched+=with[0][i][p]!=without[0][i][p] || with[1][i][p]!=without[0][i][p];
            for(int k=0;k<2;++k) cover[k]+=with[k][i][p]!=without[k][i][p];
            moved+=with[0][i][p]!=with[1][i][p];
        }
        std::printf("core %u %-5s: %.1f %% of both pictures are cabin; %zu pixels differ, %zu under a cover\n",core.id,head.name,100.*double(here)/double(2*bright[0].size()),wrong,touched);
        std::fflush(stdout);
        if(!folder.empty()) for(int k=0;k<2;++k) CHECK(save(folder+"/"+std::to_string(core.id)+"-"+head.name+(k?"-115.ppm":"-100.ppm"),with[k]));
        CHECK(!wrong && !touched);
        cabin+=here;all+=2*bright[0].size();
    }
    // The pictures show what they are to show.
    CHECK(cabin>all/5 && cover[0]>all/200 && cover[1]>all/200 && moved>all/2000);
    std::printf("cabin size ok: %.1f %% cabin, covers %.2f %% and %.2f %%, %.2f %% of the picture beside the cabin went with the AC\n",
                100.*double(cabin)/double(all),100.*double(cover[0])/double(all),100.*double(cover[1])/double(all),100.*double(moved)/double(all));
    return 0;
}
