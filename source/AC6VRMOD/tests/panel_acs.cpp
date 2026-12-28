// The ACS track of the instrument panel, drawn by the real cockpit on WARP from made-up pictures of the interface: the
// game's grey frame and empty track do not come up in it, the yellow load and the red of a stagger do.
// Argument: the addons directory.
#include "cockpit.hpp"
#include "log.h"
#include <dxgi1_4.h>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <vector>
namespace ervr {
void Log(LogLevel,const char* format,...){
    va_list args;va_start(args,format);vfprintf(stderr,format,args);va_end(args);fputc('\n',stderr);
}}
namespace fs=std::filesystem;
using namespace ac6;
using Microsoft::WRL::ComPtr;
#define TEST(x) do { if(!(x)){std::cerr<<"check failed at "<<__LINE__<<" "<<#x<<"\n";return false;} } while(false)
#define HR(x) TEST(SUCCEEDED(x))
namespace {
constexpr UINT n=1024;
constexpr auto fmt=DXGI_FORMAT_R8G8B8A8_UNORM;
using Picture=std::vector<uint8_t>;
struct Rgb {uint8_t r,g,b;};
// As the game draws them: the red from a recording of the AC TEST, the yellows worked back from pictures of both eyes in
// mission 2100, the greys with the tint that the ground of the panel gives them there, which is the most they have.
constexpr Rgb frame{85,91,95},body{36,39,41},yellow{169,169,81},dim{59,55,32},red{166,51,52},ink{235,240,240},white{230,232,233},pale{70,72,73};
struct Hud {
    UINT w,h;Picture px=Picture(size_t(w)*h*4);
    void box(float l,float t,float r,float b,Rgb c){          // in the pixels of 1920x1080
        const float k=h/1080.f;
        for(UINT y=UINT(t*k+.5f);y<UINT(b*k+.5f);++y) for(UINT x=UINT(l*k+.5f);x<UINT(r*k+.5f);++x){
            auto* p=&px[(size_t(y)*w+x)*4];p[0]=c.r;p[1]=c.g;p[2]=c.b;p[3]=255;
        }
    }
    void track(Rgb rim=frame,Rgb in=body){                    // as it was recorded: 421 x 11, two dividers
        box(750,894,1171,905,rim);box(751,895,1170,904,in);
        for(float x:{889.f,1030.f}) box(x,895,x+2,904,{6,6,6});
    }
};
struct Bench {
    ComPtr<ID3D12Device> device;ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Resource> target,read;ComPtr<ID3D12DescriptorHeap> rtvs;
    Cockpit cockpit;Eye eye{};unsigned drawn{};
    HRESULT make(ComPtr<ID3D12Resource>& ptr,D3D12_HEAP_TYPE type,UINT64 x,UINT y,D3D12_RESOURCE_STATES state){
        D3D12_HEAP_PROPERTIES heap{type};D3D12_RESOURCE_DESC desc{};
        desc.Dimension=y==1?D3D12_RESOURCE_DIMENSION_BUFFER:D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width=x;desc.Height=y;desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
        if(y==1) desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        else{desc.Format=fmt;desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;}
        return device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,state,nullptr,IID_PPV_ARGS(&ptr));
    }
    bool open(const fs::path& addons){
        ComPtr<IDXGIFactory4> factory;ComPtr<IDXGIAdapter> warp;
        HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
        HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
        D3D12_COMMAND_QUEUE_DESC q{};HR(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
        TEST(cockpit.open(device.Get(),n,n,fmt,addons/L"cockpit.ac6mesh",(addons/L"absent.ac6mesh").c_str()) && cockpit.ready());
        HR(make(target,D3D12_HEAP_TYPE_DEFAULT,n,n,D3D12_RESOURCE_STATE_RENDER_TARGET));
        HR(make(read,D3D12_HEAP_TYPE_READBACK,UINT64(n)*n*4,1,D3D12_RESOURCE_STATE_COPY_DEST));
        D3D12_DESCRIPTOR_HEAP_DESC rt{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,1};HR(device->CreateDescriptorHeap(&rt,IID_PPV_ARGS(&rtvs)));
        device->CreateRenderTargetView(target.Get(),nullptr,rtvs->GetCPUDescriptorHandleForHeapStart());
        const float a=27*.01745329252f;                       // down at the panel, close
        eye.cabin={{1,0,0},{0,cosf(a),sinf(a)},{0,-sinf(a),cosf(a)},{0,0,0}};
        eye.l=eye.d=-.405f;eye.r=eye.u=.405f;
        return true;
    }
    bool draw(const Hud& from,Picture& out){
        const UINT pitch=(from.w*4+255)&~255u;ComPtr<ID3D12Resource> hud,upload;
        HR(make(hud,D3D12_HEAP_TYPE_DEFAULT,from.w,from.h,D3D12_RESOURCE_STATE_COPY_DEST));
        HR(make(upload,D3D12_HEAP_TYPE_UPLOAD,UINT64(pitch)*from.h,1,D3D12_RESOURCE_STATE_GENERIC_READ));
        char* data{};HR(upload->Map(0,nullptr,(void**)&data));
        for(UINT y=0;y<from.h;++y) std::memcpy(data+size_t(y)*pitch,&from.px[size_t(y)*from.w*4],from.w*4);
        upload->Unmap(0,nullptr);
        ComPtr<ID3D12CommandAllocator> alloc;ComPtr<ID3D12GraphicsCommandList> list;
        HR(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&alloc)));
        HR(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,alloc.Get(),nullptr,IID_PPV_ARGS(&list)));
        const auto turn=[&](ID3D12Resource* tex,D3D12_RESOURCE_STATES was,D3D12_RESOURCE_STATES is){
            D3D12_RESOURCE_BARRIER bar{};bar.Transition={tex,0,was,is};list->ResourceBarrier(1,&bar);
        };
        const auto copy=[&](ID3D12Resource* tex,ID3D12Resource* buf,UINT x,UINT y,UINT row,bool send){
            D3D12_TEXTURE_COPY_LOCATION gpu{},cpu{};gpu.pResource=tex;cpu.pResource=buf;
            cpu.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;cpu.PlacedFootprint={0,{fmt,x,y,1,row}};
            list->CopyTextureRegion(send?&gpu:&cpu,0,0,0,send?&cpu:&gpu,nullptr);
        };
        copy(hud.Get(),upload.Get(),from.w,from.h,pitch,true);
        turn(hud.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_RENDER_TARGET);
        D3D12_VIEWPORT vp{0,0,float(n),float(n),0,1};D3D12_RECT sc{0,0,LONG(n),LONG(n)};
        list->RSSetViewports(1,&vp);list->RSSetScissorRects(1,&sc);
        const auto handle=rtvs->GetCPUDescriptorHandleForHeapStart();
        const float clear[4]{.10f,.11f,.12f,1.f};list->ClearRenderTargetView(handle,clear,0,nullptr);
        ervr::BlitParams bp{};cockpit.bind(bp,eye,hud.Get(),0);
        TEST(bp.overlay && cockpit.hasInstruments(hud.Get()));
        bp.overlay(bp.context,list.Get(),handle,drawn++%3);
        turn(target.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
        copy(target.Get(),read.Get(),n,n,n*4,false);
        turn(target.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
        HR(list->Close());ID3D12CommandList* all[]={list.Get()};queue->ExecuteCommandLists(1,all);
        ComPtr<ID3D12Fence> fence;HR(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
        HR(queue->Signal(fence.Get(),1));HR(fence->SetEventOnCompletion(1,nullptr));HR(device->GetDeviceRemovedReason());
        HR(read->Map(0,nullptr,(void**)&data));out.assign(data,data+size_t(n)*n*4);read->Unmap(0,nullptr);
        return true;
    }
};
// How many pixels differ by more than 6 of 255, the largest difference, and the mean colour in `a` of those that differ by
// more than half of it (at a rim the filter blends both).
struct Change {unsigned count{},most{};double r{},g{},b{};unsigned l{n},t{n},right{},bottom{};};
Change change(const Picture& a,const Picture& b){
    Change c;
    for(size_t i=0;i<a.size();i+=4){
        unsigned d=0;for(int k=0;k<3;++k) d=std::max(d,unsigned(std::abs(int(a[i+k])-int(b[i+k]))));
        c.most=std::max(c.most,d);
        if(d<=6) continue;
        const auto x=unsigned(i/4%n),y=unsigned(i/4/n);
        ++c.count;c.l=std::min(c.l,x);c.t=std::min(c.t,y);c.right=std::max(c.right,x);c.bottom=std::max(c.bottom,y);
    }
    unsigned n=0;
    for(size_t i=0;i<a.size();i+=4){
        unsigned d=0;for(int k=0;k<3;++k) d=std::max(d,unsigned(std::abs(int(a[i+k])-int(b[i+k]))));
        if(d>6 && 2*d>c.most){++n;c.r+=a[i];c.g+=a[i+1];c.b+=a[i+2];}
    }
    if(n){c.r/=n;c.g/=n;c.b/=n;}
    return c;
}
// Pixels that differ anywhere but on the rim of `box`: two pixels wide, for the panel stands at a slant.
unsigned offRim(const Picture& a,const Picture& b,const Change& box){
    unsigned out=0;
    for(unsigned y=0;y<n;++y) for(unsigned x=0;x<n;++x){
        const size_t i=(size_t(y)*n+x)*4;
        unsigned d=0;for(int k=0;k<3;++k) d=std::max(d,unsigned(std::abs(int(a[i+k])-int(b[i+k]))));
        const bool in=x>=box.l+2 && x+2<=box.right && y>=box.t+2 && y+2<=box.bottom,around=x+1>=box.l && x<=box.right+1 && y+1>=box.t && y<=box.bottom+1;
        out+=d>6 && (in || !around);
    }
    return out;
}
bool run(const fs::path& addons,const char* save){
    Bench bench;TEST(bench.open(addons));
    for(const auto [w,h]:{std::pair{1920u,1080u},std::pair{2560u,1440u}}){
        Picture none,line,grey,bright,load,loadOnly,fadeOnly,stagger,staggerOnly;
        const auto shot=[&](Picture& to,auto&&... paint){Hud hud{w,h};(paint(hud),...);return bench.draw(hud,to);};
        const auto track=[](Hud& x){x.track();};
        const auto part=[](Hud& x){x.box(885,895,1035,904,yellow);};
        const auto fade=[](Hud& x){x.box(885,895,1035,904,dim);};
        const auto full=[](Hud& x){x.box(751,895,1170,904,red);};
        TEST(shot(none));TEST(shot(line,[](Hud& x){x.box(660,914,1262,933,ink);}));
        TEST(shot(grey,track));TEST(shot(bright,[](Hud& x){x.track(white,pale);}));TEST(shot(fadeOnly,fade));TEST(shot(load,track,part));TEST(shot(loadOnly,part));TEST(shot(stagger,track,full));TEST(shot(staggerOnly,full));
        const auto tell=[&](const char* what,const Change& c){
            std::printf("%ux%u %-34s %6u pixels, at most %3u, colour %.0f %.0f %.0f\n",w,h,what,c.count,c.most,c.r,c.g,c.b);return c;
        };
        if(save) for(const auto& [name,p]:{std::pair{"none",&none},std::pair{"grey",&grey},std::pair{"load",&load},std::pair{"stagger",&stagger},std::pair{"load-only",&loadOnly},std::pair{"fade-only",&fadeOnly},std::pair{"stagger-only",&staggerOnly}}){
            std::ofstream f(fs::path(save)/(std::to_string(h)+"-"+name+".rgba"),std::ios::binary);f.write((const char*)p->data(),p->size());
        }
        // Another strip shows white ink as it is, so this view does see the panel.
        const auto en=tell("white on EN",change(line,none));TEST(en.count>2000 && en.r>150 && en.b>150);
        TEST(tell("the frame and the empty track",change(grey,none)).count==0);
        TEST(tell("a brighter frame, no tint",change(bright,none)).count==0);
        // What the panel shows of these colours in the pictures of the game: 255 255 142, 108 102 61 and 251 95 97.
        const auto y=tell("the yellow load",change(loadOnly,none));TEST(y.count>800 && y.r>235 && y.g>235 && y.b>110 && y.b<175);
        const auto f=tell("the yellow that fades",change(fadeOnly,none));TEST(f.count>800 && f.r>90 && f.r<130 && f.b<.75*f.r);
        const auto r=tell("the red of a stagger",change(staggerOnly,none));TEST(r.count>2*y.count && r.r>235 && r.g>75 && r.g<120 && r.b<120);
        // On the frame, too: the same but for the rim, where both meet under the filter.
        tell("yellow, with and without the frame",change(load,loadOnly));TEST(offRim(load,loadOnly,y)==0);
        tell("red, with and without the frame",change(stagger,staggerOnly));TEST(offRim(stagger,staggerOnly,r)==0);
    }
    std::puts("ACS on the panel: no grey frame, yellow and red as the game has them ok");
    return true;
}
}  // namespace
int main(int argc,char** argv){return argc>=2 && run(argv[1],argc>2?argv[2]:nullptr)?0:1;}
