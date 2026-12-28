// CPU integration. A real COOP status stream, synthetic 1 kHz PCM, no I/O
// other than a CSV of numeric comparisons. Each row starts a 20 ms block.
#include "coop_messages.hpp"
#include "voice_squad.hpp"
#include "voice_cabin.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
namespace {
using namespace ac6;
namespace wire=ac6::coopwire;
using Id=CoopSession::Id;
using Event=CoopSession::Event;
using Act=CoopSession::Action;
constexpr Id leader=11,self=22,room=123,session=900,actor=77;
constexpr XrTime period=20'000'000;
// A shutdown in 20 ms blocks: cut off after T, back after K (RadioDown).
constexpr unsigned T=VoiceTx::cutoff/(VoiceTx::sampleRate/50),K=VoiceTx::returns/(VoiceTx::sampleRate/50);
// Three of them: one that is over after half a second, one that the cabin never sees, one that goes on to the end.
constexpr unsigned B=400,C=B+50,end=C+K+50;
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"lamp line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)

void flip(VoicePanel& panel){
    bool before=panel.enabled;
    GlovePose hands[2]{};
    auto& g=hands[0];
    g.visible=true;g.grip=g.index=.15f;
    auto tip=Ignition::fingertip(g,0),pin=panel.tip();
    for(auto p:{plus(pin,scale(panel.out,.06f)),pin,plus(pin,scale(panel.up,before?-.015f:.015f))}){
        g.basis.position=minus(p,tip);
        panel.update(hands,.011f,true);
    }
    CHECK(panel.enabled!=before);
}
struct Fixture {
    CoopLobby host{leader,room};
    CoopGuest guest{self,room,leader};
    Id plan{};
    VoicePanel panel;
    VoicePower power;
    CabinDamage cabin;
    std::optional<VoiceLink> tx,rx;
    VoiceLink::Mono tone{};
    VoiceLink::Packet dry{};
    Fixture(){
        CoopLobby::Member members[]={{leader,true,true},{self,true,true}};
        CHECK(host.sync(room,leader,leader,true,{members,1}));
        CHECK(host.invited(self,true,true) && host.sync(room,leader,leader,true,members));
        CHECK(guest.sync(room,self,leader,true,members));
        CHECK(host.selectMission(8) && host.equipHost(101,3));
        CHECK(host.equipGuest(self,{room,self,host.session().revision(),1},202,2));
        plan=host.session().revision();
        CHECK(host.ready(self,{room,self,plan,2},true) && host.launch(plan,session));
        auto launch=wire::launch(host);
        CHECK(launch && wire::receiveLaunch(guest,leader,session,plan,*launch));
        auto g=VoiceRoom::from(guest.roster(),self,room);
        auto h=VoiceRoom::from(host.roster(),leader,room);
        CHECK(g && h);
        tx.emplace(*g);rx.emplace(*h);
        for(unsigned i=0;i<tone.size();++i) tone[i]=.18f*std::sin(6.283185307f*(i%48)/48);
        VoiceLink::Mono blank{};
        CHECK(rx->transmit(blank,{0,1,true},dry));
        auto input=tone;
        CHECK(VoiceLink(*g).transmit(input,{0,1,true},dry));
    }
    void run(std::ostream& csv){
        XrTime accepted=0;
        unsigned extended=0,broken=0,all=0,faint=0,gaps=0;
        std::optional<wire::Packet> delayed;
        csv<<"ms,status_age_ms,shutdown,down,all_down,kits,ap,alert,surge,manual,lamp,send,wet,delivered,rx_rms,pcm_delta,since_ms\n";
        for(unsigned t=0;t<end;++t){
            XrTime now=1+t*period;
            Event actions[2]{};
            unsigned count=0;
            if(t==350) actions[count++]={Act::Down,self,0};
            // The host's own REBOOT STANDBY reached READY (leader nearby).
            if(t==370) CHECK(host.standby(session,plan,self,1,leader));
            if(t==375) actions[count++]={Act::RestartComplete,self,1,1};
            if(t==B) actions[count++]={Act::Down,self,1};
            if(t==B+3) actions[count++]={Act::RestartComplete,self,2,1};
            if(t==C){
                actions[count++]={Act::Down,self,2};
                actions[count++]={Act::Down,leader,0};
            }
            if(t==C+10) actions[count++]={Act::RestartComplete,self,3,1};
            auto result=host.resolve(session,plan,t+1,{actions,count});
            CHECK(result.accepted && result.count==unsigned(t==375 || t==B+3));
            // READY of the second shutdown; a wiped squad has no rescuer.
            if(t==B+1) CHECK(host.standby(session,plan,self,2,leader));
            if(t==C+5) CHECK(!host.standby(session,plan,self,3,leader));
            auto packet=wire::recovery(host);
            CHECK(packet);
            if(t==B) delayed=packet;
            const bool missing=(t>=157 && t<=167) || (t>=B && t<B+5);
            if(!missing){
                CHECK(wire::receiveRecovery(guest,leader,*packet));
                accepted=now;
            }
            if(t==B+6) CHECK(delayed && !wire::receiveRecovery(guest,leader,*delayed));
            auto roster=guest.status();
            // A restart consumes no repair kit, neither the rescuer's nor its own.
            CHECK(roster && roster->kits[0]==3u && roster->kits[1]==2u);
            int ap=t<20?1000:t<165?850:849;
            auto squad=VoiceSquad::from(guest,self,now,accepted,actor,
                       VoiceDamage::Sample{now,actor,ap,1000,t==330});
            CHECK(squad && squad->down==((t>=350 && t<375) || t>=C));
            auto local=VoiceSquad::from(host,leader,now,now);
            CHECK(local && local->down==(t>=C));
            CHECK(squad->localShutdown==roster->shutdown[1] && local->localShutdown==roster->shutdown[0]);
            CHECK(cabin.stage({now,plan,actor,squad->health,true,squad->down},session));
            auto effect=cabin.present(now,true,session);
            auto other=cabin.present(now,true,session);
            CHECK(effect.lamps==other.lamps && !other.event.emitted);
            CHECK((effect.lamps==2)==squad->down && effect.inhibit==squad->down);
            bool manual=t==1 || t==C+T+15 || t==C+T+37;     // the last two while the voice is cut off
            if(manual) flip(panel);
            auto status=cockpitVoice(panel,power,now,VoicePlace::seated(),true,squad->down,effect);
            CHECK(status.down==squad->down && status.since==(t>=350 && t<375?(t-350)*period:t>=C?(t-C)*period:0));
            // The lamp of COM is where the hand has put it, whatever happens to the voice.
            const bool green=panel.lampSignal()>.5f,cut=t>=C+T && t<C+K;
            CHECK(green==(t>=1 && !(t>=C+T+15 && t<C+T+37)));
            auto input=tone;
            VoiceLink::Packet out{};
            bool sent=tx->transmit(input,status,out);
            CHECK(sent==(green && !cut) && panel.enabled==green && status.enabled==green);
            CHECK(status.heavy==(t>=20 && t<315) && status.staggered==(t==330));
            CHECK((effect.event.mode==CockpitSparks::Mode::Surge)==(status.heavy || status.staggered));
            double diff=0;
            if(sent) for(unsigned i=24;i<VoiceLink::pcmEnd;i+=2){
                auto pcm=[&](const auto& buf){
                    return int(std::bit_cast<std::int16_t>(std::uint16_t(buf[i]+256u*buf[i+1])));
                };
                double delta=(pcm(out)-pcm(dry))/32768.;
                diff+=delta*delta;
            }
            bool wet=diff>1.e-7;
            bool delivered=sent && !(t>=165 && t<168);
            if(delivered) CHECK(rx->ingest(self,out));
            else if(sent) ++gaps;
            VoiceLink::Stereo mix{};
            rx->mix(mix,{-.45f,1,true});
            double powerSum=0;
            for(float v:mix){CHECK(std::isfinite(v));powerSum+=v*v;}
            if(t>=20 && t<315){CHECK(wet && green);++extended;}
            if(t==167 || t==168 || (t>=C+T+2 && t<C+K)) CHECK(powerSum==0);
            if(t==169 || t==175 || t==376 || t==C+K+1) CHECK(powerSum>0);
            if(t==330) CHECK(green && wet);
            if(t==316) CHECK(!wet && green);
            if(t>=350 && t<375){CHECK(wet && green);++broken;}
            if(t>=376 && t<C) CHECK(sent && !wet);          // up again: whole at once, and a shutdown that nobody saw is none
            if(t>=B && t<B+5) CHECK(!effect.inhibit && !effect.lamps && !squad->down);
            if(t>=C && t<C+T){CHECK(wet && green && roster->downMask==3);++all;}
            if(t>=C+K){CHECK(sent && wet && effect.lamps==2);++faint;}
            csv<<t*20<<','<<(now-accepted)/1'000'000<<','<<roster->shutdown[1]<<','<<squad->down<<','
               <<(roster->downMask==3)<<','<<roster->kits[0]<<','<<ap<<','<<effect.lamps<<','
               <<status.heavy<<','<<manual<<','<<green<<','<<sent<<','<<wet<<','<<delivered<<','
               <<std::sqrt(powerSum/mix.size())<<','<<std::sqrt(diff/320)<<','<<status.since/1'000'000<<'\n';
        }
        CHECK(csv && extended==295 && broken==25 && all==T && faint==50 && gaps==3);
        std::printf("%u blocks, heavy=%u drops=%u restart after %u, wipe=%u and back for %u, COM moved by nothing but a hand\n",
                    end,extended,gaps,broken,all,faint);
    }
};
}
int main(int argc,char** argv){
    CHECK(argc==2);
    std::ofstream csv(argv[1]);
    CHECK(csv);
    Fixture{}.run(csv);
    csv.close();CHECK(csv);
}
