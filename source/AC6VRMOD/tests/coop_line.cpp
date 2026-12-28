// The plate that tells a guest what has become of the host (coop_line.hpp): its lines, its time, and its picture on WARP.
// With a folder as argument the pictures are written there.
#include "coop_line.hpp"
#include <dxgi1_4.h>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <thread>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"coop_line line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
#define HR(x) CHECK(SUCCEEDED(x))
namespace ervr {
void Log(LogLevel,const char* format,...){
    va_list args;va_start(args,format);std::vfprintf(stderr,format,args);va_end(args);std::fputc('\n',stderr);
}}
using namespace ac6;
using Microsoft::WRL::ComPtr;
namespace {
constexpr const wchar_t* texts[]={
    L"\u30db\u30b9\u30c8\u304c\u30df\u30c3\u30b7\u30e7\u30f3\u3092\u96e2\u308c\u307e\u3057\u305f\u3002\u30ac\u30ec\u30fc\u30b8\u306b\u623b\u308a\u307e\u3059\u3002",
    L"The host has left the mission. Returning to the garage.",
    L"Lost connection to the host. Reconnecting: 12",
    L"Connection to the host restored."};

// The plate stands on the display of its core (s77), whatever that is made of.
void stands(){
    using M=MonitorSeams;
    const float up=.2079f,ahead=.9781f;        // the middle of the plate, 12 degrees up (ally_notice.hpp, alertVs)
    unsigned flat=0,curved=0;
    for(const auto& r:M::rows){
        const float way=WordPlate::onDisplay(r);
        const auto fill=[&](float x,float y,float w){return M::fill(r,{x*w,M::eyeY+(up+ahead*y)*w,M::eyeZ+(ahead-up*y)*w});};
        CHECK(std::abs(fill(0,0,way)-1)<.002f && fill(0,0,way-.01f)<1 && fill(0,0,way+.01f)>1);
        // A head that leans 15 cm to it still has 30 cm (the limit for all that is drawn in the cabin).
        CHECK(way-.15f>.30f);
        // The display on the look at each corner of the plate, for the seat's eye: how far the corner stands off it.
        float off=0;
        for(const float x:{-284.f/1300,284.f/1300}) for(const float y:{-80.f/1300,80.f/1300}){
            float low=.3f,high=1.5f;
            for(int i=0;i<24;++i){const float m=.5f*(low+high);(fill(x,y,m)<1?low:high)=m;}
            off=std::max(off,std::abs(way-low)*std::sqrt(1+x*x+y*y));
        }
        const auto of=M::span(r.core);
        if(of.last){
            // Flat plates: the first of them on that look, worked out from the plates themselves.
            ++flat;
            float most=0;
            for(unsigned k=of.first;k<of.last;++k) most=std::max(most,M::plates[k].y*up+M::plates[k].z*ahead);
            CHECK(std::abs(way*most-1)<.002f);
            // Where the plates stand since 131 (12-25), over the visor. Of each core, to a millimetre: a plate that moves is to be told here.
            constexpr struct {int core;float way;} since131[]{{1010,.7501f},{1011,.7484f},{2010,.7495f},{8030,.7046f},{8031,.6534f},{8040,.7264f},{7010,.6923f},{8060,.7376f}};
            bool known=false;
            for(const auto& s:since131) if(s.core==int(r.core)){known=true;CHECK(std::abs(way-s.way)<.001f);}
            CHECK(known);
            CHECK(off<.0165f);          // the corner, 8031: 1.58 cm; the others 1.4 and less
        }else{
            // Curved: as far as ever, .79 m, but for the two that are nearer.
            ++curved;
            const float want=r.core==8020?.7393f:r.core==8070?.7093f:.790f;
            CHECK(std::abs(way-want)<.001f);
            CHECK(off<.025f);
        }
    }
    CHECK(flat==8 && curved==M::count-8);
}
void words(){
    using W=CoopWords;
    CHECK(W::lines(L"").empty() && W::lines(L"  ").empty() && W::lines(L"\u3002").size()==1);
    const auto jp=W::lines(texts[0]),en=W::lines(texts[2]),one=W::lines(texts[3]);
    CHECK(jp.size()==2 && jp[0].back()==L'\u3002' && jp[1].front()==L'\u30ac' && jp[0]+jp[1]==texts[0]);
    CHECK(en.size()==2 && en[0]==L"Lost connection to the host." && en[1]==L"Reconnecting: 12" && one.size()==1);
    for(const std::wstring text:{std::wstring(texts[0]),std::wstring(texts[1]),std::wstring(texts[2]),std::wstring(texts[3]),std::wstring(90,L'W')}){
        float say[2]{};
        const auto ink=W::draw(text,say);
        CHECK(ink.size()==size_t(W::w)*W::h && say[1]==float(W::lines(text).size()) && say[0]>.05f && say[0]<=.51f);
        // Nothing is cut off: the edges of the picture are empty, and the lines fit the plate (half 280, less its ends).
        int low=W::w,high=0;
        for(int y=0;y<W::h;++y) for(int x=0;x<W::w;++x) if(ink[size_t(y)*W::w+x]>40){low=std::min(low,x);high=std::max(high,x);}
        if(!(low>1 && high<W::w-2)) std::fprintf(stderr,"%zu letters: ink %d to %d, scale %.3f\n",text.size(),low,high,say[0]);
        CHECK(low>1 && high<W::w-2 && float(high-low)*say[0]<500);
        if(text.size()<60) CHECK(say[0]*62>=30.5f);        // full size: 1.35 degrees
    }
}

struct Warp {
    static constexpr UINT n=700;
    ComPtr<ID3D12Device> d;ComPtr<ID3D12CommandQueue> queue;ComPtr<ID3D12CommandAllocator> pool;ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Resource> target,depth,read;ComPtr<ID3D12DescriptorHeap> rtv,dsv;ComPtr<ID3D12Fence> fence;
    UINT64 count{};
    UINT pitch=(n*4+255)&~255u;
    Warp(){
        ComPtr<IDXGIFactory4> factory;ComPtr<IDXGIAdapter> adapter;
        HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)));
        HR(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&d)));
        const D3D12_COMMAND_QUEUE_DESC q{};
        HR(d->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
        HR(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&pool)));
        HR(d->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,pool.Get(),nullptr,IID_PPV_ARGS(&list)));
        HR(list->Close());HR(d->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
        const auto make=[&](auto& to,DXGI_FORMAT format,UINT64 w,UINT h,D3D12_RESOURCE_FLAGS flags,D3D12_RESOURCE_STATES state,D3D12_HEAP_TYPE heap){
            const D3D12_HEAP_PROPERTIES props{heap};
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension=h==1?D3D12_RESOURCE_DIMENSION_BUFFER:D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            desc.Width=w;desc.Height=h;desc.Format=format;desc.Flags=flags;
            desc.DepthOrArraySize=desc.MipLevels=1;desc.SampleDesc.Count=1;
            if(h==1) desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            HR(d->CreateCommittedResource(&props,D3D12_HEAP_FLAG_NONE,&desc,state,nullptr,IID_PPV_ARGS(&to)));
        };
        make(target,DXGI_FORMAT_R8G8B8A8_UNORM,n,n,D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_HEAP_TYPE_DEFAULT);
        make(depth,DXGI_FORMAT_D32_FLOAT,n,n,D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL,D3D12_RESOURCE_STATE_DEPTH_WRITE,D3D12_HEAP_TYPE_DEFAULT);
        make(read,DXGI_FORMAT_UNKNOWN,UINT64(pitch)*n,1,D3D12_RESOURCE_FLAG_NONE,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_HEAP_TYPE_READBACK);
        const D3D12_DESCRIPTOR_HEAP_DESC a{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,1},b{D3D12_DESCRIPTOR_HEAP_TYPE_DSV,1};
        HR(d->CreateDescriptorHeap(&a,IID_PPV_ARGS(&rtv)));HR(d->CreateDescriptorHeap(&b,IID_PPV_ARGS(&dsv)));
        d->CreateRenderTargetView(target.Get(),nullptr,rtv->GetCPUDescriptorHandleForHeapStart());
        d->CreateDepthStencilView(depth.Get(),nullptr,dsv->GetCPUDescriptorHandleForHeapStart());
    }
    // One picture, straight at the plate, on a middling grey. The share of pixels that are not grey, and those of bright words.
    std::pair<float,float> picture(CoopLine& line,int slot,const char* file){
        HR(pool->Reset());HR(list->Reset(pool.Get(),nullptr));
        const auto r=rtv->GetCPUDescriptorHandleForHeapStart(),z=dsv->GetCPUDescriptorHandleForHeapStart();
        const float grey[4]={.25f,.25f,.25f,1};
        const D3D12_VIEWPORT port{0,0,float(n),float(n),0,1};
        const D3D12_RECT all{0,0,LONG(n),LONG(n)};
        list->ClearRenderTargetView(r,grey,0,nullptr);list->ClearDepthStencilView(z,D3D12_CLEAR_FLAG_DEPTH,1,0,0,nullptr);
        list->RSSetViewports(1,&port);list->RSSetScissorRects(1,&all);
        line.copy(list.Get(),slot);
        list->OMSetRenderTargets(1,&r,FALSE,&z);
        const float t=.26f,view[20]={1,0,0,0, 0,.9781f,-.2079f,0, 0,.2079f,.9781f,0, 0,1.05f,-.28f,0, -t,t,t,-t};
        line.draw(list.Get(),view);
        D3D12_RESOURCE_BARRIER turn{};
        turn.Transition={target.Get(),0,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE};
        list->ResourceBarrier(1,&turn);
        D3D12_TEXTURE_COPY_LOCATION to{read.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT},from{target.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        to.PlacedFootprint.Footprint={DXGI_FORMAT_R8G8B8A8_UNORM,n,n,1,pitch};
        list->CopyTextureRegion(&to,0,0,0,&from,nullptr);
        std::swap(turn.Transition.StateBefore,turn.Transition.StateAfter);
        list->ResourceBarrier(1,&turn);
        HR(list->Close());
        ID3D12CommandList* one[]={list.Get()};
        queue->ExecuteCommandLists(1,one);HR(queue->Signal(fence.Get(),++count));
        while(fence->GetCompletedValue()<count) std::this_thread::yield();
        const unsigned char* data{};
        HR(read->Map(0,nullptr,reinterpret_cast<void**>(const_cast<unsigned char**>(&data))));
        size_t other=0,bright=0;
        std::ofstream out;
        if(file){out.open(file,std::ios::binary);out<<"P6\n"<<n<<" "<<n<<"\n255\n";}
        for(UINT y=0;y<n;++y) for(UINT x=0;x<n;++x){
            const auto* p=data+y*pitch+x*4;
            other+=std::abs(int(p[0])-64)>4;bright+=p[0]>200 && p[1]>170;
            if(file) out.write(reinterpret_cast<const char*>(p),3);
        }
        read->Unmap(0,nullptr);
        return {float(other)/(n*n),float(bright)/(n*n)};
    }
};

void shown(const std::string& folder){
    Warp w;
    CoopLine line;
    CHECK(!line.stands() && line.open(w.d.Get(),DXGI_FORMAT_R8G8B8A8_UNORM));
    long long now=1'000'000'000;
    int slot=0;
    const auto frame=[&](const wchar_t* text,uint32_t number,const char* name=nullptr){
        now+=11'111'111;slot=(slot+1)%3;
        line.update({text,number},now);
        const std::string file=folder+"/"+(name?name:"");
        return w.picture(line,slot,name && !folder.empty()?file.c_str():nullptr);
    };
    // Nothing to tell: nothing is drawn.
    for(int i=0;i<4;++i) CHECK(frame(L"",0).first==0 && !line.stands());
    // It opens as soon as the words are made, never without them, and only once.
    int waited=0;
    while(frame(texts[0],1).first==0){CHECK(!line.stands() || line.age()<.05f);CHECK(++waited<400);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    CHECK(line.age()<.05f);
    for(int i=0;i<30;++i) frame(texts[0],1);
    const auto full=frame(texts[0],1,"1-ja.ppm");
    CHECK(full.first>.10f && full.first<.40f && full.second>.004f);
    // Other words with the same number: no new opening.
    const float age=line.age();
    for(int i=0;i<60;++i){frame(texts[2],1);std::this_thread::sleep_for(std::chrono::milliseconds(2));}
    CHECK(line.age()>age+.6f && frame(texts[2],1,"3-count.ppm").second>.003f);
    // A new number opens it again.
    for(int i=0;i<60 && !(line.age()<.05f);++i){frame(texts[1],2);std::this_thread::sleep_for(std::chrono::milliseconds(4));}
    CHECK(line.age()<.1f);
    for(int i=0;i<30;++i) frame(texts[1],2);
    CHECK(frame(texts[1],2,"2-en.ppm").second>.003f);
    // Gone: it closes in .16 s and stays away.
    frame(L"",2);
    CHECK(line.stands());
    for(int i=0;i<16;++i) frame(L"",2);
    CHECK(!line.stands() && frame(L"",2).first==0);
    // Taken back before its words were ready: it never opens.
    frame(texts[3],3);
    for(int i=0;i<40;++i){CHECK(frame(L"",3).first==0);std::this_thread::sleep_for(std::chrono::milliseconds(2));}
}
}
int main(int argc,char** argv){
    stands();words();shown(argc>1?argv[1]:"");
    std::puts("coop_line ok");
}
