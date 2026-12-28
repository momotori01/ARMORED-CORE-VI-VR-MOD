#pragma once
#include "core_shader_info.hpp"
#include "stereo.hpp"
#include "scene_audit.hpp"
#include <array>
#include <atomic>
#include <cstring>
#include <optional>
#include <string_view>

// Diagnostic only. A world transform for an indexed draw says nothing about
// who owns the AC or when the simulation produced that transform.
namespace ac6::coreworld {
namespace api=reshade::api;
using Matrix=std::array<float,16>;
using Packed=std::array<float,12>;
using Objects=std::array<Packed,2>;
static_assert(sizeof(Objects)==96);
static_assert(sizeof(Matrix)==64);

inline bool worldName(std::string_view name){
    // Exact aliases, never a substring match: WorldViewProj, PrevWorld,
    // WorldToObject, WorldInverseTranspose, etc. must not qualify.
    char text[48]{};
    size_t n=0;
    for(char c:name){
        if(c=='_') continue;
        if(n==sizeof(text)) return false;
        text[n++]=(c>='A' && c<='Z')?char(c-'A'+'a'):c;
    }
    std::string_view key{text,n};
    if(key.starts_with("g")) key.remove_prefix(1);
    if(key=="mworld" || key=="mobjecttoworld" || key=="mmodeltoworld") return true;
    return key=="world" || key=="worldmatrix" || key=="mtxworld" ||
           key=="matrixworld" || key=="worldmtx" || key=="worldtransform" ||
           key=="objecttoworld" || key=="objecttoworldmatrix" ||
           key=="modeltoworld" || key=="modeltoworldmatrix" || key=="localtoworld";
}
inline bool excludedBlock(std::string_view name){
    char text[96]{};
    if(name.empty() || name=="?" || name.size()>=sizeof(text)) return true;
    size_t n=0;
    for(char c:name) if(c!='_') text[n++]=(c>='A' && c<='Z')?char(c-'A'+'a'):c;
    std::string_view key{text,n};
    for(auto token:{"prev","past","last","history","old","camera","view","proj","inverse",
                    "bone","skin","joint","skeleton","palette","motion","light","shadow"})
        if(key.find(token)!=key.npos) return true;
    return false;
}
struct FieldRef {
    const corevs::Buffer* block{};
    const corevs::Field* field{};
};
inline FieldRef select(const corevs::Info& info){
    if(info.truncated) return {};
    FieldRef result{};
    for(const auto& block:info.buffers){
        if(excludedBlock(block.name)) continue;
        for(const auto& f:block.fields){
            if(block.name=="cbObjMatrix" && f.name=="VC_aObjMatrix"){
                if(result.field || block.reg!=5 || block.space || block.size!=sizeof(Objects) ||
                   f.elements!=2 || f.rows!=4 || f.cols!=3 || f.type!=D3D_SVT_FLOAT ||
                   f.kind!=D3D_SVC_MATRIX_COLUMNS || f.offset || f.size!=sizeof(Objects)) return {};
                result={&block,&f};
                continue;
            }
            if(!worldName(f.name)) continue;
            if(result.field || f.elements || f.rows!=4 || f.cols!=4 ||
               f.type!=D3D_SVT_FLOAT || f.size!=sizeof(Matrix) ||
               (f.kind!=D3D_SVC_MATRIX_ROWS && f.kind!=D3D_SVC_MATRIX_COLUMNS) ||
               f.offset%16 || block.size>65536 || block.size<sizeof(Matrix) ||
               f.offset>block.size-sizeof(Matrix)) return {};
            result={&block,&f};
        }
    }
    return result;
}
inline std::optional<Camera> decode(const Matrix& bytes,unsigned kind){
    if(kind!=D3D_SVC_MATRIX_ROWS && kind!=D3D_SVC_MATRIX_COLUMNS) return {};
    for(float v:bytes) if(!std::isfinite(v)) return {};
    // Reflection describes storage order, not whether the VS uses
    // mul(v,M) or mul(M,v). Only accept a unique affine interpretation.
    auto parse=[&](bool transpose)->std::optional<Camera>{
        auto at=[&](int r,int c){return bytes[transpose?4*c+r:4*r+c];};
        for(int i=0;i<4;++i)
            if(std::abs(at(i,3)-(i==3?1.f:0.f))>.00001f) return {};
        auto row=[&](int i)->Vec{return {at(i,0),at(i,1),at(i,2)};};
        Camera pose{row(0),row(1),row(2),row(3)};
        if(!pose.usable() || dot(pose.position,pose.position)>1.e12f) return {};
        return pose;
    };
    auto a=parse(kind==D3D_SVC_MATRIX_COLUMNS);
    auto b=parse(kind==D3D_SVC_MATRIX_ROWS);
    if(!a) return b;
    if(!b) return a;
    for(int r=0;r<4;++r) for(int c=r+1;c<4;++c)
        if(bytes[4*r+c]!=bytes[4*c+r]) return {};
    return a;
}

// Only this exact declaration permits narrowing a garage observation to
// one object. The calling draw has firstInstance=0 and instanceCount=1.
inline const corevs::Buffer* indexBlock(const corevs::Info& info){
    if(info.truncated) return nullptr;
    const corevs::Buffer* found=nullptr;
    for(const auto& block:info.buffers){
        if(block.reg!=10 || block.space!=0) continue;
        if(found || block.name!="cbInstanceIdxParam" || block.size!=16 || block.fields.size()!=1)
            return nullptr;
        const auto& v=block.fields.front();
        if(v.name!="VC_InstanceIdxOffset" || v.offset || v.size!=4 ||
           v.kind!=D3D_SVC_SCALAR || v.type!=D3D_SVT_INT || v.rows!=1 || v.cols!=1 || v.elements)
            return nullptr;
        found=&block;
    }
    return found;
}
inline std::optional<size_t> objectOffset(int32_t index){
    if(index!=0 && index!=1) return {};
    return size_t(index)*sizeof(Packed);
}
// b8 is a separate, diagnostic-only source. All three adjacent matrices
// must match the declarations in the garage G-buffer pass before any map.
struct SceneMatrices { Matrix projection,inverseView,viewProjection; };
static_assert(sizeof(SceneMatrices)==192);
inline const corevs::Buffer* sceneBlock(const corevs::Info& info){
    if(info.truncated || info.vs.find("_Gbuf_Skin@")==std::string::npos) return nullptr;
    constexpr std::string_view names[]={"FC_MatrixProj","FC_MatrixInvView","VC_MatrixViewProj"};
    const corevs::Buffer* found=nullptr;
    for(const auto& block:info.buffers){
        if(block.reg!=8 || block.space) continue;
        if(found || block.name!="cbSceneParam" || block.size!=2048) return nullptr;
        unsigned seen=0;
        for(const auto& f:block.fields){
            if(f.offset>block.size || f.size>block.size-f.offset) return nullptr;
            unsigned k=0;
            while(k<3 && f.name!=names[k]) ++k;
            if(k==3){
                if(f.offset<448 && f.offset+f.size>256) return nullptr;
                continue;
            }
            if((seen&(1u<<k)) || f.offset!=256+64*k || f.size!=64 || f.elements ||
               f.type!=D3D_SVT_FLOAT || f.kind!=D3D_SVC_MATRIX_COLUMNS ||
               f.rows!=4 || f.cols!=4) return nullptr;
            seen|=1u<<k;
        }
        if(seen!=7) return nullptr;
        found=&block;
    }
    return found;
}
// Optional AC TEST diagnostic. Read only the six contiguous, reflected
// scene fields, never arbitrary CBV storage or a shader-selected offset.
inline bool scenePrefix(const corevs::Buffer& block){
    constexpr std::string_view names[]={"FC_MatrixView","FC_MatrixInvViewProj","FC_MatrixInvProj"};
    constexpr unsigned begin[]={80,128,192};
    unsigned seen=0;
    for(const auto& f:block.fields){
        if(f.offset>block.size || f.size>block.size-f.offset)return false;
        unsigned j=0;
        while(j<3 && names[j]!=f.name)++j;
        if(j==3){
            if(f.offset<256 && f.offset+f.size>80)return false;
            continue;
        }
        if(seen&(1u<<j) || f.offset!=begin[j] || f.size!=(j?64u:48u) ||
           f.rows!=4 || f.cols!=(j?4u:3u) || f.elements ||
           f.kind!=D3D_SVC_MATRIX_COLUMNS || f.type!=D3D_SVT_FLOAT)return false;
        seen|=1u<<j;
    }
    return seen==7;
}
// Resolve row-vector vs column-vector multiplication independently of
// storage layout. In row-vector form inverseView * viewProjection == projection.
inline std::optional<Matrix> verifiedProjection(const SceneMatrices& s){
    for(auto m:{&s.projection,&s.inverseView,&s.viewProjection})
        for(float v:*m) if(!std::isfinite(v) || std::abs(v)>1.e7f) return {};
    std::optional<Matrix> verified;
    for(bool transpose:{false,true}){
        auto at=[&](const Matrix& m,int r,int c){return m[transpose?4*r+c:4*c+r];};
        const auto& inv=s.inverseView;
        const auto& p=s.projection;
        const auto& vp=s.viewProjection;
        if(std::abs(at(p,2,3))<1.e-5f || std::abs(at(p,3,3))>.0001f ||
           std::abs(at(p,0,0))<1.e-5f || std::abs(at(p,1,1))<1.e-5f ||
           std::abs(at(p,3,2))<1.e-7f) continue;
        bool ok=true;
        Matrix out{};
        for(int r=0;r<4 && ok;++r){
            if(std::abs(at(inv,r,3)-(r==3?1.f:0.f))>.0001f){ok=false;break;}
            for(int c=0;c<4;++c){
                double value=0;
                for(int k=0;k<4;++k) value+=double(at(inv,r,k))*at(vp,k,c);
                double expected=at(p,r,c);
                if(std::abs(value-expected)>.002*(1+std::abs(expected))){ok=false;break;}
                out[4*c+r]=at(vp,r,c);
            }
        }
        if(!ok) continue;
        if(verified && *verified!=out) return {}; // ambiguous
        verified=out;
    }
    return verified;
}
// A failed cross-check never becomes a trusted matrix. Classify the failure
// for the next offline comparison, keeping the two possible conventions apart.
struct SceneDiagnostic {
    unsigned finiteMask{},nonzeroMask{},perspectiveMask{},affineMask{},lensMask{};
    double basisError[2]{},translationError[2]{};
    std::optional<Matrix> unverified;
};
inline SceneDiagnostic diagnoseScene(const SceneMatrices& s){
    SceneDiagnostic d{};
    unsigned flag=1;
    for(auto m:{&s.projection,&s.inverseView,&s.viewProjection}){
        bool valid=true,nonzero=false;
        for(float v:*m){
            if(!std::isfinite(v) || std::abs(v)>1.e7f) valid=false;
            if(v!=0) nonzero=true;
        }
        if(valid) d.finiteMask|=flag;
        if(nonzero) d.nonzeroMask|=flag;
        flag<<=1;
    }
    if(d.finiteMask!=7) return d;
    for(unsigned t=0;t<2;++t){
        auto at=[&](const Matrix& m,int r,int c){return m[t?4*r+c:4*c+r];};
        const auto& p=s.projection;
        const auto& inv=s.inverseView;
        const auto& vp=s.viewProjection;
        if(std::abs(at(p,3,3))<.0001f && std::abs(at(p,2,3))>.00001f &&
           std::abs(at(p,0,0))>.00001f && std::abs(at(p,1,1))>.00001f &&
           std::abs(at(p,3,2))>.0000001f) d.perspectiveMask|=1u<<t;
        bool affine=true;
        Matrix out{};
        for(int r=0;r<4;++r){
            if(std::abs(at(inv,r,3)-(r==3?1.f:0.f))>.0001f) affine=false;
            for(int c=0;c<4;++c){
                double v=0;
                for(int k=0;k<4;++k) v+=double(at(inv,r,k))*at(vp,k,c);
                auto& err=r==3?d.translationError[t]:d.basisError[t];
                err=std::max(err,std::abs(v-at(p,r,c))/(1+std::abs(at(p,r,c))));
                out[4*c+r]=at(vp,r,c);
            }
        }
        if(affine) d.affineMask|=1u<<t;
        // A perspective view has a unit depth direction. Its two focal
        // axes must be orthogonal after removing any off-centre term.
        Vec z{out[12],out[13],out[14]};
        if(std::abs(dot(z,z)-1)>.002f) continue;
        auto axis=[&](unsigned k){
            Vec a{out[k],out[k+1],out[k+2]};
            return minus(a,scale(z,dot(a,z)/dot(z,z)));
        };
        auto x=axis(0),y=axis(4);
        float xx=dot(x,x),yy=dot(y,y);
        if(xx<.01f || yy<.01f || xx>10000 || yy>10000 ||
           std::abs(dot(x,y))>.002f*std::sqrt(xx*yy)) continue;
        d.lensMask|=1u<<t;
        d.unverified=out;
    }
    if(d.lensMask==3) d.unverified.reset();
    return d;
}
// Separate diagnostic only. A camera-relative VP retains the entire
// rotation and projection but omits the camera translation. In row-vector
// notation invView with its origin zeroed must then give P exactly.
// Never feed this hypothesis to verifiedProjection's caller as trusted.
inline std::optional<Vec> relativeOrigin(const SceneMatrices& s,const SceneDiagnostic& d){
    if(!d.unverified || (d.lensMask!=1 && d.lensMask!=2) ||
       !(d.affineMask&d.perspectiveMask&d.lensMask)) return {};
    const unsigned t=d.lensMask-1;
    if(d.basisError[t]>.0002 || d.translationError[t]<=.002) return {};
    auto at=[&](const Matrix& m,int r,int c){return m[t?4*r+c:4*c+r];};
    // Nonzero near plane in projection[3,2] is allowed and preserved.
    for(int c=0;c<4;++c){
        const float expected=at(s.projection,3,c);
        if(std::abs(at(s.viewProjection,3,c)-expected)>.0002f*(1+std::abs(expected))) return {};
    }
    auto row=[&](int r){
        return Vec{at(s.inverseView,r,0),at(s.inverseView,r,1),at(s.inverseView,r,2)};
    };
    for(int r=0;r<3;++r) for(int c=0;c<=r;++c)
        if(std::abs(dot(row(r),row(c))-(r==c?1.f:0.f))>.0002f) return {};
    const Vec a=row(0),b=row(1),c=row(2);
    if(dot(Vec{a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x},c)<.999f) return {};
    return row(3);
}
inline std::optional<XrVector2f> scenePoint(const Matrix& vp,Vec world){
    auto clip=[&](unsigned i){return world.x*vp[i]+world.y*vp[i+1]+world.z*vp[i+2]+vp[i+3];};
    const float w=clip(12);
    if(!(w>.0001f) || !std::isfinite(w)) return {};
    XrVector2f uv{.5f+.5f*clip(0)/w,.5f-.5f*clip(4)/w};
    if(!std::isfinite(uv.x) || !std::isfinite(uv.y)) return {};
    return uv;
}
enum class ObjectResult { success,conflict,zero,nonrigid,unmapped,invalidIndex };
inline std::optional<Camera> decodeObjects(const Objects& objects,ObjectResult& result){
    // The instance index is unknown. Only an unused all-zero slot or two
    // identical transforms permit a unique candidate. No tolerance for a
    // second different nonzero transform, even if it is not rigid.
    const auto& a=objects[0];
    const auto& b=objects[1];
    if(a==Packed{} && b==Packed{}){result=ObjectResult::zero;return {};}
    if(a!=Packed{} && b!=Packed{} && a!=b){result=ObjectResult::conflict;return {};}
    const auto& t=a==Packed{}?b:a;
    // float4x3 column-major. Each column ends with a translation component.
    auto row=[&](int i)->Vec{return {t[i],t[4+i],t[8+i]};};
    Camera pose{row(0),row(1),row(2),row(3)};
    if(!pose.usable() || dot(pose.position,pose.position)>1.e12f){
        result=ObjectResult::nonrigid;return {};
    }
    result=ObjectResult::success;
    return pose;
}
struct ObjectReport {
    bool enabled;
    ObjectResult result=ObjectResult::unmapped;
    unsigned source=0;
    ~ObjectReport(){
        if(!enabled) return;
        static std::atomic<unsigned> seen{};
        const unsigned bit=1u<<(unsigned(result)+6*source);
        if(seen.fetch_or(bit,std::memory_order_relaxed)&bit) return;
        constexpr const char* labels[]={"success","conflict","zero","nonrigid","unmapped","invalid-index"};
        constexpr const char* selection[]={"unknown","slot0","slot1","invalid"};
        LOGI("core b5 object transform=%s b10=%s",labels[unsigned(result)],selection[source]);
    }
};

// Invoked only on the bound command list during draw recording. Only copy
// the requested part of a reflected field, with the descriptor validated
// independently of the shader. Never retain raw values or wait on the GPU.
template<class Snapshot,size_t N>
inline bool copyField(api::device* device,const Snapshot& s,const std::array<api::buffer_range,N>& ranges,
                      const corevs::Buffer* cb,size_t offset,size_t bytes,void* out){
    if(!cb || offset>cb->size || bytes>cb->size-offset) return false;
    size_t match=N;
    for(size_t i=0;i<N;++i){
        if(!(s.active&(1ull<<i))) continue;
        const auto& slot=s.slots[i];
        if(slot.reg<0 || slot.space<0 || unsigned(slot.reg)!=cb->reg || unsigned(slot.space)!=cb->space) continue;
        if(match!=N) return {};
        match=i;
    }
    if(match==N) return {};
    const auto& slot=s.slots[match];
    const auto r=ranges[match];
    if(!r.buffer.handle || slot.heap!=unsigned(api::memory_heap::upload) ||
       r.offset%256 || r.offset>slot.capacity || slot.capacity-r.offset<cb->size ||
       (r.size!=UINT64_MAX && (r.size<cb->size || r.size>slot.capacity-r.offset))) return {};
    void* data=nullptr;
    if(!device->map_buffer_region(r.buffer,r.offset+offset,bytes,
                                  api::map_access::read_only,&data)) return {};
    const bool mapped=data!=nullptr;
    if(mapped) std::memcpy(out,data,bytes);
    device->unmap_buffer_region(r.buffer);
    return mapped;
}
template<class Snapshot,size_t N>
inline std::optional<Matrix> scene(api::device* device,const Snapshot& s,
                                   const std::array<api::buffer_range,N>& ranges,bool& checked,
                                   std::optional<Vec>& relative,sceneaudit::Report* audit=nullptr){
    if(audit){*audit={};audit->stage=sceneaudit::snapshot;}
    checked=false;
    relative.reset();
    if(!device || !s.shader || s.incomplete) return {};
    if(audit)audit->stage=sceneaudit::declaration;
    auto block=sceneBlock(*s.shader);
    if(!block) return {};
    if(audit)audit->stage=sceneaudit::range;
    for(size_t i=0;i<N;++i){
        if(!(s.active&(1ull<<i)) || s.slots[i].reg!=8 || s.slots[i].space) continue;
        if(ranges[i].size!=block->size) return {};
    }
    struct Fields { sceneaudit::Prefix prefix; SceneMatrices matrices; } fields{};
    static_assert(sizeof(Fields)==368);
    if(audit){
        audit->stage=sceneaudit::mapping;
        if(scenePrefix(*block)){
            audit->extended=1;
            if(copyField(device,s,ranges,block,80,sizeof(fields),&fields))audit->extended=2;
        }
    }
    const auto& data=fields.matrices;
    if((!audit || audit->extended!=2) &&
       !copyField(device,s,ranges,block,256,sizeof(fields.matrices),&fields.matrices))return {};
    auto vp=verifiedProjection(data);
    if(audit)sceneaudit::inspect(*audit,data,diagnoseScene(data),
                                 audit->extended==2?&fields.prefix:nullptr);
    static std::atomic<unsigned> reported{};
    checked=vp.has_value();
    auto valid=unsigned(checked);
    if(!(reported.fetch_or(1u<<valid)&(1u<<valid))) LOGI("core b8 inverse check=%u",valid);
    if(checked) return vp;
    const auto d=diagnoseScene(data);
    relative=relativeOrigin(data,d);
    const auto relativeBit=1u<<(6+unsigned(relative.has_value()));
    if(!(reported.fetch_or(relativeBit)&relativeBit))
        LOGI("core b8 camera-relative hypothesis=%d (diagnostic only)",int(relative.has_value()));
    auto status=1u<<(2+d.lensMask);
    if(!(reported.fetch_or(status)&status))
        LOGI("core b8 diagnostic finite=%u nonzero=%u perspective=%u affine=%u lens=%u basis=%.6g/%.6g translation=%.6g/%.6g",
             d.finiteMask,d.nonzeroMask,d.perspectiveMask,d.affineMask,d.lensMask,
             d.basisError[0],d.basisError[1],d.translationError[0],d.translationError[1]);
    return d.unverified;
}
template<class Snapshot,size_t N>
inline std::optional<Camera> meshTransform(api::device* device,const Snapshot& s,
                                  const std::array<api::buffer_range,N>& ranges,
                                  unsigned meshCount,int joint){
    if(!device || !s.shader || s.incomplete || joint<0 || unsigned(joint)>=meshCount) return {};
    auto [cb,field]=select(*s.shader);
    if(!field || field->elements!=2 || cb->name!="cbObjMatrix") return {};
    // A larger CBV is not evidence of more declared entries.
    auto offset=objectOffset(joint);
    if(meshCount>field->elements || !offset) return {};
    Objects value{};
    if(!copyField(device,s,ranges,cb,*offset,sizeof(Packed),value[0].data())) return {};
    ObjectResult status{};
    return decodeObjects(value,status);
}
struct SkinOffsets {
    int instance=-1;
    std::array<uint32_t,4> fields{};
    bool valid{};
    const char* why="b4-declaration";
};
template<class Snapshot,size_t N>
inline std::optional<Camera> instance(api::device* device,const Snapshot& s,
                                        const std::array<api::buffer_range,N>& ranges,
                                        SkinOffsets* offsets=nullptr){
    if(!device || s.incomplete || !s.shader || !s.shader->instanceWorld) return {};
    const corevs::Buffer* block=nullptr;
    for(const auto& b:s.shader->buffers) if(b.reg==4 && !b.space){
        if(block || b.name!="cbInstanceData" || b.size!=416 || b.fields.size()!=1) return {};
        const auto& v=b.fields[0];
        if(v.name!="VC_InstanceData" || v.offset || v.kind!=D3D_SVC_STRUCT || v.size!=416 ||
           v.elements!=2) return {};
        block=&b;
    }
    int32_t index{};
    if(offsets) offsets->why="b10-unmapped-or-index";
    if(!block || !copyField(device,s,ranges,indexBlock(*s.shader),0,sizeof(index),&index) ||
       index<0 || index>1) return {};
    if(offsets){offsets->why="b4-unmapped";offsets->instance=index;}
    Objects value{};
    if(!copyField(device,s,ranges,block,size_t(index)*208,sizeof(Packed),value[0].data())) return {};
    ObjectResult status{};
    auto pose=decodeObjects(value,status);
    if(offsets){
        if(!pose) offsets->why="b4-nonrigid";
        else if(s.shader->offsetMask!=15) offsets->why="offset-declaration";
        else if(!copyField(device,s,ranges,block,size_t(index)*208+64,16,offsets->fields.data()))
            offsets->why="offset-unmapped";
        else{offsets->valid=true;offsets->why="ready";}
    }
    static std::atomic<unsigned> reports{};
    unsigned mask=1u<<unsigned(status);
    if(!(reports.fetch_or(mask)&mask))
        LOGI("core b4 mWorld valid=%u instance=%d",unsigned(pose.has_value()),index);
    return pose;
}
template<class Snapshot,size_t N>
inline std::optional<Camera> read(api::device* device,const Snapshot& s,
                                   const std::array<api::buffer_range,N>& ranges){
    if(!device || !s.shader) return {};
    auto [cb,field]=select(*s.shader);
    if(!field) return {};
    ObjectReport report{field->elements==2};
    if(s.incomplete) return {};
    if(report.enabled){
        Objects objects{};
        int32_t index{};
        if(copyField(device,s,ranges,indexBlock(*s.shader),0,sizeof(index),&index)){
            auto offset=objectOffset(index);
            if(!offset){
                report.source=3;
                report.result=ObjectResult::invalidIndex;
                return {};
            }
            report.source=unsigned(index)+1;
            // Read only the selected matrix. Leave the second local slot
            // blank. A zero or non-rigid selection cannot use its neighbour.
            if(!copyField(device,s,ranges,cb,*offset,sizeof(Packed),objects[0].data())) return {};
        }else if(!copyField(device,s,ranges,cb,0,sizeof(objects),objects.data())) return {};
        return decodeObjects(objects,report.result);
    }
    Matrix words{};
    if(!copyField(device,s,ranges,cb,field->offset,sizeof(words),words.data())) return {};
    return decode(words,field->kind);
}
} // namespace ac6::coreworld
