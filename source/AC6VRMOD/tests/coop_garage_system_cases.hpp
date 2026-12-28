#pragma once
// Run via the existing SDK + garage fixture. Only the local simulation queue,
// the real load observer, the verified status path and CPU exchanges are used.
namespace {
void garageSystems(unsigned count){
    namespace ai=actor_identity;
    namespace at=armtrace;
    namespace eq=equipment;
    using Stage=CoopMissionStage;
    using Link=CoopMissionLaunch;
    using RouteType=CoopGarageRow::Route;
    constexpr at::Time ms=1'000'000;
    const Id epoch=110+count;
    Client h(leader,epoch);
    h.host();
    std::array<at::Exchange,3> channels;
    std::array<std::unique_ptr<RepeatPilot>,3> team;
    std::array<std::unique_ptr<Link>,3> pipes;
    std::array<eq::Assembly,3> installed{};
    auto peers=count-1;
    for(unsigned i=0;i<peers;++i)
        team[i]=std::make_unique<RepeatPilot>(h,i+1,epoch,count,Garage::InputMode::Exclusive);
    h.api.size=count;
    for(unsigned i=0;i<peers;++i){
        auto& p=*team[i];
        p.join();
        CHECK(h.bridge.ready(p.hr));
        pipes[i]=std::make_unique<Link>(p.gr,p.outbound,p.garage,p.prep,p.guest.gate);
        installed[i]={p.gr.entry,p.id,p.id+60,2,15,{401+i,501+i,601+i,701+i}};
    }
    auto* room=h.gate.host(h.entry);
    CHECK(room && room->selectMission(21) && room->equipHost(88,3));
    at::Time time=1000*ms;
    auto poll=[&](unsigned i){
        auto& p=*team[i];
        return p.session.receiveMission(*pipes[i],p.gr,p.inbound.pop(),p.lookup(),time);
    };
    auto sync=[&]{
        for(unsigned i=0;i<peers;++i) CHECK(team[i]->host.publish() && poll(i)==Event::View);
    };
    auto button=[&](unsigned i,Key key,A target,const std::optional<eq::Assembly>& local={}){
        auto& p=*team[i];
        ++p.frame.frame;
        p.frame.xrTime=++time;
        return p.session.garageInput(p.frame,key,target,p.gear,local);
    };
    sync();
    for(unsigned i=0;i<peers;++i){
        auto& p=*team[i];
        button(i,Key::Neutral,A::Garage);
        CHECK(button(i,Key::Accept,A::Garage).handled && p.prep.pickerToken());
        CHECK(!button(i,Key::Accept,A::Garage,installed[i]).sent);
        button(i,Key::Neutral,A::Garage);
        auto wrong=installed[i];
        ++wrong.pilot;
        CHECK(!button(i,Key::Accept,A::Garage,wrong).sent);
        CHECK(p.outbound.packets.empty());
        button(i,Key::Neutral,A::Garage);
        auto request=button(i,Key::Accept,A::Garage,installed[i]);
        CHECK(request.sent && request.sent->pilot==p.id && p.outbound.packets.size()==1);
        CHECK(p.process(p.outbound.pop())==Event::Equipment && poll(i)==Event::View);
        sync();
    }
    auto ready=[&](unsigned i,bool on){
        auto& p=*team[i];
        button(i,Key::Neutral,A::Ready);
        auto result=button(i,Key::Accept,A::Ready,on?std::optional(installed[i]):std::nullopt);
        CHECK(result.sent && result.sent->pilot==p.id && p.prep.waiting());
        CHECK(button(i,Key::Accept,A::Ready,installed[i]).route==RouteType::Consumed);
        CHECK(p.outbound.packets.size()==1 && p.process(p.outbound.pop())==Event::Ready);
        CHECK(poll(i)==Event::View && p.prep.confirmedReady()==on);
        sync();
    };
    for(unsigned i=0;i<peers;++i){
        auto& p=*team[i];
        p.frame.exclusive=false;
        button(i,Key::Neutral,A::Ready);
        CHECK(!button(i,Key::Accept,A::Ready,installed[i]).sent);
        p.frame.exclusive=true;
        button(i,Key::Neutral,A::Ready);
        auto other=installed[i];
        ++other.entry.generation;
        CHECK(!button(i,Key::Accept,A::Ready,other).sent && p.outbound.packets.empty());
        ready(i,true);
    }
    ready(0,false);
    CHECK(!room->session().canLaunch());
    ready(0,true);
    CoopMission mission;
    CoopMission::Attempt run{h.entry.room,79,room->session().revision(),21,1};
    CHECK(room->launch(run.sortie,run.session) && mission.begin(*room,run));
    std::array<Link::Load,3> loads{};
    for(unsigned i=0;i<peers;++i){
        auto& p=*team[i];
        CHECK(p.host.publish() && poll(i)==Event::Staged && poll(i)==Event::Launch);
        CHECK(pipes[i]->pending());
        loads[i]=*pipes[i]->pending();
        CHECK(!p.radio.frame(time));
    }
    auto recovery=[&](Id tick){
        time+=10*ms;
        CHECK(mission.resolve(*room,run,tick,{}).accepted);
        for(unsigned i=0;i<peers;++i) CHECK(team[i]->host.recovery() && poll(i)==Event::Recovery);
    };
    auto never=[](const auto&...){CHECK(false);};
    recovery(1); // valid roster, still loading
    for(unsigned i=0;i<peers;++i){
        auto& p=*team[i];
        auto& link=*pipes[i];
        auto& channel=channels[i];
        const Id machine=300+i;
        ai::Revision rev{epoch,3,time+ms};
        ai::Actor actor{rev,machine,200+i,91};
        GarageSystems::Loaded local{loads[i],installed[i],rev,{{rev,200+i,machine},{&actor,1},{}}};
        CHECK(!p.session.bindSystems(link,local,rev,channel));
        auto stage=Stage::guest(MockStage::frame(epoch,1),loads[i]);
        MockStage observed;
        observed.proof=Stage::Transition{{epoch,p.gr.entry,p.id,leader,p.gr.connection,run},
                                    2,21,Stage::Signal::MissionLoading};
        CHECK(stage.guestFrame(MockStage::frame(epoch,2),observed,link)==Stage::Result::Waiting);
        observed.proof->core=3;observed.proof->signal=Stage::Signal::MissionPlayable;
        CHECK(stage.guestFrame(MockStage::frame(epoch,3),observed,link)==Stage::Result::Started);
        auto wrong=local;
        ++wrong.load.origin.connection;
        CHECK(!p.session.bindSystems(link,wrong,rev,channel));
        wrong=local; ++wrong.installed.pilot;
        CHECK(!p.session.bindSystems(link,wrong,rev,channel));
        wrong=local; ++wrong.actors.local.controller;
        CHECK(!p.session.bindSystems(link,wrong,rev,channel));
        CHECK(p.session.bindSystems(link,local,rev,channel));
        CHECK(!p.session.bindSystems(link,local,rev,channel));
        CHECK(!p.session.withSystems(link,loads[i],time+ms,never) && !p.radio.frame(time));
    }
    recovery(2);
    for(unsigned i=0;i<peers;++i){
        auto& p=*team[i];
        auto& link=*pipes[i];
        auto radio=p.radio.frame(time);
        CHECK(radio && radio->room.self==p.id && radio->room.session==run.session);
        // Even an internally consistent health reading for a second machine
        // on this voice lease cannot override the independently loaded AC.
        const Id localActor=300+i;
        VoiceLocalHealth::Stamp stamp{5,777,time};
        VoiceLocalHealth::Reading ap{{radio->room.voiceLease,p.id,localActor+1},
                                    stamp,100,1000,VoiceLocalHealth::Posture::Staggered};
        CHECK(!p.session.localHealth(p.gr.entry,time,localActor+1,stamp,ap));
        CHECK(!p.session.health(p.gr.entry,time,localActor+1,
                               VoiceDamage::Sample{time,localActor+1,100,1000,true}));
        CHECK(!p.radio.frame(time)->health);
        ap.binding.actor=localActor;
        CHECK(p.session.localHealth(p.gr.entry,time,localActor,stamp,ap));
        auto health=p.radio.frame(time);
        CHECK(health && health->localActor==localActor && health->health && health->health->acsStaggered);
        auto wrong=loads[i];++wrong.attempt.number;
        CHECK(!p.session.withSystems(link,wrong,time,never));
        channels[i].request(time);
        CHECK(p.session.withSystems(link,loads[i],time,[&](const streams::Sortie& f,
                eq::Station& station,at::Signals& signals,const CoopGuest& member){
            CHECK(f.voice().self==p.id && f.roster()==room->roster() && member.localUser()==p.id);
            CHECK(signals.requested()==time && !station.sample(p.id));
            const auto& local=installed[i];
            eq::Observation observation{p.gr.entry,p.id,300+i,run.session,run.sortie,local.revision,
                                        2,1,15,local.parts};
            CHECK(station.observe(observation) && station.sample(p.id));
            CHECK(station.change({f,streams::Kind::Equipment,leader,700+i},true));
            CHECK(signals.change({p.gr.entry,p.id,leader,800+i},true));
            CHECK(station.publish(leader,[&](Id who,const auto& packet){
                return who==leader && control::detail::get(packet,16)==p.id;
            }));
        }));
        CHECK(!p.session.withSystems(link,loads[i],time+at::Link::expiry,never));
        CHECK(!p.radio.frame(time+VoiceSquad::expiryNs));
    }
    time+=at::Link::expiry;
    recovery(3);
    if(count==4){
        using Seat=CoopSeatRestart;
        using State=Seat::State;
        using Action=CoopSession::Action;
        using Result=Seat::Result;
        auto batch=[&](Id tick,std::initializer_list<CoopSession::Event> facts){
            time+=5*ms;
            auto result=mission.resolve(*room,run,tick,facts);
            CHECK(result.accepted);
            for(unsigned i=0;i<peers;++i) CHECK(team[i]->host.recovery() && poll(i)==Event::Recovery);
            return result;
        };
        // All three guests down. The host is the only live rescuer. Kits
        // are personal: a restart never consumes one.
        CHECK(!batch(4,{{Action::Down,team[0]->id,0},{Action::Down,team[1]->id,0},
                        {Action::Down,team[2]->id,0},{Action::RepairUsed,leader,0,3}}).count);
        CHECK(room->status()->downMask==14 && room->status()->kits[0]==2);
        Id update=3;
        // Display copy of each guest's REBOOT READY, and switches still
        // latched from the last power-up.
        bool ready[3]{true,true,true},latched[3]{};
        auto frame=[&](unsigned i,int button,float depth,unsigned invalid=0){
            auto& p=*team[i];
            auto& link=*pipes[i];
            // Eight switches several times over have to fit into the 250 ms
            // that one confirmed squad status stays fresh.
            time+=ms/2;
            ai::Revision current{epoch,++update,time};
            ai::Actor actor{current,300+i,200+i,91};
            if(invalid==1) ++actor.controller; // internally consistent, wrong seat
            if(invalid==2) ++actor.instance;
            Seat::Frame sample{loads[i],room->status()->tick,room->status()->shutdown[i+1],
                {{current,actor.controller,actor.instance},{&actor,1},{}},true,true,true,true};
            sample.rebootReady=ready[i];
            if(latched[i]) sample.switches.fill(true);
            if(invalid==3) ++sample.load.origin.connection;
            if(invalid==4) ++sample.load.origin.entry.generation;
            if(invalid==5) ++sample.load.attempt.number;
            if(invalid==6) sample.focused=false;
            if(invalid==7) sample.mapped=false;
            if(invalid==8) sample.playing=false;
            if(invalid==9) ++sample.shutdown;
            if(invalid==10) --sample.tick;
            if(invalid==11) sample.visible=false;
            if(invalid==12) sample.load=loads[1-i];
            // Replay the existing XR grip conversion, never pass a fabricated
            // glove directly to the owner. One of the two hands is enough.
            HandInput hands[2]{};
            const XrPosef anchor{{0,0,0,1},{0,0,-2}};
            for(auto& h:hands){
                h.tracked=h.oriented=true;
                h.position={0,-.25f,-.40f};
            }
            const int side=Ignition::buttons[button].x>0?1:0;
            GlovePose rest{};
            rest.index=.15f;
            auto point=plus(Ignition::buttons[button],scale(Ignition::push[button],depth));
            auto palm=minus(point,Ignition::fingertip(rest,side));
            hands[side].position=Camera{}.fromXR(minus(palm,eyePoint));
            auto verified=p.radio.frame(time);
            CHECK(verified);
            const auto& r=verified->room;
            RestartHands key{time,r.lobby,r.session,r.sortie,r.self,r.voiceLease,
                             verified->localShutdown,verified->localActor};
            if(invalid==13) for(auto& h:hands) h.tracked=false;
            if(invalid==14) for(auto& h:hands) h.oriented=false;
            if(invalid==15) for(auto& h:hands) h.rotation.w=0;
            if(invalid==16) ++key.pilot;
            if(invalid==17) ++key.lease;
            if(invalid==18) key.actor=501;
            if(invalid==19) ++key.shutdown;
            if(invalid==20) --key.when;
            if(invalid==21) for(auto& h:hands) h.position.y=8;
            if(invalid==26) hands[1-side].tracked=false; // the other one goes on
            struct Output {
                std::optional<RestartHands> value;
                unsigned traceMask() const {return 0;}
                std::optional<at::Frame> traceOutput(at::Time) const {return {};}
                void updateArmTrace(const at::Session& s){CHECK(!s.current(value?value->when:0));}
                auto restartInput() const {return value;}
            } display{verified->down?RestartHands::capture(key,anchor,hands):std::nullopt};
            if(!invalid && verified->down){
                GlovePose raw[2];
                for(int j=0;j<2;++j) raw[j].update(hands[j],anchor);
                CHECK(RestartHands::voiceClear(raw)==(depth<-.045f));
                raw[1-side].visible=false; // not there: touches nothing
                CHECK(RestartHands::voiceClear(raw)==(depth<-.045f));
            }
            if(invalid==22) display.value.reset(); // incomplete submission
            auto& channel=channels[i];
            channel.request(time);
            auto ticket=channel.begin(display,time,[]{return false;});
            CHECK(!ticket.owner);
            if(invalid==24) channel.request(0);
            channel.finish(display,ticket,invalid==23);
            if(invalid==25) p.session.close();
            auto result=p.session.restartSeat(link,current,sample);
            CHECK(p.session.restartSeat(link,current,sample).state==State::Inactive);
            return result;
        };
        auto stroke=[&](unsigned i,int k){
            CHECK(frame(i,k,-.060f).state==State::Tracking);
            CHECK(frame(i,k,-.005f).state==State::Tracking);
            return frame(i,k,.016f);
        };
        auto switches=[&](unsigned i){
            for(int k=0;k<Ignition::switches;++k){
                auto r=stroke(i,k);
                CHECK(r.state==State::Tracking && r.travel[k]==1 && team[i]->outbound.packets.empty());
            }
        };
        CHECK(frame(0,0,-.060f).state==State::Inactive); // expired pre-down sample
        CHECK(frame(1,0,-.060f).state==State::Inactive);
        CHECK(stroke(0,Ignition::Starter).state==State::Tracking);
        switches(0);
        // REBOOT STANDBY: all switches up, but the starter takes no stroke.
        ready[0]=false;
        CHECK(stroke(0,Ignition::Starter).state==State::Tracking && team[0]->outbound.packets.empty());
        ready[0]=true;
        for(unsigned invalid=1;invalid<=24;++invalid)
            CHECK(frame(0,Ignition::Starter,.016f,invalid).state==State::Inactive);
        CHECK(frame(0,Ignition::Starter,.016f,26).state==State::Tracking && team[0]->outbound.packets.empty());
        CHECK(stroke(0,Ignition::Starter).state==State::Tracking && team[0]->outbound.packets.empty());
        switches(0);
        CHECK(frame(0,Ignition::Starter,-.060f).state==State::Tracking);
        CHECK(frame(0,Ignition::Starter,-.005f).state==State::Tracking);
        CHECK(frame(0,Ignition::Starter,.016f,3).state==State::Inactive);
        CHECK(frame(0,Ignition::Starter,.016f,4).state==State::Inactive && team[0]->outbound.packets.empty());
        CHECK(frame(0,Ignition::Starter,.016f).state==State::Tracking);
        switches(0);
        CHECK(frame(0,Ignition::Starter,-.060f).state==State::Tracking);
        CHECK(frame(0,Ignition::Starter,-.005f).state==State::Tracking);
        CHECK(frame(0,Ignition::Starter,.016f,13).state==State::Inactive);
        CHECK(stroke(0,Ignition::Starter).state==State::Tracking && team[0]->outbound.packets.empty());
        switches(0);
        team[0]->outbound.full=true;
        CHECK(stroke(0,Ignition::Starter).state==State::Blocked && team[0]->outbound.packets.empty());
        team[0]->outbound.full=false;
        const Result first=frame(0,Ignition::Starter,.016f);
        CHECK(first.state==State::Queued && first.press==1);
        CHECK(frame(0,Ignition::Starter,.016f).state==State::Waiting && team[0]->outbound.packets.size()==1);
        switches(1);
        CHECK(stroke(1,Ignition::Starter).state==State::Queued);
        auto receipt=[&](unsigned i,Id counter,Id tick){
            auto& p=*team[i];
            CHECK(p.outbound.packets.size()==1);
            auto packet=p.outbound.pop();
            const CoopMission::Restart proof{run,tick,tick+1,p.id,1,counter};
            auto different=proof;
            different.pilot=team[(i+1)%peers]->id;
            CHECK(p.host.receiveRestart(p.hr,packet,mission,different)==Event::Rejected);
            CHECK(p.host.receiveRestart(p.hr,packet,mission,proof)==Event::RestartQueued);
            CHECK(p.host.receiveRestart(p.hr,packet,mission,proof)==Event::Rejected);
        };
        receipt(1,1,4);receipt(0,1,4);
        CHECK(room->status()->kits[0]==2 && room->status()->downMask==14);
        // The host's own standby reached READY for guest 0 only. Guest 1's
        // display said READY, but the host decides: its press 1 fails.
        CHECK(!mission.standby(*room,run,team[0]->id,1,team[1]->id)); // rescuer is down
        CHECK(mission.standby(*room,run,team[0]->id,1,leader));
        auto won=batch(5,{{Action::RepairUsed,leader,0,2}});
        CHECK((won.count==1 && won.revived[0]==CoopSession::Revival{team[0]->id,1,leader,2}));
        CHECK(room->status()->downMask==12 && room->status()->kits[0]==1 &&
              room->status()->kits[1]==2);
        CHECK(frame(0,Ignition::Starter,.016f).state==State::Inactive);
        CHECK(stroke(1,Ignition::Starter).state==State::Tracking && team[1]->outbound.packets.empty());
        switches(1);
        auto fresh=stroke(1,Ignition::Starter);
        CHECK(fresh.state==State::Queued && fresh.press==2);
        receipt(1,2,5);
        CHECK(mission.standby(*room,run,team[1]->id,1,team[0]->id));
        auto next=batch(6,{});
        CHECK((next.count==1 && next.revived[0]==CoopSession::Revival{team[1]->id,1,team[0]->id,2}));
        CHECK(room->status()->downMask==8 && room->status()->kits[1]==2 &&
              room->status()->kits[2]==2);
        // An unsent physical stroke is still an operation. It cannot
        // acquire a later host tick, or donate its number to a new stroke.
        time+=220*ms;
        CHECK(frame(2,0,-.060f).state==State::Inactive);
        switches(2);
        // A short hand interval straddles a full gap in verified status.
        time+=15*ms;
        CHECK(!batch(7,{}).count);
        CHECK(stroke(2,Ignition::Starter).state==State::Tracking && team[2]->outbound.packets.empty());
        switches(2);
        team[2]->outbound.full=true;
        CHECK(stroke(2,Ignition::Starter).state==State::Blocked);
        team[2]->outbound.full=false;
        CHECK(frame(2,Ignition::Starter,.016f,14).state==State::Inactive);
        CHECK(frame(2,Ignition::Starter,.016f).state==State::Tracking && team[2]->outbound.packets.empty());
        CHECK(!batch(8,{}).count);
        CHECK(frame(2,Ignition::Starter,.016f).state==State::Tracking && team[2]->outbound.packets.empty());
        CHECK(!pipes[2]->requestRestart(loads[2],1,1));
        // Switches still up from the last power-up: the starter alone restarts.
        latched[2]=true;
        auto replaced=stroke(2,Ignition::Starter);
        latched[2]=false;
        CHECK(replaced.state==State::Queued && replaced.press==2);
        receipt(2,2,8);
        CHECK(mission.standby(*room,run,team[2]->id,1,team[1]->id));
        auto final=batch(9,{});
        CHECK((final.count==1 && final.revived[0]==CoopSession::Revival{team[2]->id,1,team[1]->id,2}));
        CHECK(!room->status()->downMask && room->status()->kits[3]==2);
        // Exit with a completed physical stroke still in the one-pair slot.
        CHECK(!batch(10,{{Action::Down,team[0]->id,1}}).count);
        CHECK(frame(0,0,-.060f).state==State::Inactive);
        switches(0);
        CHECK(frame(0,Ignition::Starter,-.060f).state==State::Tracking);
        CHECK(frame(0,Ignition::Starter,-.005f).state==State::Tracking);
        CHECK(frame(0,Ignition::Starter,.016f,25).state==State::Inactive && team[0]->outbound.packets.empty());
        std::puts("PASS seat restart: tracked hand pair, expiry, tracking loss, exit before consumption, bound controller + actor, 8 switches, starter, REBOOT READY gate, blocked send, two pilots, no kit use, retry, latched switches");
    }
    for(unsigned i=0;i<peers;++i){
        auto& p=*team[i];
        auto& link=*pipes[i];
        if(count==4 && i==0){
            CHECK(!p.session.withSystems(link,loads[i],time,never) && !p.radio.frame(time));
            continue;
        }
        CHECK(p.session.withSystems(link,loads[i],time,[&](const auto&,auto& station,auto&,const auto&){
            CHECK(!station.sample(p.id)); // no stale mounts from tick 2
        }));
        CHECK(p.radio.frame(time));
        CHECK(link.abort(loads[i]) && p.session.refreshMission(link,p.gr));
        CHECK(!p.session.withSystems(link,loads[i],time,never) && !p.radio.frame(time));
        CHECK(p.outbound.packets.empty());
    }
    std::printf("PASS garage systems: %u pilots, exclusive gear + Ready, withdrawal, loaded actor, "
                "fresh Recovery, private Station + Signals + COM, abort\n",count);
}
} // namespace
