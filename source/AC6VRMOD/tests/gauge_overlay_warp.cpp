// Offline WARP test for the isolated two-pass AP fixture. The distance
// style here is only a 1:1 test quad, never a player/world marker packet.
#include "marker_overlay.hpp"
#include <dxgi1_4.h>
#include <iostream>
#include <filesystem>
#include <fstream>
#include <vector>
#include <cstdint>
using Microsoft::WRL::ComPtr;
using namespace ac6;
namespace fs=std::filesystem;
#define CHECK(test) do { if(!(test)){std::cerr<<"gauge test line "<<__LINE__<<": "<<#test<<"\n";return 1;} } while(false)
#define HR(call) CHECK(SUCCEEDED(call))
using Pixel=uint32_t;
constexpr UINT W=1920,H=1080,T=256,N=W*H,B=N*4;
constexpr DXGI_FORMAT format=DXGI_FORMAT_R8G8B8A8_UNORM;
int wmain(int argc,wchar_t** argv){
    CHECK(argc==3);
    std::ifstream input(argv[1],std::ios::binary);
    fs::path out=argv[2];fs::create_directories(out);
    constexpr UINT perTile=4*T*T;
    std::vector<Pixel> tile(T*T*3);
    CHECK(input.read(reinterpret_cast<char*>(tile.data()),perTile*3) && input.peek()==EOF);
    // Require a non-empty premultiplied fixture with matching supports.
    unsigned shadeCount=0, letterCount=0;
    for(UINT i=0;i<T*T;++i){
        const auto shade=tile[i],letters=tile[i+T*T],both=tile[i+2*T*T];
        if(i%T>=192 || i/T>=48)CHECK(!shade && !letters && !both);
        CHECK(!(shade&0xffffff) && bool(shade)==bool(both) &&
              (letters&0xffffff)==(both&0xffffff) && (!letters || shade));
        shadeCount+=bool(shade);letterCount+=bool(letters);
    }
    CHECK(shadeCount && letterCount && letterCount<shadeCount && shadeCount<=8192);
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> warp;
    ComPtr<ID3D12Device> dev;
    HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
    HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&dev)));
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12GraphicsCommandList> cmd;
    D3D12_COMMAND_QUEUE_DESC q{};
    HR(dev->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
    HR(dev->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&alloc)));
    HR(dev->CreateCommandList(0,q.Type,alloc.Get(),nullptr,IID_PPV_ARGS(&cmd)));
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
    unsigned worst=0;
    for(unsigned n=0;n<24;++n){
        if(n){HR(alloc->Reset());HR(cmd->Reset(alloc.Get(),nullptr));}
        Pair pair{};pair.time=n+1;
        for(unsigned e=0;e<2;++e){
            auto& camera=pair.eye[e];camera.r=.4f;camera.l=-.4f;camera.u=.27f;camera.d=-.27f;
            camera.optical.position={e?.032f:-.032f,0,0};
        }
        Rect uv{0,0,192.f/T,48.f/T};
        WorldMarker mark{MarkerKind::distance,1,{0,0,9.6f},{pair.time,uv,{true,true}}};
        MarkerFrame frame;frame.build(pair,std::array{mark});
        constexpr UINT base[]={0xff000000,0xffffffff,0xff937459,0xff0000ff,0xff00ff00,0xffff0000};
        UINT bg=base[n/4],mode=n%4;
        float clear[4]{};
        for(UINT i=0;i<4;++i)clear[i]=float((bg>>(8*i))&255)/255;
        for(UINT e=0;e<2;++e){
            cmd->ClearRenderTargetView(handle[e],clear,0,nullptr);
            auto plot=[&](UINT j){
                auto gpu=descriptors->GetGPUDescriptorHandleForHeapStart();gpu.ptr+=j*pitch;
                return overlay.record(cmd.Get(),handle[e],W,H,{pair.time,descriptors.Get(),gpu},frame,pair.time,e);
            };
            if(mode<3){CHECK(plot(mode));}else{CHECK(plot(0));CHECK(plot(1));}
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
                int x=int(i%W)-864+(e?8:-8),y=int(i/W)-516;
                auto observed=pixels[e*N+i];
                if(x<0 || y<0 || x>=192 || y>=48){CHECK(observed==bg);continue;}
                const auto layer=(mode==3?2:mode)*T*T+y*T+x;
                Pixel p=tile[layer];
                CHECK((observed>>24)==255);
                changed[e]+=observed!=bg;
                if(!p){CHECK(observed==bg);continue;}
                for(int k:{0,8,16}){
                    auto expected=int((p>>k)&255)+int((((bg>>k)&255)*(255-(p>>24))+127)/255);
                    auto delta=unsigned(abs(int((observed>>k)&255)-expected));
                    CHECK(delta<=1);maxDelta=std::max(maxDelta,delta);
                }
            }
            if(n<12){
                std::ofstream file(out/(std::to_string(n)+"-"+std::to_string(e)+".rgba"),std::ios::binary);
                for(unsigned y=516;y<564;++y)
                    CHECK(file.write(reinterpret_cast<const char*>(pixels+e*N+y*W+848),224*4));
            }
        }
        CHECK(changed[0]==changed[1]);
        worst=std::max(worst,maxDelta);
        std::cout<<"WARP bg="<<n/4<<" mode="<<mode<<" changes="<<changed[0]<<","<<changed[1]<<" maxError="<<maxDelta<<" outside=0\n";
        read->Unmap(0,nullptr);
    }
    std::cout<<"PASS 48 eye outputs, worst="<<worst<<"/255\n";
    return 0;
}
