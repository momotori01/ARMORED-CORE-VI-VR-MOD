#pragma once
#include "coop_mission_launch.hpp"
#include "garage_inspect.hpp"

namespace ac6 {
// One observer per local initial loading reservation. No input injection,
// stage-name guessing, use of remote completion, or game-memory reads.
class CoopMissionStage final {
public:
    using Id=CoopMission::Id;
    using Attempt=CoopMission::Attempt;
    using Entry=CoopInvite::Entry;
    using Load=CoopMissionLaunch::Load;
    struct Frame {
        Id generation{},core{};
        bool training{true};
        // Capture on the simulation owner using the existing inspection
        // state. A diagnostic flag is a veto even before the first image.
        static Frame observed(Id generation,Id core,bool acTest,bool operation,bool manual,
                              const inspect::Review& review,const inspect::Trainer& trainer,
                              bool operationConfirmed,bool acTestStarted){
            return {generation,core,acTest || operation || manual || review.acTest ||
                    review.operation || trainer.active() || operationConfirmed || acTestStarted};
        }
        // Read inspect::Session on its owning thread. The simulation only
        // needs this value snapshot, never the Windows capture objects.
        template<class Session>
        static Frame fromSession(Id generation,Id core,bool acTest,bool operation,bool manual,
                                 const Session& inspection){
            return observed(generation,core,acTest,operation,manual,inspection.review,
                            inspection.trainer,inspection.operationConfirmed,inspection.acTestStarted);
        }
    };
    struct Scope {
        Id generation{};
        Entry entry{};
        Id local{},host{},connection{};
        Attempt attempt{};
        bool operator==(const Scope&) const=default;
    };
    enum class Signal { Unknown, MissionLoading, MissionPlayable, MissionFailed, Training };
    struct Transition {
        Scope captured;
        Id core{},observedMission{};
        Signal signal{};
    };
    // Trusted local adapter only. Capture the binding at the initiating
    // operation. Do not stamp a late notification with the latest scope.
    // No implementation for ordinary game load events is assumed.
    struct Source {
        virtual ~Source()=default;
        virtual std::optional<Transition> read() noexcept=0;
    };
    enum class Result { Waiting, Ignored, Training, Started, Failed, Expired };

    static CoopMissionStage host(Frame reserved,Entry entry,Id owner,const CoopPrep::Launch& launch){
        return CoopMissionStage(reserved,{reserved.generation,entry,owner,owner,0,launch.attempt},launch.roster);
    }
    static CoopMissionStage guest(Frame reserved,const Load& load){
        const auto& r=load.origin;
        return CoopMissionStage(reserved,{reserved.generation,r.entry,r.local,r.peer,r.connection,load.attempt},{});
    }
    CoopMissionStage(const CoopMissionStage&)=delete;
    CoopMissionStage& operator=(const CoopMissionStage&)=delete;
    Result hostFrame(Frame frame,Source& source,CoopInvite& gate,CoopPrep& prep,CoopMission& mission){
        if(key.connection || key.local!=key.host) return Result::Ignored;
        // A retired observer must not drain the next launch's local source.
        const auto& s=prep.ui().state();
        const auto& a=key.attempt;
        const auto* room=gate.host(key.entry);
        if(retired || !room || room->roster()!=roster || s.viewer!=key.local ||
           prep.status()!=CoopPrep::Status::Loading ||
           s.room!=a.lobby || s.session!=a.session || s.plan!=a.sortie || s.mission!=a.mission){
            cancel();
            return Result::Expired;
        }
        auto decision=observe(frame,source);
        if(decision!=Result::Started && decision!=Result::Failed) return decision;
        const CoopPrep::Launch request{roster,a};
        bool ok=decision==Result::Started ? prep.begin(key.entry,gate,request,mission)
                                         : prep.failed(key.entry,gate,request);
        return ok?decision:Result::Expired;
    }
    Result guestFrame(Frame frame,Source& source,CoopMissionLaunch& endpoint){
        if(!key.connection || key.local==key.host) return Result::Ignored;
        const Load request{{key.entry,key.local,key.host,key.connection},key.attempt};
        if(retired || endpoint.pending()!=request){
            cancel();
            return Result::Expired;
        }
        auto decision=observe(frame,source);
        if(decision!=Result::Started && decision!=Result::Failed) return decision;
        bool ok=decision==Result::Started ? endpoint.loaded(request) : endpoint.failed(request);
        return ok?decision:Result::Expired;
    }
    void cancel(){retired=true;}
private:
    const Scope key;
    const CoopLobby::Roster roster;
    Id last{};
    bool loading{},retired{},training{};
    CoopMissionStage(Frame reserved,Scope binding,CoopLobby::Roster list)
        :key(binding),roster(list),last(reserved.core),training(reserved.training){
        const auto& a=key.attempt;
        retired=!key.generation || !last || !key.local || !key.host || !key.entry.generation ||
                !a.lobby || key.entry.room!=a.lobby || !a.session || !a.sortie ||
                !a.mission || a.number!=1;
    }
    Result observe(Frame frame,Source& source){
        if(retired) return Result::Expired;
        if(frame.generation!=key.generation || frame.core<=last) return Result::Ignored;
        if(frame.training || training){
            training=true;
            return Result::Training;
        }
        last=frame.core;
        auto t=source.read();
        if(!t) return Result::Waiting;
        if(t->captured!=key || t->core!=frame.core) return Result::Ignored;
        if(t->signal==Signal::Training){
            training=true;
            return Result::Training;
        }
        if(t->observedMission!=key.attempt.mission) return Result::Ignored;
        if(t->signal==Signal::MissionLoading){loading=true;return Result::Waiting;}
        if(t->signal==Signal::MissionFailed){retired=true;return Result::Failed;}
        if(!loading || t->signal!=Signal::MissionPlayable) return Result::Waiting;
        retired=true;
        return Result::Started;
    }
};
} // namespace ac6
