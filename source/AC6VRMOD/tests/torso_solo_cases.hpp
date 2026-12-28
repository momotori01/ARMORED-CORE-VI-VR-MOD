#pragma once
// Synthetic simulation snapshots in the existing in-memory camera test only.
// All machines have the same model. Visibility is never an input to resolve().
void soloOwnerCases(const CoreFit& fit){
    endMissionTracking();
    missionTorso=true;
    const Camera game{{-1,0,0},{0,1,0},{0,0,-1},{0,12.8f,27.173f}};
    unsigned submitted=0,withheld=0,shown=0,step=0;
    enum class Case { locked, missingFcs, leftMission, noControl, duplicate, noRoster,
                      oldUpdate, oldActor, oldGeneration, hypothesis, revoke, staleSubmit };
    auto advance=[&](uint64_t self,uint64_t generation,Case how,bool packet,bool visible){
        auto t=head(false);t.recenter=false;
        Camera body{{0,0,-1},{0,1,0},{1,0,0},{}};
        Vec expected{.01f*float(++step),7.260576f,.323f};
        body.position=minus(expected,point(body,fit.eye));
        request(t);
        Fixture a(t.time,body,self,generation);
        // Keep all source stamps current before injecting a single fault.
        a.now.update=41+step;
        a.snapshot.local.revision=a.actors[0].revision=a.actors[1].revision=a.now;
        for(auto k:{&a.pose.bind.stamp,&a.pose.spine.stamp,&a.pose.left.stamp,&a.pose.right.stamp})
            k->update=a.now.update;
        switch(how){
        case Case::locked:a.snapshot.fcs={a.now,self,900,ai::State::locked};break;
        case Case::leftMission:
            // The producer attests a complete one-actor simulation roster.
            // An occluded enemy still in the mission must remain in that roster.
            a.snapshot.actors=a.snapshot.actors.first(1);
            a.snapshot.fcs={a.now,self,900,ai::State::locked};break;
        case Case::noControl:a.snapshot.local.controller=0;break;
        case Case::noRoster:a.snapshot.actors={};break;
        case Case::duplicate:a.actors[1].controller=a.snapshot.local.controller;break;
        case Case::oldUpdate:--a.actors[1].revision.update;break;
        case Case::oldActor:
            for(auto k:{&a.pose.bind.stamp,&a.pose.spine.stamp,&a.pose.left.stamp,&a.pose.right.stamp})
                k->actor=800;
            break;
        case Case::oldGeneration:
            for(auto k:{&a.pose.bind.stamp,&a.pose.spine.stamp,&a.pose.left.stamp,&a.pose.right.stamp})
                --k->generation;
            break;
        case Case::hypothesis:a.pose.spine.slotProof=body_adapter::Evidence::hypothesis;break;
        default:break;
        }
        auto r=ai::resolve(a.now,a.snapshot);
        REQUIRE(bool(r && r->torso)==packet);
        if(how==Case::locked) REQUIRE(r && r->enemy==900);
        else if(r) REQUIRE(!r->enemy && r->lock==ai::State::unknown);
        if(how==Case::oldActor || how==Case::oldGeneration || how==Case::hypothesis)
            REQUIRE(r && r->local.actor==self && !r->torso);
        if(how==Case::noControl || how==Case::duplicate || how==Case::noRoster || how==Case::oldUpdate)
            REQUIRE(!r);
        REQUIRE(submitMissionTorso(a.now,a.snapshot)==packet);
        if(packet) ++submitted;
        if(how==Case::revoke || how==Case::staleSubmit){
            // Contrary evidence on THIS ticket revokes the packet. A late
            // unrelated ticket must not spoil a good current submission.
            auto rev=a.now;
            if(how==Case::revoke)a.actors[1].controller=100;
            else --rev.ticket;
            REQUIRE(!submitMissionTorso(rev,a.snapshot));
            REQUIRE(AC6VRViewTicketV1()==(how==Case::revoke?0:uint64_t(t.time)));
        }
        const auto obs=simulate(game,visible);
        REQUIRE(obs.torsoRequired && obs.eyeWritten==visible);
        if(visible){
            ++shown;
            REQUIRE(obs.drawn && obs.drawn->lining && obs.drawn->sampledTogether(t.time));
            auto centre=scale(plus(obs.drawn->eye[0].optical.position,obs.drawn->eye[1].optical.position),.5f);
            REQUIRE(dist(centre,expected)<.0001f);
        }else{
            ++withheld;
            REQUIRE(!obs.drawn);
        }
        REQUIRE(!AC6VRViewTicketV1());
    };
    advance(800,17,Case::locked,true,true);
    advance(800,17,Case::missingFcs,true,true);
    advance(800,17,Case::leftMission,true,true);
    for(auto fault:{Case::noControl,Case::noRoster,Case::duplicate,Case::oldUpdate,Case::hypothesis})
        advance(800,17,fault,false,false);
    advance(800,17,Case::revoke,true,false);
    advance(800,17,Case::staleSubmit,true,true);
    // Same-type replacement in the absence of target evidence. No pose carry-over.
    advance(801,17,Case::oldActor,false,false);
    advance(801,17,Case::missingFcs,true,false);
    advance(802,17,Case::missingFcs,true,false);
    advance(801,17,Case::missingFcs,true,false);
    advance(801,17,Case::missingFcs,true,true);
    // A missing independent confirmation breaks a generation change sequence.
    advance(801,18,Case::oldGeneration,false,false);
    advance(801,18,Case::missingFcs,true,false);
    advance(801,18,Case::noControl,false,false);
    advance(801,18,Case::missingFcs,true,false);
    advance(801,18,Case::missingFcs,true,true);
    advance(801,18,Case::locked,true,true);
    REQUIRE(step==21 && submitted==13 && shown==7 && withheld==14);
    std::cout<<"PASS synthetic solo identity, tickets="<<step<<" packets="<<submitted
             <<" shown="<<shown<<" withheld="<<withheld<<"\n";
    endMissionTracking();
    missionTorso=false;
}
