#pragma once
#include "core_world_pose.hpp"
#include "core_descriptor_tables.hpp"
#include "core_b5_pose.hpp"
#include "core_b5_compare.hpp"
#include "rig_anchor.hpp"

// Sparse AC TEST diagnostic only. No skinning hypothesis enters Candidate.
// Copy six named, declared transforms only. Never scan buffers or map GPU heaps.
namespace ac6::coreskin {
namespace api=reshade::api;
struct Audit {
    corebones::Survey boneSurvey;
    std::shared_ptr<const corecompare::Result> branches;
    unsigned frame{};
    unsigned model{},probe{},cacheViews{},cacheWrites{},resources{},mask{},reg{},space{},heap{},stride{};
    uint64_t elements{};
    coreworld::SkinOffsets offsets;
    rig::Palette palette{};
    const char* reason="not-sampled";
    const char* cm="unused";
    const char* cc="unused";
    bool sameObject{};
    struct Pose {
        std::array<Vec,6> points{}; // eye, spine, neck, head, left, right in world
        Vec right{},up{},forward{}; // world-space Spine1 basis
    };
    std::optional<Pose> candidate;
};
struct Range {unsigned root,binding,reg,space,count;};
struct Resources {
    std::array<Range,32> ranges{};
    unsigned used{};
    bool partial{};
    void add(unsigned root,unsigned binding,unsigned reg,unsigned space,unsigned count){
        if(!count || count>65536 || used==ranges.size() ||
           binding>UINT32_MAX-count || reg>UINT32_MAX-count){partial=true;return;}
        ranges[used++]={root,binding,reg,space,count};
    }
    template<size_t N>
    coretables::View find(api::device* device,const std::array<api::descriptor_table,N>& tables,
                          unsigned reg,unsigned space,const char*& why) const {
        why="no-srv-table";
        const Range* match=nullptr;
        for(unsigned i=0;i<used;++i){
            const auto& r=ranges[i];
            if(space!=r.space || reg<r.reg || reg-r.reg>=r.count) continue;
            if(match){why="multi-srv-table";return {};}
            match=&r;
        }
        if(!match) return {};
        if(match->root>=N || !tables[match->root].handle){why="unbound-table";return {};}
        why="missing-structured-descriptor";
        return coretables::structured(device,tables[match->root],match->binding+(reg-match->reg));
    }
};
inline bool matrixName(std::string_view name){
    char lower[97]{};
    if(name.empty() || name.size()>96) return false;
    for(size_t i=0;i<name.size();++i){
        char c=name[i];lower[i]=c>='A' && c<='Z'?char(c+32):c;
    }
    auto has=[&](const char* part){return std::string_view(lower).find(part)!=std::string_view::npos;};
    return !has("prev") && !has("history") && !has("inverse") && !has("camera") &&
           (has("bone") || has("skin") || has("matrix") || has("matrices"));
}
inline bool same(const Camera& a,const Camera& b){
    auto eq=[](Vec x,Vec y){return x.x==y.x && x.y==y.y && x.z==y.z;};
    return eq(a.position,b.position) && eq(a.right,b.right) && eq(a.up,b.up) && eq(a.forward,b.forward);
}
inline Vec rotate(const Camera& m,Vec p){return m.fromXR({p.x,p.y,-p.z});}
inline Vec transform(const Camera& m,Vec p){return plus(m.position,rotate(m,p));}

// Test the explicit current offset in SRV elements and the observed palette
// order. This is a testable hypothesis, not proof of shader indexing semantics.
// Each packed affine matrix occupies 48 bytes, or three adjacent float4 rows.
template<class Read>
inline const char* attempt(unsigned start,const coretables::View& view,const rig::Palette& palette,
                           const Camera& world,const CoreFit& fit,Read& read,Audit::Pose& result){
    const auto stride=view.stride;
    if(stride!=16 && stride!=48) return "stride";
    if(!palette.size || palette.size>256) return "no-palette";
    if(view.range.size%stride || view.range.offset%stride ||
       view.range.offset>view.capacity || view.range.size>view.capacity-view.range.offset ||
       uint64_t(start)*stride+uint64_t(palette.size)*48>view.range.size) return "outside-view";
    for(unsigned i=0;i<6;++i){
        if(palette.slot[i]<0 || unsigned(palette.slot[i])>=palette.size || palette.depth[i]) return "indirect-joint";
        for(unsigned j=0;j<i;++j) if(palette.slot[i]==palette.slot[j]) return "duplicate-slot";
    }
    std::array<Camera,6> bones{};
    bool different=false;
    for(unsigned i=0;i<6;++i){
        coreworld::Objects data{};
        uint64_t at=view.range.offset+uint64_t(start)*stride+uint64_t(palette.slot[i])*48;
        if(!read(at,data[0])) return "map-failed";
        coreworld::ObjectResult status{};
        auto bone=coreworld::decodeObjects(data,status);
        if(!bone) return status==coreworld::ObjectResult::zero?"zero":"nonrigid";
        bones[i]=*bone;
        if(i && !same(bones[i],bones[0])) different=true;
    }
    if(!different) return "no-differential-motion";
    auto bind=[](Vec p){return Vec{-p.x,p.y,-p.z};};
    const Vec raw[]={fit.eye,fit.spine,fit.neck,fit.head,fit.left,fit.right};
    std::array<Vec,6> local{};
    for(unsigned i=0;i<6;++i){
        local[i]=transform(bones[i?i:1],bind(raw[i]));
        if(!finite(local[i]) || dot(local[i],local[i])>900) return "not-local";
        result.points[i]=transform(world,local[i]);
        if(!finite(result.points[i])) return "bad-world";
    }
    // A common displacement of the upper body is permitted. The relative
    // mount geometry must remain plausible in the recovered spine basis.
    for(unsigned i=2;i<6;++i){
        auto delta=minus(local[i],transform(bones[1],bind(raw[i])));
        const float limit=i==2?.45f:i==3?.95f:1.2f;
        if(dot(delta,delta)>limit*limit) return "joint-distance";
    }
    result.right=rotate(world,scale(bones[1].right,-1));
    result.up=rotate(world,bones[1].up);
    result.forward=rotate(world,scale(bones[1].forward,-1));
    return "candidate";
}

template<size_t N>
inline void sample(Audit& a,const corevs::Info& shader,const Resources& layout,
                   const std::array<api::descriptor_table,N>& tables,api::device* device,
                   const std::optional<Camera>& world,const std::optional<Camera>& object,
                   const std::optional<CoreFit>& fit){
    a.mask=shader.offsetMask;
    a.cacheViews=coretables::structuredViews.load();a.cacheWrites=coretables::structuredWrites.load();
    a.sameObject=world && object && same(*world,*object);
    if(shader.truncated || shader.skinTruncated || layout.partial){a.reason="partial-reflection";return;}
    const corevs::SkinResource* selected=nullptr;
    for(auto& srv:shader.skinResources){
        if(srv.kind!=D3D_SIT_STRUCTURED || srv.dim!=D3D_SRV_DIMENSION_BUFFER) continue;
        ++a.resources;
        if(srv.count!=1 || !matrixName(srv.name)) continue;
        if(selected){a.reason="multiple-matrix-srvs";return;}
        selected=&srv;
    }
    if(!selected){a.reason=a.resources?"no-named-matrix-srv":"no-structured-srv";return;}
    a.reg=selected->reg;a.space=selected->space;
    auto view=layout.find(device,tables,a.reg,a.space,a.reason);
    if(!view.range.buffer.handle || view.life.expired()) return;
    a.heap=view.heap;a.stride=view.stride;
    if(a.stride) a.elements=view.range.size/a.stride;
    if(a.heap!=unsigned(api::memory_heap::upload)){a.reason="not-upload";return;}
    if(a.stride!=16 && a.stride!=48){a.reason="unexpected-stride";return;}
    if(!world || !a.offsets.valid){a.reason=a.offsets.why;return;}
    if(!fit || fit->id!=a.model){a.reason="missing-measured-fit";return;}
    auto read=[&](uint64_t at,coreworld::Packed& data){
        if(view.life.expired()) return false;
        void* src=nullptr;
        if(!device->map_buffer_region(view.range.buffer,at,sizeof(data),api::map_access::read_only,&src)) return false;
        if(src) std::memcpy(data.data(),src,sizeof(data));
        device->unmap_buffer_region(view.range.buffer);
        return src && !view.life.expired();
    };
    Audit::Pose cm{},cc{};
    a.cm=attempt(a.offsets.fields[1],view,a.palette,*world,*fit,read,cm);
    bool equal=a.offsets.fields[1]==a.offsets.fields[2];
    a.cc=equal?"same-offset":attempt(a.offsets.fields[2],view,a.palette,*world,*fit,read,cc);
    const bool one=std::string_view(a.cm)=="candidate",two=std::string_view(a.cc)=="candidate";
    if(one==two){a.reason=one?"ambiguous-offsets":"no-valid-offset";return;}
    a.reason=one?"cm-candidate":"cc-candidate";
    a.candidate=one?cm:cc;
}
} // namespace ac6::coreskin
