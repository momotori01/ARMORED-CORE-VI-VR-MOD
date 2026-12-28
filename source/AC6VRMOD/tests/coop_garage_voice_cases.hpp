#pragma once
// Included by coop_steam_garage_cases.hpp. Synthetic mono tone, no device.
// Simulate one presentation and one 20 ms audio tick. Drive the exact panel,
// cabin hit classifier, shutdown, radio and serializer used by the worker.
struct RadioProbe {
    VoicePanel panel;
    VoicePower power;
    CabinDamage damage;
    struct Audio {
        unsigned reads{};
        bool opened{};
        bool open(){return opened=true;}
        void close(){opened=false;}
        bool read(std::span<float> mono){
            CHECK(opened);++reads;
            KnownVoice::speak(0,mono);
            return true;
        }
        bool write(std::span<const float>){return opened;}
    } audio;
    struct Bus {
        unsigned sent{};
        bool distorted{};
        bool open(Id me,std::span<const Id> peers){return me==pilot && peers.size()==3;}
        bool connected() const {return true;}
        void close(){}
        bool send(Id to,Input packet){
            CHECK(to!=pilot && packet.size()==VoiceLink::Packet{}.size());
            ++sent;
            // Whole: every value as it was spoken. The last bit is the rounding of the factor one.
            static const auto whole=KnownVoice::sent(0);
            distorted=false;
            for(unsigned i=100;i<270;++i)
                if(std::abs(int(std::bit_cast<std::int16_t>(std::uint16_t(packet[24+2*i]|packet[25+2*i]<<8)))-whole[i])>1) distorted=true;
            return true;
        }
        std::size_t receive(Id&,std::span<std::uint8_t>){return 0;}
    } bus;
    std::optional<VoiceRoom> room;
    std::optional<VoiceRadio<Audio,Bus>> radio;
    void tune(const std::optional<VoiceRoom>& next){
        radio.reset();
        if(next) radio.emplace(*next,0,audio,bus);
    }
    void flip(){
        auto initial=panel.enabled;
        GlovePose hands[2]{};
        auto& g=hands[0];
        g.visible=true;
        g.index=g.grip=.15f;
        auto offset=Ignition::fingertip(g,0),pin=panel.tip();
        for(auto p:{plus(pin,scale(panel.out,.06f)),pin,
                    plus(pin,scale(panel.up,initial?-.015f:.015f))}){
            g.basis.position=minus(p,offset);
            panel.update(hands,.011f,true);
        }
        CHECK(panel.enabled!=initial);
    }
    VoiceStatus step(VoiceExchange& exchange,std::int64_t now){
        auto s=exchange.frame(now);
        std::optional<VoiceRoom> next;
        if(s) next=s->room;
        switchVoiceRoom(room,next,power,damage);
        if(room!=next) tune(next);
        room=next;
        if(s) CHECK(damage.stage({now,s->room.sortie,s->localActor,s->health,true,s->down},s->room.session));
        auto effect=damage.present(now,true,s?s->room.session:0);
        auto status=cockpitVoice(panel,power,now,VoicePlace{},bool(s),s && s->down,effect);
        auto valid=[&]{return room && exchange.valid(room->voiceLease);};
        auto sent=bus.sent,reads=audio.reads;
        if(status.enabled){
            CHECK(radio && panel.lampSignal()==1.f);
            if(!audio.opened) CHECK(radio->start(status,valid));
            CHECK(radio->tick(status,valid));
            // Shot down: nothing goes out for a while, with everything open (RadioDown).
            CHECK(bus.sent==sent+(RadioDown::cut(status.since)?0u:3u) && audio.reads==reads+1);
        }else{
            if(radio) CHECK(!radio->tick(status,valid));
            CHECK(!audio.opened && (!s || panel.lampSignal()==0.f));
            CHECK(sent==bus.sent && reads==audio.reads);
        }
        return status;
    }
};

// Exercise the real worker cancellation fence during a blocked capture.
// Retiring the lease must suppress sending even before the next XR frame.
struct Hold {
    static inline std::mutex guard;
    static inline std::condition_variable cv;
    static inline bool reading{},release{},closed{};
    static inline unsigned sent{};
    struct Mic {
        bool open(){return true;}
        void close(){std::lock_guard lock(guard);closed=true;cv.notify_all();}
        bool read(std::span<float> samples){
            std::unique_lock lock(guard);reading=true;cv.notify_all();
            cv.wait_for(lock,std::chrono::seconds(2),[]{return release;});
            std::fill(samples.begin(),samples.end(),.1f);
            return true;
        }
        bool write(std::span<const float>){return true;}
    };
    struct Channel {
        bool open(Id,std::span<const Id>){return true;}
        bool connected() const {return true;}
        bool send(Id,Input){std::lock_guard lock(guard);++sent;return true;}
        std::size_t receive(Id&,std::span<std::uint8_t>){return 0;}
        void close(){}
    };
    static void exitDuringCapture(GaragePilot& g,VoiceRoom room){
        VoiceWorker<Mic,Channel> worker(g.radio);
        VoicePanel panel;
        worker.update(room,{},panel);
        panel.enabled=true;
        worker.update(room,{0,1,true},panel);
        std::unique_lock lock(guard);
        CHECK(cv.wait_for(lock,std::chrono::seconds(1),[]{return reading;}));
        g.session.close();
        CHECK(!g.radio.valid(room.voiceLease));
        release=true;cv.notify_all();
        CHECK(cv.wait_for(lock,std::chrono::seconds(1),[]{return closed;}));
        CHECK(!sent);
        lock.unlock();
        worker.update(room,{0,1,true},panel);
        CHECK(!panel.enabled && panel.lampSignal()==0.f);
    }
};

void garageVoice(Client& h,CoopLobby& host,GaragePilot& g,Id epoch){
    static RadioProbe probe;
    constexpr std::int64_t ms=1'000'000;
    constexpr Id actor=951;
    VoiceExchange hostRadio;
    VoiceFeed sender(hostRadio);
    CHECK(sender.start(h.gate,h.entry,leader));
    auto roster=host.roster();
    CHECK(roster && !g.radio.frame(1));
    Id tick=0;
    auto send=[&](std::int64_t now,std::span<const CoopSession::Event> events={}){
        CHECK(host.resolve(roster->sessionId,roster->sortie,++tick,events).accepted);
        CHECK(sender.observe(h.gate,h.entry,now));
        CHECK(!sender.observe(h.gate,h.entry,now+1));
        CHECK(g.host.recovery());
        auto duplicate=g.inbound.packets.front();
        CHECK(g.poll(now)==Event::Recovery);
        CHECK(g.session.receive(g.gr,duplicate,g.lookup(),now+1)==Event::Rejected);
        auto local=hostRadio.frame(now);
        CHECK(local && !local->down && local->room.self==leader);
    };
    using V=VoiceLocalHealth;
    static Id priorLease{};
    Id serial=0;
    auto health=[&](std::int64_t t,int ap,bool acs=false){
        auto s=g.radio.frame(t);
        CHECK(s);
        V::Stamp at{++serial,t/100,t};
        V::Reading native{{s->room.voiceLease,pilot,actor},at,ap,1000,
                           acs?V::Posture::Staggered:V::Posture::Stable};
        return g.session.localHealth(g.guest.entry,t,actor,at,native);
    };
    if(epoch==2){
        // Same room, host, members, session, plan, actor, no intermediate
        // Present. Only the admission lease distinguishes this new sortie.
        auto old=probe.room;
        auto now=30000*ms;
        send(now);
        V::Stamp at{++serial,now/100-1,now-1};
        V::Reading oldReading{{priorLease,pilot,actor},at,1,1000,V::Posture::Staggered};
        CHECK(g.session.localHealth(g.guest.entry,now,actor,at,oldReading));
        CHECK(g.radio.frame(now) && !g.radio.frame(now)->health);
        CHECK(health(now,600));
        auto frame=g.radio.frame(now);
        CHECK(frame && old && old->voiceLease!=frame->room.voiceLease);
        old->voiceLease=frame->room.voiceLease;
        CHECK(*old==frame->room && probe.panel.enabled);
        auto state=probe.step(g.radio,now);
        CHECK(state.enabled && !state.heavy && !state.staggered && !probe.power.stopped);    // COM as it was
        CHECK(probe.step(g.radio,now+20*ms).enabled && !probe.bus.distorted);
        g.session.close();
        CHECK(!probe.step(g.radio,now+40*ms).enabled && !probe.room);
        std::puts("PASS garage VC: red mute, hit extension, ACS, clean recovery, down and back, blocked capture, same-ID rejoin");
        return;
    }
    send(1*ms);
    CHECK(health(1*ms,1000));
    CHECK(!probe.step(g.radio,1*ms).enabled);
    priorLease=g.radio.frame(ms)->room.voiceLease;
    CHECK(!g.session.localHealth(g.guest.entry,ms,actor,{serial,ms/100,ms},{}));
    CHECK(g.radio.frame(ms)->health && g.radio.frame(ms)->health->ap==1000);
    V::Stamp incomplete{++serial,2*ms/100,2*ms};
    V::Reading unknown{{priorLease,pilot,actor},incomplete,5,1000,V::Posture::Unknown};
    CHECK(g.session.localHealth(g.guest.entry,2*ms,actor,incomplete,unknown));
    CHECK(!g.radio.frame(2*ms)->health && !g.radio.frame(2*ms)->down);
    CHECK(sender.localHealth(h.gate,h.entry,2*ms,actor,incomplete,unknown));
    CHECK(!hostRadio.frame(2*ms)->health && !hostRadio.frame(2*ms)->down);
    unknown.binding.owner=leader;
    unknown.binding.lease=hostRadio.frame(2*ms)->room.voiceLease;
    unknown.posture=V::Posture::Staggered;
    unknown.stamp={serial+1,3*ms/100,3*ms};
    CHECK(sender.localHealth(h.gate,h.entry,3*ms,actor,unknown.stamp,unknown));
    CHECK(hostRadio.frame(3*ms)->health && hostRadio.frame(3*ms)->health->acsStaggered);
    CHECK(!g.radio.frame(3*ms)->health);
    CHECK(!g.radio.frame(251*ms) && !hostRadio.frame(251*ms));
    CHECK(!g.session.health(g.guest.entry,251*ms,actor,{}));
    send(300*ms);
    CHECK(health(300*ms,1000) && !probe.step(g.radio,300*ms).enabled);
    probe.flip();
    unsigned noise=0;
    for(int t=320;t<=6440;t+=20){
        auto now=t*ms;
        if(t%100==0) send(now);
        if(t==500 || t==580) probe.flip();
        CHECK(health(now,t<340?1000:t<3240?850:849,t==6360));
        auto status=probe.step(g.radio,now);
        CHECK(status.enabled==(t<500 || t>=580));
        CHECK(status.heavy==(t>=340 && t<6240));
        CHECK(status.staggered==(t==6360));
        if(status.enabled && status.heavy && probe.bus.distorted) ++noise;
        if(status.enabled && !status.heavy && !status.staggered) CHECK(!probe.bus.distorted);
        if(t==6360) CHECK(probe.bus.distorted);
    }
    CHECK(noise>170);
    CoopSession::Event down{CoopSession::Action::Down,pilot,0};
    const auto before=probe.bus.sent;
    constexpr int tailBlocks=int(VoiceTx::cutoff/(VoiceTx::sampleRate/50)),backBlocks=int(VoiceTx::returns/(VoiceTx::sampleRate/50));
    for(int block=0;block<backBlocks+3;++block){
        auto now=(6460+20*block)*ms;
        if(!block) send(now,{&down,1});
        else if(block%5==0) send(now);
        auto status=probe.step(g.radio,now);
        CHECK(status.down && status.enabled && probe.panel.lampSignal()==1.f);
    }
    // Back by itself while the AC is still down: the faint downed radio.
    CHECK(probe.bus.sent==before+unsigned(tailBlocks+3)*3 && probe.bus.distorted);
    const std::int64_t cut=6460+20*(backBlocks+2);
    send((cut+20)*ms);
    CoopSession::Event restart{CoopSession::Action::RestartComplete,pilot,1,1};
    CHECK(host.standby(roster->sessionId,roster->sortie,pilot,1,leader)); // host REBOOT READY
    send((cut+40)*ms,{&restart,1});
    CHECK(health((cut+40)*ms,1000) && !probe.step(g.radio,(cut+40)*ms).down);
    CHECK(health((cut+60)*ms,700) && probe.step(g.radio,(cut+60)*ms).heavy);
    Hold::exitDuringCapture(g,*probe.room);
    CHECK(!g.radio.frame((cut+80)*ms));
}
