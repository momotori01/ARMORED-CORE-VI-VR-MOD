#pragma once
#include "coop_mission_stage.hpp"

// Contract tests only. These markers are local adapter results, not sampled
// game events, button presses, game IDs or a way to infer the loaded map.
namespace {
struct MockStage final:CoopMissionStage::Source {
    using Stage=CoopMissionStage;
    std::optional<Stage::Transition> proof;
    unsigned reads{};
    std::optional<Stage::Transition> read() noexcept override {++reads;return proof;}
    static Stage::Frame frame(Id generation,Id core){
        return Stage::Frame::observed(generation,core,false,false,false,{},{},false,false);
    }
};

void verifyTrainingVeto(CoopPrep& prep,Entry entry,CoopInvite& gate,CoopMission& mission,
                        const CoopPrep::Launch& reserved,const CoopMissionStage::Scope& local){
    using Stage=CoopMissionStage;
    using Result=Stage::Result;
    using Signal=Stage::Signal;
    const auto gen=local.generation;
    // The reservation itself may already belong to a training run.
    auto blocked=Stage::host({gen,1},entry,local.local,reserved);
    MockStage missing;
    CHECK(blocked.hostFrame(MockStage::frame(gen,2),missing,gate,prep,mission)==Result::Training);
    blocked.cancel();
    CHECK(blocked.hostFrame(MockStage::frame(gen,3),missing,gate,prep,mission)==Result::Expired);
    CHECK(!missing.reads && !gate.host(entry)->missionAttempt());
    auto stale=Stage::host(MockStage::frame(gen,1),entry,local.local,reserved);
    CHECK(stale.hostFrame({gen,1,true},missing,gate,prep,mission)==Result::Ignored);
    CHECK(stale.hostFrame({gen+1,2,true},missing,gate,prep,mission)==Result::Ignored);
    CHECK(stale.hostFrame(MockStage::frame(gen,3),missing,gate,prep,mission)==Result::Waiting);
    CHECK(missing.reads==1);
    for(unsigned i=0;i<9;++i){
        auto stage=Stage::host(MockStage::frame(gen,1),entry,local.local,reserved);
        MockStage source;
        source.proof=Stage::Transition{local,2,reserved.attempt.mission,Signal::MissionLoading};
        CHECK(stage.hostFrame(MockStage::frame(gen,2),source,gate,prep,mission)==Result::Waiting);
        inspect::Review review;
        inspect::Trainer trainer;
        review.acTest=i==3;
        review.operation=i==4;
        if(i==5) trainer.next=1;
        auto f=Stage::Frame::observed(gen,3,i==0,i==1,i==2,review,trainer,i==6,i==7);
        source.proof=Stage::Transition{local,3,reserved.attempt.mission,
                                        i==8?Signal::Training:Signal::MissionPlayable};
        CHECK(stage.hostFrame(f,source,gate,prep,mission)==Result::Training);
        source.proof=Stage::Transition{local,4,reserved.attempt.mission,Signal::MissionPlayable};
        CHECK(stage.hostFrame(MockStage::frame(gen,4),source,gate,prep,mission)==Result::Training);
        CHECK(source.reads==(i==8?2u:1u) && prep.status()==CoopPrep::Status::Loading);
        CHECK(!gate.host(entry)->missionAttempt());
    }
}
} // namespace
