#pragma once
#include "core_descriptor_tables.hpp"
#include <d3d12.h>

// Resolve exactly the single VS binding t25,space0 during a sampled draw.
// No walk of neighbouring bindings and no interpretation of opaque table IDs.
namespace ac6::coretables {
struct Selection {
    unsigned root=UINT32_MAX,binding=UINT32_MAX,first{},count{},format{},dimension{},copies{};
    Write write{};
    Trace origin{};
    unsigned queries{},matched{},queryDim{},queryFmt{};
    bool queryResource{};
    LastCheck last{};
    coreorigin::Target target{};
    unsigned clears{},bufferDrops{},viewDrops{},tokenDrops{},directDrops{},tableDrops{};
    const char* path="unresolved";
    bool hasHeap{},hasResource{},tracked{};
};
template<class Resources>
inline bool select(const Resources& layout,Selection& s){
    if(layout.partial){s.path="partial-srv-layout";return false;}
    for(unsigned i=0;i<layout.used;++i){
        auto& r=layout.ranges[i];
        if(r.space || r.reg>25 || 25-r.reg>=r.count) continue;
        if(s.root!=UINT32_MAX){s.path="multi-srv-table";return false;}
        if(r.binding>UINT32_MAX-(25-r.reg)){s.path="invalid-srv-layout";return false;}
        s.root=r.root;s.first=r.reg;s.count=r.count;s.binding=r.binding+(25-r.reg);
    }
    if(s.root==UINT32_MAX){s.path="no-srv-table";return false;}
    return true;
}
inline bool cpuSlot(D3D12_DESCRIPTOR_HEAP_DESC heap,uint64_t start,unsigned stride,unsigned at,
                    api::resource_view& slot){
    if(heap.Type!=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV ||
       !(heap.Flags&D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE) || at>=heap.NumDescriptors ||
       !stride || !start || (UINT64_MAX-start)/stride<at) return false;
    slot.handle=start+uint64_t(at)*stride;
    return true;
}
inline View fromMetadata(api::resource resource,const api::resource_desc& desc,
                         const api::resource_view_desc& srv,std::weak_ptr<int> life){
    if(!resource.handle || life.expired() || desc.type!=api::resource_type::buffer ||
       srv.type!=api::resource_view_type::buffer || srv.format!=api::format::r32_typeless ||
       srv.buffer.offset%4 || srv.buffer.offset>desc.buffer.size) return {};
    auto left=desc.buffer.size-srv.buffer.offset;
    auto bytes=srv.buffer.size==UINT64_MAX?left:srv.buffer.size;
    if(!bytes || bytes%4 || bytes>left) return {};
    return {{resource,srv.buffer.offset,bytes},desc.buffer.size,unsigned(desc.heap),life,0,true};
}
inline bool sameView(const View& a,const View& b){
    return a.raw && b.raw && a.nullRaw==b.nullRaw && !a.life.expired() && !b.life.expired() &&
           !a.life.owner_before(b.life) && !b.life.owner_before(a.life) &&
           a.range.buffer.handle==b.range.buffer.handle && a.range.offset==b.range.offset &&
           a.range.size==b.range.size && a.heap==b.heap && a.capacity==b.capacity;
}
template<class Resources,size_t N>
inline View resolve(api::device* d,const Resources& layout,const std::array<api::descriptor_table,N>& tables,
                    Selection& s){
    if(!select(layout,s)) return {};
    if(s.root>=N || !tables[s.root].handle){s.path="unbound-table";return {};}
    auto key=index(d,tables[s.root],s.binding);
    if(!key.heap){s.path="no-t25-heap";return {};}
    s.hasHeap=true;
    {
        std::lock_guard lock(mutex);
        auto status=history.get(key);
        s.write=status.status;
        s.origin=status.trace;
        if(status.trace.stamp && status.trace.stamp==watch.stamp &&
           status.trace.source==watch.origin && !watch.target.buffer.life.expired())
            s.target=watch.target;
        s.origin.source={}; // No source heap IDs retained by the survey.
        s.queries=watch.attempts;s.matched=watch.matches;
        s.queryDim=watch.dimension;s.queryFmt=watch.format;s.queryResource=watch.resource;
        s.last=watch.last;
        s.clears=buffers.clears;s.bufferDrops=buffers.denied;
        s.viewDrops=srvViews.entryDrops;s.tokenDrops=srvViews.liveDrops;
        s.directDrops=srvDirect.entryDrops;s.tableDrops=srvTables.entryDrops;
        if(cache.find(key).range.buffer.handle){s.path="t25-bound-cbv";return {};}
        auto it=srvTables.entries.find(key);
        if(it!=srvTables.entries.end()){
            const auto& current=it->second;
            if(current.life.expired()){s.path="expired-t25";return {};}
            if(!current.raw){s.path="nonraw-t25";return {};}
            s.hasResource=current.range.buffer.handle!=0;
            s.tracked=true;s.copies=current.copies;
            if(buffers.enabled && current.heap==unsigned(api::memory_heap::default_)){
                auto it=buffers.active.find(current.range.buffer.handle);
                if(it!=buffers.active.end() && it->second.capacity==current.capacity &&
                   it->second.heap==current.heap)
                    s.target={it->second.endpoint(),current.range.offset,current.range.size,UINT32_MAX,true};
            }
            s.path=current.nullRaw?"explicit-null":current.fromSource?"source-raw":
                   current.copies?"copied-raw":"direct-raw";
            return current;
        }
        if(s.write==Write::copiedUnknown && status.trace.source.heap)
            watch.request(status.trace.source);
    }
    // ReShade documents the D3D12 heap as ID3D12DescriptorHeap*, and a
    // resource_view as a CPU descriptor handle. Ask ReShade for metadata
    // of the exact live slot only. Never dereference CPU descriptor memory.
    if(d->get_api()!=api::device_api::d3d12){s.path="not-d3d12";return {};}
    auto heap=reinterpret_cast<ID3D12DescriptorHeap*>(key.heap);
    auto device=reinterpret_cast<ID3D12Device*>(d->get_native());
    api::resource_view handle{};
    if(!device || !cpuSlot(heap->GetDesc(),heap->GetCPUDescriptorHandleForHeapStart().ptr,
                           device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV),
                           key.offset,handle)){s.path="invalid-t25-slot";return {};}
    auto resource=d->get_resource_from_view(handle);
    auto desc=d->get_resource_view_desc(handle);
    s.hasResource=resource.handle!=0;
    s.dimension=unsigned(desc.type);s.format=unsigned(desc.format);
    if(!resource.handle){
        const auto& t=s.origin;
        s.path=t.expired?"expired-t25-source":
               t.shape.event && !t.shape.srv?"non-srv-source":
               t.shape.event && t.shape.dimension!=unsigned(api::resource_view_type::buffer)?"nonbuffer-source":
               t.shape.event && t.shape.format!=unsigned(api::format::r32_typeless)?"nonraw-source":
               t.queried?"unverified-t25-source":
               t.depth?"missing-t25-source":"no-live-t25-resource";
        return {};
    }
    if(desc.type!=api::resource_view_type::buffer || desc.format!=api::format::r32_typeless){
        s.path="unexpected-t25-format";return {};
    }
    std::weak_ptr<int> life;
    {
        std::lock_guard lock(mutex);
        auto it=srvViews.live.find(resource.handle);
        if(it==srvViews.live.end()){s.path="untracked-t25-lifetime";return {};}
        life=it->second;
    }
    s.tracked=true;
    auto view=fromMetadata(resource,d->get_resource_desc(resource),desc,life);
    if(!view.raw){s.path="invalid-t25-range";return {};}
    s.path="live-raw";
    return view;
}
} // namespace ac6::coretables
