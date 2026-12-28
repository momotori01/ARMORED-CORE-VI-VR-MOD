#pragma once
#include "core_b5_pose.hpp"

// Diagnostic only: compare the two declared b4 records. A match is conditional
// on selection of a declared record. It cannot prove the actual t25 value.
namespace ac6::corecompare {
namespace api=reshade::api;
using namespace corevs::b5;
// Observed first mesh uses {9,13,15,16,17,18,37}. Only index 13 overlaps.
inline constexpr uint64_t trainerMask=0x000000200007a200ull;
static_assert(corebones::wanted[3]==13);
struct Case {
    const char* status="not-tested";
    std::array<unsigned,64> index{};
};
struct Result {
    const char* state="not-tested";
    bool referenceProof{};
    unsigned selected{},tested{};
    std::array<Case,2> cases{};
    corebones::Survey pose;
};
inline std::shared_ptr<const Address> conditional(const Address& a,unsigned b10){
    if(b10>1 || !a.count || a.count>=a.terms.size() || a.loads!=12 || a.laneMask!=15) return {};
    auto proof=corevs::diagnosis::audit(a,b10);
    if(proof.words!=1 || proof.bases!=1 || proof.directRows ||
       (std::string_view(proof.state)!="b4-selector-unproved" &&
        std::string_view(proof.state)!="constant-b4-selector")) return {};
    // Track structural dependency independently of the legacy trace.
    // Only the address of a single b4 column-0 load can consume the word.
    std::array<unsigned,128> deps{};
    unsigned base=0;
    for(unsigned i=1;i<=a.count;++i){
        auto [op,x,y,k]=a.terms[i];
        if(x>=i || y>=i) return {};
        deps[i]=deps[x]|deps[y];
        if(op==Math::input) deps[i]|=2;
        if(op==Math::word) deps[i]|=1;
        if(op==Math::base){
            if(base || k || deps[i]!=1) return {};
            base=i;deps[i]=4;
        }
    }
    if(!base) return {};
    for(unsigned j=0;j<a.loads;++j)
        if(!a.rows[j] || a.rows[j]>a.count || deps[a.rows[j]]!=6) return {};
    // Keep b10 unchanged throughout the arithmetic. Feed the chosen b4
    // field as the logical record at b10; never substitute a synthetic word.
    Builder b;
    b.terms.assign(a.terms.begin(),a.terms.begin()+a.count+1);
    auto row=b.add(Math::constant,0,0,13*b10+4);
    b.terms[base].a=row;
    for(unsigned j=0;j<a.loads;++j) b.record(a.rows[j]);
    auto reduced=b.finish(a.loads);
    if(!reduced || reduced->laneMask!=a.laneMask) return {};
    for(unsigned j=1;j<=reduced->count;++j) if(reduced->terms[j].kind==Math::word) return {};
    return reduced;
}
template<class Field,class Read>
inline Result compare(const corevs::Info& shader,const corebones::Source& source,unsigned model,
                      uint64_t mask,const coretables::View& view,const std::optional<Camera>& world,
                      const coreworld::SkinOffsets& offsets,Field field,Read read,bool trainerSpine=false){
    Result r;
    const auto& usage=shader.usage;
    corebones::Survey valid;
    if(auto why=corebones::verify(shader,source,model,mask,view,valid,&offsets)){r.state=why;return r;}
    if(trainerSpine && (model!=1010 || mask!=trainerMask)){r.state="trainer-layout";return r;}
    if(!world || !world->usable() || valid.matches!=(trainerSpine?8u:15u) || !usage.address ||
       usage.trace.address!=IndexBuffer || usage.trace.rowMask!=16 ||
       usage.trace.columns!=1 || usage.trace.fieldBits!=1){r.state="not-selector-only";return r;}
    r.selected=unsigned(offsets.instance);
    auto expression=conditional(*usage.address,r.selected);
    if(!expression){r.state="not-selector-only";return r;}
    uint64_t refs=0;
    for(auto bits:source.lanes) refs|=bits;
    r.tested=std::popcount(refs);
    for(unsigned n=0;n<2;++n){
        auto& c=r.cases[n];
        auto fields=offsets.fields;
        if(n!=r.selected && !field(n,fields[0])){c.status="missing-field";continue;}
        c.status="in-range";
        for(unsigned id=0;id<64;++id) if(refs&(1ull<<id)){
            unsigned lanes=0,byte=UINT32_MAX;
            for(unsigned k=0;k<4;++k) if(source.lanes[k]&(1ull<<id)) lanes|=1u<<k;
            corebones::NoWord unavailable;
            if(auto why=expression->evaluate(id,lanes,r.selected,fields,unavailable,c.index[id],byte)){
                c.status=why;break;
            }
            if(byte!=64 || c.index[id]>=view.range.size/sizeof(coreworld::Packed)){
                c.status="outside-cbv";break;
            }
        }
    }
    auto good=[&](unsigned n){return std::string_view(r.cases[n].status)=="in-range";};
    if(!good(r.selected)){
        r.state="selected-invalid";r.pose.ticket=source.ticket;
        r.pose.reason=r.cases[r.selected].status;
        return r;
    }
    r.state=!good(1-r.selected)?"other-unresolved":
        r.cases[0].index==r.cases[1].index?"same-references":"different-references";
    const auto& domain=shader.domain[r.selected];
    r.referenceProof=domain.proves(r.selected,good(1-r.selected) && r.cases[0].index==r.cases[1].index);
    auto reduced=shader;
    reduced.usage.address=expression;
    corebones::measure(r.pose,reduced,source,model,mask,view,world,read,&offsets);
    if(r.pose.world) for(unsigned j=0;j<4;++j)
        if((valid.matches&(1u<<j)) && r.pose.slots[j].index!=r.cases[r.selected].index[corebones::wanted[j]]){
            r.pose={};r.state="recheck-mismatch";r.referenceProof=false;break;
        }
    return r;
}
template<class Snapshot,size_t N>
inline void sample(std::shared_ptr<const Result>& out,api::device* device,const Snapshot& s,
                   const std::array<api::buffer_range,N>& ranges,
                   const std::array<api::descriptor_table,N>& tables,
                   const corebones::Source& source,uint64_t positive,const std::optional<Camera>& world,
                   const coreworld::SkinOffsets& offsets,bool trainerSpine=false){
    if(!coretables::buffers.enabled || !device || s.incomplete || !s.shader ||
       !s.shader->instanceWorld || !offsets.valid || !world || !source.ticket) return;
    const corevs::Buffer* b4=nullptr;
    for(auto& block:s.shader->buffers) if(block.reg==4 && !block.space){
        if(b4 || block.name!="cbInstanceData" || block.size!=416 || block.fields.size()!=1) return;
        auto& f=block.fields.front();
        if(f.name!="VC_InstanceData" || f.offset || f.kind!=D3D_SVC_STRUCT || f.size!=416 || f.elements!=2) return;
        b4=&block;
    }
    if(!b4) return;
    auto lookup=[&](int reg){
        coretables::View result{};
        for(unsigned i=0;i<N;++i) if((s.active&(1ull<<i)) && s.slots[i].reg==reg && !s.slots[i].space){
            auto& slot=s.slots[i];
            if(result.range.buffer.handle || !slot.table || slot.root>=N) return coretables::View{};
            result=coretables::lookup(device,tables[slot.root],slot.binding);
            if(!result.range.buffer.handle || result.life.expired() ||
               result.heap!=unsigned(api::memory_heap::upload) || result.capacity!=slot.capacity ||
               result.range.buffer.handle!=ranges[i].buffer.handle || result.range.offset!=ranges[i].offset ||
               result.range.size!=ranges[i].size) return coretables::View{};
        }
        return result;
    };
    auto fourth=lookup(4),fifth=lookup(5),tenth=lookup(10);
    if(fourth.life.expired() || fifth.life.expired() || tenth.life.expired()) return;
    auto field=[&](unsigned n,unsigned& word){
        return n<2 && !fourth.life.expired() &&
            coreworld::copyField(device,s,ranges,b4,208*n+64,4,&word) && !fourth.life.expired();
    };
    auto read=[&](uint64_t at,coreworld::Packed& value){
        if(fifth.life.expired() || at<fifth.range.offset ||
           !coreorigin::fits(fifth.range.size,at-fifth.range.offset,sizeof(value))) return false;
        void* ptr=nullptr;
        if(!device->map_buffer_region(fifth.range.buffer,at,sizeof(value),api::map_access::read_only,&ptr)) return false;
        if(ptr) std::memcpy(value.data(),ptr,sizeof(value));
        device->unmap_buffer_region(fifth.range.buffer);
        return ptr && !fifth.life.expired();
    };
    auto r=compare(*s.shader,source,s.model,positive,fifth,world,offsets,field,read,trainerSpine);
    auto stable=[&](int reg,const coretables::View& v){
        auto other=lookup(reg);
        return !other.life.expired() && !v.life.expired() &&
               !v.life.owner_before(other.life) && !other.life.owner_before(v.life);
    };
    if(!stable(4,fourth) || !stable(5,fifth) || !stable(10,tenth)) return;
    out=std::make_shared<Result>(std::move(r));
}
} // namespace ac6::corecompare
