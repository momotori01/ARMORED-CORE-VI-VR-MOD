#include "cockpit.hpp"
#include <dxgi1_4.h>
#include <filesystem>
#include <iostream>
#include "log.h"
namespace ervr {void Log(LogLevel,const char*,...){} }

using namespace ac6;
using Microsoft::WRL::ComPtr;
namespace fs=std::filesystem;
#define CHECK(c) do{if(!(c)){std::cerr<<"Seat mock line "<<__LINE__<<" "<<#c<<"\n";return false;}}while(0)
#define HR(c) CHECK(SUCCEEDED(c))

#include "rig_anchor.hpp"
#include "training_view.hpp"
#include <iomanip>

// Offline-only. No BodyFeed, camera hook, timing inference or live XR clock.
struct Record {
    uint64_t read{},src{};
    Camera centre,synthetic[2],b4;
};
static bool vec(std::istream& f,Vec& v){return bool(f>>v.x>>v.y>>v.z) && finite(v);}
static bool cam(std::istream& f,Camera& v){
    return vec(f,v.position)&&vec(f,v.right)&&vec(f,v.up)&&vec(f,v.forward)&&v.usable();
}
static float dist(Vec a,Vec b){Vec d=minus(a,b); return std::sqrt(dot(d,d));}
static float error(Camera a,Camera b){
    return std::max({dist(a.position,b.position),dist(a.right,b.right),
                     dist(a.up,b.up),dist(a.forward,b.forward)});
}
static std::optional<Pair> view(Seat& seat,Camera base,XrTime tick,Vec target,Vec shift={}){
    const float x=std::atan2(target.y,std::hypot(target.z,target.x))*.5f;
    const float y=-std::atan2(target.x,target.z)*.5f;
    Rot q{std::cos(y)*std::sin(x),std::sin(y)*std::cos(x),-std::sin(y)*std::sin(x),std::cos(y)*std::cos(x)};
    XrView xr[2]{};
    for(int i=0;i<2;++i){
        xr[i].pose={q,plus(shift,rotate(q,{i?.032f:-.032f,0,0}))};
        xr[i].fov={-.73f,.73f,.73f,-.73f};
    }
    return seat.locate(tick,base,xr,1);
}
static bool inspect(const fs::path& fixture,std::array<Pair,4>& outputs){
    std::ifstream f(fixture);
    unsigned id,n;
    rig::Joints j{};
    CHECK(f>>id>>n && id==8070 && n && n<=4096);
    for(Vec* a:{&j.root,&j.spine,&j.neck,&j.head,&j.left,&j.right}) CHECK(vec(f,*a));
    auto rigfit=rig::place(id,j);
    CHECK(rigfit);
    auto& fit=*rigfit;
    float maxBase{},maxEye{},maxProjection{};
    Seat seat;
    uint64_t last{};
    XrTime tick=1000000000;
    for(unsigned row=0;row<n;++row){
        Record r{};
        CHECK(f>>r.read>>r.src && r.src && r.src<r.read && r.read-r.src<=2 && (!last||r.read==last+1));
        last=r.read;
        CHECK(cam(f,r.centre)&&cam(f,r.synthetic[0])&&cam(f,r.synthetic[1])&&cam(f,r.b4));
        CHECK(trainingview::atSeat(r.centre));
        auto world=[&](Vec a){
            return plus(r.b4.position,r.b4.fromXR({-a.x,a.y,a.z}));
        };
        Camera bind{scale(r.b4.right,-1),r.b4.up,scale(r.b4.forward,-1),r.b4.position};
        // Match the live seat and socket functions with local mock timestamps only.
        tick+=10000000;
        auto body=BodySample::bindPose(tick,id,bind,fit,Limits{}.unitsPerMetre);
        CHECK(body);
        auto base=body->locate(tick,Limits{}.unitsPerMetre);
        CHECK(base && !body->locate(tick+1,1));
        maxBase=std::max(maxBase,error(r.centre,*base));
        CHECK(maxBase<.00001f);
        auto pair=view(seat,*base,tick,{0,0,1});
        CHECK(pair);
        for(int i=0;i<2;++i){
            maxEye=std::max(maxEye,error(pair->eye[i].optical,r.synthetic[i]));
            CHECK(maxEye<.00001f);
        }
        const Vec aim[]={{0,-.27f,1},minus(fit.neck,fit.eye),
                        minus(fit.left,fit.eye),minus(fit.right,fit.eye)};
        for(unsigned k=0;k<4;++k)for(int lean=0;lean<2;++lean){
            tick+=10000000;
            auto state=BodySample::bindPose(tick,id,bind,fit,1);
            CHECK(state);
            auto mounted=state->locate(tick,1);
            CHECK(mounted);
            auto sample=view(seat,*mounted,tick,aim[k],lean?Vec{.052f,.047f,-.062f}:Vec{});
            CHECK(sample);
            sample->lining=state->lining();
            auto& lining=*sample->lining;
            CHECK(lining.leftScan && lining.rightScan && CoreCover{lining}.valid());
            const Vec local[]={plus(eyePoint,aim[0]),lining.neck,lining.port,lining.starboard};
            const Vec joint[]={plus(fit.eye,aim[0]),j.neck,j.left,j.right};
            for(int i=0;i<2;++i){
                auto& eye=sample->eye[i];
                auto w=eye.project(world(joint[k]));
                auto target=minus(local[k],plus(eyePoint,eye.cabin.position));
                const float z=dot(target,eye.cabin.forward);
                CHECK(w&&z>0);
                float u=(dot(target,eye.cabin.right)/z-eye.l)/(eye.r-eye.l);
                float v=(eye.u-dot(target,eye.cabin.up)/z)/(eye.u-eye.d);
                maxProjection=std::max(maxProjection,960*std::hypot(u-w->x,v-w->y));
                CHECK(maxProjection<.01f && u>.25f && u<.75f && v>.25f && v<.75f);
                if(row==n/2 && !lean)
                    std::cout<<"target "<<k<<" eye "<<i<<" x "<<u*960<<" y "<<v*960<<"\n";
            }
            if(row==n/2 && !lean && k==1) // for seat_mock_compare.py: from the eye to the neck
                std::cout<<"neck "<<aim[1].x<<" "<<aim[1].y<<" "<<aim[1].z<<"\n";
            if(row==n/2 && !lean) outputs[k]=*sample;
        }
    }
    CHECK((f>>std::ws).eof());
    std::cout<<"samples "<<n<<" max B4/centre m "<<maxBase<<" synthetic eye m "<<maxEye
             <<" max anchor px "<<maxProjection<<"\n";
    return true;
}

// WARP only. Compare seat-space and world projections without creating a window or HMD.
static bool preview(const fs::path& out,const fs::path& fixture,const fs::path& cabin){
    constexpr UINT size=960;
    constexpr auto fmt=DXGI_FORMAT_R8G8B8A8_UNORM;
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> warp;
    ComPtr<ID3D12Device> device;
    HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
    HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
    auto d=device.Get();
    Cockpit cockpit;
    CHECK(cockpit.open(d,size,size,fmt,cabin.wstring()));
    std::array<Pair,4> views;
    CHECK(inspect(fixture,views));
    cockpit.showPilot=false;
    ComPtr<ID3D12CommandQueue> queue;
    D3D12_COMMAND_QUEUE_DESC q{};
    HR(d->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
    ComPtr<ID3D12Resource> target,read;
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width=desc.Height=size;
    desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
    desc.Format=fmt;
    desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    HR(d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&target)));
    ComPtr<ID3D12DescriptorHeap> rtvs;
    D3D12_DESCRIPTOR_HEAP_DESC rt{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,1};
    HR(d->CreateDescriptorHeap(&rt,IID_PPV_ARGS(&rtvs)));
    auto handle=rtvs->GetCPUDescriptorHandleForHeapStart();
    d->CreateRenderTargetView(target.Get(),nullptr,handle);
    heap.Type=D3D12_HEAP_TYPE_READBACK;
    desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width=size*size*4;desc.Height=1;
    desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags=D3D12_RESOURCE_FLAG_NONE;desc.Format=DXGI_FORMAT_UNKNOWN;
    HR(d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&read)));
    fs::create_directories(out);
    for(int frame=0;frame<16;++frame){
        unsigned targetIndex=unsigned(frame/4),i=unsigned(frame%2);
        Pair pair=views[targetIndex];
        bool on=frame%4<2;
        if(!on)pair.lining.reset();
        if(!i){
            HandInput empty[2]{};
            cockpit.track(empty,pair);
        }
        CHECK(cockpit.socketsVisible()==on);
        auto& eye=pair.eye[i];
        ComPtr<ID3D12CommandAllocator> alloc;
        ComPtr<ID3D12GraphicsCommandList> list;
        HR(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&alloc)));
        HR(d->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,alloc.Get(),nullptr,IID_PPV_ARGS(&list)));
        D3D12_VIEWPORT vp{0,0,size,size,0,1};
        D3D12_RECT sc{0,0,size,size};
        list->RSSetViewports(1,&vp);list->RSSetScissorRects(1,&sc);
        float clear[4]{};
        list->ClearRenderTargetView(handle,clear,0,nullptr);
        ervr::BlitParams bp{};
        cockpit.bind(bp,eye,nullptr,int(i));
        CHECK(bp.overlay);
        bp.overlay(bp.context,list.Get(),handle,frame%3);
        D3D12_RESOURCE_BARRIER bar{};
        bar.Transition={target.Get(),0,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE};
        list->ResourceBarrier(1,&bar);
        D3D12_TEXTURE_COPY_LOCATION src{},dst{};
        src.pResource=target.Get();dst.pResource=read.Get();
        dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint={0,{fmt,size,size,1,size*4}};
        list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
        std::swap(bar.Transition.StateBefore,bar.Transition.StateAfter);
        list->ResourceBarrier(1,&bar);
        HR(list->Close());
        ID3D12CommandList* commands[]={list.Get()};
        queue->ExecuteCommandLists(1,commands);
        ComPtr<ID3D12Fence> fence;
        HR(d->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
        HR(queue->Signal(fence.Get(),1));
        HR(fence->SetEventOnCompletion(1,nullptr));
        char* pixels{};
        HR(read->Map(0,nullptr,reinterpret_cast<void**>(&pixels)));
        std::ofstream ppm(out/("seat-"+std::to_string(frame)+".ppm"),std::ios::binary);
        ppm<<"P6\n"<<size<<" "<<size<<"\n255\n";
        for(unsigned j=0;j<size*size;++j) ppm.write(pixels+j*4,3);
        read->Unmap(0,nullptr);
        CHECK(ppm);
    }
    return true;
}


int main(int argc,char** argv){
    if(argc!=4) return 2;
    return preview(argv[1],argv[2],argv[3])?0:1;
}
