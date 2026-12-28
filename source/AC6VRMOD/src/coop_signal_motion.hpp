#pragma once
#include "coop_signal.hpp"

namespace ac6::armtrace {
// A local adapter may expose a verified, separable four-channel joint
// control in radians. These are NOT arbitrary Euler rotations from a mesh.
// Shoulder controls can be permuted and mirrored. Elbow flexion stays on
// channel 3. Unsupported skeletons simply retain the current base pose.
struct SignalMotion {
    using Id=CoopLobby::Id;
    using Revision=actor_identity::Revision;
    using Animation=std::array<Angles,2>;
    struct Calibration {
        Revision revision;
        Id machine{},skeleton{},binding{};
        unsigned side{};
        std::array<unsigned,4> channel{};
        Angles sign{},zero{};
        bool matches(const Signals::Skeleton& target,unsigned index,const Angles& base) const {
            if(index>=target.rigs.size()) return false;
            const auto& rig=target.rigs[index];
            if(revision!=target.revision || machine!=target.machine || skeleton!=target.instance ||
               binding!=rig.binding || side!=index || channel[3]!=3 || !rig.valid() ||
               !detail::valid(base) || !detail::valid(zero)) return false;
            unsigned used=0;
            for(unsigned i=0;i<4;++i){
                unsigned k=channel[i];
                if(k>=4 || (used&(1u<<k)) || std::abs(sign[i])!=1.f ||
                   std::abs(base[k]-(zero[i]+sign[i]*rig.current[i]))>.0001f) return false;
                used|=1u<<k;
            }
            return true;
        }
    };
    struct Result {Animation pose;unsigned applied{};};
    // No previous output as input. Consume under the same scene read as
    // project(), on the named skeleton only, before normal hand animation.
    static Result compose(Signals& signals,Id peer,Revision current,const Signals::Scene& scene,
                          Signals::Skeleton target,const std::array<Calibration,2>& axes,
                          const Animation& base){
        auto rigs=target.rigs;
        for(unsigned i=0;i<2;++i) if(!axes[i].matches(target,i,base[i])) rigs[i]={};
        if(target.rigs[0].binding==target.rigs[1].binding) rigs={};
        target.rigs=rigs;
        Signals::Layer layer;
        signals.project(peer,current,scene,target,layer);
        Result out{base};
        for(unsigned i=0;i<2;++i){
            if(!layer.joints[i]) continue;
            const auto& map=axes[i];
            Angles native{};
            for(unsigned j=0;j<4;++j)
                native[map.channel[j]]=map.zero[j]+map.sign[j]*(*layer.joints[i])[j];
            if(!detail::valid(native)) continue; // never wrap across an unknown joint stop
            out.pose[i]=native;
            out.applied|=1u<<i;
        }
        return out;
    }
};
} // namespace ac6::armtrace
