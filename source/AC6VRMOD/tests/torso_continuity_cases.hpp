#pragma once
#include "torso_solo_cases.hpp"
// Included only by the camera-register mock. No projection is available to
// Display::copy on a rejected ticket. Do not count this as a headset test.
void continuityCases(const CoreFit& fit){
    soloOwnerCases(fit);
    Camera game{{-1,0,0},{0,1,0},{0,0,-1},{0,12.8f,27.173f}};
    Camera body{{0,0,-1},{0,1,0},{1,0,0},{}};
    Vec seatPoint{-.01f,7.260576f,.323f};
    body.position=minus(seatPoint,point(body,fit.eye));
    int acceptedPairs=0,empty=0;
    for(bool filter:{false,true}){
        endMissionTracking();
        missionTorso=true;
        auto sample=[&](bool cinema=false){
            auto t=head(false);t.recenter=false;t.filterBob=filter && !cinema;t.cinema=cinema;
            request(t);
            return t;
        };
        auto skip=[&](bool checkFov=false){
            simulate(game,false,checkFov);
            ++empty;
        };
        auto step=[&](uint64_t owner,uint64_t gen,bool expected,float x,float& previous){
            auto world=body;world.position.x+=x;
            auto t=sample();Fixture rig(t.time,world,owner,gen);
            REQUIRE(submitMissionTorso(rig.now,rig.snapshot));
            if(!expected){skip();return;}
            auto obs=simulate(game);
            auto& pair=*obs.drawn;
            REQUIRE(pair.sampledTogether(t.time) && pair.lining);
            auto l=pair.eye[0].optical,r=pair.eye[1].optical;
            Vec centre=scale(plus(l.position,r.position),.5f);
            REQUIRE(dist(centre,point(world,fit.eye))<.0001f);
            REQUIRE(dist(l.forward,body.forward)<.00001f && dist(r.forward,l.forward)<.00001f);
            REQUIRE(std::abs(dist(l.position,r.position)-.064f)<.00001f);
            REQUIRE(std::abs(centre.x-previous)<.15f);
            previous=centre.x;++acceptedPairs;
        };
        float x=seatPoint.x;
        sample();skip(); // opt-in producer not ready
        step(800,17,true,0,x);
        sample();skip(true); // native FOV was not rewritten by the game
        step(800,17,true,.01f,x);
        for(int i=0;i<12;i++){sample();skip(i==0);}
        request({}); // tracking gap, not a mission boundary
        auto missed=sample();skip();
        request(missed); // identical time cannot reopen a missed window
        REQUIRE(!AC6VRViewTicketV1());
        skip();
        step(800,17,true,.02f,x);
        // Same model, different actor. No mixed confirmations or old pose.
        step(801,17,false,20,x);
        sample();skip();
        step(801,17,false,-20,x);
        step(801,17,true,.03f,x);
        step(801,18,false,15,x); // generation changed, then a time gap
        seq+=120000000;
        step(801,18,false,-15,x);
        step(801,18,true,.04f,x);
        // Cinema is a deliberate native stereo view. Reject body packets there.
        auto c=sample(true);Fixture wrong(c.time,body,801,18);
        REQUIRE(!submitMissionTorso(wrong.now,wrong.snapshot));
        auto movie=simulate(game);REQUIRE(!movie.drawn->lining);
        REQUIRE(dist(movie.drawn->eye[0].optical.forward,game.forward)<.00001f);
        sample();skip(true);
        step(801,18,true,.05f,x);
        // An inspect on a different render camera invalidates any sealed
        // or pending sample, even if the old camera immediately returns.
        auto t=sample();Fixture old(t.time,body,801,18);
        REQUIRE(submitMissionTorso(old.now,old.snapshot));
        RenderCamera other=mock;
        ervr::MidHookRegs regs{};regs.rax=reinterpret_cast<uint64_t>(&other);
        ac6::inspect(&regs,nullptr);REQUIRE(!AC6VRViewTicketV1());
        regs.rax=reinterpret_cast<uint64_t>(&mock);
        ac6::inspect(&regs,nullptr);REQUIRE(!consume().drawn);
        sample();skip();step(801,18,true,.06f,x);

        // Compatibility API: plain XR still works without a producer.
        endMissionTracking();missionTorso=false;
        sample();REQUIRE(!simulate(game).drawn->lining);
        auto legacy=[&](bool full){
            auto active=sample();Fixture valid(active.time,body);
            auto id=ai::resolve(valid.now,valid.snapshot);REQUIRE(id && id->torso);
            auto& packet=*id->torso;
            REQUIRE(AC6VRConfirmTorsoV1(&packet.confirmation));
            if(full){
                REQUIRE(AC6VRSubmitTorsoV1(&packet.frame,&joints));
                REQUIRE(simulate(game).drawn->lining);
            }else skip();
        };
        legacy(false);legacy(true);
        sample();skip(true);
        legacy(true);
        request({});sample();skip(true);
        // Loss of camera stability disarms and clears all prior identity.
        // Re-arming under the same permission may demand a new mount, but
        // cannot create one. Only cinema intentionally uses native stereo.
        endMissionTracking();
        REQUIRE(!continuity.active.actor && !continuity.external);
        auto retry=head(false);
        request(retry,true);
        auto missedBind=simulate(game,false);
        REQUIRE(!missedBind.eyeWritten && missedBind.torsoRequired && !continuity.active.actor);
        sample(true);
        auto flatMovie=simulate(game);
        REQUIRE(!flatMovie.drawn->lining && flatMovie.eyeWritten);
        sample();skip(true);
        legacy(true);
        endMissionTracking();
        // Native observation PID 35620, F9970-2. Measured B4 orientations
        // only. The actor, XR tickets and input below are local fixtures.
        missionTorso=true;
        auto vehicle=[&](float x,float z,bool expected,bool retained,bool headTurn=false){
            Camera pose{{z,0,-x},{0,1,0},{x,0,z},{}};
            pose.position=minus(seatPoint,point(pose,fit.eye));
            auto t=head(false);t.recenter=!headTurn;
            if(headTurn)for(auto& e:t.eyes)e.pose.orientation={0,.8f,0,.6f};
            request(t);Fixture valid(t.time,pose);
            REQUIRE(submitMissionTorso(valid.now,valid.snapshot));
            auto check=simulate(game,expected,retained);
            REQUIRE(check.torsoRequired && check.eyeWritten==expected);
            if(expected){
                REQUIRE(check.drawn->lining && check.drawn->sampledTogether(t.time));
                if(!headTurn) REQUIRE(dist(check.drawn->eye[0].optical.forward,pose.forward)<.0001f);
            }else REQUIRE(!AC6VRViewTicketV1() && !submitMissionTorso(valid.now,valid.snapshot));
        };
        vehicle(.0012471544f,-.9999992f,true,false);
        vehicle(.99613345f,-.0878529f,false,true);
        vehicle(1.f,-.00040025287f,true,false);
        vehicle(1.f,-.00040025287f,true,true,true);
        endMissionTracking();
        missionTorso=false;
        sample();REQUIRE(!simulate(game).drawn->lining);
    }
    std::cout<<"PASS continuity: current torso pairs="<<acceptedPairs
             <<" withheld="<<empty<<" retained native FOV, no fallback pose\n";
}
