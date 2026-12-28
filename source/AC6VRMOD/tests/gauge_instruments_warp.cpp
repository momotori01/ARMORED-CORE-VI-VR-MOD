// Offline WARP test for the isolated EN, AP label and AP bar fixture. The distance
// style here is only a 1:1 test quad, never a player/world marker packet.
#include "marker_overlay.hpp"
#include <dxgi1_4.h>
#include <iostream>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>
#include <cstdint>
using Microsoft::WRL::ComPtr;
using namespace ac6;
namespace fs=std::filesystem;
#define CHECK(test) do { if(!(test)){std::cerr<<"gauge test line "<<__LINE__<<": "<<#test<<"\n";return 1;} } while(false)
#define HR(call) CHECK(SUCCEEDED(call))
using Pixel=uint32_t;
constexpr UINT W=1920,H=1080,T=640,N=W*H,B=N*4;
constexpr DXGI_FORMAT format=DXGI_FORMAT_R8G8B8A8_UNORM;
// Serialize a tiny sparse pattern through the real joint reader. Keep
// coloured sentinels in the holes and on both sides of scanline boundaries.
static void syntheticFixture(std::ostream& out){
    const uint32_t positions[]{0,1,4,W-1,W,W+3,W+4,N-1};
    const uint32_t frame=19,count=UINT(std::size(positions));
    const int64_t qpc=9876543210ll;
    out.write("AC6GQ001",8);
    out.write(reinterpret_cast<const char*>(&frame),4);
    out.write(reinterpret_cast<const char*>(&qpc),8);
    out.write(reinterpret_cast<const char*>(&count),4);
    std::vector<Pixel> tile(3*T*T);
    const UINT a=21*T+100;
    tile[a]=0x80402010;tile[a+1]=0xff058040;tile[a+T]=0x45000000;
    tile[T*T+a]=0x60201030;tile[T*T+a+3]=0x9f646464;
    tile[2*T*T+a]=0x70403020;tile[2*T*T+a+5]=0xcd323211;
    out.write(reinterpret_cast<const char*>(tile.data()),tile.size()*sizeof(Pixel));
    std::vector<Pixel> surface(2*N,0x56341209);
    std::fill(surface.begin()+N,surface.end(),0x98765432);
    for(auto i:positions){
        surface[i]=i==4?0u:0x00101010u; // a white-only attenuation witness
        surface[i+N]=i==4?0x70707070u:0x707f7f7fu;
    }
    out.write(reinterpret_cast<const char*>(surface.data()),surface.size()*sizeof(Pixel));
    out.write(reinterpret_cast<const char*>(positions),sizeof(positions));
}
int wmain(int argc,wchar_t** argv){
    const bool synthetic=argc==2 && std::wstring(argv[1])==L"--synthetic";
    const bool joint=synthetic || (argc==4 && std::wstring(argv[3])==L"--joint");
    CHECK(argc==3 || joint);
    std::ifstream fileInput;
    std::stringstream fixture;
    fs::path out;
    if(synthetic){
        syntheticFixture(fixture);
        CHECK(fixture);
    }else{
        fileInput.open(argv[1],std::ios::binary);
        CHECK(fileInput);
        out=argv[2];fs::create_directories(out);
    }
    std::istream& input=synthetic?static_cast<std::istream&>(fixture):fileInput;
    constexpr UINT perTile=4*T*T;
    std::vector<Pixel> tile(T*T*3);
    std::vector<Pixel> flat;
    std::vector<D3D12_RECT> runs;
    std::vector<bool> mask;
    uint32_t frame{},count{};
    int64_t qpc{};
    if(joint){
        char label[8];
        CHECK(input.read(label,8) && !memcmp(label,"AC6GQ001",8));
        CHECK(input.read(reinterpret_cast<char*>(&frame),4) && frame);
        CHECK(input.read(reinterpret_cast<char*>(&qpc),8) && qpc>0);
        CHECK(input.read(reinterpret_cast<char*>(&count),4) && count && count<=65536);
    }
    CHECK(input.read(reinterpret_cast<char*>(tile.data()),perTile*3));
    if(joint){
        flat.resize(2*N);
        CHECK(input.read(reinterpret_cast<char*>(flat.data()),2*B));
        mask.resize(N);
        uint32_t previous=0;
        for(unsigned j=0;j<count;++j){
            uint32_t i;
            CHECK(input.read(reinterpret_cast<char*>(&i),4) && i<N && (!j || i>previous));
            CHECK(flat[i] || flat[i+N]!=0xffffffffu);
            previous=i;
            mask[i]=true;
            LONG x=i%W,y=i/W;
            // Every run contains only adjacent measured samples in a single row.
            if(!runs.empty() && runs.back().top==y && runs.back().right==x)++runs.back().right;
            else runs.push_back({x,y,x+1,y+1});
        }
    }
    CHECK(input.peek()==EOF);
    if(synthetic)CHECK(count==8 && runs.size()==6 && mask[W-1] && mask[W] && !mask[W+1]);
    for(UINT j=0;j<3;++j){
        unsigned ink=0;
        for(UINT i=0;i<T*T;++i){
            Pixel v=tile[j*T*T+i];
            if(i/T>=64)CHECK(!v);
            ink+=bool(v&0xffffff);
        }
        CHECK(ink>0);
    }
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> warp;
    ComPtr<ID3D12Device> dev;
    HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
    HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&dev)));
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12GraphicsCommandList> cmd;
    D3D12_COMMAND_QUEUE_DESC queueDesc{};
    HR(dev->CreateCommandQueue(&queueDesc,IID_PPV_ARGS(&queue)));
    HR(dev->CreateCommandAllocator(queueDesc.Type,IID_PPV_ARGS(&alloc)));
    HR(dev->CreateCommandList(0,queueDesc.Type,alloc.Get(),nullptr,IID_PPV_ARGS(&cmd)));
    auto create=[&](ID3D12Resource** out,D3D12_HEAP_TYPE heap,UINT w,UINT h,
                    D3D12_RESOURCE_STATES state,D3D12_RESOURCE_FLAGS flags=D3D12_RESOURCE_FLAG_NONE){
        bool tex=heap==D3D12_HEAP_TYPE_DEFAULT;
        D3D12_HEAP_PROPERTIES props{};
        props.Type=heap;
        D3D12_RESOURCE_DESC d{};
        d.Dimension=tex?D3D12_RESOURCE_DIMENSION_TEXTURE2D:D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width=w;d.Height=h;
        d.DepthOrArraySize=d.MipLevels=1;
        d.SampleDesc.Count=1;
        d.Layout=tex?D3D12_TEXTURE_LAYOUT_UNKNOWN:D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        d.Format=tex?format:DXGI_FORMAT_UNKNOWN;
        d.Flags=flags;
        return dev->CreateCommittedResource(&props,D3D12_HEAP_FLAG_NONE,&d,state,nullptr,IID_PPV_ARGS(out));
    };
    ComPtr<ID3D12Resource> atlas[3],rt[2],up,read;
    HR(create(&up,D3D12_HEAP_TYPE_UPLOAD,3*perTile,1,D3D12_RESOURCE_STATE_GENERIC_READ));
    HR(create(&read,D3D12_HEAP_TYPE_READBACK,2*B,1,D3D12_RESOURCE_STATE_COPY_DEST));
    for(auto& tex:atlas)HR(create(&tex,D3D12_HEAP_TYPE_DEFAULT,T,T,D3D12_RESOURCE_STATE_COPY_DEST));
    D3D12_DESCRIPTOR_HEAP_DESC desc{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,2};
    ComPtr<ID3D12DescriptorHeap> heap;
    HR(dev->CreateDescriptorHeap(&desc,IID_PPV_ARGS(&heap)));
    D3D12_CPU_DESCRIPTOR_HANDLE handle[2]{};
    for(UINT i=0;i<2;++i){
        HR(create(&rt[i],D3D12_HEAP_TYPE_DEFAULT,W,H,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET));
        handle[i]=heap->GetCPUDescriptorHandleForHeapStart();
        handle[i].ptr+=i*dev->GetDescriptorHandleIncrementSize(desc.Type);
        dev->CreateRenderTargetView(rt[i].Get(),nullptr,handle[i]);
    }
    void* mem=nullptr;
    HR(up->Map(0,nullptr,&mem));
    memcpy(mem,tile.data(),3*perTile);
    up->Unmap(0,nullptr);
    auto transition=[&](ID3D12Resource* tex,D3D12_RESOURCE_STATES before,D3D12_RESOURCE_STATES after){
        D3D12_RESOURCE_BARRIER b{};b.Transition={tex,0,before,after};
        cmd->ResourceBarrier(1,&b);
    };
    auto copy=[&](ID3D12Resource* tex,UINT offset,UINT w,UINT h,bool upload){
        D3D12_TEXTURE_COPY_LOCATION texture{},buffer{};
        texture.pResource=tex;buffer.pResource=upload?up.Get():read.Get();
        buffer.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        buffer.PlacedFootprint={offset,{tex->GetDesc().Format,w,h,1,w*4}};
        if(upload)cmd->CopyTextureRegion(&texture,0,0,0,&buffer,nullptr);
        else cmd->CopyTextureRegion(&buffer,0,0,0,&texture,nullptr);
    };
    ComPtr<ID3D12DescriptorHeap> descriptors;
    D3D12_DESCRIPTOR_HEAP_DESC srv{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,3,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    HR(dev->CreateDescriptorHeap(&srv,IID_PPV_ARGS(&descriptors)));
    auto client=descriptors->GetCPUDescriptorHandleForHeapStart();
    auto pitch=dev->GetDescriptorHandleIncrementSize(srv.Type);
    for(UINT j=0;j<3;++j){
        copy(atlas[j].Get(),j*perTile,T,T,true);
        transition(atlas[j].Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        dev->CreateShaderResourceView(atlas[j].Get(),nullptr,client);client.ptr+=pitch;
    }
    ComPtr<ID3D12Fence> fence;
    HR(dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
    MarkerOverlay overlay;CHECK(overlay.init(dev.Get(),format));
    unsigned worst=0,verified[2]{};
    for(unsigned n=0;n<24;++n){
        if(n){HR(alloc->Reset());HR(cmd->Reset(alloc.Get(),nullptr));}
        Pair pair{};pair.time=n+1;
        for(unsigned e=0;e<2;++e){
            auto& camera=pair.eye[e];camera.r=.5f;camera.l=-.5f;camera.u=.5f;camera.d=-.5f;
            camera.optical.position={e?.032f:-.032f,0,0};
        }
        Rect uv{0,0,640.f/T,64.f/T};
        WorldMarker mark{MarkerKind::distance,1,{0,0,32.f},{pair.time,uv,{true,true}}};
        MarkerFrame markers;markers.build(pair,std::array{mark});
        constexpr UINT base[]={0xff000000,0xffffffff,0xff937459,0xff0000ff,0xff00ff00,0xffff0000};
        UINT bg=base[n/4],mode=n%4;
        float clear[4]{};
        for(UINT i=0;i<4;++i)clear[i]=float((bg>>(8*i))&255)/255;
        for(UINT e=0;e<2;++e){
            cmd->ClearRenderTargetView(handle[e],clear,0,nullptr);
            D3D12_VIEWPORT viewport{960.f-4000.f,540.f-32.f/.024f,8000.f,64.f/.024f,0.f,1.f};
            D3D12_RECT sc{0,0,W,H};
            cmd->RSSetViewports(1,&viewport);
            cmd->RSSetScissorRects(1,&sc);
            auto plot=[&](UINT j){
                auto gpu=descriptors->GetGPUDescriptorHandleForHeapStart();gpu.ptr+=j*pitch;
                return overlay.record(cmd.Get(),handle[e],W,H,{pair.time,descriptors.Get(),gpu},markers,pair.time,e,true);
            };
            if(mode<3){CHECK(plot(mode));}else{CHECK(plot(1));CHECK(plot(2));}
            transition(rt[e].Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
            copy(rt[e].Get(),e*B,W,H,false);
            transition(rt[e].Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
        }
        HR(cmd->Close());
        ID3D12CommandList* lists[]={cmd.Get()};queue->ExecuteCommandLists(1,lists);
        HR(queue->Signal(fence.Get(),n+1));HR(fence->SetEventOnCompletion(n+1,nullptr));
        HR(dev->GetDeviceRemovedReason());HR(read->Map(0,nullptr,&mem));
        const Pixel* pixels=static_cast<Pixel*>(mem);
        unsigned maxDelta=0, changed[2]{};
        for(UINT e=0;e<2;++e){
            for(UINT i=0;i<N;++i){
                int x=int(i%W)-640+(e?8:-8),y=int(i/W)-508;
                auto observed=pixels[e*N+i];
                if(x<0 || y<0 || x>=640 || y>=64){CHECK(observed==bg);continue;}
                const auto layer=(mode==3?1:mode)*T*T+y*T+x;
                Pixel p=tile[layer],q=mode==3?tile[layer+T*T]:0;
                CHECK((observed>>24)==255);
                changed[e]+=observed!=bg;
                if(!p && !q){CHECK(observed==bg);continue;}
                for(int k:{0,8,16}){
                    auto expected=int((p>>k)&255)+int((((bg>>k)&255)*(255-(p>>24))+127)/255);
                    expected=std::min(expected,255);
                    expected=std::min(255,int((q>>k)&255)+(expected*(255-int(q>>24))+127)/255);
                    auto delta=unsigned(abs(int((observed>>k)&255)-expected));
                    CHECK(delta<=1);maxDelta=std::max(maxDelta,delta);
                }
            }
            verified[e]|=1u<<n;
            if(!synthetic && n<12){
                std::ofstream file(out/(std::to_string(n)+"-"+std::to_string(e)+".rgba"),std::ios::binary);
                for(unsigned y=508;y<572;++y)
                    CHECK(file.write(reinterpret_cast<const char*>(pixels+e*N+y*W+624),672*4));
            }
        }
        CHECK(changed[0]==changed[1]);
        worst=std::max(worst,maxDelta);
        std::cout<<"WARP bg="<<n/4<<" mode="<<mode<<" changes="<<changed[0]<<","<<changed[1]<<" maxError="<<maxDelta<<" outside=0\n";
        read->Unmap(0,nullptr);
    }
    std::cout<<"PASS 48 eye outputs, worst="<<worst<<"/255\n";
    if(synthetic)CHECK(verified[0] && verified[1] && joint);
    if(!joint)return 0;
    // All source mutation here is confined to two WARP render targets. Use
    // the ordinary black/white clear values, never a sampled background.
    up.Reset();
    HR(create(&up,D3D12_HEAP_TYPE_UPLOAD,2*B,1,D3D12_RESOURCE_STATE_GENERIC_READ));
    HR(up->Map(0,nullptr,&mem));memcpy(mem,flat.data(),2*B);up->Unmap(0,nullptr);
    constexpr unsigned all=(1u<<24)-1;
    struct Case{unsigned left,right;uint32_t frame;int64_t qpc;const char* name;bool approved;};
    const Case cases[]{
        {0,0,frame,qpc,"missing-both",false},
        {verified[0]&~1u,verified[1],frame,qpc,"partial-EN",false},
        {verified[0],0,frame,qpc,"missing-right",false},
        {0,verified[1],frame,qpc,"missing-left",false},
        {verified[0],verified[1]&~8u,frame,qpc,"partial-AP",false},
        {verified[0],verified[1],frame-1,qpc,"stale-frame",false},
        {verified[0],verified[1],frame,qpc-1,"stale-qpc",false},
        {verified[0],verified[1],frame,qpc,"complete",true}};
    UINT64 ticket=24;
    for(const auto& c:cases){
        HR(alloc->Reset());HR(cmd->Reset(alloc.Get(),nullptr));
        const bool restore=c.left==all && c.right==all && c.frame==frame && c.qpc==qpc;
        CHECK(restore==c.approved);
        for(UINT i=0;i<2;++i){
            transition(rt[i].Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_DEST);
            copy(rt[i].Get(),B*i,W,H,true);
            transition(rt[i].Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_RENDER_TARGET);
            if(restore){
                float v=float(i),clear[]{v,v,v,v};
                cmd->ClearRenderTargetView(handle[i],clear,UINT(runs.size()),runs.data());
            }
            transition(rt[i].Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
            copy(rt[i].Get(),B*i,W,H,false);
            transition(rt[i].Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
        }
        HR(cmd->Close());
        ID3D12CommandList* lists[]={cmd.Get()};queue->ExecuteCommandLists(1,lists);
        HR(queue->Signal(fence.Get(),++ticket));HR(fence->SetEventOnCompletion(ticket,nullptr));
        HR(dev->GetDeviceRemovedReason());HR(read->Map(0,nullptr,&mem));
        const auto pixels=static_cast<const Pixel*>(mem);
        unsigned changes=0;
        for(UINT i=0;i<N;++i){
            const bool erase=c.approved && mask[i];
            CHECK(pixels[i]==(erase?0u:flat[i]));
            CHECK(pixels[N+i]==(erase?0xffffffffu:flat[N+i]));
            changes+=pixels[i]!=flat[i] || pixels[N+i]!=flat[N+i];
        }
        read->Unmap(0,nullptr);
        CHECK(changes==(c.approved?count:0));
        std::cout<<"WARP F"<<frame<<" "<<c.name<<" runs="<<runs.size()<<" changes="<<changes
                 <<" preserved="<<N-changes<<" outside=0\n";
    }
    if(synthetic)std::cout<<"PASS synthetic joint WARP: 7 vetoes, exact dual restoration, sentinels intact\n";
    return 0;
}
