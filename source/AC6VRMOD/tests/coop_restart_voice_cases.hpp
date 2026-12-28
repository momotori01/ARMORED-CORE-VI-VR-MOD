#pragma once
#include <functional>
#include <thread>
// Mock SDK and ordered queues from coop_steam_invitation.cpp. No device.
namespace {
void restartVoice(){
    using M=CoopMission;
    using Link=CoopMissionLaunch;
    using S=CoopSession;
    using Op=S::Action;
    constexpr std::int64_t ms=1'000'000;
    constexpr Id actor=701;
    unsigned errors=0;
    auto expect=[&](bool pass,const char* label){
        if(!pass){++errors;std::printf("FAIL restart/COM %s\n",label);}
    };
    RadioProbe audio;
    Id formerLease=0;
    Bytes oldRestart;
    for(unsigned round=0;round<2;++round){
        // Deliberately reuse lobby, sortie, plan and pilot ids. Reconnect
        // with distinct local entries and transport connection generations.
        Client h(leader,50+round);h.host();
        std::array<std::unique_ptr<GaragePilot>,3> team;
        std::array<std::unique_ptr<Link>,3> links;
        for(unsigned i=0;i<3;++i) team[i]=std::make_unique<GaragePilot>(h,i+1,50+round,4);
        h.api.size=4;
        for(unsigned i=0;i<3;++i){
            auto& g=*team[i];
            g.join();
            CHECK(h.bridge.ready(g.hr));
            links[i]=std::make_unique<Link>(g.gr,g.outbound,g.garage,g.prep,g.guest.gate);
        }
        auto& p=*team[0];
        auto* lobby=h.gate.host(h.entry);
        CHECK(lobby && lobby->selectMission(55) && lobby->equipHost(88,2));
        auto sync=[&]{
            for(auto& g:team) CHECK(g->host.publish() && g->poll()==Event::View);
        };
        sync();
        for(auto& g:team){
            auto edit=g->choose();
            CHECK(g->process(g->outbound.pop())==Event::Equipment);
            g->confirm(edit);sync();
        }
        for(auto& g:team){
            auto vote=g->garage.ready(g->gear);
            CHECK(vote && g->process(g->outbound.pop())==Event::Ready);
            g->confirm(*vote);sync();
        }
        M mission;
        M::Attempt a{h.entry.room,111,lobby->session().revision(),55,1};
        CHECK(lobby->launch(a.sortie,a.session) && mission.begin(*lobby,a));
        auto poll=[&](unsigned i,std::int64_t now){
            auto& g=*team[i];
            return g.session.receiveMission(*links[i],g.gr,g.inbound.pop(),g.lookup(),now);
        };
        for(unsigned i=0;i<3;++i){
            auto& g=*team[i];
            CHECK(g.host.publish() && poll(i,1)==Event::Staged && poll(i,2)==Event::Launch);
            CHECK(links[i]->loaded({g.gr,a}) && links[i]->playing()==a);
        }
        VoiceExchange hostRadio;
        VoiceFeed hostFeed(hostRadio);
        CHECK(hostFeed.start(h.gate,h.entry,leader));
        Id tick=0;
        auto send=[&](std::int64_t now,std::initializer_list<S::Event> commands={}){
            auto r=mission.resolve(*lobby,a,++tick,commands);
            CHECK(r.accepted && hostFeed.observe(h.gate,h.entry,now));
            for(unsigned i=0;i<3;++i){
                auto& g=*team[i];
                CHECK(g.host.recovery() && poll(i,now)==Event::Recovery);
                CHECK(g.guest.gate.guest(g.gr.entry)->status()==lobby->status());
            }
            return r;
        };
        auto press=[&](unsigned i,Id sequence){
            auto& g=*team[i];
            auto& link=*links[i];
            CHECK(link.requestRestart({g.gr,a},1,sequence));
            CHECK(!link.requestRestart({g.gr,a},1,sequence));
            auto bytes=g.outbound.pop();
            const M::Restart proof{a,tick,tick+1,g.id,1,sequence};
            CHECK(g.host.receiveRestart(g.hr,bytes,mission,proof)==Event::RestartQueued);
            CHECK(g.host.receiveRestart(g.hr,bytes,mission,proof)==Event::Rejected);
            CHECK(g.outbound.packets.empty());
            return bytes;
        };
        const auto start=(1+round*10000)*ms;
        send(start);
        auto active=p.radio.frame(start);
        CHECK(active && active->room.voiceLease!=formerLease);
        // COM as the last sortie has left it, with nothing of its shutdown.
        CHECK(audio.step(p.radio,start).enabled==(round>0));
        CHECK(!audio.power.stopped && !audio.bus.distorted && audio.panel.lampSignal()==float(round>0));
        if(round){
            audio.flip();
            CHECK(!audio.step(p.radio,start+10*ms).enabled);
            CHECK(!p.radio.valid(formerLease));
            send(start+20*ms,{{Op::Down,pilot,0}});
            CHECK(p.host.receiveRestart(p.hr,oldRestart,mission,{a,2,3,pilot,1,1})==Event::Rejected);
            CHECK(!send(start+40*ms).count && lobby->status()->kits[0]==2);
            CHECK(!audio.step(p.radio,start+40*ms).enabled);
            audio.flip();
            // On again by hand while still down: in the middle of the breakup.
            CHECK(audio.step(p.radio,start+60*ms).enabled && audio.bus.distorted);
            p.session.close();
            CHECK(!audio.step(p.radio,start+80*ms).enabled);
            break;
        }
        audio.flip();
        auto health=[&](std::int64_t now,std::int64_t at,int ap){
            return p.session.health(p.guest.entry,now,actor,VoiceDamage::Sample{at,actor,ap,1000,false});
        };
        for(int t=20;t<=3080;t+=20){
            auto now=start+t*ms;
            if(t%100==0) send(now);
            CHECK(health(now,now,t<40?1000:t<2940?850:849));
            auto state=audio.step(p.radio,now);
            CHECK(state.enabled && state.heavy==(t>=40));
            if(t==3080) CHECK(audio.bus.distorted);
        }
        send(start+3100*ms,{{Op::Down,pilot,0},{Op::Down,pilot+1,0}});
        CHECK(audio.step(p.radio,start+3100*ms).down && audio.power.stopped && audio.bus.distorted);
        auto sent=audio.bus.sent;
        // Up again before the voice would have been cut off: whole at once, and nothing happens at that moment.
        const int cut=3100+int(RadioDown::off/1'000'000);
        press(1,1);oldRestart=press(0,1);
        // Only this pilot's REBOOT READY is reached; pilot+1 has no rescuer
        // nearby yet. A restart consumes no kit.
        CHECK(mission.standby(*lobby,a,pilot,1,leader));
        auto won=send(start+3120*ms,{{Op::RepairUsed,leader,0,2},{Op::RepairUsed,leader,0,2},
                                    {Op::Down,pilot+2,0}});
        CHECK((won.count==1 && won.revived[0]==S::Revival{pilot,1,leader,2}));
        CHECK(lobby->status()->downMask==12 && lobby->status()->kits[0]==1 &&
              lobby->status()->kits[1]==2);
        CHECK(!mission.resolve(*lobby,a,tick,{}).accepted);
        CHECK(health(start+3120*ms,start+3090*ms,80));
        expect(!p.radio.frame(start+3120*ms)->health,"pre-shutdown health after restart");
        CHECK(!audio.step(p.radio,start+3120*ms).down && !audio.power.stopped);
        press(1,2);
        CHECK(mission.standby(*lobby,a,pilot+1,1,pilot));
        auto second=send(start+3140*ms);
        CHECK((second.count==1 && second.revived[0]==S::Revival{pilot+1,1,pilot,2}));
        CHECK(lobby->status()->downMask==8 && lobby->status()->kits[0]==1 &&
              lobby->status()->kits[1]==2 && lobby->status()->kits[2]==2);
        for(int t=3140;t<=cut;t+=20){
            auto now=start+t*ms;
            if(t%100==0) send(now);
            CHECK(health(now,now,t<5000?1000:800));
            auto state=audio.step(p.radio,now);
            CHECK(!state.down && state.enabled && (audio.bus.distorted==state.heavy || t==3140));
        }
        CHECK(audio.bus.sent==sent+unsigned((cut-3100)/20)*3 && audio.panel.lampSignal()==1.f);
        CHECK(audio.step(p.radio,start+(cut+20)*ms).enabled);
        // No Present between expiry and recovery. The old lease may still
        // be held by a capture that started just before the deadline.
        const auto base=start+cut*ms;
        const auto before=p.radio.frame(base+20*ms)->room.voiceLease;
        const auto hostBefore=hostRadio.frame(base+20*ms)->room.voiceLease;
        CHECK(health(base+249*ms,base+249*ms,730));
        CHECK(audio.step(p.radio,base+249*ms).enabled);
        struct Interrupted : RadioProbe::Audio {
            std::function<void()> complete;
            bool read(std::span<float> samples){
                const bool ok=RadioProbe::Audio::read(samples);
                complete();
                return ok;
            }
        } mic;
        RadioProbe::Bus wire;
        VoiceRadio blocked(*audio.room,0,mic,wire);
        auto valid=[&]{return p.radio.valid(before);};
        const VoiceStatus armed{0,1,true};
        CHECK(blocked.start(armed,valid));
        mic.complete=[&]{send(base+250*ms);};
        const auto live=blocked.tick(armed,valid);
        expect(!live && mic.reads==1 && !mic.opened && !wire.sent,"capture crossed expired lease");
        auto after=p.radio.frame(base+250*ms);
        CHECK(after && hostRadio.frame(base+250*ms));
        expect(!p.radio.valid(before) && before!=after->room.voiceLease,"old guest lease reused");
        expect(!hostRadio.valid(hostBefore),"old host lease reused");
        expect(!after->health,"stale AP across recovery gap");
        expect(audio.step(p.radio,base+250*ms).enabled && !audio.power.stopped,"a gap of the status has put COM off");
        CHECK(audio.step(p.radio,base+270*ms).enabled);
        // A shorter gap must not detach. Host skips a complete down/revive
        // between two observations, while the transport remains fresh.
        formerLease=after->room.voiceLease;
        const auto t=base+499*ms;
        send(t);
        CHECK(p.radio.valid(formerLease) && audio.step(p.radio,t).enabled);
        CHECK(hostFeed.health(h.gate,h.entry,t,actor,VoiceDamage::Sample{t,actor,710,1000,true}));
        const S::Event down[]{{Op::Down,leader,0}},up[]{{Op::RestartComplete,leader,1,1}};
        CHECK(mission.resolve(*lobby,a,++tick,down).accepted);
        CHECK(mission.standby(*lobby,a,leader,1,pilot+1));
        auto fast=mission.resolve(*lobby,a,++tick,up);
        CHECK(fast.count==1 && fast.revived[0].donor==pilot+1);
        CHECK(hostFeed.observe(h.gate,h.entry,t+40*ms));
        auto host=hostRadio.frame(t+40*ms);
        CHECK(host && !host->down && host->localShutdown==1);
        expect(!host->health,"cached ACS after hidden shutdown");
        // Independently expire the steady clock while XR time advances
        // only 60 ms. The old capture ends, and COM stays as it was.
        std::this_thread::sleep_for(std::chrono::milliseconds(260));
        CHECK(!p.radio.valid(formerLease));
        send(t+60*ms);
        expect(!p.radio.valid(formerLease) && !hostRadio.valid(host->room.voiceLease),
               "wall timeout revived old capture");
        expect(audio.step(p.radio,t+60*ms).enabled && !audio.power.stopped,"a wall timeout has put COM off");
        formerLease=p.radio.frame(t+60*ms)->room.voiceLease;
        CHECK(audio.step(p.radio,t+80*ms).enabled);
        p.session.close();
        CHECK(!p.radio.valid(formerLease) && !p.radio.frame(t+80*ms));
        // Deliberately do not present the disconnected interval.
    }
    CHECK(!errors);
    std::puts("PASS restart/COM: duplicate starts, donor race, fresh retry, no tail after a restart, status gap, COM as it was, same-room reconnect");
}
}
