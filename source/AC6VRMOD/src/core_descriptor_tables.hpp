#pragma once
#include <reshade.hpp>
#include <d3d12.h>
#include "core_copy_origin.hpp"
#include "core_t25_evidence.hpp"
#include <atomic>
#include <array>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <string_view>

// D3D12 garage diagnostics. Follow descriptor writes, including copies from
// CPU-only heaps to shader-visible heaps. An offset alone is not an identity.
namespace ac6::coretables {
namespace api=reshade::api;
struct Index {
    uint64_t heap;
    uint32_t offset;
    bool operator==(const Index&) const =default;
};
struct Hash {
    size_t operator()(Index v) const noexcept {
        return std::hash<uint64_t>{}(v.heap) ^ (size_t(v.offset)*2654435761u);
    }
};
struct View {
    api::buffer_range range{};
    uint64_t capacity{};
    unsigned heap{};
    std::weak_ptr<int> life;
    unsigned stride{};
    bool raw{};
    bool nullRaw{};
    unsigned copies{};
    bool fromSource{};
};
inline bool present(const View& v){return v.range.buffer.handle || (v.raw && v.nullRaw);}
// A null SRV is a specific D3D12 creation event. A missing descriptor,
// missing resource lookup or empty cache entry is never such evidence.
inline bool explicitNull(api::resource r,api::resource_usage usage,const api::resource_view_desc& desc){
    return !r.handle && (unsigned(usage)&unsigned(api::resource_usage::shader_resource)) &&
           desc.type==api::resource_view_type::buffer && desc.format==api::format::r32_typeless;
}
struct Cache {
    unsigned entryDrops{},liveDrops{};
    std::unordered_map<Index,View,Hash> entries;
    std::unordered_map<uint64_t,std::shared_ptr<int>> live;
    // Expired bindings must not revive when a resource address is recycled.
    View find(Index key) const {
        auto i=entries.find(key);
        return i!=entries.end() && !i->second.life.expired()?i->second:View{};
    }
    void write(Index key,View v){
        if(!present(v)){entries.erase(key);return;}
        if(entries.size()>=131072){entries.clear();++entryDrops;}
        entries.insert_or_assign(key,v);
    }
    void create(Index key,View v){
        if(present(v)){
            if(live.size()>=32768){live.clear();++liveDrops;}
            auto& token=live[v.range.buffer.handle];
            if(!token) token=std::make_shared<int>();
            v.life=token;
        }
        write(key,v);
    }
    void clear(){entries.clear();live.clear();}
};
inline std::mutex mutex;
inline Cache cache;
// Separate resource-view namespace: copying an SRV copies its descriptor,
// not the source slot's lifetime. Destroying the buffer expires every copy.
inline Cache srvViews,srvTables;
// Keep direct CPU writes independent of the rotating shader-visible cache.
// A subsequent copy or descriptor replacement always removes this record.
inline Cache srvDirect;
// Independent lifetime proof. An init_resource_view CPU handle is not the
// identity of a buffer, and a missing handle does not imply a null SRV.
struct Buffers {
    struct Record {
        uint64_t capacity{};
        unsigned heap{};
        std::shared_ptr<int> life;
        uint64_t lastRaw{};
        uint64_t generation{};
        bool writable{};
        unsigned usage{};
        coreorigin::Endpoint endpoint() const{
            return {generation,capacity,life,heap==unsigned(api::memory_heap::upload),writable,usage};
        }
    };
    std::unordered_map<uint64_t,Record> active;
    unsigned denied{},clears{};
    bool enabled{};
    uint64_t revision{};
    void retire(uint64_t handle){
        if(active.erase(handle)) ++revision;
    }
    void init(api::resource r,const api::resource_desc& desc){
        if(!enabled) return;
        retire(r.handle);
        if(!r.handle || desc.type!=api::resource_type::buffer || !desc.buffer.size ||
           (!(unsigned(desc.usage)&unsigned(api::resource_usage::shader_resource_non_pixel)) &&
            desc.heap!=api::memory_heap::upload)) return;
        if(active.size()>=32768){++denied;return;}
        active.emplace(r.handle,Record{desc.buffer.size,unsigned(desc.heap),std::make_shared<int>(),0,
            ++revision,(unsigned(desc.usage)&unsigned(api::resource_usage::unordered_access |
                                                    api::resource_usage::stream_output))!=0,unsigned(desc.usage)});
        if(desc.heap==api::memory_heap::default_ && desc.buffer.size==t25audit::watchedBytes)
            t25audit::note(r.handle);
    }
    void note(uint64_t resource,uint64_t raw){
        auto i=active.find(resource);
        if(i!=active.end()) i->second.lastRaw=raw;
    }
};
inline Buffers buffers;
inline void stage(coreorigin::Tape& tape,uint64_t src,uint64_t from,uint64_t dst,
                  uint64_t to,uint64_t bytes,unsigned before){
    if(!buffers.enabled || !src || !dst || !bytes || tape.lost) return;
    std::lock_guard lock(mutex);
    auto d=buffers.active.find(dst);
    if(d==buffers.active.end() || d->second.heap!=unsigned(api::memory_heap::default_)) return;
    auto s=buffers.active.find(src);
    auto source=s==buffers.active.end()?coreorigin::Endpoint{}:s->second.endpoint();
    if(bytes==UINT64_MAX && from<=source.capacity) bytes=source.capacity-from;
    tape.push({source,d->second.endpoint(),from,to,bytes,before});
}
struct LastCheck {
    const char* result="none";
    unsigned heap{};
    uint64_t offset{},size{},capacity{};
    bool event{},rawHandle{},liveView{},liveBuffer{},otherHandle{},aligned{};
};
enum class Write : unsigned { unseen,cbv,other,srvUnknown,srvKnown,copiedUnknown,copiedKnown,invalidSource };
struct Shape {
    unsigned dimension{},format{};
    bool event{},resource{},srv{};
};
struct Trace {
    Index source{};
    Write write{};
    Shape shape{};
    unsigned depth{};
    bool queried{},matched{},expired{};
    uint64_t stamp{};
};
// Diagnostic shapes are only retained for a bounded number of init events.
// They never authorize a buffer read or stand in for an explicit null.
// Both tables are filled by their constructor at load. As constants ("entries{}", "items{}") cl.exe expanded them
// member by member: 6 GB of memory and 15 s for every source with this header (measured 2026-12-23).
struct Shapes {
    struct Entry {uint64_t handle{};Shape shape;};
    std::array<Entry,32768> entries;
    Shapes(){}
    Entry& slot(uint64_t h){return entries[((h>>4)^(h>>19))%entries.size()];}
    Shape get(uint64_t h){auto& e=slot(h);return h && e.handle==h?e.shape:Shape{};}
};
inline Shapes shapes;
// Bounded provenance for failures only. Collisions forget diagnostics and
// never change the descriptor selected for reading.
struct History {
    struct Item {Index key{};Write status{};Trace trace{};};
    std::array<Item,65536> items;
    History(){}
    void set(Index key,Write status,Trace t={}){items[Hash{}(key)%items.size()]={key,status,t};}
    Item get(Index key) const{
        auto& item=items[Hash{}(key)%items.size()];
        return item.key==key?item:Item{};
    }
};
inline History history;
// A key is used for comparison only. Never dereference a heap saved in
// history. Query a CPU descriptor only while its *next* copy is in flight.
struct Watch {
    Index key{};
    bool armed{};
    unsigned attempts{},matches{},dimension{},format{};
    bool resource{};
    LastCheck last{};
    Index origin{};
    uint64_t cpu{};
    uint64_t stamp{};
    coreorigin::Target target{};
    void overwrite(Index key){
        if(origin.heap && key==origin){origin={};target={};cpu=0;}
    }
    void request(Index target){key=target;armed=true;}
    bool contains(Index begin,unsigned count) const{
        return armed && key.heap && key.heap==begin.heap && key.offset>=begin.offset &&
               key.offset-begin.offset<count;
    }
};
inline Watch watch;
inline std::atomic<unsigned> structuredViews{},structuredWrites{};
inline std::atomic<unsigned> rawViews{},rawWrites{};
inline std::atomic<unsigned> nullViews{},nullWrites{},rawCopies{},nullCopies{};
inline std::atomic<unsigned> writes{},copiesSeen{},unknown{},stored{};
inline void invalidate(Index key){
    watch.overwrite(key);
    srvDirect.entries.erase(key);
    srvTables.entries.erase(key);
}
inline void direct(Index key,bool srv,uint64_t handle){
    watch.overwrite(key);
    cache.entries.erase(key);
    auto v=srv?srvViews.find({handle,0}):View{};
    if(v.nullRaw) ++nullWrites;
    else if(v.raw) ++rawWrites;
    else if(v.range.buffer.handle) ++structuredWrites;
    srvDirect.write(key,v);
    srvTables.write(key,v);
    Trace t{};
    if(srv) t.shape=shapes.get(handle);
    history.set(key,!srv?Write::other:present(v)?Write::srvKnown:Write::srvUnknown,t);
}
inline Index index(api::device* d,api::descriptor_table t,unsigned binding){
    api::descriptor_heap heap{};
    uint32_t offset{};
    if(t.handle) d->get_descriptor_heap_offset(t,binding,0,&heap,&offset);
    return {heap.handle,offset};
}
inline View lookup(api::device* d,api::descriptor_table t,unsigned binding){
    auto key=index(d,t,binding);
    std::lock_guard lock(mutex);
    return cache.find(key);
}
inline View structured(api::device* d,api::descriptor_table t,unsigned binding){
    auto key=index(d,t,binding);
    std::lock_guard lock(mutex);
    return key.heap?srvTables.find(key):View{};
}
inline void clear(){
    std::lock_guard lock(mutex);cache.clear();srvViews.clear();srvTables.clear();
    buffers.active.clear();++buffers.clears;++buffers.revision;
    history.items.fill({});shapes.entries.fill({});srvDirect.clear();watch={};
}
inline void initBuffer(api::device* d,const api::resource_desc& desc,const api::subresource_data*,
                       api::resource_usage,api::resource r){
    if(!r.handle || desc.type!=api::resource_type::buffer ||
       (!(unsigned(desc.usage)&unsigned(api::resource_usage::shader_resource_non_pixel)) &&
        desc.heap!=api::memory_heap::upload) ||
       d->get_api()!=api::device_api::d3d12) return;
    std::lock_guard lock(mutex);
    srvViews.live.erase(r.handle);
    try{buffers.init(r,desc);}catch(...){buffers.active.erase(r.handle);++buffers.denied;}
}
inline void initView(api::device* d,api::resource r,api::resource_usage usage,
                     const api::resource_view_desc& desc,api::resource_view view){
    if(!view.handle || d->get_api()!=api::device_api::d3d12) return;
    try{
        View v{};
        if(explicitNull(r,usage,desc)){v.raw=true;v.nullRaw=true;++nullViews;}
        if(desc.type==api::resource_view_type::buffer && r.handle &&
           (unsigned(usage)&unsigned(api::resource_usage::shader_resource)) &&
           desc.format==api::format::r32_typeless){
            auto resource=d->get_resource_desc(r);
            auto at=desc.buffer.offset,bytes=desc.buffer.size;
            if(resource.type==api::resource_type::buffer && at%4==0 && at<=resource.buffer.size){
                auto left=resource.buffer.size-at;
                if(bytes==UINT64_MAX) bytes=left;
                if(bytes && !(bytes%4) && bytes<=left){
                    v={{r,at,bytes},resource.buffer.size,unsigned(resource.heap),{},0,true};
                    ++rawViews;
                }
            }
        }
        if(desc.type==api::resource_view_type::buffer && r.handle &&
           (unsigned(usage)&unsigned(api::resource_usage::shader_resource)) &&
           desc.format==api::format::unknown){
            const auto stride=desc.buffer.structured.stride;
            const auto bytes=uint64_t(stride)*desc.buffer.structured.count;
            const auto resource=d->get_resource_desc(r);
            if(stride && bytes && resource.type==api::resource_type::buffer &&
               desc.buffer.offset<=resource.buffer.size && bytes<=resource.buffer.size-desc.buffer.offset){
                v={{r,desc.buffer.offset,bytes},resource.buffer.size,unsigned(resource.heap),{},stride};
                ++structuredViews;
            }
        }
        std::lock_guard lock(mutex);
        if(watch.cpu==view.handle) watch.overwrite(watch.origin);
        srvViews.create({view.handle,0},v);
        if(buffers.enabled && v.raw && r.handle) buffers.note(r.handle,view.handle);
        shapes.slot(view.handle)={view.handle,{unsigned(desc.type),unsigned(desc.format),true,
            r.handle!=0,(unsigned(usage)&unsigned(api::resource_usage::shader_resource))!=0}};
    }catch(...){clear();}
}
inline void endView(api::device* d,api::resource_view view){
    if(d->get_api()!=api::device_api::d3d12) return;
    std::lock_guard lock(mutex);
    if(watch.cpu==view.handle) watch.overwrite(watch.origin);
    srvViews.entries.erase({view.handle,0});
    auto& row=shapes.slot(view.handle);
    if(row.handle==view.handle) row={};
}
inline void destroy(api::device* d,api::resource r){
    if(d->get_api()!=api::device_api::d3d12) return;
    std::lock_guard lock(mutex);
    cache.live.erase(r.handle);
    srvViews.live.erase(r.handle);
    if(buffers.enabled) buffers.retire(r.handle);
}
inline void close(api::device* d){
    if(d->get_api()==api::device_api::d3d12) clear();
}
inline bool valid(Index k,unsigned n){
    return k.heap && n<=65536 && k.offset<=UINT32_MAX-n;
}
inline bool update(api::device* d,uint32_t count,const api::descriptor_table_update* updates){
    if(d->get_api()!=api::device_api::d3d12 || !updates) return false;
    try {
        for(unsigned i=0;i<count;++i){
            const auto& u=updates[i];
            if(u.type==api::descriptor_type::sampler || !u.count) continue;
            auto dst=index(d,u.table,u.binding);
            if(u.type==api::descriptor_type::constant_buffer) writes+=u.count;
            if(u.array_offset || !valid(dst,u.count)){++unknown;clear();continue;}
            if(u.type!=api::descriptor_type::constant_buffer || !u.descriptors){
                std::lock_guard lock(mutex);
                const bool srv=u.descriptors && (u.type==api::descriptor_type::shader_resource_view ||
                                                 u.type==api::descriptor_type::buffer_shader_resource_view);
                for(unsigned j=0;j<u.count;++j,++dst.offset){
                    direct(dst,srv,srv?static_cast<const api::resource_view*>(u.descriptors)[j].handle:0);
                }
                continue;
            }
            for(unsigned j=0;j<u.count;++j,++dst.offset){
                auto r=static_cast<const api::buffer_range*>(u.descriptors)[j];
                View v{};
                if(r.buffer.handle && r.offset%256==0 && r.size && r.size<=65536 && r.size%256==0){
                    const auto desc=d->get_resource_desc(r.buffer);
                    if(desc.type==api::resource_type::buffer && r.offset<=desc.buffer.size &&
                       r.size<=desc.buffer.size-r.offset)
                        v={r,desc.buffer.size,unsigned(desc.heap),{}};
                }
                std::lock_guard lock(mutex);
                invalidate(dst);
                history.set(dst,Write::cbv);
                cache.create(dst,v);
                if(v.range.buffer.handle) ++stored;
            }
        }
    } catch(...){clear();}
    return false;
}
struct SourceCheck {
    api::resource_view handle{};
    api::resource resource{};
    api::resource_view_desc desc{};
};
inline bool sourceSlot(D3D12_DESCRIPTOR_HEAP_DESC heap,uint64_t start,unsigned stride,unsigned at,
                       api::resource_view& out){
    if(heap.Type!=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV ||
       heap.Flags!=D3D12_DESCRIPTOR_HEAP_FLAG_NONE || at>=heap.NumDescriptors ||
       !stride || !start || (UINT64_MAX-start)/stride<at) return false;
    out.handle=start+uint64_t(at)*stride;
    return true;
}
inline SourceCheck querySource(api::device* d,Index current){
    auto heap=reinterpret_cast<ID3D12DescriptorHeap*>(current.heap);
    auto device=reinterpret_cast<ID3D12Device*>(d->get_native());
    SourceCheck out;
    if(heap && device && sourceSlot(heap->GetDesc(),heap->GetCPUDescriptorHandleForHeapStart().ptr,
        device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV),
        current.offset,out.handle)){
        out.resource=d->get_resource_from_view(out.handle);
        out.desc=d->get_resource_view_desc(out.handle);
    }
    return out;
}
// Check metadata of the exact CPU slot during the actual copy. A matching
// init_resource token is sufficient when the original view handle is not
// available. An explicit null still requires an init_resource_view event.
inline View recover(const SourceCheck& q,Trace& t){
    auto& last=watch.last;
    auto fail=[&](const char* why){last.result=why;return View{};};
    if(!q.handle.handle) return fail("cpu-slot");
    t.queried=true;
    const Index key{q.handle.handle,0};
    auto v=srvViews.find(key);
    auto shape=shapes.get(q.handle.handle);
    if(shape.event) t.shape=shape;
    last.event=shape.event;
    last.rawHandle=v.raw;
    last.liveView=srvViews.live.contains(q.resource.handle);
    auto it=buffers.active.find(q.resource.handle);
    last.liveBuffer=it!=buffers.active.end();
    if(last.liveBuffer) last.heap=it->second.heap;
    if(q.desc.type!=api::resource_view_type::buffer ||
       q.desc.format!=api::format::r32_typeless) return fail("cpu-format");
    auto offset=q.desc.buffer.offset,bytes=q.desc.buffer.size;
    last.offset=offset;last.size=bytes;
    if(last.liveBuffer) last.capacity=it->second.capacity;
    last.aligned=offset%4==0 && (bytes==UINT64_MAX || (bytes && bytes%4==0));
    if(!v.raw){
        if(!buffers.enabled) return fail("cpu-observation-disabled");
        if(!q.resource.handle) return fail("cpu-no-resource");
        if(srvViews.entries.contains(key)) return fail("cpu-view-conflict");
        if(shape.event && (!shape.srv || !shape.resource || shape.dimension!=unsigned(q.desc.type) ||
                          shape.format!=unsigned(q.desc.format))) return fail("cpu-shape-conflict");
        if(!last.liveBuffer) return fail("cpu-no-buffer-life");
        const auto& record=it->second;
        if(!last.aligned || offset>=record.capacity ||
           (bytes!=UINT64_MAX && bytes>record.capacity-offset)) return fail("cpu-range");
        if(bytes==UINT64_MAX) bytes=record.capacity-offset;
        if(!bytes || bytes%4) return fail("cpu-range");
        // One lookup for diagnostics only. Never substitute another view.
        if(record.lastRaw && record.lastRaw!=q.handle.handle){
            auto other=srvViews.find({record.lastRaw,0});
            last.otherHandle=other.raw && other.range.buffer.handle==q.resource.handle &&
                other.range.offset==offset && other.range.size==bytes;
        }
        v={{q.resource,offset,bytes},record.capacity,record.heap,record.life,0,true};
    }
    if(v.life.expired() || v.range.buffer.handle!=q.resource.handle) return fail("cpu-id");
    if(!v.nullRaw && (!q.resource.handle || q.desc.buffer.offset!=v.range.offset ||
       v.range.offset>v.capacity ||
       (q.desc.buffer.size==UINT64_MAX?v.capacity-v.range.offset:q.desc.buffer.size)!=v.range.size))
        return fail("cpu-view-range");
    last.heap=v.heap;
    last.result=last.rawHandle?"cpu-view":"cpu-buffer";
    v.fromSource=true;t.matched=true;
    return v;
}
inline void transfer(Index src,Index dst,bool known,const SourceCheck* check=nullptr){
    watch.overwrite(dst);
    cache.write(dst,known?cache.find(src):View{});
    auto event=known?history.get(src):History::Item{};
    Trace t=event.trace;
    if(known && !t.depth){t.source=src;t.write=event.status;}
    if(known && t.depth<UINT32_MAX) ++t.depth;
    auto v=known?srvTables.find(src):View{};
    if(known && !present(v)){
        t.expired=t.expired || srvTables.entries.contains(src) ||
                  (srvDirect.entries.contains(src) && !present(srvDirect.find(src)));
        if(!t.expired){
            v=srvDirect.find(src);
            if(present(v)){v.fromSource=true;t.matched=true;}
            else if(check && t.depth==1 && (t.write==Write::srvUnknown || t.write==Write::unseen ||
                                           t.write==Write::srvKnown) && !cache.find(src).range.buffer.handle){
                v=recover(*check,t);
                watch.origin={};watch.target={};watch.cpu=0;
                if(buffers.enabled && check->handle.handle && check->resource.handle &&
                   check->desc.type==api::resource_view_type::buffer &&
                   check->desc.format==api::format::r32_typeless &&
                   (present(v) || std::string_view(watch.last.result)=="cpu-range")){
                    auto dest=buffers.active.find(check->resource.handle);
                    if(dest!=buffers.active.end() && dest->second.heap==unsigned(api::memory_heap::default_)){
                        watch.origin=src;watch.cpu=check->handle.handle;++watch.stamp;
                        watch.target={dest->second.endpoint(),check->desc.buffer.offset,
                                      check->desc.buffer.size,UINT32_MAX,true};
                    }
                }
                if(present(v)){
                    // Direct writes and copies invalidate this source entry.
                    // Never cache an unverified descriptor or a failed lookup.
                    srvDirect.write(src,v);
                    ++watch.matches;
                }
            }
        }
    }
    if(known && src==watch.origin && watch.origin.heap && t.depth==1) t.stamp=watch.stamp;
    if(present(v)){
        ++v.copies;
        if(v.nullRaw) ++nullCopies;else if(v.raw) ++rawCopies;
    }
    srvDirect.entries.erase(dst);
    srvTables.write(dst,v);
    history.set(dst,!known?Write::invalidSource:present(v)?Write::copiedKnown:Write::copiedUnknown,t);
}
inline bool copy(api::device* d,uint32_t count,const api::descriptor_table_copy* copies){
    if(d->get_api()!=api::device_api::d3d12 || !copies) return false;
    try {
        for(unsigned i=0;i<count;++i){
            const auto& c=copies[i];
            if(!c.count) continue;
            copiesSeen+=c.count;
            auto src=index(d,c.source_table,c.source_binding);
            auto dst=index(d,c.dest_table,c.dest_binding);
            if(c.dest_array_offset || !valid(dst,c.count)){++unknown;clear();continue;}
            bool known=!c.source_array_offset && valid(src,c.count);
            if(src.heap==dst.heap && dst.offset<src.offset+c.count && src.offset<dst.offset+c.count)
                known=false;
            std::unique_lock lock(mutex);
            Index selected{};
            SourceCheck check{};
            if(known && watch.contains(src,c.count)){
                selected={src.heap,watch.key.offset};
                watch.armed=false; // At most one native query per missed sample.
                const auto before=buffers.revision;
                lock.unlock();
                check=querySource(d,selected);
                lock.lock();
                ++watch.attempts;
                watch.last={};watch.last.result="skip";
                watch.dimension=unsigned(check.desc.type);watch.format=unsigned(check.desc.format);
                watch.resource=check.resource.handle!=0;
                if(before!=buffers.revision){selected={};watch.last.result="generation-changed";}
            }
            for(unsigned j=0;j<c.count;++j,++src.offset,++dst.offset){
                transfer(src,dst,known,selected==src?&check:nullptr);
            }
        }
    } catch(...){clear();}
    return false;
}
inline void install(){
    using namespace reshade;
    // DllMain already validates this flag against the offline inspection mode.
    wchar_t flag[8]{};
    buffers.enabled=GetEnvironmentVariableW(L"AC6VR_AC_TEST",flag,8)==1 && flag[0]==L'1';
    if(buffers.enabled) register_event<addon_event::init_resource>(initBuffer);
    register_event<addon_event::init_resource_view>(initView);
    register_event<addon_event::destroy_resource_view>(endView);
    register_event<addon_event::update_descriptor_tables>(update);
    register_event<addon_event::copy_descriptor_tables>(copy);
    register_event<addon_event::destroy_resource>(destroy);
    register_event<addon_event::destroy_device>(close);
}
} // namespace ac6::coretables
