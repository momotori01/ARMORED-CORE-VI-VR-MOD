#pragma once
#include "coop_mission.hpp"
#include <cmath>
#include <set>
#include <vector>

namespace ac6 {
// Local host only. One complete, independently verified group per command.
// Logical source identities persist across the two forms of one encounter.
// They are not physical actor handles, party IDs or network packet fields.
class CoopMissionDifficulty {
    friend class CoopMissionRelay;
    using M=CoopMission;
    using Id=M::Id;
public:
    enum class Role { Unknown, Enemy, SinglePhase, TwoPhase, IceWorm,
                      Player, Ally, Escort, Obstacle, WormPart };
    enum class Origin { Unknown, NativeBase, Replica, Adjusted };
    struct Source {
        Id original{};
        Role role{};
        Origin origin{};
        unsigned phase{}; // 0 for waves, otherwise the confirmed form
        float baseDurability{},baseStaggerResistance{};
    };
    struct Group {
        M::Attempt attempt{};
        Id sequence{},ordinal{};
        M::Action action{};
        bool complete{};
        std::span<const Source> sources;
    };
    struct Target {
        Id original;
        unsigned phase,total,additional;
        // Absolute native-form values for each slot, never multipliers.
        float durability,staggerResistance;
    };
    using Plan=std::vector<Target>;
private:
    std::optional<M::Command> pending;
    std::set<Id> issued;
    Id firstForm{};

    void observe(const M::Command& command){
        if(command.action!=M::Action::ScaleWave && command.action!=M::Action::StartSecond)
            firstForm=0;
        if(command.copies) pending=command;
    }

    // No partial claims. Invalid input can be corrected within this step.
    std::optional<Plan> claim(const Group& group){
        if(!pending || !group.complete || group.attempt!=pending->attempt ||
           group.sequence!=pending->sequence || group.ordinal!=pending->ordinal ||
           group.action!=pending->action) return {};
        const auto& c=*pending;
        const bool second=c.action==M::Action::StartSecond;
        const unsigned phase=!c.boss?0u:second?2u:1u;
        const Role expected=!c.boss?Role::Enemy:*c.boss==M::Boss::TwoPhase?Role::TwoPhase:
                            *c.boss==M::Boss::IceWorm?Role::IceWorm:Role::SinglePhase;
        std::set<Id> seen,originals;
        Plan result;
        for(const auto& source:group.sources){
            // A protected object cannot simultaneously be an enemy.
            // Replicas may share the original's identity but never its authority.
            if(source.origin!=Origin::Replica && source.original &&
               !seen.insert(source.original).second) return {};
            switch(source.role){
            case Role::Player:case Role::Ally:case Role::Escort:
            case Role::Obstacle:case Role::WormPart: continue;
            case Role::Enemy:case Role::SinglePhase:case Role::TwoPhase:case Role::IceWorm: break;
            default:return {};
            }
            if(source.origin==Origin::Replica) continue;
            // Ordinary adds and a simultaneous boss use distinct commands.
            if(c.boss ? source.role==Role::Enemy : source.role!=Role::Enemy) continue;
            const Id id=source.original;
            if(source.role!=expected || source.origin!=Origin::NativeBase ||
               !id || source.phase!=phase ||
               (second?id!=firstForm:issued.contains(id))) return {};
            originals.insert(id);
            const float durability=source.baseDurability*c.durability;
            const float resistance=source.baseStaggerResistance*c.staggerResistance;
            if(!(durability>0 && resistance>0) || !std::isfinite(durability) ||
               !std::isfinite(resistance)) return {};
            // The second form replaces each already assigned boss slot.
            result.push_back({id,phase,c.copies,second?0u:c.copies-1,durability,resistance});
        }
        if(result.empty() || (c.boss && result.size()!=1)) return {};
        if(c.action==M::Action::StartBoss && c.boss==M::Boss::TwoPhase)
            firstForm=result[0].original;
        if(!second) issued.merge(originals);
        pending.reset();
        return result;
    }
};
} // namespace ac6
