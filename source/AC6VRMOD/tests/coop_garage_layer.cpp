// CPU WARP only. The normal --review remains a negative control. A separate
// test build can render an idle entrance on explicitly validated fixtures.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <fstream>
#include "coop_garage_layer.hpp"
#include "coop_garage_test_peer.hpp"
namespace {
void Trial::draw(){}
using Microsoft::WRL::ComPtr;
#define HR(call) REQUIRE(SUCCEEDED(call))
constexpr unsigned w=1920,h=1080,bytes=w*h*4;
constexpr auto unorm=DXGI_FORMAT_R10G10B10A2_UNORM, srgb=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
constexpr unsigned pack(unsigned r,unsigned g,unsigned b) {
    auto u=[](unsigned x){return (x*1023+127)/255;};
    return 0xc0000000u|(u(b)<<20)|(u(g)<<10)|u(r);
}
struct Render {
    ComPtr<ID3D12Device> dev;
    ComPtr<ID3D12CommandQueue> q;
    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Resource> src,dst,read,upload;
    ComPtr<ID3D12Fence> fence;
    UINT64 sequence{};
    ervr::Dx12Blitter blit;
    GarageLayer layer;
    std::vector<unsigned> baseline;
    bool dump;
    void submit(){
        HR(list->Close());
        ID3D12CommandList* commands[]{list.Get()};
        q->ExecuteCommandLists(1,commands);
        HR(q->Signal(fence.Get(),++sequence));
        HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        REQUIRE(event);
        HR(fence->SetEventOnCompletion(sequence,event));
        REQUIRE(WaitForSingleObject(event,10000)==WAIT_OBJECT_0);
        CloseHandle(event);
        HR(dev->GetDeviceRemovedReason());
    }
    static D3D12_TEXTURE_COPY_LOCATION buffer(ID3D12Resource* data,DXGI_FORMAT fmt){
        D3D12_TEXTURE_COPY_LOCATION place{data,D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        place.PlacedFootprint.Footprint={fmt,w,h,1,w*4};
        return place;
    }
    explicit Render(bool save,const char* archive=nullptr):dump(save && !archive){
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter> warp;
        HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
        HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
        HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&dev)));
        D3D12_COMMAND_QUEUE_DESC queueDesc{};
        HR(dev->CreateCommandQueue(&queueDesc,IID_PPV_ARGS(&q)));
        HR(dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
        HR(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&alloc)));
        HR(dev->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,alloc.Get(),nullptr,IID_PPV_ARGS(&list)));
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width=w;desc.Height=h;
        desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
        desc.Format=unorm;
        HR(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&src)));
        desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        desc.Format=srgb;
        HR(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&dst)));
        desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width=bytes;desc.Height=1;
        desc.Format=DXGI_FORMAT_UNKNOWN;
        desc.Flags=D3D12_RESOURCE_FLAG_NONE;
        desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        heap.Type=D3D12_HEAP_TYPE_UPLOAD;
        HR(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&upload)));
        heap.Type=D3D12_HEAP_TYPE_READBACK;
        HR(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&read)));
        unsigned* data=nullptr;
        HR(upload->Map(0,nullptr,reinterpret_cast<void**>(&data)));
        if(archive){
            std::ifstream f(archive,std::ios::binary);
            std::string head(17,'\0');
            REQUIRE(f.read(head.data(),head.size()) && head=="P6\n1920 1080\n255\n");
            std::vector<unsigned char> pixels(w*h*3);
            REQUIRE(f.read(reinterpret_cast<char*>(pixels.data()),pixels.size()) && f.peek()==EOF);
            for(unsigned i=0;i<w*h;++i)
                data[i]=pack(pixels[3*i],pixels[3*i+1],pixels[3*i+2]);
        }else for(unsigned i=0;i<w*h;++i){
            const unsigned offset=(i%w)/96+(i/w)/108;
            data[i]=pack(26+offset,35+offset,45+offset);
        }
        upload->Unmap(0,nullptr);
        D3D12_TEXTURE_COPY_LOCATION tex{src.Get()};
        auto buf=buffer(upload.Get(),unorm);
        list->CopyTextureRegion(&tex,0,0,0,&buf,nullptr);
        D3D12_RESOURCE_BARRIER b{};
        b.Transition={src.Get(),0,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PRESENT};
        list->ResourceBarrier(1,&b);
        submit();
        REQUIRE(blit.Ensure(dev.Get()));
    }
    ~Render(){blit.WaitIdle();blit.Release();}
    std::vector<unsigned> draw(const char* name,const Trial& t,int expected,bool suppressed=true,bool clear=true,
                               const GaragePass* approved=nullptr){
        ervr::BlitParams p;
        p.dstFormat=srgb;
        p.linearizeSrc=ervr::Dx12Blitter::StorageIsGammaEncoded(unorm);
        GaragePass pass=approved?*approved:GaragePass{t.ui,t.sample,src.Get(),suppressed,clear};
        auto bind=[&](int height,std::int64_t time){
            return layer.bind(p,dev.Get(),src.Get(),w,height,time,pass);
        };
        REQUIRE(!bind(720,t.sample.xrTime) && !bind(h,t.sample.xrTime+1));
        pass.source=dst.Get();
        REQUIRE(!bind(h,t.sample.xrTime));
        pass.source=src.Get();
        if(expected<0) expected=0; // untouched blitter control
        else REQUIRE(bind(h,t.sample.xrTime)==(expected>0));
        REQUIRE(blit.Copy(q.Get(),src.Get(),D3D12_RESOURCE_STATE_PRESENT,dst.Get(),
                          D3D12_RESOURCE_STATE_RENDER_TARGET,p));
        blit.WaitIdle();
        HR(alloc->Reset());
        HR(list->Reset(alloc.Get(),nullptr));
        D3D12_RESOURCE_BARRIER b{};
        b.Transition={dst.Get(),0,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE};
        list->ResourceBarrier(1,&b);
        auto buf=buffer(read.Get(),srgb);
        D3D12_TEXTURE_COPY_LOCATION tex{dst.Get()};
        list->CopyTextureRegion(&buf,0,0,0,&tex,nullptr);
        std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
        list->ResourceBarrier(1,&b);
        submit();
        unsigned* data=nullptr;
        HR(read->Map(0,nullptr,reinterpret_cast<void**>(&data)));
        std::vector<unsigned> out(data,data+w*h);
        read->Unmap(0,nullptr);
        if(baseline.empty()){REQUIRE(!expected);baseline=out;}
        unsigned row=0,ready=0,title=0,arrow=0;
        for(unsigned i=0;i<w*h;++i){
            REQUIRE((out[i]>>24)==255);
            if(out[i]==baseline[i]) continue;
            auto x=i%w,y=i/w;
            REQUIRE(x>=113 && x<443 && y>=450 && y<498);
            ++row;
            if(expected==2) continue; // verified entrance focus band
            if(x>=153 && x<=236 && y>=464 && y<485) ++title;
            else if(x>=416 && x<=426 && y>=465 && y<484) ++arrow;
            else if(expected==3 && x>=292 && x<404 && y>=464 && y<488) ++ready;
            else REQUIRE(false); // no change between labels or outside the slot
        }
        std::cout<<name<<" row="<<row<<" ready="<<ready<<'\n';
        if(!expected) REQUIRE(!row);
        else if(expected==2) REQUIRE(row==330*48);
        else {
            REQUIRE(title>400 && title<1000 && arrow>35 && arrow<115);
            REQUIRE(expected==3 ? ready>300 && ready<1050 : ready==0);
        }
        if(dump && expected){
            std::ofstream file(std::string(name)+".rgba",std::ios::binary);
            REQUIRE(file.write(reinterpret_cast<const char*>(out.data()),bytes));
        }
        return out;
    }
};
}
#if defined(AC6_GARAGE_FOCUS_PROOF)
#include "garage_entrance_cases.hpp"
#elif defined(AC6_GARAGE_WARP_PROOF)
// Test-only entry point. All session, exclusivity and display-time values
// live in the local fixture. They do not grant real input ownership.
int main(int argc,char** argv){
    REQUIRE(argc==3 && std::string_view(argv[1])=="--archive-proof");
    std::uint64_t session{},other{},previous{},frame{},clock{};
    unsigned before{},current{},root{},pair{},space{},agreement{};
    REQUIRE(std::cin>>session>>other>>previous>>frame>>clock>>before>>current
                    >>root>>pair>>space>>agreement);
    REQUIRE(session && other && frame && clock && before<=2 && current<=2 &&
            root<=1 && pair<=1 && space<=1 && agreement<=1);
    const bool stable=previous && frame>previous && before==current && current && root && pair;
    const bool permit=stable && space && agreement && session!=other;
    Render gpu(false,argv[2]); // EnumWarpAdapter, no default-device fallback
    using Native=Link::Row::Native;
    auto simulate=[&](bool exclusive,bool focused){
        Trial t(false);
        t.sample.session=session;t.sample.frame=frame;t.sample.xrTime=clock;
        t.sample.row=current==1?Native::Design:current==2?Native::Operation:Native::Unknown;
        t.sample.verifiedRootPair=stable && agreement && session!=other;
        t.sample.slotClear=space!=0;
        t.sample.exclusive=exclusive;t.sample.foreground=focused;
        if(gpu.baseline.empty())gpu.draw("control",t,-1,false);
        t.ui.input(t.sample,K::Neutral);
        const bool show=permit && exclusive && focused;
        auto out=gpu.draw(show?"entry":"hidden",t,show?1:0,false);
        if(!show)REQUIRE(out==gpu.baseline);
        REQUIRE(t.toHost.q.empty());
        return out;
    };
    if(permit){
        simulate(false,true);
        simulate(true,false);
    }
    auto proof=simulate(true,true);
    if(permit){
        std::ofstream control("control.rgba",std::ios::binary);
        std::ofstream entry("entry.rgba",std::ios::binary);
        REQUIRE(control.write(reinterpret_cast<const char*>(gpu.baseline.data()),bytes));
        REQUIRE(entry.write(reinterpret_cast<const char*>(proof.data()),bytes));
    }
    std::cout<<"WARP proof "<<(permit?"idle":"hidden")<<'\n';
}
#else
int main(int argc,char** argv){
    if(argc==4 && std::string_view(argv[1])=="--review"){
        Render gpu(false,argv[2]);
        Trial t(false);
        std::ifstream ticket(argv[3]);
        std::uint64_t tick=0;
        std::string stage;
        REQUIRE(ticket>>t.sample.frame>>tick>>stage);
        REQUIRE(t.sample.frame && tick && stage=="OPERATION");
        t.sample.exclusive=false;
        t.sample.verifiedRootPair=false;
        t.sample.slotClear=false;
        t.sample.row=Link::Row::Native::Unknown;
        gpu.draw("without-sample",t,-1);
        t.ui.input(t.sample,K::Neutral);
        REQUIRE(gpu.draw("archive",t,0)==gpu.baseline);
        std::cout<<"PASS unowned archive frame "<<t.sample.frame<<" tick "<<tick<<'\n';
        return 0;
    }
    Render gpu(argc==2 && std::string_view(argv[1])=="--dump");
    Trial t(false);
    t.key(K::Neutral);
    gpu.draw("off",t,0);
    auto tick=[&](K k){t.sample.xrTime=5000+t.sample.frame;t.key(k);};
    tick(K::Neutral);
    auto idle=gpu.draw("idle",t,1,false);
    tick(K::Up);
    gpu.draw("native-highlight",t,0,false);
    gpu.draw("selected",t,2);
    tick(K::Neutral);tick(K::Accept);tick(K::Neutral);
    t.join();
    gpu.draw("waiting-view",t,0);
    REQUIRE(t.host.publish() && t.receive()==Event::View);
    tick(K::Neutral);
    gpu.draw("occupied",t,0,true,false);
    auto disabled=gpu.draw("disabled",t,3);
    auto* lobby=t.h.gate.host(t.he);
    REQUIRE(lobby && lobby->selectMission(501) && lobby->equipHost(110,3));
    REQUIRE(t.host.publish() && t.receive()==Event::View);
    CoopPrep::Catalog own{viewer,1,A::Garage,{{210,"local",2,true}}};
    auto handle=t.prep.show(own);
    REQUIRE(handle);
    t.prep.key(handle,CoopPrep::Key::Released);
    REQUIRE(t.prep.key(handle,CoopPrep::Key::Accept));
    auto req=t.ui.equipment(handle,own);
    REQUIRE(req && t.hostPoll()==Event::Equipment && t.host.publish());
    REQUIRE(t.receive(Link::Receipt{*req,true})==Event::View);
    tick(K::Neutral);
    auto empty=gpu.draw("ready",t,3);
    REQUIRE(empty!=disabled);
    for(unsigned i=0;i<w*h;++i) if(empty[i]!=idle[i])
        REQUIRE(i%w>=292 && i%w<386 && i/w>=464 && i/w<488);
    auto vote=t.ui.ready(own);
    REQUIRE(vote);
    tick(K::Neutral);
    auto pending=gpu.draw("pending",t,3);
    REQUIRE(pending!=empty && pending!=disabled);
    REQUIRE(t.hostPoll()==Event::Ready && t.host.publish() && t.receive()==Event::View);
    REQUIRE(t.prep.waiting() && t.prep.ui().checked() && !t.prep.confirmedReady());
    tick(K::Neutral);
    REQUIRE(gpu.draw("early-view",t,3)==pending);
    REQUIRE(t.host.publish() && t.receive(Link::Receipt{*vote,true})==Event::View);
    tick(K::Neutral);
    auto confirmed=gpu.draw("checked",t,3);
    unsigned diff=0;
    for(unsigned i=0;i<w*h;++i) if(confirmed[i]!=empty[i]){
        REQUIRE(i%w>=293 && i%w<311 && i/w>=466 && i/w<484);
        ++diff;
    }
    REQUIRE(diff>12 && diff<100);
    t.sample.foreground=false;
    tick(K::Neutral);gpu.draw("focus-loss",t,0);
    t.sample.foreground=true;
    tick(K::Neutral);REQUIRE(gpu.draw("restored",t,3)==confirmed);
    lobby=t.h.gate.host(t.he);
    REQUIRE(lobby && lobby->launch(lobby->session().revision(),61));
    REQUIRE(t.host.publish() && t.receive()==Event::Staged);
    gpu.draw("staged",t,0);
    REQUIRE(t.receive()==Event::Launch);
    gpu.draw("deployed",t,0);
    std::cout<<"PASS WARP full frame, confirmation pixels="<<diff<<'\n';
}
#endif
