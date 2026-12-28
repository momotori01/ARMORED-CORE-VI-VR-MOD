// Offscreen D3D12 WARP only. Uses the existing overlay path and the native black HUD plane.
#include "cockpit.hpp"
#include "log.h"
#include <dxgi1_4.h>
#include <filesystem>
#include <iostream>
#include <cstdarg>
namespace ervr {
void Log(LogLevel,const char* format,...){
    va_list args;va_start(args,format);vfprintf(stderr,format,args);va_end(args);fputc('\n',stderr);
}}
namespace fs=std::filesystem;
using namespace ac6;
using Microsoft::WRL::ComPtr;
#define TEST(x) do { if(!(x)){std::cerr<<"check failed at "<<__LINE__<<" "<<#x<<"\n";return false;} } while(false)
#define HR(x) TEST(SUCCEEDED(x))
static bool run(fs::path addons,fs::path packet,fs::path out){
    constexpr UINT w=1920,h=1080,n=1920;
    constexpr UINT bytes=w*h*4,eyeBytes=n*n*4;
    constexpr auto fmt=DXGI_FORMAT_R8G8B8A8_UNORM;
    std::ifstream in(packet,std::ios::binary);
    TEST(in && fs::file_size(packet)==104+bytes*2);
    uint32_t head[26]{};
    TEST(in.read((char*)head,sizeof(head)) && !memcmp(head,"AC6DSP01",8));
    TEST(head[2]==w && head[3]==h && head[4]==fmt && head[5] && head[7] && head[8]);
    std::cout<<"packet "<<packet<<" frame "<<head[5]<<"\n";
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> warp;
    ComPtr<ID3D12Device> device;
    HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
    HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
    auto d=device.Get();
    Cockpit cockpit;
    TEST(cockpit.open(d,n,n,fmt,addons/L"cockpit.ac6mesh",(addons/L"glove.ac6mesh").c_str()));
    TEST(cockpit.hasGloves() && cockpit.hasPilot() && cockpit.textured());
    cockpit.showPilot=true;
    ComPtr<ID3D12CommandQueue> queue;
    D3D12_COMMAND_QUEUE_DESC q{};
    HR(d->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
    ComPtr<ID3D12Resource> target,read,upload,hud;
    auto make=[&](auto& ptr,D3D12_HEAP_TYPE type,UINT x,UINT y,D3D12_RESOURCE_STATES state){
        D3D12_HEAP_PROPERTIES heap{type};
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension=y==1?D3D12_RESOURCE_DIMENSION_BUFFER:D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width=x;desc.Height=y;
        desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
        if(y==1)desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        else{desc.Format=fmt;desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;}
        return d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,state,nullptr,IID_PPV_ARGS(&ptr));
    };
    HR(make(target,D3D12_HEAP_TYPE_DEFAULT,n,n,D3D12_RESOURCE_STATE_RENDER_TARGET));
    HR(make(hud,D3D12_HEAP_TYPE_DEFAULT,w,h,D3D12_RESOURCE_STATE_COPY_DEST));
    HR(make(upload,D3D12_HEAP_TYPE_UPLOAD,bytes,1,D3D12_RESOURCE_STATE_GENERIC_READ));
    HR(make(read,D3D12_HEAP_TYPE_READBACK,eyeBytes,1,D3D12_RESOURCE_STATE_COPY_DEST));
    ComPtr<ID3D12Resource> observed;
    HR(make(observed,D3D12_HEAP_TYPE_READBACK,bytes,1,D3D12_RESOURCE_STATE_COPY_DEST));
    char* data{};
    HR(upload->Map(0,nullptr,(void**)&data));
    uint64_t qpc=0;memcpy(&qpc,head+9,8);
    std::ifstream lab(out/"input.bin",std::ios::binary);
    uint32_t stamp[5]{};
    TEST(lab.read((char*)stamp,sizeof(stamp)));
    TEST(stamp[0]==0x33334a43 && stamp[1]==head[5] && !memcmp(stamp+2,&qpc,8));
    TEST(stamp[4]==0 || stamp[4]==1);
    if(stamp[4]){TEST(lab.read(data,bytes));}
    else{TEST(in.read(data,bytes));}
    ComPtr<ID3D12Resource> atlas,stage;
    constexpr UINT layerBytes=640*256*4;
    HR(make(atlas,D3D12_HEAP_TYPE_DEFAULT,640,256,D3D12_RESOURCE_STATE_COPY_DEST));
    HR(make(stage,D3D12_HEAP_TYPE_UPLOAD,layerBytes,1,D3D12_RESOURCE_STATE_GENERIC_READ));
    void* memory{};HR(stage->Map(0,nullptr,&memory));
    TEST(lab.read(static_cast<char*>(memory),layerBytes) && lab.peek()==EOF);
    stage->Unmap(0,nullptr);
    upload->Unmap(0,nullptr);
    ComPtr<ID3D12DescriptorHeap> rtvs;
    D3D12_DESCRIPTOR_HEAP_DESC rt{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,1};
    HR(d->CreateDescriptorHeap(&rt,IID_PPV_ARGS(&rtvs)));
    auto handle=rtvs->GetCPUDescriptorHandleForHeapStart();
    d->CreateRenderTargetView(target.Get(),nullptr,handle);
    fs::create_directories(out);
    std::ofstream poses(out/"poses.tsv");
    poses<<"name\tframe\tn\ttan\tpitch\tx\ty\tz\n";
    Pair pair{};
    pair.panel.orientation.w=1;
    HandInput hands[2]{};
    for(int i=0;i<2;i++){
        auto v=minus(grips[i],eyePoint);
        hands[i].tracked=hands[i].oriented=true;
        hands[i].position={v.x,v.y,2-v.z};
    }
    int frame=0;
    struct Shot{const char* name;float pitch,tangent;};
    for(auto shot:{Shot{"down",27,1},Shot{"detail",27,.405f}}){
        float a=shot.pitch*.01745329252f;
        for(int side=0;side<2;++side){
            Eye& eye=pair.eye[side];
            eye.cabin={{1,0,0},{0,cosf(a),sinf(a)},{0,-sinf(a),cosf(a)},{side?.032f:-.032f,0,0}};
            eye.l=eye.d=-shot.tangent;eye.r=eye.u=shot.tangent;
        }
        if(!frame){
            pair.time=10000000;
            cockpit.track(hands,pair,true);
            hands[0].pressure=hands[1].pressure=1;
        }
        pair.time+=10000000;
        cockpit.track(hands,pair,true);
        TEST(cockpit.levers.side[0].latched && cockpit.levers.side[1].latched);
        PanelReplay sample{pair.time,head[5],qpc,12,hud.Get(),atlas.Get(),PanelReplay::required};
        auto bad=sample;bad.time++;TEST(!cockpit.setPanelReplay(bad));
        bad=sample;bad.frame++;TEST(!cockpit.setPanelReplay(bad));
        bad=sample;bad.qpc++;TEST(!cockpit.setPanelReplay(bad));
        bad=sample;bad.list++;TEST(!cockpit.setPanelReplay(bad));
        bad=sample;bad.atlas=hud.Get();TEST(!cockpit.setPanelReplay(bad));
        bad=sample;bad.flat=nullptr;TEST(!cockpit.setPanelReplay(bad));
        for(UINT bit=1;bit<=PanelReplay::required;bit*=2){
            bad=sample;bad.proof^=bit; TEST(!cockpit.setPanelReplay(bad));
        }
        cockpit.damage=2;TEST(!cockpit.setPanelReplay(sample));cockpit.damage=0;
        cockpit.cinema=true;TEST(!cockpit.setPanelReplay(sample));cockpit.cinema=false;
        cockpit.referenceObjective=true;TEST(!cockpit.setPanelReplay(sample));cockpit.referenceObjective=false;
        if(out.filename()!="unverified"){
            TEST(cockpit.setPanelReplay(sample));
            TEST(!cockpit.setPanelReplay(sample));
        }
        for(int side=0;side<2;++side,++frame){
            Eye& eye=pair.eye[side];
            ComPtr<ID3D12CommandAllocator> alloc;
            ComPtr<ID3D12GraphicsCommandList> list;
            HR(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&alloc)));
            HR(d->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,alloc.Get(),nullptr,IID_PPV_ARGS(&list)));
            auto transition=[&](ID3D12Resource* tex,D3D12_RESOURCE_STATES before,D3D12_RESOURCE_STATES after){
                D3D12_RESOURCE_BARRIER bar{};
                bar.Transition={tex,0,before,after};list->ResourceBarrier(1,&bar);
            };
            auto transfer=[&](ID3D12Resource* tex,ID3D12Resource* buf,UINT x,UINT y,bool send){
                D3D12_TEXTURE_COPY_LOCATION gpu{},cpu{};
                gpu.pResource=tex;cpu.pResource=buf;
                cpu.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                cpu.PlacedFootprint={0,{fmt,x,y,1,x*4}};
                list->CopyTextureRegion(send?&gpu:&cpu,0,0,0,send?&cpu:&gpu,nullptr);
            };
            if(!frame){
                transfer(hud.Get(),upload.Get(),w,h,true);
                transfer(atlas.Get(),stage.Get(),640,256,true);
                transition(atlas.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
                transition(hud.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_RENDER_TARGET);
            }
            D3D12_VIEWPORT vp{0,0,n,n,0,1};D3D12_RECT sc{0,0,n,n};
            list->RSSetViewports(1,&vp);list->RSSetScissorRects(1,&sc);
            float clear[4]{.10f,.11f,.12f,1.f};
            list->ClearRenderTargetView(handle,clear,0,nullptr);
            ervr::BlitParams bp{};
            cockpit.bind(bp,eye,hud.Get(),side);
            TEST(bp.overlay && !cockpit.hasInstruments(hud.Get()));
            TEST(!cockpit.setPanelReplay(sample));
            bp.overlay(bp.context,list.Get(),handle,frame%3);
            transition(target.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
            transfer(target.Get(),read.Get(),n,n,false);
            transition(target.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
            // Lab only. Verify every HUD byte after each eye; the actual
            // simulator integration does not perform any readback.
            transition(hud.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
            transfer(hud.Get(),observed.Get(),w,h,false);
            transition(hud.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
            HR(list->Close());
            ID3D12CommandList* commands[]={list.Get()};
            queue->ExecuteCommandLists(1,commands);
            ComPtr<ID3D12Fence> fence;
            HR(d->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
            HR(queue->Signal(fence.Get(),1));
            HR(fence->SetEventOnCompletion(1,nullptr));
            HR(d->GetDeviceRemovedReason());
            std::string name=std::string(shot.name)+(side?"-R":"-L");
            Vec pos=plus(eye.cabin.position,eyePoint);
            poses<<name<<"\t"<<head[5]<<"\t"<<n<<"\t"<<shot.tangent<<"\t"<<shot.pitch
                 <<"\t"<<pos.x<<"\t"<<pos.y<<"\t"<<pos.z<<"\n";
            char* before{}; char* after{};
            HR(upload->Map(0,nullptr,(void**)&before));
            HR(observed->Map(0,nullptr,(void**)&after));
            TEST(!memcmp(before,after,bytes));
            observed->Unmap(0,nullptr);upload->Unmap(0,nullptr);
            HR(read->Map(0,nullptr,(void**)&data));
            std::ofstream raw(out/(name+".rgba"),std::ios::binary);
            TEST(raw.write(data,eyeBytes));
            read->Unmap(0,nullptr);
            std::cout<<name<<" ok\n";
        }
    }
    return bool(poses);
}
int wmain(int argc,wchar_t** argv){return argc==4 && run(argv[1],argv[2],argv[3])?0:1;}
