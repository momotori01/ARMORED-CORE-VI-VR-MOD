// The headset recorder on WARP: rate limit, pairing, sizes, colours, files,
// state lines, and that the caller is never made to wait.
#include "hmd_record.hpp"
#include <dxgi1_4.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
using namespace ac6::hmdrecord;
using Microsoft::WRL::ComPtr;
namespace fs=std::filesystem;
#define CHECK(x) do{if(!(x)){std::cerr<<"FAIL "<<__LINE__<<" "<<#x<<"\n";return 2;}}while(false)
#define HR(x) CHECK(SUCCEEDED(x))

static bool decode(const fs::path& path,UINT& w,UINT& h,std::vector<uint8_t>& bgr){
    ComPtr<IWICImagingFactory> f;ComPtr<IWICBitmapDecoder> d;ComPtr<IWICBitmapFrameDecode> frame;ComPtr<IWICFormatConverter> c;
    if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&f))) ||
       FAILED(f->CreateDecoderFromFilename(path.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,&d)) ||
       FAILED(d->GetFrame(0,&frame)) || FAILED(frame->GetSize(&w,&h)) || FAILED(f->CreateFormatConverter(&c)) ||
       FAILED(c->Initialize(frame.Get(),GUID_WICPixelFormat24bppBGR,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom))) return false;
    bgr.resize(size_t(w)*h*3);
    return SUCCEEDED(c->CopyPixels(nullptr,w*3,UINT(bgr.size()),bgr.data()));
}
static int cadence(uint64_t lag){
    // Ten minutes at 90 Hz, every shot offered every frame, the right eye `lag` ms after the left.
    Cadence c;
    std::vector<uint64_t> at;
    std::map<uint64_t,int> perSlot;
    unsigned pairs=0,hud=0;
    for(uint64_t i=1;i<=54000;++i){
        const uint64_t now=1000000+i*1000/90;
        const auto t=int64_t(i);
        const bool l=c.want(Shot::left,now,t);
        if(l){at.push_back(now);++pairs;}
        const bool right=c.want(Shot::right,now+lag,t);
        CHECK(right==l);
        if(right) at.push_back(now+lag);
        CHECK(!c.want(Shot::right,now+lag,t));        // once
        if(c.want(Shot::hud,now+lag,t)){at.push_back(now+lag);++hud;}
    }
    for(size_t i=2;i<at.size();++i) CHECK(at[i]-at[i-2]>=1000);  // never three in a second
    CHECK(pairs>=(lag?420u:440u) && pairs<=451 && hud>=(lag?140u:148u) && hud<=151);
    // A left eye without its right one: the next right must not join an older left.
    Cadence d;
    CHECK(d.want(Shot::left,5000,1) && !d.want(Shot::right,5011,2) && !d.want(Shot::left,5022,3));
    CHECK(d.want(Shot::left,6000,9) && d.want(Shot::right,6000,9));
    // Without stereo: one flat panel every two seconds, and none on top of a fresh pair.
    Cadence m;
    unsigned menus=0;
    for(uint64_t now=1000;now<21000;now+=11) menus+=m.want(Shot::menu,now,int64_t(now));
    CHECK(menus==10);
    CHECK(m.want(Shot::left,30000,5) && m.want(Shot::right,30000,5) && !m.want(Shot::menu,30500,6) && m.want(Shot::menu,31000,7));
    CHECK(!m.want(Shot::left,0,1) && !m.want(Shot::left,40000,0) && !m.want(Shot::menu,29000,8));  // no clock, no time, clock running back
    return 0;
}
int wmain(int argc,wchar_t** argv){
    CHECK(argc==2);
    for(const uint64_t lag:{0,4,10}) if(const int bad=cadence(lag)) return bad;
    HR(CoInitializeEx(nullptr,COINIT_MULTITHREADED));
    const auto dir=(fs::absolute(argv[1])/std::to_wstring(GetTickCount64())).wstring()+L"\\";
    fs::create_directories(dir);
    SetEnvironmentVariableW(L"AC6VR_HMD_RECORD",nullptr);CHECK(!Recorder::requested());
    SetEnvironmentVariableW(L"AC6VR_HMD_RECORD",L"0");CHECK(!Recorder::requested());
    SetEnvironmentVariableW(L"AC6VR_HMD_RECORD",L"1");CHECK(Recorder::requested());

    ComPtr<IDXGIFactory4> factory;ComPtr<IDXGIAdapter> warp;ComPtr<ID3D12Device> device;ComPtr<ID3D12CommandQueue> queue;
    HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
    HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
    D3D12_COMMAND_QUEUE_DESC q{};HR(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
    // The runtime's images: typeless storage, sRGB views (SteamVR), held as render targets.
    struct Target {ComPtr<ID3D12Resource> r;UINT w,h;};
    Target eye[2]{{nullptr,600,500},{nullptr,600,500}},panel{nullptr,640,360};
    ComPtr<ID3D12DescriptorHeap> rtvs;
    D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,3};HR(device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&rtvs)));
    ComPtr<ID3D12CommandAllocator> allocator;ComPtr<ID3D12GraphicsCommandList> list;
    HR(device->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&allocator)));
    HR(device->CreateCommandList(0,q.Type,allocator.Get(),nullptr,IID_PPV_ARGS(&list)));
    const float linear[3][4]{{1,0,0,1},{0,1,0,1},{.2140411f,.2140411f,.2140411f,1}};  // the last one: 127.5 in sRGB
    Target* each[3]{&eye[0],&eye[1],&panel};
    for(int i=0;i<3;++i){
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=each[i]->w;d.Height=each[i]->h;
        d.Format=DXGI_FORMAT_R8G8B8A8_TYPELESS;d.DepthOrArraySize=d.MipLevels=1;d.SampleDesc.Count=1;d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        HR(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&each[i]->r)));
        auto rtv=rtvs->GetCPUDescriptorHandleForHeapStart();
        rtv.ptr+=SIZE_T(i)*device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        D3D12_RENDER_TARGET_VIEW_DESC v{DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,D3D12_RTV_DIMENSION_TEXTURE2D};
        device->CreateRenderTargetView(each[i]->r.Get(),&v,rtv);
        const float black[4]{0,0,0,1};
        list->ClearRenderTargetView(rtv,black,0,nullptr);
        // Colour in the right half, and one line two pixels wide: it must come out one pixel wide at full strength.
        const D3D12_RECT part[2]{{LONG(each[i]->w/2),0,LONG(each[i]->w),LONG(each[i]->h)},{100,0,102,LONG(each[i]->h)}};
        list->ClearRenderTargetView(rtv,linear[i],2,part);
    }
    HR(list->Close());ID3D12CommandList* job[]{list.Get()};queue->ExecuteCommandLists(1,job);

    Recorder rec;
    CHECK(!rec.frame(1000));  // not started: nothing
    rec.image(queue.Get(),eye[0].r.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,Shot::left,1000,1);
    CHECK(rec.totals().pairs==0 && rec.start(dir,"a\tb\tc\td"));
    // Eight seconds of a 60 Hz session on a fake clock, as fast as WARP goes but no
    // faster than the writers: here every image must arrive.
    LARGE_INTEGER f{},a{},b{};QueryPerformanceFrequency(&f);
    double longest=0;
    unsigned rows=0;
    constexpr auto rt=D3D12_RESOURCE_STATE_RENDER_TARGET;
    for(uint64_t i=1;i<=480;++i){
        const uint64_t now=70000+i*1000/60;
        const auto t=int64_t(i);
        const auto before=rec.totals();
        QueryPerformanceCounter(&a);
        rec.image(queue.Get(),eye[0].r.Get(),rt,Shot::left,now,t);
        rec.image(queue.Get(),eye[1].r.Get(),rt,Shot::right,now,t);
        rec.image(queue.Get(),panel.r.Get(),rt,i>300?Shot::menu:Shot::hud,now,t);
        if(i>240 && rec.wantsHands(t)){rec.hand(now,t,"p\tq","1\t2");rec.hand(now,t,"p\tq","twice\t2");}
        if(rec.frame(now)){rec.row(now,Recorder::Line().add(1.5).whole(7).word("ok").none(1).str());++rows;}
        QueryPerformanceCounter(&b);
        const auto after=rec.totals();
        const unsigned images=2*(after.pairs-before.pairs)+after.hud-before.hud+after.menus-before.menus;
        if(!images) longest=std::max(longest,1000.*double(b.QuadPart-a.QuadPart)/f.QuadPart);
        for(int n=0;images && n<400 && rec.totals().written+rec.totals().failed<2*after.pairs+after.hud+after.menus;++n){Sleep(5);(void)rec.frame(now);}
    }
    struct View {struct {float angleLeft,angleRight,angleUp,angleDown;} fov;
                 struct {struct {float x,y,z;} position;struct {float x,y,z,w;} orientation;} pose;};
    View left{{-.959f,.735f,.769f,-.925f},{{-.032f,1.5f,0},{0,0,0,1}}},right{{-.742f,.95f,.759f,-.933f},{{.032f,1.5f,0},{0,0,0,1}}};
    rec.eyes(80000,left,right);
    left.pose.position.x=.4f;
    rec.eyes(80100,left,right);  // a moved head is not a new headset
    right.fov.angleUp=.8f;
    rec.eyes(80200,left,right);
    const auto got=rec.totals();
    rec.close();
    CHECK(!rec.active() && got.pairs>=5 && got.hud>=1 && got.skipped==0 && got.failed==0);
    CHECK(got.written==2*got.pairs+got.hud+got.menus && got.rows==rows && rows>=78 && rows<=81);
    fs::path out=rec.directory();
    // Colours, size and the thin line survive; the panel is not mixed up with an eye.
    struct Want {const wchar_t* name;UINT w,h;int b,g,r;};
    for(const auto& w:{Want{L"eye-0001-L.jpg",300,250,0,0,255},Want{L"eye-0001-R.jpg",300,250,0,255,0},Want{L"hud-0001.jpg",320,180,128,128,128}}){
        UINT iw=0,ih=0;std::vector<uint8_t> px;
        CHECK(decode(out/w.name,iw,ih,px) && iw==w.w && ih==w.h);
        const auto close=[&](UINT x,UINT y,int bb,int g,int r){
            const uint8_t* p=&px[(size_t(y)*iw+x)*3];
            return std::abs(p[0]-bb)<=6 && std::abs(p[1]-g)<=6 && std::abs(p[2]-r)<=6;
        };
        CHECK(close(iw*3/4,ih/2,w.b,w.g,w.r) && close(20,ih/2,0,0,0));
        const uint8_t* line=&px[(size_t(ih/2)*iw+50)*3];
        CHECK(std::abs(line[0]-w.b)<=40 && std::abs(line[1]-w.g)<=40 && std::abs(line[2]-w.r)<=40);
    }
    // Every file listed, every listed file there, every row as wide as the header.
    std::ifstream images(out/L"images.tsv"),states(out/L"session.tsv");
    std::string s;
    unsigned listed=0,lines=0;
    std::getline(images,s);CHECK(s=="ms\tfile\tdisplay_time");
    while(std::getline(images,s)){
        std::istringstream in(s);std::string ms,file;
        CHECK(std::getline(in,ms,'\t') && std::getline(in,file,'\t') && fs::file_size(out/file)>500);
        ++listed;
    }
    std::getline(states,s);CHECK(s=="ms\ta\tb\tc\td");
    while(std::getline(states,s)){CHECK(std::count(s.begin(),s.end(),'\t')==4);++lines;}
    CHECK(listed==got.written && lines==rows);
    std::ifstream both(out/L"hands.tsv");  // every frame from the first hand on, each once
    std::getline(both,s);CHECK(s=="ms\tp\tq");
    unsigned handRows=0;
    while(std::getline(both,s)){CHECK(s.ends_with("\t1\t2"));++handRows;}
    CHECK(handRows==240);
    std::ifstream seen(out/L"eyes.tsv");
    std::vector<std::string> eyes;
    while(std::getline(seen,s)){CHECK(std::count(s.begin(),s.end(),'\t')==12);eyes.push_back(s);}
    CHECK(eyes.size()==5 && eyes[1].starts_with("80000\tL\t-0.959\t0.735\t0.769\t-0.925\t-0.032\t") &&
          eyes[2].starts_with("80000\tR\t-0.742\t0.95\t0.759\t-0.933\t") && eyes[4].starts_with("80200\tR\t-0.742\t0.95\t0.8\t"));

    // A stalled writer or GPU costs images, never time: offer pairs faster than they can finish.
    Recorder busy;
    Sleep(1100);  // a new folder name
    CHECK(busy.start(dir,"x"));
    CHECK(!fs::exists(fs::path(busy.directory())/L"hands.tsv"));
    ComPtr<ID3D12Fence> gate;HR(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&gate)));
    HR(queue->Wait(gate.Get(),1));  // the GPU stands still
    double worst=0;
    for(uint64_t i=1;i<=6;++i){
        QueryPerformanceCounter(&a);
        busy.image(queue.Get(),eye[0].r.Get(),rt,Shot::left,90000+i*4000,int64_t(i));
        busy.image(queue.Get(),eye[1].r.Get(),rt,Shot::right,90000+i*4000,int64_t(i));
        QueryPerformanceCounter(&b);
        if(i>1) worst=std::max(worst,1000.*double(b.QuadPart-a.QuadPart)/f.QuadPart);
    }
    const auto held=busy.totals();
    HR(gate->Signal(1));
    busy.close();
    CHECK(held.written==0 && held.skipped>=8);
    CHECK(busy.totals().written+held.skipped==12);
    std::cout<<"idle frame max="<<longest<<" ms, stalled GPU max="<<worst<<" ms\n";
    CHECK(worst<200 && longest<50);  // generous: tests share the computer with builds. A wait would be 1000 or more
    std::cout<<"PASS hmd record: pairs="<<got.pairs<<" hud="<<got.hud<<" menu="<<got.menus<<" rows="<<rows
             <<" left out by a stalled GPU "<<held.skipped<<" of 12\n";
    CoUninitialize();
    return 0;
}
