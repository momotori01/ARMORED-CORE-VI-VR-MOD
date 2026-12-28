// CPU gates and private WARP command recording only. No XR runtime or game.
#include "lock_transfer.hpp"
#include <dxgi1_4.h>
#include <iostream>
#include <vector>
using namespace ac6;
using Microsoft::WRL::ComPtr;
#define REQUIRE(x) do { if(!(x)){std::cerr<<"setup "<<__LINE__<<" "<<#x<<"\n";return 2;} }while(false)
#define HR(x) REQUIRE(SUCCEEDED(x))
int main(){
    int failures=0;
    auto check=[&](bool ok,const char* label){
        failures+=!ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<"\n";
    };
    Pair pair{};
    for(auto& e:pair.eye){e.l=e.d=-1;e.r=e.u=1;}
    pair.time=1;
    // On eye 0 the extreme right edge is a few ULP outside. Conversion to
    // a narrow atlas tile can round the clipped right UV back to exactly 1.
    pair.eye[1].optical.position.x=.04f;
    WorldMarker rim{MarkerKind::enemyLock,8,{.9700003f,0,1},
                    {1,{1.f-8.f/16384,0,1,1},{true,true}}};
    MarkerFrame frame;
    frame.build(pair,{&rim,1});
    REQUIRE(projectMarker(pair,rim.point,enemyLockRing)[0]->sourceUV.right<1);
    REQUIRE(!frame.draws(1,0).empty() && !frame.draws(1,1).empty());
    auto full=[&](){return !frame.paired(1,[](const auto&){return true;}).draws(1,0).empty();};
    check(!full(),"one-eye clipping before atlas quantization keeps native");
    rim.point.x=.965f;
    frame.build(pair,{&rim,1});
    check(full(),"nearby full tile accepted");

    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> software;
    ComPtr<ID3D12Device> dev;
    HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&software)));
    HR(D3D12CreateDevice(software.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&dev)));
    ComPtr<ID3D12CommandQueue> queue;
    D3D12_COMMAND_QUEUE_DESC q{};
    HR(dev->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
    constexpr UINT side=256;
    constexpr auto fmt=DXGI_FORMAT_R8G8B8A8_UNORM;
    ComPtr<ID3D12Resource> black,white,target,atlas;
    D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC d{};
    d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width=d.Height=side;d.DepthOrArraySize=d.MipLevels=1;d.SampleDesc.Count=1;d.Format=fmt;
    d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    for(auto* res:{black.GetAddressOf(),white.GetAddressOf(),target.GetAddressOf(),atlas.GetAddressOf()}){
        HR(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,
           res==atlas.GetAddressOf()?D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE:D3D12_RESOURCE_STATE_RENDER_TARGET,
           nullptr,IID_PPV_ARGS(res)));
    }
    MarkerSources feed;
    auto offer=[&](XrTime t,uint64_t g,uint64_t u,unsigned visible){
        feed.open(t);
        MarkerKey key{{t,g,u},7,8,MarkerKind::enemyLock};
        MarkerLayer layer{key,{0,0,32,32},MarkerLayer::isolated};
        MarkerAnchor anchor{key,{0,0,1},visible};
        return feed.submit({sizeof(MarkerSubmission),1,key.stamp,atlas.Get(),&layer,&anchor});
    };
    REQUIRE(offer(1,1,1,3));
    REQUIRE(!offer(2,1,5,0));
    check(!offer(3,1,4,3),"hidden update bars earlier coordinates");
    check(!offer(4,1,5,3),"hidden update cannot be reticketed");
    REQUIRE(!offer(5,2,1,0));
    check(!offer(6,1,99,3),"hidden new generation bars old world");
    check(offer(7,2,2,3),"new visible update accepted");

    LiveLock tracker;
    ervr::HudFrame hud{true,black.Get(),white.Get(),fmt,side,side};
    ervr::Dx12Frame dx{dev.Get(),queue.Get(),target.Get(),side,side,fmt};
    auto attempt=[&](XrTime t,uint64_t update,unsigned visible,bool released,float x){
        using namespace actor_identity;
        tracker.open(pair.time=t);
        Revision now{1,update,t};
        Actor rows[2]{{now,9,22,8070,9,Relation::friendly},{now,10,0,1010,9,Relation::hostile}};
        Snapshot snap{{now,22,9},rows,{now,9,released?0u:10u,released?State::released:State::locked}};
        MarkerKey key{{t,1,update},7,10,MarkerKind::enemyLock};
        MarkerAnchor anchor{key,{x,0,1},visible};
        LiveLock::Widget widget{key,UINT(t),t,128,128,true};
        huddelta::reticle::Draft draft;
        if(!draft.begin(UINT(t),t,side,side))return -1;
        draft.lines(UINT(t),side,side,0,side);
        draft.note(124,125,0,255,255);
        draft.note(125,125,0,0,0x40000040);
        constexpr unsigned plane=side*side,offset=125*side+124;
        std::vector<unsigned> pixels(2*plane);
        pixels[offset]=255;pixels[offset+1]=0x40000040;
        pixels[plane+offset]=pixels[plane+offset+1]=0xffffffff;
        huddelta::reticle::Final final{UINT(t),side,side,4*side,t,4*plane,
            {reinterpret_cast<unsigned char*>(pixels.data()),8*plane}};
        bool ok=tracker.observe(now,snap,anchor,widget,queue.Get(),hud,draft,final,1,1);
        auto lease=tracker.take(pair,dx,hud,false);
        if(lease && (!ok || lease->world.point.x!=x))return -1;
        return lease?2:ok?1:0;
    };
    REQUIRE(attempt(10,1,3,false,.2f)==2);
    REQUIRE(attempt(11,5,3,true,.2f)==0);
    check(attempt(12,4,3,false,.2f)==0,"released lock rejects prior update with new XR time");
    check(attempt(13,5,3,false,.2f)==0,"released revision cannot turn back into lock");
    REQUIRE(attempt(14,8,1,false,.2f)==0);
    check(attempt(15,8,3,false,.2f)==0,"monocular veto survives reticket");
    REQUIRE(attempt(16,9,3,false,2.f)==1);
    check(attempt(17,9,3,false,.2f)==0,"offscreen revision cannot be reused");
    check(attempt(18,10,3,false,-.2f)==2,"fresh point replaces stale position");

    ComPtr<ID3D12DescriptorHeap> heap;
    D3D12_DESCRIPTOR_HEAP_DESC desc{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,2};
    HR(dev->CreateDescriptorHeap(&desc,IID_PPV_ARGS(&heap)));
    auto rtv=heap->GetCPUDescriptorHandleForHeapStart(),quad=rtv;
    quad.ptr+=dev->GetDescriptorHandleIncrementSize(desc.Type);
    dev->CreateRenderTargetView(target.Get(),nullptr,rtv);
    dev->CreateRenderTargetView(white.Get(),nullptr,quad);
    MarkerPass pass;
    // Discard each private list without submitting, as for failed stereo.
    for(unsigned k=0;k<3;++k){
        ComPtr<ID3D12CommandAllocator> alloc;
        ComPtr<ID3D12GraphicsCommandList> list;
        HR(dev->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&alloc)));
        HR(dev->CreateCommandList(0,q.Type,alloc.Get(),nullptr,IID_PPV_ARGS(&list)));
        pair.time=20+k;
        MarkerHud src{pair.time,black.Get(),side,side,true};
        D3D12_RECT mask{4,5,8,9};
        WorldMarker m{MarkerKind::enemyLock,10,{0,0,1},{pair.time,{0,0,1,1},{true,true}}};
        MarkerInk proof{m.kind,m.id,m.image.crop,pair.time,1,true,{&mask,1}};
        frame.build(pair,{&m,1});pass.begin(pair.time);
        REQUIRE(pass.setFromHud(dev.Get(),fmt,frame,atlas.Get(),src,{&proof,1}));
        auto draw=[&](unsigned eye,bool fail){
            return pass.draw(dev.Get(),list.Get(),fail?D3D12_CPU_DESCRIPTOR_HANDLE{}:rtv,int(eye),eye,nullptr);
        };
        if(k<2){
            REQUIRE(draw(1-k,false));
            REQUIRE(!draw(k,true));
            check(!draw(k,false),"failed eye cannot retry a flat transfer in same pair");
            check(!pass.suppressFlat(list.Get(),white.Get(),quad,src),"failed eye cannot erase native ink");
        }else{
            check(draw(0,false) && draw(1,false) && pass.suppressFlat(list.Get(),white.Get(),quad,src),
                  "fresh pair commits after failures");
        }
        HR(list->Close());
    }
    std::cout<<failures<<" failures\n";
    return failures?1:0;
}
