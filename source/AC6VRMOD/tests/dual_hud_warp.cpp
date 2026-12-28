// WARP-only synthetic two-layer transaction. No real capture inputs.
#include "lock_transfer.hpp"
#include <dxgi1_4.h>
#include <iostream>
#include <filesystem>
#include <fstream>
#include <vector>
#include <cstdint>
using Microsoft::WRL::ComPtr;
using namespace ac6;
namespace fs=std::filesystem;
#define CHECK(test) do { if(!(test)){std::cerr<<"dual HUD test line "<<__LINE__<<": "<<#test<<"\n";return 1;} } while(false)
#define HR(call) CHECK(SUCCEEDED(call))
using Pixel=uint32_t;
constexpr UINT W=1024,H=1024,T=128,N=W*H,B=N*4;
constexpr DXGI_FORMAT format=DXGI_FORMAT_R8G8B8A8_UNORM;

static bool save(fs::path path,const Pixel* data){
    std::ofstream f(path,std::ios::binary);
    f<<"P6\n"<<W<<" "<<H<<"\n255\n";
    for(UINT i=0;i<N;++i)f.write(reinterpret_cast<const char*>(data+i),3);
    return bool(f);
}
#include "dual_hud_case.hpp"
int wmain(int argc,wchar_t** argv){

    using namespace mock;
    CHECK(argc==2);
    fs::path out=argv[1];
    fs::create_directories(out);
    constexpr auto eyeFormat=format;
    constexpr Pixel bg=0x8d523528u;
    std::vector<Pixel> flat(N),preserved;
    Art art[2]{};
    // Independent hard-coded HUD marks including holes inside both bounding boxes.
    for(int y=65;y<77;++y)for(int x=200;x<292;++x)flat[y*W+x]=0xe1a67962u;
    for(int i=0;i<48;++i)flat[100*W+177+i]=0x002a3040u;
    flat[175*W+162]=0xff153265u;
    flat[251*W+231]=0x000000a0u;
    preserved=flat;
    for(unsigned i:{0u,1u})art[i].emit(flat,i);
    CHECK(art[0].samples && art[1].samples);
    std::cout<<"SYNTHETIC ONLY source lock="<<art[0].samples<<" distance="<<art[1].samples<<"\n";

    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> warp;
    ComPtr<ID3D12Device> dev;
    HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
    HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&dev)));
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12GraphicsCommandList> cmd;
    D3D12_COMMAND_QUEUE_DESC q{};
    HR(dev->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
    HR(dev->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&alloc)));
    HR(dev->CreateCommandList(0,q.Type,alloc.Get(),nullptr,IID_PPV_ARGS(&cmd)));
    bool makeEye=false;
    auto create=[&](ID3D12Resource** out,D3D12_HEAP_TYPE heap,UINT w,UINT h,
                    D3D12_RESOURCE_STATES state,D3D12_RESOURCE_FLAGS flags=D3D12_RESOURCE_FLAG_NONE){
        bool tex=heap==D3D12_HEAP_TYPE_DEFAULT;
        D3D12_HEAP_PROPERTIES props{};
        props.Type=heap;
        D3D12_RESOURCE_DESC d{};
        d.Dimension=tex?D3D12_RESOURCE_DIMENSION_TEXTURE2D:D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width=w;d.Height=h;
        d.DepthOrArraySize=d.MipLevels=1;
        d.SampleDesc.Count=1;
        d.Layout=tex?D3D12_TEXTURE_LAYOUT_UNKNOWN:D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        d.Format=tex?(makeEye?eyeFormat:format):DXGI_FORMAT_UNKNOWN;
        d.Flags=flags;
        return dev->CreateCommittedResource(&props,D3D12_HEAP_FLAG_NONE,&d,state,nullptr,IID_PPV_ARGS(out));
    };
    ComPtr<ID3D12Resource> hud,rt[3],up,read;
    HR(create(&hud,D3D12_HEAP_TYPE_DEFAULT,W,H,D3D12_RESOURCE_STATE_COPY_DEST));
    HR(create(&up,D3D12_HEAP_TYPE_UPLOAD,B,1,D3D12_RESOURCE_STATE_GENERIC_READ));
    HR(create(&read,D3D12_HEAP_TYPE_READBACK,4*B,1,D3D12_RESOURCE_STATE_COPY_DEST));
    D3D12_DESCRIPTOR_HEAP_DESC desc{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,3};
    ComPtr<ID3D12DescriptorHeap> heap;
    HR(dev->CreateDescriptorHeap(&desc,IID_PPV_ARGS(&heap)));
    D3D12_CPU_DESCRIPTOR_HANDLE handle[3]{};
    for(UINT i=0;i<3;++i){
        makeEye=i<2;
        HR(create(&rt[i],D3D12_HEAP_TYPE_DEFAULT,W,H,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET));
        handle[i]=heap->GetCPUDescriptorHandleForHeapStart();
        handle[i].ptr+=i*dev->GetDescriptorHandleIncrementSize(desc.Type);
        dev->CreateRenderTargetView(rt[i].Get(),nullptr,handle[i]);
    }
    void* mem=nullptr;
    HR(up->Map(0,nullptr,&mem));
    memcpy(mem,flat.data(),B);
    up->Unmap(0,nullptr);
    auto transition=[&](ID3D12Resource* tex,D3D12_RESOURCE_STATES before,D3D12_RESOURCE_STATES after){
        D3D12_RESOURCE_BARRIER b{};b.Transition={tex,0,before,after};
        cmd->ResourceBarrier(1,&b);
    };
    auto copy=[&](ID3D12Resource* tex,UINT offset,UINT w,UINT h,bool upload){
        D3D12_TEXTURE_COPY_LOCATION texture{},buffer{};
        texture.pResource=tex;buffer.pResource=upload?up.Get():read.Get();
        buffer.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        buffer.PlacedFootprint={offset,{tex->GetDesc().Format,w,h,1,w*4}};
        if(upload)cmd->CopyTextureRegion(&texture,0,0,0,&buffer,nullptr);
        else cmd->CopyTextureRegion(&buffer,0,0,0,&texture,nullptr);
    };
    copy(hud.Get(),0,W,H,true);
    transition(hud.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_COPY_SOURCE);
    ComPtr<ID3D12Fence> fence;
    HR(dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
    ComPtr<ID3D12GraphicsCommandList> candidate,finish;
    Group group;
    unsigned committed=0;
    for(unsigned n=0;n<count;++n){
        auto f=Fault(n);
        const bool collision=f==overlap || f==overlapReversed || f==reverseOverlapInput;
        const bool reverse=f==overlapReversed;
        if(n){HR(alloc->Reset());HR(cmd->Reset(alloc.Get(),nullptr));}
        transition(rt[2].Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_DEST);
        cmd->CopyResource(rt[2].Get(),hud.Get());
        transition(rt[2].Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_RENDER_TARGET);
        float clear[4]{};
        for(unsigned k=0;k<4;++k)clear[k]=float((bg>>(8*k))&255)/255;
        for(unsigned e:{0u,1u})cmd->ClearRenderTargetView(handle[e],clear,0,nullptr);
        HR(cmd->Close());
        if(n)HR(candidate->Reset(alloc.Get(),nullptr));
        else HR(dev->CreateCommandList(0,q.Type,alloc.Get(),nullptr,IID_PPV_ARGS(&candidate)));
        auto* pre=cmd.Get();
        D3D12_VIEWPORT viewport{0,0,W,H,0,1};
        D3D12_RECT sc{0,0,W,H};
        candidate->RSSetViewports(1,&viewport);candidate->RSSetScissorRects(1,&sc);
        const XrTime time=500+n-(f==repeated);
        Seat seat;
        XrView v[2]{};
        const float half=std::atan(.512f);
        for(int e:{0,1}){
            v[e].fov={-half,half,half,-half};
            v[e].pose={{0,0,0,1},{e?.032f:-.032f,0,0}};
        }
        auto located=seat.locate(time,Camera{},v,1);
        CHECK(located);
        Pair p=*located;
        Receipt current{{time,2,n+1},100+n,50000+n,18};
        MarkerHud original{time,hud.Get(),W,H,true};
        ComPtr<ID3D12Resource> textures[2],uploads[2];
        Layer input[2]{};
        for(unsigned i:{0u,1u}){
            HR(create(&textures[i],D3D12_HEAP_TYPE_DEFAULT,T,T,D3D12_RESOURCE_STATE_COPY_DEST));
            HR(create(&uploads[i],D3D12_HEAP_TYPE_UPLOAD,T*T*4,1,D3D12_RESOURCE_STATE_GENERIC_READ));
            HR(uploads[i]->Map(0,nullptr,&mem));
            memcpy(mem,art[i].texels.data(),4*T*T);
            uploads[i]->Unmap(0,nullptr);
            auto kind=i?MarkerKind::distance:MarkerKind::enemyLock;
            MarkerKey key{current.display,50+i,7,kind};
            Vec point{0,i&&!collision?-.2f:0.f,4};
            input[i]={current,key,{key,point,3},{kind,7,art[i].tile(),time,4,true,art[i].runs,!i},
                      original,textures[i].Get(),uploads[i].Get(),i?20u:10u,i?22u:12u,7,true};
        }
        if(!n){
            // The existing single-atlas path deliberately disallows red-only
            // attenuation with a second RGB widget. Removing the flag would
            // allow a stale label to drop out while the ring alone survives.
            MarkerFrame both;
            auto lock=input[0].ink,label=input[1].ink;
            label.tile={0,64.f/T,80.f/T,88.f/T};
            WorldMarker items[]{{lock.kind,7,input[0].anchor.point,{time,lock.tile,{true,true}}},
                                {label.kind,7,input[1].anchor.point,{time,label.tile,{true,true}}}};
            both.build(p,items);
            CHECK(both.draws(time,0).size()==2 && both.draws(time,0)[0].kind==MarkerKind::distance);
            MarkerInk proofs[]{lock,label};
            MarkerPass control;
            control.begin(time);
            CHECK(!control.setFromHud(dev.Get(),format,both,textures[0].Get(),original,proofs,uploads[0].Get()));
            proofs[0].measuredRed=false;--proofs[1].depthTime;
            CHECK(control.setFromHud(dev.Get(),format,both,textures[0].Get(),original,proofs,uploads[0].Get()));
            std::cout<<"single atlas controls red+distance=veto, ordinary+stale=partial, default tie=distance first\n";
        }
        auto& a=input[0];auto& b=input[1];
        Group::Binding bound[]{{a.key,a.upload},{b.key,b.upload}};
        auto spans=art[1].runs;
        switch(f){
        case reverseInput:case reverseOverlapInput:std::swap(a,b);break;
        case overlapReversed:std::swap(a.first,b.first);std::swap(a.last,b.last);break;
        case equalOrder:b.first=a.first;break;
        case noOrder:a.knownOrder=false;break;
        case interleaved:b.first=a.last-1;break;
        case otherCore:--a.receipt.core;break;
        case otherQpc:++b.receipt.qpc;break;
        case otherList:++b.receipt.list;break;
        case oldTime:--b.key.stamp.time;b.anchor.key=b.key;break;
        case oldDepth:--a.ink.depthTime;break;
        case oldEye:--p.eye[1].sampledAt;break;
        case oldEpoch:--b.key.stamp.generation;b.anchor.key=b.key;break;
        case oldRevision:--a.key.stamp.update;a.anchor.key=a.key;break;
        case wrongActor:b.key.target=++b.ink.id;b.anchor.key=b.key;break;
        case aliasElement:b.key.element=a.key.element;b.anchor.key=b.key;break;
        case duplicate:b=a;break;
        case badAnchor:++a.anchor.key.target;break;
        case dimmerUnknown:b.parts=3;break;
        case noRim:b.parts=5;break;
        case noTick:a.parts=3;break;
        case occluded:b.anchor.visible=1;break;
        case clipped:a.anchor.point.x=2.f;break;
        case nearZero:b.ink.depth=0;break;
        case crossedMasks:spans[0]=art[0].runs[0];b.ink.pixels=spans;break;
        case hole:spans.pop_back();b.ink.pixels=spans;break;
        case extra:spans.push_back({231,251,232,252});b.ink.pixels=spans;break;
        case notExclusive:a.ink.exclusive=false;break;
        case wrongBlend:b.ink.measuredRed=true;break;
        case aliasAtlas:b.atlas=a.atlas;break;
        case staleHud:--a.hud.time;break;
        case swappedUpload:std::swap(a.upload,b.upload);break;
        case staleTogether:--a.receipt.qpc;--b.receipt.qpc;break;
        case clippedOne:a.anchor.point.x=1.92f;break;
        case mismatchDepth:b.ink.depth=2;break;
        case failLockSetup:a.upload=bound[0].upload=hud.Get();break;
        case failLabelSetup:b.upload=bound[1].upload=hud.Get();break;
        default:break;
        }
        const auto result=group.record(dev.Get(),candidate.Get(),handle,rt[2].Get(),p,current,
            original,std::span(input,f==missing?1:2),art,bound,f);
        const bool moved=result==Group::done;
        CHECK(moved==expected(f));
        if(!moved){
            const auto stage=f==clipped||f==clippedOne||f==failLockSetup||f==failLabelSetup?Group::setup:
                f>=failLockL && f<=interrupt?Group::eye:f==failLockFlat||f==failLabelFlat?Group::plane:Group::veto;
            CHECK(result==stage);
        }
        HR(candidate->Close());
        if(n)HR(finish->Reset(alloc.Get(),nullptr));
        else HR(dev->CreateCommandList(0,q.Type,alloc.Get(),nullptr,IID_PPV_ARGS(&finish)));
        cmd.Swap(finish);
        for(UINT i=0;i<3;++i){
            transition(rt[i].Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
            copy(rt[i].Get(),B*i,W,H,false);
            transition(rt[i].Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
        }
        copy(hud.Get(),B*3,W,H,false);
        HR(cmd->Close());
        ID3D12CommandList* lists[]={pre,moved?candidate.Get():cmd.Get(),cmd.Get()};
        queue->ExecuteCommandLists(moved?3u:2u,lists);
        HR(queue->Signal(fence.Get(),n+1));
        HR(fence->SetEventOnCompletion(n+1,nullptr));
        HR(dev->GetDeviceRemovedReason());
        cmd.Swap(finish);
        HR(read->Map(0,nullptr,&mem));
        auto pixels=static_cast<const Pixel*>(mem);
        CHECK(!memcmp(pixels+3*N,flat.data(),B));
        CHECK(!memcmp(pixels+2*N,moved?preserved.data():flat.data(),B));
        unsigned changed[2]{},orderSensitive=0,worst=0;
        for(unsigned e:{0u,1u})for(unsigned idx=0;idx<N;++idx){
            const int x=int(idx%W)-512-(e?-8:8),y=int(idx/W)-512;
            auto sample=[&](unsigned i){
                int u=x+art[i].w/2,vv=y+art[i].h/2-(i&&!collision?50:0);
                if(!moved || u<0 || vv<0 || u>=art[i].w || vv>=art[i].h)return 0u;
                return art[i].texels[vv*T+u];
            };
            Pixel red=sample(0),value=sample(1),actual=pixels[e*N+idx];
            changed[e]+=actual!=bg;
            if(!red && !value){CHECK(actual==bg);continue;}
            CHECK((actual>>24)==(bg>>24));
            for(unsigned c:{0u,8u,16u}){
                auto blend=[&](unsigned i,int d){
                    if(!i && c)return d;
                    auto ink=i?value:red;
                    return std::min(255,int((ink>>c)&255)+((255-int(ink>>24))*d+127)/255);
                };
                int dest=(bg>>c)&255,rl=blend(1,blend(0,dest)),lr=blend(0,blend(1,dest));
                if(rl!=lr)++orderSensitive;
                int err=std::abs(int((actual>>c)&255)-(reverse?lr:rl));
                worst=std::max(worst,unsigned(err));
                CHECK(err<=1);
            }
        }
        CHECK((orderSensitive>0)==collision && (changed[0]>0)==moved && changed[0]==changed[1]);
        committed+=moved;
        std::cout<<names[n]<<" stage="<<result<<" moved="<<moved<<" eye="<<changed[0]<<","<<changed[1]
                 <<" order-sensitive="<<orderSensitive<<" maxError="<<worst<<" unrelated=0\n";
        if(f==ok||collision||f==failLabelFlat||f==recover){
            const char* suffix[]{"-L.ppm","-R.ppm","-flat.ppm","-original.ppm"};
            for(unsigned i=0;i<4;++i)CHECK(save(out/(std::string(names[n])+suffix[i]),pixels+N*i));
        }
        read->Unmap(0,nullptr);
    }
    std::cout<<"PASS cases="<<count<<" committed="<<committed<<" unchanged="<<count-committed<<"\n";
    return 0;
}
