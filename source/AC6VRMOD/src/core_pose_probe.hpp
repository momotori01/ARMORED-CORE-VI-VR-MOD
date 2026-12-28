#pragma once
#include <reshade.hpp>
#include "log.h"
#include "core_shader_info.hpp"
#include "core_world_pose.hpp"
#include "core_descriptor_tables.hpp"
#include "core_skin_audit.hpp"
#include "core_actors.hpp"
#include "rig_observer.hpp"
#include "core_part_links.hpp"
#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <unordered_map>

// Garage diagnostic only. Object transform and instance selector
// must be explicitly declared. No buffer payloads logged.
namespace ac6::coreprobe {
namespace api=reshade::api;
constexpr unsigned roots=64, limit=512;
struct SceneSample {
    unsigned model{};
    bool checked{};
    std::array<XrVector2f,12> points{};
    std::optional<std::array<XrVector2f,12>> relative;
};
struct Summary {
    unsigned id{};
    std::optional<ac6::Camera> world;
    std::optional<ac6::Camera> object;
    std::shared_ptr<std::array<std::optional<Camera>,6>> skin;
    std::shared_ptr<const SceneSample> scene;
    bool skinPass{}; // Distinguish an incomplete G-buffer draw from a different pass.
    std::shared_ptr<const coreskin::Audit> audit;
};
struct Slot {
    uint64_t capacity{},range{};
    unsigned heap{},binding{};
    int reg=-1,space=-1;
    unsigned root{};
    bool table{};
    bool operator==(const Slot&) const =default;
};
struct __declspec(uuid("E8BF6D78-11CB-4CC4-B86B-32555B01DDFD")) Bindings {
    uint64_t pipeline{};
    size_t tag{};
    uint64_t active{};
    bool incomplete{};
    std::array<Slot,roots> cb;
    // Ephemeral bindings. Snapshots never retain these resources or offsets.
    std::array<api::buffer_range,roots> ranges{};
    std::array<api::descriptor_table,roots> tables{};
    std::array<actortiming::Bind,roots> boundAt{};
    void clear(size_t key){
        tag=key;
        active=0;
        tables={};
        // Inactive roots are ignored; every new bind replaces boundAt.
        incomplete=false;
    }
};
struct Layout {
    unsigned id{};
    uint64_t known{},vertex{};
    std::array<unsigned,roots> reg{},space{};
    struct Entry {unsigned root,binding,reg,space;};
    std::array<Entry,roots> entries{};
    unsigned size{},params{};
    coreskin::Resources resources;
    uint64_t tableMask{},constants{};
    bool incomplete{};
};
struct Snapshot {
    unsigned model{},layout{},count{};
    corevs::Record shader;
    bool incomplete{};
    uint64_t active{};
    uint64_t tableMask{},bound{},constants{},rootMask{};
    unsigned params{},declared{},resolved{};
    std::array<Slot,roots> slots{};
    bool operator==(const Snapshot&) const =default;
};
inline std::mutex guard;
inline std::unordered_map<size_t,Layout> layouts;
inline unsigned serial{},used{};
inline std::array<Snapshot,limit> snapshots{};
inline std::array<bool,limit> logged{};
inline std::atomic<bool> stopped{};
inline bool vertex(api::shader_stage s){
    return (unsigned(s)&unsigned(api::shader_stage::vertex))!=0;
}
inline size_t key(api::pipeline_layout layout){
    // Ephemeral lookup only. The output uses sequential layout numbers.
    return std::hash<uint64_t>{}(layout.handle);
}
inline void layoutInit(api::device* dev,uint32_t count,const api::pipeline_layout_param* params,
                       api::pipeline_layout layout){
    if(stopped || !params || dev->get_api()!=api::device_api::d3d12) return;
    using Type=api::pipeline_layout_param_type;
    Layout info{};
    info.params=count;
    info.incomplete=count>roots;
    for(unsigned i=0;i<count && i<roots;++i){
        const auto& p=params[i];
        if(p.type==Type::push_constants && vertex(p.push_constants.visibility)) info.constants|=1ull<<i;
        auto table=[&](const auto& block){
            info.tableMask|=1ull<<i;
            if(!block.ranges || block.count>256){info.incomplete=true;return;}
            for(unsigned j=0;j<block.count;++j){
                const auto& row=block.ranges[j];
                if(vertex(row.visibility) && (row.type==api::descriptor_type::shader_resource_view ||
                                                row.type==api::descriptor_type::buffer_shader_resource_view)){
                    if(row.array_size!=1) info.resources.partial=true;
                    else info.resources.add(i,row.binding,row.dx_register_index,row.dx_register_space,row.count);
                }
                if(row.type!=api::descriptor_type::constant_buffer || !vertex(row.visibility)) continue;
                if(row.array_size!=1 || !row.count || row.count>roots-info.size ||
                   row.binding>UINT32_MAX-row.count || row.dx_register_index>INT32_MAX-row.count ||
                   row.dx_register_space>INT32_MAX){info.incomplete=true;continue;}
                for(unsigned k=0;k<row.count;++k)
                    info.entries[info.size++]={i,row.binding+k,row.dx_register_index+k,row.dx_register_space};
            }
        };
        if(p.type==Type::descriptor_table){table(p.descriptor_table);continue;}
        if(p.type==Type::descriptor_table_with_flags){table(p.descriptor_table_with_flags);continue;}
        const api::descriptor_range* r=nullptr;
        if(p.type==Type::push_descriptors) r=&p.push_descriptors;
        else if(p.type==Type::push_descriptors_with_ranges && p.descriptor_table.count==1)
            r=p.descriptor_table.ranges;
        else if(p.type==Type::push_descriptors_with_ranges_and_flags && p.descriptor_table_with_flags.count==1)
            r=p.descriptor_table_with_flags.ranges;
        if(!r || r->type!=api::descriptor_type::constant_buffer) continue;
        info.known|=1ull<<i;
        if(vertex(r->visibility)) info.vertex|=1ull<<i;
        info.reg[i]=r->dx_register_index;
        info.space[i]=r->dx_register_space;
    }
    std::lock_guard lock(guard);
    if(layouts.size()>=2048) return;
    info.id=++serial;
    try{layouts[key(layout)]=info;}catch(...){}
}
inline void layoutDestroy(api::device* dev,api::pipeline_layout layout){
    if(dev->get_api()!=api::device_api::d3d12) return;
    std::lock_guard lock(guard);
    layouts.erase(key(layout));
}
inline void init(api::command_list* c){
    if(c->get_device()->get_api()!=api::device_api::d3d12) return;
    try{c->create_private_data<Bindings>();}catch(...){stopped=true;}
}
inline void release(api::command_list* c){
    if(c->get_device()->get_api()==api::device_api::d3d12 && c->get_private_data<Bindings>())
        c->destroy_private_data<Bindings>();
}
inline void reset(api::command_list* c){
    if(auto b=c->get_private_data<Bindings>()){
        b->clear(0);
        b->pipeline=0;
    }
}
inline void bindShader(api::command_list* c,api::pipeline_stage stages,api::pipeline p){
    if(stopped || !(unsigned(stages)&unsigned(api::pipeline_stage::vertex_shader))) return;
    if(auto b=c->get_private_data<Bindings>()) b->pipeline=p.handle;
}
inline Bindings* current(api::command_list* c,api::pipeline_layout layout){
    auto b=c->get_private_data<Bindings>();
    if(b && b->tag!=key(layout)) b->clear(key(layout));
    return b;
}
inline void tables(api::command_list* c,api::shader_stage stages,api::pipeline_layout layout,
                   uint32_t first,uint32_t count,const api::descriptor_table* values,uint32_t dynamic,const uint32_t*){
    // SetGraphicsRootSignature is also signalled by this event (count=0).
    if(stopped || !vertex(stages)) return;
    if(auto b=current(c,layout)){
        if(dynamic || (count && !values) || first>roots || count>roots-first){b->incomplete=true;return;}
        const auto at=count?actortiming::binding():actortiming::Bind{};
        for(unsigned i=first;i-first<count;++i){
            b->active&=~(1ull<<i);
            b->tables[i]=values[i-first];
            b->boundAt[i]=at;
        }
    }
}
inline void push(api::command_list* c,api::shader_stage stages,api::pipeline_layout layout,
                 uint32_t param,const api::descriptor_table_update& u){
    if(stopped || !vertex(stages)) return;
    auto b=current(c,layout);
    if(!b) return;
    if(param>=roots){b->incomplete=true;return;}
    b->active&=~(1ull<<param);
    b->tables[param]={};
    if(u.type!=api::descriptor_type::constant_buffer) return;
    // D3D12 root CBVs bind one buffer range. UINT64_MAX gives no explicit
    // range size. Never infer a shader block's size from its backing heap.
    if(u.count!=1 || u.array_offset || !u.descriptors){b->incomplete=true;return;}
    const auto& r=*static_cast<const api::buffer_range*>(u.descriptors);
    if(!r.buffer.handle) return;
    b->boundAt[param]=actortiming::binding();
    const auto desc=c->get_device()->get_resource_desc(r.buffer);
    if(desc.type!=api::resource_type::buffer){b->incomplete=true;return;}
    b->cb[param]={desc.buffer.size,r.size==UINT64_MAX?0:r.size,unsigned(desc.heap),u.binding};
    b->ranges[param]=r;
    b->active|=1ull<<param;
}
inline Summary sample(api::command_list* c,uint64_t vbOffset,unsigned stride,unsigned first,unsigned count,
                      unsigned survey=0,const corebones::Source& source={},coreactors::Pass* actor=nullptr,
                      partlinks::Measurement* relation=nullptr){
    if(stride!=44 || !vbOffset || stopped) return {};
    if(relation && (!corevisibility::enabled || !survey || relation->stamp!=survey ||
       !partlinks::member(vbOffset,stride,first,count) || actor || source.ticket)) return {};
    if(first && !relation && (!actor || !actor->frame || actor->model!=1010 ||
                 coreactors::match(vbOffset,stride,first,count)<2)) return {};
    // These two layout fields identify candidates only. The other stream
    // boundary, matching upload and player ownership are not established here.
    unsigned model=0;
#define AC6_LAYOUT(id,vb,next,indices) if(vbOffset==vb && count==indices) model=id;
#include "stock_layouts.inc"
#undef AC6_LAYOUT
    if(first && !relation) model=1010;
    if(!model && !relation) return {};
    auto b=c->get_private_data<Bindings>();
    if(!b) return {};
    Snapshot s{};
    s.model=model;
    s.shader=corevs::lookup(b->pipeline);
    if(relation && !partlinks::known(s.shader)) return {};
    s.active=b->active;
    s.incomplete=b->incomplete;
    Layout selected{};
    {
        std::lock_guard lock(guard);
        auto it=layouts.find(b->tag);
        if(it!=layouts.end()) selected=it->second;
    }
    auto ranges=b->ranges;
    const Layout* meta=selected.id?&selected:nullptr;
    if(meta){
        s.layout=meta->id;
        s.active&=~meta->known|meta->vertex;
        s.incomplete|=meta->incomplete;
        s.tableMask=meta->tableMask;
        s.constants=meta->constants;
        s.rootMask=meta->vertex;
        s.params=meta->params;
        s.declared=meta->size;
    }else s.incomplete=true;
    for(unsigned i=0;i<roots;++i) if(b->tables[i].handle) s.bound|=1ull<<i;
    for(unsigned i=0;i<roots;++i) if(s.active&(1ull<<i)){
        auto& slot=s.slots[i];
        slot=b->cb[i];
        slot.root=i;
        if(meta && (meta->known&(1ull<<i))){
            slot.reg=int(meta->reg[i]);slot.space=int(meta->space[i]);
        }else s.incomplete=true;
        ++s.count;
    }
    // Flatten each VS-visible CBV into a distinct slot. Root parameter
    // numbers cannot double as slot indices for multi-binding tables.
    unsigned freeSlot=0;
    for(unsigned j=0;j<selected.size;++j){
        while(freeSlot<roots && (s.active&(1ull<<freeSlot))) ++freeSlot;
        if(freeSlot==roots){s.incomplete=true;break;}
        const auto& e=selected.entries[j];
        const auto v=coretables::lookup(c->get_device(),b->tables[e.root],e.binding);
        if(actor && actor->window.screen && e.reg==8 && !e.space)actor->window.slot.life=v.life;
        s.slots[freeSlot]={v.capacity,v.range.buffer.handle?v.range.size:0,v.heap,e.binding,
                           int(e.reg),int(e.space),e.root,true};
        ranges[freeSlot]=v.range;
        s.active|=1ull<<freeSlot;
        if(v.range.buffer.handle){++s.resolved;++s.count;}
    }
    if(relation){
        // Same CPU-upload-only b10/b4 hypothesis as actor diagnostics.
        // Never add these draws to snapshots, pose candidates, or b5.
        relation->pose=coreworld::instance(c->get_device(),s,ranges);
        return {};
    }
    coreworld::SkinOffsets offsets;
    auto readInstance=[&](bool skinPass,bool sampleOffsets){
        if(actor && actor->depthClock)
            actor->depthClock=!skinPass && model==8070 && depthclock::material(s.shader.get());
        auto timing=actor && (skinPass || actor->depthClock)?&actor->timing:nullptr;
        if(timing){
            timing->b4Bind=actortiming::bound(s,b->boundAt,actor->frame,4);
            if(skinPass)timing->b5Bind=actortiming::bound(s,b->boundAt,actor->frame,5);
            timing->b4Begin=actortiming::now();
        }
        auto world=coreworld::instance(c->get_device(),s,ranges,sampleOffsets?&offsets:nullptr);
        if(timing) timing->b4End=actortiming::now();
        return world;
    };
    auto actorBranch=[&]{
        if(!actor || !actor->gbuffer || !actor->world || selected.resources.partial ||
           actor->model!=model || !actor->ticket || actor->ticket!=source.ticket) return;
        try{
            const auto positive=rig::positiveWeightMask(model,unsigned(vbOffset),stride);
            if(model==1010 && !coreactors::trainerSpine(rig::palette(model),positive,source)) return;
            actor->timing.b5Begin=actortiming::now();
            corecompare::sample(actor->hypothesis,c->get_device(),s,ranges,b->tables,source,
                positive,actor->world,offsets,model==1010);
            actor->timing.b5End=actortiming::now();
            // Medium/low trainer LODs return before the regular scene pass.
            // Use its reflected upload-only path, never a pose candidate.
            if(first && model==1010 && viewproof::enabled.load(std::memory_order_relaxed)){
                auto& d=actor->timing.scene;
                d.bind=actortiming::bound(s,b->boundAt,actor->frame,8);
                if(d.bind){
                    bool checked{};std::optional<Vec> origin;
                    d.begin=actortiming::now();
                    coreworld::scene(c->get_device(),s,ranges,checked,origin,&d.audit);
                    d.end=actortiming::now();
                }
            }
        }catch(...){}
    };
    // A 1010 LOD is deliberately not added to regular probe snapshots or
    // Summary. Even a failed diagnostic leaves the player path untouched.
    if(first){
        if(s.shader && !s.shader->truncated && !s.shader->skinTruncated){
            actor->gbuffer=s.shader->vs.find("_Gbuf_Skin@")!=std::string::npos;
            actor->world=readInstance(actor->gbuffer,actor->gbuffer);
            actorBranch();
        }
        return {};
    }
    std::unique_lock lock(guard);
    unsigned i=0;
    while(i<used && !(snapshots[i]==s)) ++i;
    if(i==used){
        if(used==limit){stopped=true;return {};}
        snapshots[used++]=s;
    }
    // Metadata can be deduplicated across frames, poses cannot. Mapping
    // may emit device events, so release the metadata lock before the read.
    lock.unlock();
    // Separate the potential skinning transforms from per-instance mWorld.
    const bool skinPass=s.shader && s.shader->vs.find("_Gbuf_Skin@")!=std::string::npos;
    Summary out{i+1,readInstance(skinPass,(survey || actor) && skinPass)};
    if(actor && s.shader && !s.shader->truncated && !s.shader->skinTruncated){
        actor->gbuffer=skinPass;actor->world=out.world;
        if(out.world && actor->window.screen && actor->ticket==source.ticket && model==8070)try{
            actor->window.sample(c->get_device(),s,ranges,b->boundAt,actor->frame,skinPass);
        }catch(...){actor->window={};}
    }
    if(skinPass){
        out.skinPass=true;
        out.object=coreworld::read(c->get_device(),s,ranges);
        // Never cache or serialize the scene matrices. Compute only the
        // six matched model projections and an isolated height control.
        if(out.world){
            auto fit=rig::fitted(model);
            bool checked=false;
            std::optional<Vec> origin;
            auto* proof=fit && actor && actor->gbuffer && actor->model==model &&
                (model==8070 || (model==1010 && actor->ticket && actor->ticket==source.ticket)) &&
                viewproof::enabled.load(std::memory_order_relaxed)?&actor->timing.scene:nullptr;
            if(proof){
                proof->bind=actortiming::bound(s,b->boundAt,actor->frame,8);
                proof->begin=actortiming::now();
            }
            auto vp=fit?coreworld::scene(c->get_device(),s,ranges,checked,origin,proof?&proof->audit:nullptr):std::optional<coreworld::Matrix>{};
            if(proof)proof->end=actortiming::now();
            if(vp){
                if(proof)proof->observe(*vp,checked,origin);
                SceneSample sample{model,checked};
                if(origin) sample.relative.emplace();
                unsigned k=0;
                for(Vec p:{fit->eye,fit->spine,fit->neck,fit->head,fit->left,fit->right}){
                    Vec local=out.world->fromXR({-p.x,p.y,p.z});
                    Vec world=plus(out.world->position,local);
                    sample.points[k]=coreworld::scenePoint(*vp,world).value_or(XrVector2f{-1,-1});
                    if(origin) (*sample.relative)[k]=coreworld::scenePoint(*vp,minus(world,*origin)).value_or(XrVector2f{-1,-1});
                    world.y=local.y;
                    sample.points[k+6]=coreworld::scenePoint(*vp,world).value_or(XrVector2f{-1,-1});
                    if(origin) (*sample.relative)[k+6]=coreworld::scenePoint(*vp,minus(world,*origin)).value_or(XrVector2f{-1,-1});
                    ++k;
                }
                try{out.scene=std::make_shared<SceneSample>(sample);}catch(...){}
            }
        }
        auto mapping=rig::palette(model);
        if(survey) try{
            auto a=std::make_shared<coreskin::Audit>();
            a->frame=survey;a->model=model;a->probe=out.id;a->offsets=offsets;a->palette=mapping;
            coreskin::sample(*a,*s.shader,selected.resources,b->tables,c->get_device(),
                             out.world,out.object,rig::fitted(model));
            if(selected.resources.partial) a->boneSurvey.reason="partial-layout";
            else corebones::sample(a->boneSurvey,c->get_device(),s,ranges,b->tables,source,
                       rig::positiveWeightMask(model,unsigned(vbOffset),stride),out.world,offsets,selected.resources);
            if(!selected.resources.partial && a->boneSurvey.scalar && !a->boneSurvey.world) try{
                const auto positive=rig::positiveWeightMask(model,unsigned(vbOffset),stride);
                if(actor && actor->gbuffer) actor->timing.b5Begin=actortiming::now();
                corecompare::sample(a->branches,c->get_device(),s,ranges,b->tables,source,
                    positive,out.world,offsets);
                if(actor && actor->gbuffer) actor->timing.b5End=actortiming::now();
            }catch(...){}
            out.audit=std::move(a);
        }catch(...){}
        // Never repeat the sparse probe for the same draw.
        if(actor && out.audit) actor->hypothesis=out.audit->branches;
        else if(!survey) actorBranch();
        // A base-skeleton row number does not identify a mesh-local entry.
        // The shader declares only two object transforms, regardless of CBV size.
        if(mapping.fromBase || !mapping.size || mapping.size>2) return out;
        try{
            out.skin=std::make_shared<std::array<std::optional<Camera>,6>>();
            for(unsigned k=0;k<6;++k){
                auto joint=mapping.slot[k];
                if(joint<0) continue;
                (*out.skin)[k]=coreworld::meshTransform(c->get_device(),s,ranges,mapping.size,joint);
            }
        }catch(...){out.skin.reset();}
    }
    return out;
}
inline void report(Summary summary){
    if(!summary.id) return;
    std::lock_guard lock(guard);
    if(summary.id>used || logged[summary.id-1]) return;
    logged[summary.id-1]=true;
    const auto& s=snapshots[summary.id-1];
    LOGI("core CBV probe=%u candidate=%u layout=%u slots=%u incomplete=%u",
         summary.id,s.model,s.layout,s.count,unsigned(s.incomplete));
    LOGI("core bindings probe=%u params=%u VSrootMask=%llx VSconstantsMask=%llx tableMask=%llx boundMask=%llx VSresolved=%u/%u",
         summary.id,s.params,s.rootMask,s.constants,s.tableMask,s.bound,s.resolved,s.declared);
    LOGI("core descriptors probe=%u CBVwrites=%u CBVstored=%u allCopies=%u unknownDest=%u",
         summary.id,coretables::writes.load(),coretables::stored.load(),
         coretables::copiesSeen.load(),coretables::unknown.load());
    corevs::report(summary.id,s.shader);
    if(s.shader && s.shader->usage.address)
        LOGI("core t25 probe=%u rawViews=%u rawWrites=%u rawCopies=%u nullViews=%u nullWrites=%u nullCopies=%u",
             summary.id,coretables::rawViews.load(),coretables::rawWrites.load(),coretables::rawCopies.load(),
             coretables::nullViews.load(),coretables::nullWrites.load(),coretables::nullCopies.load());
    for(unsigned i=0;i<roots;++i) if(s.active&(1ull<<i)){
        const auto& v=s.slots[i];
        LOGI("core CBV probe=%u root=%u binding=%u b=%d space=%d range=%llu capacity=%llu heap=%u table=%u",
             summary.id,v.root,v.binding,v.reg,v.space,v.range,v.capacity,v.heap,unsigned(v.table));
    }
}
inline void install(){
    using namespace reshade;
    coretables::install();
    register_event<addon_event::init_pipeline>(corevs::init);
    register_event<addon_event::destroy_pipeline>(corevs::destroy);
    register_event<addon_event::bind_pipeline>(bindShader);
    register_event<addon_event::init_pipeline_layout>(layoutInit);
    register_event<addon_event::destroy_pipeline_layout>(layoutDestroy);
    register_event<addon_event::init_command_list>(init);
    register_event<addon_event::destroy_command_list>(release);
    register_event<addon_event::reset_command_list>(reset);
    register_event<addon_event::bind_descriptor_tables>(tables);
    register_event<addon_event::push_descriptors>(push);
}
} // namespace ac6::coreprobe
