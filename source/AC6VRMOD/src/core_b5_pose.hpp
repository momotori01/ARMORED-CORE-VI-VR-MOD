#pragma once
#include "core_world_pose.hpp"
#include "core_descriptor_tables.hpp"
#include "core_t25_selection.hpp"
#include "core_bounds.hpp"

// Diagnostic transform slots only. No skeleton naming, pose publication,
// ownership inference or assumed local/world composition.
namespace ac6::corebones {
namespace api=reshade::api;
using Lanes=std::array<uint64_t,4>;
struct Source {
    unsigned model{};
    uint64_t ticket{};
    Lanes lanes{};
};
// Use only indices referenced by this first draw. These byte offsets are
// provisional until the actual PSO input layout has also been verified.
inline Lanes referenced(const unsigned char* bytes,size_t length,corebounds::Layout l){
    Lanes result{};
    if(!bytes || length<l.next || l.next<=l.vb || l.indices>l.vb/2) return {};
    unsigned vertices=(l.next-l.vb)/44;
    for(unsigned i=0;i<l.indices;++i){
        uint16_t v;
        std::memcpy(&v,bytes+i*2,2);
        if(v>=vertices) return {};
        auto p=bytes+l.vb+44*v;
        unsigned sum=0;
        for(unsigned k=0;k<4;++k) if(p[24+k]){
            sum+=p[24+k];
            if(p[20+k]>=64) return {};
            result[k]|=1ull<<p[20+k];
        }
        if(sum<251 || sum>259) return {};
    }
    return result;
}
constexpr unsigned wanted[]={4,8,11,13};
struct Transform {
    const char* state="not-read";
    unsigned index{};
    Camera pose{};
    Vec delta{};
    float degrees{};
};
struct Survey {
    const char* reason="not-sampled";
    unsigned serial{},direct{},rows{},lanes{},matches{};
    uint64_t ticket{},bytes{};
    unsigned base{};
    int baseByte=-1;
    bool scalar{},uniform=true;
    unsigned t25Heap{},t25At=UINT32_MAX;
    coretables::Selection t25;
    std::array<Transform,4> slots{};
    std::optional<Camera> world;
};
struct IndexWord {
    coretables::View view{};
    const char* missing="missing-t25-view";
    unsigned at=UINT32_MAX,value{};
    template<class Read> const char* fetch(unsigned offset,unsigned& out,Read read){
        const auto& r=view.range;
        if(view.raw && view.nullRaw && !r.buffer.handle){
            if(view.life.expired()) return "expired-t25";
            if(offset%4) return "outside-t25";
            if(at!=UINT32_MAX && at!=offset) return "multiple-t25-addresses";
            at=offset;value=out=0;
            return nullptr;
        }
        if(!r.buffer.handle || !view.raw) return missing;
        if(view.life.expired()) return "expired-t25";
        if(view.heap!=unsigned(api::memory_heap::upload)) return "t25-not-upload";
        if(r.offset%4 || r.offset>view.capacity || r.size>view.capacity-r.offset ||
           offset%4 || offset>r.size || r.size-offset<4) return "outside-t25";
        if(at!=UINT32_MAX && at!=offset) return "multiple-t25-addresses";
        if(at==UINT32_MAX){
            if(!read(r.offset+offset,value) || view.life.expired()) return "t25-map-failed";
            at=offset;
        }
        out=value;return nullptr;
    }
};
inline const char* verify(const corevs::Info& shader,const Source& source,unsigned model,
                          uint64_t mask,const coretables::View& view,Survey& s,
                          const coreworld::SkinOffsets* offsets=nullptr){
    s.ticket=source.ticket;s.serial=shader.b5Serial;s.bytes=view.range.size;
    const auto& b=shader.usage;
    s.direct=b.direct;s.rows=b.rows;s.lanes=b.lanes;
    if(auto issue=corevs::skipB5(shader)) return issue;
    if(!shader.b5Serial) return b.state;
    if(b.address){
        if(!offsets || !offsets->valid || offsets->instance<0 || offsets->instance>1 ||
           shader.offsetMask!=15 || shader.signature.raw==UINT32_MAX ||
           shader.signature.world==UINT32_MAX || b.address->loads!=b.loads || b.trace.fieldBits!=1)
            return "missing-selector-input";
        s.scalar=true;s.lanes=b.address->laneMask;
    }else if(std::string_view(b.state)!="observed") return b.state;
    else if(!b.loads || b.uncertain) return "unproved-index";
    else if(b.loads!=b.direct){
        const auto& p=b.proof;
        if(p.conflict) return "mixed-bases";
        if(p.count!=b.loads || !p.lanes){
            if(b.trace.address&corevs::b5::IndexBuffer) return "unproved-t25-selector";
            if(b.trace.fieldBits&32) return "unproved-b4-row";
            return "unproved-index";
        }
        if(!offsets || !offsets->valid || shader.offsetMask!=15) return "missing-b4-fields";
        if(offsets->instance!=0) return "nonzero-b10";
        // This proof holds for a single, zero-based instance only. The
        // address calculation uses the measured component, never a nearby
        // row, the full CBV extent or a guessed palette length.
        if(p.base.field>=4 || p.base.shift>=32 || shader.signature.world==corevs::b5::absent ||
           b.trace.fieldBits!=(1u<<p.base.field)) return "unproved-b4-field";
        s.baseByte=64+int(p.base.field)*4;
        auto word=offsets->fields[p.base.field];
        if(word==UINT32_MAX || word==0xff7fffff || word==0x3f800000) return "sentinel-b4";
        s.base=(word>>p.base.shift)&p.base.mask;
        s.rows=p.rows;s.lanes=p.lanes;
    }
    if(!s.lanes) return "unproved-index";
    for(unsigned i=0;i<4 && !s.scalar;++i) if(((s.rows>>(3*i))&7)!=((s.lanes&(1u<<i))?7u:0u))
        return "incomplete-triplet";
    if(!shader.weightLayout) return "input-layout";
    if(!source.ticket || !model || source.model!=model) return "missing-weight-upload";
    if(!mask) return "no-positive-mask";
    uint64_t ids=0;
    for(unsigned k=0;k<4;++k){
        if(source.lanes[k]&~mask) return "mask-mismatch";
        if(s.lanes&(1u<<k)) ids|=source.lanes[k];
    }
    for(unsigned i=0;i<4;++i) if(ids&(1ull<<wanted[i])) s.matches|=1u<<i;
    if(!s.matches) return "no-referenced-slot";
    auto& r=view.range;
    if(!r.buffer.handle || view.life.expired()) return "expired-view";
    if(view.heap!=unsigned(api::memory_heap::upload)) return "not-upload";
    if(!r.size || r.size>65536 || r.size%256 || r.offset%256 ||
       r.offset>view.capacity || r.size>view.capacity-r.offset) return "invalid-cbv";
    // Prove every positive referenced lane fits this actual descriptor.
    // The reflected [2] alone cannot authorize dynamic addresses.
    auto capacity=r.size/48;
    if(!s.scalar && (s.base>=capacity || (capacity-s.base<64 && (ids>>(capacity-s.base))))) return "outside-cbv";
    return nullptr;
}
struct NoWord {const char* operator()(unsigned,unsigned&){return "missing-t25-view";}};
template<class Reader,class Word=NoWord>
inline void measure(Survey& s,const corevs::Info& shader,const Source& source,unsigned model,
                    uint64_t mask,const coretables::View& view,const std::optional<Camera>& world,
                    Reader read,const coreworld::SkinOffsets* offsets=nullptr,Word word={}){
    s={};
    if(auto issue=verify(shader,source,model,mask,view,s,offsets)){s.reason=issue;return;}
    if(!world || !world->usable()){s.reason="missing-b4";return;}
    bool first=true;
    for(unsigned i=0;i<4;++i) if(s.matches&(1u<<i)){
        auto& index=s.slots[i].index;
        if(!s.scalar){index=s.base+wanted[i];continue;}
        unsigned lanes=0,byte=UINT32_MAX;
        for(unsigned k=0;k<4;++k) if(source.lanes[k]&(1ull<<wanted[i])) lanes|=1u<<k;
        auto why=shader.usage.address->evaluate(wanted[i],lanes,unsigned(offsets->instance),
                                               offsets->fields,word,index,byte);
        if(why){s.reason=why;return;}
        if(index>=view.range.size/sizeof(coreworld::Packed)){s.reason="outside-cbv";return;}
        if(byte!=64){s.reason="unexpected-b4-byte";return;}
        s.baseByte=int(byte);
        if(first && index>=wanted[i]) s.base=index-wanted[i];
        if(index<wanted[i] || index-wanted[i]!=s.base) s.uniform=false;
        first=false;
        for(unsigned k=0;k<4;++k) if(lanes&(1u<<k)) s.rows|=7u<<(3*k);
    }
    s.world=world;
    unsigned valid=0;
    for(unsigned i=0;i<4;++i){
        auto& slot=s.slots[i];
        if(!(s.matches&(1u<<i))){slot.state="no-positive-index";continue;}
        coreworld::Objects value{};
        auto offset=uint64_t(slot.index)*sizeof(coreworld::Packed);
        if(view.life.expired() || !read(view.range.offset+offset,value[0]) || view.life.expired()){
            s.world.reset();s.slots={};s.reason="map-or-lifetime";return;
        }
        coreworld::ObjectResult result{};
        auto pose=coreworld::decodeObjects(value,result);
        if(!pose){slot.state=result==coreworld::ObjectResult::zero?"zero":"nonrigid";continue;}
        slot.state="rigid";slot.pose=*pose;
        slot.delta=minus(pose->position,world->position);
        float trace=dot(pose->right,world->right)+dot(pose->up,world->up)+dot(pose->forward,world->forward);
        slot.degrees=std::acos(std::clamp((trace-1)*.5f,-1.f,1.f))*57.2957795f;
        ++valid;
    }
    s.reason=valid?"diagnostic":"no-rigid-slots";
}
template<class Snapshot,size_t N,class Resources>
inline void sample(Survey& out,api::device* device,const Snapshot& s,
                   const std::array<api::buffer_range,N>& ranges,
                   const std::array<api::descriptor_table,N>& tables,
                   const Source& source,uint64_t positive,const std::optional<Camera>& world,
                   const coreworld::SkinOffsets& offsets,const Resources& resources){
    if(!device || s.incomplete || !s.shader){out.reason="incomplete-binding";return;}
    size_t index=N;
    for(size_t i=0;i<N;++i) if((s.active&(1ull<<i)) && s.slots[i].reg==5 && !s.slots[i].space){
        if(index!=N){out.reason="multiple-b5";return;}
        index=i;
    }
    if(index==N || !s.slots[index].table || s.slots[index].root>=N){out.reason="missing-b5-table";return;}
    auto& slot=s.slots[index];
    auto table=tables[slot.root];
    auto view=coretables::lookup(device,table,slot.binding);
    auto current=[&](const coretables::View& v){
        return !v.life.expired() && v.range.buffer.handle==ranges[index].buffer.handle &&
               v.range.offset==ranges[index].offset && v.range.size==ranges[index].size &&
               v.capacity==slot.capacity && v.heap==slot.heap;
    };
    if(!current(view)){out.reason="changed-view";return;}
    auto read=[&](uint64_t at,coreworld::Packed& value){
        void* ptr=nullptr;
        if(!device->map_buffer_region(view.range.buffer,at,sizeof(value),api::map_access::read_only,&ptr)) return false;
        if(ptr) std::memcpy(value.data(),ptr,sizeof(value));
        device->unmap_buffer_region(view.range.buffer);
        return ptr!=nullptr;
    };
    IndexWord raw;
    coretables::Selection selected;
    if(s.shader->usage.address){
        raw.view=coretables::resolve(device,resources,tables,selected);
        if(!raw.view.raw) raw.missing=selected.path;
    }
    auto readWord=[&](unsigned at,unsigned& result){
        // Record the requested relative byte even when the SRV is unavailable.
        // It cannot authorize a read or satisfy the actual selector.
        if(selected.target.requested==UINT32_MAX) selected.target.requested=at;
        else if(selected.target.requested!=at) selected.target.raw=false;
        return raw.fetch(at,result,[&](uint64_t offset,unsigned& value){
            void* ptr=nullptr;
            if(!device->map_buffer_region(raw.view.range.buffer,offset,4,api::map_access::read_only,&ptr)) return false;
            if(ptr) std::memcpy(&value,ptr,4);
            device->unmap_buffer_region(raw.view.range.buffer);
            return ptr!=nullptr;
        });
    };
    measure(out,*s.shader,source,s.model,positive,view,world,read,&offsets,readWord);
    out.t25=selected;
    if(out.scalar){
        out.t25Heap=raw.view.heap;out.t25At=raw.at;
        if(out.world){
            coretables::Selection check;
            auto again=coretables::resolve(device,resources,tables,check);
            if(raw.at==UINT32_MAX || !coretables::sameView(raw.view,again)){
                out={};out.t25=selected;out.reason="changed-t25";return;
            }
        }
    }
    if(out.world && (view.life.expired() || !current(coretables::lookup(device,table,slot.binding)))){
        out={};out.reason="changed-view";
    }
}
} // namespace ac6::corebones
