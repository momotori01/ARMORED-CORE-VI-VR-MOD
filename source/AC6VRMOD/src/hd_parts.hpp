#pragma once
#include "hd_cache.hpp"
#include <d3d12.h>
#include <wrl/client.h>
#include <reshade.hpp>
#include <atomic>
#include <mutex>
#include <memory>
#include <string>

// Only the SRV for a matched, immutable AC part is different. In
// particular the game opens its own archives and owns its resource,
// its upload buffer, descriptor layout and command list as usual.
namespace ac6::finer {
using Microsoft::WRL::ComPtr;
namespace api=reshade::api;
inline Index index;
inline fs::path directory;
inline std::once_flag indexed;
inline std::atomic<bool> ready{};
inline std::atomic<unsigned> loaded{},shown{},missed{};
inline std::mutex transfer;
inline constexpr GUID attachment={0xba9522e9,0xd7ef,0x4709,{0xad,0x00,0x25,0x90,0x09,0xf8,0x64,0x14}};
inline thread_local bool internal=false;
struct Inside {
    Inside(){internal=true;}
    ~Inside(){internal=false;}
};
inline void init(api::device* d) noexcept try {
    if(d->get_api()!=api::device_api::d3d12)return;
    std::call_once(indexed,[]{
        unsigned ignored=0;
        for(const auto& entry:fs::directory_iterator(directory)){
            if(entry.path().extension()!=L".ac6hd" || !entry.is_regular_file())continue;
            if(!index.add(entry.path()))++ignored;
        }
        LOGI("Fine parts: cache 3, %zu images, %u ignored",index.entries.size(),ignored);
        ready.store(!index.entries.empty(),std::memory_order_release);
    });
}catch(...){ LOGW("Fine parts: index unavailable, keeping the original textures"); }
inline void report(api::device*) noexcept {
    LOGI("Fine parts: %u uploads, %u views, %u unavailable",loaded.load(),shown.load(),missed.load());
}
// A self-contained copy. Do not enqueue copies or barriers on the game's
// list, or depend on its recording order. The copy queue promotes COMMON
// to COPY_DEST and it decays to COMMON at completion. The texture is only
// visible after its fence. No device/queue is retained by the cache.
inline ComPtr<ID3D12Resource> make(ID3D12Device* device,const Level& l,const std::vector<unsigned char>& data){
    if(!l.valid() || data.size()!=l.bytes)return {};
    auto alloc=[&](D3D12_HEAP_TYPE type,const D3D12_RESOURCE_DESC& desc,D3D12_RESOURCE_STATES start){
        D3D12_HEAP_PROPERTIES heap{};heap.Type=type;
        heap.CreationNodeMask=heap.VisibleNodeMask=1;
        ComPtr<ID3D12Resource> res;
        if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,start,nullptr,IID_PPV_ARGS(&res))))res.Reset();
        return res;
    };
    D3D12_RESOURCE_DESC tex{};
    tex.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    tex.Width=2*l.width;tex.Height=2*l.height;tex.Format=DXGI_FORMAT(l.format);
    tex.MipLevels=UINT16(l.mips+1);tex.DepthOrArraySize=1;tex.SampleDesc.Count=1;
    auto result=alloc(D3D12_HEAP_TYPE_DEFAULT,tex,D3D12_RESOURCE_STATE_COMMON);
    if(!result)return {};
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout[13]{};
    UINT rows[13]{};UINT64 widths[13]{},total{};
    device->GetCopyableFootprints(&tex,0,tex.MipLevels,0,layout,rows,widths,&total);
    if(!total || total>(32ull<<20))return {};
    for(UINT i=0;i<tex.MipLevels;++i){
        if(rows[i]!=l.rows(i) || widths[i]!=l.rowBytes(i) || layout[i].Footprint.RowPitch<widths[i] ||
           layout[i].Offset+uint64_t(rows[i]-1)*layout[i].Footprint.RowPitch+widths[i]>total)return {};
    }
    D3D12_RESOURCE_DESC buffer{};
    buffer.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;buffer.Width=total;
    buffer.SampleDesc.Count=buffer.Height=buffer.DepthOrArraySize=buffer.MipLevels=1;
    buffer.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    auto stage=alloc(D3D12_HEAP_TYPE_UPLOAD,buffer,D3D12_RESOURCE_STATE_GENERIC_READ);
    if(!stage)return {};
    D3D12_RANGE none{};unsigned char* p=nullptr;
    if(FAILED(stage->Map(0,&none,reinterpret_cast<void**>(&p))))return {};
    size_t pos=0;
    for(UINT i=0;i<tex.MipLevels;++i)for(UINT y=0;y<rows[i];++y){
        std::memcpy(p+layout[i].Offset+y*layout[i].Footprint.RowPitch,data.data()+pos,widths[i]);
        pos+=widths[i];
    }
    stage->Unmap(0,nullptr);
    if(pos!=data.size())return {};
    D3D12_COMMAND_QUEUE_DESC qc{};qc.Type=D3D12_COMMAND_LIST_TYPE_COPY;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> pool;
    ComPtr<ID3D12GraphicsCommandList> work;
    ComPtr<ID3D12Fence> fence;
    if(FAILED(device->CreateCommandQueue(&qc,IID_PPV_ARGS(&queue))) ||
       FAILED(device->CreateCommandAllocator(qc.Type,IID_PPV_ARGS(&pool))) ||
       FAILED(device->CreateCommandList(0,qc.Type,pool.Get(),nullptr,IID_PPV_ARGS(&work))) ||
       FAILED(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence))))return {};
    for(UINT i=0;i<tex.MipLevels;++i){
        D3D12_TEXTURE_COPY_LOCATION dst{},src{};
        dst.pResource=result.Get();dst.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;dst.SubresourceIndex=i;
        src.pResource=stage.Get();src.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;src.PlacedFootprint=layout[i];
        work->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
    }
    if(FAILED(work->Close()))return {};
    ID3D12CommandList* lists[]={work.Get()};
    queue->ExecuteCommandLists(1,lists);
    if(FAILED(queue->Signal(fence.Get(),1)))return {};
    if(FAILED(fence->SetEventOnCompletion(1,nullptr))){
        while(fence->GetCompletedValue()==0)Sleep(1);
    }
    if(fence->GetCompletedValue()!=1)return {};
    return result;
}
struct Reading {
    ID3D12Resource* resource{};
    explicit Reading(ID3D12Resource* source):resource(source){}
    ~Reading(){D3D12_RANGE written{};resource->Unmap(0,&written);}
};
// The native uploader sets ALLOW_SIMULTANEOUS_ACCESS on stock parts.
// This flag does not change their layout. We only read the upload data,
// never change the game's queue or resource, and keep the copy read-only.
constexpr bool partFlags(D3D12_RESOURCE_FLAGS flags){
    return flags==D3D12_RESOURCE_FLAG_NONE || flags==D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS;
}
static_assert(partFlags(D3D12_RESOURCE_FLAGS(0x20)) && partFlags(D3D12_RESOURCE_FLAG_NONE));
static_assert(!partFlags(D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE) && !partFlags(D3D12_RESOURCE_FLAGS(0x24)));
inline bool upload(api::command_list* cl,api::resource src,uint64_t off,uint32_t w,uint32_t h,api::resource dst,
                   uint32_t sub,const api::subresource_box* box) noexcept try {
    if(internal || sub || !Level::side(w) || !Level::side(h) || !src.handle || !dst.handle || !ready.load(std::memory_order_acquire))return false;
    if(box && (box->left || box->top || box->front || box->right!=w || box->bottom!=h || box->back!=1))return false;
    auto d=cl->get_device();
    if(d->get_api()!=api::device_api::d3d12)return false;
    auto* target=reinterpret_cast<ID3D12Resource*>(dst.handle);
    const auto rd=target->GetDesc();
    const auto f=unsigned(rd.Format);
    if(rd.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D || rd.Width!=w || rd.Height!=h || rd.DepthOrArraySize!=1 ||
       rd.SampleDesc.Count!=1 || !partFlags(rd.Flags) || !((f>=70 && f<=72)||(f>=97 && f<=99)))return false;
    auto* source=reinterpret_cast<ID3D12Resource*>(src.handle);
    const auto sd=source->GetDesc();
    D3D12_HEAP_PROPERTIES hp{};D3D12_HEAP_FLAGS flags{};
    if(sd.Dimension!=D3D12_RESOURCE_DIMENSION_BUFFER || FAILED(source->GetHeapProperties(&hp,&flags)) || hp.Type!=D3D12_HEAP_TYPE_UPLOAD)return false;
    // Width is a power of two >=256, so every BC row is 256-byte aligned.
    const size_t n=size_t(w)*h/(f<=72?2:1);
    if(off>sd.Width || n>sd.Width-off)return false;
    Inside nested;
    std::vector<unsigned char> data;
    Level l{};
    {
        D3D12_RANGE range{off,off+n};unsigned char* p=nullptr;
        if(FAILED(source->Map(0,&range,reinterpret_cast<void**>(&p))))return false;
        Reading read(source);
        auto match=index.entries.equal_range(signature(p+off,n));
        bool tried[3]{};
        for(auto i=match.first;i!=match.second;++i){
            const auto& candidate=i->second.level;
            if(candidate.width!=w || candidate.height!=h || candidate.mips!=rd.MipLevels || candidate.oldTop()!=n ||
               !(f==candidate.format || (f==97 && candidate.format>=98) || (f==70 && candidate.format==71)))continue;
            // load already checks every candidate of this format. For
            // typeless uploads do not prefer one colour space by file order.
            auto& seen=tried[candidate.format==71?0:(candidate.format==98?1:2)];
            if(seen)continue;
            seen=true;
            std::vector<unsigned char> found;
            if(!index.load(p+off,candidate,found))continue;
            if(!data.empty())return false;
            l=candidate;
            data=std::move(found);
        }
        if(data.empty())return false;
    }
    std::lock_guard lock(transfer);
    auto image=make(reinterpret_cast<ID3D12Device*>(d->get_native()),l,data);
    // A COM reference owned by this original texture only. On destruction
    // D3D releases the matching image too. Never key a view by a past address.
    if(!image || FAILED(target->SetPrivateDataInterface(attachment,image.Get()))){
        if(++missed<=3)LOGW("Fine parts: kept original %ux%u",w,h);
        return false;
    }
    ++loaded;
    return false; // the game's original upload always goes ahead
}catch(...){++missed;return false;}
inline void view(api::device* d,api::resource r,api::resource_usage usage,const api::resource_view_desc& desc,
                 api::resource_view v) noexcept try {
    if(internal || !r.handle || !v.handle || !ready.load(std::memory_order_acquire) ||
       desc.type!=api::resource_view_type::texture_2d || desc.texture.first_level!=0 ||
       !(unsigned(usage)&unsigned(api::resource_usage::shader_resource)) ||
       d->get_api()!=api::device_api::d3d12)return;
    auto f=unsigned(desc.format);
    if(f!=71 && f!=98 && f!=99)return;
    auto target=reinterpret_cast<ID3D12Resource*>(r.handle);
    ComPtr<ID3D12Resource> image;UINT bytes=sizeof(ID3D12Resource*);
    if(FAILED(target->GetPrivateData(attachment,&bytes,image.GetAddressOf())) || !image)return;
    auto rd=image->GetDesc();
    if(unsigned(rd.Format)!=f || (desc.texture.levels!=UINT32_MAX && desc.texture.levels!=unsigned(rd.MipLevels)-1))return;
    Inside nested;
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format=rd.Format;srv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2D.MipLevels=rd.MipLevels;
    // ReShade's D3D12 init_resource_view supplies the original CPU
    // descriptor after its creation, before it is copied to the GPU table.
    reinterpret_cast<ID3D12Device*>(d->get_native())->CreateShaderResourceView(image.Get(),&srv,D3D12_CPU_DESCRIPTOR_HANDLE{v.handle});
    unsigned count=++shown;
    if(count<=3 || count%10==0) LOGI("Fine parts: view %u %llux%u format=%u levels=%u",count,rd.Width,rd.Height,f,unsigned(rd.MipLevels));
}catch(...){++missed;}
inline void install(const fs::path& parts){
    directory=parts;
    reshade::register_event<reshade::addon_event::init_device>(init);
    reshade::register_event<reshade::addon_event::copy_buffer_to_texture>(upload);
    reshade::register_event<reshade::addon_event::init_resource_view>(view);
    reshade::register_event<reshade::addon_event::destroy_device>(report);
}
}
