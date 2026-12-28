#pragma once
#include "shader_probe.hpp"
#include "core_b5_usage.hpp"
#include "core_b5_dependency.hpp"
#include "core_b5_domain.hpp"
#include <atomic>
#include "log.h"
#include <reshade.hpp>
#include <d3dcompiler.h>
#include <d3d12shader.h>
#include <dxcapi.h>
#include <wrl/client.h>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

// Reflect during PSO creation while the shader_desc is live. Keep only
// declarations and aggregate b5 index statistics, never code or raw buffers.
namespace ac6::corevs {
namespace api=reshade::api;
using Microsoft::WRL::ComPtr;
struct Field {
    std::string name;
    unsigned offset,size,kind,type,rows,cols,elements;
};
struct Buffer {
    std::string name;
    unsigned reg,space,size;
    std::vector<Field> fields;
};
struct SkinResource {
    std::string name;
    unsigned reg,space,count,kind,dim,element;
};
struct Info {
    std::string vs,ps;
    std::string instance;
    bool instanceWorld{};
    std::string parts;
    const char* status="unavailable";
    bool truncated{};
    std::vector<Buffer> buffers;
    std::vector<SkinResource> skinResources;
    std::string inputs;
    unsigned offsetMask{};
    bool skinTruncated{};
    b5::Signature signature;
    b5::Usage usage;
    std::array<diagnosis::Domain,2> domain{};
    unsigned b5Serial{};
    bool b5Reused{};
    unsigned indicesFormat{},weightsFormat{},indicesAt=UINT32_MAX,weightsAt=UINT32_MAX;
    bool weightLayout{};
};
inline void inputs(Info& info,const api::input_element* data,unsigned count){
    if(!data || !count || count>32) return;
    for(unsigned i=0;i<count;++i){
        auto& e=data[i];
        if(!e.semantic || e.semantic_index) continue;
        bool indices=std::string_view(e.semantic)=="BLENDINDICES";
        if(!indices && std::string_view(e.semantic)!="BLENDWEIGHT") continue;
        auto& format=indices?info.indicesFormat:info.weightsFormat;
        auto& offset=indices?info.indicesAt:info.weightsAt;
        if(offset!=UINT32_MAX || e.instance_step_rate || e.buffer_binding || (e.stride && e.stride!=44)) return;
        format=unsigned(e.format);
        offset=e.offset;
    }
    info.weightLayout=info.indicesAt==20 && info.weightsAt==24 &&
        info.indicesFormat==unsigned(api::format::r8g8b8a8_uint) &&
        info.weightsFormat==unsigned(api::format::r8g8b8a8_unorm);
}
using Record=std::shared_ptr<const Info>;
inline std::mutex guard;
inline std::unordered_map<uint64_t,Record> pipelines;
inline std::string safe(const char* name){
    std::string result;
    if(name) for(;*name && result.size()<96;++name)
        result+=*name>' ' && *name<127 ? *name : '_';
    return result.empty()?"?":result;
}
inline void describe(ID3D12ShaderReflection* ref,Info& output,const char* source){
    D3D12_SHADER_DESC desc{};
    if(FAILED(ref->GetDesc(&desc))) return;
    output.status=source;
    const bool skin=output.vs.find("_Gbuf_Skin@")!=std::string::npos;
    if(skin){
        output.skinTruncated=desc.InputParameters>32;
        for(unsigned i=0;i<desc.InputParameters && i<32;++i){
            D3D12_SIGNATURE_PARAMETER_DESC arg{};
            if(FAILED(ref->GetInputParameterDesc(i,&arg))){output.skinTruncated=true;continue;}
            if(arg.SemanticIndex==0 && arg.ComponentType==D3D_REGISTER_COMPONENT_UINT32 &&
               safe(arg.SemanticName)=="BLENDINDICES") output.signature.bones=i;
            if(arg.SystemValueType==D3D_NAME_INSTANCE_ID) output.signature.instance=i;
            output.inputs+=safe(arg.SemanticName)+std::to_string(arg.SemanticIndex)+"@"+
                std::to_string(arg.Register)+"/"+std::to_string(arg.ComponentType)+"/"+
                std::to_string(arg.Mask)+"/"+std::to_string(arg.ReadWriteMask)+" ";
        }
    }
    unsigned remaining=64;
    for(unsigned i=0;i<desc.BoundResources;++i){
        D3D12_SHADER_INPUT_BIND_DESC bind{};
        if(FAILED(ref->GetResourceBindingDesc(i,&bind))){output.skinTruncated|=skin;continue;}
        if(bind.Type!=D3D_SIT_CBUFFER){
            if(skin && bind.Type==D3D_SIT_BYTEADDRESS && bind.BindPoint==25 && !bind.Space &&
               bind.BindCount==1 && bind.Dimension==D3D_SRV_DIMENSION_BUFFER &&
               safe(bind.Name)=="g_InstanceIndexBuffer") output.signature.raw=bind.uID;
            if(skin && bind.Type!=D3D_SIT_SAMPLER){
                if(output.skinResources.size()>=32){output.skinTruncated=true;continue;}
                output.skinResources.push_back({safe(bind.Name),bind.BindPoint,bind.Space,bind.BindCount,
                    unsigned(bind.Type),unsigned(bind.Dimension),bind.NumSamples});
            }
            continue;
        }
        if(output.buffers.size()>=16){output.truncated=true;break;}
        auto& block=output.buffers.emplace_back();
        block.name=safe(bind.Name);
        if(skin && !bind.Space && bind.BindCount==1){
            if(block.name=="cbInstanceData" && bind.BindPoint==4) output.signature.world=bind.uID;
            if(block.name=="cbInstanceIdxParam" && bind.BindPoint==10) output.signature.selector=bind.uID;
        }
        if(skin && block.name=="cbObjMatrix" && bind.BindPoint==5 && !bind.Space && bind.BindCount==1)
            output.signature.range=bind.uID;
        block.reg=bind.BindPoint;
        block.space=bind.Space;
        auto cb=bind.Name?ref->GetConstantBufferByName(bind.Name):nullptr;
        D3D12_SHADER_BUFFER_DESC buf{};
        if(!cb || FAILED(cb->GetDesc(&buf))){output.truncated=true;continue;}
        block.size=buf.Size;
        for(unsigned j=0;j<buf.Variables;++j){
            auto var=cb->GetVariableByIndex(j);
            D3D12_SHADER_VARIABLE_DESC v{};
            D3D12_SHADER_TYPE_DESC t{};
            if(!var || FAILED(var->GetDesc(&v)) || !var->GetType() ||
               FAILED(var->GetType()->GetDesc(&t))){output.truncated=true;continue;}
            // Skinning also appears as float4 arrays rather than matrices.
            if(t.Class!=D3D_SVC_MATRIX_ROWS && t.Class!=D3D_SVC_MATRIX_COLUMNS &&
               !t.Elements && t.Class!=D3D_SVC_STRUCT && v.Size<48 && bind.BindPoint!=10) continue;
            if(!remaining){output.truncated=true;break;}
            --remaining;
            block.fields.push_back({safe(v.Name),v.StartOffset,v.Size,unsigned(t.Class),
                unsigned(t.Type),t.Rows,t.Columns,t.Elements});
            if(block.name=="cbInstanceData" && t.Class==D3D_SVC_STRUCT && t.Members<=32){
                auto ty=var->GetType();
                for(unsigned k=0;k<t.Members;++k){
                    auto m=ty->GetMemberTypeByIndex(k);
                    D3D12_SHADER_TYPE_DESC mt{};
                    if(!m || FAILED(m->GetDesc(&mt))) continue;
                    if(!k && safe(ty->GetMemberTypeName(k))=="mWorld" && mt.Offset==0 &&
                       mt.Rows==4 && mt.Columns==3 && mt.Class==D3D_SVC_MATRIX_COLUMNS &&
                       mt.Type==D3D_SVT_FLOAT && !mt.Elements) output.instanceWorld=true;
                    if(skin && bind.BindPoint==4 && !bind.Space && v.StartOffset==0 &&
                       safe(v.Name)=="VC_InstanceData" && t.Elements==2 && v.Size==416 &&
                       mt.Class==D3D_SVC_SCALAR && !mt.Elements && mt.Rows==1 && mt.Columns==1 &&
                       (mt.Type==D3D_SVT_UINT || mt.Type==D3D_SVT_INT)){
                        constexpr const char* names[]={"matricesData","cmMatricesOffset","ccMatricesOffset","prevMatricesOffset"};
                        for(unsigned m=0;m<4;++m)
                            if(mt.Offset==64+4*m && safe(ty->GetMemberTypeName(k))==names[m])
                                output.offsetMask|=1u<<m;
                    }
                    output.instance+=safe(ty->GetMemberTypeName(k))+"@"+std::to_string(mt.Offset)+
                        "("+std::to_string(mt.Rows)+"x"+std::to_string(mt.Columns)+
                        ",type="+std::to_string(mt.Type)+") ";
                }
            }
        }
    }
}
inline b5::Cache b5Cache;
constexpr std::string_view targetVS="P[ACParts]_ColorMaterial_Repair_Damage_Gbuf_Skin@[cl].vpo.pdb";
inline const char* skipB5(const Info& info){
    if(!info.vs.starts_with("P[ACParts]_") || info.vs.find("_Gbuf_Skin@")==std::string::npos)
        return "unrelated";
    if(info.truncated || info.skinTruncated) return "partial-reflection";
    if(info.signature.bones==b5::absent) return "no-blend-indices";
    if(info.signature.range==b5::absent) return "no-b5";
    unsigned found=0;
    for(const auto& cb:info.buffers) if(cb.reg==5 && !cb.space){
        if(++found!=1 || cb.name!="cbObjMatrix" || cb.size!=96 || cb.fields.size()!=1)
            return "b5-declaration";
        const auto& v=cb.fields.front();
        if(v.name!="VC_aObjMatrix" || v.offset || v.size!=96 || v.elements!=2 ||
           v.rows!=4 || v.cols!=3 || v.kind!=D3D_SVC_MATRIX_COLUMNS || v.type!=D3D_SVT_FLOAT)
            return "b5-declaration";
    }
    return found?nullptr:"no-b5";
}
#ifdef DXC_CP_ACP
inline void inspectB5(DxcCreateInstanceProc create,const DxcBuffer& data,Info& info,b5::Identity id) noexcept {
    if(auto reason=skipB5(info)){info.usage.state=reason;return;}
    if(data.Size>512*1024){info.usage.state="size-limit";return;}
    try{
        auto summary=b5Cache.query({id,info.signature},info.vs==targetVS,[&](){
            ComPtr<IDxcCompiler3> compiler;
            ComPtr<IDxcResult> result;
            ComPtr<IDxcBlob> text;
            HRESULT status=E_FAIL;
            if(!create || FAILED(create(CLSID_DxcCompiler,IID_PPV_ARGS(&compiler))) || !compiler ||
               FAILED(compiler->Disassemble(&data,IID_PPV_ARGS(&result))) || !result ||
               FAILED(result->GetStatus(&status)) || FAILED(status) || FAILED(result->GetResult(&text)) ||
               !text || !text->GetBufferPointer()) return b5::Usage{"dxc-unavailable"};
            return b5::inspect({static_cast<const char*>(text->GetBufferPointer()),text->GetBufferSize()},
                               info.signature);
        });
        info.usage=summary.usage;
        info.b5Serial=summary.serial;
        info.b5Reused=summary.reused;
        if(info.usage.address) for(unsigned n=0;n<2;++n)
            info.domain[n]=diagnosis::domain(*info.usage.address,n);
    }catch(...){info.usage.state="analysis-failed";}
}
#endif
inline void reflect(const api::shader_desc& shader,Info& info){
    auto p=static_cast<const unsigned char*>(shader.code);
    b5::Identity id{};
    if(shader.code_size>=32 && !std::memcmp(p,"DXBC",4)){
        auto word=[&](size_t i){uint32_t v;std::memcpy(&v,p+i,4);return size_t(v);};
        size_t bytes=word(24),count=word(28);
        if(bytes<=shader.code_size && bytes>=32 && count<=64 && count<=(bytes-32)/4)
            for(size_t i=0;i<count;++i){
                size_t pos=word(32+4*i);
                if(pos<32+4*count || pos>bytes-8 || word(pos+4)>bytes-pos-8) break;
                if(!std::memcmp(p+pos,"HASH",4) && word(pos+4)==20)
                    std::memcpy(id.data(),p+pos+12,id.size());
                for(unsigned j=0;j<4;++j) info.parts+=p[pos+j]>=32 && p[pos+j]<127?char(p[pos+j]):'?';
                info.parts+='/';
            }
    }
    ComPtr<ID3D12ShaderReflection> ref;
    if(SUCCEEDED(D3DReflect(shader.code,shader.code_size,IID_PPV_ARGS(&ref))) && ref){
        describe(ref.Get(),info,"d3d");
        return;
    }
#ifdef DXC_CP_ACP
    if(info.parts.find("DXIL/")==std::string::npos) return;
    if(info.parts.find("STAT/")==std::string::npos){info.status="no-stat";return;}
    // Pin once for the offline tool's lifetime. Avoid loading DXC on every PSO.
    static HMODULE module=[](){
        HMODULE h{};
        if(GetModuleHandleExW(0,L"dxcompiler.dll",&h)) return h;
#ifdef AC6_SDK_DXC
        h=LoadLibraryExW(AC6_SDK_DXC,nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
#endif
        return h;
    }();
    if(!module){info.status="no-dxc";return;}
    auto create=reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(module,"DxcCreateInstance"));
    ComPtr<IDxcUtils> utils;
    if(!create || FAILED(create(CLSID_DxcUtils,IID_PPV_ARGS(&utils))) || !utils) return;
    DxcBuffer data{shader.code,shader.code_size,DXC_CP_ACP};
    ComPtr<ID3D12ShaderReflection> dxil;
    if(SUCCEEDED(utils->CreateReflection(&data,IID_PPV_ARGS(&dxil))) && dxil){
        describe(dxil.Get(),info,"dxc");
        if(id==b5::Identity{}) std::memcpy(id.data(),p+4,id.size());
        inspectB5(create,data,info,id);
    }
#endif
}
inline void init(api::device* d,api::pipeline_layout,uint32_t count,
                 const api::pipeline_subobject* objects,api::pipeline pipeline){
    if(!pipeline.handle || !objects || d->get_api()!=api::device_api::d3d12) return;
    using Type=api::pipeline_subobject_type;
    const api::shader_desc* vs=nullptr;
    std::string_view ps;
    for(unsigned i=0;i<count;++i){
        const auto& item=objects[i];
        if(!item.count || !item.data) continue;
        auto code=static_cast<const api::shader_desc*>(item.data);
        if(item.type==Type::vertex_shader) vs=code;
        if(item.type==Type::pixel_shader) ps=shaderLabel(code->code,code->code_size);
    }
    if(!vs || !vs->code || !vs->code_size) return;
    try{
        auto info=std::make_shared<Info>();
        info->vs=shaderLabel(vs->code,vs->code_size);
        info->ps=ps;
        // The garage trace identified P[ACParts] pixel shaders. Include
        // unlabeled depth passes without reflecting unrelated named PSOs.
        if(ps.empty() || ps.find("[ACParts]")!=ps.npos ||
           info->vs.find("[ACParts]")!=std::string::npos) reflect(*vs,*info);
        else info->status="label-only";
        if(info->b5Serial) for(unsigned i=0;i<count;++i) if(objects[i].type==Type::input_layout){
            inputs(*info,static_cast<const api::input_element*>(objects[i].data),objects[i].count);
            break;
        }
        if(info->b5Serial && !info->b5Reused){
            const auto& b=info->usage;
            auto& t=b.trace;
            auto& p=b.proof;
            if(b.trace.address&b5::IndexBuffer)
                LOGI("core b5 scalar serial=%u loads=%u lanes=%x casts=%x t25=%u",info->b5Serial,
                     b.address?b.address->loads:0,b.address?b.address->laneMask:0,
                     b.address?b.address->casts:0,unsigned(info->signature.raw!=b5::absent));
            if(b.address) for(unsigned selector=0;selector<2;++selector){
                auto r=diagnosis::audit(*b.address,selector);
                const auto& d=info->domain[selector];
                LOGI("core b5 domain serial=%u selector=%u state=%s complete=%u mask=%u bits=%u tested=%u",
                     info->b5Serial,selector,d.state,unsigned(d.complete),d.allowed,d.bits,d.tested);
                LOGI("core b5 dependency serial=%u selector=%u state=%s words=%u bases=%u constantBases=%u unknownBases=%u directRows=%u",
                     info->b5Serial,selector,r.state,r.words,r.bases,r.constantBases,r.unknownBases,r.directRows);
            }
            LOGI("core b5 path serial=%u inputs=%x b4rows=%x cols=%x fields=%x addr=%x tags=%x intrinsic=%u other=%u clamp=%d proven=%u lanes=%x byte=%d shift=%u mask=%x mixed=%u",
                 info->b5Serial,t.inputs,t.rowMask,t.columns,t.fieldBits,t.address,t.tags,t.intrinsic,t.otherOp,int(t.clamp),
                 p.count,p.lanes,p.base.field<4?int(64+p.base.field*4):-1,p.base.shift,p.base.mask,unsigned(p.conflict));
            LOGI("core b5 unique serial=%u label=%s result=%s loads=%u fixed=%u maxFixed=%u dynamic=%u blend=%u instance=%u b4=%u b10=%u t25=%u times3=%u unknown=%u",
                 info->b5Serial,info->vs.c_str(),b.state,b.loads,b.fixed,b.maxFixed,b.dynamic,b.bone,b.instance,b.b4,b.b10,b.t25,b.times3,b.uncertain);
        }
        std::lock_guard lock(guard);
        if(pipelines.size()<8192) pipelines[pipeline.handle]=std::move(info);
    }catch(...){}
}
inline void destroy(api::device* d,api::pipeline pipeline){
    if(d->get_api()!=api::device_api::d3d12) return;
    std::lock_guard lock(guard);
    pipelines.erase(pipeline.handle);
}
inline Record lookup(uint64_t handle){
    std::lock_guard lock(guard);
    auto it=pipelines.find(handle);
    return it==pipelines.end()?nullptr:it->second;
}
inline void report(unsigned id,const Record& record){
    if(!record){LOGI("core VS probe=%u reflection=unbound",id);return;}
    LOGI("core VS probe=%u label=%s ps=%s reflection=%s cb=%u truncated=%u chunks=%s",id,
         record->vs.empty()?"?":record->vs.c_str(),record->ps.empty()?"?":record->ps.c_str(),
         record->status,unsigned(record->buffers.size()),unsigned(record->truncated),record->parts.c_str());
    if(!record->instance.empty()) LOGI("core VS instance %s",record->instance.c_str());
    if(record->vs.find("_Gbuf_Skin@")!=std::string::npos){
        static std::atomic<unsigned> printed{};
        if(printed.fetch_add(1)<16){
            LOGI("core skin VS probe=%u offsetMask=%x partial=%u inputs=%s",id,record->offsetMask,
                 unsigned(record->truncated || record->skinTruncated),record->inputs.c_str());
            const auto& b=record->usage;
            const auto c=b5Cache.counts();
            LOGI("core b5 direct probe=%u serial=%u loads=%u direct=%u rows=%03x lanes=%x layout=%u indices=%u@%u weights=%u@%u",
                 id,record->b5Serial,b.loads,b.direct,b.rows,b.lanes,unsigned(record->weightLayout),
                 record->indicesFormat,record->indicesAt,record->weightsFormat,record->weightsAt);
            LOGI("core b5 index probe=%u result=%s loads=%u fixed=%u maxFixed=%u dynamic=%u blend=%u instance=%u b4=%u b10=%u t25=%u times3=%u unknown=%u serial=%u hit=%u eligible=%u unique=%u reused=%u limited=%u",
                 id,b.state,b.loads,b.fixed,b.maxFixed,b.dynamic,b.bone,b.instance,b.b4,b.b10,b.t25,b.times3,b.uncertain,
                 record->b5Serial,unsigned(record->b5Reused),c.eligible,c.unique,c.reused,c.limited);
            for(const auto& v:record->skinResources)
                LOGI("core skin resource probe=%u name=%s reg=%u space=%u count=%u kind=%u dim=%u samples=%u",
                     id,v.name.c_str(),v.reg,v.space,v.count,v.kind,v.dim,v.element);
        }
    }
    for(auto& b:record->buffers){
        LOGI("core VS probe=%u b=%u space=%u cb=%s bytes=%u fields=%u",id,b.reg,b.space,
             b.name.c_str(),b.size,unsigned(b.fields.size()));
        for(auto& f:b.fields)
            LOGI("core VS probe=%u b=%u space=%u var=%s offset=%u bytes=%u class=%u type=%u rows=%u cols=%u array=%u",
                 id,b.reg,b.space,f.name.c_str(),f.offset,f.size,f.kind,f.type,f.rows,f.cols,f.elements);
    }
}
} // namespace ac6::corevs
