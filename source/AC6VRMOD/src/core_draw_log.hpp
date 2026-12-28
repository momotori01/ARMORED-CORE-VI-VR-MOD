#pragma once
#include <reshade.hpp>
#include <d3d12.h>
#include "lazy_array.hpp"
#include "log.h"
#include "core_bounds.hpp"
#include "ac_test_draw_cadence.hpp"
#include "ac_test_draw_cost.hpp"
#include "core_points.hpp"
#include "core_identity.hpp"
#include "core_training_pose.hpp"
#include "core_pose_probe.hpp"
#include "draw_probe.hpp"
#include "core_visibility.hpp"
#include "cockpit_exterior.hpp"
#include "core_part_shape.hpp"
#include "ac_test_part_lag.hpp"
#include "rig_observer.hpp"
#include "core_mount_sample.hpp"
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <filesystem>
#include <mutex>
#include <share.h>
#include <string>
#include <unordered_map>
#include <vector>
#include "pose_receipt.hpp"
#include "moving_mount_trace.hpp"

// Offline diagnostics. Numeric measurements only, including bind-space
// point sets for confirmed stock draws with observed matching skeletons.
namespace ac6::corelog {
namespace api=reshade::api;
using Clock=std::chrono::steady_clock;
constexpr unsigned maxRows=16384, maxList=4096, maxBuffers=131072, maxSamples=600;
constexpr size_t maxBytes=128u<<20;
constexpr char header[]=
    "sample,frame,ms,list,draw,vb,vb_offset,stride,ib,ib_offset,index_size,first_index,"
    "index_count,vertex_offset,instance_count,first_instance,vb1,vb1_offset,stride1,truncated\n";
constexpr char copyHeader[]=
    "frame,ms,submit,queue,queue_type,list,copy,draws_before,src,src_heap,src_size,src_offset,"
    "dst,dst_heap,dst_size,dst_offset,bytes,list_copies,list_bytes,truncated\n";
constexpr size_t maxCopyBytes=32u<<20;
inline std::atomic<bool> copying{true};

struct Region {
    uint64_t id,capacity,offset;
    unsigned heap;
};
struct Transfer {
    Region src,dst;
    uint64_t bytes;
    unsigned before;
    corebounds::Bounds bounds{};
    corepoints::Ref positions{};
    corebones::Lanes weights{};
    coreactors::LodLanes lod{};
    partshape::Ref shape{};
};
inline corepoints::Pending surfaces{};

struct Binding {
    uint64_t buffer{},offset{};
    uint32_t step{};
};
struct Draw {
    Binding vb[2],ib;
    uint32_t count{},instances{},first{},start{};
    int32_t base{};
    coreprobe::Summary probe{};
    std::shared_ptr<coreactors::Pass> actor;
};
// Keep recorded geometry until Reset, including lists recorded before the
// sampling interval or executed more than once. No lock in the draw path.
inline std::atomic<size_t> reserved{},copyReserved{};
template<class T>
inline bool grow(std::vector<T>& records,size_t limit,std::atomic<size_t>& budget,size_t bytes){
    size_t old=records.capacity(),extra=old?old:32;
    if(old>=limit) return false;
    if(budget.fetch_add(extra)+extra<=bytes/sizeof(T)){
        try{records.reserve(old+extra);return true;}
        catch(...){}
    }
    budget-=extra;
    return false;
}
struct __declspec(uuid("971C4267-B96F-4D1A-B25B-04555D968720")) State {
    Draw bindings{};
    corevisibility::List visibility;
    std::unique_ptr<partlinks::List> partSamples;
    std::unique_ptr<partshape::List> shapePasses;
    uint64_t poseStamp{};
    std::vector<Draw> draws;
    std::vector<Transfer> transfers;
    coreorigin::Tape wordCopies;
    t25audit::List uses;
    bool traceWord{};
    uint64_t copyBytes{};
    unsigned copyCount{};
    bool overflow{};
    ~State(){reserved-=draws.capacity();copyReserved-=transfers.capacity();}
};
inline std::atomic<bool> enabled{true};
// Separate from the 500 ms CSV sampler. Manual and operation AC TEST only.
inline std::atomic<api::command_queue*> trainingQueue{};
inline std::atomic<api::command_queue*> sampling{};
inline std::atomic<unsigned> skinSurvey{};
inline auto& trainingStamp=actortiming::armedFrame;
inline corepose::Frame trainingFrame;
inline corepose::Uploads trainingUploads;
// Explicit, offline AC TEST seat comparison. Only the packed core of
// the sampled seat is affected. Never promote this to an actor ID.
inline bool compareExterior{};
inline std::atomic<unsigned> exteriorFrame{};
inline exterior::Binding exteriorCandidate{},exteriorSeat{};
inline unsigned exteriorCounts[4]{};
inline bool omitExterior(api::command_list*,State&,const Draw&);
inline corebones::Source weightSource(uint64_t buffer,int level=0,drawprobe::Origin* origin=nullptr);
inline void init(api::command_list* c){
    if(c->get_device()->get_api()==api::device_api::d3d12){
        try{c->create_private_data<State>();}
        catch(...){enabled=false;}
    }
}
inline void release(api::command_list* c){
    if(c->get_device()->get_api()==api::device_api::d3d12) c->destroy_private_data<State>();
}
inline State* state(api::command_list* c){
    return enabled.load(std::memory_order_relaxed) || trainingQueue.load(std::memory_order_relaxed)
        ? c->get_private_data<State>():nullptr;
}
inline void reset(api::command_list* c){
    if(auto p=c->get_private_data<State>()){
        p->bindings={};
        p->visibility.reset();
        if(p->partSamples) p->partSamples->reset();
        if(p->shapePasses) p->shapePasses->reset();
        p->poseStamp=0;
        p->draws.clear();
        p->transfers.clear();
        p->wordCopies.reset();p->uses.reset();p->traceWord=false;
        p->copyBytes=p->copyCount=0;
        p->overflow=false;
    }
}
inline void vertices(api::command_list* c,uint32_t first,uint32_t count,const api::resource* buffers,
                     const uint64_t* offsets,const uint32_t* strides){
    if(first>=2) return;
    if(auto p=state(c)) for(uint32_t i=0;i<count && first+i<2;++i){
        auto& b=p->bindings.vb[first+i];
        b=buffers && buffers[i].handle?
            Binding{buffers[i].handle,offsets?offsets[i]:0,strides?strides[i]:0}:Binding{};
    }
}
inline void indices(api::command_list* c,api::resource b,uint64_t offset,uint32_t size){
    if(auto p=state(c)) p->bindings.ib=b.handle?Binding{b.handle,offset,size}:Binding{};
}
inline unsigned visibilityStamp(){
    auto stamp=skinSurvey.load(std::memory_order_relaxed);
    return stamp && trainingQueue.load()==sampling.load() && stamp==trainingStamp.load()?stamp:0;
}
// Extra frame: only existing target/viewport metadata for the 8070 b8 probe.
// Does not broaden geometry surveys, capture lists or enable any GPU operations.
inline unsigned depthStamp(){
    if(auto regular=visibilityStamp())return regular;
    if(auto s=exteriorFrame.load(std::memory_order_relaxed);s && trainingStamp.load()==s) return s;
    auto target=actest::turn::depthFrame.load(std::memory_order_relaxed);
    return target && corevisibility::enabled && receipt::probeEnabled.load(std::memory_order_relaxed) &&
           viewproof::enabled.load(std::memory_order_relaxed) && trainingQueue.load() &&
           trainingStamp.load()==target?target:0;
}
inline void visibilityTargets(api::command_list* c,uint32_t count,const api::resource_view* targets,api::resource_view depth){
    const unsigned stamp=depthStamp();
    if(!stamp) return;
    if(auto p=state(c)){
        auto& t=p->visibility.targets;
        t={stamp,count};
        if(count>8 || (count && !targets)) return;
        auto dev=c->get_device();
        if(count) t.color=corevisibility::surface(dev,*targets);
        if(depth.handle) t.depth=corevisibility::surface(dev,depth);
        t.known=(!count || t.color.key) && (!depth.handle || t.depth.key);
    }
}
inline bool visibilityBegin(api::command_list* c,uint32_t count,const api::render_pass_render_target_desc* targets,
                            const api::render_pass_depth_stencil_desc* depth,api::render_pass_flags){
    visibilityTargets(c,count,count && targets?&targets->view:nullptr,depth?depth->view:api::resource_view{});
    return false;
}
inline bool visibilityEnd(api::command_list* c){
    if(auto p=state(c)) p->visibility.targets={};
    return false;
}
inline void visibilityView(api::command_list* c,uint32_t first,uint32_t count,const api::viewport* v){
    if(auto stamp=depthStamp()) if(auto p=state(c))
        p->visibility.view=corevisibility::viewport(stamp,first,count,v);
}
inline void visibilityBundle(api::command_list* c,api::command_list*){
    if(auto p=state(c)) p->visibility.bundle=true;
}
inline bool indexed(api::command_list* c,uint32_t count,uint32_t instances,uint32_t first,
                    int32_t base,uint32_t start){
    auto p=state(c);
    if(!p || p->overflow || !count || !instances) return false;
    if(p->draws.size()==p->draws.capacity() && !grow(p->draws,maxList,reserved,64u<<20)){
        p->overflow=true;return false;
    }
    if(p->draws.empty()) p->poseStamp=trainingStamp.load(std::memory_order_relaxed);
    auto& d=p->draws.emplace_back(p->bindings);
    d.count=count;d.instances=instances;d.first=first;d.base=base;d.start=start;
    if(instances==1 && !start && d.vb[0].buffer==d.ib.buffer && d.ib.step==2 && !base && !d.ib.offset){
        auto survey=skinSurvey.load(std::memory_order_relaxed);
        if(survey && corevisibility::enabled && survey==p->poseStamp && visibilityStamp()==survey){
            auto h=corevisibility::shape(d.vb[0].offset,d.vb[0].step,first,count);
            if(partshape::enabled && d.vb[0].buffer && !p->visibility.bundle &&
               partshape::match(d.vb[0].offset,d.vb[0].step,first,count)) try{
                if(!p->shapePasses) p->shapePasses=std::make_unique<partshape::List>();
                auto b=c->get_private_data<coreprobe::Bindings>();
                const auto desc=c->get_device()->get_resource_desc(api::resource{d.vb[0].buffer});
                p->shapePasses->capture(survey,unsigned(p->draws.size()),unsigned(d.vb[0].offset),
                    desc.type==api::resource_type::buffer?desc.buffer.size:0,p->visibility,
                    !coreprobe::stopped && b && b->pipeline?corevs::lookup(b->pipeline):nullptr);
            }catch(...){if(p->shapePasses) p->shapePasses->lost=true;}
            if(!h.model && d.vb[0].buffer && !p->visibility.bundle &&
               partlinks::member(d.vb[0].offset,d.vb[0].step,first,count)) try{
                auto b=c->get_private_data<coreprobe::Bindings>();
                if(b && !coreprobe::stopped && partlinks::known(corevs::lookup(b->pipeline))){
                    if(!p->partSamples) p->partSamples=std::make_unique<partlinks::List>();
                    if(auto m=p->partSamples->next(survey,unsigned(p->draws.size()),unsigned(d.vb[0].offset)))
                        coreprobe::sample(c,d.vb[0].offset,d.vb[0].step,first,count,survey,{},nullptr,m);
                }
            }catch(...){if(p->partSamples) p->partSamples->lost=true;}
            if(h.model && d.vb[0].buffer) try{
                const auto src=weightSource(d.vb[0].buffer);
                auto& vis=p->visibility;
                auto b=c->get_private_data<coreprobe::Bindings>();
                vis.capture(survey,unsigned(p->draws.size()),h,src.model==h.model?src.ticket:0,
                            !vis.bundle && !coreprobe::stopped && b && b->pipeline?corevs::lookup(b->pipeline):nullptr);
            }catch(...){p->visibility.bundle=true;}
        }
        corebones::Source source{};
        std::optional<drawprobe::Origin> saved;
        auto* origin=!first && d.vb[0].step==44 && d.vb[0].offset==coreactors::levels[0].mainOffset &&
            count==coreactors::levels[0].count && p->poseStamp &&
            drawprobe::enabled.load(std::memory_order_relaxed)?&saved.emplace():nullptr;
        if(survey && !first && d.vb[0].step==44) source=weightSource(d.vb[0].buffer,0,origin);
        if(p->poseStamp && p->poseStamp<=UINT32_MAX && p->poseStamp==trainingStamp.load(std::memory_order_relaxed) &&
           trainingQueue.load(std::memory_order_relaxed)){
            auto level=coreactors::match(d.vb[0].offset,d.vb[0].step,first,count);
            if(level>=0){
                if(!source.ticket) source=weightSource(d.vb[0].buffer,level,origin);
                if(source.ticket && source.model==coreactors::levels[level].model) try{
                    d.actor=std::make_shared<coreactors::Pass>();
                    d.actor->frame=unsigned(p->poseStamp);d.actor->ticket=source.ticket;d.actor->model=source.model;
                    d.actor->depthClock=!level && d.vb[0].step==44 && corevisibility::enabled &&
                       receipt::probeEnabled.load(std::memory_order_relaxed) &&
                       viewproof::enabled.load(std::memory_order_relaxed);
                    if(d.actor->depthClock && depthStamp()==p->poseStamp)
                        d.actor->window.screen=b8window::mainPass(p->visibility,unsigned(p->poseStamp));
                }catch(...){}
            }
        }
        d.probe=coreprobe::sample(c,d.vb[0].offset,d.vb[0].step,first,count,survey,source,d.actor.get());
        if(origin && d.actor && d.actor->gbuffer)
            if(auto* slot=drawprobe::records.get(p->poseStamp))
                d.actor->recordedDraft=slot->publish(p->poseStamp,*origin,*d.actor);
        if(d.probe.audit && d.probe.audit->boneSurvey.scalar) p->traceWord=true;
        // Keep all the original pose and joint observations above, even
        // when ReShade will omit the physical shell from the main view.
        if(exteriorFrame.load(std::memory_order_relaxed) && (d.vb[0].step==44 || d.vb[0].step==36))
            return omitExterior(c,*p,d);
    }
    return false;
}

// Only CPU-visible staging data for packed streams in the offline garage.
// No GPU readback or barriers. Positions are separated from all mesh data.
inline corebounds::Bounds inspectUpload(Transfer& t){
    if(t.dst.offset || t.src.heap!=unsigned(api::memory_heap::upload) ||
       t.bytes<(512u<<10) || t.bytes>(4u<<20)) return {};
    auto src=reinterpret_cast<ID3D12Resource*>(t.src.id);
    D3D12_RANGE range{SIZE_T(t.src.offset),SIZE_T(t.src.offset+t.bytes)};
    void* addr=nullptr;
    if(FAILED(src->Map(0,&range,&addr))) return {};
    corebounds::Bounds out{};
    if(addr && partshape::enabled && t.dst.capacity==t.bytes)
        t.shape=partshape::inspect(static_cast<const unsigned char*>(addr)+range.Begin,t.bytes);
    if(addr) for(auto l:corebounds::observed){
        if(t.bytes<l.next || t.bytes-l.next>=640000) continue;
        out=corebounds::measure(static_cast<const unsigned char*>(addr)+range.Begin,t.bytes,l);
        if(out.count){
            t.positions=corepoints::sample(static_cast<const unsigned char*>(addr)+range.Begin,t.bytes,l,out);
            if(t.positions && t.dst.capacity==t.bytes) rig::observeWeights(t.positions->model,{static_cast<const unsigned char*>(addr)+range.Begin,size_t(t.bytes)});
            if(t.positions && t.dst.capacity==t.bytes)
                t.weights=corebones::referenced(static_cast<const unsigned char*>(addr)+range.Begin,t.bytes,l);
            if(t.positions && t.positions->model==1010 && t.dst.capacity==t.bytes)
                t.lod=coreactors::lodLanes(static_cast<const unsigned char*>(addr)+range.Begin,t.bytes,l);
            break;
        }
    }
    if(addr && !out.count)
        out=corebounds::discover(static_cast<const unsigned char*>(addr)+range.Begin,t.bytes);
    D3D12_RANGE none{};
    src->Unmap(0,&none);
    return out;
}
// Only metadata in the AC TEST diagnostics. These notifications precede
// execution and do not establish fence order or GPU completion.
static_assert(unsigned(api::resource_usage::unordered_access)==t25audit::uav &&
              unsigned(api::resource_usage::stream_output)==t25audit::so &&
              unsigned(api::resource_usage::shader_resource_non_pixel)==t25audit::vs &&
              unsigned(api::resource_usage::copy_dest)==t25audit::dest);
inline void markUse(State* p,api::resource resource,t25audit::Kind kind,unsigned a=0,unsigned b=0,
                    uint64_t revision=UINT64_MAX){
    if(!p || !t25audit::maybe(resource.handle) || p->uses.lost)return;
    std::lock_guard lock(coretables::mutex);
    auto& buffers=coretables::buffers;
    if(revision!=UINT64_MAX && revision!=buffers.revision){p->uses.lost=true;return;}
    auto it=buffers.active.find(resource.handle);
    if(it!=buffers.active.end() && it->second.capacity==t25audit::watchedBytes &&
       it->second.heap==unsigned(api::memory_heap::default_))
        p->uses.push({it->second.generation,unsigned(p->draws.size()),a,b,kind});
}
inline void useBarrier(api::command_list* c,unsigned n,const api::resource* resources,
                       const api::resource_usage* from,const api::resource_usage* to){
    if(!enabled || !copying || !resources || !from || !to)return;
    for(unsigned i=0;i<n;++i)if(t25audit::maybe(resources[i].handle))
        markUse(state(c),resources[i],t25audit::Kind::Barrier,unsigned(from[i]),unsigned(to[i]));
}
inline void useSO(api::command_list* c,unsigned,unsigned n,const api::resource* out,
                  const uint64_t*,const uint64_t*,const api::resource* counters,const uint64_t*){
    if(!enabled || !copying)return;
    auto p=state(c);
    for(unsigned i=0;i<n;++i){
        if(out)markUse(p,out[i],t25audit::Kind::Stream);
        if(counters)markUse(p,counters[i],t25audit::Kind::Counter);
    }
}
template<class T>
inline bool useClear(api::command_list* c,api::resource_view view,const T*,unsigned,const api::rect*){
    if(!enabled || !copying || !view.handle)return false;
    if(auto p=state(c)){
        uint64_t revision;
        {std::lock_guard lock(coretables::mutex);revision=coretables::buffers.revision;}
        auto resource=c->get_device()->get_resource_from_view(view);
        markUse(p,resource,t25audit::Kind::Clear,0,0,revision);
    }
    return false;
}
// Tiny UI updates to large buffers otherwise exhaust the transfer log before
// the last preview. Only full-sized candidate transfers can feed inspectUpload.
inline bool region(api::command_list* c,api::resource src,uint64_t from,api::resource dst,
                   uint64_t to,uint64_t n){
    if(coretables::buffers.enabled && enabled && copying)
        if(auto p=state(c)){
            auto prior=p->wordCopies.events.size();
            coretables::stage(p->wordCopies,src.handle,from,dst.handle,to,n,unsigned(p->draws.size()));
            if(prior!=p->wordCopies.events.size()){
                const auto& e=p->wordCopies.events.back();
                if(e.dst.capacity==t25audit::watchedBytes)
                    p->uses.push({e.dst.generation,e.before,0,0,t25audit::Kind::Copy});
            }
        }
    if(!copying.load(std::memory_order_relaxed) || !src.handle || !dst.handle ||
       to || n<(512u<<10)) return false;
    auto p=state(c);
    if(!p) return false;
    auto device=c->get_device();
    const auto b=device->get_resource_desc(dst);
    if(b.type!=api::resource_type::buffer || b.buffer.size<(512u<<10) ||
       b.buffer.size>(8u<<20) || to>=b.buffer.size) return false;
    const auto a=device->get_resource_desc(src);
    if(a.type!=api::resource_type::buffer || from>=a.buffer.size) return false;
    if(n==UINT64_MAX) n=a.buffer.size-from;
    if(n<(512u<<10) || n>(4u<<20) || n>a.buffer.size-from || n>b.buffer.size-to) return false;
    p->copyBytes+=n;
    auto& records=p->transfers;
    if(p->copyCount++!=records.size()) return false; // already truncated
    if(records.size()==records.capacity() && !grow(records,1024,copyReserved,16u<<20)) return false;
    records.push_back({{src.handle,a.buffer.size,from,unsigned(a.heap)},
                       {dst.handle,b.buffer.size,to,unsigned(b.heap)},n,unsigned(p->draws.size())});
    records.back().bounds=inspectUpload(records.back());
    return false;
}
inline bool entire(api::command_list* c,api::resource src,api::resource dst){
    return region(c,src,0,dst,0,UINT64_MAX);
}

struct Row {Draw d;unsigned list,draw;};
inline LazyArray<Row,maxRows> rows;
inline std::mutex guard;
inline std::unordered_map<uint64_t,unsigned> ids;
inline unsigned serial{},lists{},size{};
inline bool truncated{};
// Generation and transfer serial are rechecked at Present. Never keep a
// resource pointer, vertex stream, or pose here.
struct WeightRecord {
    unsigned generation{};corebones::Source source{};
    uint64_t uploadBytes{};unsigned vertices{},submitted{};
    coreactors::LodLanes lod{};
};
inline std::array<WeightRecord,64> weightRecords{};
inline uint64_t weightTicket{};
inline bool omitExterior(api::command_list* c,State& p,const Draw& d){
    const auto frame=exteriorFrame.load();
    if(!frame || frame!=p.poseStamp || frame!=trainingStamp.load() || !trainingQueue.load() ||
       !d.vb[0].buffer || p.visibility.bundle || p.copyCount || coreprobe::stopped) return false;
    try{
        auto b=c->get_private_data<coreprobe::Bindings>();
        if(!b || !b->pipeline) return false;
        auto shader=corevs::lookup(b->pipeline);
        if(!shader) return false;
        std::lock_guard lock(guard);
        const auto& v=d.vb[0];
        auto it=ids.find(v.buffer);
        if(it==ids.end() || it->second!=exteriorSeat.generation || exteriorSeat.frame!=frame ||
           trainingUploads.find(it->second)!=exteriorSeat.model || exteriorFrame.load()!=frame) return false;
        for(const auto& w:weightRecords) if(w.generation==it->second){
            const exterior::Binding mesh{frame,w.source.model,w.generation,w.source.ticket,w.uploadBytes};
            const auto pass=exterior::select(exteriorSeat,mesh,p.visibility,shader,v.offset,v.step,d.first,d.count);
            if(pass==exterior::Pass::keep) return false;
            if(auto& e=p.visibility.events;e && e->used && e->rows[e->used-1].draw==p.draws.size())
                e->rows[e->used-1].suppressed=true;
            ++exteriorCounts[unsigned(pass)];
            return true;
        }
    }catch(...){}
    return false;
}
inline void armExterior(uint64_t current){
    std::lock_guard lock(guard);
    if(compareExterior && current && current<UINT32_MAX && exteriorCandidate.frame==current+1 &&
       trainingStamp.load()==current+1 && trainingQueue.load() && !coreprobe::stopped){
        exteriorSeat=exteriorCandidate;
        exteriorFrame.store(exteriorSeat.frame);
    }
}
inline corebones::Source weightSource(uint64_t buffer,int level,drawprobe::Origin* origin){
    std::lock_guard lock(guard);
    auto it=ids.find(buffer);
    if(it!=ids.end()) for(auto& e:weightRecords) if(e.generation==it->second){
        auto source=e.source;
        if(origin)*origin={e.generation,e.submitted,e.vertices,e.uploadBytes,source.ticket,
                           trainingUploads.find(e.generation)==8070};
        if(level==2 || level==3) source.lanes=e.lod[level-2];
        return source;
    }
    return {};
}
inline void forgetWeights(unsigned generation){
    for(auto& e:weightRecords) if(e.generation==generation) e={};
}
inline void destroy(api::device* d,api::resource r){
    if(d->get_api()!=api::device_api::d3d12) return;
    std::lock_guard lock(guard);
    trainingFrame.invalidate(r.handle);
    if(auto it=ids.find(r.handle);it!=ids.end()){
        trainingUploads.forget(it->second);
        forgetWeights(it->second);
        ids.erase(it);
    }
}
inline unsigned number(uint64_t handle,bool& missing){
    if(!handle) return 0;
    auto it=ids.find(handle);
    if(it!=ids.end()) return it->second;
    if(ids.size()<maxBuffers){
        try{return ids.emplace(handle,++serial).first->second;}
        catch(...){}
    }
    missing=true;
    return 0;
}
struct CopyRow {
    Transfer transfer;
    Clock::time_point time;
    unsigned frame,submit,queue,type,list,copy,count;
    uint64_t total;
    unsigned flags;
};
// Only the active batch is touched by execute_command_list. The other batch
// can be formatted on Present without holding the submission mutex.
struct Batch {
    LazyArray<CopyRow,8192> records;
    unsigned used{},flags{};
    uint64_t omitted{},omittedBytes{};
};
inline Batch batches[2];
inline Batch* pending=&batches[0];
inline unsigned lastFrame{},submission{},queueSerial{};
inline std::unordered_map<api::command_queue*,unsigned> queues;
inline std::unordered_map<api::command_queue*,unsigned> originQueues;
inline unsigned originQueueSerial{};
inline coreactors::Frame actorFrame;
inline std::wstring actorFolder;
inline void recordActors(const std::wstring&,uint64_t,coreactors::Frame,
                         trainingview::MountFrame* =nullptr,const corepose::Candidate* =nullptr,uint64_t=0,
                         const receipt::Sample* =nullptr,const movingtrace::Interval* =nullptr);
// Enabled only during AC TEST OPERATION moving-seat calibration. Access to
// receiptSample uses the existing collector guard; never a camera mutex.
inline bool receiptEnabled{};
inline receipt::Sample receiptSample{};
inline movingtrace::Cursor movingCursor{}; // same guard as receiptSample
inline bool currentActor(uint64_t frame,uint64_t generation,uint64_t ticket,unsigned model){
    if(trainingUploads.find(generation)!=model) return false;
    for(auto& entry:weightRecords) if(entry.generation==generation &&
        entry.source.ticket==ticket && entry.source.model==model && entry.submitted<frame)
        return model==1010 ? entry.vertices==12958 && entry.uploadBytes==990464 :
               model==8070 && entry.vertices==30945 && entry.uploadBytes==1753344;
    return false;
}
inline void observeReceipt(uint64_t frame,actortiming::Submission marker){
    auto& s=receiptSample;
    if(!frame || !marker.serial || marker.qpc<=0 || s.mountReady ||
       trainingFrame.model()!=8070)return;
    auto it=ids.find(trainingFrame.buffer());
    if(it==ids.end() || trainingUploads.find(it->second)!=8070)return;
    ++s.attempts;
    if(!s.begin)s.begin=actortiming::now();
    if(!s.seatReady){
        std::optional<rig::Joints> joints;
        {
            std::unique_lock lock(rig::guard,std::try_to_lock);
            if(!lock){++s.busy;return;}
            const rig::Entry* entry=nullptr;
            for(unsigned i=0;i<rig::used;++i) if(rig::seen[i].id==8070){
                if(entry)return;
                entry=&rig::seen[i];
            }
            if(!entry)return;
            joints=entry->joints;
            constexpr rig::Palette stock{242,true,{3,8,67,68,71,104},{}};
            s.stock=entry->mapping==stock && !entry->checking && entry->positive==0x1fffffa910ull;
        }
        // finish() consumes its input. Never touch the original interval.
        auto draft=trainingFrame;
        auto result=draft.finish(frame,8070,8070,joints);
        if(!result)return;
        s.seat=*result;s.seatSerial=marker.serial;s.generation=it->second;
        s.seatReady=actortiming::now();
    }
    if(!s.seatReady || s.generation!=it->second || actorFrame.rejected)return;
    const auto& player=actorFrame.rows[0];
    if(!s.rootReady && s.stock && player.generation==s.generation &&
       currentActor(frame,s.generation,player.ticket,8070)){
        const auto key=receipt::rootKey(actorFrame);
        if(key.serial){
            s.rootReady=actortiming::now();
            receipt::probe.publishRoot(s,key);
        }
    }
    auto checked=actorFrame;
    if(!checked.finish([&](auto g,auto t,auto m){return currentActor(frame,g,t,m);}))return;
    auto pair=receipt::identify(checked);
    if(!pair.player.serial || pair.player.generation!=s.generation)return;
    if(!s.pairReady){
        s.pair=pair;s.pairSerial=marker.serial;
        s.pairReady=actortiming::now();
        receipt::probe.publish(s);
    }
    if(!s.stock || !(pair==s.pair))return;
    auto mount=trainingview::checkedMount(checked,s.seat,s.generation,true);
    if(mount.evidence==trainingview::Evidence::same && mount.measured){
        s.mountReady=actortiming::now();
        if(drawprobe::enabled.load(std::memory_order_relaxed))
            movingCursor.pending={frame,s.mountReady,mount.measured->eye};
        receipt::probe.publish(s,&mount.measured->eye);
    }
}
inline void releaseQueue(api::command_queue* q){
    std::lock_guard lock(guard);
    if(q==trainingQueue.load()){
        exteriorFrame=0;exteriorSeat={};exteriorCandidate={};
        trainingQueue=nullptr;
        trainingStamp=0;
        trainingFrame.begin(0);
        actorFrame={};
        receiptSample={};
        movingCursor={};
    }
    queues.erase(q);
    originQueues.erase(q);
}
// Consume exactly one interval and arm the next. No previous-frame fallback,
// player identity inference, file reads or writes to the game camera.
inline std::optional<corepose::Candidate> trainingPose(api::command_queue* q,uint64_t frame,bool active,
                                                      trainingview::MountFrame* mount=nullptr,
                                                      int64_t presentQpc=0){
    if(mount) *mount={};
    uint64_t sourceGeneration{};
    std::unique_lock lock(guard);
    const bool arm=active && q && frame && frame!=UINT64_MAX && copying && !coreprobe::stopped;
    std::optional<corepose::Candidate> result;
    bool interval=arm && trainingQueue.load()==q && trainingStamp.load()==frame;
    const auto capturedBuffer=interval?trainingFrame.buffer():0;
    if(interval){
        const auto id=trainingFrame.model();
        auto it=ids.find(trainingFrame.buffer());
        if(id && it!=ids.end() && trainingUploads.find(it->second)==id){
            std::lock_guard rigLock(rig::guard);
            const rig::Entry* entry=nullptr;
            for(unsigned i=0;i<rig::used;++i) if(rig::seen[i].id==id){
                if(entry){entry=nullptr;break;}
                entry=&rig::seen[i];
            }
            if(entry){
                result=trainingFrame.finish(frame,id,entry->id,entry->joints);
                constexpr rig::Palette stock{242,true,{3,8,67,68,71,104},{}};
                if((mount || receiptEnabled) && result && id==8070 && entry->mapping==stock &&
                   !entry->checking && entry->positive==0x1fffffa910ull)
                    sourceGeneration=it->second;
            }
        }
    }
    const auto next=arm?frame+1:0;
    if(compareExterior){
        exteriorFrame=0;
        if(exteriorSeat.frame)
            LOGI("AC TEST cockpit exterior frame=%u model=%u generation=%u depth=%u surface=%u velocity=%u",
                 exteriorSeat.frame,exteriorSeat.model,exteriorSeat.generation,
                 exteriorCounts[1],exteriorCounts[2],exteriorCounts[3]);
        exteriorCounts[1]=exteriorCounts[2]=exteriorCounts[3]=0;
        exteriorSeat={};exteriorCandidate={};
        if(result && next && next<=UINT32_MAX && capturedBuffer){
            const auto it=ids.find(capturedBuffer);
            if(it!=ids.end() && trainingUploads.find(it->second)==result->model)
                for(const auto& w:weightRecords) if(w.generation==it->second && w.source.model==result->model)
                    exteriorCandidate={unsigned(next),result->model,w.generation,w.source.ticket,w.uploadBytes};
        }
    }
    const bool probing=drawprobe::enabled.load(std::memory_order_relaxed);
    if(probing)drawprobe::records.begin(next);
    const auto moving=movingCursor.advance(probing && receiptEnabled && !mount,arm,interval,frame,presentQpc);
    auto captured=actorFrame;
    receipt::Sample early{};
    if(receiptEnabled){
        receipt::probeEnabled.store(arm,std::memory_order_relaxed);
        early=receiptSample;
        early.finalStock=sourceGeneration && receiptSample.generation==sourceGeneration;
        receiptSample={};
        auto it=ids.find(trainingFrame.buffer());
        early.finalSeat=interval && it!=ids.end() && early.matches(it->second,result);
    }
    actorFrame={};
    trainingFrame.begin(next);
    trainingStamp=next;
    trainingQueue=arm?q:nullptr;
    lock.unlock();
    if(interval && !actorFolder.empty()) try{
        recordActors(actorFolder,frame,captured,mount,result?&*result:nullptr,sourceGeneration,
                     receiptEnabled?&early:nullptr,moving.window.operation?&moving:nullptr);
    }
    catch(...){LOGW("Core AC TEST actor diagnostic unavailable");}
    return result;
}
inline void trainingDraws(const State* p,actortiming::Submission stamp={}){
    if(!p || p->overflow){trainingFrame.reject();actorFrame.rejected=true;return;}
    bool relevant=false;
    for(const auto& d:p->draws){
        const auto& v=d.vb[0];
        if((v.offset==100880 || v.offset==723920 || v.offset==303728 || v.offset==1665808) &&
           coreactors::match(v.offset,v.step,d.first,d.count)>=0){
            auto it=ids.find(v.buffer);
            if(it==ids.end() || p->poseStamp!=trainingStamp.load()) actorFrame.rejected=true;
            else {
                actorFrame.observe(d,p->poseStamp,it->second,stamp);relevant=true;
                if(receiptEnabled && d.actor && d.actor->depthClock && !d.actor->gbuffer &&
                   d.actor->model==8070 && v.step==44){
                    auto& a=actorFrame.rows[0];
                    a.depth.offer.observe(a.depth,p->poseStamp,it->second,d.actor->ticket,d.actor->world,
                        !actorFrame.rejected && !a.stale && !a.ambiguous &&
                        currentActor(p->poseStamp,it->second,d.actor->ticket,8070));
                }
            }
        }
        if(!v.buffer || v.buffer!=d.ib.buffer || d.ib.offset || d.ib.step!=2 || d.base) continue;
        trainingFrame.observe(p->poseStamp,v.buffer,v.offset,v.step,d.first,d.count,d.instances,
                              d.start,d.probe.skinPass,d.probe.world);
    }
    if(receiptEnabled && relevant)try{observeReceipt(p->poseStamp,stamp);}
    catch(...){receiptSample={};}
}
inline void trainingTransfers(const State& p){
    if(p.transfers.size()!=p.copyCount || p.overflow){
        trainingUploads={};
        weightRecords={};
        trainingFrame.reject();
        return;
    }
    for(const auto& t:p.transfers){
        trainingFrame.invalidate(t.dst.id);
        bool missing=false;
        const auto generation=number(t.dst.id,missing);
        if(missing) continue;
        trainingUploads.observe(generation,!t.dst.offset && t.bytes==t.dst.capacity && t.positions
            ? t.positions->model : 0);
        forgetWeights(generation);
        if(auto model=trainingUploads.find(generation)) for(auto& e:weightRecords) if(!e.generation){
            e={generation,{model,++weightTicket,t.weights},t.bytes,t.positions->vertices,lastFrame+1,t.lod};break;
        }
    }
}
inline void transfers(api::command_queue* q,const State& p,unsigned list){
    unsigned queue=0;
    try{
        auto& id=queues[q];
        if(!id) id=++queueSerial;
        queue=id;
    }catch(...){}
    const auto now=Clock::now();
    const auto type=unsigned(q->get_type());
    const unsigned flags=p.transfers.size()!=p.copyCount ? 1u : 0u;
    auto& batch=*pending;
    uint64_t bytes=0;
    unsigned i=0;
    ++submission;
    for(auto t:p.transfers){
        if(batch.used==batch.records.size()){batch.flags|=2;break;}
        bool missing=!queue;
        t.src.id=number(t.src.id,missing);
        t.dst.id=number(t.dst.id,missing);
        bytes+=t.bytes;
        batch.records[batch.used++]={t,now,lastFrame+1,submission,queue,type,list,++i,
                                     p.copyCount,p.copyBytes,flags|(missing?4u:0u)|(p.overflow?16u:0u)};
    }
    batch.flags|=flags;
    batch.omitted+=p.copyCount-i;
    batch.omittedBytes+=p.copyBytes-bytes;
}
inline coreorigin::Journal journal;
// Only ordered command-list submission is observed. No claim about GPU
// completion, cross-queue waits, current buffer contents or ownership.
inline void smallCopies(api::command_queue* q,State& p,bool sampled){
    static t25audit::Ledger usage;
    auto& tape=p.wordCopies;
    if(tape.lost || p.overflow) journal.lost();
    unsigned queue=0;
    if(q) try{
        if(originQueues.size()>=128 && !originQueues.contains(q)){journal.lost();return;}
        auto& id=originQueues[q];
        if(!id) id=++originQueueSerial;
        queue=id;
    }catch(...){journal.lost();return;}
    if(p.uses.lost || tape.lost || p.overflow)++usage.drops;
    size_t k=0,u=0;
    auto advance=[&](unsigned before){
        while(u<p.uses.count && p.uses.events[u].before<=before)
            usage.apply(p.uses.events[u++],queue,p.uses.submitted);
        while(k<tape.events.size() && tape.events[k].before<=before)
            journal.apply(tape.events[k++],queue,tape.submitted);
    };
    if(sampled && p.traceWord) for(unsigned i=0;i<p.draws.size();++i){
        auto& audit=p.draws[i].probe.audit;
        if(!audit || !audit->boneSurvey.scalar) continue;
        advance(i);
        const auto& t=audit->boneSurvey.t25.target;
        auto r=journal.assess(t,queue);
        static unsigned logs{};
        if(++logs<=24 || (logs<=600 && logs%32==0)){
            usage.report(t,queue,audit->frame,audit->probe,logs);
            LOGI("core t25 origin frame=%u probe=%u model=%u status=%s linked=%u srvOffset=%llu srvSize=%llu capacity=%llu requested=%u prior=%u upload=%u sameQueue=%u srcLive=%u to=%llu bytes=%llu covered=%u losses=%u ordinal=%u gen=%llu",
                 audit->frame,audit->probe,audit->model,tape.submitted?"list-replayed":r.status,
                 unsigned(t.buffer.generation!=0),t.offset,t.size,t.buffer.capacity,t.requested,
                 unsigned(r.prior),unsigned(r.upload),unsigned(r.sameQueue),unsigned(r.srcAlive),
                 r.to,r.bytes,unsigned(r.covered),journal.losses,logs,t.buffer.generation);
        }
    }
    advance(UINT32_MAX);
    tape.submitted=true;
    p.uses.submitted=true;
}
inline void submit(api::command_queue* q,api::command_list* c){
    const auto submitted=q && q==trainingQueue.load(std::memory_order_relaxed)?actortiming::now():0;
    if(!enabled && !trainingQueue.load()) return;
    auto p=state(c);
    const bool trace=coretables::buffers.enabled && enabled && copying && p &&
        (p->wordCopies.lost || !p->wordCopies.events.empty() || p->traceWord || p->uses.count || p->uses.lost);
    if(!trace && (!p || !p->copyCount) && q!=sampling.load() && q!=trainingQueue.load()) return;
    std::lock_guard lock(guard);
    if(trace) smallCopies(q,*p,q && q==sampling.load());
    if(p && p->copyCount && copying) trainingTransfers(*p);
    if(q && q==trainingQueue.load()){
        static uint64_t actorSerial{}; // Only the training queue, serialized by guard.
        trainingDraws(p,{submitted,++actorSerial});
    }
    if(!enabled) return;
    const bool sampled=q==sampling.load();
    if(sampled) ++lists;
    // Transfers can be submitted on a dedicated copy queue before the first
    // Present. Their submission sequence is NOT a GPU completion timestamp.
    if(copying && p && p->copyCount) transfers(q,*p,sampled?lists:0);
    if(!sampled) return;
    if(!p){truncated=true;return;}
    truncated|=p->overflow;
    const auto* evidence=p->visibility.events.get();
    const auto stamp=corevisibility::enabled && q==trainingQueue.load()?visibilityStamp():0;
    unsigned nextEvidence=0;
    const auto* parts=p->partSamples.get();
    unsigned nextPart=0;
    const auto* shapes=p->shapePasses.get();
    unsigned nextShape=0;
    if(stamp && (p->visibility.bundle || (shapes && shapes->lost))) partshape::batch.lost=true;
    if(stamp && (p->visibility.bundle || (parts && parts->lost))) partlinks::batch.lost=true;
    if(stamp && (p->visibility.bundle || (evidence && evidence->lost))) corevisibility::batch.lost=true;
    unsigned index=0;
    for(const auto& src:p->draws){
        coreprobe::report(src.probe);
        if(size==maxRows){truncated=true;break;}
        auto& row=rows[size++];
        row={src,lists,++index};
        for(auto& b:row.d.vb) b.buffer=number(b.buffer,truncated);
        row.d.ib.buffer=number(row.d.ib.buffer,truncated);
        if(stamp && shapes && nextShape<shapes->used && shapes->rows[nextShape].draw==index){
            if(p->poseStamp!=stamp) partshape::batch.lost=true;
            partshape::batch.submit(shapes->rows[nextShape++],stamp,lists,unsigned(row.d.vb[0].buffer),row.d.vb[0].offset);
        }
        if(stamp && parts && nextPart<parts->used && parts->records[nextPart].draw==index){
            const auto& m=parts->records[nextPart++];
            if(p->poseStamp!=stamp || m.offset!=row.d.vb[0].offset) partlinks::batch.lost=true;
            else partlinks::batch.add(m,lists,unsigned(row.d.vb[0].buffer),stamp);
        }
        if(stamp && evidence && nextEvidence<evidence->used && evidence->rows[nextEvidence].draw==index){
            auto& a=evidence->rows[nextEvidence++];
            const auto gen=unsigned(row.d.vb[0].buffer);
            if(stamp!=a.stamp || stamp!=p->poseStamp){corevisibility::batch.lost=true;continue;}
            unsigned model=0;uint64_t ticket=0;
            for(const auto& w:weightRecords) if(w.generation==gen){model=w.source.model;ticket=w.source.ticket;break;}
            corevisibility::batch.add(a,lists,gen,model,ticket);
        }
    }
}

inline void encode(std::string& csv,unsigned sample,unsigned frame,int64_t ms){
    csv.clear();
    for(unsigned i=0;i<size;++i){
        const auto& r=rows[i];
        const auto& d=r.d;
        auto field=[&](auto v){
            char buf[24];
            auto end=std::to_chars(buf,buf+sizeof(buf),v).ptr;
            csv.append(buf,end);
            csv.push_back(',');
        };
        auto binding=[&](const Binding& b){field(b.buffer);field(b.offset);field(b.step);};
        field(sample);field(frame);field(ms);field(r.list);field(r.draw);
        binding(d.vb[0]);binding(d.ib);field(d.first);field(d.count);field(d.base);
        field(d.instances);field(d.start);binding(d.vb[1]);field(unsigned(truncated));
        csv.back()='\n';
    }
}
inline bool save(const std::wstring& folder,const char* data,size_t n,bool initial,
                 const wchar_t* filename=L"core-draw.csv"){
    return actest::drawcost::save(n,
        [&]{return _wfsopen((folder+filename).c_str(),initial?L"wb":L"ab",_SH_DENYWR);},
        [&](FILE* file){return std::fwrite(data,1,n,file)==n;},
        [](FILE* file){return std::fclose(file)==0;});
}
inline void writeSurface(const std::wstring& folder,const CoreIdentity& identity,unsigned sample,unsigned frame){
    unsigned id=identity.model();
    const auto iModel=corepoints::index(id);
    if(iModel==corepoints::count || !copying || surfaces.records[iModel].done) return;
    rig::Joints joints{};
    bool found=false;
    {
        std::lock_guard lock(rig::guard);
        for(unsigned i=0;i<rig::used;++i) if(rig::seen[i].id==id){
            if(found || !rig::seen[i].saved){found=false;break;}
            joints=rig::seen[i].joints;
            found=true;
        }
    }
    try{
        // A missing, conflicting or unusable rig permits only an isolated
        // geometry diagnostic, still requiring the confirmed submitted draw.
        if(!found || !rig::place(id,joints)){
            surfaces.publishShell(id,unsigned(identity.buffer()),sample,frame,[&](const char* data,size_t n){
                auto file=L"core-shell-"+std::to_wstring(id)+L".acs";
                if(!save(folder,data,n,true,file.c_str())) return false;
                LOGI("Garage shell only model=%u buffer=%u frame=%u bytes=%u",id,unsigned(identity.buffer()),frame,unsigned(n));
                return true;
            });
            return;
        }
        surfaces.publish(id,unsigned(identity.buffer()),sample,frame,joints,[&](const char* data,size_t n){
            auto file=L"core-points-"+std::to_wstring(id)+L".bin";
            if(!save(folder,data,n,true,file.c_str())) return false;
            LOGI("Garage bind points model=%u buffer=%u frame=%u bytes=%u",id,unsigned(identity.buffer()),frame,unsigned(n));
            return true;
        });
    }catch(...){LOGW("Garage point collection unavailable");}
}
// The object matrix can corroborate bind coordinates in the preview.
// The camera has already been consumed. Never reuse this in a later view.
inline unsigned projectionFrame{};
inline std::optional<CoreFit> estimate(const std::wstring& folder,unsigned model){
    // Offline review only. This source is kept out of the live view and
    // the measured registration files even if a model ID happens to match.
    auto file=std::filesystem::path(folder).parent_path().parent_path().parent_path()
                .parent_path()/L"build"/L"stock-mounts.txt";
    std::ifstream in(file);
    if(!in) return {};
    std::optional<CoreFit> match;
    for(unsigned i=0;i<17;++i){
        auto fit=CoreFit::read(in);
        if(!fit) return {};
        if(fit->id==model){
            if(match) return {};
            match=fit;
        }
    }
    return match;
}
inline void recordHypothesis(const std::wstring& folder,const CoreIdentity& identity,unsigned frame,
                             unsigned sample,const coreskin::Audit& audit,actest::SoloSurvey* solo){
    static size_t bytes{};
    static bool failed{};
    if(failed || !audit.branches) return;
    auto& result=*audit.branches;
    const auto& pose=result.pose;
    if(!result.tested || !pose.ticket) return;
    {
        std::lock_guard lock(guard);
        bool valid=false;
        for(auto& e:weightRecords) if(e.generation==identity.buffer() &&
            e.source.model==identity.model() && e.source.ticket==pose.ticket) valid=true;
        if(!valid) return;
    }
    std::string out;
    if(!bytes){
        out="sample\tframe\tmodel\tprobe\tb10\thypothesisOnly\tcomparison\trefs\tcase0\tcase1\tslot\tindex0\tindex1\tstatus";
        for(auto name:{"b5Pos","b5Right","b5Up","b5Forward","b4Pos","b4Right","b4Up","b4Forward","dPos"})
            for(auto axis:{"X","Y","Z"}) out+="\t"+std::string(name)+axis;
        out+="\tdAngleDeg\n";
    }
    for(unsigned i=0;i<4;++i){
        out+=std::to_string(sample);
        auto field=[&](auto n){out+="\t"+std::to_string(n);};
        auto text=[&](const char* name){out+="\t";out+=name;};
        field(frame);field(identity.model());field(audit.probe);field(result.selected);field(1);
        text(result.state);field(result.tested);
        for(auto& c:result.cases) text(c.status);
        field(corebones::wanted[i]);
        for(auto& c:result.cases){
            if(std::string_view(c.status)=="in-range") field(c.index[corebones::wanted[i]]);
            else out+="\t";
        }
        auto& t=pose.slots[i];
        text(pose.world?t.state:pose.reason);
        if(pose.world && std::string_view(t.state)=="rigid"){
            auto xyz=[&](Vec v){field(v.x);field(v.y);field(v.z);};
            for(auto m:{t.pose,*pose.world}){xyz(m.position);xyz(m.right);xyz(m.up);xyz(m.forward);}
            xyz(t.delta);field(t.degrees);
        }else out.append(28,'\t');
        out+="\n";
    }
    if(bytes+out.size()>(2u<<20) || !save(folder,out.data(),out.size(),!bytes,L"core-b5-hypothesis.tsv"))
        failed=true;
    else{
        bytes+=out.size();
        if(solo && identity.model()==8070 && result.tested==26 && pose.world &&
           std::string_view(pose.slots[0].state)=="rigid" && pose.slots[0].index==4)
            solo->record(sample,pose.ticket,dot(pose.slots[0].delta,pose.world->up),
                         std::string_view(result.state)=="same-references");
    }
}
// Sparse, derived diagnostics only. A reason remains visible when no
// transformation is usable. No raw matrices, descriptor addresses or weights.
inline void recordBones(const std::wstring& folder,const CoreIdentity& identity,unsigned frame,unsigned sample,
                        const coreskin::Audit* a,const char* reject){
    static size_t bytes{};
    static bool failed{};
    if(failed) return;
    const auto* data=a?&a->boneSurvey:nullptr;
    if(data && data->world){
        std::lock_guard lock(guard);
        bool current=false;
        for(auto& e:weightRecords) if(e.generation==identity.buffer() &&
             e.source.model==identity.model() && data->ticket && e.source.ticket==data->ticket) current=true;
        if(!current){data=nullptr;reject="stale-weight-upload";}
    }
    if(data && data->scalar){
        static unsigned printed{};
        const auto& t=data->t25;
        const auto& o=t.origin;
        if(printed++<24 || printed%32==0){
            LOGI("core t25 choice probe=%u reg=25 space=0 root=%u first=%u count=%u binding=%u heap=%u write=%u path=%s copies=%u dimension=%u format=%u resource=%u tracked=%u depth=%u srcWrite=%u init=%u srcSrv=%u srcDim=%u srcFmt=%u srcRes=%u expired=%u queried=%u matched=%u",
                 a->probe,t.root,t.first,t.count,t.binding,unsigned(t.hasHeap),unsigned(t.write),t.path,
                 t.copies,t.dimension,t.format,unsigned(t.hasResource),unsigned(t.tracked),
                 o.depth,unsigned(o.write),unsigned(o.shape.event),unsigned(o.shape.srv),o.shape.dimension,
                 o.shape.format,unsigned(o.shape.resource),unsigned(o.expired),unsigned(o.queried),unsigned(o.matched));
            LOGI("core t25 cpu checks=%u matches=%u lastDim=%u lastFmt=%u lastResource=%u",
                 t.queries,t.matched,t.queryDim,t.queryFmt,unsigned(t.queryResource));
            const auto& l=t.last;
            LOGI("core t25 lastRange offset=%llu size=%llu capacity=%llu",l.offset,l.size,l.capacity);
            LOGI("core t25 last result=%s event=%u rawHandle=%u liveView=%u liveBuffer=%u otherHandle=%u aligned=%u heap=%u clears=%u dropsBuffer=%u dropsView=%u dropsToken=%u dropsDirect=%u dropsTable=%u",
                 l.result,unsigned(l.event),unsigned(l.rawHandle),unsigned(l.liveView),
                 unsigned(l.liveBuffer),unsigned(l.otherHandle),unsigned(l.aligned),l.heap,
                 t.clears,t.bufferDrops,t.viewDrops,t.tokenDrops,t.directDrops,t.tableDrops);
        }
    }
    std::string out;
    if(!bytes){
        out="sample\tframe\tmodel\tprobe\treason\tserial\tdirect\trows\tlanes\tcbvBytes\tpositive\tslot\tstatus";
        for(auto name:{"b5Pos","b5Right","b5Up","b5Forward","b4Pos","b4Right","b4Up","b4Forward","dPos"})
            for(auto axis:{"X","Y","Z"}) out+="\t"+std::string(name)+axis;
        out+="\tdAngleDeg\tb4Byte\tbaseIndex\tb5Index\tscalar\tt25Heap\tt25Byte\tt25Path\tt25Root\tt25Binding\tt25Write\n";
    }
    for(unsigned i=0;i<(data && data->world?4u:1u);++i){
        out+=std::to_string(sample);
        auto field=[&](auto v){out+="\t"+std::to_string(v);};
        field(frame);field(identity.model());field(a?a->probe:0);
        out+="\t";out+=data?data->reason:reject;
        if(data){
            field(data->serial);field(data->direct);field(data->rows);field(data->lanes);
            field(data->bytes);field(data->matches);
        }else out.append(6,'\t');
        if(data && data->world){
            auto& t=data->slots[i];
            field(corebones::wanted[i]);out+="\t";out+=t.state;
            if(std::string_view(t.state)=="rigid"){
                auto xyz=[&](Vec v){field(v.x);field(v.y);field(v.z);};
                for(auto pose:{t.pose,*data->world}){
                    xyz(pose.position);xyz(pose.right);xyz(pose.up);xyz(pose.forward);
                }
                xyz(t.delta);field(t.degrees);
            }else out.append(28,'\t');
        }else out.append(30,'\t');
        if(data && data->world){
            if(data->baseByte>=0) field(data->baseByte);else out+="\t";
            if(data->uniform) field(data->base);else out+="\t";
            if(data->matches&(1u<<i)) field(data->slots[i].index);else out+="\t";
        }else out.append(3,'\t');
        if(data){
            field(data->scalar);field(data->t25Heap);
            if(data->t25At!=UINT32_MAX) field(data->t25At);else out+="\t";
        }else out.append(3,'\t');
        if(data && data->scalar){
            auto& t=data->t25;
            out+="\t";out+=t.path;
            if(t.root!=UINT32_MAX) field(t.root);else out+="\t";
            if(t.binding!=UINT32_MAX) field(t.binding);else out+="\t";
            field(unsigned(t.write));
        }else out.append(4,'\t');
        out+="\n";
    }
    if(bytes+out.size()>(2u<<20) || !save(folder,out.data(),out.size(),!bytes,L"core-b5.tsv")){
        failed=true;LOGW("Core b5 diagnostic closed: write failure or size limit");return;
    }
    bytes+=out.size();
}
// AC TEST only. A slot is a mesh reference, not a named joint or an actor ID.
// Emit b4 alongside the conditional b5 for comparisons even in solo sessions.
inline void recordActorBranches(const std::wstring& folder,uint64_t frame,unsigned sample,
                                const coreactors::Frame& captures,bool paired){
    static std::ofstream writer;
    static size_t bytes{};
    static bool failed{};
    if(failed || captures.rejected) return;
    std::string out;
    std::array<actortiming::Row,std::size(coreactors::levels)> timings{};
    size_t timingCount=0;
    for(unsigned i=0;i<captures.rows.size();++i){
        auto& e=captures.rows[i];
        if(!e.world || e.gbuffer!=1) continue;
        auto& l=coreactors::levels[i];
        auto r=e.checked();
        if(r && r->pose.matches!=(l.model==1010?8u:15u)) r=nullptr;
        timings[timingCount++]={sample,frame,l.model,l.name,e.generation,e.ticket,paired,
                                e.timing,e.submission,r!=nullptr};
        if(!bytes && out.empty()){
            out="sample\tcoreFrame\tmodel\tlod\tgeneration\tticket\tpaired\townerKnown\thypothesisOnly"
                "\tcomparison\tslot\tindex\tstatus";
            for(auto name:{"b5Pos","b5Right","b5Up","b5Forward","b4Pos","b4Right","b4Up","b4Forward"})
                for(auto axis:{"X","Y","Z"}) out+="\t"+std::string(name)+axis;
            out+="\n";
        }
        auto field=[&](auto value){
            char buf[48];
            auto result=std::to_chars(buf,buf+sizeof(buf),value);
            out+='\t';out.append(buf,result.ptr);
        };
        auto pose=[&](const Camera& c){
            for(auto v:{c.position,c.right,c.up,c.forward}){field(v.x);field(v.y);field(v.z);}
        };
        for(unsigned j=r && l.model==1010?3u:0u;j<(r?4u:1u);++j){
            out+=std::to_string(sample);field(frame);field(l.model);out+='\t';out+=l.name;
            field(e.generation);field(e.ticket);field(unsigned(paired));out+="\t0\t1\t";
            if(r){
                const auto& slot=r->pose.slots[j];
                out+=r->state;field(corebones::wanted[j]);field(slot.index);out+='\t';out+=slot.state;
                if(std::string_view(slot.state)=="rigid" && slot.pose.usable()) pose(slot.pose);
                else out.append(12,'\t');
            }else{
                out+="unavailable\t\t\tno-candidate";
                out.append(12,'\t');
            }
            pose(*e.world);out+='\n';
        }
    }
    if(out.empty()) return;
    if(!bytes) writer.open(std::filesystem::path(folder)/L"core-actors-b5.tsv",std::ios::binary);
    if(bytes+out.size()>(64u<<20) || !writer.write(out.data(),out.size()).flush()){
        failed=true;LOGW("Core actor b5 diagnostics closed");return;
    }
    bytes+=out.size();
    if(!actortiming::save(folder,timings.data(),timingCount))
        LOGW("Core actor timing diagnostics closed");
}
inline void recordActors(const std::wstring& folder,uint64_t frame,coreactors::Frame captures,
                         trainingview::MountFrame* mount,const corepose::Candidate* candidate,
                         uint64_t generationAtDraw,const receipt::Sample* early,const movingtrace::Interval* moving){
    static size_t bytes{};
    static bool failed{};
    static unsigned sample{};
    if(failed) return;
    ++sample;
    bool paired=false;
    {
        std::lock_guard lock(guard);
        paired=captures.finish([&](uint64_t generation,uint64_t ticket,unsigned model){
            return currentActor(frame,generation,ticket,model);
        });
    }
    if(early){
        if(moving && moving->window.frame==frame)
            movingtrace::record(folder,*moving,sample,captures,paired,candidate,generationAtDraw,*early);
        static bool disabled{};
        if(!disabled)try{disabled=!receipt::save(folder,frame,*early,captures,paired);}
        catch(...){disabled=true;}
        const auto& player=captures.rows[0];
        const bool solo=!paired && b8window::onlyPlayer(captures);
        b8window::save(folder,frame,player,(paired || solo) && !captures.rejected &&
                       generationAtDraw && generationAtDraw==player.generation,solo);
        depthclock::save(folder,frame,player,(paired || solo) && !captures.rejected &&
                         generationAtDraw && generationAtDraw==player.generation,paired);
        if(drawprobe::enabled.load(std::memory_order_relaxed))
            if(auto* slot=drawprobe::records.get(frame))
                drawprobe::save(folder,slot->finish(frame,player,(paired || solo) && !captures.rejected &&
                                generationAtDraw && generationAtDraw==player.generation));
    }
    std::string out;
    if(!bytes) out="sample\tcoreFrame\tmodel\tlod\townerKnown\tpaired\treason\tmain\tother\tgbuffer\tvalidB4"
                   "\tb4PosX\tb4PosY\tb4PosZ\tb4RightX\tb4RightY\tb4RightZ"
                   "\tb4UpX\tb4UpY\tb4UpZ\tb4ForwardX\tb4ForwardY\tb4ForwardZ\tvalid\n";
    for(unsigned i=0;i<captures.rows.size();++i){
        auto& e=captures.rows[i];
        auto& l=coreactors::levels[i];
        if(i && !e.main && !e.other) continue;
        out+=std::to_string(sample);
        auto field=[&](auto x){out+="\t"+std::to_string(x);};
        field(frame);field(l.model);out+="\t";out+=l.name;field(0);field(paired && e.world.has_value());
        out+="\t";out+=e.reason;
        field(e.main);field(e.other);field(e.gbuffer);field(e.valid);
        if(paired && e.world) for(auto v:{e.world->position,e.world->right,e.world->up,e.world->forward}){
            field(v.x);field(v.y);field(v.z);
        }else out.append(12,'\t');
        field(paired && e.world.has_value());
        out+="\n";
    }
    static std::ofstream writer;
    if(!bytes) writer.open(std::filesystem::path(folder)/L"core-actors.tsv",std::ios::binary);
    if(bytes+out.size()>(32u<<20) || !writer.write(out.data(),out.size()).flush()){
        failed=true;LOGW("Core AC TEST actor diagnostics closed");return;
    }
    bytes+=out.size();
    recordActorBranches(folder,frame,sample,captures,paired);
    if(mount && candidate && frame==candidate->frame)
        *mount=trainingview::checkedMount(captures,*candidate,generationAtDraw,paired);
}
inline void recordSkin(const std::wstring& folder,const CoreIdentity& identity,unsigned frame,unsigned sample,
                       actest::SoloSurvey* solo){
    static bool started=false,failed=false;
    static size_t bytes{};
    if(failed || !identity.model() || !sample || sample>maxSamples) return;
    const coreskin::Audit* a=nullptr;
    const char* reject=nullptr;
    unsigned passes{};
    for(unsigned i=0;i<size;++i){
        const auto& d=rows[i].d;
        if(!d.probe.skinPass || d.vb[0].buffer!=identity.buffer()) continue;
        ++passes;
        a=d.probe.audit.get();
    }
    if(!passes) reject="no-skin-pass";
    else if(passes!=1) reject="multiple-skin-passes";
    else if(!a) reject="unsampled-list";
    else if(a->frame!=frame || a->model!=identity.model()) reject="stale-or-mismatched";
    else{
        std::lock_guard lock(guard);
        if(trainingUploads.find(identity.buffer())!=identity.model()) reject="missing-current-upload";
    }
    if(reject) a=nullptr;
    recordBones(folder,identity,frame,sample,a,reject);
    if(a && a->branches) recordHypothesis(folder,identity,frame,sample,*a,solo);
    std::string out;
    if(!started){
        out="sample\tframe\tmodel\treason\tprobe\tb4\tinstance\tfieldMask\tmatricesData\tcmOffset\tccOffset\tprevOffset"
            "\tb5EqualsB4\tfromBase\tentries\tslots\tdepth\tstructuredViews\tstructuredWrites\tstructuredResources"
            "\treg\tspace\theap\tstride\telements\tcm\tcc\tcandidate";
        for(auto name:{"eye","spine","neck","head","left","right","rightAxis","upAxis","forwardAxis"})
            for(auto axis:{"X","Y","Z"}) out+="\t"+std::string(name)+axis;
        out+="\n";
    }
    out+=std::to_string(sample)+"\t"+std::to_string(frame)+"\t"+std::to_string(identity.model())+
         "\t"+(a?a->reason:reject);
    auto field=[&](auto value){out+="\t"+std::to_string(value);};
    if(a){
        field(a->probe);out+="\t";out+=a->offsets.why;field(a->offsets.instance);field(a->mask);
        for(auto x:a->offsets.fields) if(a->offsets.valid) field(x);else out+="\t";
        field(a->sameObject);field(a->palette.fromBase);field(a->palette.size);
        auto series=[&](auto& values){
            bool first=true;
            for(auto v:values){out+=first?"\t":",";out+=std::to_string(v);first=false;}
        };
        series(a->palette.slot);series(a->palette.depth);
        field(a->cacheViews);field(a->cacheWrites);field(a->resources);field(a->reg);field(a->space);
        field(a->heap);field(a->stride);field(a->elements);
        out+="\t";out+=a->cm;out+="\t";out+=a->cc;
    }else out.append(23,'\t');
    field(a && a->candidate);
    if(a && a->candidate){
        const auto& p=*a->candidate;
        auto vector=[&](Vec v){field(v.x);field(v.y);field(v.z);};
        for(auto v:p.points) vector(v);
        vector(p.right);vector(p.up);vector(p.forward);
    }else out.append(27,'\t');
    out+="\n";
    if(bytes+out.size()>(1u<<20) || !save(folder,out.data(),out.size(),!started,L"core-skin.tsv")){
        failed=true;LOGW("Core skin diagnostics closed: write failure or size limit");return;
    }
    started=true;bytes+=out.size();
}
inline void recordPose(const std::wstring& folder,unsigned model,unsigned frame,unsigned sample,const Eye* projector){
    if(!model) return;
    std::optional<Camera> unique,object;
    decltype(coreprobe::Summary::skin) skin;
    const coreprobe::SceneSample* scene=nullptr;
    bool sceneConflict=false;
    bool relativeConflict=false;
    auto same=[](Vec a,Vec b){auto d=minus(a,b);return dot(d,d)<1.e-8f;};
    for(unsigned i=0;i<size;++i){
        const auto& p=rows[i].d.probe.world;
        if(!p) continue;
        if(const auto& next=rows[i].d.probe.scene){
            if(next->model!=model || (scene && scene->checked!=next->checked)) sceneConflict=true;
            if(scene && bool(scene->relative)!=bool(next->relative)) relativeConflict=true;
            if(scene) for(size_t k=0;k<scene->points.size();++k){
                auto a=scene->points[k],b=next->points[k];
                if(std::abs(a.x-b.x)>.00001f || std::abs(a.y-b.y)>.00001f) sceneConflict=true;
                if(scene->relative && next->relative){
                    a=(*scene->relative)[k];
                    b=(*next->relative)[k];
                    if(std::abs(a.x-b.x)>.00001f || std::abs(a.y-b.y)>.00001f) relativeConflict=true;
                }
            }
            scene=next.get();
        }
        const auto& b=rows[i].d.probe.object;
        if(b){
            if(auto next=rows[i].d.probe.skin){
                if(skin) for(size_t k=0;k<skin->size();++k){
                    const auto& a=(*skin)[k];
                    const auto& n=(*next)[k];
                    if(bool(a)!=bool(n) || (a && (!same(a->position,n->position) ||
                       !same(a->up,n->up) || !same(a->right,n->right) ||
                       !same(a->forward,n->forward)))) return;
                }
                skin=next;
            }
            if(object && (!same(object->position,b->position) || !same(object->up,b->up) ||
                          !same(object->right,b->right) || !same(object->forward,b->forward))) return;
            object=b;
        }
        if(unique && (!same(unique->position,p->position) || !same(unique->up,p->up) ||
                      !same(unique->right,p->right) || !same(unique->forward,p->forward))) return;
        unique=p;
    }
    if(!unique) return;
    auto fit=rig::fitted(model);
    const bool measured=fit.has_value();
    if(!fit) fit=estimate(folder,model);
    if(!fit) return;
    if(projector && measured && scene && !sceneConflict){
        auto line=std::to_string(sample)+" "+std::to_string(frame)+" "+std::to_string(model);
        for(auto uv:scene->points) line+=" "+std::to_string(uv.x)+" "+std::to_string(uv.y);
        line+='\n';
        static bool written[2]{};
        auto name=scene->checked?L"scene-screen.txt":L"scene-unverified.txt";
        if(save(folder,line.data(),line.size(),!written[scene->checked],name)) written[scene->checked]=true;
        if(!scene->checked && !relativeConflict && scene->relative){
            line=std::to_string(sample)+" "+std::to_string(frame)+" "+std::to_string(model);
            for(auto uv:*scene->relative) line+=" "+std::to_string(uv.x)+" "+std::to_string(uv.y);
            line+='\n';
            static bool relativeWritten=false;
            if(save(folder,line.data(),line.size(),!relativeWritten,L"scene-relative.txt")) relativeWritten=true;
        }
    }
    if(!object) return;
    static bool versioned=false;
    if(!versioned){
        versioned=save(folder,"5\n",2,true,L"seat-version.txt"); // 5: rig::berths since 41w
        if(!versioned) return;
    }
    const auto instance=*unique;
    auto apply=[](Camera c,Vec p){
        return plus(c.position,c.fromXR({p.x,p.y,-p.z}));
    };
    auto combine=[](Camera parent,Camera child){
        auto rotate=[&](Vec v){return parent.fromXR({v.x,v.y,-v.z});};
        return Camera{rotate(child.right),rotate(child.up),rotate(child.forward),
                      plus(parent.position,rotate(child.position))};
    };
    auto spine=skin?(*skin)[1]:std::nullopt;
    if(spine && rig::palette(model).depth[1]!=0) spine.reset();
    if(projector && measured){
        auto input=std::to_string(sample)+" "+std::to_string(frame)+" "+std::to_string(model);
        if(skin){
            auto points=input;
            unsigned k=0;
            for(Vec p:{fit->eye,fit->spine,fit->neck,fit->head,fit->left,fit->right}){
                const auto& transform=k?(*skin)[k]:spine;
                ++k;
                auto v=transform?projector->project(apply(*transform,{-p.x,p.y,-p.z})):std::nullopt;
                points+=v?" "+std::to_string(v->x)+" "+std::to_string(v->y):" -1 -1";
            }
            points+='\n';
            static bool written=false;
            if(save(folder,points.data(),points.size(),!written,L"skin-screen.txt")) written=true;
        }
        auto selected=spine.value_or(*object);
        for(Camera c:{instance,selected,combine(instance,selected),combine(selected,instance)}){
            for(Vec p:{fit->eye,fit->spine,fit->neck,fit->head,fit->left,fit->right}){
                auto v=projector->project(apply(c,{-p.x,p.y,-p.z}));
                input+=v?" "+std::to_string(v->x)+" "+std::to_string(v->y):" -1 -1";
            }
        }
        input+='\n';
        static bool started=false;
        if(save(folder,input.data(),input.size(),!started,L"core-candidates.txt")){
            started=true;
            projectionFrame=frame;
        }
    }
    // Hypothesis under test. Never publish this as a player torso.
    if(!spine) return;
    unique=spine;
    // FLVER -> seating coordinates flips both X and Z. The inverse
    // conversion must be applied once before mapping back to the world.
    Camera bind{scale(unique->right,-1),unique->up,scale(unique->forward,-1),unique->position};
    auto pose=BodySample::bindPose(frame,model,bind,*fit,1);
    auto eye=pose?pose->locate(frame,1):std::nullopt;
    if(!eye) return;
    auto project=[&](Vec p){
        return plus(bind.position,bind.fromXR({p.x,p.y,-p.z}));
    };
    // Save only derived registration points; no raw matrix or mesh data.
    std::string line=std::to_string(sample)+" "+std::to_string(frame)+" "+std::to_string(model);
    for(Vec p:{eye->position,pose->torso.position,project(fit->neck),project(fit->head),
               project(fit->left),project(fit->right)}){
        for(float v:{p.x,p.y,p.z}) line+=" "+std::to_string(v);
    }
    line+='\n';
    static bool registered[2]{};
    auto& done=registered[measured];
    if(save(folder,line.data(),line.size(),!done,measured?L"core-registration.txt":L"estimated-registration.txt") && !done){
        done=true;
        LOGI("Garage registration model=%u frame=%u measured=%d (preview only)",model,frame,int(measured));
    }
    // Headless stereo check of the observed draw, never a request for
    // the next live view. Both eyes must come from this exact observation.
    XrView views[2]{};
    for(unsigned i=0;i<2;++i){
        views[i].pose={{0,0,0,1},{i?.032f:-.032f,0,0}};
        views[i].fov={-.76f,.76f,.76f,-.76f};
    }
    Seat test;
    auto stereo=test.locate(frame,*eye,views,16.f/9);
    if(!stereo || !pose->lining().valid()) return;
    std::string check=std::to_string(sample)+" "+std::to_string(frame)+" "+std::to_string(model);
    for(const auto& e:stereo->eye){
        Vec p=e.camera.position;
        for(float v:{p.x,p.y,p.z}) check+=" "+std::to_string(v);
    }
    check+='\n';
    static bool stereoSaved[2]{};
    if(save(folder,check.data(),check.size(),!stereoSaved[measured],measured?L"core-stereo.txt":L"estimated-stereo.txt"))
        stereoSaved[measured]=true;
    if(!projector) return;
    std::string uv=std::to_string(sample)+" "+std::to_string(frame)+" "+std::to_string(model);
    for(Vec p:{eye->position,pose->torso.position,project(fit->neck),project(fit->head),
               project(fit->left),project(fit->right)}){
        auto pixel=projector->project(p);
        if(!pixel) return;
        float x=pixel->x,y=pixel->y;
        if(!std::isfinite(x) || !std::isfinite(y)) return;
        uv+=" "+std::to_string(x)+" "+std::to_string(y);
    }
    uv+='\n';
    static bool wrote[2]{};
    if(save(folder,uv.data(),uv.size(),!wrote[measured],measured?L"core-screen.txt":L"estimated-screen.txt")){
        wrote[measured]=true;
        projectionFrame=frame;
    }
}
// Detail rows repeat list totals, including transfers beyond the per-list
// record limit. A copy=0 row reports *omitted* ranges/bytes for this batch.
// Flags: 1 list limit, 2 batch limit, 4 ID missing, 8 CSV limit, 16 draw limit.
template<bool boxes,bool bands=false,class Encode>
inline bool savePartShape(const std::wstring& folder,Encode encode) noexcept {
    static size_t bytes{};
    static bool stopped{};
    if(stopped || !partshape::enabled) return false;
    try{
        auto data=encode(!bytes);
        if(!data.empty() && data.size()+bytes<=(2u<<20) &&
           save(folder,data.data(),data.size(),!bytes,bands?L"core-part-bands.tsv":
                boxes?L"core-part-boxes.tsv":L"core-part-passes.tsv")){
            bytes+=data.size();return true;
        }
    }catch(...){}
    stopped=true;LOGW("AC TEST part shape diagnostic stopped boxes=%u bands=%u",unsigned(boxes),unsigned(bands));
    return false;
}
inline void flushCopies(const std::wstring& folder,Batch& batch,Clock::time_point start,
                        Clock::time_point now,unsigned frame){
    static size_t written{};
    static std::string csv;
    std::string dimensions;
    static bool haveHeader=false;
    std::string sections;
    static bool haveSections=false;
    csv.clear();
    if(!written) csv.append(copyHeader);
    auto ms=[&](Clock::time_point t){
        return std::chrono::duration_cast<std::chrono::milliseconds>(t-start).count();
    };
    auto field=[&](auto v){
        char buf[24];
        csv.append(buf,std::to_chars(buf,buf+sizeof(buf),v).ptr);
        csv.push_back(',');
    };
    auto span=[&](const Region& r){field(r.id);field(r.heap);field(r.capacity);field(r.offset);};
    unsigned flags=batch.flags;
    uint64_t lost=batch.omitted,lostBytes=batch.omittedBytes;
    for(unsigned i=0;i<batch.used;++i){
        auto& r=batch.records[i];
        auto& t=r.transfer;
        surfaces.observe(unsigned(t.dst.id),r.frame,
            r.flags || batch.omitted || t.dst.offset || t.dst.capacity!=t.bytes?corepoints::Ref{}:std::move(t.positions));
        t.positions.reset();
        // At most 20 fields of 20 digits and commas each. Reserve room for
        // both a complete row and the loss notification. No partial lines.
        if(written+csv.size()+1024>maxCopyBytes){
            copying=false;
            flags|=8;
            lost+=batch.used-i;
            for(;i<batch.used;++i) lostBytes+=batch.records[i].transfer.bytes;
            LOGI("core copy file limit reached");
            break;
        }
        field(r.frame);field(ms(r.time));field(r.submit);field(r.queue);field(r.type);
        field(r.list);field(r.copy);field(t.before);span(t.src);span(t.dst);
        field(t.bytes);field(r.count);field(r.total);field(r.flags);csv.back()='\n';
        if(t.shape && !r.flags && !batch.flags && !batch.omitted){
            savePartShape<true>(folder,[&](bool header){
                return partshape::encodeBoxes(*t.shape,r.frame,r.submit,r.copy,unsigned(t.dst.id),header);
            });
            savePartShape<true,true>(folder,[&](bool header){
                return partshape::encodeBands(*t.shape,r.frame,r.submit,r.copy,unsigned(t.dst.id),header);
            });
        }
        t.shape.reset();
        const auto& b=t.bounds;
        if(b.count && !r.flags){
            if(!haveHeader && dimensions.empty())
                dimensions="ms,dst,vb_offset,vertices,min_x,min_y,min_z,max_x,max_y,max_z\n";
            char row[256];
            int n=std::snprintf(row,sizeof(row),"%lld,%llu,%u,%u,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f\n",
                static_cast<long long>(ms(r.time)),t.dst.id,b.vb,b.count,
                b.lo[0],b.lo[1],b.lo[2],b.hi[0],b.hi[1],b.hi[2]);
            if(n>0 && n<int(sizeof(row))) dimensions.append(row,n);
            if(!haveSections && sections.empty())
                sections="ms,dst,vb_offset,band,count,min_x,max_x,min_z,max_z\n";
            for(unsigned j=0;j<b.bands.size();++j){
                const auto& s=b.bands[j];
                n=std::snprintf(row,sizeof(row),"%lld,%llu,%u,%u,%u,%.5f,%.5f,%.5f,%.5f\n",
                    static_cast<long long>(ms(r.time)),t.dst.id,b.vb,j,s.count,
                    s.left,s.right,s.back,s.front);
                if(n>0 && n<int(sizeof(row))) sections.append(row,n);
            }
        }
    }
    if(!dimensions.empty() && save(folder,dimensions.data(),dimensions.size(),!haveHeader,L"core-bounds.csv"))
        haveHeader=true;
    if(!sections.empty() && save(folder,sections.data(),sections.size(),!haveSections,L"core-sections.csv"))
        haveSections=true;
    if(lost){
        // Even a batch containing only skipped transfers must respect the cap.
        if(written+csv.size()+512>maxCopyBytes){flags|=8;copying=false;}
        field(frame);field(ms(now));
        for(int i=0;i<15;++i) field(0);
        field(lost);field(lostBytes);field(flags);csv.back()='\n';
    }
    if(!csv.empty() && written+csv.size()<=maxCopyBytes){
        if(!save(folder,csv.data(),csv.size(),!written,L"core-copy.csv")){
            copying=false;
            LOGW("core-copy.csv unavailable");
        }
        written+=csv.size();
    }
}
inline void savePartLinks(const std::wstring& folder,unsigned sample,unsigned frame) noexcept {
    static size_t written{};
    static bool stopped{};
    if(!corevisibility::enabled || stopped || !partlinks::batch.used) return;
    try{
        const auto data=partlinks::batch.encode(sample,frame,truncated,!written);
        if(!data.empty() && written+data.size()<=(1u<<20) &&
           save(folder,data.data(),data.size(),!written,L"core-part-links.tsv")){
            written+=data.size();return;
        }
    }catch(...){}
    stopped=true;LOGW("AC TEST part diagnostics stopped");
}
inline void saveVisibility(const std::wstring& folder,unsigned sample,unsigned frame) noexcept {
    static size_t written{};
    static bool stopped{};
    if(!corevisibility::enabled || stopped || !corevisibility::batch.used) return;
    try{
        const auto data=corevisibility::batch.encode(sample,frame,truncated,!written);
        if(!data.empty() && written+data.size()<=(2u<<20) &&
           save(folder,data.data(),data.size(),!written,L"core-visibility.tsv")){
            written+=data.size();return;
        }
    }catch(...){}
    stopped=true;LOGW("AC TEST core visibility diagnostic stopped");
}
inline void present(api::command_queue* q,const std::wstring& folder,const Eye* projector,bool movingSurvey=false,
                    bool preTrainer=false,unsigned wait=0){
    projectionFrame=0;
    partlag::savedFrame=0;
    if(!enabled || !q || folder.empty() || q->get_device()->get_api()!=api::device_api::d3d12) return;
    static std::mutex writer;
    static api::command_queue* target{};
    static Clock::time_point start,next;
    static actest::SoloSurvey solo;
    static unsigned sample{},frame{};
    static size_t bytes=sizeof(header)-1;
    static std::string csv;
    std::lock_guard lock(writer);
    if((target && target!=q) || !enabled) return;
    auto now=Clock::now();
    try{
        if(!target){
            target=q;
            actorFolder=folder;
            start=next=now;
            if(!save(folder,header,bytes,true)){enabled=false;LOGW("core-draw.csv unavailable");return;}
        }
        ++frame;
        const bool sampled=sampling.load()!=nullptr;
        actest::drawcost::Scope cost(movingSurvey && sampled?
            actest::drawcost::trace.begin(frame,sample+1):nullptr,now);
        Batch* ready=nullptr;
        {
            std::lock_guard close(guard);
            lastFrame=frame;
            if(sampled){sampling=nullptr;skinSurvey=0;}
            if(copying && (sampled || now>=next || pending->used>=4096)){
                ready=pending;
                pending=ready==batches?&batches[1]:&batches[0];
                pending->used=pending->flags=0;
                pending->omitted=pending->omittedBytes=0;
            }
        }
        if(ready){
            try{flushCopies(folder,*ready,start,now,frame);}
            catch(...){copying=false;LOGW("core copy sampling stopped");}
        }
        if(sampled){
            auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(now-start).count();
            encode(csv,++sample,frame,ms);
            CoreIdentity identity;
            for(unsigned i=0;i<size && !truncated;++i){
                const auto& d=rows[i].d;
                const auto& v=d.vb[0];
                if(d.instances==1 && !d.start)
                    identity.observe(v.buffer,v.offset,v.step,d.ib.buffer,d.ib.offset,d.ib.step,d.first,d.count,d.base);
            }
            static unsigned previous{};
            recordPose(folder,identity.model(),frame,sample,projector);
            try{recordSkin(folder,identity,frame,sample,preTrainer?&solo:nullptr);}
            catch(...){LOGW("Core skin diagnostic unavailable");}
            if(previous!=identity.model()){
                previous=identity.model();
                LOGI("Core layout candidate=%u sample=%u frame=%u",previous,sample,frame);
            }
            if(bytes+csv.size()>maxBytes || sample>=maxSamples) enabled=false;
            if(bytes+csv.size()<=maxBytes && !csv.empty()){
                if(!save(folder,csv.data(),csv.size(),false)){
                    enabled=false;LOGW("core-draw.csv write failed");return;
                }
                bytes+=csv.size();
                saveVisibility(folder,sample,frame);
                savePartLinks(folder,sample,frame);
                if(partshape::batch.used && savePartShape<false>(folder,[&](bool header){
                    return partshape::batch.encode(sample,frame,truncated,header);
                }) && partlag::requested() && partlag::complete(partshape::batch,frame,truncated))
                    partlag::savedFrame=frame;
                writeSurface(folder,identity,sample,frame);
            }
            if(!enabled){LOGI("core draw sample or file limit reached");return;}
        }
        // A delayed Present can otherwise re-arm consecutive mesh surveys
        // while each synchronous save takes longer than one survey period.
        if(sampled && movingSurvey && actest::deferLateSurvey(movingSurvey,sampled,Clock::now(),next)){
            if(cost.row)cost.row->deferred=1;
            return;
        }
        // Keep the normal survey cadence across TRAINER_RESUME. The last
        // solo and first paired draws must be observed within one second.
        const bool regular=now>=next;
        const bool additional=!regular && !sampled && preTrainer && !movingSurvey &&
            wait && solo.offer(wait,sample,now,next);
        if(regular || additional){
            std::lock_guard open(guard);
            size=lists=0;
            corevisibility::batch.reset();
            partlinks::batch.reset();
            partshape::batch.reset();
            truncated=false;
            if(regular)next=now+actest::surveyPeriod;
            skinSurvey=frame+1;
            sampling=q;
        }
        if(additional)LOGI("AC TEST solo survey wait=%u frame=%u",wait,frame+1);
    }catch(...){enabled=false;sampling=nullptr;skinSurvey=0;LOGW("core draw sampling stopped");}
}
inline void install(){
    using namespace reshade;
    coreprobe::install();
    corevisibility::enabled=corevisibility::requested();
    partshape::enabled=partshape::requested();
    if(corevisibility::enabled){
        register_event<addon_event::bind_render_targets_and_depth_stencil>(visibilityTargets);
        register_event<addon_event::begin_render_pass>(visibilityBegin);
        register_event<addon_event::end_render_pass>(visibilityEnd);
        register_event<addon_event::bind_viewports>(visibilityView);
        register_event<addon_event::execute_secondary_command_list>(visibilityBundle);
    }
    if(coretables::buffers.enabled){
        register_event<addon_event::barrier>(useBarrier);
        register_event<addon_event::bind_stream_output_buffers>(useSO);
        register_event<addon_event::clear_unordered_access_view_uint>(useClear<uint32_t>);
        register_event<addon_event::clear_unordered_access_view_float>(useClear<float>);
    }
    register_event<addon_event::init_command_list>(init);
    register_event<addon_event::destroy_command_list>(release);
    register_event<addon_event::reset_command_list>(reset);
    register_event<addon_event::destroy_resource>(destroy);
    register_event<addon_event::destroy_command_queue>(releaseQueue);
    register_event<addon_event::copy_buffer_region>(region);
    register_event<addon_event::copy_resource>(entire);
    register_event<addon_event::bind_vertex_buffers>(vertices);
    register_event<addon_event::bind_index_buffer>(indices);
    register_event<addon_event::draw_indexed>(indexed);
    register_event<addon_event::execute_command_list>(submit);
}
} // namespace ac6::corelog
