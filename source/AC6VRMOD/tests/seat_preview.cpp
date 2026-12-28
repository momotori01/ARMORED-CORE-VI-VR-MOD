// Standalone XR fitting room. No AC6, overlay loader, virtual pad or desktop input.
#include "xr.hpp"
#include "seat_fixture.hpp"
#include "log.h"
#include <dxgi1_4.h>
#include <filesystem>
#include <string_view>

namespace fs=std::filesystem;
using Microsoft::WRL::ComPtr;
using namespace ac6;

static int run(bool check,unsigned model){
    std::optional<CoreFit> selected;
    if(model){
        std::ifstream profiles("build/stock-mounts.txt");
        if(!profiles) return 13;
        while((profiles>>std::ws) && !profiles.eof()){
            auto m=CoreFit::read(profiles);
            if(!m || !m->cover().valid()) return 13;
            if(m->id==model){
                if(selected) return 13;
                selected=m;
            }
        }
        if(!selected) return 13;
        LOGI("Fitting profile %u, estimated joints",model);
    }
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> adapter;
    if(check && (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) ||
                 FAILED(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter))))) return 2;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    D3D12_COMMAND_QUEUE_DESC desc{};
    desc.Type=D3D12_COMMAND_LIST_TYPE_DIRECT;
    if(FAILED(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device))) ||
       FAILED(device->CreateCommandQueue(&desc,IID_PPV_ARGS(&queue)))) return 3;
    SeatFixture sample;
    if(!sample.create(device.Get(),queue.Get(),L"build/UI.dds")) return 4;
    constexpr auto fmt=DXGI_FORMAT_R8G8B8A8_UNORM;
    constexpr auto cabin=L"offline/addons/cockpit.ac6mesh";
    ervr::Dx12Frame f{device.Get(),queue.Get(),sample.world.Get(),256,256,fmt};
    Seat seat;
    auto locate=[&](XrTime time,const XrView (&views)[2])->std::optional<Pair>{
        Camera base{};
        if(selected){
            auto pose=BodySample::bindPose(time,model,{},*selected,1);
            if(!pose) return {};
            auto mounted=pose->locate(time,1);
            if(!mounted) return {};
            base=*mounted;
        }
        auto pair=seat.locate(time,base,views,1);
        if(pair && selected) pair->lining=selected->cover();
        return pair;
    };
    if(check){
        // Offline WARP path exercises both uploads and projection without creating
        // an OpenXR instance. Never start a runtime in a headless build.
        Cockpit shell;
        ervr::Dx12Blitter blit;
        if(!shell.open(f.device,512,512,fmt,cabin) || !shell.hasGloves() ||
           !shell.hasPilot() || !shell.textured() || !blit.Ensure(f.device)) return 5;
        XrView views[2]{};
        for(int i=0;i<2;++i){
            views[i].pose={{-.24740396f,0,0,.96891242f},{i?.032f:-.032f,0,0}};
            views[i].fov={-.8f,.8f,.8f,-.8f};
        }
        auto pair=locate(1,views);
        if(!pair) return 6;
        HandInput hands[2]{};
        shell.showPilot=true;
        shell.track(hands,*pair,true);
        auto output=sample.world->GetDesc();
        output.Width=output.Height=512;
        output.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        ComPtr<ID3D12Resource> dst;
        if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&output,
                   D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&dst)))) return 7;
        bool both=true;
        for(auto& eye:pair->eye){
            ervr::BlitParams bp;
            bp.dstFormat=fmt;
            bp.eyeWarp=eye.warp.data();
            shell.bind(bp,eye,sample.hud.Get());
            both&=shell.hasInstruments(sample.hud.Get()) &&
                blit.Copy(f.queue,f.backBuffer,D3D12_RESOURCE_STATE_PRESENT,dst.Get(),
                          D3D12_RESOURCE_STATE_RENDER_TARGET,bp);
        }
        // The blitter waits 2 s at most. The first picture on the CPU can take longer: nothing may be freed before it is drawn.
        ComPtr<ID3D12Fence> drawn;
        if(FAILED(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&drawn))) || FAILED(queue->Signal(drawn.Get(),1))) return 14;
        for(int i=0;i<1200 && drawn->GetCompletedValue()<1;++i) Sleep(100);
        if(drawn->GetCompletedValue()<1) ExitProcess(15);
        blit.WaitIdle();
        blit.Release();
        return both && SUCCEEDED(device->GetDeviceRemovedReason())?0:8;
    }
    Display display;
    if(!display.open(f,false,cabin) || !display.beginFitting()) return 9;
    const auto started=GetTickCount64();
    unsigned frames=0;
    while(!display.failed() && GetTickCount64()-started<180000){
        auto t=display.start(1);
        if(!t){Sleep(10);continue;}
        if(display.fittingDone()){display.finish();break;}
        if(t->recenter) seat.recenter();
        auto pair=locate(t->time,t->eyes);
        if(!pair){display.finish();continue;}
        display.fittingPanel(sample.hud.Get());
        if(!display.copy(f,*pair,0) || !display.copy(f,*pair,1)){
            display.finish();
            return 10;
        }
        if(display.finish(&*pair)) ++frames;
    }
    LOGI("Seat fitting submitted %u pairs",frames);
    return frames?0:11;
}

int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR args,int){
    std::wstring_view option(args);
    unsigned model=0;
    if(auto space=option.find(L' ');space!=option.npos){
        auto number=option.substr(space+1);
        if(number.size()!=4) return 1;
        for(wchar_t ch:number){
            if(ch<L'0' || ch>L'9') return 1;
            model=model*10+unsigned(ch-L'0');
        }
        if(!model) return 1;
        option=option.substr(0,space);
    }
    if(option!=L"--check" && option!=L"--fit") return 1;
    wchar_t file[32768]{};
    auto n=GetModuleFileNameW(nullptr,file,32768);
    if(!n || n>=32768) return 1;
    try{
        auto root=fs::path(file).parent_path().parent_path().parent_path();
        fs::current_path(root);
        ervr::LogInit((root/L"build/seat-preview.log").wstring(),ervr::LogLevel::Info);
        int result=run(option==L"--check",model);
        LOGI("Seat preview result=%d",result);
        ervr::LogShutdown();
        return result;
    }catch(...){return 12;}
}
