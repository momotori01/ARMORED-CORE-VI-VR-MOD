// Exercise the existing XR quad overlay with synthetic pixels on WARP.
// No game, window, headset, deployment, source-image capture or GPU hardware.
#include "panel_mask.hpp"
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <cstdint>
#include <cstdio>
#include <vector>

using Microsoft::WRL::ComPtr;
#define REQUIRE(x) do { if(!(x)){std::fprintf(stderr,"FAIL line %d\n",__LINE__);return false;} } while(0)
#define HR(expr) REQUIRE(SUCCEEDED(expr))

static bool check(ID3D12Device* d,ID3D12CommandQueue* queue,UINT w,UINT h,bool exclusive){
    constexpr auto fmt=DXGI_FORMAT_R8G8B8A8_UNORM;
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC t{};
    t.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    t.Width=w;t.Height=h;t.DepthOrArraySize=t.MipLevels=1;t.SampleDesc.Count=1;
    t.Format=fmt;t.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    ComPtr<ID3D12Resource> quad,read;
    HR(d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&t,D3D12_RESOURCE_STATE_RENDER_TARGET,
                                  nullptr,IID_PPV_ARGS(&quad)));
    D3D12_TEXTURE_COPY_LOCATION dst{},src{};
    dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    UINT64 size{};
    d->GetCopyableFootprints(&t,0,1,0,&dst.PlacedFootprint,nullptr,nullptr,&size);
    t.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
    t.Width=size;t.Height=1;t.Format=DXGI_FORMAT_UNKNOWN;t.Flags=D3D12_RESOURCE_FLAG_NONE;
    t.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    heap.Type=D3D12_HEAP_TYPE_READBACK;
    HR(d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&t,D3D12_RESOURCE_STATE_COPY_DEST,
                                  nullptr,IID_PPV_ARGS(&read)));
    ComPtr<ID3D12DescriptorHeap> views;
    D3D12_DESCRIPTOR_HEAP_DESC desc{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,1};
    HR(d->CreateDescriptorHeap(&desc,IID_PPV_ARGS(&views)));
    auto view=views->GetCPUDescriptorHandleForHeapStart();
    d->CreateRenderTargetView(quad.Get(),nullptr,view);
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    HR(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator)));
    HR(d->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,IID_PPV_ARGS(&list)));
    // A white sentinel at every position models unknown foreground ink.
    constexpr float white[]={1,1,1,1};
    list->ClearRenderTargetView(view,white,0,nullptr);
    ac6::PanelMask mask;
    mask.prepare(w,h);
    ervr::BlitParams params{};
    if(exclusive){
        mask.bind(params);
        REQUIRE(params.overlay && params.context);
        params.overlay(params.context,list.Get(),view,0);
    }
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Transition={quad.Get(),0,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE};
    list->ResourceBarrier(1,&barrier);
    src.pResource=quad.Get();dst.pResource=read.Get();
    list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
    HR(list->Close());
    ID3D12CommandList* commands[]={list.Get()};
    queue->ExecuteCommandLists(1,commands);
    ComPtr<ID3D12Fence> fence;
    HR(d->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
    HR(queue->Signal(fence.Get(),1));
    HR(fence->SetEventOnCompletion(1,nullptr));
    HR(d->GetDeviceRemovedReason());
    std::vector<unsigned char> expected(size_t(w)*h);
    REQUIRE(mask.boxes.size()==7);
    unsigned cleared=0;
    if(exclusive) for(auto box:mask.boxes){
        REQUIRE(box.left>=0 && box.right<=LONG(w) && box.top>=LONG(720*h/1080) && box.bottom<=LONG(h));
        REQUIRE(box.left<box.right && box.top<box.bottom);
        for(LONG y=box.top;y<box.bottom;y++)for(LONG x=box.left;x<box.right;x++){
            auto& cell=expected[size_t(y)*w+x];
            REQUIRE(!cell);
            cell=1;
            ++cleared;
        }
    }
    if(exclusive) REQUIRE(cleared>0);
    void* mapped{};
    HR(read->Map(0,nullptr,&mapped));
    for(UINT y=0;y<h;y++){
        auto p=reinterpret_cast<const uint32_t*>(static_cast<const char*>(mapped)+y*dst.PlacedFootprint.Footprint.RowPitch);
        for(UINT x=0;x<w;x++) REQUIRE(p[x]==(expected[size_t(y)*w+x]?0u:0xffffffffu));
    }
    read->Unmap(0,nullptr);
    std::printf("%u\t%u\t%u\t%u",w,h,unsigned(exclusive),cleared);
    for(auto b:mask.boxes)std::printf("\t%ld,%ld,%ld,%ld",b.left,b.top,b.right,b.bottom);
    std::puts("");
    return true;
}

static bool test(){
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)));
    HR(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
    D3D12_COMMAND_QUEUE_DESC q{};
    HR(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
    for(UINT h:{360u,450u,576u,648u,720u,1080u,1440u,2160u})for(bool exclusive:{false,true})
        REQUIRE(check(device.Get(),queue.Get(),h*16/9,h,exclusive));
    return true;
}
int main(){return test()?0:1;}
