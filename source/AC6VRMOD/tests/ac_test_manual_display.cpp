#include "ac_test_manual_display.hpp"
#include <dxgi1_4.h>
#include <filesystem>
#include <iostream>
#include <vector>
using namespace ac6::actest;
using Microsoft::WRL::ComPtr;
namespace fs=std::filesystem;
#define CHECK(x) do{if(!(x)){std::cerr<<"FAIL "<<__LINE__<<" "<<#x<<"\n";return 2;}}while(false)
#define HR(x) CHECK(SUCCEEDED(x))
int wmain(int argc,wchar_t** argv){
    CHECK(argc==3);
    auto dir=(fs::absolute(argv[1])/std::to_wstring(GetTickCount64())/(L"ac-test-20261221-200423-"+std::to_wstring(GetCurrentProcessId()))).wstring()+L"\\";
    fs::create_directories(dir);
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> warp;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
    HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
    D3D12_COMMAND_QUEUE_DESC q{};HR(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
    ComPtr<ID3D12CommandAllocator> allocator;ComPtr<ID3D12GraphicsCommandList> list;
    HR(device->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&allocator)));
    HR(device->CreateCommandList(0,q.Type,allocator.Get(),nullptr,IID_PPV_ARGS(&list)));
    constexpr UINT w=1920,h=1080;
    constexpr auto fmt=DXGI_FORMAT_R8G8B8A8_UNORM;
    D3D12_RESOURCE_DESC r{};r.Width=w;r.Height=h;r.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    r.Format=fmt;r.DepthOrArraySize=r.MipLevels=r.SampleDesc.Count=1;
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    ComPtr<ID3D12Resource> back,upload;
    HR(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&r,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&back)));
    r.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;r.Width=w*h*4;r.Height=1;
    r.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;r.Format=DXGI_FORMAT_UNKNOWN;
    heap.Type=D3D12_HEAP_TYPE_UPLOAD;
    HR(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&r,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&upload)));
    std::ifstream in(fs::path(argv[2]),std::ios::binary);
    std::vector<char> pixels(w*h*3);CHECK(in.seekg(17).read(pixels.data(),pixels.size()));
    char* p=nullptr;HR(upload->Map(0,nullptr,reinterpret_cast<void**>(&p)));
    for(unsigned i=0;i<w*h;++i){memcpy(p+4*i,&pixels[3*i],3);p[4*i+3]=-1;}
    upload->Unmap(0,nullptr);
    D3D12_TEXTURE_COPY_LOCATION src{},dst{};
    src.pResource=upload.Get();src.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint={0,{fmt,w,h,1,w*4}};dst.pResource=back.Get();
    list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
    D3D12_RESOURCE_BARRIER b{};b.Transition={back.Get(),0,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PRESENT};
    list->ResourceBarrier(1,&b);HR(list->Close());ID3D12CommandList* job[]={list.Get()};queue->ExecuteCommandLists(1,job);
    ervr::Dx12Frame f{device.Get(),queue.Get(),back.Get(),w,h,fmt};
    ManualDisplay manual;
    bool accepted=false;
    uint64_t seen=GetTickCount64();
    unsigned frame=100;
    auto step=[&](uint64_t clock,bool separating=false){
        LARGE_INTEGER t{};QueryPerformanceCounter(&t);
        manual.tick(dir,true,f,frame++,t.QuadPart,clock,seen,accepted,separating);
    };
    manual.tick(dir,true,f,99,1,seen,0,accepted,false);CHECK(!manual.index);
    step(seen);CHECK(manual.busy && manual.index==1 && !accepted);
    // The second picture is due 600 ms after the first, however long the file of the first takes.
    const auto written=[&]{
        const auto h=CreateFileW((dir+L"manual-0001.ppm").c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,0,nullptr);
        if(h==INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER size{};const bool all=GetFileSizeEx(h,&size) && size.QuadPart>640*360*3;
        CloseHandle(h);return all;
    };
    for(int i=0;i<1000 && !written();++i) Sleep(20);
    step(seen+100);CHECK(!manual.busy && manual.index==1);
    auto ticket=manual.history[1].time;
    CHECK(ticket && regular(dir+L"manual-0001.txt") && regular(dir+L"manual-frames.tsv"));
    std::ifstream image((dir+L"manual-0001.ppm").c_str(),std::ios::binary);
    std::string magic;unsigned iw=0,ih=0,max=0;
    CHECK(image>>magic>>iw>>ih>>max);CHECK(magic=="P6" && iw==640 && ih==360 && max==255);
    auto request=[&](uint64_t v){std::ofstream file((dir+L"ac-test.start").c_str());file<<v<<'\n';};
    request(ticket+1);step(ticket+80);CHECK(!accepted);
    request(ticket);
    manual.tick(dir,true,f,frame++,1,ticket+160,seen,accepted,false,false,true);
    CHECK(!accepted && regular(dir+L"ac-test.start"));
    manual.tick(dir,true,f,frame++,1,ticket+240,seen,accepted,false,true,false);
    CHECK(!accepted && regular(dir+L"ac-test.start"));
    step(ticket+320);CHECK(accepted && regular(dir+L"ac-test.start.used"));
    auto start=ticket+320;
    CHECK(manual.until==start+180000 && regular(dir+L"manual-window.tsv"));
    request(ticket);
    step(start+900,true);CHECK(manual.index==1);
    step(start+1000);CHECK(manual.index==2 && manual.busy);
    step(start+1100);CHECK(manual.index==2);
    for(int i=0;i<50 && manual.busy;++i){Sleep(20);step(start+1200+100*i);}
    CHECK(!manual.busy && regular(dir+L"manual-0002.txt") && regular(dir+L"ac-test.start"));
    std::ifstream ledger((dir+L"manual-frames.tsv").c_str());
    std::string line;unsigned rows=0,labels=0;
    while(std::getline(ledger,line)){++rows;labels+=line.starts_with("frame\t");}
    CHECK(rows==3 && labels==1);
    ledger.clear();ledger.seekg(0);std::getline(ledger,line);
    unsigned relative{},imageIndex{},absolute{};
    uint64_t elapsed{},stamp{},counter{},ticketCopy{};
    CHECK(ledger>>relative>>elapsed>>imageIndex>>absolute>>stamp>>counter>>ticketCopy);
    CHECK(relative==0 && elapsed==0 && imageIndex==1 && absolute==100 && stamp==seen && counter && ticketCopy==ticket);
    CHECK(accepted && manual.until==start+180000);
    step(start+180000);CHECK(manual.stopped && manual.index==2);
    ManualDisplay cap;cap.reached=true;cap.index=725;cap.atStart=500;cap.until=start+180000;
    cap.tick(dir,true,f,105,5,start+120000,seen,accepted,false);
    CHECK(cap.stopped && cap.index==725);
    ManualDisplay stop;bool denied=false;{std::ofstream halt((dir+L"inspect.stop").c_str());}
    stop.tick(dir,true,f,101,2,ticket+90,seen,denied,false);CHECK(stop.stopped && !stop.index && !denied);
    HR(device->GetDeviceRemovedReason());
    std::cout<<"PASS WARP 640x360, one-shot HUD without RB, no duplicate request, seek skip, post-accept preview, 180s deadline, 225 additional cap, stop priority\n";
}
