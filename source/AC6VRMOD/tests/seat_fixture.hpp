#pragma once
#include <d3d12.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace ac6 {
// A static pair of source textures for the headset fitting tool and its WARP test.
struct SeatFixture {
    Microsoft::WRL::ComPtr<ID3D12Resource> world,hud;

    static void separate(unsigned char* row,UINT y){
        for(UINT x=0;x<1916;++x){
            auto p=row+4*x;
            if(y>=910 && y<938 && p[0]>140 && p[0]>p[1]*2) continue;
            int bright=std::min<int>(p[1],p[2]);
            float a=std::clamp((bright-37)/36.f,0.f,1.f);
            // Reject warm scenery behind neutral lettering only in the static fixture.
            if(y>=846 && y<885 && x>171 && x<280) a=0;
            else if(bright<95) a*=std::clamp((42.f-int(p[0])+int(p[2]))/22.f,0.f,1.f);
            for(int j=0;j<3;++j) p[j]=static_cast<unsigned char>(p[j]*a);
        }
    }

    bool create(ID3D12Device* device,ID3D12CommandQueue* queue,const std::filesystem::path& dds){
        using Microsoft::WRL::ComPtr;
        if(!device || !queue || queue->GetDesc().Type!=D3D12_COMMAND_LIST_TYPE_DIRECT) return false;
        ComPtr<ID3D12Device> owner;
        if(FAILED(queue->GetDevice(IID_PPV_ARGS(&owner))) || owner.Get()!=device) return false;

        constexpr UINT side=256,width=1916,height=1080,legend=107;
        constexpr auto format=DXGI_FORMAT_R8G8B8A8_UNORM;
        constexpr UINT rowBytes=width*4,pitch=(rowBytes+255)&~255u;
        constexpr UINT offset=side*side*4;
        static_assert(offset%D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT==0);
        static_assert((side*4)%D3D12_TEXTURE_DATA_PITCH_ALIGNMENT==0);

        // Accept only the local, tightly packed DX10 reference, not arbitrary DDS layouts.
        std::ifstream file(dds,std::ios::binary|std::ios::ate);
        UINT header[37]{};
        if(!file || static_cast<std::streamoff>(file.tellg())!=std::streamoff(sizeof(header)+rowBytes*(legend+height)) ||
           !file.seekg(0) || !file.read(reinterpret_cast<char*>(header),sizeof(header)) ||
           std::memcmp(header,"DDS ",4) || header[1]!=124 || header[3]!=legend+height ||
           header[4]!=width || header[5]!=rowBytes || header[7]!=1 ||
           header[19]!=32 || std::memcmp(header+21,"DX10",4) || header[32]!=format ||
           header[33]!=D3D12_RESOURCE_DIMENSION_TEXTURE2D || header[35]!=1 ||
           !file.seekg(sizeof(header)+rowBytes*legend)) return false;

        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_UPLOAD};
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width=offset+pitch*height;
        desc.Height=desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
        desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> upload;
        if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
           D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&upload)))) return false;
        D3D12_RANGE empty{};
        void* data=nullptr;
        if(FAILED(upload->Map(0,&empty,&data))) return false;
        std::fill_n(static_cast<UINT*>(data),side*side,32u|(42u<<8)|(50u<<16)|(255u<<24));
        // Process in CPU memory to avoid reading from the write-combined upload heap.
        unsigned char row[rowBytes];
        for(UINT y=0;y<height;++y){
            if(!file.read(reinterpret_cast<char*>(row),sizeof(row))){
                upload->Unmap(0,&empty);
                return false;
            }
            separate(row,y);
            std::memcpy(static_cast<unsigned char*>(data)+offset+y*pitch,row,sizeof(row));
        }
        upload->Unmap(0,nullptr);

        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<ID3D12GraphicsCommandList> list;
        ComPtr<ID3D12Fence> fence;
        if(FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator))) ||
           FAILED(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,IID_PPV_ARGS(&list))) ||
           FAILED(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)))) return false;
        heap.Type=D3D12_HEAP_TYPE_DEFAULT;
        desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Layout=D3D12_TEXTURE_LAYOUT_UNKNOWN;
        desc.Format=format;
        auto texture=[&](ComPtr<ID3D12Resource>& target,UINT w,UINT h,UINT start,UINT stride,D3D12_RESOURCE_STATES state){
            desc.Width=w;
            desc.Height=h;
            desc.Flags=state==D3D12_RESOURCE_STATE_RENDER_TARGET?D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET:D3D12_RESOURCE_FLAG_NONE;
            if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
               D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&target)))) return false;
            D3D12_TEXTURE_COPY_LOCATION to{},from{};
            to.pResource=target.Get();
            to.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            from.pResource=upload.Get();
            from.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            from.PlacedFootprint={start,{format,w,h,1,stride}};
            list->CopyTextureRegion(&to,0,0,0,&from,nullptr);
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Transition={target.Get(),0,D3D12_RESOURCE_STATE_COPY_DEST,state};
            list->ResourceBarrier(1,&barrier);
            return true;
        };
        ComPtr<ID3D12Resource> background,instruments;
        if(!texture(background,side,side,0,side*4,D3D12_RESOURCE_STATE_PRESENT) ||
           !texture(instruments,width,height,offset,pitch,D3D12_RESOURCE_STATE_RENDER_TARGET) ||
           FAILED(list->Close())) return false;
        ID3D12CommandList* lists[]={list.Get()};
        queue->ExecuteCommandLists(1,lists);
        // A null event blocks until the fence value is reached. Keep both textures
        // and their shared upload buffer alive until that single submission finishes.
        if(FAILED(queue->Signal(fence.Get(),1)) || FAILED(fence->SetEventOnCompletion(1,nullptr)) ||
           fence->GetCompletedValue()!=1 || FAILED(device->GetDeviceRemovedReason())) return false;
        world.Swap(background);
        hud.Swap(instruments);
        return true;
    }
};
} // namespace ac6
