// The last ten seconds before the VR bug report (report_ring.hpp) and its hand-over to the zip maker (report_filing.hpp), on WARP.
//   report_ring_test <folder>         the checks; files go below <folder>
//   report_ring_test <folder> bench   what one picture costs on this PC's graphics card, at a headset's size
#include "report_filing.hpp"
#include "report_names.hpp"
#include "report_ring.hpp"
#include <dxgi1_6.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
using namespace ac6;
using namespace ac6::report;
using ac6::hmdrecord::Recorder;
using Microsoft::WRL::ComPtr;
namespace fs=std::filesystem;
#define CHECK(x) do{if(!(x)){std::cerr<<"FAIL "<<__LINE__<<" "<<#x<<"\n";std::exit(2);}}while(false)
#define HR(x) CHECK(SUCCEEDED(x))
namespace {
constexpr auto kTarget=D3D12_RESOURCE_STATE_RENDER_TARGET;
void beats(){
    Beat b;
    unsigned left=0,right=0,hud=0,menu=0;
    for(uint64_t now=1000;now<21000;now+=11){
        const auto t=int64_t(now);
        const bool l=b.want(Shot::left,now,t,false);
        left+=l;
        const bool r=b.want(Shot::right,now+3,t,false);
        CHECK(l==r && !b.want(Shot::right,now+3,t,false));
        right+=r;
        hud+=b.want(Shot::hud,now+3,t,false);
        CHECK(!b.want(Shot::menu,now+3,t,false));      // there are eyes
    }
    CHECK(left>=39 && left<=40 && right==left && hud==8);
    for(uint64_t now=22100;now<32100;now+=11) menu+=b.want(Shot::menu,now,int64_t(now),false);
    CHECK(menu==4);
    b.again();left=0;
    for(uint64_t now=50000;now<80000;now+=11) left+=b.want(Shot::left,now,int64_t(now),true);
    CHECK(left==30);
    CHECK(!b.want(Shot::left,0,1,true) && !b.want(Shot::left,90000,0,true) && !b.want(Shot::right,90000,5,true));
}
struct Gpu {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    uint64_t ticket{};
    explicit Gpu(bool hardware){
        ComPtr<IDXGIFactory6> factory;ComPtr<IDXGIAdapter> adapter;
        HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
        if(hardware) HR(factory->EnumAdapterByGpuPreference(0,DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,IID_PPV_ARGS(&adapter)));
        else HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)));
        HR(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
        D3D12_COMMAND_QUEUE_DESC q{};HR(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
        HR(device->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&allocator)));
        HR(device->CreateCommandList(0,q.Type,allocator.Get(),nullptr,IID_PPV_ARGS(&list)));
        HR(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
    }
    void wait(){HR(queue->Signal(fence.Get(),++ticket));HR(fence->SetEventOnCompletion(ticket,nullptr));}
    void run(){
        HR(list->Close());ID3D12CommandList* job[]{list.Get()};queue->ExecuteCommandLists(1,job);
        wait();
        HR(allocator->Reset());HR(list->Reset(allocator.Get(),nullptr));
    }
    ComPtr<ID3D12Resource> target(DXGI_FORMAT format,UINT w,UINT h){
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=w;d.Height=h;d.Format=format;
        d.DepthOrArraySize=d.MipLevels=1;d.SampleDesc.Count=1;d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        ComPtr<ID3D12Resource> r;
        HR(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,kTarget,nullptr,IID_PPV_ARGS(&r)));
        return r;
    }
    void fill(ID3D12Resource* to,const std::vector<uint32_t>& rgba){
        const auto d=to->GetDesc();
        const UINT w=UINT(d.Width),h=d.Height,pitch=(w*4+255)&~255u;
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_UPLOAD};
        D3D12_RESOURCE_DESC b{};b.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;b.Width=UINT64(pitch)*h;b.Height=b.DepthOrArraySize=b.MipLevels=1;
        b.SampleDesc.Count=1;b.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> up;
        HR(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&b,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&up)));
        uint8_t* p=nullptr;HR(up->Map(0,nullptr,reinterpret_cast<void**>(&p)));
        for(UINT y=0;y<h;++y) std::memcpy(p+size_t(y)*pitch,rgba.data()+size_t(y)*w,size_t(w)*4);
        up->Unmap(0,nullptr);
        D3D12_RESOURCE_BARRIER t{};t.Transition={to,0,kTarget,D3D12_RESOURCE_STATE_COPY_DEST};list->ResourceBarrier(1,&t);
        D3D12_TEXTURE_COPY_LOCATION into{},of{};into.pResource=to;into.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        of.pResource=up.Get();of.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;of.PlacedFootprint.Footprint={DXGI_FORMAT_R8G8B8A8_UNORM,w,h,1,pitch};
        list->CopyTextureRegion(&into,0,0,0,&of,nullptr);
        std::swap(t.Transition.StateBefore,t.Transition.StateAfter);list->ResourceBarrier(1,&t);
        run();
    }
};
// Smooth ramps and a broad stripe pattern: a strip that is a row off, or drawn twice, shows.
std::vector<uint32_t> pattern(UINT w,UINT h,unsigned tone){
    std::vector<uint32_t> out(size_t(w)*h);
    for(UINT y=0;y<h;++y) for(UINT x=0;x<w;++x) out[size_t(y)*w+x]=(x*255/w)|(y*255/h)<<8|((y/16%2?tone:255-tone)&255)<<16|0xff000000u;
    return out;
}
struct Picture {UINT w{},h{};std::vector<uint8_t> bgr;};
Picture decode(const fs::path& path){
    ComPtr<IWICImagingFactory> f;ComPtr<IWICBitmapDecoder> d;ComPtr<IWICBitmapFrameDecode> frame;ComPtr<IWICFormatConverter> c;
    Picture p;
    HR(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&f)));
    HR(f->CreateDecoderFromFilename(path.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,&d));
    HR(d->GetFrame(0,&frame));HR(frame->GetSize(&p.w,&p.h));HR(f->CreateFormatConverter(&c));
    HR(c->Initialize(frame.Get(),GUID_WICPixelFormat24bppBGR,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom));
    p.bgr.resize(size_t(p.w)*p.h*3);
    HR(c->CopyPixels(nullptr,p.w*3,UINT(p.bgr.size()),p.bgr.data()));
    return p;
}
void compare(const Picture& p,UINT w,UINT h,unsigned tone){
    double worst=0,sum=0;
    size_t n=0;
    for(UINT y=1;y+1<p.h;++y) for(UINT x=1;x+1<p.w;++x){
        const auto* c=&p.bgr[(size_t(y)*p.w+x)*3];
        const double sx=(x+.5)*w/p.w,sy=(y+.5)*h/p.h;
        const double r=std::abs(c[2]-sx*255/w),g=std::abs(c[1]-sy*255/h);
        worst=std::max({worst,r,g});
        const double phase=std::fmod(sy,16);
        if(phase<4 || phase>12) continue;                 // the edge of a stripe
        const double want=int(sy)/16%2?tone:255-tone;
        sum+=std::abs(c[0]-want);++n;
    }
    CHECK(worst<14 && n && sum/double(n)<6);
}
std::string text(const fs::path& p){std::ifstream in(p,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};}
void ring(const fs::path& base){
    Gpu g(false);
    constexpr UINT w=600,h=700;
    // As a runtime's images: typeless storage, a render target. The panel is a typed one.
    auto left=g.target(DXGI_FORMAT_R8G8B8A8_TYPELESS,w,h),right=g.target(DXGI_FORMAT_R8G8B8A8_TYPELESS,w,h),hud=g.target(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,640,360);
    g.fill(left.Get(),pattern(w,h,40));g.fill(right.Get(),pattern(w,h,90));g.fill(hud.Get(),pattern(640,360,70));
    Ring r;
    uint64_t now=100000;
    const auto play=[&](int ms,Recorder* to=nullptr){
        for(const auto end=now+ms;now<end;now+=25){
            const auto t=int64_t(now);
            r.see(g.queue.Get(),left.Get(),kTarget,Shot::left,now,t);
            r.see(g.queue.Get(),right.Get(),kTarget,Shot::right,now,t);
            r.see(g.queue.Get(),hud.Get(),kTarget,Shot::hud,now,t);
            g.wait();
            if(!to) continue;
            // One picture a frame reaches the disk, as in a game at rest. This clock is no real one: without the wait a busy PC leaves pictures out.
            (void)to->frame(now);
            const auto before=to->totals().written;
            for(int i=0;i<5000;++i){
                r.hand(*to,g.queue.Get());g.wait();
                if(r.empty() || to->totals().written>before) break;
                Sleep(1);
            }
        }
    };
    play(2000);CHECK(!r.taken);                           // a pause: nothing
    r.mode=Ring::Mode::roll;
    play(25000);
    CHECK(!r.failed() && !r.left && r.taken>=108 && r.taken<=112);
    const auto held=r.bytes();
    play(3000);CHECK(r.bytes()==held);                    // no more memory than that
    const auto last=now;
    r.mode=Ring::Mode::rest;
    play(6000);                                           // the pause menu: the play before it stays
    Rows rows;
    for(uint64_t t=last-20000;t<last;t+=100) rows.push(t,"play");

    const auto dir=(base/std::to_wstring(GetTickCount64())).wstring()+L"\\";
    fs::create_directories(dir);
    Recorder rec;
    CHECK(rec.start(dir,"what",L"report"));
    const auto count=r.press();
    CHECK(count>=43 && count<=44);
    rows.give(rec);
    r.mode=Ring::Mode::after;
    const auto pressed=now;
    play(12000,&rec);
    r.mode=Ring::Mode::rest;
    for(int i=0;i<12000 && !(r.empty() && rec.settled());++i){r.hand(rec,g.queue.Get());g.wait();Sleep(5);}
    CHECK(r.empty() && rec.settled());
    const fs::path out=rec.directory();
    rec.close();
    std::map<std::string,int> files;
    std::map<std::string,uint64_t> at;
    std::istringstream images(text(out/"images.tsv"));
    std::string line;
    std::getline(images,line);
    while(std::getline(images,line)){
        std::istringstream s(line);uint64_t ms{};std::string name;s>>ms>>name;
        CHECK(at.emplace(name,ms).second && fs::exists(out/name));
        ++files[name.substr(0,name.find_first_of("0123456789"))+(name.find("-L.")!=name.npos?"L":name.find("-R.")!=name.npos?"R":"")];
    }
    CHECK(files["before-L"]==20 && files["before-R"]==20 && files["before-hud-"]>=3 && files["before-hud-"]<=4);
    CHECK(files["eye-L"]>=11 && files["eye-L"]<=12 && files["eye-R"]==files["eye-L"] && files["hud-"]>=4 && files["hud-"]<=5);
    for(const auto& [name,ms]:at) CHECK(name.starts_with("before")?ms<last && ms+11000>last:ms>=pressed);
    // At the button every place is taken, so what is due in that moment is left out. After it nothing is.
    CHECK(at["eye-0001-L.jpg"]<=pressed+1000 && at["hud-0001.jpg"]<=pressed+2500);
    for(const auto& [name,ms]:at) if(name.ends_with("-L.jpg") && name.starts_with("eye-") && name!="eye-0001-L.jpg") {
        char one[32]{};std::snprintf(one,sizeof one,"eye-%04d-L.jpg",std::stoi(name.substr(4,4))-1);CHECK(at.contains(one) && ms==at[one]+1000);
    }
    for(int i=2;i<=files["hud-"];++i){
        char now[32]{},one[32]{};std::snprintf(now,sizeof now,"hud-%04d.jpg",i);std::snprintf(one,sizeof one,"hud-%04d.jpg",i-1);
        CHECK(at.contains(now) && at.contains(one) && at[now]==at[one]+2500);
    }
    CHECK(at["before-01-L.jpg"]<at["before-20-L.jpg"] && at["before-07-L.jpg"]==at["before-07-R.jpg"]);
    for(const auto& [name,tone]:std::map<std::string,unsigned>{{"before-01-L.jpg",40},{"before-20-R.jpg",90},{"eye-0003-L.jpg",40},{"eye-0003-R.jpg",90}}){
        const auto p=decode(out/name);
        CHECK(p.w==300 && p.h==350);
        compare(p,w,h,tone);
    }
    const auto p=decode(out/"hud-0002.jpg");CHECK(p.w==320 && p.h==180);compare(p,640,360,70);
    unsigned states=0;
    std::istringstream session(text(out/"session.tsv"));
    std::getline(session,line);
    uint64_t first=0;
    while(std::getline(session,line)){if(!first) first=std::stoull(line);++states;}
    CHECK(states==110 && first>=last-11100);
    // A second report from the same places.
    r.mode=Ring::Mode::roll;play(3000);CHECK(r.press()>=12);r.forget();CHECK(r.empty());
    r.close();
    HR(g.device->GetDeviceRemovedReason());
}
void sizes(){
    // A headset's size stays inside the memory: 2804 x 2804 becomes about 1058 x 1058.
    Gpu g(false);
    auto eye=g.target(DXGI_FORMAT_R8G8B8A8_TYPELESS,2804,2804),hud=g.target(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,1920,1080);
    Ring r;
    r.mode=Ring::Mode::roll;
    uint64_t now=5000;
    for(int i=0;i<24;++i,now+=510){
        r.see(g.queue.Get(),eye.Get(),kTarget,Shot::left,now,int64_t(now));
        r.see(g.queue.Get(),eye.Get(),kTarget,Shot::right,now,int64_t(now));
        r.see(g.queue.Get(),hud.Get(),kTarget,Shot::hud,now,int64_t(now));
        g.wait();
    }
    std::printf("graphics memory of the ring: %.1f MB\n",double(r.bytes())/1e6);
    CHECK(!r.failed() && !r.left && r.bytes()>150'000'000 && r.bytes()<200'000'000);
    r.close();
    HR(g.device->GetDeviceRemovedReason());
}
void filing(const fs::path& base){
    const auto dir=(base/(L"filing-"+std::to_wstring(GetTickCount64()))).wstring()+L"\\";
    fs::create_directories(dir);
    Filing f;
    CHECK(f.begin(dir,true) && text(dir+L"status.txt")=="recording ja\n" && !f.busy());
    f.complete(1000);
    CHECK(text(dir+L"status.txt")=="complete ja\n" && f.busy() && f.state()==Face::Line::making);
    f.step(1600);CHECK(f.busy());
    std::ofstream(fs::path(dir+L"zip.txt"),std::ios::binary)<<"\xe3\x83\x90\xe3\x82\xb0\xe5\xa0\xb1\xe5\x91\x8a_1.zip";
    f.step(2200);CHECK(f.busy());                         // half written: no line end
    std::ofstream(fs::path(dir+L"zip.txt"),std::ios::binary)<<"\xe3\x83\x90\xe3\x82\xb0\xe5\xa0\xb1\xe5\x91\x8a_1.zip\r\n";
    f.step(2800);CHECK(f.state()==Face::Line::saved && f.name()==L"バグ報告_1.zip" && !f.busy());
    f.step(20000);CHECK(f.state()==Face::Line::none);
    fs::remove(dir+L"zip.txt");
    CHECK(f.begin(dir,false));f.complete(1000);
    CHECK(text(dir+L"status.txt")=="complete en\n");
    f.step(80000);CHECK(f.busy());f.step(95000);CHECK(f.state()==Face::Line::failed);
    f.complete(1000);std::ofstream(fs::path(dir+L"zip.txt"),std::ios::binary)<<"!\n";
    f.step(1600);CHECK(f.state()==Face::Line::failed);
    CHECK(!Filing{}.begin(dir+L"none\\",true));
    players().add(L"テスト僚機");players().add(L"Someone");players().add(L"Someone");players().add(L"");
    CHECK(players().list().size()==2 && names(dir,players().list()) && text(dir+L"names.txt")=="\xe3\x83\x86\xe3\x82\xb9\xe3\x83\x88\xe5\x83\x9a\xe6\xa9\x9f\nSomeone\n");
}
void bench(){
    Gpu g(true);
    auto eye=g.target(DXGI_FORMAT_R8G8B8A8_TYPELESS,2804,2804);
    g.fill(eye.Get(),pattern(2804,2804,40));
    LARGE_INTEGER hz{};QueryPerformanceFrequency(&hz);
    const auto ms=[&]{LARGE_INTEGER t{};QueryPerformanceCounter(&t);return 1000.*double(t.QuadPart)/double(hz.QuadPart);};
    Ring r;
    r.mode=Ring::Mode::roll;
    std::vector<double> cpu,gpu,fresh;
    uint64_t now=5000;
    for(int i=0;i<160;++i,now+=510){
        for(const auto shot:{Shot::left,Shot::right}){
            g.wait();
            const double a=ms();
            r.see(g.queue.Get(),eye.Get(),kTarget,shot,now,int64_t(now));
            const double b=ms();
            g.wait();
            const double c=ms();
            (i<20?fresh:cpu).push_back(b-a);
            if(i>=20) gpu.push_back(c-b);
        }
        Sleep(5);
    }
    const auto say=[](const char* what,std::vector<double> v){
        std::sort(v.begin(),v.end());
        std::printf("%-44s median %.3f  95%% %.3f  worst %.3f ms\n",what,v[v.size()/2],v[v.size()*95/100],v.back());
    };
    CHECK(!r.failed() && !r.left);
    say("CPU, a new place (first 10 s only)",fresh);say("CPU, one eye",cpu);say("until the GPU is done, one eye",gpu);
    std::printf("graphics memory %.1f MB\n",double(r.bytes())/1e6);
    r.close();
}
}
int wmain(int argc,wchar_t** argv){
    CHECK(argc>=2);
    HR(CoInitializeEx(nullptr,COINIT_MULTITHREADED));
    const auto base=fs::absolute(argv[1]);
    fs::create_directories(base);
    if(argc>2){bench();return 0;}
    beats();filing(base);ring(base);sizes();
    std::puts("report ring ok");
}
