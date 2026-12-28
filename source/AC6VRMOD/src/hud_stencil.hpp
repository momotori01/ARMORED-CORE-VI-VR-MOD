#pragma once
#include <reshade.hpp>
#include <cstdint>
#include <cstdio>

namespace ac6::passes::hudtrace {
namespace stencil {
namespace api=reshade::api;

// D3D12 references belong to the command list, not the PSO. In particular
// never substitute the placeholder references in ReShade's pipeline desc.
struct References {
    int16_t front=-1,back=-1;
    void observe(unsigned count,const api::dynamic_state* states,const uint32_t* values){
        if(!states || !values){*this={};return;}
        References next;
        bool changed=false;
        for(unsigned i=0;i<count;++i){
            auto state=states[i];
            using D=api::dynamic_state;
            if(state!=D::front_stencil_reference_value && state!=D::back_stencil_reference_value) continue;
            changed=true;
            auto& ref=state==D::front_stencil_reference_value?next.front:next.back;
            ref=values[i]<=255?int16_t(values[i]):int16_t(-1);
        }
        // A single-face event cannot prove what happened to the other face.
        if(changed) *this=next;
    }
};
struct Face {
    int func=-1,fail=-1,depthFail=-1,pass=-1,readMask=-1,writeMask=-1;
    bool valid() const {
        return unsigned(func)<=7 && unsigned(fail)<=7 && unsigned(depthFail)<=7 &&
            unsigned(pass)<=7 && unsigned(readMask)<=255 && unsigned(writeMask)<=255;
    }
    bool modifies() const {
        const int keep=int(api::stencil_op::keep);
        return writeMask && (fail!=keep || depthFail!=keep || pass!=keep);
    }
    bool compares() const {
        return readMask && func!=int(api::compare_op::always) && func!=int(api::compare_op::never);
    }
    void write(FILE* f,int ref) const{
        std::fprintf(f,"\t%d\t%d\t%d\t%d\t%d\t%d\t%d",func,fail,depthFail,pass,readMask,writeMask,ref);
    }
};
struct Pipeline {
    Face front,back;
    int enable=-1,depthEnable=-1,depthFunc=-1,colorMask=-1;
    void depth(const api::depth_stencil_desc& ds){
        enable=ds.stencil_enable;
        depthEnable=ds.depth_enable;
        depthFunc=int(ds.depth_func);
        front={int(ds.front_stencil_func),int(ds.front_stencil_fail_op),int(ds.front_stencil_depth_fail_op),
               int(ds.front_stencil_pass_op),ds.front_stencil_read_mask,ds.front_stencil_write_mask};
        back={int(ds.back_stencil_func),int(ds.back_stencil_fail_op),int(ds.back_stencil_depth_fail_op),
              int(ds.back_stencil_pass_op),ds.back_stencil_read_mask,ds.back_stencil_write_mask};
    }
    void blend(const api::blend_desc& desc){
        auto mask=desc.render_target_write_mask[0];
        colorMask=mask<=15?int(mask):-1;
    }
    // Conservative PSO properties only. Non-KEEP may not execute. A zero
    // comparison flag says nothing about read/modify/write ops or other hazards.
    int opWrite() const{
        if(!enable) return 0;
        if(enable!=1 || !front.valid() || !back.valid()) return -1;
        return front.modifies() || back.modifies();
    }
    int compareRead() const{
        if(!enable) return 0;
        if(enable!=1 || !front.valid() || !back.valid()) return -1;
        return front.compares() || back.compares();
    }
    void write(FILE* f,References refs) const{
        std::fprintf(f,"\t%d\t%d\t%d\t%d",enable,depthEnable,depthFunc,colorMask);
        front.write(f,refs.front);back.write(f,refs.back);
        std::fprintf(f,"\t%d\t%d",opWrite(),compareRead());
    }
};
} // namespace stencil
} // namespace ac6::passes::hudtrace
