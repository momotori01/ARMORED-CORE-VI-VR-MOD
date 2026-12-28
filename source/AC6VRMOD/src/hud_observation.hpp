#pragma once
#include <reshade.hpp>
#include <array>
#include <atomic>
#include <type_traits>
// Passive AC TEST OPERATION telemetry only. No new GPU commands or HUD redirects.
namespace ac6::passes::hudtrace::observation {
namespace api=reshade::api;
using Id=uint64_t;
inline std::atomic<bool> enabled{};
// Strict allow-list only for a verified conventional SM4/5 graphics pipeline.
// No inference about direct heap indexing in DXIL or about other PSO stages.
inline bool rangesReadOnly(unsigned n,const api::pipeline_layout_param* params){
    using P=api::pipeline_layout_param_type;
    using D=api::descriptor_type;
    auto safe=[](const auto& r){
        if(!r.count || r.count==UINT32_MAX)return false;
        return r.type==D::constant_buffer || r.type==D::sampler ||
               r.type==D::shader_resource_view || r.type==D::buffer_shader_resource_view;
    };
    auto table=[&](const auto& t){
        if(!t.count || t.count>256 || !t.ranges)return false;
        for(unsigned j=0;j<t.count;++j)if(!safe(t.ranges[j]))return false;
        return true;
    };
    if(!n || !params || n>64)return false;
    for(unsigned i=0;i<n;++i){
        const auto& p=params[i];
        switch(p.type){
        case P::push_constants:if(!p.push_constants.count)return false;break;
        case P::push_descriptors:if(!safe(p.push_descriptors))return false;break;
        case P::descriptor_table:case P::push_descriptors_with_ranges:
            if(!table(p.descriptor_table))return false;break;
        case P::descriptor_table_with_flags:case P::push_descriptors_with_ranges_and_flags:
            if(!table(p.descriptor_table_with_flags))return false;break;
        default:return false;
        }
    }
    return true;
}
struct Query { Id heap{};api::query_type type{};unsigned index{};bool operator==(const Query&)const=default; };
struct Events {
    bool fromReset{},bad{},inPass{};
    unsigned outputs{},active{};
    std::array<Query,12> queries{};
    void reset(){*this={};fromReset=true;}
    void beginPass(){if(inPass)bad=true;inPass=true;}
    void endPass(){if(!inPass)bad=true;inPass=false;}
    void bundle(){bad=true;}
    bool allowed()const{return fromReset && !bad && !inPass && !active && !outputs;}
    void query(bool begin,Query item){
        if(item.type==api::query_type::timestamp && !begin)return;
        if(!item.heap || item.type==api::query_type::timestamp || unsigned(item.type)>7){bad=true;return;}
        unsigned i=0;
        while(i<active && !(queries[i]==item))++i;
        if(begin){
            if(i!=active || active==queries.size()){bad=true;return;}
            queries[active++]=item;
        }else if(i==active)bad=true;
        else queries[i]=queries[--active];
    }
    void streams(unsigned first,unsigned count,const api::resource* resources,const api::resource* counters){
        if(first>=4 || count>4-first || !count || !resources){bad=true;return;}
        for(unsigned i=0;i<count;++i){
            auto bit=1u<<(first+i);
            if(resources[i].handle || (counters && counters[i].handle))outputs|=bit;
            else outputs&=~bit;
        }
    }
};
struct __declspec(uuid("856844F0-E52A-48B1-B737-E96C9F47F43E")) ListEvents:Events {};
inline ListEvents* get(api::command_list* c){return enabled.load(std::memory_order_relaxed) && c?c->get_private_data<ListEvents>():nullptr;}
inline void create(api::command_list* c){
    if(enabled.load() && c->get_device()->get_api()==api::device_api::d3d12)try{c->create_private_data<ListEvents>();}catch(...){}
}
inline void destroy(api::command_list* c){if(c->get_device()->get_api()==api::device_api::d3d12 && c->get_private_data<ListEvents>())c->destroy_private_data<ListEvents>();}
inline void resetList(api::command_list* c){if(auto p=get(c))p->reset();}
inline void bundle(api::command_list* c,api::command_list*){if(auto p=get(c))p->bundle();}
inline bool startPass(api::command_list* c,uint32_t,const api::render_pass_render_target_desc*,
                      const api::render_pass_depth_stencil_desc*,api::render_pass_flags){
    if(auto p=get(c))p->beginPass();
    return false;
}
inline bool finishPass(api::command_list* c){if(auto p=get(c))p->endPass();return false;}
inline bool beginQuery(api::command_list* c,api::query_heap heap,api::query_type type,uint32_t index){
    if(auto p=get(c))p->query(true,{heap.handle,type,index});
    return false;
}
inline bool endQuery(api::command_list* c,api::query_heap heap,api::query_type type,uint32_t index){
    if(auto p=get(c))p->query(false,{heap.handle,type,index});
    return false;
}
inline void outputStreams(api::command_list* c,uint32_t first,uint32_t n,const api::resource* buffers,
        const uint64_t*,const uint64_t*,const api::resource* counters,const uint64_t*){
    if(auto p=get(c))p->streams(first,n,buffers,counters);
}
template<reshade::addon_event E> using Handler=typename reshade::addon_event_traits<E>::decl;
using Event=reshade::addon_event;
static_assert(std::is_same_v<Handler<Event::init_command_list>,decltype(&create)>);
static_assert(std::is_same_v<Handler<Event::destroy_command_list>,decltype(&destroy)>);
static_assert(std::is_same_v<Handler<Event::reset_command_list>,decltype(&resetList)>);
static_assert(std::is_same_v<Handler<Event::execute_secondary_command_list>,decltype(&bundle)>);
static_assert(std::is_same_v<Handler<Event::begin_render_pass>,decltype(&startPass)>);
static_assert(std::is_same_v<Handler<Event::end_render_pass>,decltype(&finishPass)>);
static_assert(std::is_same_v<Handler<Event::begin_query>,decltype(&beginQuery)>);
static_assert(std::is_same_v<Handler<Event::end_query>,decltype(&endQuery)>);
static_assert(std::is_same_v<Handler<Event::bind_stream_output_buffers>,decltype(&outputStreams)>);
struct Snapshot {
    int8_t reset=-1,invalid=-1,pass=-1,queries=-1,streams=-1;
    void capture(const Events* p){
        if(!p)return;
        reset=p->fromReset;invalid=p->bad;pass=p->inPass;
        queries=int8_t(p->active);streams=int8_t(p->outputs);
    }
};
inline void install(){
    using reshade::register_event;
    enabled=true;
    register_event<Event::init_command_list>(create);register_event<Event::destroy_command_list>(destroy);
    register_event<Event::reset_command_list>(resetList);register_event<Event::execute_secondary_command_list>(bundle);
    register_event<Event::begin_render_pass>(startPass);register_event<Event::end_render_pass>(finishPass);
    register_event<Event::begin_query>(beginQuery);register_event<Event::end_query>(endQuery);
    register_event<Event::bind_stream_output_buffers>(outputStreams);
}
} // namespace ac6::passes::hudtrace::observation
