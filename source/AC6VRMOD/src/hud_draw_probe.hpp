#pragma once
#include "hud_delta.hpp"
#include "lock_blend.hpp"
#include "shader_probe.hpp"
#include "hud_geometry.hpp"
#include "garage_draw_measure.hpp"
#include "hud_declarations.hpp"
#include "hud_stencil.hpp"
#include "hud_observation.hpp"
#include "gauge_prefix_events.hpp"
#include "core_descriptor_tables.hpp"
#include "log.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <string>
#include <vector>

// AC TEST OPERATION only. Inspect the game's original bindings before the
// existing HUD redirector. No command recording, GPU reads, or draw overrides.
namespace ac6::passes::hudtrace {
namespace api=reshade::api;
using Id=uint64_t;
using Index=coretables::Index;
constexpr unsigned MaxSlots=12, MaxRoots=32, MaxRows=1024, MaxList=384;
struct Surface {
    Id handle{};
    unsigned width{},height{},format{};
};
struct Source {
    Surface surface{};
    unsigned generation{};
};
struct TableCache {
    std::unordered_map<Id,Source> views;
    std::unordered_map<Id,unsigned> live;
    std::unordered_map<Index,Source,coretables::Hash> entries;
    unsigned serial{};
    void clear(){views.clear();live.clear();entries.clear();}
    void view(Id handle,Surface target){
        views.erase(handle);
        if(!target.handle) return;
        if(views.size()>=32768 || live.size()>=32768) clear();
        auto& token=live[target.handle];
        if(!token) token=++serial;
        views[handle]={target,token};
    }
    Source valid(Source s) const {
        auto it=live.find(s.surface.handle);
        return it!=live.end() && it->second==s.generation?s:Source{};
    }
    Source lookup(Id view) const {
        auto it=views.find(view);
        return it!=views.end()?valid(it->second):Source{};
    }
    Source lookup(Index key) const {
        auto it=entries.find(key);
        return it!=entries.end()?valid(it->second):Source{};
    }
    void write(Index key,Source s){
        if(!s.surface.handle){entries.erase(key);return;}
        if(entries.size()>=65536) entries.clear();
        entries[key]=s;
    }
    void copy(Index dst,Index src,unsigned count){
        if(!coretables::valid(dst,count) || count>1024){entries.clear();return;}
        const bool known=coretables::valid(src,count) && !(src.heap==dst.heap &&
            src.offset<dst.offset+count && dst.offset<src.offset+count);
        for(unsigned j=0;j<count;++j,++src.offset,++dst.offset)
            write(dst,known?lookup(src):Source{});
    }
};
struct Slot {unsigned root,binding,reg,space;};
struct CBSpec {Slot slot;unsigned words{};bool vertex{},pixel{};};
struct CBBind {
    api::buffer_range direct{};
    api::descriptor_table table{};
    unsigned mask{};
    std::array<unsigned,16> words{};
};
struct Layout {
    bool readOnlyRanges{};
    std::array<Slot,MaxSlots> slots{};
    unsigned count{};bool partial{};
    std::array<CBSpec,hudgeo::maxCB> cb{};
    unsigned cbCount{};bool cbPartial{};
};
using DeclaredSize=unsigned(*)(Id,unsigned,unsigned);
inline DeclaredSize declaredSize{};
inline bool gaugeOrigins{};
inline bool prefixAudit{};
inline PrefixOrder::Evidence prefixSummary{}; // protected by guard
// Static ReShade RT0 enums only. A white replay can saturate with several
// blend operations, so it cannot establish the intended composition by itself.
struct BlendEvidence {
    int rgbSrc=-1,rgbDst=-1,rgbOp=-1,alphaSrc=-1,alphaDst=-1,alphaOp=-1,logic=-1,atoc=-1;
    void record(const api::blend_desc& b){
        rgbSrc=int(b.source_color_blend_factor[0]);rgbDst=int(b.dest_color_blend_factor[0]);
        rgbOp=int(b.color_blend_op[0]);
        alphaSrc=int(b.source_alpha_blend_factor[0]);alphaDst=int(b.dest_alpha_blend_factor[0]);
        alphaOp=int(b.alpha_blend_op[0]);
        logic=b.logic_op_enable[0]?int(b.logic_op[0]):-1;atoc=int(b.alpha_to_coverage_enable);
    }
};
struct Shader {
    bool pixelCode{},dptLabel{},vsVfx{};
    garagedraw::Compute compute{};
    bool extraStages{};
    unsigned id{};
    Id handle{};
    bool xy{};
    int blend=-1;
    BlendEvidence rt0;
    Declarations vertex,pixel;
    int depthWrite=-1,stencilWrite=-1;
    stencil::Pipeline output;
    std::string vs,ps,inputs;
};
using Buffer=hudgeo::Buffer;
inline huddelta::Once delta;
inline bool distanceTailEnabled{};
inline bool deltaEnabled{},deltaSaved{},deltaValidated{},whiteProbe{},gaugeStagesEnabled{},gaugeJointEnabled{};
inline bool prefixEpoch(unsigned n){
    return prefixAudit && gaugeOrigins && deltaEnabled && gaugeStagesEnabled && gaugeJointEnabled &&
           (n==61 || n==62);
}
inline huddelta::Mode deltaMode=huddelta::Mode::pair;
inline std::atomic<bool> deltaReady{};
inline bool (*deltaDeviceCheck)(ID3D12GraphicsCommandList*,ID3D12Resource*){};
inline std::atomic<uint64_t> nextRecording{};
struct Record {
    observation::Snapshot observed;
    stencil::References refs;
    Surface target{},source{};
    Id depth{},sourceOffset{};
    unsigned sourceStride{};
    unsigned views{},topology{},count{},instances{},first{},firstInstance{},list{},ordinal{};
    int base{};
    Buffer vb[2]{},ib{};
    const char* kind="draw";
    std::shared_ptr<const hudgeo::Summary> summary;
    bool limited{};
    unsigned garageSlot{}; // only meaningful in the owning garage epoch
    std::shared_ptr<const Shader> shader;
    std::shared_ptr<const Layout> layout;
    std::array<Index,MaxSlots> reads{};
    std::array<Source,MaxSlots> pushed{};
};
inline std::atomic<size_t> reserved{};
inline constexpr size_t Budget=8*1024*1024/sizeof(Record);
struct __declspec(uuid("7611683F-0DA9-43FC-A339-7F97389C4982")) State {
    unsigned epoch{},ordinal{},dropped{};
    garagedraw::SparkCensus sparks{};
    garagedraw::ComputeBinding cs{};
    bool afterCompute{};
    uint64_t ticket{};
    PrefixOrder prefix;
    stencil::References refs;
    Surface target{};
    Id depth{},signature{};
    unsigned views{},topology{};
    std::shared_ptr<const Shader> shader;
    std::shared_ptr<const Layout> layout;
    std::array<Index,MaxRoots> tables{};
    std::array<CBBind,hudgeo::maxCB> constants{};
    std::array<Source,MaxSlots> pushed{};
    Buffer vb[2]{},ib{};
    std::vector<Record> rows;
    ~State(){reserved-=rows.capacity();}
    bool grow(){
        size_t extra=std::min<size_t>(MaxList-rows.size(),std::max<size_t>(8,rows.size()));
        if(!extra) return false;
        if(reserved.fetch_add(extra)+extra<=Budget){
            try{rows.reserve(rows.size()+extra);return true;}catch(...){}
        }
        reserved-=extra;
        return false;
    }
    void clear(unsigned next){
        auto pool=std::move(rows);
        pool.clear();
        auto token=ticket;
        *this=State{};
        ticket=token;
        rows=std::move(pool);
        epoch=next;
    }
    Record* append(const char* kind){
        // UI compositing is at the tail. Retain that end on overflow.
        if(!dropped && (rows.size()<rows.capacity() || grow())) rows.emplace_back();
        else ++dropped;
        if(rows.empty()) return nullptr;
        auto& r=rows[(dropped+rows.size()-1)%rows.size()];
        r={};
        r.ordinal=ordinal;r.kind=kind;
        return &r;
    }
};
inline std::mutex guard;
inline std::atomic<unsigned> epoch{};
inline std::atomic<bool> watching{};
inline bool garageDischarge{}; // constant after installation, AC TEST garage motion only
inline std::atomic<uint64_t> queueId{};
inline std::atomic<unsigned> width{},height{};
inline TableCache cache;
inline std::unordered_map<Id,std::shared_ptr<Shader>> shaders;
inline std::unordered_map<Id,std::shared_ptr<Layout>> layouts;
inline unsigned pipelineSerial{},lists{},dropped{},overwritten{};
inline std::vector<Record> frame;
inline Surface surface(api::device* dev,api::resource resource){
    if(!resource.handle) return {};
    auto d=dev->get_resource_desc(resource);
    if(d.type!=api::resource_type::texture_2d) return {resource.handle};
    return {resource.handle,d.texture.width,d.texture.height,unsigned(d.texture.format)};
}
inline bool watch(api::device* d){
    return watching.load(std::memory_order_relaxed) && d->get_api()==api::device_api::d3d12;
}
inline void initView(api::device* d,api::resource resource,api::resource_usage usage,
                     const api::resource_view_desc& desc,api::resource_view view){
    if(!watch(d) || !view.handle) return;
    Surface s{};
    if((unsigned(usage)&unsigned(api::resource_usage::shader_resource)) &&
       desc.type!=api::resource_view_type::buffer && resource.handle) s=surface(d,resource);
    std::lock_guard lock(guard);
    try{cache.view(view.handle,s.width?s:Surface{});}catch(...){cache.clear();}
}
inline void endView(api::device* d,api::resource_view view){
    if(!watch(d)) return;
    std::lock_guard lock(guard);cache.views.erase(view.handle);
}
inline void endResource(api::device* d,api::resource r){
    if(!watch(d)) return;
    std::lock_guard lock(guard);cache.live.erase(r.handle);
}
inline bool update(api::device* d,uint32_t count,const api::descriptor_table_update* u){
    if(!watch(d) || !u) return false;
    for(unsigned i=0;i<count;++i){
        auto& v=u[i];
        if(v.type==api::descriptor_type::sampler || !v.count) continue;
        auto dst=coretables::index(d,v.table,v.binding);
        std::lock_guard lock(guard);
        if(v.array_offset || v.count>1024 || !coretables::valid(dst,v.count)){cache.entries.clear();continue;}
        const auto views=v.type==api::descriptor_type::shader_resource_view?
            static_cast<const api::resource_view*>(v.descriptors):nullptr;
        try{
            for(unsigned j=0;j<v.count;++j,++dst.offset)
                cache.write(dst,views?cache.lookup(views[j].handle):Source{});
        }catch(...){cache.entries.clear();}
    }
    return false;
}
inline bool copies(api::device* d,uint32_t count,const api::descriptor_table_copy* c){
    if(!watch(d) || !c) return false;
    for(unsigned i=0;i<count;++i){
        auto& v=c[i];
        if(!v.count) continue;
        auto from=coretables::index(d,v.source_table,v.source_binding);
        auto to=coretables::index(d,v.dest_table,v.dest_binding);
        std::lock_guard lock(guard);
        if(v.dest_array_offset){cache.entries.clear();continue;}
        try{cache.copy(to,v.source_array_offset?Index{}:from,v.count);}
        catch(...){cache.entries.clear();}
    }
    return false;
}
inline Layout describe(unsigned count,const api::pipeline_layout_param* params){
    using Type=api::pipeline_layout_param_type;
    Layout layout{};
    layout.readOnlyRanges=observation::rangesReadOnly(count,params);
    layout.partial=count>MaxRoots;
    for(unsigned root=0;params && root<std::min(count,MaxRoots);++root){
        auto& p=params[root];
        auto cb=[&](unsigned binding,unsigned reg,unsigned space,api::shader_stage mask,unsigned words=0){
            if(!(unsigned(mask)&unsigned(api::shader_stage::pixel|api::shader_stage::vertex))) return;
            if(layout.cbCount>=hudgeo::maxCB){layout.cbPartial=true;return;}
            layout.cb[layout.cbCount++]={{root,binding,reg,space},words,
                (unsigned(mask)&unsigned(api::shader_stage::vertex))!=0,
                (unsigned(mask)&unsigned(api::shader_stage::pixel))!=0};
        };
        if(p.type==Type::push_constants){
            auto& r=p.push_constants;
            if(r.count) cb(r.binding,r.dx_register_index,r.dx_register_space,r.visibility,r.count);
        }
        auto table=[&](const auto& block){
            if(!block.ranges || block.count>256){layout.partial=true;return;}
            for(unsigned j=0;j<block.count;++j){
                auto& r=block.ranges[j];
                if(r.type==api::descriptor_type::constant_buffer){
                    for(unsigned k=0;k<std::min(r.count,hudgeo::maxCB);++k){
                        if(k>UINT32_MAX-r.binding || k>UINT32_MAX-r.dx_register_index){layout.cbPartial=true;break;}
                        cb(r.binding+k,r.dx_register_index+k,r.dx_register_space,r.visibility);
                    }
                    if(r.count>hudgeo::maxCB) layout.cbPartial=true;
                }
                if(r.type!=api::descriptor_type::shader_resource_view ||
                   !(unsigned(r.visibility)&unsigned(api::shader_stage::pixel))) continue;
                for(unsigned k=0;k<r.count;++k){
                    if(layout.count>=MaxSlots || k>UINT32_MAX-r.binding || k>UINT32_MAX-r.dx_register_index){
                        layout.partial=true;break;
                    }
                    layout.slots[layout.count++]={root,r.binding+k,r.dx_register_index+k,r.dx_register_space};
                }
            }
        };
        if(p.type==Type::push_descriptors){
            struct One {unsigned count;const api::descriptor_range* ranges;};
            table(One{1,&p.push_descriptors});
        }
        if(p.type==Type::descriptor_table || p.type==Type::push_descriptors_with_ranges) table(p.descriptor_table);
        if(p.type==Type::descriptor_table_with_flags || p.type==Type::push_descriptors_with_ranges_and_flags)
            table(p.descriptor_table_with_flags);
    }
    return layout;
}
inline void layoutInit(api::device* d,uint32_t n,const api::pipeline_layout_param* params,api::pipeline_layout layout){
    if(!watch(d) || !layout.handle) return;
    std::lock_guard lock(guard);
    try{
        layouts.erase(layout.handle);
        if(layouts.size()<4096) layouts[layout.handle]=std::make_shared<Layout>(describe(n,params));
    }catch(...){layouts.clear();}
}
inline void layoutEnd(api::device* d,api::pipeline_layout layout){
    if(watch(d)){std::lock_guard lock(guard);layouts.erase(layout.handle);}
}
inline void pipelineInit(api::device* d,api::pipeline_layout,uint32_t n,const api::pipeline_subobject* objects,api::pipeline p){
    if(!watch(d) || !objects || !p.handle) return;
    using Type=api::pipeline_subobject_type;
    try{
        auto shader=std::make_shared<Shader>();
        shader->handle=p.handle;
        const api::shader_desc *vs=nullptr,*ps=nullptr;
        for(unsigned i=0;i<n;++i){
            const auto& o=objects[i];
            if(!o.data || !o.count) continue;
            if(o.type==Type::geometry_shader || o.type==Type::hull_shader || o.type==Type::domain_shader)
                shader->extraStages|=static_cast<const api::shader_desc*>(o.data)->code_size!=0;
            if(o.type==Type::vertex_shader || o.type==Type::pixel_shader){
                auto code=static_cast<const api::shader_desc*>(o.data);
                (o.type==Type::vertex_shader?vs:ps)=code;
                (o.type==Type::vertex_shader?shader->vs:shader->ps)=shaderLabel(code->code,code->code_size);
            }else if(garageDischarge && o.type==Type::compute_shader){
                auto code=static_cast<const api::shader_desc*>(o.data);
                if(code->code && code->code_size)
                    shader->compute=garagedraw::computeName(shaderLabel(code->code,code->code_size));
            }else if(o.type==Type::depth_stencil_state){
                const auto& ds=*static_cast<const api::depth_stencil_desc*>(o.data);
                shader->depthWrite=ds.depth_enable && ds.depth_write_mask;
                shader->stencilWrite=ds.stencil_enable && (ds.front_stencil_write_mask || ds.back_stencil_write_mask);
                shader->output.depth(ds);
            }else if(o.type==Type::blend_state){
                const auto& blend=*static_cast<const api::blend_desc*>(o.data);
                shader->blend=int(blend.blend_enable[0]);
                shader->rt0.record(blend);
                shader->output.blend(blend);
            }else if(o.type==Type::input_layout){
                for(unsigned j=0;j<std::min(16u,o.count);++j){
                    const auto& e=static_cast<const api::input_element*>(o.data)[j];
                    if(!j && e.semantic && std::string_view(e.semantic)=="SV_Position" && !e.semantic_index &&
                       !e.buffer_binding && !e.offset && !e.instance_step_rate && unsigned(e.format)==16)
                        shader->xy=true; // DXGI_FORMAT_R32G32_FLOAT at offset 0, per vertex
                    if(j) shader->inputs+=';';
                    if(e.semantic) for(unsigned k=0;k<24 && e.semantic[k];++k){
                        char ch=e.semantic[k];shader->inputs+=ch>32 && ch<127?ch:'_';
                    }
                    shader->inputs+=std::to_string(e.semantic_index)+"@"+std::to_string(e.buffer_binding)+
                        ":"+std::to_string(e.offset)+":"+std::to_string(unsigned(e.format));
                }
                if(o.count>16) shader->inputs+=";...";
            }
        }
        if(garageDischarge){
            shader->pixelCode=ps && ps->code && ps->code_size;
            shader->dptLabel=shader->vs.find("_Dpt")!=std::string::npos;
            shader->vsVfx=shader->vs.starts_with("VS_VFX_");
        }
        if(shader->xy){
            if(vs) shader->vertex=declarations(vs->code,vs->code_size,true);
            if(ps) shader->pixel=declarations(ps->code,ps->code_size,false);
        }
        std::lock_guard lock(guard);
        shaders.erase(p.handle);
        if(shaders.size()<16384){shader->id=++pipelineSerial;shaders[p.handle]=std::move(shader);}
    }catch(...){std::lock_guard lock(guard);shaders.erase(p.handle);}
}
inline void pipelineEnd(api::device* d,api::pipeline p){
    if(watch(d)){std::lock_guard lock(guard);shaders.erase(p.handle);}
}
inline void init(api::command_list* c){
    if(!watch(c->get_device())) return;
    try{c->create_private_data<State>();}catch(...){watching=false;epoch=0;}
}
inline void release(api::command_list* c){
    if(c->get_device()->get_api()==api::device_api::d3d12 && c->get_private_data<State>())
    {
        if(deltaEnabled)delta.retire(c->get_private_data<State>()->ticket);
        c->destroy_private_data<State>();
    }
}
inline void reset(api::command_list* c){
    if(auto s=c->get_private_data<State>()){
        if(deltaEnabled){delta.retire(s->ticket);s->ticket=++nextRecording;}
        s->epoch=0;
    }
}
inline State* state(api::command_list* c){
    unsigned n=epoch.load(std::memory_order_relaxed);
    if(!n) return nullptr;
    auto st=c->get_private_data<State>();
    if(st && st->epoch!=n) st->clear(n);
    return st;
}
inline void bindGarage(State& st,bool graphics,bool compute,const Shader* s) noexcept {
    // D3D12 PSO replacement. Never carry an old CS across graphics, bundle or unknown binds.
    st.cs={};
    if(compute && s && s->compute!=garagedraw::Compute::Missing)
        st.cs={s->compute,s->id};
    st.afterCompute=!graphics || st.cs.kind!=garagedraw::Compute::Missing;
}
inline void pipeline(api::command_list* c,api::pipeline_stage stages,api::pipeline p){
    auto st=state(c);
    if(!st) return;
    const bool graphics=(unsigned(stages)&unsigned(api::pipeline_stage::pixel_shader))!=0;
    const bool compute=(unsigned(stages)&unsigned(api::pipeline_stage::compute_shader))!=0;
    const bool garage=garageDischarge && st->epoch>=0x80000000u;
    if(!graphics && !(garage && compute)) return;
    std::lock_guard lock(guard);
    auto it=shaders.find(p.handle);
    if(garage) bindGarage(*st,graphics,compute,it==shaders.end()?nullptr:it->second.get());
    if(graphics) st->shader=it==shaders.end()?nullptr:it->second;
}
inline void dynamic(api::command_list* c,uint32_t n,const api::dynamic_state* states,const uint32_t* values){
    auto st=state(c);
    if(st) st->refs.observe(n,states,values);
    if(st && states && values) for(unsigned i=0;i<n;++i)
        if(states[i]==api::dynamic_state::primitive_topology) st->topology=values[i];
}
inline void secondary(api::command_list* c,api::command_list*){
    // The bundle may change PSO and reference state without a primary-list bind.
    if(auto st=state(c)){st->refs={};st->shader.reset();st->cs={};}
}
inline bool prefixClear(api::command_list* c,api::resource_view view,const float color[4],uint32_t rects,const api::rect*){
    if(!prefixEpoch(epoch.load(std::memory_order_relaxed)) || !view.handle)return false;
    if(auto st=state(c);st && prefixEpoch(st->epoch) && !st->ordinal){
        const auto rt=c->get_device()->get_resource_from_view(view);
        st->prefix.clear(rt.handle,view.handle,!rects && color,
                         color && !color[0] && !color[1] && !color[2] && !color[3]);
    }
    return false;
}
inline void targets(api::command_list* c,uint32_t count,const api::resource_view* views,api::resource_view dsv){
    auto st=state(c);
    if(!st) return;
    auto d=c->get_device();
    st->views=count;
    st->target=count && views && views->handle?surface(d,d->get_resource_from_view(*views)):Surface{};
    if(prefixEpoch(st->epoch) && !st->ordinal)st->prefix.bind(st->target.handle,count==1 && views?views->handle:0);
    st->depth=dsv.handle?d->get_resource_from_view(dsv).handle:0;
}
inline bool begin(api::command_list* c,uint32_t n,const api::render_pass_render_target_desc* views,
                  const api::render_pass_depth_stencil_desc* ds,api::render_pass_flags){
    targets(c,n,n && views?&views->view:nullptr,ds?ds->view:api::resource_view{});
    return false;
}
inline bool end(api::command_list* c){targets(c,0,nullptr,{});return false;}
inline void vertices(api::command_list* c,uint32_t first,uint32_t count,const api::resource* buffers,
                     const uint64_t* offsets,const uint32_t* strides){
    auto st=state(c);
    if(st && first<2) for(unsigned i=0;i<count && i<2-first;++i)
        st->vb[first+i]=buffers && buffers[i].handle?Buffer{buffers[i].handle,offsets?offsets[i]:0,
                                                          strides?strides[i]:0}:Buffer{};
}
inline void indices(api::command_list* c,api::resource buffer,uint64_t offset,uint32_t size){
    if(auto st=state(c)) st->ib=buffer.handle?Buffer{buffer.handle,offset,size}:Buffer{};
}
inline State* binding(api::command_list* c,api::shader_stage stages,api::pipeline_layout layout){
    auto st=state(c);
    if(!st || !(unsigned(stages)&unsigned(api::shader_stage::all_graphics))) return nullptr;
    // A new graphics root signature also invalidates preceding pixel slots
    // when the first binding on that signature is vertex-only.
    if(st->signature!=layout.handle){
        st->tables={};st->pushed={};st->constants={};st->signature=layout.handle;
        std::lock_guard lock(guard);
        auto it=layouts.find(layout.handle);
        st->layout=it==layouts.end()?nullptr:it->second;
    }
    return st;
}
inline void tables(api::command_list* c,api::shader_stage stages,api::pipeline_layout layout,
                   uint32_t first,uint32_t count,const api::descriptor_table* values,uint32_t dynamicCount,const uint32_t*){
    auto st=binding(c,stages,layout);
    if(!st || !st->layout || first>=MaxRoots) return;
    for(unsigned i=0;i<st->layout->cbCount;++i){
        unsigned root=st->layout->cb[i].slot.root;
        if(root<first || root-first>=count) continue;
        st->constants[i]={};
        if(values && !dynamicCount) st->constants[i].table=values[root-first];
    }
    if(!(unsigned(stages)&unsigned(api::shader_stage::pixel))) return;
    unsigned seen=0;
    for(unsigned i=0;i<st->layout->count;++i){
        auto& slot=st->layout->slots[i];
        if(slot.root<first || slot.root-first>=count) continue;
        if(!(seen&(1u<<slot.root))){
            st->tables[slot.root]=values && !dynamicCount?
                coretables::index(c->get_device(),values[slot.root-first],0):Index{};
            seen|=1u<<slot.root;
        }
        st->pushed[i]={};
    }
}
inline void push(api::command_list* c,api::shader_stage stages,api::pipeline_layout layout,
                 uint32_t root,const api::descriptor_table_update& update){
    auto st=binding(c,stages,layout);
    if(!st || !st->layout || root>=MaxRoots) return;
    for(unsigned i=0;i<st->layout->cbCount;++i){
        auto& spec=st->layout->cb[i];
        if(spec.slot.root!=root || spec.words) continue;
        auto& input=st->constants[i];
        if(update.type==api::descriptor_type::constant_buffer && update.descriptors &&
           !update.array_offset && spec.slot.binding>=update.binding && spec.slot.binding-update.binding<update.count){
            input={};
            input.direct=static_cast<const api::buffer_range*>(update.descriptors)[spec.slot.binding-update.binding];
        }else if(update.type==api::descriptor_type::constant_buffer) input={};
    }
    if(!(unsigned(stages)&unsigned(api::shader_stage::pixel))) return;
    st->tables[root]={};
    std::lock_guard lock(guard);
    for(unsigned i=0;i<st->layout->count;++i){
        auto slot=st->layout->slots[i];
        if(slot.root!=root || slot.binding<update.binding || slot.binding-update.binding>=update.count) continue;
        auto views=static_cast<const api::resource_view*>(update.descriptors);
        st->pushed[i]=views && !update.array_offset && update.type==api::descriptor_type::shader_resource_view?
            cache.lookup(views[slot.binding-update.binding].handle):Source{};
    }
}
// Read only explicitly bounded, CPU upload ranges during this draw. No
// resource reference, raw vertex, index, constant or texture contents survive.
inline std::atomic<unsigned> measured{},mappedBytes{};
constexpr unsigned MaxMapped=2u<<20;
struct Reader {
    api::device* dev;
    std::atomic<unsigned>& byteCounter=mappedBytes;
    hudgeo::Memory info(Id handle) const{
        if(!handle) return {};
        auto desc=dev->get_resource_desc(api::resource{handle});
        if(desc.type!=api::resource_type::buffer) return {};
        return {desc.buffer.size,unsigned(desc.heap),desc.heap==api::memory_heap::upload};
    }
    template<class Visit>
    bool read(Id handle,hudgeo::Range range,Visit visit) const{
        if(range.begin>=range.end || range.end-range.begin>hudgeo::maxVertexBytes) return false;
        unsigned bytes=unsigned(range.end-range.begin);
        if(byteCounter.fetch_add(bytes)+bytes>MaxMapped) return false;
        void* data=nullptr;
        if(!dev->map_buffer_region(api::resource{handle},range.begin,bytes,api::map_access::read_only,&data))
            return false;
        if(data) visit(static_cast<const unsigned char*>(data));
        dev->unmap_buffer_region(api::resource{handle});
        return data!=nullptr;
    }
};
inline void constants(api::command_list* c,api::shader_stage stages,api::pipeline_layout layout,
                      uint32_t root,uint32_t first,uint32_t count,const void* data){
    auto st=binding(c,stages,layout);
    if(!st || !st->layout) return;
    for(unsigned i=0;i<st->layout->cbCount;++i){
        auto& spec=st->layout->cb[i];
        if(spec.slot.root!=root || !spec.words) continue;
        auto& range=st->constants[i];
        if(!data || first>spec.words || count>spec.words-first){range={};continue;}
        for(unsigned j=0;j<count && first+j<16;++j){
            range.mask|=1u<<(first+j);
            std::memcpy(&range.words[first+j],static_cast<const unsigned char*>(data)+4*j,4);
        }
    }
}
template<class Read>
inline void inspectConstants(const State& st,Read& reader,hudgeo::Summary& out,
                             garagedraw::Evidence* garage=nullptr){
    if(!st.layout) return;
    out.partial=st.layout->cbPartial;
    for(unsigned i=0;i<st.layout->cbCount;++i){
        auto& spec=st.layout->cb[i];
        auto& input=st.constants[i];
        auto& snap=out.constants[out.count++];
        auto slot=spec.slot;
        snap.root=slot.root;snap.reg=slot.reg;snap.space=slot.space;
        if(spec.words){
            snap.mask=input.mask;
            if(input.mask) hudgeo::digest(snap,reinterpret_cast<const unsigned char*>(input.words.data()),
                                          std::min(16u,spec.words)*4);
            continue;
        }
        auto cb=input.direct;
        if(input.table.handle) cb=coretables::lookup(reader.dev,input.table,slot.binding).range;
        if(!cb.buffer.handle) continue;
        snap.buffer=cb.buffer.handle;snap.offset=cb.offset;
        auto resource=reader.info(cb.buffer.handle);
        if(!resource.upload){snap.status="not-upload";continue;}
        uint64_t size=cb.size;
        unsigned declared=declaredSize && spec.vertex && st.shader?
            declaredSize(st.shader->handle,slot.reg,slot.space):0;
        if(st.shader && !slot.space && slot.reg<2){
            unsigned vs=spec.vertex?st.shader->vertex.bytes[slot.reg]:0;
            unsigned ps=spec.pixel?st.shader->pixel.bytes[slot.reg]:0;
            if((vs && declared && vs!=declared) || (ps && ((vs && vs!=ps) || (declared && declared!=ps)))){
                snap.status="conflict";continue;
            }
            if(!declared) declared=vs?vs:ps;
        }
        if(size==UINT64_MAX) size=declared;
        if(!size){snap.status="unbounded";continue;}
        if(cb.offset%256 || cb.offset>resource.capacity || size>resource.capacity-cb.offset ||
           size>65536 || declared>size){
            if(!slot.reg && !slot.space && deltaMode==huddelta::Mode::distanceProbe){
                out.b0Capacity=resource.capacity;out.b0Bound=cb.size;
                out.b0Effective=size;out.b0Declared=declared;
            }
            snap.status="range";continue;
        }
        unsigned bytes=unsigned(std::min<uint64_t>(64,declared?declared:size));
        const bool inspect=garage && garage->selected && !out.partial && spec.vertex &&
            !slot.space && !slot.reg && !slot.root && st.shader && !st.shader->extraStages &&
            declared && declared==st.shader->vertex.bytes[0];
        // One existing UPLOAD mapping. Only the help-text batch can ask
        // for its full declared 24 groups. The legacy digest stays at 64.
        unsigned sample=inspect && st.vb[0].stride==24 && declared==1536?declared:bytes;
        if(!reader.read(snap.buffer,{snap.offset,snap.offset+sample},
            [&](const unsigned char* data){
                hudgeo::digest(snap,data,bytes);
                if(inspect)garage->observe(data,sample,st.vb[0].stride);
                // Reuse the already bounded read and the garage's float4 model.
                // Do not enlarge the mapping or store constants/texture pixels.
                if(gaugeOrigins && !garage && (st.epoch==61 || st.epoch==62) &&
                   spec.vertex && !slot.reg && !slot.root && !slot.space &&
                   !out.partial && st.shader && !st.shader->extraStages &&
                   declared==st.shader->vertex.bytes[0] && bytes==64 &&
                   (st.vb[0].stride==12 || st.vb[0].stride==16 || st.vb[0].stride==20)){
                    garagedraw::Evidence hypothesis;
                    hypothesis.observe(data,bytes,st.vb[0].stride);
                    auto& g=out.geometry;
                    for(unsigned j=0;j<hypothesis.count && g.originCount<g.origins.size();++j){
                        const auto& h=hypothesis.estimates[j];
                        g.origins[g.originCount++]={h.offset,h.x,h.y,h.sx,h.sy};
                    }
                }
            })) snap.status="map";
    }
}
inline bool uiInput(const State& st){
    return st.shader && st.shader->xy && st.views==1 && st.target.format==28 &&
        st.target.width==width.load(std::memory_order_relaxed) && st.target.height==height.load(std::memory_order_relaxed)
        && st.topology==4 && !st.vb[1].id;
}
inline void measure(api::command_list* list,const State& st,Record& r){
    if(!list || !uiInput(st) || r.source.handle || !r.count || !r.instances) return;
    if(measured.fetch_add(1)>=hudgeo::maxDraws){r.limited=true;return;}
    Reader reader{list->get_device()};
    auto summary=std::make_shared<hudgeo::Summary>();
    summary->geometry=hudgeo::measure(reader,r.vb[0],r.ib,!std::strcmp(r.kind,"indexed"),r.first,r.count,r.base);
    inspectConstants(st,reader,*summary);
    r.summary=std::move(summary);
}
inline bool keepTarget(const State& st,unsigned w,unsigned h){
    // Include intermediate single-target composites at smaller resolutions
    // and all full-size 8/10-bit passes, even with a depth attachment.
    unsigned f=st.target.format;
    bool full=st.target.width==w && st.target.height==h;
    bool color=(f>=27 && f<=29) || (f>=87 && f<=93) || f==24;
    return st.target.handle && ((!st.depth && st.views==1) || (full && color) ||
        (st.shader && st.shader->ps.find("BlendUI")!=std::string::npos));
}
inline bool note(State* st,const char* kind,unsigned count,unsigned instances,unsigned first,int base,
                 unsigned firstInstance,Buffer indirect={},api::command_list* list=nullptr){
    if(!st) return false;
    ++st->ordinal;
    const bool keep=keepTarget(*st,width.load(std::memory_order_relaxed),height.load(std::memory_order_relaxed));
    if(st->epoch>=0x80000000u){
        auto* s=st->shader.get();
        const auto& rt=st->target;
        st->sparks.note(s!=nullptr,s?std::string_view(s->ps):std::string_view{},keep,
            std::strcmp(kind,"draw") && std::strcmp(kind,"indexed"),
            st->ordinal,s?s->id:0,rt.width,rt.height,rt.format);
        if(garageDischarge && s){
            auto& fx=st->sparks;
            if(!st->afterCompute && s->vsVfx){++fx.vsVfx;fx.vsVfxExcluded+=!keep;}
            if(s->ps.empty() && (keep?fx.retained:fx.rejected).note(!st->afterCompute,s->pixelCode,
                    s->dptLabel,s->xy,st->views && rt.handle,s->output.colorMask,s->blend) &&
                    !fx.firstBlend.ordinal)
                fx.firstBlend={0,st->ordinal,s->id,rt.width,rt.height,rt.format,unsigned(keep),
                    unsigned(std::strcmp(kind,"draw") && std::strcmp(kind,"indexed"))};
        }
    }
    if(!keep) return false;
    try{
        auto r=st->append(kind);
        if(!r) return false;
        r->shader=st->shader;r->target=st->target;r->views=st->views;r->depth=st->depth;
        r->refs=st->refs;
        r->topology=st->topology;r->vb[0]=st->vb[0];r->vb[1]=st->vb[1];r->ib=st->ib;
        r->count=count;r->instances=instances;r->first=first;r->firstInstance=firstInstance;r->base=base;
        r->source.handle=indirect.id;r->sourceOffset=indirect.offset;r->sourceStride=indirect.stride;
        r->layout=st->layout;
        // The normal garage census remains metadata-only. Its optional
        // upload inspection has its own per-Present store and byte budget.
        if(st->epoch<0x80000000u) measure(list,*st,*r);
        else if(list && !indirect.id && uiInput(*st) &&
                (!std::strcmp(kind,"indexed") || !std::strcmp(kind,"draw"))){
            auto window=garagedraw::active.load();
            if(window && window->epoch==st->epoch && epoch.load()==st->epoch){
                r->garageSlot=window->claim();
                if(r->garageSlot){
                    Reader reader{list->get_device(),window->bytes};
                    garagedraw::measure(reader,r->vb[0],r->ib,!std::strcmp(kind,"indexed"),
                        first,count,base,instances,firstInstance,window->shapes[r->garageSlot-1]);
                    auto& shape=window->shapes[r->garageSlot-1];
                    inspectConstants(*st,reader,shape.constants,&shape.evidence);
                }
            }
        }
        if((st->epoch==62 || (deltaEnabled && st->epoch==61)) && list)r->observed.capture(observation::get(list));
        if(prefixEpoch(st->epoch) && st->ordinal==1 && r->target.width==1920 && r->target.height==1080 &&
           r->target.format==28 && r->views==1 && r->count==228 && !std::strcmp(kind,"indexed")){
            auto& o=r->observed;
            st->prefix.first(r->target.handle,o.pass!=0,o.reset!=1 || o.invalid || o.queries || o.streams);
        }
        if(st->layout) for(unsigned i=0;i<st->layout->count;++i){
            auto slot=st->layout->slots[i];
            Index key=st->tables[slot.root];
            if(key.heap && slot.binding<=UINT32_MAX-key.offset){
                key.offset+=slot.binding;r->reads[i]=key;
            }else r->pushed[i]=st->pushed[i];
        }
    }catch(...){++st->dropped;}
    return false;
}
inline bool draw(api::command_list* c,uint32_t n,uint32_t instances,uint32_t first,uint32_t start){
    return note(state(c),"draw",n,instances,first,0,start,{},c);
}
inline bool indexed(api::command_list* c,uint32_t n,uint32_t instances,uint32_t first,int32_t base,uint32_t start){
    return note(state(c),"indexed",n,instances,first,base,start,{},c);
}
inline bool dischargeCall(api::command_list* c,bool viaIndirect,bool unknown=false){
    if(garageDischarge && epoch.load(std::memory_order_relaxed)>=0x80000000u){
        if(auto st=state(c);st && st->epoch>=0x80000000u){
            if(unknown) st->sparks.cs.unknown(st->cs,!st->afterCompute,
                st->shader?std::string_view(st->shader->ps):std::string_view{});
            else st->sparks.cs.note(st->cs,viaIndirect);
        }
    }
    return false;
}
inline bool garageDispatch(api::command_list* c,uint32_t,uint32_t,uint32_t){
    return dischargeCall(c,false);
}
inline bool indirect(api::command_list* c,api::indirect_command type,api::resource b,uint64_t off,uint32_t n,uint32_t stride){
    if(type==api::indirect_command::dispatch || type==api::indirect_command::unknown)
        return dischargeCall(c,true,type==api::indirect_command::unknown);
    if(type!=api::indirect_command::draw && type!=api::indirect_command::draw_indexed) return false;
    return note(state(c),type==api::indirect_command::draw?"indirect":"indexed_indirect",
                n,0,0,0,0,{b.handle,off,stride});
}
inline bool move(api::command_list* c,const char* kind,api::resource src,api::resource dst,
                 uint64_t offset=0,unsigned sub=0){
    auto st=state(c);
    if(!st || !src.handle || !dst.handle) return false;
    ++st->ordinal;
    auto target=surface(c->get_device(),dst);
    if(!target.width) return false;
    try{
        if(auto row=st->append(kind)){
            row->target=target;row->source=surface(c->get_device(),src);
            row->sourceOffset=offset;row->first=sub;
        }
    }catch(...){++st->dropped;}
    return false;
}
inline bool whole(api::command_list* c,api::resource src,api::resource dst){
    return move(c,"copy",src,dst);
}
inline bool texture(api::command_list* c,api::resource src,uint32_t i,const api::subresource_box*,api::resource dst,
                    uint32_t j,const api::subresource_box*,api::filter_mode){
    return move(c,"texture",src,dst,i,j);
}
inline bool upload(api::command_list* c,api::resource src,uint64_t offset,uint32_t,uint32_t,api::resource dst,
                   uint32_t sub,const api::subresource_box*){
    return move(c,"upload",src,dst,offset,sub);
}
inline bool resolve(api::command_list* c,api::resource src,uint32_t i,const api::subresource_box*,api::resource dst,
                    uint32_t j,uint32_t,uint32_t,uint32_t,api::format){
    return move(c,"resolve",src,dst,i,j);
}
// Independent activation only. No change to HUD enable state or replay count.
// Only compare the private black RT between existing white binds. In group
// mode #96 is one draw with four instances and #97 is the closing boundary.
// Slots 0 and 1 are stable. Slots 2 and 3 vary between frames. Require a
// single observed three-draw tuple for EACH varying slot, never a wildcard
// or three independent per-draw allowlists. The two tuple sets vary
// independently, including between a sample and its eligibility witness.
inline unsigned distanceProfiles(const Record& r,unsigned rank){
    if(rank<110 || rank>112 || !r.summary || r.summary->partial)return 0;
    const unsigned col=rank-110;
    static constexpr unsigned fixed[3][2]{
        {0x69691905u,0x8a2ccd36u},{0x69691905u,0x8a97f865u},{0xbdda7618u,0x69691905u}};
    static constexpr unsigned third[3][3]{
        {0x4e176b8du,0x89c826d7u,0xf047c725u}, // F9493
        {0x00910548u,0x3a06d8b2u,0xf047c725u}, // F9458
        {0x743c0a4bu,0xc8b29e13u,0xd6f029a0u}}; // F9740
    static constexpr unsigned fourth[3][3]{
        {0x8867cab7u,0xa7ed6f29u,0x91819477u},
        {0xf7b4d277u,0x6b939809u,0x91819477u},
        {0x2c0b8bf7u,0x8cf7f589u,0x91819477u}};
    unsigned allowed=0;
    for(unsigned i=0;i<r.summary->count;++i){
        const auto& cb=r.summary->constants[i];
        if(cb.reg || cb.space)continue;
        const auto& v=cb.changes;
        if(allowed || v[0]!=fixed[col][0] || v[1]!=fixed[col][1])return 0;
        for(unsigned a=0;a<3;++a)for(unsigned b=0;b<3;++b)
            if(v[2]==third[a][col] && v[3]==fourth[b][col])allowed|=1u<<(3*a+b);
        if(!allowed)return 0;
    }
    return allowed;
}
inline bool deltaBoundary(const Record& r,unsigned rank,huddelta::Mode mode=huddelta::Mode::pair){
    auto& o=r.observed;
    const bool probe=mode==huddelta::Mode::distanceProbe;
    const bool gauge=mode==huddelta::Mode::gaugeText;
    const bool bands=mode==huddelta::Mode::gaugeBands;
    const bool direct=bands && (rank==24 || rank==25 || rank==29 || rank==30);
    const bool text=bands?(rank==26 || rank==27 || rank==31):gauge?rank!=33:probe && rank==111;
    const bool close112=probe && distanceTailEnabled && rank==113;
    const bool end=rank==97 && mode==huddelta::Mode::group;
    if(bands?(rank<23 || rank>31):gauge?(rank<31 || rank>33):probe?(rank<110 || (rank>112 && !close112)):(rank<94 || (rank>96 && !end)))return false;
    const unsigned span=bands?(direct?6u:text && rank!=31?12u:30u):gauge?(text?30u:312u):probe?(rank==110?114u:text?24u:close112?60u:102u):(rank==94?684u:rank==95?750u:30u);
    if(!r.shader || !r.shader->xy || r.shader->extraStages ||
       !r.layout || !r.layout->readOnlyRanges || !r.summary || r.summary->partial ||
       !r.depth || r.target.format!=28 || r.target.width!=1920 || r.target.height!=1080 ||
       r.views!=1 || r.instances!=(rank==96?4u:1u) || r.firstInstance || r.topology!=4 || r.base ||
       r.vb[0].stride!=(text?20u:(end||direct||close112)?12u:16u) || !r.vb[0].id || r.vb[1].id || !r.ib.id || r.ib.stride!=2 ||
       r.count!=span || std::strcmp(r.kind,direct?"draw":"indexed") || (direct && r.first) ||
       r.shader->inputs!=(direct?"SV_Position0@0:0:16;COLOR1@0:8:30":
                             text?"SV_Position0@0:0:16;COLOR0@0:8:28;TEXCOORD0@0:12:16":
                             (end||close112)?"SV_Position0@0:0:16;COLOR0@0:8:28":
                             "SV_Position0@0:0:16;COLOR0@0:8:28;COLOR1@0:12:28") ||
       o.reset!=1 || o.invalid || o.pass || o.queries || o.streams)return false;
    auto& s=*r.shader;
    if(std::strcmp(s.vertex.source,"sm4-5") || std::strcmp(s.pixel.source,"sm4-5") ||
       s.vertex.bytes[0]!=(direct?2304u:(bands||end||text)?64u:1536u) || s.vertex.bytes[1] || s.pixel.bytes[0] || s.pixel.bytes[1] ||
       s.depthWrite || s.output.depthEnable || s.output.enable || s.output.colorMask!=15)return false;
    unsigned hit=0;
    for(unsigned i=0;i<r.summary->count;++i){
        auto& cb=r.summary->constants[i];
        if(cb.reg || cb.space)continue;
        if(!cb.buffer || cb.offset%256 || std::strcmp(cb.status,"observed") || cb.bytes!=64)return false;
        // Across 9764/9773 and 9879/9888 the first two blocks of #97
        // vary. Use only its stable suffix alongside the layout and rank.
        if(bands){
            // Stationary AC TEST only. Check all intervening draws as well as the
            // three indexed boundaries. No allowance for partial or changed CBs.
            constexpr std::array<unsigned,4> keys[]{
                {0x69691905u,0x0973924bu,0xe30f7d5bu,0xeb42da8bu},
                {0x69691905u,0x8a97f865u,0xba77ddadu,0xc748a693u},
                {0x69691905u,0x09d90a7au,0xba89e920u,0x6bce3416u},
                {0x69691905u,0x09f95e25u,0x1e03b6b7u,0x488931f0u},
                {0x69691905u,0x09f95e25u,0x1e03b6b7u,0x488931f0u},
                {0x69691905u,0x895ac3e5u,0x0ec1ccd7u,0x1769a409u},
                {0x69691905u,0x09d90a7au,0xd0a7d959u,0xdbafcb91u},
                {0x69691905u,0x8a97f865u,0xb744c9f9u,0xef987c9du},
                {0x69691905u,0x09f95e25u,0x3eb0a35du,0x40c1b7d2u}};
            if(cb.root || cb.mask || cb.offset!=12288u+(rank-23u)*512u || cb.changes!=keys[rank-23])return false;
        }else if(gauge){
            // The two five-quad commands share a font shader and transform.
            // Require their distinct b0 offsets and the closing batch, never infer AP from a digest.
            if(cb.root || cb.offset!=16384u+(rank-31u)*512u || cb.changes[0]!=0x69691905u ||
               cb.changes[1]!=(text?0x09f95e25u:0x1be9ece7u) ||
               (text && (cb.changes[2]!=0x3eb0a35du || cb.changes[3]!=0x40c1b7d2u)))return false;
        }else if(close112){
            constexpr std::array<unsigned,4> expected{0x431f7594u,0x59c5a208u,0xc7eb2cf1u,0x03eb17f5u};
            if(cb.root || cb.mask || cb.changes!=expected || !s.id || s.blend!=1)return false;
        }else if(probe){
            if(!distanceProfiles(r,rank))return false;
        }else if(end){
            if(cb.changes[2]!=0x00e488a7u || cb.changes[3]!=0x4992f7e0u)return false;
        }else if(cb.changes[0]!=(rank==94?0xf992757fu:0x12f13318u) || cb.changes[1]!=0x9ba69aa8u)return false;
        ++hit;
    }
    return hit==1;
}
inline bool eligibleDelta(const Record& r,unsigned rank){
    return (rank==94 || rank==95) && deltaBoundary(r,rank);
}
// F6107 stationary trainer without lock UI. This profile is admissible
// only as context for gauges. Never let it substitute for a reticle.
inline bool soloGaugeTail(const std::vector<Record>& rows,const Record& anchor,unsigned rank){
    constexpr unsigned counts[]{30,60,6,87,2760,6,87,360,6,6,108,6,6,6,6,6,6,6,6};
    constexpr unsigned strides[]{16,12,12,8,16,12,8,16,20,20,16,12,20,20,12,12,20,20,12};
    constexpr std::array<unsigned,4> keys[]{
        {0x69691905u,0x8f225226u,0x1554e33fu,0x89774e0du},
        {0x431f7594u,0x59c5a208u,0xc7eb2cf1u,0x03eb17f5u}};
    unsigned n=0;
    for(const auto& r:rows)if(r.target.handle==anchor.target.handle){
        if(++n<94)continue;
        if(n>112 || r.ordinal!=anchor.ordinal+(n-rank) || r.list!=anchor.list ||
           !r.shader || !r.shader->xy || r.shader->extraStages || r.depth!=anchor.depth ||
           r.views!=1 || r.topology!=4 || r.base || r.firstInstance || r.vb[1].id ||
           r.count!=counts[n-94] || r.instances!=(n==94?4u:1u) || r.vb[0].stride!=strides[n-94])return false;
        const bool direct=n==96 || n==99 || n==105 || n==108 || n==109 || n==112;
        const bool mask=n==96 || n==97 || n==99 || n==100;
        if(std::strcmp(r.kind,direct?"draw":"indexed") || r.shader->blend!=int(n!=97 && n!=100) ||
           r.shader->output.colorMask!=(mask?0:15) || r.shader->depthWrite || r.shader->output.depthEnable ||
           r.shader->output.enable!=int(n>=96 && n<=101))return false;
        if(n>95)continue;
        if(!r.summary || r.summary->partial || r.shader->vertex.bytes[0]!=1536 ||
           r.shader->inputs!=(n==94?"SV_Position0@0:0:16;COLOR0@0:8:28;COLOR1@0:12:28":
                                     "SV_Position0@0:0:16;COLOR0@0:8:28"))return false;
        unsigned hits=0;
        for(unsigned i=0;i<r.summary->count;++i){
            const auto& cb=r.summary->constants[i];
            if(cb.reg || cb.space)continue;
            if(cb.root || !cb.buffer || cb.bytes!=64 || cb.mask || cb.offset!=(n==94?50688u:51712u) ||
               std::strcmp(cb.status,"observed") || cb.changes!=keys[n-94])return false;
            ++hits;
        }
        if(hits!=1)return false;
    }
    return n==112;
}
// Joint mode still checks #24 and #25 even though only their accumulated
// contribution is read back. #31 must satisfy both classifiers.
inline bool selectedBoundary(const Record& r,unsigned rank,huddelta::Mode mode){
    if(gaugeJointEnabled && mode==huddelta::Mode::gaugeBands && rank>31)
        return deltaBoundary(r,rank,huddelta::Mode::gaugeText);
    return deltaBoundary(r,rank,mode);
}
inline bool validatedPair(const std::vector<Record>& rows,huddelta::Mode mode=huddelta::Mode::pair,unsigned diagnosticCore=0,
                          LockBlend* evidence=nullptr,int64_t stamp=0,unsigned* writes=nullptr,
                          unsigned expectedWrites=0){
    if(writes)*writes=0;
    if(evidence)*evidence={};
    const unsigned start=huddelta::firstRank(mode);
    const bool joint=gaugeJointEnabled && mode==huddelta::Mode::gaugeBands;
    const bool tail=distanceTailEnabled && mode==huddelta::Mode::distanceProbe;
    const unsigned count=joint?11:mode==huddelta::Mode::gaugeBands?9:(mode==huddelta::Mode::group || tail)?4:3;
    if(diagnosticCore && mode==huddelta::Mode::distanceProbe){
        for(const auto& r:rows){
            if(!r.summary || r.target.width!=1920 || r.target.height!=1080 ||
               (r.count!=102 && r.count!=60 && r.count!=114 && r.count!=24))continue;
            const auto& g=*r.summary;
            for(unsigned j=0;j<g.count;++j){
                const auto& c=g.constants[j];
                if(!c.reg && !c.space && !std::strcmp(c.status,"range"))
                    LOGW("AC TEST distance b0 range core=%u list=%u ordinal=%u count=%u offset=%llu capacity=%llu bound=%llu effective=%llu declared=%u",
                         diagnosticCore,r.list,r.ordinal,r.count,(unsigned long long)c.offset,(unsigned long long)g.b0Capacity,
                         (unsigned long long)g.b0Bound,(unsigned long long)g.b0Effective,g.b0Declared);
            }
        }
    }
    const Record* selected[11]{};
    for(auto& r:rows)for(unsigned i=0;i<count;++i){
        if(!selectedBoundary(r,start+i,mode))continue;
        if(selected[i])return false;
        selected[i]=&r;
    }
    const auto* a=selected[0];
    for(unsigned i=0;i<count;++i)if(!selected[i])return false;
    unsigned n=0;
    for(auto& r:rows)if(r.target.handle==a->target.handle){
        if(r.list!=a->list)return false;
        ++n;
        if(n>=start && n<start+count && (&r!=selected[n-start] || a->depth!=r.depth ||
                             r.ordinal!=a->ordinal+(n-start)))return false;
    }
    if(expectedWrites && expectedWrites!=n)return false;
    if(n!=130){
        if(n!=112 || (mode!=huddelta::Mode::gaugeText && mode!=huddelta::Mode::gaugeBands) ||
           !soloGaugeTail(rows,*a,start))return false;
    }
    if(mode==huddelta::Mode::gaugeBands){
        if(joint && !validatedPair(rows,huddelta::Mode::gaugeText,0,nullptr,0,nullptr,n))return false;
        // The same two atlas pairs must persist over all nine commands.
        constexpr unsigned role[]{0,1,1,2,2,0,1,1,2};
        const auto font=selected[3]->pushed[0].surface.handle;
        const auto large=a->pushed[0].surface.handle;
        const auto compactAtlas=selected[5]->pushed[0].surface.handle;
        const auto next=selected[7]->pushed[0].surface.handle;
        if(!font || !large || !compactAtlas || !next || compactAtlas==next || large==selected[2]->pushed[0].surface.handle)return false;
        const auto* p=selected[0]->shader.get();
        const auto* q=selected[1]->shader.get();
        const auto* t=selected[3]->shader.get();
        if(p->id==q->id || p->id==t->id || q->id==t->id)return false;
        uint64_t buffer=0;
        for(unsigned i=0;i<9;++i){
            const auto& r=*selected[i];
            if(r.layout->partial || r.layout->count!=4 || !r.shader->id || r.shader->blend!=1 ||
               r.shader->id!=(role[i]==0?p:role[i]==1?q:t)->id)return false;
            const auto& s=r.layout->slots[0];const auto& tex=r.pushed[0].surface;
            if(s.root!=2 || s.reg || s.binding || s.space || !tex.handle)return false;
            if(role[i]==2){
                if(tex.handle!=font || tex.width!=2048 || tex.height!=2048 || tex.format!=61)return false;
            }else{
                if(tex.height!=64 || tex.format!=28)return false;
                if(i<=2 && (tex.width!=640 || (i<=1 && tex.handle!=large)))return false;
                if((i==5 || i==6) && (tex.handle!=compactAtlas || (tex.width!=384 && tex.width!=416)))return false;
                if(i==7 && tex.width!=416 && tex.width!=480)return false;
            }
            for(unsigned j=0;j<r.summary->count;++j){
                const auto& cb=r.summary->constants[j];
                if(cb.reg || cb.space)continue;
                if(buffer && buffer!=cb.buffer)return false;
                buffer=cb.buffer;
            }
        }
    }
    if(mode==huddelta::Mode::gaugeText){
        if(!a->shader->id || a->shader->id!=selected[1]->shader->id || !selected[2]->shader->id ||
           a->shader->id==selected[2]->shader->id)return false;
        uint64_t buffer=0;
        for(unsigned i=0;i<3;++i){
            const auto& r=*selected[i];
            if(r.layout->partial || r.layout->count!=4)return false;
            const auto& slot=r.layout->slots[0];const auto& t=r.pushed[0].surface;
            if(slot.root!=2 || slot.reg || slot.binding || slot.space || !t.handle)return false;
            if(i<2){
                if(t.width!=2048 || t.height!=2048 || t.format!=61 || t.handle!=a->pushed[0].surface.handle)return false;
            }else if(t.width!=128 || t.height!=160 || t.format!=28)return false;
            for(unsigned j=0;j<r.summary->count;++j){
                const auto& cb=r.summary->constants[j];
                if(cb.reg || cb.space)continue;
                if(buffer && buffer!=cb.buffer)return false;
                buffer=cb.buffer;
            }
        }
    }
    if(mode==huddelta::Mode::distanceProbe){
        if(tail && (selected[3]->shader->id==a->shader->id ||
                    selected[3]->shader->id==selected[1]->shader->id))return false;
        if(!(distanceProfiles(*a,110) & distanceProfiles(*selected[1],111) &
             distanceProfiles(*selected[2],112)))return false;
        const auto& t=*selected[1];const auto& s=*t.shader;
        if(!s.id || !a->shader->id || a->shader->id!=selected[2]->shader->id ||
            a->shader->id==s.id || t.layout->partial || t.layout->count!=4)return false;
        const auto& slot=t.layout->slots[0];const auto& atlas=t.pushed[0].surface;
        if(slot.root!=2 || slot.reg || slot.binding || slot.space || !atlas.handle ||
           atlas.width!=2048 || atlas.height!=2048 || atlas.format!=61)return false;
        const auto& b=s.rt0;
        if(diagnosticCore){
            if(tail){
                const auto& probe=*selected[2];
                const auto& ps=*probe.shader;const auto& mix=ps.rt0;
                LOGI("AC TEST distance tail core=%u list=%u rank=112 ordinal=%u pso=%u enable=%d rgb=%d,%d,%d alpha=%d,%d,%d logic=%d atoc=%d endOrdinal=%u endPso=%u",
                     diagnosticCore,probe.list,probe.ordinal,ps.id,ps.blend,mix.rgbSrc,mix.rgbDst,mix.rgbOp,
                     mix.alphaSrc,mix.alphaDst,mix.alphaOp,mix.logic,mix.atoc,selected[3]->ordinal,selected[3]->shader->id);
            }
            const auto& p=a->shader->rt0;
            LOGI("AC TEST distance boundary core=%u list=%u rank=110 ordinal=%u pso=%u enable=%d rgb=%d,%d,%d alpha=%d,%d,%d logic=%d atoc=%d",
                diagnosticCore,a->list,a->ordinal,a->shader->id,a->shader->blend,p.rgbSrc,p.rgbDst,p.rgbOp,
                p.alphaSrc,p.alphaDst,p.alphaOp,p.logic,p.atoc);
        }
        if(diagnosticCore)
            LOGI("AC TEST distance probe core=%u list=%u rank=111 ordinal=%u pso=%u enable=%d rgb=%d,%d,%d alpha=%d,%d,%d logic=%d atoc=%d",
                diagnosticCore,t.list,t.ordinal,s.id,s.blend,b.rgbSrc,b.rgbDst,b.rgbOp,
                b.alphaSrc,b.alphaDst,b.alphaOp,b.logic,b.atoc);
    }
    if(diagnosticCore && mode==huddelta::Mode::group)for(unsigned i=0;i<3;++i){
        const auto& r=*selected[i];const auto& s=*r.shader;const auto& b=s.rt0;
        if(evidence){
            evidence->frame=diagnosticCore;evidence->list=r.list;evidence->qpc=stamp;
            evidence->draws[i]={r.ordinal,s.id,r.count,unsigned(s.output.colorMask),s.blend,
                {b.rgbSrc,b.rgbDst,b.rgbOp},{b.alphaSrc,b.alphaDst,b.alphaOp},b.logic,b.atoc};
        }
        LOGI("AC TEST layer blend core=%u list=%u ordinal=%u pso=%u enable=%d rgb=%d,%d,%d alpha=%d,%d,%d logic=%d atoc=%d",
             diagnosticCore,r.list,r.ordinal,s.id,s.blend,b.rgbSrc,b.rgbDst,b.rgbOp,
             b.alphaSrc,b.alphaDst,b.alphaOp,b.logic,b.atoc);
    }
    if(writes)*writes=n;
    return true;
}
// A private RT must be unbound before a copy. A pre-bind callback
// additionally requires proof the previous private black target is bound.
inline void onWhite(api::command_list* cl,Id black,Id white,Id original,unsigned n,int kind,
                    unsigned count,unsigned instances,unsigned first,int base,unsigned start,bool beforeWhite=false){
    if(beforeWhite && (!whiteProbe || (deltaMode!=huddelta::Mode::distanceProbe && deltaMode!=huddelta::Mode::gaugeText && deltaMode!=huddelta::Mode::gaugeBands)))return;
    if(!cl || !deltaEnabled || !deltaReady.load() || epoch.load()!=61 || !black || !white || !original || black==original ||
       black==white || white==original)return;
    const bool stages=gaugeStagesEnabled && deltaMode==huddelta::Mode::gaugeBands;
    if(kind!=(stages && huddelta::gaugeDirect(n)?0:1))return;
    const auto firstDraw=huddelta::firstRank(deltaMode);
    if(deltaMode==huddelta::Mode::gaugeBands){
        if(stages && gaugeJointEnabled){
            if(n<23 || n>33 || n==24 || n==25)return;
        }else if(stages?(n<23 || n>31):(n!=23 && n!=28 && n!=31))return;
    }else if(n<firstDraw || n>firstDraw+((deltaMode==huddelta::Mode::group || (distanceTailEnabled && deltaMode==huddelta::Mode::distanceProbe))?3u:2u))return;
    auto st=cl->get_private_data<State>();
    if(!st || st->epoch!=61 || st->dropped || st->rows.empty() || !st->ticket)return;
    auto& r=st->rows.back();
    if(r.ordinal!=st->ordinal || r.target.handle!=original || r.count!=count || r.instances!=instances ||
       r.first!=first || r.base!=base || r.firstInstance!=start || !selectedBoundary(r,n,deltaMode))return;
    unsigned rank=0;for(auto& x:st->rows)if(x.target.handle==original)++rank;
    if(rank!=n)return;
    unsigned matching=deltaMode==huddelta::Mode::distanceProbe && n<=112?distanceProfiles(r,n):~0u;
    for(unsigned back=1;back<=n-firstDraw;++back){
        if(st->rows.size()<=back)return;
        auto& a=st->rows[st->rows.size()-1-back];
        if(a.ordinal+back!=r.ordinal || a.depth!=r.depth || a.target.handle!=original ||
           !selectedBoundary(a,n-back,deltaMode))return;
        if(deltaMode==huddelta::Mode::distanceProbe && !(matching&=distanceProfiles(a,n-back)))return;
    }
    huddelta::Draw x{61,n,count,instances,st->ticket,original,kind==1,true,true,true,true,true,0,0,15};
    auto src=reinterpret_cast<ID3D12Resource*>(beforeWhite?white:black);
    auto list=reinterpret_cast<ID3D12GraphicsCommandList*>(cl->get_native());
    if(!list || !deltaDeviceCheck || !deltaDeviceCheck(list,src))return;
    delta.visit(list,src,x,beforeWhite);
}

inline void collect(const State& st){
    const unsigned list=++lists;
    dropped+=st.dropped;
    for(size_t k=0;k<st.rows.size();++k){
        auto& r=st.rows[(k+st.dropped)%st.rows.size()];
        if(frame.size()<MaxRows) frame.push_back(r);
        else{frame[overwritten++%MaxRows]=r;++dropped;}
        auto& out=frame[(overwritten+frame.size()-1)%MaxRows];out.list=list;
        // Resolve descriptor contents at queue submission. These are bound
        // SRVs, not proof that a particular pixel actually sampled them.
        if(out.layout) for(unsigned i=0;i<out.layout->count;++i)
            out.pushed[i]=out.reads[i].heap?cache.lookup(out.reads[i]):cache.valid(out.pushed[i]);
    }
}
inline void observeOtherQueue(unsigned current,const State& st) {
    if(!garageDischarge || current<0x80000000u || st.epoch!=current || !st.sparks.observed())return;
    std::lock_guard lock(guard);
    if(current!=epoch.load())return;
    auto w=garagedraw::active.load();
    if(w && w->epoch==current) w->other.add(st.sparks,0);
}
inline void submit(api::command_queue* q,api::command_list* c){
    const auto current=epoch.load();
    if(deltaEnabled){
        if(auto z=c->get_private_data<State>();z && (!current || z->epoch!=current || q->get_native()!=queueId.load() ||
                z->rows.empty()))
            delta.submission(z->ticket,reinterpret_cast<ID3D12CommandQueue*>(q->get_native()),0);
    }
    if(!current)return;
    const auto display=queueId.load(),native=q->get_native();
    if(native!=display){
        if(garageDischarge && current>=0x80000000u && display && native)
            if(auto st=c->get_private_data<State>())observeOtherQueue(current,*st);
        return;
    }
    auto st=c->get_private_data<State>();
    if(!st || st->epoch!=current) return;
    const bool empty=!st->dropped && st->rows.empty();
    if(empty && (current<0x80000000u || !st->sparks.observed())) return;
    unsigned number=0;
    {
        std::lock_guard lock(guard);
        if(current==epoch.load()){
            if(current>=0x80000000u){
                auto w=garagedraw::active.load();
                if(w && w->epoch==current) w->sparks.add(st->sparks,empty?0:lists+1);
            }
            if(empty) return; // No HUD list id is allocated for filtered-only lists.
            number=lists+1;
            try{collect(*st);}catch(...){++dropped;number=0;}
            if(prefixEpoch(current) && number && !st->dropped && st->rows.size()>=3){
                const auto* r=st->rows.data();
                if(r[0].ordinal==1 && r[1].ordinal==2 && r[2].ordinal==3 &&
                   r[0].target.handle==st->prefix.target && r[1].target.handle==st->prefix.target &&
                   r[2].target.handle==st->prefix.target && r[1].count==6 && r[2].count==30 &&
                   !std::strcmp(r[1].kind,"draw") && !std::strcmp(r[2].kind,"indexed"))
                    st->prefix.append(prefixSummary,number);
            }
        }
    }
    // Never nest the probe map lock and the delta retirement lock.
    if(deltaEnabled)delta.submission(st->ticket,reinterpret_cast<ID3D12CommandQueue*>(q->get_native()),number);
}

inline void writeEligibility(FILE* f,const Record& r){
    const auto& o=r.observed;
    auto shader=r.shader.get();
    auto legacy=[](const Declarations& d){
        return !std::strcmp(d.source,"sm4-5") || !std::strcmp(d.source,"sm51");
    };
    bool stages=shader && shader->xy && !shader->extraStages && legacy(shader->vertex) && legacy(shader->pixel);
    bool shape=(!std::strcmp(r.kind,"indexed") || !std::strcmp(r.kind,"draw")) &&
               r.views==1 && r.target.format==28 && r.topology==4 && r.instances==1 && !r.firstInstance;
    bool ranges=r.layout && r.layout->readOnlyRanges;
    bool ds=shader && shader->depthWrite==0 && shader->output.depthEnable==0 &&
        shader->output.opWrite()==0 && (shader->output.enable==0 ||
           (shader->output.enable==1 && r.depth && r.refs.front>=0 && r.refs.back>=0 &&
            !shader->output.front.fail && !shader->output.front.depthFail && !shader->output.front.pass &&
            !shader->output.back.fail && !shader->output.back.depthFail && !shader->output.back.pass));
    bool color=shader && shader->output.colorMask==15;
    bool clear=o.reset==1 && !o.invalid && !o.pass && !o.queries && !o.streams;
    std::fprintf(f,"\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t0\t",
        o.reset,o.invalid,o.pass,o.queries,o.streams,r.layout?int(ranges):-1,int(stages),int(ds),
        int(shape && color && clear && ranges && stages && ds));
    // These three facts cannot be obtained from bound pipeline state alone.
    std::fputs("predication-unknown|view-lifetime-unverified|rt-not-leased",f);
    if(!shape)std::fputs("|shape",f);
    if(!color)std::fputs("|color-mask",f);
    if(!ds)std::fputs("|depth-stencil",f);
    if(!ranges)std::fputs("|uav-or-unknown-layout",f);
    if(!stages)std::fputs("|shader-stages",f);
    if(o.reset!=1 || o.invalid)std::fputs("|event-history",f);
    if(o.pass)std::fputs("|render-pass",f);
    if(o.queries)std::fputs("|query",f);
    if(o.streams)std::fputs("|stream-output",f);
}
// Emit frame-local IDs only. The low 24 bits correlate the RTV to the
// existing [hud] census log; they are not used as identity.
inline void saveGarageVertices(const std::wstring& dir,unsigned sample,unsigned core,int64_t qpc,
                               uint64_t frequency,const std::vector<Record>& rows,
                               const garagedraw::Window& observation) noexcept {
    try{
        const auto file=dir+L"garage-vertex-"+std::to_wstring(core)+L".tsv";
        const auto part=file+L".partial",stop=dir+L"inspect.stop";
        if(GetFileAttributesW(stop.c_str())!=INVALID_FILE_ATTRIBUTES)return;
        std::unique_ptr<FILE,decltype(&fclose)> stream(_wfopen(part.c_str(),L"wbx"),fclose);
        if(!stream)return;
        FILE* f=stream.get();
        std::fprintf(f,"# garageVertex=%u\tcoreFrame=%u\tqpc=%lld\tfrequency=%llu\tpresent=%u\trows=%zu\n",
                     observation.image,core,(long long)qpc,(unsigned long long)frequency,sample,rows.size());
        std::fputs("list\tordinal\tfirst\tcount\tstride0\tinputStatus\tvbBytes\tvbBegin\tvbEnd"
                   "\tibBytes\tibBegin\tibEnd\tcbSample\toriginHypotheses\n",f);
        for(const auto& r:rows)
            observation.writeVertex(f,r.garageSlot,r.list,r.ordinal,r.first,r.count,r.vb[0].stride);
        const bool ok=!std::ferror(f);
        if(std::fclose(stream.release())!=0 || !ok ||
           GetFileAttributesW(stop.c_str())!=INVALID_FILE_ATTRIBUTES ||
           !MoveFileW(part.c_str(),file.c_str()))DeleteFileW(part.c_str());
    }catch(...){/* optional diagnostic must not interrupt the existing census */}
}
inline bool saveGaugeOrigins(const std::wstring& dir,unsigned core,int64_t qpc,bool matched,
                             const std::vector<Record>& rows) noexcept {
    try{
        if(!core || qpc<=0 || rows.empty() || rows.size()>MaxRows)return false;
        const auto file=dir+L"gauge-origins-"+std::to_wstring(core)+L".tsv";
        const auto part=file+L".partial",stopFile=dir+L"inspect.stop";
        if(GetFileAttributesW(stopFile.c_str())!=INVALID_FILE_ATTRIBUTES)return false;
        std::unique_ptr<FILE,decltype(&fclose)> out(_wfopen(part.c_str(),L"wbx"),fclose);
        if(!out)return false;
        auto f=out.get();
        std::fprintf(f,"# coreFrame=%u\tqpc=%lld\tmatched=%u\trows=%zu\n",core,(long long)qpc,unsigned(matched),rows.size());
        std::fputs("list\tordinal\tpso\tcount\tstride\tb0\trowByte\tx\ty\tsx\tsy\n",f);
        for(const auto& r:rows){
            if(!r.summary || r.summary->partial || !r.shader || !r.shader->id ||
               r.views!=1 || r.target.width!=1920 || r.target.height!=1080 || r.target.format!=28)continue;
            const auto& s=*r.summary;
            const hudgeo::Constant* b0=nullptr;
            for(unsigned j=0;j<s.count;++j){
                const auto& c=s.constants[j];
                if(c.reg || c.space)continue;
                if(b0){b0=nullptr;break;}
                b0=&c;
            }
            if(!b0 || b0->root || b0->mask || !b0->buffer || b0->bytes!=64 || std::strcmp(b0->status,"observed"))continue;
            for(unsigned i=0;i<s.geometry.originCount;++i){
                const auto& v=s.geometry.origins[i];
                const auto& h=b0->changes;
                std::fprintf(f,"%u\t%u\t%u\t%u\t%u\t%08x:%08x:%08x:%08x\t%u\t%.9g\t%.9g\t%.9g\t%.9g\n",
                    r.list,r.ordinal,r.shader->id,r.count,r.vb[0].stride,h[0],h[1],h[2],h[3],
                    v.offset,v.x,v.y,v.sx,v.sy);
            }
        }
        const bool ok=!std::ferror(f);
        if(std::fclose(out.release())==0 && ok &&
           GetFileAttributesW(stopFile.c_str())==INVALID_FILE_ATTRIBUTES && MoveFileW(part.c_str(),file.c_str()))return true;
        DeleteFileW(part.c_str());
    }catch(...){}
    return false;
}
inline bool save(const std::wstring& dir,unsigned sample,unsigned core,int64_t qpc,Id back,
                 bool matched,const std::vector<Record>& rows,unsigned skipped,bool eligibility=false,
                 uint64_t garageFrequency=0,const garagedraw::Window* motion=nullptr){
    if(motion && (!garageFrequency || eligibility || matched || skipped ||
        (motion->image!=2 && motion->image!=4 && motion->image!=5) || motion->epoch<0x80000000u))return false;
    auto prefix=motion?L"garage-motion-":garageFrequency?L"garage-hud-":
                eligibility?L"hud-eligibility-":L"hud-passes-";
    auto file=dir+prefix+std::to_wstring(core)+L".tsv";
    auto part=file+L".partial";
    std::unordered_map<Id,unsigned> ids;
    auto id=[&](Id k){
        if(!k) return 0u;
        return ids.try_emplace(k,unsigned(ids.size()+1)).first->second;
    };
    std::unique_ptr<FILE,decltype(&fclose)> stream(_wfopen(part.c_str(),L"wbx"),fclose);
    if(!stream) return false;
    auto f=stream.get();
    setvbuf(f,nullptr,_IOFBF,65536);
    if(motion)
        std::fprintf(f,"# garageMotion=%u\tcoreFrame=%u\tqpc=%lld\tfrequency=%llu\tpresent=%u\trows=%zu\tdropped=%u\tback=%u\n",
            motion->image,core,(long long)qpc,(unsigned long long)garageFrequency,sample,rows.size(),skipped,id(back));
    else if(garageFrequency)
        std::fprintf(f,"# garage=2\tcoreFrame=%u\tqpc=%lld\tfrequency=%llu\tpresent=%u\trows=%zu\tdropped=%u\tback=%u\n",
            core,(long long)qpc,(unsigned long long)garageFrequency,sample,rows.size(),skipped,id(back));
    else
        std::fprintf(f,"# coreFrame=%u\tqpc=%lld\tpresent=%u\tmatched=%u\trows=%zu\tdropped=%u\tback=%u\n",
            core,(long long)qpc,sample,unsigned(matched),rows.size(),skipped,id(back));
    std::fputs("list\tordinal\tkind\trt\trtTag\tw\th\tfmt\tback\trtCount\tdsv\tpso\tblend\tvs\tps\tinput\ttopology"
               "\tvb0\toff0\tstride0\tvb1\toff1\tstride1\tib\tibOffset\tindexSize\tcount\tinstances\tfirst\tbase\tfirstInstance"
               "\tsrc\tsrcOffsetOrSub\targStride\tsrcW\tsrcH\tsrcFmt\tslotLimit"
               "\tgeometry\tvbHeap\tvbCapacity\tibHeap\tibCapacity\tibBegin\tibEnd\tvbBegin\tvbEnd\tvertexMin\tvertexMax"
               "\txyCount\tminX\tminY\tmaxX\tmaxY\tcbLimit\tconstantChanges\tvsCB01\tpsCB01"
               "\tpsoDepthWrite\tpsoStencilMaskWrite\tboundPixelSRVs"
               "\tstencilEnable\tdepthEnable\tdepthFunc\trt0WriteMask"
               "\tfrontFunc\tfrontFail\tfrontDepthFail\tfrontPass\tfrontReadMask\tfrontWriteMask\tfrontRef"
               "\tbackFunc\tbackFail\tbackDepthFail\tbackPass\tbackReadMask\tbackWriteMask\tbackRef"
               "\tpsoStencilOpWrite\tpsoStencilCompareRead",f);
    if(eligibility)std::fputs("\tresetSeen\teventHistoryInvalid\tinRenderPass\topenQueries\tstreamOutputMask"
        "\treadOnlyRanges\tlegacyStages\treadOnlyDS\tobservedChecksPass\treplayAllowed\tblockers",f);
    if(motion)std::fputs("\tcbPrefix\tinputStatus\txyDigest\tattributeDigest\tbounds\tquadCount\tquadBounds",f);
    std::fputc('\n',f);
    for(auto& r:rows){
        auto& t=r.target;
        std::fprintf(f,"%u\t%u\t%s\t%u\t%llx\t%u\t%u\t%u\t%u\t%u\t%u\t",
            r.list,r.ordinal,r.kind,id(t.handle),t.handle&0xffffffull,t.width,t.height,t.format,
            unsigned(t.handle && t.handle==back),r.views,id(r.depth));
        if(auto s=r.shader.get()) std::fprintf(f,"%u\t%d\t%s\t%s\t%s\t",s->id,s->blend,s->vs.c_str(),s->ps.c_str(),s->inputs.c_str());
        else std::fputs("0\t-1\t\t\t\t",f);
        std::fprintf(f,"%u\t",r.topology);
        for(auto b:{r.vb[0],r.vb[1],r.ib}) std::fprintf(f,"%u\t%llu\t%u\t",id(b.id),b.offset,b.stride);
        std::fprintf(f,"%u\t%u\t%u\t%d\t%u\t%u\t%llu\t%u\t%u\t%u\t%u\t%d\t",
            r.count,r.instances,r.first,r.base,r.firstInstance,id(r.source.handle),r.sourceOffset,
            r.sourceStride,r.source.width,r.source.height,r.source.format,r.layout?int(r.layout->partial):-1);
        if(r.summary){
            const auto& s=*r.summary;
            const auto& g=s.geometry;
            std::fprintf(f,"%s\t%u\t%llu\t%u\t%llu\t%llu\t%llu\t%llu\t%llu\t",
                g.status,g.vb.heap,g.vb.capacity,g.ib.heap,g.ib.capacity,g.indices.begin,g.indices.end,
                g.vertices.begin,g.vertices.end);
            if(g.vertices.end) std::fprintf(f,"%u\t%u\t",g.low,g.high);
            else std::fputs("\t\t",f);
            std::fprintf(f,"%u\t",g.samples);
            if(g.samples) std::fprintf(f,"%.9g\t%.9g\t%.9g\t%.9g\t",g.left,g.top,g.right,g.bottom);
            else std::fputs("\t\t\t\t",f);
            std::fprintf(f,"%u\t",unsigned(s.partial));
            for(unsigned i=0;i<s.count;++i){
                const auto& cb=s.constants[i];
                std::fprintf(f,"%s%u:b%u.%u=%u@%llu:%s:%u:%x",i?";":"",cb.root,
                    cb.reg,cb.space,id(cb.buffer),cb.offset,cb.status,cb.bytes,cb.mask);
                for(unsigned j=0;j<(cb.bytes+15)/16;++j) std::fprintf(f,":%08x",cb.changes[j]);
            }
            std::fputc('\t',f);
        }else{
            if(r.limited) std::fputs("draw-limit",f);
            for(unsigned i=0;i<18;++i) std::fputc('\t',f);
        }
        if(auto s=r.shader.get();s && s->xy){
            for(const auto& d:{s->vertex,s->pixel})
                std::fprintf(f,"%s:%u:%u\t",d.source,d.bytes[0],d.bytes[1]);
            std::fprintf(f,"%d\t%d\t",s->depthWrite,s->stencilWrite);
        }else std::fputs("\t\t\t\t",f);
        if(r.layout) for(unsigned i=0;i<r.layout->count;++i){
            auto slot=r.layout->slots[i];auto& s=r.pushed[i].surface;
            std::fprintf(f,"%s%u.%u:t%u.%u=%u:%ux%u:%u",i?";":"",slot.root,slot.binding,
                slot.reg,slot.space,id(s.handle),s.width,s.height,s.format);
        }
        if(r.shader && r.shader->xy) r.shader->output.write(f,r.refs);
        else for(unsigned i=0;i<20;++i) std::fputc('\t',f);
        if(eligibility)writeEligibility(f,r);
        if(motion)motion->write(f,r.garageSlot);
        std::fputc('\n',f);
    }
    bool ok=!std::ferror(f);
    bool done=std::fclose(stream.release())==0 && ok &&
        GetFileAttributesW((dir+L"inspect.stop").c_str())==INVALID_FILE_ATTRIBUTES &&
        MoveFileW(part.c_str(),file.c_str());
    if(!done) DeleteFileW(part.c_str()); // Only our exclusively created staging file.
    if(done && motion)saveGarageVertices(dir,sample,core,qpc,garageFrequency,rows,*motion);
    if(done && gaugeOrigins && !skipped && !garageFrequency && !motion &&
       ((matched && !eligibility && sample==61) || (eligibility && !matched && sample>61))){
        const bool published=saveGaugeOrigins(dir,core,qpc,matched,rows);
        LOGI("AC TEST gauge origins core=%u qpc=%lld matched=%u saved=%u removed=0",
             core,(long long)qpc,unsigned(matched),unsigned(published));
    }
    return done;
}
inline unsigned matchedCore{},followCore{},matchedWrites{};
inline LockBlend matchedBlend{};
inline std::wstring matchedDir;
inline void stop(){
    garagedraw::active.store(nullptr);
    epoch=0;watching=false;observation::enabled=false;
}
inline unsigned nextSample(unsigned present,bool seeking){
    // One early reference, the last frame before auto-selection, and the
    // first expected dual HUD. Present numbers are local to DisplayProbe.
    return seeking && (present==3 || present==59 || present==60)?present+1:0;
}
inline void present(const std::wstring& dir,Id queue,Id back,unsigned w,unsigned h,
                    unsigned core,int64_t qpc,unsigned number,bool seeking,bool matched,bool keep,
                    bool pauseAfterLearning=false){
    if(!watching.load()) return;
    if(!keep || dir.empty() || !queue || !back || !core || qpc<=0){stop();return;}
    try{
        auto old=epoch.exchange(0);
        if(matchedCore){
            if(matchedDir!=dir || queue!=queueId.load() || width.load()!=w || height.load()!=h ||
               core<=matchedCore || core-matchedCore>300 || matched || seeking ||
               GetFileAttributesW((dir+L"inspect.stop").c_str())!=INVALID_FILE_ATTRIBUTES){stop();return;}
            auto attr=GetFileAttributesW((dir+L"display.ac6hud").c_str());
            if(!old){
                if(attr==INVALID_FILE_ATTRIBUTES)return;
                if(attr&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)){stop();return;}
                std::lock_guard lock(guard);
                frame.clear();frame.reserve(MaxRows);lists=dropped=overwritten=0;
                followCore=core+1;measured=0;mappedBytes=0;epoch=62;
                return;
            }
            if(old!=62 || core!=followCore || attr==INVALID_FILE_ATTRIBUTES ||
               (attr&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))){stop();return;}
        }
        if(old){
            if(GetFileAttributesW((dir+L"inspect.stop").c_str())!=INVALID_FILE_ATTRIBUTES){stop();return;}
            std::vector<Record> rows;
            unsigned skipped{};
            PrefixOrder::Evidence hint{};
            {
                std::lock_guard lock(guard);
                rows.swap(frame);skipped=dropped;dropped=lists=0;
                if(prefixEpoch(old)){hint=prefixSummary;prefixSummary={};}
                if(overwritten) std::rotate(rows.begin(),rows.begin()+overwritten%MaxRows,rows.end());
                overwritten=0;
            }
            auto reportPrefix=[&]{
                if(!prefixEpoch(old) || skipped)return;
                LOGI("AC TEST gauge prefix core=%u qpc=%lld matched=%u candidates=%u list=%u clearEvents=%u "
                     "full=%u transparent=%u sameView=%u beforeLastBind=%u afterLastBind=%u binds=%u "
                     "inPassOrUnknown=%u invalidOrUnknown=%u overflow=%u readback=0 removed=0",
                     core,(long long)qpc,unsigned(old==61),hint.candidates,hint.list,hint.clearCount,
                     hint.full,hint.zero,hint.sameView,hint.beforeBind,hint.afterBind,hint.binds,
                     hint.pass,hint.badHistory,hint.overflow);
            };
            if(old==62){
                bool saved=save(dir,61+core-matchedCore,core,qpc,back,false,rows,skipped,true);
                if(saved)reportPrefix();
                if(deltaEnabled)deltaValidated=saved && !skipped && deltaSaved && matchedWrites &&
                    validatedPair(rows,deltaMode,core,nullptr,0,nullptr,matchedWrites);
                LOGI("AC TEST HUD eligibility prior=%u core=%u rows=%zu dropped=%u saved=%d",
                     matchedCore,core,rows.size(),skipped,int(saved));
                stop();return;
            }
            if(old!=number || queue!=queueId.load() || width.load()!=w || height.load()!=h ||
               !save(dir,old,core,qpc,back,matched,rows,skipped)){
                LOGW("AC TEST HUD pass sample %u not published",old);
            }else{
                LOGI("AC TEST HUD passes core=%u present=%u matched=%u rows=%zu dropped=%u",
                     core,old,unsigned(matched),rows.size(),skipped);
                if(pauseAfterLearning && old==60 && seeking && !matched && !skipped && !rows.empty())
                    return; // Slot 61 will be armed on the seat's preceding Present.
                if(matched && old==61 && !skipped && !rows.empty()){
                    reportPrefix();
                    if(deltaEnabled)deltaSaved=validatedPair(rows,deltaMode,core,&matchedBlend,qpc,&matchedWrites);
                    matchedCore=core;matchedDir=dir;return;
                }
            }
        }
        if(pauseAfterLearning && number==60){stop();return;} // Lost learning sample.
        if(!seeking || number>=61){stop();return;}
        if(auto next=nextSample(number,seeking)){
            std::lock_guard lock(guard);
            frame.reserve(MaxRows);
            queueId=queue;width=w;height=h;measured=0;mappedBytes=0;epoch=next;
        }
    }catch(...){stop();LOGW("AC TEST HUD pass diagnostic disabled");}
}
inline void install(DeclaredSize reflected=nullptr){
    declaredSize=reflected;
    wchar_t statusFlag[4]{};
    gaugeOrigins=GetEnvironmentVariableW(L"AC6VR_HUD_GAUGE_STATUS",statusFlag,4)==1 && statusFlag[0]==L'1';
    prefixAudit=gaugeOrigins && GetEnvironmentVariableW(L"AC6VR_HUD_GAUGE_PREFIX_AUDIT",statusFlag,4)==1 && statusFlag[0]==L'1';
    prefixSummary={};
    using namespace reshade;
    watching=true;
    matchedCore=followCore=matchedWrites=0;matchedDir.clear();matchedBlend={};
    observation::install();
    register_event<addon_event::init_resource_view>(initView);
    register_event<addon_event::destroy_resource_view>(endView);
    register_event<addon_event::destroy_resource>(endResource);
    register_event<addon_event::update_descriptor_tables>(update);
    register_event<addon_event::copy_descriptor_tables>(copies);
    register_event<addon_event::init_pipeline_layout>(layoutInit);
    register_event<addon_event::destroy_pipeline_layout>(layoutEnd);
    register_event<addon_event::init_pipeline>(pipelineInit);
    register_event<addon_event::destroy_pipeline>(pipelineEnd);
    register_event<addon_event::init_command_list>(init);
    register_event<addon_event::destroy_command_list>(release);
    register_event<addon_event::reset_command_list>(reset);
    register_event<addon_event::bind_pipeline>(pipeline);
    register_event<addon_event::bind_pipeline_states>(dynamic);
    register_event<addon_event::execute_secondary_command_list>(secondary);
    register_event<addon_event::bind_descriptor_tables>(tables);
    register_event<addon_event::push_descriptors>(push);
    register_event<addon_event::push_constants>(constants);
    register_event<addon_event::bind_vertex_buffers>(vertices);
    register_event<addon_event::bind_index_buffer>(indices);
    register_event<addon_event::bind_render_targets_and_depth_stencil>(targets);
    if(prefixAudit)register_event<addon_event::clear_render_target_view>(prefixClear);
    register_event<addon_event::begin_render_pass>(begin);
    register_event<addon_event::end_render_pass>(end);
    register_event<addon_event::draw>(draw);
    register_event<addon_event::draw_indexed>(indexed);
    register_event<addon_event::draw_or_dispatch_indirect>(indirect);
    register_event<addon_event::copy_resource>(whole);
    register_event<addon_event::copy_buffer_to_texture>(upload);
    register_event<addon_event::copy_texture_region>(texture);
    register_event<addon_event::resolve_texture_region>(resolve);
    register_event<addon_event::execute_command_list>(submit);
}
} // namespace ac6::passes::hudtrace
