#pragma once
#include "coop_numbers.hpp"
#include <array>
#include <cstdint>
#include <initializer_list>
#include <span>

namespace ac6 {

// Host-side rules. Only the local simulation calls this class. The eventual
// adapter must authenticate the caller and validate game events and inventory.
class CoopSession {
public:
    using Id=std::uint64_t;
    struct Pilot {
        Id id{},loadout{}; // opaque reference to this pilot's sortie configuration
        unsigned kits{};
        bool ready{},down{};
        Id shutdown{};     // increments on each down, never on duplicate events
        Id lastAttempt{};  // completed starter presses within this shutdown
        // REBOOT READY confirmed by the host for this shutdown number, and the
        // ally whose presence completed it (coop_reboot.hpp). 0: standing by.
        Id standby{},rescuer{};
    };
    enum class Action { Down, RepairUsed, RestartComplete };
    struct Event {
        Action action;
        Id pilot,shutdown;
        Id value{}; // RepairUsed: kits before use. RestartComplete: attempt (1-based).
    };
    // donor: the rescuer of the REBOOT STANDBY. kitsLeft: the restarted
    // pilot's own repair kits, unchanged by the restart (none are consumed).
    struct Revival {
        Id pilot,shutdown,donor;
        unsigned kitsLeft;
        bool operator==(const Revival&) const =default;
    };
    struct Recovery {
        std::array<Revival,4> revived{};
        unsigned count{};
        bool accepted{};
    };
    struct Scale {
        unsigned enemies,bosses;
        float durability,staggerResistance;
    };
    enum class Boss { SinglePhase, TwoPhase, IceWorm };
    enum class Progress { Ignored, Waiting, StartSecond, Complete };

    explicit CoopSession(Id owner){
        pilots[0].id=owner;
        count=owner?1u:0u;
    }
    unsigned size() const {return count;}
    Id mission() const {return selected;}
    Id revision() const {return plan;}
    bool deployed() const {return active;}
    Id participant(unsigned slot) const {return slot<count?pilots[slot].id:0;}
    const Pilot* pilot(Id id) const {
        for(unsigned i=0;i<count;++i) if(pilots[i].id==id) return &pilots[i];
        return nullptr;
    }

    // The friend and invitation results come from the trusted host adapter.
    // There is deliberately no public matchmaking or mid-mission join.
    bool admit(Id caller,Id guest,bool friendConfirmed,bool invitedByHost){
        if(active || !host(caller) || !guest || !friendConfirmed || !invitedByHost ||
           count==pilots.size() || pilot(guest)) return false;
        pilots[count++]={guest};
        revise();
        return true;
    }
    bool leave(Id guest){
        if(active || host(guest)) return false;
        for(unsigned i=1;i<count;++i) if(pilots[i].id==guest){
            pilots[i]=pilots[--count];
            pilots[count]={};
            revise();
            return true;
        }
        return false;
    }
    bool selectMission(Id caller,Id missionId){
        if(active || !host(caller) || !missionId) return false;
        if(selected!=missionId){selected=missionId;revise();}
        return true;
    }
    bool equip(Id caller,Id loadout,unsigned kits){
        Pilot* p=find(caller);
        if(active || !p || !loadout) return false;
        if(p->loadout!=loadout || p->kits!=kits){
            p->loadout=loadout;
            p->kits=kits;
            revise();
        }
        return true;
    }
    bool setReady(Id guest,Id expectedPlan,bool value){
        Pilot* p=find(guest);
        if(active || !selected || plan!=expectedPlan || !p || !p->loadout || host(guest)) return false;
        p->ready=value;
        return true;
    }
    bool canLaunch() const {
        if(active || !selected || count<2 || !pilots[0].loadout) return false;
        for(unsigned i=1;i<count;++i) if(!pilots[i].ready) return false;
        return true;
    }
    // The host pressing Sortie supplies the final ready vote. Freeze the plan
    // until returnToGarage so late events cannot mutate a subsequent sortie.
    bool launch(Id caller,Id expectedPlan){
        if(!host(caller) || plan!=expectedPlan || !canLaunch()) return false;
        active=true;
        return true;
    }
    bool returnToGarage(Id caller,Id sortie){
        if(!host(caller) || !live(sortie)) return false;
        active=false;
        lastTick=0;
        selected=0;
        battle={};
        for(auto& p:pilots) p=Pilot{p.id}; // obtain fresh gear and kits next sortie
        revise();
        return true;
    }
    Scale scale(Boss kind) const {return scaleFor(count,kind);}

    // Use the preceding shutdown number for a down event and the new number
    // for a completed cockpit restart.
    bool knockOut(Id sortie,Id id,Id previous){
        auto* p=find(id);
        if(!live(sortie) || !p || p->down || p->shutdown!=previous) return false;
        p->down=true;
        p->lastAttempt=0;
        p->standby=p->rescuer=0;
        ++p->shutdown;
        return true;
    }
    // Host simulation only: its own RebootStandby for this pilot reached
    // READY with `rescuer` (an ally that is not down) nearby. Latches until
    // the next shutdown. Never from a packet.
    bool standby(Id sortie,Id id,Id shutdown,Id rescuer){
        auto* p=find(id);
        auto* ally=find(rescuer);
        if(!live(sortie) || !p || !p->down || p->shutdown!=shutdown) return false;
        if(p->standby==shutdown) return true; // the first rescuer keeps the credit
        if(!ally || ally==p || ally->down) return false;
        p->standby=shutdown;
        p->rescuer=rescuer;
        return true;
    }
    // A restart needs the READY of this shutdown. It consumes no repair kit,
    // neither the rescuer's nor the pilot's own.
    bool restart(Id sortie,Id id,Id shutdown,Id donor){
        auto* p=find(id);
        if(!live(sortie) || !p || !p->down || p->shutdown!=shutdown ||
           p->standby!=shutdown || !donor || donor!=p->rescuer) return false;
        p->down=false;
        return true;
    }

    // One complete, authenticated batch per host simulation tick. Use the
    // opening state when interpreting every event, regardless of arrival order.
    Recovery resolve(Id sortie,Id tick,std::span<const Event> events){
        return resolveBatch(sortie,tick,events,{});
    }

private:
    Recovery resolveBatch(Id sortie,Id tick,std::span<const Event> events,
                          std::span<const Event> restarts){
        Recovery result{};
        if(!live(sortie) || tick<=lastTick) return result;
        lastTick=tick;
        result.accepted=true;
        struct Pending {bool down{},used{};Id attempt{};};
        std::array<Pending,4> pending{};
        // Fold the mission inbox into the same opening state. In particular,
        // a newly downed donor cannot be charged by an earlier restart packet.
        for(auto batch:{events,restarts}) for(const auto& e:batch){
            auto* p=find(e.pilot);
            if(!p || p->shutdown!=e.shutdown) continue;
            auto& action=pending[p-pilots.data()];
            if(p->down){
                if(e.action==Action::RestartComplete && e.value>p->lastAttempt &&
                   e.value>action.attempt) action.attempt=e.value;
            }else if(e.action==Action::Down) action.down=true;
            else if(e.action==Action::RepairUsed && p->kits && p->kits==e.value) action.used=true;
        }
        // Reconcile actual personal kit use first, then new downs.
        for(unsigned i=0;i<count;++i){
            auto& p=pilots[i];
            if(pending[i].used) --p.kits;
            if(pending[i].down) knockOut(sortie,p.id,p.shutdown);
        }
        for(unsigned i=0;i<count;++i){
            auto& p=pilots[i];
            if(!pending[i].attempt) continue;
            // A press before REBOOT READY fails and does not become a success
            // when READY arrives later. A new press has its own number.
            p.lastAttempt=pending[i].attempt;
            if(restart(sortie,p.id,p.shutdown,p.rescuer))
                result.revived[result.count++]={p.id,p.shutdown,p.rescuer,p.kits};
        }
        return result;
    }

public:
    // Encounter ordinals increase within a sortie. Masks refer to stable,
    // zero-based spawn slots, never the order of incoming death events.
    bool beginBoss(Id sortie,Id ordinal,Boss kind){
        return live(sortie) && battle.begin(ordinal,kind,scale(kind).bosses);
    }
    Progress defeat(Id sortie,Id ordinal,unsigned stage,unsigned slot){
        return live(sortie)?battle.defeat(ordinal,stage,slot):Progress::Ignored;
    }

private:
    friend class CoopLobby;
    friend class CoopMission;
    // One set of rules for the local lobby, host timeline and guest replay.
    // The guest needs neither a synthetic session nor another pilot's gear.
    static Scale scaleFor(unsigned players,Boss kind){
        const unsigned copies=coopnumbers::of(coopnumbers::table.copies,players,1u);
        const float factor=coopnumbers::of(coopnumbers::table.addedAp,players,1.f);
        return {copies,kind==Boss::IceWorm?1u:copies,factor,factor};
    }
    struct Encounter {
        Id ordinal{};
        Boss boss{};
        unsigned phase{},remaining{},copies{};
        bool begin(Id number,Boss kind,unsigned total){
            if(phase || number<=ordinal) return false;
            ordinal=number;
            boss=kind;
            copies=total;
            phase=1;
            remaining=(1u<<copies)-1u;
            return true;
        }
        Progress defeat(Id number,unsigned stage,unsigned slot){
            if(number!=ordinal || !phase || phase!=stage ||
               slot>=copies || !(remaining&(1u<<slot))) return Progress::Ignored;
            remaining&=~(1u<<slot);
            if(remaining) return Progress::Waiting;
            if(phase==1 && boss==Boss::TwoPhase){
                phase=2;
                remaining=(1u<<copies)-1u;
                return Progress::StartSecond;
            }
            phase=0;
            return Progress::Complete;
        }
    } battle;
    // Only after the lobby validates the complete before/after pair.
    bool resupply(Id sortie,Id previous,Id tick,const std::array<unsigned,4>& kits){
        if(!live(sortie) || !previous || lastTick!=previous || tick<=previous) return false;
        for(unsigned i=0;i<count;++i) pilots[i].kits=kits[i];
        lastTick=tick;
        return true;
    }
    std::array<Pilot,4> pilots{};
    unsigned count{};
    Id selected{},plan{1},lastTick{};
    bool active{};
    Pilot* find(Id id){
        for(unsigned i=0;i<count;++i) if(pilots[i].id==id) return &pilots[i];
        return nullptr;
    }
    bool host(Id caller) const {return caller && caller==pilots[0].id;}
    bool live(Id sortie) const {return active && sortie==plan;}
    void revise(){
        ++plan;
        for(auto& p:pilots) p.ready=false;
    }
};
} // namespace ac6
