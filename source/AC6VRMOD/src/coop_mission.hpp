#pragma once
#include "coop_lobby.hpp"

namespace ac6 {

// One host simulation thread, one controller per lobby. Facts are labelled
// at capture, before delivery can reorder them. No guest or raw game IDs.
class CoopMission {
public:
    using Id=CoopSession::Id;
    using Boss=CoopSession::Boss;
    struct Attempt {
        Id lobby{},session{},sortie{},mission{},number{};
        bool operator==(const Attempt&) const=default;
    };
    enum class Kind {
        Unknown=0, Wave=1, SinglePhase=2, TwoPhase=3, IceWorm=4, Defeat=5, WormFinal=6, Cleared=7
    };
    struct Event {
        Id sequence{};
        Kind kind{};
        Id ordinal{}; // wave number or encounter number, separate series
        unsigned stage{},slot{}; // Defeat only, stage 1/2 and zero-based slot
        bool operator==(const Event&) const=default;
    };
    enum class View { Loading, Movie, Playing };
    enum class Action { ScaleWave, StartBoss, StartSecond, EncounterComplete, MissionComplete };
    struct Command {
        Attempt attempt;
        Id sequence,ordinal;
        Action action;
        std::optional<Boss> boss;
        unsigned copies; // total including original, zero for completion
        float durability,staggerResistance;
    };
    enum class Delivery { Queued, Duplicate, Rejected, Full, Conflict };
    enum class State { Idle, Active, Aborted, Complete, Detached, NeedsSync };
    enum class Supply { Ignored, Aligned, Mismatch };
    struct Resupply {
        Attempt attempt;
        CoopLobby::Roster roster;
        CoopLobby::Status before,after;
    };
    // A completed starter press observed locally by the host. The recovery
    // tick and its opening state are local, never supplied by the guest.
    struct Restart {
        Attempt attempt;
        Id beforeTick{},tick{},pilot{},shutdown{},press{};
    };
    struct SupplySource {
        virtual ~SupplySource()=default;
        // Read a completed supply from the local host simulation only.
        virtual std::optional<Resupply> read() noexcept=0;
    };
    static constexpr unsigned window=64;
    class GuestProgress;
    // Valid only for this particular host step. Includes consumed no-ops so
    // that missing facts and partial defeats cannot be skipped on a guest.
    class ProgressBatch {
        friend class CoopMission;
        Attempt run{};
        CoopLobby::Roster roster{};
        unsigned size{};
        bool terminal{};
        std::array<Event,window> facts{};
    public:
        Attempt attempt() const {return run;}
        unsigned players() const {return roster.count;}
        bool publishable(const CoopLobby& room,const CoopMission& host) const {
            if(!size || run!=host.run || room.lobbyId()!=run.lobby || room.roster()!=roster ||
               room.session().mission()!=run.mission || room.missionAttempt()!=run.number) return false;
            if(host.state==State::Complete) return terminal;
            return host.state==State::Active && host.next==facts[size-1].sequence+1;
        }
        std::span<const Event> events() const {return {facts.data(),size};}
    };

    // A host-confirmed checkpoint reload supersedes even a missing event or
    // a deferred movie. Replaying the same begin must never reset a battle.
    // Borrow the lobby for each call, as the invitation owner can release it.
    bool begin(CoopLobby& room,const Attempt& a){
        const auto roster=room.roster();
        if(!a.number || !roster || room.lobbyId()!=a.lobby || roster->sessionId!=a.session ||
           roster->sortie!=a.sortie || room.session().mission()!=a.mission ||
           (run.lobby && a.lobby!=run.lobby)) return false;
        if(a.session==run.session){
            if((state!=State::Active && state!=State::Aborted) || a.number<=run.number ||
               a.mission!=run.mission || *roster!=bound || !sync(room)) return false;
        }else if(a.session<=run.session || a.sortie<=run.sortie ||
                 room.bossPath!=CoopLobby::BossPath::Unused) return false;
        room.bossPath=CoopLobby::BossPath::Mission;
        room.checkpoint=a.number;
        discard(State::Active);
        run=a;
        bound=*roster;
        next=1;
        // Recovery ticks belong to the sortie, not to the checkpoint.
        observed=room.status();
        lastSupply=observed?observed->tick:0;
        return true;
    }
    bool abort(const Attempt& a){
        if(state!=State::Active || a!=run) return false;
        discard(State::Aborted);
        return true;
    }
    State status() const {return state;}
    // Also call on roster changes when no simulation update will follow.
    bool sync(const CoopLobby& room){
        if(!run.lobby || room.lobbyId()!=run.lobby ||
           state==State::Complete || state==State::Detached) return false;
        auto roster=room.roster();
        if(roster && roster->sessionId<run.session) return false;
        if(roster && *roster==bound && room.missionAttempt()<run.number) return false;
        if(!roster || *roster!=bound || room.session().mission()!=run.mission ||
           room.bossPath!=CoopLobby::BossPath::Mission || room.missionAttempt()!=run.number){
            discard(State::Detached);
            return false;
        }
        auto now=room.status();
        if(observed && (!now || now->tick<observed->tick ||
           (now->tick==observed->tick && now!=observed))) return false;
        if(observed!=now) inbox={};
        observed=now;
        return true;
    }
    bool current(const CoopLobby& room,const Attempt& a){
        return a==run && sync(room) && state==State::Active;
    }
    Id nextSequence() const {return next;}

    // One inbox for the next host batch, never exported as unscoped events.
    bool queueRestart(const CoopLobby& room,Id sender,const Restart& verified){
        if(!current(room,verified.attempt) || !observed || verified.beforeTick!=observed->tick ||
           verified.tick<=verified.beforeTick || !verified.shutdown || !verified.press ||
           !room.participant(sender,verified.pilot,run.session,run.sortie)) return false;
        const auto* p=room.session().pilot(verified.pilot);
        if(!p || !p->down || p->shutdown!=verified.shutdown || verified.press<=p->lastAttempt)
            return false;
        if(inbox.size && inbox.tick!=verified.tick) return false;
        for(unsigned i=0;i<inbox.size;++i){
            auto& e=inbox.events[i];
            if(e.pilot!=verified.pilot) continue;
            if(e.value>=verified.press) return false;
            e.value=verified.press;
            return true;
        }
        if(inbox.size==inbox.events.size()) return false;
        inbox.tick=verified.tick;
        inbox.events[inbox.size++]={CoopSession::Action::RestartComplete,
                                     verified.pilot,verified.shutdown,verified.press};
        return true;
    }

    // The host's own REBOOT STANDBY of `pilot` reached READY in this attempt.
    bool standby(CoopLobby& room,const Attempt& a,Id pilot,Id shutdown,Id rescuer){
        return current(room,a) && room.standby(a.session,a.sortie,pilot,shutdown,rescuer);
    }

    // Only verified host events captured in this attempt. A late repair or
    // restart may otherwise still match the same sortie and shutdown number.
    CoopSession::Recovery resolve(CoopLobby& room,const Attempt& a,Id tick,
                                  std::span<const CoopSession::Event> verified){
        if(a!=run || !sync(room) || (state!=State::Active &&
           !(state==State::NeedsSync && verified.empty()))) return {};
        std::span<const CoopSession::Event> restarts;
        if(tick==inbox.tick) restarts={inbox.events.data(),inbox.size};
        auto result=room.resolveBatch(a.session,a.sortie,tick,verified,restarts);
        if(result.accepted){
            inbox={};
            observed=room.status();
            supplied.reset();
        }
        return result;
    }

    // A supply is a separate, ordered update after any repairs or revivals.
    // A callback may request a fresh read but cannot specify the new counts.
    bool resupply(CoopLobby& room,const Attempt& a,SupplySource& source){
        if(!current(room,a) || !observed) return false;
        auto event=source.read();
        if(!event || event->attempt!=a || event->roster!=bound ||
           !current(room,a) || observed!=event->before ||
           !room.resupply(a.session,a.sortie,event->before,event->after)) return false;
        observed=event->after;
        inbox={};
        lastSupply=event->after.tick;
        supplied=event;
        return true;
    }
    std::optional<Resupply> supplyNotice(const CoopLobby& room) const {
        if(!supplied || state!=State::Active || room.lobbyId()!=run.lobby ||
           room.session().mission()!=run.mission || room.missionAttempt()!=run.number || room.roster()!=bound ||
           room.status()!=supplied->after) return {};
        return supplied;
    }

    // Compare a fresh, independent host read after resolve. Never write kits
    // into a shadow inventory or reinterpret a guest packet as a resupply.
    Supply confirmResupply(const CoopLobby& room,const Attempt& a,
                           const CoopLobby::Status& verified){
        if(a!=run || !sync(room) || (state!=State::Active && state!=State::NeedsSync))
            return Supply::Ignored;
        if(!observed || verified.tick!=observed->tick || verified.tick<=lastSupply)
            return Supply::Ignored;
        lastSupply=verified.tick;
        if(verified!=*observed){
            discard(State::NeedsSync);
            return Supply::Mismatch;
        }
        // Reconciliation allows a new confirmed checkpoint, never a replay
        // of commands from before the mismatch.
        if(state==State::NeedsSync) state=State::Aborted;
        return Supply::Aligned;
    }

    Delivery submit(const CoopLobby& room,const Attempt& a,const Event& e){
        return current(room,a)?offer(e):Delivery::Rejected;
    }

    // Independent local confirmation only, never the ordinary delivery path.
    bool recheck(const CoopLobby& room,const Attempt& a,const Event& verified){
        if(!current(room,a) || !verified.sequence || !valid(verified)) return false;
        auto& cell=queue[verified.sequence%window];
        if(cell.sequence!=verified.sequence || cell.kind!=Kind::Unknown) return false;
        cell=verified;
        return true;
    }

    // Supply the current host view, even on ticks with no new facts. Stop
    // after one command so the next tick can observe a resulting camera cut.
    std::optional<Command> step(const CoopLobby& room,const Attempt& a,Id tick,View view,
                                ProgressBatch* consumed=nullptr){
        if(consumed) consumed->size=0;
        if(!current(room,a)) return {};
        if(consumed){
            consumed->run=run;
            consumed->roster=bound;
        }
        auto command=advance(tick,view,consumed);
        if(consumed) consumed->terminal=state==State::Complete;
        return command;
    }

private:
    Delivery offer(const Event& e){
        if(!e.sequence || !valid(e)) return Delivery::Rejected;
        if(e.sequence<next) return Delivery::Duplicate;
        if(e.sequence-next>=window) return Delivery::Full;
        auto& cell=queue[e.sequence%window];
        if(cell.sequence){
            if(cell==e) return Delivery::Duplicate;
            cell={e.sequence,Kind::Unknown}; // a retransmission cannot settle a conflict
            return Delivery::Conflict;
        }
        cell=e;
        return Delivery::Queued;
    }

    std::optional<Command> advance(Id tick,View view,ProgressBatch* consumed){
        if(tick<=lastTick) return {};
        lastTick=tick;
        if(view!=View::Playing) return {};
        while(queue[next%window].kind!=Kind::Unknown){
            const Event e=queue[next%window];
            queue[next%window]={};
            if(consumed) consumed->facts[consumed->size++]=e;
            auto command=apply(e);
            ++next;
            if(command && command->action==Action::MissionComplete) discard(State::Complete);
            else if(!next) discard(State::Aborted);
            if(command || state!=State::Active) return command;
        }
        return {};
    }

    Attempt run{};
    CoopLobby::Roster bound{};
    std::optional<CoopLobby::Status> observed;
    std::optional<Resupply> supplied;
    struct Inbox {
        std::array<CoopSession::Event,3> events{};
        unsigned size{};
        Id tick{};
    } inbox;
    // Private boss state only. The live lobby owns pilots, kits and recovery.
    CoopSession::Encounter battle{};
    std::optional<Boss> activeBoss;
    std::array<Event,window> queue{};
    Id next{},lastTick{},lastWave{},lastSupply{};
    State state{};

    void discard(State reason){
        state=reason;
        inbox={};
        supplied.reset();
        queue={};
        battle={};
        activeBoss.reset();
        next=lastTick=lastWave=0;
        if(reason==State::Complete || reason==State::Detached){
            bound={};
            observed.reset();
            lastSupply=0;
        }
    }
    static bool valid(const Event& e){
        switch(e.kind){
        case Kind::Cleared: return !e.ordinal && !e.stage && !e.slot;
        case Kind::Defeat: return e.ordinal && (e.stage==1 || e.stage==2);
        case Kind::Wave: case Kind::SinglePhase: case Kind::TwoPhase:
        case Kind::IceWorm: case Kind::WormFinal:
            return e.ordinal && !e.stage && !e.slot;
        default: return false;
        }
    }
    std::optional<Command> apply(const Event& e){
        using Progress=CoopSession::Progress;
        auto emit=[&](Action action,std::optional<Boss> boss={}){
            auto scale=CoopSession::scaleFor(bound.count,boss.value_or(Boss::SinglePhase));
            unsigned copies=action==Action::ScaleWave?scale.enemies:
                (action==Action::StartBoss || action==Action::StartSecond)?scale.bosses:0u;
            return Command{run,e.sequence,e.ordinal,action,boss,copies,
                           scale.durability,scale.staggerResistance};
        };
        switch(e.kind){
        case Kind::Wave:
            if(e.ordinal<=lastWave) return {};
            lastWave=e.ordinal;
            return emit(Action::ScaleWave);
        case Kind::SinglePhase: case Kind::TwoPhase: case Kind::IceWorm:{
            Boss kind=e.kind==Kind::IceWorm?Boss::IceWorm:
                      e.kind==Kind::TwoPhase?Boss::TwoPhase:Boss::SinglePhase;
            if(!battle.begin(e.ordinal,kind,CoopSession::scaleFor(bound.count,kind).bosses)) return {};
            activeBoss=kind;
            return emit(Action::StartBoss,kind);
        }
        case Kind::Defeat: case Kind::WormFinal:{
            // Ordinary deaths (including temporary worm targets) cannot
            // substitute for the verified end of the scripted encounter.
            bool final=e.kind==Kind::WormFinal;
            if(!activeBoss || final!=(*activeBoss==Boss::IceWorm)) return {};
            auto progress=battle.defeat(e.ordinal,final?1u:e.stage,e.slot);
            if(progress==Progress::StartSecond)
                return emit(Action::StartSecond,activeBoss);
            if(progress!=Progress::Complete) return {};
            auto result=emit(Action::EncounterComplete,activeBoss);
            activeBoss.reset();
            return result;
        }
        case Kind::Cleared:
            if(activeBoss) return {};
            return emit(Action::MissionComplete);
        default: return {};
        }
    }
};
} // namespace ac6
