// CPU-generated fixtures, WARP only. No recording or game assets are opened.
#include "cockpit.hpp"
#include <dxgi1_4.h>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>
#include <stdexcept>

namespace fs=std::filesystem;
using namespace ac6;
using Microsoft::WRL::ComPtr;
using Image=std::vector<UINT>;
constexpr UINT width=320, atlasWidth=640, atlasHeight=256;
constexpr auto format=DXGI_FORMAT_R8G8B8A8_UNORM;
#define CHECK(test) do { if(!(test)) throw std::runtime_error("line "+std::to_string(__LINE__)+" " #test); } while(false)
#define HR(call) CHECK(SUCCEEDED(call))

// A single planar LCD and three empty BC1 mip chains in the CAB03 loader format.
static void makeScreen(const fs::path& path){
    std::ofstream stream(path,std::ios::binary);
    auto write=[&](const void* ptr,size_t n){stream.write(static_cast<const char*>(ptr),n);};
    stream.write("AC6CAB03",8);
    constexpr UINT count=6;
    write(&count,4);
    for(auto uv:std::array<XrVector2f,6>{{{0,0},{1,0},{1,1},{1,1},{0,1},{0,0}}}){
        float x=(uv.x-.5f)*.8f, y=(.5f-uv.y)*.8f;      // inside the monitor: beyond it nothing of the cabin is drawn since 131
        const float p[]={eyePoint.x+x,eyePoint.y+y,eyePoint.z+.5f,0,0,-1,uv.x,uv.y,6};
        write(p,sizeof(p));
    }
    for(UINT size:{2048u,2048u,1024u}){
        UINT meta[]={size,0,0};
        for(auto n=size;n;n>>=1){
            UINT blocks=(n+3)/4;
            ++meta[1]; meta[2]+=blocks*blocks*8;
        }
        write(meta,sizeof(meta));
        // The skipped bytes of a new binary file read back as zero.
        stream.seekp(meta[2]-1,std::ios::cur);stream.put('\0');
    }
    stream.close();CHECK(stream);
}

struct Run {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12DescriptorHeap> rtvs;
    ComPtr<ID3D12Resource> target,read,hud,other,red,green;
    D3D12_CPU_DESCRIPTOR_HANDLE rtv{};
    UINT serial=0;
    Cockpit cabin;
    Pair pair{};
    HandInput hands[2]{};

    ComPtr<ID3D12Resource> resource(UINT w,UINT h,D3D12_HEAP_TYPE type,D3D12_RESOURCE_STATES state){
        D3D12_HEAP_PROPERTIES heap{type};
        D3D12_RESOURCE_DESC r{};
        r.Width=w;r.Height=h;r.DepthOrArraySize=1;r.MipLevels=1;r.SampleDesc.Count=1;
        if(h==1){r.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;r.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;}
        else{
            r.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;r.Format=format;
            if(state==D3D12_RESOURCE_STATE_RENDER_TARGET) r.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        }
        ComPtr<ID3D12Resource> result;
        HR(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&r,state,nullptr,IID_PPV_ARGS(&result)));
        return result;
    }
    void start(){
        HR(alloc->Reset());HR(list->Reset(alloc.Get(),nullptr));
    }
    void finish(){
        HR(list->Close());ID3D12CommandList* batch[]={list.Get()};
        queue->ExecuteCommandLists(1,batch);++serial;
        HR(queue->Signal(fence.Get(),serial));HR(fence->SetEventOnCompletion(serial,nullptr));
        HR(device->GetDeviceRemovedReason());
    }
    void transition(ID3D12Resource* image,D3D12_RESOURCE_STATES a,D3D12_RESOURCE_STATES b){
        D3D12_RESOURCE_BARRIER bar{};bar.Transition={image,0,a,b};list->ResourceBarrier(1,&bar);
    }
    void transfer(ID3D12Resource* tex,ID3D12Resource* buf,UINT w,UINT h,bool send){
        D3D12_TEXTURE_COPY_LOCATION gpu{},cpu{};
        gpu.pResource=tex;cpu.pResource=buf;cpu.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        cpu.PlacedFootprint={0,{format,w,h,1,w*4}};
        list->CopyTextureRegion(send?&gpu:&cpu,0,0,0,send?&cpu:&gpu,nullptr);
    }
    ComPtr<ID3D12Resource> pattern(UINT color){
        constexpr UINT bytes=atlasWidth*atlasHeight*4;
        auto tex=resource(atlasWidth,atlasHeight,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COPY_DEST);
        auto upload=resource(bytes,1,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
        UINT* p{}; HR(upload->Map(0,nullptr,reinterpret_cast<void**>(&p)));
        std::fill_n(p,bytes/4,0u);
        // A different impulse in each tile, no text or game imagery.
        constexpr int x[]={320,162,319,410},y[]={32,64+28,128+51,192+21};
        for(int j=0;j<4;++j) for(int dy=-3;dy<=3;++dy) for(int dx=-7;dx<=7;++dx)
            p[(y[j]+dy)*640+x[j]+dx]=color;
        upload->Unmap(0,nullptr);
        start();transfer(tex.Get(),upload.Get(),atlasWidth,atlasHeight,true);
        transition(tex.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        finish();return tex;
    }
    void open(const fs::path& dir){
        ComPtr<IDXGIFactory4> factory;ComPtr<IDXGIAdapter> warp;
        HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
        HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
        D3D12_COMMAND_QUEUE_DESC q{};HR(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
        HR(device->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&alloc)));
        HR(device->CreateCommandList(0,q.Type,alloc.Get(),nullptr,IID_PPV_ARGS(&list)));HR(list->Close());
        HR(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
        target=resource(width,width,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_RENDER_TARGET);
        read=resource(width*width*4,1,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_DESCRIPTOR_HEAP_DESC rt{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,1};
        HR(device->CreateDescriptorHeap(&rt,IID_PPV_ARGS(&rtvs)));
        rtv=rtvs->GetCPUDescriptorHandleForHeapStart();device->CreateRenderTargetView(target.Get(),nullptr,rtv);
        hud=resource(1920,1080,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_RENDER_TARGET);
        other=resource(1920,1080,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_RENDER_TARGET);
        red=pattern(0xff0000ff); green=pattern(0xff00ff00);
        auto path=dir/L"screen.bin";
        makeScreen(path);
        CHECK(cabin.open(device.Get(),width,width,format,path.wstring(),(dir/L"no-glove").c_str()));
        CHECK(!cabin.hasGloves() && !cabin.hasPilot());
        CHECK(fs::remove(path));
        pair.panel.orientation.w=1;
    }
    void next(){
        pair.time+=10000000;
        cabin.track(hands,pair,true);
    }
    PanelReplay sample(ID3D12Resource* tex){
        // These constants satisfy the pinned simulator contract, not a capture.
        return {pair.time,5950,308430143661ULL,12,hud.Get(),tex,PanelReplay::required};
    }
    Image draw(int side,ID3D12Resource* flat,bool offset=false){
        Eye eye{};eye.l=eye.d=-1; eye.r=eye.u=1;
        eye.cabin.position.x=(side?1.f:-1.f)*.025f;
        if(offset){
            eye.cabin.position.x+=.15f;eye.cabin.position.y=.1f;
            eye.l+=.05f;eye.r+=.05f;eye.d+=.025f;eye.u+=.025f;
        }
        ervr::BlitParams bp{};cabin.bind(bp,eye,flat,side);
        CHECK(bp.overlay && !cabin.hasInstruments(flat));
        start();
        D3D12_VIEWPORT vp{0,0,float(width),float(width),0,1};D3D12_RECT sc{0,0,width,width};
        list->RSSetViewports(1,&vp);list->RSSetScissorRects(1,&sc);
        constexpr float clear[4]{};list->ClearRenderTargetView(rtv,clear,0,nullptr);
        bp.overlay(bp.context,list.Get(),rtv,int(serial%3));
        transition(target.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
        transfer(target.Get(),read.Get(),width,width,false);
        transition(target.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
        finish();
        UINT* p{};HR(read->Map(0,nullptr,reinterpret_cast<void**>(&p)));
        Image result(p,p+width*width);read->Unmap(0,nullptr);
        return result;
    }
};

static void checkSpots(const Image& frame,int side,bool offset,bool green){
    // Centers from the four existing panel mappings on our synthetic quad.
    constexpr int u[]={173,105,160,191},v[]={169,74,103,67};
    for(int j=0;j<4;++j){
        int x=u[j]+(side?-8:8)-(offset?56:0);        // the way of the eye (draw) over half a metre, 160 px to 45 degrees
        int y=v[j]+(offset?36:0);
        unsigned matches=0;
        for(int dy=-2;dy<=2;++dy) for(int dx=-2;dx<=2;++dx){
            auto p=frame[(y+dy)*width+x+dx];
            auto a=green?((p>>8)&255):(p&255);
            auto b=green?(p&255):((p>>8)&255);
            matches+=a>130 && b<60;
        }
        if(matches<3)std::fprintf(stderr,"spot %d side %d offset %d green %d @%d,%d pixel %08x\n",
                                 j,side,int(offset),int(green),x,y,frame[y*width+x]);
        CHECK(matches>=3);
    }
}
static void exercise(Run& r){
    auto flat=r.hud.Get();
    r.next();
    auto emptyL=r.draw(0,flat),emptyR=r.draw(1,flat);
    CHECK(!r.cabin.setPanelReplay(r.sample(r.red.Get())));
    r.next();
    auto a=r.sample(r.red.Get());
    auto reject=[&](PanelReplay bad){CHECK(!r.cabin.setPanelReplay(bad));};
    auto bad=a;bad.time--;reject(bad);
    bad=a;bad.frame++;reject(bad);
    bad=a;bad.qpc++;reject(bad);
    bad=a;bad.list++;reject(bad);
    bad=a;bad.flat=nullptr;reject(bad);
    bad=a;bad.atlas=nullptr;reject(bad);
    bad=a;bad.atlas=flat;reject(bad);
    bad=a;bad.flat=r.red.Get();reject(bad);
    for(UINT i=1;i<=16;i*=2){bad=a;bad.proof^=i;reject(bad);}
    r.cabin.damage=2;reject(a);r.cabin.damage=0;
    r.cabin.cinema=true;reject(a);r.cabin.cinema=false;
    r.cabin.referenceObjective=true;reject(a);r.cabin.referenceObjective=false;
    CHECK(r.cabin.setPanelReplay(a));reject(a);
    auto redL=r.draw(0,flat),redR=r.draw(1,flat);
    checkSpots(redL,0,false,false);checkSpots(redR,1,false,false);
    r.next();
    CHECK(r.cabin.setPanelReplay(r.sample(r.green.Get())));
    checkSpots(r.draw(0,flat,true),0,true,true);
    checkSpots(r.draw(1,flat,true),1,true,true);
    // Missing input after the asymmetric projection must reproduce exactly
    // the initial inactive frame, with no previous atlas or stale view[3].
    r.next();reject(a);
    CHECK(r.draw(0,flat)==emptyL);
    reject(r.sample(r.green.Get())); // Too late for the right eye.
    CHECK(r.draw(1,flat)==emptyR);
    r.next();
    CHECK(r.cabin.setPanelReplay(r.sample(r.green.Get())));
    CHECK(r.draw(0,r.other.Get())==emptyL && r.draw(1,flat)==emptyR);
    r.next();
    CHECK(r.cabin.setPanelReplay(r.sample(r.red.Get())));
    CHECK(r.draw(0,flat)==redL && r.draw(1,flat)==redR);
    // Isolate only the first eye, then advance before drawing its mate.
    r.next();
    CHECK(r.cabin.setPanelReplay(r.sample(r.green.Get())));
    checkSpots(r.draw(0,flat,true),0,true,true);
    r.next();
    CHECK(r.draw(1,flat)==emptyR && r.draw(0,flat)==emptyL);
    r.next();
    CHECK(r.cabin.setPanelReplay(r.sample(r.red.Get())));
    CHECK(r.draw(1,flat)==redR && r.draw(0,flat)==redL);
    // An isolated layout draw uses different projection constants. The next
    // stereo frame must restore both the perspective camera and the new SRV.
    r.next();
    r.cabin.layout=r.cabin.parallelView=r.cabin.omitSeat=true;
    CHECK(r.cabin.setPanelReplay(r.sample(r.green.Get())));
    auto isolated=r.draw(0,flat,true);
    CHECK(isolated!=emptyL && isolated!=redL);
    r.cabin.layout=r.cabin.parallelView=r.cabin.omitSeat=false;
    r.next();
    CHECK(r.cabin.setPanelReplay(r.sample(r.red.Get())));
    CHECK(r.draw(0,flat)==redL && r.draw(1,flat)==redR);
    // A recenter can cancel submitted input before either eye is drawn.
    r.next();
    CHECK(r.cabin.setPanelReplay(r.sample(r.green.Get())));
    r.cabin.clearInput();
    reject(r.sample(r.red.Get()));
    CHECK(r.draw(0,flat)==emptyL && r.draw(1,flat)==emptyR);
    PanelLayersTest slots;
    for(unsigned s=0;s<3;++s){
        slots.begin(r.pair.time);
        CHECK(slots.submit(r.device.Get(),r.sample(r.green.Get())));
        CHECK(slots.bind(flat,r.pair.time) && slots.retain(s)==r.green.Get());
        slots.begin(r.pair.time+1);CHECK(slots.retain(s)==nullptr);
    }
}
int wmain(int argc,wchar_t** argv){
    try{
        CHECK(argc==2);
        fs::path dir=argv[1];
        CHECK(!dir.empty() && !dir.is_absolute() && fs::create_directories(dir));
        Run run;run.open(dir);exercise(run);
        std::puts("PASS WARP: four tiles, invalid inputs, view and atlas reset, interrupted stereo, all three slots");
        return 0;
    }catch(const std::exception& e){
        std::fprintf(stderr,"%s\n",e.what());return 1;
    }
}
