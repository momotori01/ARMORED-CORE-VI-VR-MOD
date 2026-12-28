// Markers behind something (src/scene_depth.hpp): the numbers, then the whole way on WARP. A depth buffer like the game's
// is copied the way the replay's detour does it, and MarkerPass draws over a plain picture.
#include "marker_native.hpp"
#include "marker_overlay.hpp"
#include <cstring>
#include <memory>
#include <dxgi1_4.h>
#include <array>
#include <cstdlib>
#include <iostream>
#include <tuple>

using Microsoft::WRL::ComPtr;
using namespace ac6;
#define CHECK(test) do { if(!(test)){std::cerr<<"Scene depth line "<<__LINE__<<": "<<#test<<"\n";return 1;} } while(false)
#define HR(call) CHECK(SUCCEEDED(call))

namespace {
constexpr UINT side=512,wide=640,high=360,tile=64;
constexpr DXGI_FORMAT format=DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr float nearPlane=.1f;
struct Zone { float x,distance; };  // of the marker on the screen, and what the scene has there (0 = sky)
constexpr Zone zones[]{{-.8f,2.f},{-.4f,30.f},{0.f,163.f},{.4f,90.f},{.8f,0.f}};

int numbers(){
    using namespace scenedepth;
    CHECK(opacity(L"0",1)==0.f && opacity(L"45",2)>.449f && opacity(L"45",2)<.451f && opacity(L"100",3)==1.f);
    CHECK(opacity(L"",0)==usual && opacity(L"101",3)==usual && opacity(L"-1",2)==usual && opacity(L"3x",2)==usual && opacity(L"1000",4)==usual);
    // The own arm, 2 m in front of an enemy at any distance.
    for(float d:{40.f,165.f,900.f}) CHECK(std::abs(strength(2.f,d,.3f)-.3f)<1e-5f);
    // The enemy's own body, a little nearer than its lock point, and everything behind it.
    for(float d:{12.f,40.f,165.f,900.f}) for(float s:{d-5.f,d,d+50,1e9f}) CHECK(strength(s,d,.3f)==1.f);
    // A hill at 90 m before a target at 165 m is no strain, a wall at 15 m is.
    CHECK(strength(90.f,165.f,.3f)==1.f && strength(15.f,165.f,.3f)<.35f);
    // Nearer never makes it stronger.
    float last=0;
    for(float s=1;s<170;s+=.5f){const float now=strength(s,165.f,.3f);CHECK(now>=last-1e-6f);last=now;}
    CHECK(reference(0)==0.f && reference(NAN)==0.f && reference(4.f)==.5f);
    // The gauge of an enemy that is not locked: gone behind a wall at any distance, but not behind its own body.
    CHECK(goesAway(MarkerKind::health) && !goesAway(MarkerKind::enemyLock) && !goesAway(MarkerKind::goal) && !goesAway(MarkerKind::sight) && !goesAway(MarkerKind::distance));
    const auto gauge=[](float s,float d){ return strength(s,d,0.f,true); };
    for(float d:{40.f,100.f,165.f,250.f,400.f,600.f}){
        for(float part:{.05f,.2f,.5f,.65f}) CHECK(gauge(d*part,d)==0.f);
        for(float s:{d-5.f,d-8.f+.01f,d,d+50,1e9f}) CHECK(gauge(s,d)>.999f);
    }
    CHECK(gauge(50,250)==0.f && strength(50,250,0.f)>.8f);               // what the lock's own limits would leave of it
    CHECK(gauge(209,250)==0.f && gauge(230,250)>.4f && gauge(86,100)>.4f);
    last=0;
    for(float s=1;s<260;s+=.5f){const float now=gauge(s,250);CHECK(now>=last-1e-6f);last=now;}
    for(float d:{0.f,NAN}) CHECK(std::isfinite(gauge(50,d)));
    // A machine whose hull reaches 30 m before its lock point (NpcParam's radius): it does not hide its own gauge, nor dim its lock.
    for(float d:{80.f,165.f,450.f}) for(float s:{d-30.f+.01f,d-20.f,d,d+40}) CHECK(strength(s,d,0,true,30)>.999f && strength(s,d,.3f,false,30)>.999f);
    CHECK(gauge(50,80)==0.f);                                            // as it was for every size
    for(float d:{80.f,165.f,450.f}) CHECK(strength((d-30)*.8f,d,0,true,30)==0.f);  // a wall in front of it does
    for(float own:{0.f,3.f,8.f,-5.f,NAN}) for(float s:{20.f,70.f,100.f,140.f,158.f}) CHECK(strength(s,165,0,true,own)==gauge(s,165));  // most enemies: as before
    CHECK(strength(39,80,0,true,110)<1.f && strength(34,80,0,true,110)==0.f && strength(41,80,0,true,110)==1.f);  // never more than half the way
    return 0;
}
// AC6VR_TEST_MARKER_GRID: every mark at its own place in both pictures, and the log's word for the depth.
int grid(){
    Pair pair{9};
    for(unsigned i=0;i<2;++i){
        auto& e=pair.eye[i];
        e.optical.position.x=i?.032f:-.032f;
        e.l=-1.2f;e.r=.9f;e.d=-1;e.u=1.1f;
    }
    auto marks=std::make_unique<std::array<WorldMarker,nativemarker::gridMarks>>();
    CHECK(nativemarker::testGrid(pair,165,*marks)==nativemarker::gridMarks && !nativemarker::testGrid(pair,1,*marks));
    auto frame=std::make_unique<MarkerFrame>();
    frame->build(pair,*marks);
    CHECK(frame->draws(9,0).size()==nativemarker::gridMarks && frame->draws(9,1).size()==nativemarker::gridMarks);
    const auto first=pair.eye[0].project((*marks)[0].point),last=pair.eye[0].project(marks->back().point);
    CHECK(first && last && std::abs(first->x-.5f/9)<1e-4f && std::abs(first->y-.5f/7)<1e-4f && std::abs(last->x-8.5f/9)<1e-4f &&
          std::abs(last->y-6.5f/7)<1e-4f && std::abs(frame->view(0).distance((*marks)[0].point)-165)<1e-2f);
    nativemarker::Counts c{};
    char line[420]{};
    nativemarker::countLine(line,sizeof line,c,5,0,{});
    CHECK(!std::strstr(line,"depth="));
    c.held=4;c.shaded=480;
    nativemarker::countLine(line,sizeof line,c,5,0,{});
    CHECK(std::strstr(line," held=4 depth=480"));
    return 0;
}
}

int main(){
    if(numbers() || grid()) return 1;
    CHECK(scenedepth::enabled() && scenedepth::behind()==scenedepth::usual);
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> warp;
    ComPtr<ID3D12Device> device;
    HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
    HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12GraphicsCommandList> cmd;
    ComPtr<ID3D12Fence> fence;
    UINT64 fenced=0;
    D3D12_COMMAND_QUEUE_DESC q{};
    HR(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
    HR(device->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&alloc)));
    HR(device->CreateCommandList(0,q.Type,alloc.Get(),nullptr,IID_PPV_ARGS(&cmd)));
    HR(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
    auto make=[&](ComPtr<ID3D12Resource>& out,DXGI_FORMAT f,UINT w,UINT h,D3D12_RESOURCE_STATES state,D3D12_RESOURCE_FLAGS flags){
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type=D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC d{};
        d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        d.Width=w;d.Height=h;d.DepthOrArraySize=d.MipLevels=1;d.SampleDesc.Count=1;d.Format=f;d.Flags=flags;
        return device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,state,nullptr,IID_PPV_ARGS(&out));
    };
    ComPtr<ID3D12Resource> depth,theirs,atlas,eye,shadow,square,readback;
    HR(make(depth,DXGI_FORMAT_R32G8X24_TYPELESS,wide,high,D3D12_RESOURCE_STATE_DEPTH_WRITE,D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL));
    HR(make(theirs,DXGI_FORMAT_R32_TYPELESS,wide,high,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_FLAG_NONE));
    HR(make(shadow,DXGI_FORMAT_R32G8X24_TYPELESS,1024,1024,D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL));
    HR(make(square,DXGI_FORMAT_R32_TYPELESS,1024,1024,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_FLAG_NONE));
    HR(make(atlas,format,tile,tile,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET));
    HR(make(eye,format,side,side,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET));
    constexpr UINT64 bytes=UINT64(side)*side*4;
    {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type=D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC d{};
        d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width=2*bytes;d.Height=d.DepthOrArraySize=d.MipLevels=1;d.SampleDesc.Count=1;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        HR(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&readback)));
    }
    ComPtr<ID3D12DescriptorHeap> rtvs,dsvs;
    D3D12_DESCRIPTOR_HEAP_DESC rd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,2},dd{D3D12_DESCRIPTOR_HEAP_TYPE_DSV,1};
    HR(device->CreateDescriptorHeap(&rd,IID_PPV_ARGS(&rtvs)));
    HR(device->CreateDescriptorHeap(&dd,IID_PPV_ARGS(&dsvs)));
    const auto rtv=rtvs->GetCPUDescriptorHandleForHeapStart(),dsv=dsvs->GetCPUDescriptorHandleForHeapStart();
    auto atlasRtv=rtv;
    atlasRtv.ptr+=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    device->CreateRenderTargetView(eye.Get(),nullptr,rtv);
    device->CreateRenderTargetView(atlas.Get(),nullptr,atlasRtv);
    D3D12_DEPTH_STENCIL_VIEW_DESC dv{};
    dv.Format=DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    dv.ViewDimension=D3D12_DSV_DIMENSION_TEXTURE2D;
    device->CreateDepthStencilView(depth.Get(),&dv,dsv);
    auto turn=[&](ID3D12Resource* r,D3D12_RESOURCE_STATES from,D3D12_RESOURCE_STATES to){
        D3D12_RESOURCE_BARRIER b{};
        b.Transition={r,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,from,to};
        cmd->ResourceBarrier(1,&b);
    };
    auto run=[&]{
        if(FAILED(cmd->Close())) return false;
        ID3D12CommandList* lists[]{cmd.Get()};
        queue->ExecuteCommandLists(1,lists);
        if(FAILED(queue->Signal(fence.Get(),++fenced)) || FAILED(fence->SetEventOnCompletion(fenced,nullptr)) ||
           FAILED(device->GetDeviceRemovedReason())) return false;
        return SUCCEEDED(alloc->Reset()) && SUCCEEDED(cmd->Reset(alloc.Get(),nullptr));
    };
    // The game's frame for one eye, and what the detour adds to it.
    auto frame=[&]{
        cmd->ClearDepthStencilView(dsv,D3D12_CLEAR_FLAG_DEPTH,0,0,0,nullptr);
        for(size_t i=0;i<std::size(zones);++i){
            const D3D12_RECT part{LONG(wide*i/std::size(zones)),0,LONG(wide*(i+1)/std::size(zones)),LONG(high)};
            if(zones[i].distance>0) cmd->ClearDepthStencilView(dsv,D3D12_CLEAR_FLAG_DEPTH,nearPlane/zones[i].distance,0,1,&part);
        }
        turn(depth.Get(),D3D12_RESOURCE_STATE_DEPTH_WRITE,D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION to{},from{};
        to.pResource=theirs.Get();
        from.pResource=depth.Get();
        cmd->CopyTextureRegion(&to,0,0,0,&from,nullptr);
        auto* own=scenedepth::store.take(&to,&from,nullptr);
        if(own){
            to.pResource=own;
            cmd->CopyTextureRegion(&to,0,0,0,&from,nullptr);
        }
        turn(depth.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_DEPTH_WRITE);
        return own!=nullptr;
    };
    {   // Everything else the game copies is left alone.
        D3D12_TEXTURE_COPY_LOCATION to{},from{};
        to.pResource=square.Get();
        from.pResource=shadow.Get();                       // a shadow map
        CHECK(!scenedepth::store.take(&to,&from,nullptr));
        to.pResource=theirs.Get();
        CHECK(!scenedepth::store.take(&to,&from,nullptr)); // another size
        from.pResource=theirs.Get();
        CHECK(!scenedepth::store.take(&to,&from,nullptr)); // not from a depth buffer
        from.pResource=depth.Get();
        const D3D12_BOX box{0,0,0,8,8,1};
        CHECK(!scenedepth::store.take(&to,&from,&box) && !scenedepth::store.take(nullptr,&from,nullptr));
        CHECK(!scenedepth::store.ready(device.Get()));     // so nothing was asked for
    }
    Pair pair{};
    for(unsigned i=0;i<2;++i){
        auto& e=pair.eye[i];
        e.l=e.d=-1;e.r=e.u=1;
        e.warp={0,0,1,0, 1,0,0,0, 0,1,0,0};                // the eye's picture is the game's
    }
    pair.eye[1].warp={1,0,1,0, -1,0,0,0, 0,1,0,0};         // mirrored, to see that the warp is used
    MarkerPass pass;
    MarkerKind kind=MarkerKind::distance;                                // dimmed like the lock, and many may share a tile
    float body=0,over=0,dim=1;
    bool hangs=false;
    CHECK(leftBehind(kind,.3f)==leftBehind(MarkerKind::enemyLock,.3f));
    auto draw=[&](XrTime time){
        pair.time=time;
        std::array<WorldMarker,std::size(zones)> targets;
        for(size_t i=0;i<targets.size();++i)
            targets[i]={kind,i+1,{zones[i].x*165,0,165},{time,{.25f,.25f,.75f,.75f},{true,true}},{.05f,.05f},body,over}; // the point is in the middle, for a gauge too
        for(auto& t:targets) t.dim=dim;
        if(hangs) for(auto& t:targets){t.across={0,8.25f,0};t.upright={-8.25f,0,0};}     // the head lies on its side
        MarkerFrame marks;
        marks.build(pair,targets);
        pass.begin(time);
        if(!pass.set(device.Get(),format,time,marks,atlas.Get())) return false;
        for(unsigned e=0;e<2;++e){
            const float grey[]{.2f,.2f,.2f,1};
            const D3D12_VIEWPORT view{0,0,float(side),float(side),0,1};
            const D3D12_RECT all{0,0,side,side};
            cmd->RSSetViewports(1,&view);
            cmd->RSSetScissorRects(1,&all);
            cmd->ClearRenderTargetView(rtv,grey,0,nullptr);
            if(!pass.draw(device.Get(),cmd.Get(),rtv,int(e),e,nullptr)) return false;
            turn(eye.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
            D3D12_TEXTURE_COPY_LOCATION to{},from{};
            from.pResource=eye.Get();
            to.pResource=readback.Get();
            to.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            to.PlacedFootprint={e*bytes,{format,side,side,1,side*4}};
            cmd->CopyTextureRegion(&to,0,0,0,&from,nullptr);
            turn(eye.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
        }
        return run();
    };
    enum class See { over, shaded, gone };
    auto seen=[&](See how){
        void* memory=nullptr;
        if(FAILED(readback->Map(0,nullptr,&memory))) return false;
        bool good=true;
        for(unsigned e=0;e<2;++e) for(size_t i=0;i<std::size(zones);++i){
            const auto x=size_t(side*(zones[i].x+1)/2);
            const int got=static_cast<const unsigned char*>(memory)[e*bytes+(side/2*side+x)*4];
            const float metres=zones[e?std::size(zones)-1-i:i].distance;
            float part=over>0?over:how==See::gone?0.f:how==See::shaded && metres>0?scenedepth::strength(metres,165,leftBehind(kind,scenedepth::behind()),goesAway(kind),body):1.f;
            if(!(over>0)) part*=dim;
            const int expected=int(std::lround(255*(part+(1-part)*.2f)));
            if(std::abs(got-expected)>2){
                std::cerr<<"eye "<<e<<" marker "<<i<<" scene "<<metres<<" m: "<<got<<" expected "<<expected<<"\n";
                good=false;
            }
        }
        const D3D12_RANGE nothing{};
        readback->Unmap(0,&nothing);
        return good;
    };
    const float white[]{1,1,1,1};
    cmd->ClearRenderTargetView(atlasRtv,white,0,nullptr);
    turn(atlas.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    // The first pair asks for the texture: drawn over everything until it is there.
    CHECK(!scenedepth::store.expected() && !frame() && draw(1) && seen(See::over) && !markerTally.shaded);
    // Without the near plane a depth says nothing.
    kind=MarkerKind::health;                                             // nor does it for a gauge: a game without it would show none
    CHECK(!scenedepth::store.expected() && frame() && draw(2) && seen(See::over) && !markerTally.shaded);
    kind=MarkerKind::distance;
    scenedepth::store.lens(nearPlane);
    CHECK(frame() && draw(3) && seen(See::shaded) && markerTally.shaded==2);
    CHECK(frame() && draw(4) && seen(See::shaded) && markerTally.shaded==4);   // its state came back
    Sleep(400);                                                          // no copy for a while: an old picture is not used
    CHECK(draw(5) && seen(See::over) && markerTally.shaded==4);
    kind=MarkerKind::health;                                             // but a gauge waits until it is known what is in front
    CHECK(scenedepth::store.expected() && draw(6) && seen(See::gone) && markerTally.shaded==4);
    kind=MarkerKind::distance;
    CHECK(frame() && draw(7) && seen(See::shaded) && markerTally.shaded==6);
    kind=MarkerKind::health;                                             // an enemy that is not locked: gone behind a wall
    CHECK(frame() && draw(8) && seen(See::shaded) && markerTally.shaded==8);
    body=76;                                                             // a large one: what stands 75 m before the point is itself
    CHECK(scenedepth::strength(90,165,0,true)==0.f && scenedepth::strength(90,165,0,true,body)==1.f && scenedepth::strength(30,165,0,true,body)==0.f);
    CHECK(frame() && draw(10) && seen(See::shaded) && markerTally.shaded==10);
    body=0;
    CHECK(frame() && draw(11) && seen(See::shaded) && markerTally.shaded==12);
    kind=MarkerKind::goal;                                               // a waypoint: still easy to see
    CHECK(frame() && draw(12) && seen(See::shaded) && markerTally.shaded==14);
    // What is seen through everything, as strongly as it says: the names of the friends. Lying on its side as well: the middle is where it was.
    over=.5f;
    CHECK(frame() && draw(13) && seen(See::shaded) && markerTally.shaded==16);
    hangs=true;
    CHECK(frame() && draw(14) && seen(See::shaded) && markerTally.shaded==18);
    Sleep(400);                                                          // and the same while there is no depth
    CHECK(draw(15) && seen(See::over) && markerTally.shaded==18);
    hangs=false;
    CHECK(draw(16) && seen(See::over) && markerTally.shaded==18);
    over=0;dim=.5f;                                                      // half of what the scene leaves of it (ALLY TAG)
    CHECK(draw(17) && seen(See::over) && markerTally.shaded==18);
    CHECK(frame() && draw(18) && seen(See::shaded) && markerTally.shaded==20);
    scenedepth::store.reset();
    std::cout<<"Scene depth: a marker behind something, both eyes, on WARP OK\n";
}
