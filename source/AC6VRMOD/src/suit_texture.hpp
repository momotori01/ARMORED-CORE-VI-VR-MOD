#pragma once
#include "stereo.hpp"
#include <d3d12.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <wrl/client.h>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <utility>
#include <vector>

namespace ac6 {
// The pictures of the pilot's suit. AC6UV001: 1024, RGBA8, the smaller levels made here. AC6UV002: 4096 or 2048, BC7 with
// all levels, for a pixel of the eye is .15 mm of the cloth at the chest and one of the first kind was 1 mm.
struct SuitTexture {
    Microsoft::WRL::ComPtr<ID3D12Resource> texture,upload;

    bool open(ID3D12Device* d,const std::filesystem::path& file,std::vector<XrVector2f>& uv,unsigned count){
        static_assert(sizeof(XrVector2f)==8);
        if(!d || !count || count>150000) return false;
        std::ifstream in(file,std::ios::binary|std::ios::ate);
        const auto length=in?static_cast<std::streamoff>(in.tellg()):std::streamoff(0);
        const auto uvBytes=count*sizeof(XrVector2f);
        char tag[8];
        uint32_t vertices{};
        if(!in || !in.seekg(0) || !in.read(tag,8) || !in.read(reinterpret_cast<char*>(&vertices),4) || vertices!=count) return false;
        const bool packed=!std::memcmp(tag,"AC6UV002",8);
        if(!packed && std::memcmp(tag,"AC6UV001",8)) return false;
        std::vector<XrVector2f> coords(count);
        if(!in.read(reinterpret_cast<char*>(coords.data()),uvBytes)) return false;
        for(auto p:coords) if(!(std::abs(p.x)<=1024 && std::abs(p.y)<=1024)) return false;

        SuitTexture next;
        next.format=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        if(packed){
            uint32_t head[3]{}; // side, levels, 98: BC7
            if(!in.read(reinterpret_cast<char*>(head),sizeof(head)) || head[2]!=98 ||
               !((head[0]==4096 && head[1]==13) || (head[0]==2048 && head[1]==12))) return false;
            next.side=head[0];next.mips=head[1];next.format=DXGI_FORMAT_BC7_UNORM_SRGB;
        }
        const UINT side=next.side,mips=next.mips;
        std::streamoff body=0;
        if(packed) for(UINT i=0;i<mips;++i){const std::streamoff b=(std::max)(1u,(side>>i)/4);body+=layers*b*b*16;}
        else body=std::streamoff(layers)*side*side*4;
        if(length!=std::streamoff(12+uvBytes+(packed?12:0))+body) return false;

        D3D12_RESOURCE_DESC desc{};
        desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width=desc.Height=side;
        desc.DepthOrArraySize=layers;
        desc.MipLevels=UINT16(mips);
        desc.Format=next.format;
        desc.SampleDesc.Count=1;
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        if(FAILED(d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
           D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&next.texture)))) return false;
        UINT64 bytes{};
        UINT rows[layers*most];
        UINT64 sizes[layers*most];
        d->GetCopyableFootprints(&desc,0,layers*mips,0,next.layout,rows,sizes,&bytes);
        if(!bytes || bytes>72u*1024*1024) return false;
        desc={};
        desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width=bytes;
        desc.Height=desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
        desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        heap.Type=D3D12_HEAP_TYPE_UPLOAD;
        if(FAILED(d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
           D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&next.upload)))) return false;
        D3D12_RANGE empty{};
        void* mapped=nullptr;
        if(FAILED(next.upload->Map(0,&empty,&mapped))) return false;
        const auto start=static_cast<unsigned char*>(mapped);
        std::vector<unsigned char> image(packed?0:size_t(side)*side*4);
        for(UINT slice=0;slice<layers;++slice){
            if(!packed) in.read(reinterpret_cast<char*>(image.data()),std::streamsize(image.size()));
            for(UINT level=0;level<mips;++level){
                const UINT i=slice*mips+level;
                const auto& fp=next.layout[i];
                auto dst=start+fp.Offset;
                if(packed){ // the smaller levels are in the file
                    for(UINT y=0;y<rows[i];++y)
                        in.read(reinterpret_cast<char*>(dst+size_t(y)*fp.Footprint.RowPitch),std::streamsize(sizes[i]));
                    continue;
                }
                const UINT n=side>>level;
                for(UINT y=0;y<n;++y) std::memcpy(dst+size_t(y)*fp.Footprint.RowPitch,image.data()+size_t(y)*n*4,n*4);
                if(n>1) halve(image.data(),n);
            }
        }
        next.upload->Unmap(0,nullptr);
        if(!in) return false;
        *this=std::move(next);
        uv.swap(coords);
        return true;
    }

    void copy(ID3D12GraphicsCommandList* list){
        if(!list || !texture || copied) return;
        D3D12_TEXTURE_COPY_LOCATION src{},dst{};
        src.pResource=upload.Get();
        src.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.pResource=texture.Get();
        dst.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        for(UINT i=0;i<layers*mips;++i){
            src.PlacedFootprint=layout[i];
            dst.SubresourceIndex=i;
            list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
        }
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Transition={texture.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                            D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
        list->ResourceBarrier(1,&barrier);
        copied=true;
    }

    // Once a picture: when the copy is long done, what it was made from (64 MB) goes.
    void trim(){if(copied && upload && ++age>60) upload.Reset();}
    DXGI_FORMAT pixels() const {return format;}
    UINT levels() const {return mips;}

private:
    static constexpr UINT layers=3,most=13;
    UINT side=1024,mips=11,age{};
    DXGI_FORMAT format=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout[layers*most]{};
    bool copied{};

    struct Transfer {
        unsigned linear[256];
        unsigned char srgb[4096];
        Transfer(){
            for(unsigned i=0;i<256;++i){
                double s=i/255.;
                double t=s<=.04045?s/12.92:std::pow((s+.055)/1.055,2.4);
                linear[i]=unsigned(t*4095+.5);
            }
            for(unsigned i=0;i<4096;++i){
                double t=i/4095.;
                double s=t<=.0031308?12.92*t:1.055*std::pow(t,1/2.4)-.055;
                srgb[i]=static_cast<unsigned char>(s*255+.5);
            }
        }
    };
    static void halve(unsigned char* data,UINT n){
        static const Transfer lut;
        auto out=data;
        for(UINT y=0;y<n;y+=2) for(UINT x=0;x<n;x+=2){
            auto a=data+4*(y*n+x),b=a+4*n;
            for(UINT c=0;c<3;++c){
                unsigned sum=lut.linear[a[c]]+lut.linear[a[4+c]]+lut.linear[b[c]]+lut.linear[b[4+c]];
                out[c]=lut.srgb[(sum+2)/4];
            }
            out[3]=static_cast<unsigned char>((a[3]+a[7]+b[3]+b[7]+2)/4);
            out+=4;
        }
    }
};
} // namespace ac6
