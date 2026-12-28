#pragma once
#include <array>
#include <cstdint>
#include <string_view>

namespace ac6::garagedraw {
inline constexpr std::string_view sparkPixel="PS_VFX_SparkSingleTextureGlowLP.ppo.pdb";
// Debug names identify a pipeline family only. No identity persists across runs.
enum class Compute { Missing, Unnamed, Other, Vfx, Emit, Correct, StandardEmit, StandardEmitCorrect,
                     StandardY, StandardCorrectY, StandardForceY, StandardCorrectForceY };
constexpr Compute computeName(std::string_view label) noexcept {
    if(label.empty()) return Compute::Unnamed;
    if(label=="CS_VFX_SparkParticleEmitCorrect.cpo.pdb") return Compute::Emit;
    if(label=="CS_VFX_SparkParticleCorrect.cpo.pdb") return Compute::Correct;
    if(label=="CS_VFX_StandardParticleEmit.cpo.pdb") return Compute::StandardEmit;
    if(label=="CS_VFX_StandardParticleEmitCorrect.cpo.pdb") return Compute::StandardEmitCorrect;
    if(label=="CS_VFX_StandardParticleYurayura.cpo.pdb") return Compute::StandardY;
    if(label=="CS_VFX_StandardParticleCorrectYurayura.cpo.pdb") return Compute::StandardCorrectY;
    if(label=="CS_VFX_StandardParticleForceYurayura.cpo.pdb") return Compute::StandardForceY;
    if(label=="CS_VFX_StandardParticleCorrectForceYurayura.cpo.pdb") return Compute::StandardCorrectForceY;
    return label.starts_with("CS_VFX_")?Compute::Vfx:Compute::Other;
}
struct ComputeBinding { Compute kind{}; unsigned pso{}; };
// Separate histogram of the general VFX bindings at unknown indirect
// callbacks. This is not a dispatch/draw, emitter, or resource identity.
struct BoundFamilies {
    std::array<unsigned,11> ps{};
    std::array<unsigned,7> cs{};
    static constexpr unsigned pixel(std::string_view label) noexcept {
        constexpr std::string_view names[]{
            "PS_VFX_SingleTextureCheapAboveShadow.ppo.pdb",
            "PS_VFX_SingleTextureCheapDirLightAboveShadow.ppo.pdb",
            "PS_VFX_SingleTextureCheapGlowAboveShadow.ppo.pdb",
            "PS_VFX_SingleTextureCheapDirLightGlowAboveShadow.ppo.pdb",
            "PS_VFX_SingleTextureCheap.ppo.pdb",
            "PS_VFX_SingleTextureCheapDirLight.ppo.pdb",
            "PS_VFX_SingleTextureCheapGlow.ppo.pdb",
            "PS_VFX_SingleTextureCheapDirLightGlow.ppo.pdb",
            "PS_VFX_SingleTextureGlow.ppo.pdb",
            "PS_VFX_SingleTextureDirLightGlow.ppo.pdb"};
        for(unsigned i=0;i<10;++i)if(label==names[i])return i+1;
        return 0;
    }
    void add(const BoundFamilies& f) noexcept {
        for(unsigned i=0;i<ps.size();++i)ps[i]+=f.ps[i];
        for(unsigned i=0;i<cs.size();++i)cs[i]+=f.cs[i];
    }
};
struct Dispatches {
    unsigned calls{},indirect{},missing{},unnamed{},vfx{},emit{},correct{},sparkIndirect{};
    unsigned emitPso{},correctPso{},unknownIndirect{};
    // A bound pipeline at an unclassified ExecuteIndirect is context only,
    // never counted as an actual draw or dispatch. No GPU buffers inspected.
    unsigned vfxKinds{};
    std::array<unsigned,8> hints{};
    BoundFamilies general{};
    void unknown(ComputeBinding b,bool graphics,std::string_view ps) noexcept {
        ++unknownIndirect;
        unsigned hint=0;
        if(b.kind==Compute::Emit) hint=6;
        else if(b.kind==Compute::Correct) hint=7;
        else if(b.kind>=Compute::Vfx) hint=5;
        else if(b.kind==Compute::Other) hint=4;
        else if(b.kind==Compute::Missing && graphics && !ps.empty())
            hint=ps==sparkPixel?3:ps.starts_with("PS_VFX_")?2:1;
        ++hints[hint];
        if(hint==2)++general.ps[BoundFamilies::pixel(ps)];
        if(hint==5){
            const bool known=b.kind>=Compute::StandardEmit && b.kind<=Compute::StandardCorrectForceY;
            ++general.cs[known?1u+unsigned(b.kind)-unsigned(Compute::StandardEmit):0u];
        }
    }
    void note(ComputeBinding b,bool viaIndirect) noexcept {
        ++calls;indirect+=viaIndirect;
        switch(b.kind){
        case Compute::Missing: ++missing;return;
        case Compute::Unnamed: ++unnamed;return;
        case Compute::Other: return;
        case Compute::Emit: if(!emit++) emitPso=b.pso;break;
        case Compute::Correct: if(!correct++) correctPso=b.pso;break;
        default:
            vfxKinds|=1u<<unsigned(b.kind);
            ++vfx;return;
        }
        ++vfx;sparkIndirect+=viaIndirect;
    }
    void add(const Dispatches& d) noexcept {
        if(!emit) emitPso=d.emitPso;
        if(!correct) correctPso=d.correctPso;
        calls+=d.calls;indirect+=d.indirect;missing+=d.missing;unnamed+=d.unnamed;
        vfx+=d.vfx;emit+=d.emit;correct+=d.correct;sparkIndirect+=d.sparkIndirect;
        unknownIndirect+=d.unknownIndirect;
        vfxKinds|=d.vfxKinds;
        general.add(d.general);
        for(unsigned i=0;i<hints.size();++i)hints[i]+=d.hints[i];
    }
};
struct Anonymous {
    // Exclusive hints for PS records without an ILDN name. Missing code means
    // the callback provided no bytes, not proof of a depth-only draw.
    unsigned noCode{},dpt{},xy{},masked{},opaque{},blended{},unknown{};
    bool note(bool current,bool code,bool depthHint,bool xyHint,bool target,int mask,int blend) noexcept {
        if(!current) ++unknown;
        else if(!code) ++noCode;
        else if(depthHint) ++dpt;
        else if(xyHint) ++xy;
        else if(!target || mask<0 || mask>15) ++unknown;
        else if(!mask) ++masked;
        else if(!blend) ++opaque;
        else if(blend==1){++blended;return true;}
        else ++unknown;
        return false;
    }
    void add(const Anonymous& a) noexcept {
        noCode+=a.noCode;dpt+=a.dpt;xy+=a.xy;masked+=a.masked;
        opaque+=a.opaque;blended+=a.blended;unknown+=a.unknown;
    }
};
// CPU-only counts of submitted graphics commands. No resource access.
// A pipeline name is not an emitter identity. Indirect counts are calls,
// never a claim that the GPU actually emitted geometry.
struct SparkCensus {
    static constexpr std::string_view exact=sparkPixel;
    unsigned graphics{},filtered{},missing{},unnamed{},vfx{},spark{},excluded{},indirect{};
    struct First {
        unsigned list{},ordinal{},pso{},width{},height{},format{},kept{},indirect{};
    } first,firstBlend;
    Anonymous retained,rejected;
    Dispatches cs;
    unsigned vsVfx{},vsVfxExcluded{};
    bool observed() const noexcept {return graphics || cs.calls || cs.unknownIndirect;}
    void note(bool bound,std::string_view ps,bool kept,bool viaIndirect,unsigned ordinal,
              unsigned pso,unsigned width,unsigned height,unsigned format) noexcept {
        ++graphics;
        filtered+=!kept;
        if(!bound){++missing;return;}
        if(ps.empty()){++unnamed;return;}
        if(ps.starts_with("PS_VFX_")) ++vfx;
        if(ps!=exact) return;
        if(!spark) first={0,ordinal,pso,width,height,format,unsigned(kept),unsigned(viaIndirect)};
        ++spark;
        excluded+=!kept;
        indirect+=viaIndirect;
    }
    void add(const SparkCensus& s,unsigned list) noexcept {
        if(!firstBlend.ordinal && s.firstBlend.ordinal){firstBlend=s.firstBlend;firstBlend.list=list;}
        retained.add(s.retained);rejected.add(s.rejected);cs.add(s.cs);
        vsVfx+=s.vsVfx;vsVfxExcluded+=s.vsVfxExcluded;
        if(!spark && s.spark){first=s.first;first.list=list;}
        graphics+=s.graphics;filtered+=s.filtered;missing+=s.missing;unnamed+=s.unnamed;
        vfx+=s.vfx;spark+=s.spark;excluded+=s.excluded;indirect+=s.indirect;
    }
};
// Only a summary of the already sampled Present intervals. No new command
// recording, resource inspection or link between asynchronous queues.
struct SparkIntervals {
    struct Counts {
        unsigned graphics{},vfx{},spark{},filteredSpark{},blend{},dispatch{},csVfx{},emit{},correct{},unknown{};
        unsigned vfxKinds{};
        std::array<unsigned,8> hints{};
        BoundFamilies general{};
        static Counts from(const SparkCensus& s) noexcept {
            return {s.graphics,s.vfx,s.spark,s.excluded,s.retained.blended+s.rejected.blended,
                    s.cs.calls,s.cs.vfx,s.cs.emit,s.cs.correct,s.cs.unknownIndirect,s.cs.vfxKinds,s.cs.hints,s.cs.general};
        }
    };
    struct Sample {
        unsigned frame{},present{};
        std::int64_t qpc{};
        Counts display,other;
    };
    std::array<Sample,12> samples{};
    unsigned used{};
    void append(unsigned frame,unsigned present,std::int64_t qpc,const SparkCensus& display,
                const SparkCensus& other) noexcept {
        if(!frame || !present || qpc<=0 || used==samples.size())return;
        samples[used++]={frame,present,qpc,Counts::from(display),Counts::from(other)};
    }
};
} // namespace ac6::garagedraw
