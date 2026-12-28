// Offscreen WARP only. No game, desktop window, real input or network.
#include "garage_inspect_win.hpp"
#include "garage.hpp"
#include <dxgi1_4.h>
#include <iostream>
using namespace ac6::inspect;
#define REQUIRE(x) do{if(!(x)){std::cerr<<"garage inspect line "<<__LINE__<<" "<<#x<<"\n";return 1;}}while(false)
#define HR(x) REQUIRE(SUCCEEDED(x))
namespace {
using Phase=Session::Phase;
std::vector<unsigned> actions;
BOOL fakeStep(HWND,unsigned action){actions.push_back(action);return TRUE;}
}
int main(){
    {
        Trainer t{};
        t.next=7;t.lastImage=31;t.lastFrame=7600;
        Command cmd{};
        auto text="TRAINER_AI_ROW 39aa4979e8441773";
        REQUIRE(!t.discardTimeout(33,8013,1031,875));
        REQUIRE(t.parse(text,33,8013,cmd));
        for(auto step:{0u,1u,12u}){
            auto other=t;other.next=step;
            REQUIRE(!other.discardTimeout(33,8013,1031,875));
        }
        REQUIRE(!t.discardTimeout(33,8013,1031,249));
        REQUIRE(!t.discardTimeout(33,8013,2031,2000));
        REQUIRE(!t.discardTimeout(33,8013,5000,875));
        REQUIRE(!t.discardTimeout(33,8013,874,875));
        REQUIRE(!t.discardTimeout(33,7600,1031,875));
        REQUIRE(!t.discardTimeout(78,8013,1031,875));
        auto edge=t;
        REQUIRE(edge.discardTimeout(77,8013,4999,250));
        REQUIRE(t.discardTimeout(33,8013,1031,875));
        REQUIRE(t.next==7 && !t.pending && !t.hash && t.lastImage==31 && t.lastFrame==7600);
        REQUIRE(!t.parse(text,34,8201,cmd) && !t.parse(text,35,8013,cmd));
        REQUIRE(t.parse(text,35,8380,cmd));
        REQUIRE(!t.discardTimeout(35,8380,1031,875));
        t.commit(35,8380);
        REQUIRE(t.next==8 && t.lastImage==35 && t.lastFrame==8380);
    }
    ac6::GarageSequence sequence{};
    sequence.coreMenu=true;
    REQUIRE(!sequence.tick(23999,false,false) && sequence.tick(24000,false,false));
    REQUIRE(!sequence.tick(24100,true,false) && !sequence.tick(30000,false,false));
    Review review;
    for(auto bad:{"CORE 0 0 130 30","ASSEMBLY 0 0 130 30","UP","BUY 0 0 100 40","AC_DESIGN -1 0 100 40",
                  "DOWN 0 0 90 30 1","UP 0 0 200 200","AC_DESIGN 0 0 130 30\nDOWN","UP 0 0 4294967296 40"})
        REQUIRE(review.parse(bad,256,128).key==Key::None);
    REQUIRE(review.parse("AC_DESIGN 0 0 130 30",256,128).key==Key::Design);
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> warp;
    ComPtr<ID3D12Device> device;
    HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
    HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
    ComPtr<ID3D12CommandQueue> queue;
    D3D12_COMMAND_QUEUE_DESC q{};
    HR(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
    D3D12_RESOURCE_DESC d{};
    d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=256;d.Height=128;
    d.MipLevels=d.DepthOrArraySize=1;
    d.SampleDesc.Count=1;
    d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
    ComPtr<ID3D12Resource> image,changed;
    HR(device->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&image)));
    HR(device->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&changed)));
    ComPtr<ID3D12DescriptorHeap> heap;
    D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,2};
    HR(device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&heap)));
    auto view=heap->GetCPUDescriptorHandleForHeapStart();
    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12GraphicsCommandList> cmd;
    HR(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&alloc)));
    HR(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,alloc.Get(),nullptr,IID_PPV_ARGS(&cmd)));
    for(auto* target:{image.Get(),changed.Get()}){
        device->CreateRenderTargetView(target,nullptr,view);
        constexpr float dark[]={.05f,.1f,.15f,1},white[]={1,.95f,.85f,1};
        cmd->ClearRenderTargetView(view,dark,0,nullptr);
        D3D12_RECT row{32,24,104,40};
        if(target==image.Get()) cmd->ClearRenderTargetView(view,white,1,&row);
        D3D12_RESOURCE_BARRIER b{};
        b.Transition={target,0,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_PRESENT};
        cmd->ResourceBarrier(1,&b);
        view.ptr+=device->GetDescriptorHandleIncrementSize(hd.Type);
    }
    HR(cmd->Close());
    ID3D12CommandList* jobs[]{cmd.Get()};
    queue->ExecuteCommandLists(1,jobs);
    auto folder=L"inspect-test-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64());
    REQUIRE(CreateDirectoryW(folder.c_str(),nullptr));
    folder+=L"\\";
    Session s{};
    s.send=fakeStep;
    uint64_t now=10000;
    unsigned frame=0;
    bool focus=true;
    auto* current=image.Get();
    auto tick=[&](uint64_t delta=200){
        now+=delta;
        return s.tick(folder,reinterpret_cast<HWND>(&s),queue.Get(),current,++frame,now,[&](HWND){return focus;});
    };
    auto await=[&](){
        for(unsigned i=0;i<80;++i){
            if(s.phase==Phase::Await) return true;
            Sleep(5);
            if(!tick(s.phase==Phase::Verify?16:160)) return false;
        }
        return false;
    };
    auto submit=[&](const char* text){
        std::ofstream(s.request.c_str())<<text;
        return tick();
    };
    REQUIRE(await() && s.number==1 && s.frame==1);
    auto old=s.request;
    REQUIRE(submit("ASSEMBLY 8 8 160 48") && await() && actions.empty());
    std::ofstream(old.c_str())<<"AC_DESIGN 8 8 160 48";
    REQUIRE(tick() && s.phase==Phase::Await && actions.empty());
    focus=false;
    REQUIRE(tick());
    focus=true;
    REQUIRE(submit("AC_DESIGN 8 8 160 48") && await() && actions.empty());
    REQUIRE(tick(Review::validMs) && submit("AC_DESIGN 8 8 160 48") && await() && actions.empty());
    current=changed.Get();
    REQUIRE(submit("AC_DESIGN 8 8 160 48") && s.phase==Phase::Verify && await() && actions.empty());
    current=image.Get();
    REQUIRE(submit("CAPTURE") && await());
    REQUIRE(submit("AC_DESIGN 8 8 160 48") && await() && actions.size()==1);
    REQUIRE(submit("AC_DESIGN 8 8 160 48") && await() && actions.size()==1);
    REQUIRE(submit("ASSEMBLY 8 8 160 48") && await() && actions.size()==2);
    REQUIRE(submit("CORE 8 8 160 48") && await() && actions.size()==3 && s.review.locked());
    REQUIRE(submit("CORE 8 8 160 48") && await() && actions.size()==3);
    REQUIRE(submit("RIGHT 8 8 160 48") && await() && actions.size()==3);
    REQUIRE(submit("DOWN 8 8 160 48") && await() && actions.size()==4);
    REQUIRE(submit("UP 8 8 160 48") && await() && actions.size()==5);
    REQUIRE(actions==std::vector<unsigned>({5,6,7,2,1}));
    s.number=Review::limit;
    REQUIRE(!submit("CAPTURE"));
    std::ofstream((folder+L"inspect.stop").c_str())<<"stop";
    REQUIRE(!tick());
    std::puts("PASS WARP inspection: fresh row, stale/changed/focus denial, ordered approvals, lock, cap and stop");
}
