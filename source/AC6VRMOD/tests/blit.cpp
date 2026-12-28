#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <iostream>
#include "xr.hpp"
#include "shader_cache.hpp"
bool testRuntime(const ervr::Dx12Frame& f,bool draw);
bool replayCockpit(ID3D12Device*,ID3D12CommandQueue*,const char*,bool,bool=false);
bool previewControls(ID3D12Device*,ID3D12CommandQueue*,bool,bool);
bool previewPilot(ID3D12Device*,ID3D12CommandQueue*);
bool previewIgnition(ID3D12Device*,ID3D12CommandQueue*);
bool previewFlight(ID3D12Device*,ID3D12CommandQueue*);
bool previewLayout(ID3D12Device*,ID3D12CommandQueue*);
bool previewMounts(ID3D12Device*,ID3D12CommandQueue*);
bool previewMeasured(ID3D12Device*,ID3D12CommandQueue*,const char*,const char*);

using Microsoft::WRL::ComPtr;
#define VERIFY(cond) do { if(!(cond)){std::cerr<<"blit check failed at "<<__LINE__<<" "<<#cond<<"\n";return 1;} } while(false)
#define HR(expr) VERIFY(SUCCEEDED(expr))

int main(int argc,char** argv){
    constexpr UINT side=256;
    constexpr auto format=DXGI_FORMAT_R8G8B8A8_UNORM;
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> warp;
    ComPtr<ID3D12Device> dev;
    HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
    HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&dev)));
    ComPtr<ID3D12CommandQueue> queue;
    D3D12_COMMAND_QUEUE_DESC q{};
    HR(dev->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
    if(argc==2 && !strcmp(argv[1],"--mount-preview"))
        return previewMounts(dev.Get(),queue.Get())?0:1;
    if(argc>1 && !strcmp(argv[1],"--measured-preview")){
        VERIFY(argc==4);
        return previewMeasured(dev.Get(),queue.Get(),argv[2],argv[3])?0:1;
    }
    if(argc==2 && !strcmp(argv[1],"--layout"))
        return previewLayout(dev.Get(),queue.Get())?0:1;
    if(argc==2 && !strcmp(argv[1],"--flight-preview")){
        if(!previewFlight(dev.Get(),queue.Get())) return 1;
        // Only with what the package brings (tools/integrate.ps1): every shader of the cabin was there. The cabin is closed by now.
        if(GetEnvironmentVariableW(L"AC6VR_SHADER_GIVEN",nullptr,0)){
            namespace sc=ac6::shadercache;
            std::cout<<"shaders: "<<sc::given<<" came with the MOD, "<<sc::compiled<<" translated here\n";
            VERIFY(!sc::compiled && !sc::read && sc::given);
        }
        return 0;
    }
    if(argc==2 && !strcmp(argv[1],"--ignition-preview"))
        return previewIgnition(dev.Get(),queue.Get())?0:1;
    if(argc==2 && !strcmp(argv[1],"--pilot-preview"))
        return previewPilot(dev.Get(),queue.Get())?0:1;
    if(argc==2 && !strcmp(argv[1],"--control-still"))
        return previewControls(dev.Get(),queue.Get(),true,true)?0:1;
    if(argc==2 && (!strcmp(argv[1],"--control-motion") || !strcmp(argv[1],"--control-candidate")))
        return previewControls(dev.Get(),queue.Get(),!strcmp(argv[1],"--control-candidate"),false)?0:1;
    if(argc==2 && !strcmp(argv[1],"--grip-preview"))
        return replayCockpit(dev.Get(),queue.Get(),"grips",true,true)?0:1;
    if(argc==3 && (!strcmp(argv[1],"--garage-replay") || !strcmp(argv[1],"--panel-preview")))
        return replayCockpit(dev.Get(),queue.Get(),argv[2],!strcmp(argv[1],"--panel-preview"))?0:1;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> cmd;
    HR(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator)));
    HR(dev->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,IID_PPV_ARGS(&cmd)));
    ComPtr<ID3D12Resource> src,dst,upload,readback;
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width=desc.Height=side;
    desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
    desc.Format=format;
    desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    HR(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&src)));
    HR(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&dst)));
    desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width=4*side*side;
    desc.Height=1;
    desc.Format=DXGI_FORMAT_UNKNOWN;
    desc.Flags=D3D12_RESOURCE_FLAG_NONE;
    desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    heap.Type=D3D12_HEAP_TYPE_UPLOAD;
    HR(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&upload)));
    heap.Type=D3D12_HEAP_TYPE_READBACK;
    HR(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&readback)));
    unsigned char* pixels=nullptr;
    HR(upload->Map(0,nullptr,reinterpret_cast<void**>(&pixels)));
    for(unsigned y=0;y<side;++y)for(unsigned x=0;x<side;++x){
        auto p=pixels+4*(y*side+x);
        p[0]=static_cast<unsigned char>(x);p[1]=static_cast<unsigned char>(y);p[2]=128;p[3]=255;
    }
    upload->Unmap(0,nullptr);
    D3D12_TEXTURE_COPY_LOCATION image{},buffer{};
    image.pResource=src.Get();
    image.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    buffer.pResource=upload.Get();
    buffer.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    buffer.PlacedFootprint.Footprint={format,side,side,1,side*4};
    cmd->CopyTextureRegion(&image,0,0,0,&buffer,nullptr);
    D3D12_RESOURCE_BARRIER br{};
    br.Transition={src.Get(),0,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PRESENT};
    cmd->ResourceBarrier(1,&br);
    HR(cmd->Close());
    ID3D12CommandList* lists[]={cmd.Get()};
    queue->ExecuteCommandLists(1,lists);

    ac6::Seat seat;
    XrView views[2]{};
    for(int i=0;i<2;++i){
        float angle=i?-.04363323f:.04363323f;
        views[i].pose={{0,std::sin(angle),0,std::cos(angle)},{i?.032f:-.032f,0,0}};
        views[i].fov={-.92f,.75f,.8f,-.85f};
    }
    auto pair=seat.locate(1,{},views,1);
    VERIFY(pair);
    ervr::Dx12Blitter blit;
    VERIFY(blit.Ensure(dev.Get()));
    ComPtr<ID3D12Fence> fence;
    HR(dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
    HANDLE done=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    VERIFY(done);
    ac6::Cockpit cabin;
    const bool draw=argc==2 && !strcmp(argv[1],"--cockpit");
    if(draw) VERIFY(cabin.open(dev.Get(),side,side,format,L"offline/addons/cockpit.ac6mesh"));
    ac6::PanelMask mask;
    mask.prepare(side,side);
    for(int pass=0;pass<(draw?5:3);++pass){
        int eye=pass%2;
        ervr::BlitParams params;
        params.dstFormat=format;
        params.eyeWarp=pair->eye[eye].warp.data();
        params.sharpen=pass==1;
        if(pass==2) mask.bind(params);
        if(pass>2) cabin.bind(params,pair->eye[eye]);
        VERIFY(blit.Copy(queue.Get(),src.Get(),D3D12_RESOURCE_STATE_PRESENT,dst.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,params));
        blit.WaitIdle();
        HR(allocator->Reset());
        HR(cmd->Reset(allocator.Get(),nullptr));
        br.Transition={dst.Get(),0,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE};
        cmd->ResourceBarrier(1,&br);
        image.pResource=dst.Get();
        buffer.pResource=readback.Get();
        cmd->CopyTextureRegion(&buffer,0,0,0,&image,nullptr);
        std::swap(br.Transition.StateBefore,br.Transition.StateAfter);
        cmd->ResourceBarrier(1,&br);
        HR(cmd->Close());
        queue->ExecuteCommandLists(1,lists);
        HR(queue->Signal(fence.Get(),pass+1));
        HR(fence->SetEventOnCompletion(pass+1,done));
        VERIFY(WaitForSingleObject(done,120000)==WAIT_OBJECT_0);
        HR(dev->GetDeviceRemovedReason());
        HR(readback->Map(0,nullptr,reinterpret_cast<void**>(&pixels)));
        if(pass==2){
            unsigned cleared=0;
            // This picture is square: the rows lie on the 16:9 stage in its middle (hud_stage.hpp), a pixel or two more all round.
            const auto stage=ac6::HudStage::of(side,side);
            const float sx=stage.width/1916,sy=stage.height/1080;
            for(int y=0;y<int(side);++y) for(int x=0;x<int(side);++x){
                bool blank=false,edge=false;
                for(auto r:ac6::PanelMask::source){
                    const float l=stage.left+r.left*sx,t=stage.top+r.top*sy,e=stage.left+r.right*sx,b=stage.top+r.bottom*sy;
                    blank|=x>=l && x+1<=e && y>=t && y+1<=b;
                    edge|=x+1>l-3 && x<e+3 && y+1>t-3 && y<b+3;
                }
                auto p=pixels+4*(y*side+x);
                if(blank) VERIFY(!(p[0]|p[1]|p[2]|p[3]));
                else if(!edge) VERIFY(p[3]==255);
                cleared+=blank;
            }
            VERIFY(cleared>800 && cleared<side*side/8);
            std::cout<<"LCD mask cleared "<<cleared<<" of "<<side*side<<" quad pixels\n";
        } else if(pass>2){
            auto out=fopen(eye?"build/cabin-R.ppm":"build/cabin-L.ppm","wb");
            VERIFY(out);
            fprintf(out,"P6\n256 256\n255\n");
            unsigned covered=0;
            for(unsigned n=0;n<side*side;++n){
                auto p=pixels+n*4;
                fwrite(p,1,3,out);
                covered+=abs(int(p[2])-128)>2;
            }
            fclose(out);
            std::cout<<"Cockpit coverage eye "<<eye<<": "<<covered*100.f/(side*side)<<"%\n";
            VERIFY(covered>side*side*.01 && covered<side*side*.95);
        } else for(int y=8;y<256;y+=16)for(int x=8;x<256;x+=16){
            auto p=pixels+4*(y*side+x);
            auto& e=pair->eye[eye];
            auto ray=ac6::rotate(views[eye].pose.orientation,
                {e.l+(e.r-e.l)*(x+.5f)/side,e.u+(e.d-e.u)*(y+.5f)/side,-1});
            float expectedX=127.5f-128*ray.x/(ray.z*pair->tanX);
            float expectedY=127.5f+128*ray.y/(ray.z*pair->tanY);
            VERIFY(std::abs(p[0]-expectedX)<1.0f && std::abs(p[1]-expectedY)<1.0f && p[3]==255);
        }
        readback->Unmap(0,nullptr);
    }
    CloseHandle(done);
    std::cout<<"D3D12 WARP stereo blit: 512 samples OK\n";
    VERIFY(testRuntime({dev.Get(),queue.Get(),src.Get(),side,side,format},draw));
    std::cout<<"OpenXR simulated session OK\n";
}
