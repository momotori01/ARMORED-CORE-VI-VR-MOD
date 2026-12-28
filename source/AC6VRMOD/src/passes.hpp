#pragma once
#include "shader_probe.hpp"
#include <reshade.hpp>
#include "log.h"
#include <atomic>
#include <array>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>

// Opt-in --passes only. Observe direct/indexed graphics draws on D3D12.
// Record while the game builds each list. Report only lists sent to the
// presentation queue, in submission order. Never change a bind or a draw.
namespace ac6::passes {
namespace api=reshade::api;
struct Draw {
    std::string label;
    uint64_t target{};
    uint32_t w{},h{},count{};
};
struct __declspec(uuid("76E7634D-B41F-4794-B84D-2C5D961CD506")) State {
    unsigned epoch{};
    Draw bound;
    std::array<Draw,64> draws;
    unsigned size{};
    bool overflow{};
};
inline std::mutex guard;
inline std::unordered_map<uint64_t,std::string> names;
inline std::atomic<unsigned> capture{};
inline std::atomic<uint64_t> queueId{};
inline unsigned serial=0;
inline void label(api::pipeline p,std::string_view s){
    if(!p.handle || !isMeasured(s)) return;
    std::lock_guard lock(guard);
    names[p.handle]=s;
}
inline void destroy(api::device* device,api::pipeline p){
    if(device->get_api()!=api::device_api::d3d12) return;
    std::lock_guard lock(guard);
    names.erase(p.handle);
}
inline void frame(uint64_t queue,unsigned number){
    queueId=queue;
    unsigned epoch=number%300<4 ? number/300+1 : 0;
    capture.store(epoch,std::memory_order_relaxed);
}
inline State* state(api::command_list* cmd){
    unsigned epoch=capture.load(std::memory_order_relaxed);
    if(!epoch || cmd->get_device()->get_api()!=api::device_api::d3d12) return nullptr;
    auto p=cmd->get_private_data<State>();
    if(!p) return nullptr;
    if(p->epoch!=epoch){
        p->epoch=epoch;
        p->bound={};
        p->size=0;
        p->overflow=false;
    }
    return p;
}
inline void init(api::command_list* c){
    if(c->get_device()->get_api()==api::device_api::d3d12) c->create_private_data<State>();
}
inline void release(api::command_list* c){
    if(c->get_device()->get_api()==api::device_api::d3d12 && c->get_private_data<State>()) c->destroy_private_data<State>();
}
inline void reset(api::command_list* c){
    if(c->get_device()->get_api()!=api::device_api::d3d12) return;
    if(auto p=c->get_private_data<State>()) p->epoch=0;
}
inline void pipeline(api::command_list* c,api::pipeline_stage stages,api::pipeline p){
    auto st=state(c);
    if(!st || !(uint32_t(stages)&uint32_t(api::pipeline_stage::pixel_shader))) return;
    std::lock_guard lock(guard);
    auto it=names.find(p.handle);
    st->bound.label=it==names.end()?std::string():it->second;
}
inline void targets(api::command_list* c,uint32_t n,const api::resource_view* views,api::resource_view){
    auto st=state(c);
    if(!st) return;
    auto& b=st->bound;
    b.target=b.w=b.h=0;
    if(!n || !views || !views->handle) return;
    auto dev=c->get_device();
    auto resource=dev->get_resource_from_view(*views);
    if(!resource.handle) return;
    auto desc=dev->get_resource_desc(resource);
    if(desc.type!=api::resource_type::texture_2d) return;
    b.target=resource.handle;
    b.w=desc.texture.width;
    b.h=desc.texture.height;
}
inline bool begin(api::command_list* c,uint32_t n,const api::render_pass_render_target_desc* views,
                  const api::render_pass_depth_stencil_desc*,api::render_pass_flags){
    targets(c,n,views && n?&views->view:nullptr,{});
    return false;
}
inline bool end(api::command_list* c){
    targets(c,0,nullptr,{});
    return false;
}
inline bool draw(api::command_list* c,uint32_t,uint32_t,uint32_t,uint32_t){
    auto p=state(c);
    if(!p || p->bound.label.empty()) return false;
    if(p->size){
        Draw& last=p->draws[p->size-1];
        if(last.label==p->bound.label && last.target==p->bound.target){
            ++last.count;
            return false;
        }
    }
    if(p->size<p->draws.size()){
        auto& out=p->draws[p->size++];
        out=p->bound;out.count=1;
    } else p->overflow=true;
    return false;
}
inline bool indexed(api::command_list* c,uint32_t,uint32_t,uint32_t,int32_t,uint32_t){
    return draw(c,0,0,0,0);
}
inline void submit(api::command_queue* q,api::command_list* c){
    if(!capture.load() || q->get_native()!=queueId.load()) return;
    auto st=c->get_private_data<State>();
    if(!st || st->epoch!=capture.load() || !st->size) return;
    std::lock_guard lock(guard);
    unsigned id=++serial;
    for(unsigned i=0;i<st->size;++i){
        auto& d=st->draws[i];
        LOGI("pass sample=%u list=%u target=%llx %ux%u draws=%u %s",
             st->epoch,id,d.target,d.w,d.h,d.count,d.label.c_str());
    }
    if(st->overflow) LOGW("pass list=%u truncated",id);
}
inline void install(){
    using namespace reshade;
    register_event<addon_event::destroy_pipeline>(destroy);
    register_event<addon_event::init_command_list>(init);
    register_event<addon_event::destroy_command_list>(release);
    register_event<addon_event::reset_command_list>(reset);
    register_event<addon_event::bind_pipeline>(pipeline);
    register_event<addon_event::bind_render_targets_and_depth_stencil>(targets);
    register_event<addon_event::begin_render_pass>(begin);
    register_event<addon_event::end_render_pass>(end);
    register_event<addon_event::draw>(draw);
    register_event<addon_event::draw_indexed>(indexed);
    register_event<addon_event::execute_command_list>(submit);
}
} // namespace ac6::passes
