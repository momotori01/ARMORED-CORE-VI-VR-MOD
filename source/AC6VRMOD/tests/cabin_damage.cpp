#include "cabin_damage.hpp"
#include "voice_squad_cases.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>
using S=ac6::CockpitSparks;
using C=ac6::CabinDamage;
using Mode=S::Mode;
constexpr S::Time ms=1'000'000;
#define REQUIRE(x) do{ if(!(x)){std::fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;} }while(0)
struct Vertex {ac6::CockpitSparkMounts::Point pos,n; float u,v,part;};
static_assert(sizeof(Vertex)==36);
// Count requests only. No rendering, resource handles or effect playback.
struct Requests final:S::Native {
    bool ready{};
    unsigned calls{},stops{};
    S::Id owner{};
    Mode mode{};
    bool cableReady(S::Id,S::Id,Mode) const noexcept override {return ready;}
    bool trigger(const S::Cue& q) noexcept override {
        ++calls;owner=q.localActor;mode=q.mode;
        return true;
    }
    void stop() noexcept override {++stops;}
};
int main(int argc,char** argv){
    REQUIRE(argc==2 || argc==3);
    REQUIRE(voiceSquadCases());
    std::ifstream file(argv[1],std::ios::binary);
    char tag[8]{};unsigned n{};
    REQUIRE(file.read(tag,8) && !std::memcmp(tag,"AC6CAB03",8));
    REQUIRE(file.read(reinterpret_cast<char*>(&n),4) && n==190914);
    std::vector<Vertex> data(n);
    REQUIRE(file.read(reinterpret_cast<char*>(data.data()),sizeof(Vertex)*n));
    Requests counter;
    C bridge;
    const std::span<const Vertex> vertices(data);
    REQUIRE(!bridge.attach(counter,vertices.first(10)));
    REQUIRE(bridge.attach(counter,vertices));
    auto frame=[](S::Time t,int ap,bool stagger=false){
        return S::Frame{t*ms,3,42,S::Health{t*ms,42,ap,10000,stagger},true,false};
    };
    auto go=[&](S::Frame f,bool active=true,S::Id room=0){
        if(!bridge.stage(f,room))std::abort();
        return bridge.present(f.nowNs,active,room);
    };
    REQUIRE(!go(frame(10,2001)).lamps);
    auto low=go(frame(11,2000));
    REQUIRE(low.lamps==1 && low.event.mode==Mode::LowAP && !counter.calls);
    counter.ready=true;
    REQUIRE(go(frame(12,2000)).event.emitted && counter.calls==1);
    auto repeat=bridge.present(12*ms,true);
    REQUIRE(!repeat.event.emitted && repeat.lamps==1 && counter.calls==1);
    REQUIRE(!bridge.stage(frame(12,8000)));
    REQUIRE(go(frame(13,2001)).lamps==0 && counter.stops==1);
    auto live=go(frame(15,2001,true));
    REQUIRE(!live.lamps && live.event.mode==Mode::Surge && live.event.radio.staggered);
    REQUIRE(go(frame(16,2001)).event.mode==Mode::Off);
    REQUIRE(go(frame(18,2000),false).lamps==0);
    {
        C paused;
        auto input=frame(90,8500);
        input.active=false;
        REQUIRE(paused.stage(input,77));
        auto p=paused.present(input.nowNs,true,77);
        REQUIRE(p.inhibit && !p.down && !p.lamps);
        input=frame(100,1800);
        REQUIRE(paused.stage(input,77));
        REQUIRE(!paused.present(input.nowNs,true,77).inhibit);
        input.nowNs+=ms;
        input.down=true;
        REQUIRE(paused.stage(input,77));
        REQUIRE(paused.present(input.nowNs,false,77).inhibit);
        REQUIRE(!paused.present(input.nowNs+ms,true,78).inhibit);
    }
    auto invalid=frame(19,500);
    invalid.health->actorId=404;
    REQUIRE(!go(invalid).lamps);
    auto stale=frame(20,500);
    stale.nowNs+=150*ms;
    REQUIRE(!go(stale).lamps);
    auto empty=frame(180,0);
    REQUIRE(!go(empty).down && counter.mode!=Mode::Shutdown);
    auto down=frame(190,0);
    down.down=true;down.health.reset();
    REQUIRE(go(down).lamps==2 && counter.mode==Mode::Shutdown && counter.owner==42);
    down.nowNs=200*ms;down.localActor=0;
    unsigned prior=counter.calls;
    REQUIRE(!bridge.stage(down));
    REQUIRE(go(down,true,88).lamps==2 && counter.calls==prior);
    REQUIRE(go(frame(210,9000)).lamps==0);
    // Use an independent VoiceDamage on identical timestamps, including
    // a follow-up hit and the first clean frame at exactly three seconds.
    ac6::VoiceDamage voice;
    for(int t=300;t<=3700;t+=50){
        auto f=frame(t,t==300?9000:t<700?7400:7399);
        REQUIRE(voice.submit(*f.health));
        auto ref=voice.at(f.nowNs);
        auto effect=go(f).event;
        REQUIRE(effect.radio.heavy==ref.heavy && effect.radio.staggered==ref.staggered);
        REQUIRE((effect.mode==Mode::Surge)==(t>=350 && t<3700));
        REQUIRE(!effect.red);
    }
    // Solo and co-op never share burst history or owner identity.
    REQUIRE(bridge.stage(frame(3750,10)));
    REQUIRE(bridge.stage(frame(3750,9000),101));
    REQUIRE(!bridge.stage(frame(3750,50)));
    REQUIRE(!bridge.present(3750*ms,true,101).lamps);
    REQUIRE(go(frame(3760,5000),true,101).event.radio.heavy);
    REQUIRE(!go(frame(3770,5000),true,102).event.radio.heavy);
    REQUIRE(!bridge.present(3780*ms,true,102).lamps);
    REQUIRE(bridge.stage(frame(3790,500),102));
    REQUIRE(!bridge.present(3800*ms,true,102).lamps);
    REQUIRE(go(frame(3810,1000),true,102).event.emitted);
    unsigned stops=counter.stops;
    bridge.reset();
    REQUIRE(counter.stops==stops+1 && !bridge.present(3900*ms,true).lamps);
    bridge.detach();
    REQUIRE(go(frame(3910,1900)).lamps==1);
    REQUIRE(go(frame(3920,1900,true)).event.radio.staggered);
    if(argc==3){
        // Synthetic trusted inputs; no native provider is bound.
        std::ofstream log(argv[2]);
        log<<"ms,ap,red,heavy,staggered,mode,emitted,down\n";
        C scenario;
        for(int t=0;t<=8000;t+=25){
            const int ap=t<500?3600:t<1150?2000:t<6300?1900:t<7150?4200:t<7650?0:6000;
            const bool stagger=t>=4900 && t<5600;
            auto sample=frame(100+t,ap,stagger);
            if(!ap){sample.down=true;sample.health.reset();}
            REQUIRE(scenario.stage(sample));
            auto state=scenario.present(sample.nowNs,true);
            const auto& ev=state.event;
            REQUIRE(!ev.emitted && ev.red==(ap>0 && ap<=2000));
            REQUIRE(ev.radio.heavy==(t>=500 && t<4150));
            REQUIRE(ev.radio.staggered==stagger);
            REQUIRE((ev.mode==Mode::Surge)==(ev.radio.heavy||ev.radio.staggered));
            REQUIRE((ev.mode==Mode::Shutdown)==(!ap));
            REQUIRE(state.lamps==(ap==0?2u:ap<=2000?1u:0u));
            log<<t<<','<<ap<<','<<ev.red<<','<<ev.radio.heavy<<','<<ev.radio.staggered
               <<','<<int(ev.mode)<<','<<ev.emitted<<','<<state.down<<'\n';
        }
        log.close();
        REQUIRE(log.good());
        std::puts("PASS 321 offline presentations; no provider, zero emissions.");
    }
    std::printf("PASS AC6CAB03 %u vertices, VoiceSquad, AP, 69 VC frames, identity, pause, expiry, down, stereo, detach. Requests %u stops %u. No native effect run.\n",n,counter.calls,counter.stops);
}
