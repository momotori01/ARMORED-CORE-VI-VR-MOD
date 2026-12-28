// Hardware-free transport checks. Raw optical recording only, no gameplay
// coordinates or AP fixtures. Clear planes deliberately contain no HUD.
#include "ac_test_display.hpp"
#include "seat_hud_window.hpp"
#include <dxgi1_4.h>
#include <iostream>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <cstdarg>
using namespace ac6;
using namespace ac6::actest;
using Microsoft::WRL::ComPtr;
namespace fs=std::filesystem;
#define CHECK(x) do{if(!(x)){std::cerr<<"FAIL "<<__LINE__<<" "<<#x<<"\n";std::exit(2);}}while(false)
#define HR(x) CHECK(SUCCEEDED(x))
namespace ervr {
Config& Cfg(){static Config cfg;return cfg;}
void Log(LogLevel,const char* fmt,...){va_list v;va_start(v,fmt);vprintf(fmt,v);va_end(v);puts("");}
int registered=0,redirect=0,mirrors=0,takes=0;
HudFrame source{};
void HudRegisterEvents(){++registered;}
void HudSetEnabledOverride(int x){redirect=x;}
void HudOnPresent(void*){}
void HudMirrorPanel(const Dx12Frame&){++mirrors;}
bool HudTakeFrame(HudFrame& out){++takes;out=source;return redirect && out.valid;}
}
// Model a proxy returning its own IUnknown but forwarding object metadata.
// Keep the test object on the stack, and count QI references to catch leaks.
struct OwnerProxy final:ID3D12Object {
    ID3D12Object* target;
    ULONG refs=1;
    GUID queried{};
    explicit OwnerProxy(ID3D12Object* object):target(object){}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** p) override{
        if(!p) return E_POINTER;
        *p=nullptr;
        if(id!=__uuidof(IUnknown) && id!=__uuidof(ID3D12Object)) return E_NOINTERFACE;
        *p=static_cast<ID3D12Object*>(this);AddRef();return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override{return ++refs;}
    ULONG STDMETHODCALLTYPE Release() override{return --refs;}
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID id,UINT* n,void* v) override{
        queried=id;return target->GetPrivateData(id,n,v);
    }
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID,UINT,const void*) override{return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID,const IUnknown*) override{return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE SetName(LPCWSTR) override{return E_NOTIMPL;}
};
void verifyOwnership(ID3D12Device* device,ID3D12CommandQueue* queue){
    OwnerProxy same(device),other(queue); // queue has separate private storage
    HR(Readback::sameDevice(device,&same));
    CHECK(same.queried!=GUID_NULL && same.refs==1);
    UINT size=0;
    CHECK(device->GetPrivateData(same.queried,&size,nullptr)==DXGI_ERROR_NOT_FOUND);
    CHECK(FAILED(Readback::sameDevice(device,&other)) && other.refs==1);
    CHECK(device->GetPrivateData(same.queried,&size,nullptr)==DXGI_ERROR_NOT_FOUND);
    const UINT sentinel=731;
    HR(device->SetPrivateData(same.queried,sizeof(sentinel),&sentinel));
    CHECK(FAILED(Readback::sameDevice(device,&same)));
    UINT read=0;size=sizeof(read);
    HR(device->GetPrivateData(same.queried,&size,&read));
    CHECK(read==sentinel);
    HR(device->SetPrivateData(same.queried,0,nullptr));
    std::cout<<"PASS proxy identity, foreign storage refused, tag cleanup and collision protection\n";
}
Observed recorded(const wchar_t* csv){
    std::ifstream in{fs::path(csv)};
    std::string s;
    while(std::getline(in,s) && s.starts_with("#")){}
    std::replace(s.begin(),s.end(),',',' ');
    std::istringstream row(s);
    float a[20]{};
    for(float& v:a) CHECK(row>>v);
    CHECK(a[8] && a[9]);
    auto q=[](int i,float degrees){
        float t=degrees*3.14159265f/360;
        return Rot{i==0?sin(t):0.f,i==1?sin(t):0.f,i==2?sin(t):0.f,cos(t)};
    };
    auto axis=[&](Vec p){return rotate(q(1,a[4]),rotate(q(0,a[5]),rotate(q(2,a[6]),p)));};
    Observed o{};
    o.base={axis({1,0,0}),axis({0,1,0}),axis({0,0,1}),{a[1],a[2],a[3]}};
    o.fov=a[14]-a[15];o.reads=o.writes=1;
    CHECK(measured(o));
    return o;
}
int wmain(int argc,wchar_t** argv){
    CHECK(argc==3 || argc==4);
    const bool native=argc==4;
    const bool typeless=native && std::wstring(argv[3])==L"--typeless";
    CHECK(!native || typeless || std::wstring(argv[3])==L"--observed");
    auto obs=recorded(argv[2]);
    CHECK(!measured({}));
    auto bad=obs;bad.writes=2;CHECK(!measured(bad));
    bad=obs;bad.base.position.x=NAN;CHECK(!measured(bad));
    bad=obs;bad.fov=NAN;CHECK(!measured(bad));
    bad=obs;bad.drawn=Pair{};CHECK(!measured(bad));
    std::cout<<"PASS one real head recording (transport only), rejected missing, ambiguous, nonfinite and XR cases\n";
    auto dir=(fs::absolute(argv[1])/(L"ac-test-20261221-195728-"+std::to_wstring(GetCurrentProcessId()))).wstring()+L"\\";
    fs::create_directories(dir);
    CHECK(dedicated(dir) && !dedicated(dir+L"core-123\\"));
    DisplayProbe test;
    std::atomic<bool> active{false};
    test.setup(false);
    test.tick(dir,true,true,nullptr,{},obs,0,0,active);
    CHECK(!ervr::registered && !ervr::takes);
    test.setup(true);
    test.tick(dir,false,true,nullptr,{},obs,0,0,active);
    CHECK(!ervr::redirect && !ervr::takes);
    auto stop=dir+L"inspect.stop";
    {std::ofstream marker(stop.c_str());}
    DisplayProbe cancelled;
    cancelled.setup(true);
    cancelled.tick(dir,true,true,nullptr,{},obs,0,0,active);
    CHECK(!ervr::redirect && !ervr::takes && cancelled.phase==DisplayProbe::Phase::done);
    CHECK(MoveFileW(stop.c_str(),(stop+L".checked").c_str()));
    std::cout<<"PASS no opt-in, no start, stop priority, non-session folder\n";
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> warp;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
    HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
    D3D12_COMMAND_QUEUE_DESC desc{};
    HR(device->CreateCommandQueue(&desc,IID_PPV_ARGS(&queue)));
    verifyOwnership(device.Get(),queue.Get());
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    HR(device->CreateCommandAllocator(desc.Type,IID_PPV_ARGS(&allocator)));
    HR(device->CreateCommandList(0,desc.Type,allocator.Get(),nullptr,IID_PPV_ARGS(&list)));
    ComPtr<ID3D12DescriptorHeap> views;
    D3D12_DESCRIPTOR_HEAP_DESC vd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,2};
    HR(device->CreateDescriptorHeap(&vd,IID_PPV_ARGS(&views)));
    auto handle=views->GetCPUDescriptorHandleForHeapStart();
    const unsigned width=native?1920:1919,height=native?1080:1079;
    constexpr auto format=DXGI_FORMAT_R8G8B8A8_UNORM;
    ComPtr<ID3D12Resource> src[2];
    for(int i=0;i<2;++i){
        D3D12_RESOURCE_DESC a{};
        a.Width=width;a.Height=height;a.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        a.Format=typeless?DXGI_FORMAT_R8G8B8A8_TYPELESS:format;a.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        a.DepthOrArraySize=a.MipLevels=a.SampleDesc.Count=1;
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        HR(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&a,D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&src[i])));
        D3D12_RENDER_TARGET_VIEW_DESC rtv{};
        rtv.Format=format;rtv.ViewDimension=D3D12_RTV_DIMENSION_TEXTURE2D;
        device->CreateRenderTargetView(src[i].Get(),&rtv,handle);
        float color[]={float(i),float(i),float(i),float(i)};
        list->ClearRenderTargetView(handle,color,0,nullptr);
        handle.ptr+=device->GetDescriptorHandleIncrementSize(vd.Type);
    }
    HR(list->Close());ID3D12CommandList* job[]={list.Get()};queue->ExecuteCommandLists(1,job);
    ervr::Dx12Frame f{device.Get(),queue.Get(),nullptr,width,height,DXGI_FORMAT_R10G10B10A2_UNORM};
    ervr::source={true,src[0].Get(),src[1].Get(),format,width,height};
    auto reject=[](ervr::Dx12Frame frame,ervr::HudFrame h,const char* stage){
        Readback readback;
        CHECK(!readback.begin(frame,h) && !readback.fence && !readback.buffer);
        CHECK(readback.failure && std::string(readback.failure)==stage);
    };
    auto h=ervr::source;h.texOverWhite=h.tex;reject(f,h,"aliased-plane");
    auto back=f;back.backBuffer=h.tex;reject(back,ervr::source,"aliased-plane");
    h=ervr::source;h.texOverWhite=nullptr;reject(f,h,"missing-plane");
    h=ervr::source;h.format=DXGI_FORMAT_R16G16B16A16_FLOAT;reject(f,h,"hud-format");
    h.format=DXGI_FORMAT_B8G8R8A8_UNORM;reject(f,h,"resource-format");
    h=ervr::source;--h.width;reject(f,h,"dimensions");
    auto wrong=f;--wrong.width;reject(wrong,h,"resource-desc");
    wrong=f;wrong.queue=nullptr;reject(wrong,ervr::source,"direct-queue");
    CHECK(Readback::compatible(DXGI_FORMAT_B8G8R8A8_TYPELESS,DXGI_FORMAT_B8G8R8A8_UNORM_SRGB));
    CHECK(Readback::compatible(DXGI_FORMAT_R10G10B10A2_TYPELESS,DXGI_FORMAT_R10G10B10A2_UNORM));
    CHECK(!Readback::compatible(DXGI_FORMAT_R8G8B8A8_UNORM,DXGI_FORMAT_R8G8B8A8_UNORM_SRGB));
    std::cout<<"PASS eight pre-submit rejections and DXGI format family checks\n";
    using Gate=SeatHudWindow;
    using Step=Gate::Action;
    CHECK(Gate::parse(L"6000",4)==6000 && !Gate::parse(L"-100",4) &&
          !Gate::parse(L"3999",4) && !Gate::parse(L"8900",4) && !Gate::parse(L"60000",5));
    for(int fault=0;fault<9;++fault){
        Gate gate(6000);
        CHECK(gate.step(10206,100,5969,true,false)==Step::wait);
        CHECK(gate.step(10207,200,6000,true,true)==Step::arm && gate.armed());
        auto action=gate.step(fault==1?10209:fault==8?10207:10208,fault==2?200:300,
              fault==3?6101:fault==4?5999:fault==5?9000:6015,fault!=6,fault!=7);
        CHECK(action==(fault?Step::reject:Step::sample));
        CHECK(gate.step(10209,400,6047,true,true)==(fault?Step::reject:Step::drain));
    }
    Gate early(4000),late(6000),disabled;
    CHECK(early.step(100,10,4000,true,false)==Step::wait);
    CHECK(early.step(101,11,4015,true,true)==Step::arm);
    CHECK(late.step(200,22,6101,true,true)==Step::reject);
    CHECK(disabled.step(200,22,6000,true,true)==Step::wait);
    std::cout<<"PASS seat slot opt-in, one shot, stale/late/lost seat, no retry\n";
    if(native){
        DisplayProbe first;
        first.enabled=true;first.purpose=DisplayProbe::Purpose::qualifySeat;
        ervr::source.valid=false;
        for(unsigned i=1;i<=60;++i)first.tick(dir,true,true,nullptr,f,obs,i,i,active);
        CHECK(ervr::redirect && first.phase==DisplayProbe::Phase::seek && first.hudHits==0);
        ervr::source.valid=true;
        first.tick(dir,true,true,nullptr,f,obs,61,61,active);
        CHECK(!ervr::redirect && first.phase==DisplayProbe::Phase::done && first.hudHits==1);
        CHECK(first.header.coreFrame==61 && !first.gpu.fence && !first.gpu.buffer && !first.gpu.src[0]);
        CHECK(!fs::exists(dir+L"display.ac6hud") && !fs::exists(dir+L"display.partial"));
        CHECK(ervr::mirrors==1 && !active.load());
        for(int scenario=0;scenario<3;++scenario){
            DisplayProbe seat;
            seat.enabled=true;seat.purpose=DisplayProbe::Purpose::seatSample;
            seat.phase=DisplayProbe::Phase::seek;
            seat.dir=dir;seat.started=GetTickCount64();seat.presents=seat.tries=60;
            ervr::redirect=1;ervr::source.valid=scenario!=1;
            seat.tick(dir,true,scenario!=0,nullptr,f,obs,245,12345,active);
            CHECK(!ervr::redirect && !active.load());
            if(scenario==2){
                CHECK(seat.phase==DisplayProbe::Phase::copy && seat.gpu.fence);
                CHECK(seat.header.coreFrame==245 && seat.header.present==61 && seat.header.qpc==12345);
                for(unsigned i=0;i<2000 && seat.phase==DisplayProbe::Phase::copy;++i){
                    Sleep(1);seat.tick(dir,true,true,nullptr,f,{},246+i,12346+i,active);
                }
                CHECK(seat.phase==DisplayProbe::Phase::done && fs::exists(dir+L"display.ac6hud"));
                CHECK(MoveFileW((dir+L"display.ac6hud").c_str(),(dir+L"seat.transport").c_str()));
            }else{
                CHECK(seat.phase==DisplayProbe::Phase::done && !seat.gpu.fence && !seat.header.coreFrame);
                CHECK(!fs::exists(dir+L"display.ac6hud"));
            }
        }
        CHECK(ervr::mirrors==3); // qualification, cancelled but mirrored, successful sample
        ervr::mirrors=ervr::takes=0;
        std::cout<<"PASS WARP qualification only, cancellation mirrored, missing pair, one late dual save\n";
    }
    unsigned frame=0;
    auto tick=[&](Observed sample){
        LARGE_INTEGER t{};QueryPerformanceCounter(&t);
        test.tick(dir,true,true,nullptr,f,sample,++frame,t.QuadPart,active);
        CHECK(!active.load());
    };
    tick(obs);CHECK(ervr::redirect && !ervr::takes);
    tick({});CHECK(ervr::redirect && ervr::mirrors==1 && !test.gpu.fence);
    tick(obs);CHECK(!ervr::redirect && ervr::mirrors==2 && test.gpu.fence);
    for(unsigned n=0;n<2000 && test.phase!=DisplayProbe::Phase::done;++n){Sleep(1);tick({});}
    tick(obs);
    CHECK(test.phase==DisplayProbe::Phase::done && ervr::takes==2);
    CHECK(MoveFileExW((dir+L"display.ac6hud").c_str(),(fs::path(argv[1])/L"empty.transport").c_str(),
                      MOVEFILE_REPLACE_EXISTING));
    HR(device->GetDeviceRemovedReason());
    std::cout<<"PASS WARP dual readback "<<width<<"x"<<height<<" typeless="<<typeless
             <<", delayed camera match, single commit, no second capture\n";
}
