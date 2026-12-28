// Two independent workers. All device I/O is synthetic and all packets stay
// in memory. No Steam, microphone, playback device, XR runtime or game.
#include "voice_service.hpp"
#include "voice_squad.hpp"
#include "coop_messages.hpp"
#include <cmath>
#include <deque>
#include <iostream>

namespace {
using namespace ac6;
using namespace std::chrono_literals;
namespace wire=ac6::coopwire;
using Clock=std::chrono::steady_clock;
using Id=CoopLobby::Id;
using Packet=VoiceLink::Packet;
constexpr Id account[]={101,202};
constexpr Id lobby=77;
#define CHECK(c) do{ if(!(c)){std::cerr<<"Voice sortie line "<<__LINE__<<" "<<#c<<"\n";return false;} }while(0)

struct Endpoint {
    bool connected{};
    unsigned opened{},closed{},sent{},heard{},distorted{},oldReads{},quietBlocks{};
    std::deque<Packet> inbox;
    std::optional<Packet> first;
};
std::mutex guard;
Endpoint line[2];
bool quietFixture{};

template<unsigned I> struct Audio {
    bool open(){std::lock_guard lock(guard);++line[I].opened;return true;}
    void close(){std::lock_guard lock(guard);++line[I].closed;}
    bool read(std::span<float> mono){
        std::lock_guard lock(guard);
        // A tone of 500 Hz, ten of its waves in a block: the noise of a hit rides on what is spoken, and a level that stands still is not (BACKLOG 212).
        for(size_t i=0;i<mono.size();++i) mono[i]=quietFixture?0.f:.20f*float(std::sin(6.283185307*double(i%96)/96));
        return true;
    }
    bool write(std::span<const float> stereo){
        std::lock_guard lock(guard);
        // Ignore the first and last 5 ms so RX fades cannot be mistaken for damage noise. What is left beside the tone, in five of
        // its waves, is that noise: a clean voice has a five-hundredth of itself there, the weakest noise a sixteenth.
        float lo=1,hi=-1;
        double c=0,s=0,all=0;
        for(unsigned i=480;i<1440;i+=2){
            lo=(std::min)(lo,stereo[i]);
            hi=(std::max)(hi,stereo[i]);
            const double a=6.283185307*double(i/2%96)/96,v=stereo[i];
            c+=v*std::cos(a);s+=v*std::sin(a);all+=v*v;
        }
        const double beside=std::sqrt((std::max)(0.,all-(c*c+s*s)/240)/480),whole=std::sqrt(all/480);
        if(hi>.01f || lo<-.01f){
            ++line[I].heard;
            line[I].quietBlocks=0;
        }else ++line[I].quietBlocks;
        if(beside>.02*whole+.001) ++line[I].distorted;
        return true;
    }
};
template<unsigned I> struct Channel {
    bool open(Id self,std::span<const Id> others){
        if(self!=account[I] || others.size()!=1 || others[0]!=account[1-I]) return false;
        std::lock_guard lock(guard);
        line[I].connected=true;
        return true;
    }
    bool connected() const {std::lock_guard lock(guard);return line[I].connected;}
    void close(){std::lock_guard lock(guard);line[I].connected=false;}
    bool send(Id to,std::span<const std::uint8_t> bytes){
        if(to!=account[1-I] || bytes.size()!=Packet{}.size()) return false;
        Packet p;
        std::copy(bytes.begin(),bytes.end(),p.begin());
        std::lock_guard lock(guard);
        if(!line[I].first) line[I].first=p;
        ++line[I].sent;
        if(line[1-I].connected) line[1-I].inbox.push_back(p);
        return true;
    }
    std::size_t receive(Id& source,std::span<std::uint8_t> bytes){
        std::lock_guard lock(guard);
        auto& q=line[I].inbox;
        if(q.empty() || bytes.size()!=Packet{}.size()) return 0;
        source=account[1-I];
        if(quietFixture && line[1-I].first==q.front()) ++line[I].oldReads;
        std::copy(q.front().begin(),q.front().end(),bytes.begin());
        q.pop_front();
        return bytes.size();
    }
};

template<unsigned I> struct Station {
    VoiceWorker<Audio<I>,Channel<I>> worker;
    VoicePower power;
    VoicePanel panel;
    void publish(const std::optional<VoiceSquad>& frame){
        if(!frame){
            power={};
            worker.update({}, {},panel);
            return;
        }
        power.step(frame->frameNs,frame->down);
        worker.update(frame->room,{-.45f,panel.volume,panel.enabled,false,false,frame->down,power.since(frame->frameNs),power.stopped},panel);
    }
    // Re-arm by moving a synthetic index finger across the physical toggle.
    bool arm(){
        if(panel.enabled) return false;
        GlovePose hands[2]{};
        auto& hand=hands[0];
        hand.visible=true;
        hand.grip=hand.index=.15f;
        auto offset=Ignition::fingertip(hand,0),pin=panel.tip();
        for(auto p:{plus(pin,scale(panel.out,.06f)),pin,plus(pin,scale(panel.up,.015f))}){
            hand.basis.position=minus(p,offset);
            panel.update(hands,.011f,true);
        }
        return panel.enabled;
    }
};

struct Sortie {
    CoopLobby host{account[0],lobby};
    CoopGuest guest{account[1],lobby,account[0]};
    Station<0> a;
    Station<1> b;
    Id deployment{},plan{},tick{};
    Clock::time_point origin=Clock::now();
    XrTime now() const {
        return 1+std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-origin).count();
    }
    bool launch(Id id){
        CHECK(host.selectMission(8) && host.equipHost(101,2));
        CHECK(host.equipGuest(account[1],{lobby,account[1],host.session().revision(),1},202,1));
        plan=host.session().revision();deployment=id;tick=0;
        auto vote=wire::ready({lobby,account[1],plan,1},true);
        CHECK(wire::receiveReady(host,account[1],vote) && !wire::receiveReady(host,account[1],vote));
        CHECK(host.launch(plan,deployment));
        auto start=wire::launch(host);
        CHECK(start && wire::receiveLaunch(guest,account[0],id,plan,*start));
        CHECK(!wire::receiveLaunch(guest,account[0],id,plan,*start));
        CHECK(!VoiceSquad::from(host,account[0],now(),1) && !VoiceSquad::from(guest,account[1],now(),1));
        return publish();
    }
    bool publish(std::span<const CoopSession::Event> events={}){
        CHECK(host.resolve(deployment,plan,++tick,events).accepted);
        auto state=wire::recovery(host);
        CHECK(state && wire::receiveRecovery(guest,account[0],*state));
        CHECK(!wire::receiveRecovery(guest,account[0],*state) && guest.status()==host.status());
        auto t=now();
        auto h=VoiceSquad::from(host,account[0],t,t);
        auto g=VoiceSquad::from(guest,account[1],t,t);
        CHECK(h && g && !h->down && g->down==host.session().pilot(account[1])->down);
        a.publish(h);b.publish(g);
        return true;
    }
    template<class Predicate>
    bool until(Predicate done,std::chrono::milliseconds timeout=1500ms){
        auto end=Clock::now()+timeout;
        do {
            CHECK(publish());
            {std::lock_guard lock(guard);if(done()) return true;}
            std::this_thread::sleep_for(10ms);
        }while(Clock::now()<end);
        return false;
    }
    bool exercise(){
        CoopLobby::Member members[]={{account[0],true,true},{account[1],true,true}};
        CHECK(host.sync(lobby,account[0],account[0],true,{members,1}) &&
              host.invited(account[1],true,true) && host.sync(lobby,account[0],account[0],true,members));
        CHECK(guest.sync(lobby,account[1],account[0],true,members));
        CHECK(launch(500));
        CHECK(!a.panel.enabled && !b.panel.enabled && a.arm() && b.arm());
        CHECK(until([]{return line[0].heard>=3 && line[1].heard>=3;}));
        CoopSession::Event loss[]={{CoopSession::Action::Down,account[1],0}};
        auto start=Clock::now();
        CHECK(publish(loss));
        auto down=wire::recovery(host);
        CHECK(down && a.panel.enabled && b.panel.enabled);
        // Broken, then static, then cut off (RadioDown). COM and everything that is open stays.
        constexpr auto tail=std::chrono::milliseconds(RadioDown::off/1'000'000),back=std::chrono::milliseconds(RadioDown::on/1'000'000);
        CHECK(until([&]{return b.worker.now().fall==VoiceFall::Cut;},tail+1500ms));
        auto duration=std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-start);
        if(duration<tail-100ms || duration>=tail+1000ms)
            std::cerr<<"Voice sortie cutoff "<<duration.count()<<" ms\n";
        CHECK(duration>=tail-100ms && duration<tail+1000ms);
        unsigned sent,interference,allyHeard;
        {
            std::lock_guard lock(guard);
            // The normal ally receives interference but never acquires it on their own uplink.
            CHECK(a.panel.enabled && b.panel.enabled && line[0].connected && !line[0].closed && line[1].connected && !line[1].closed &&
                  line[0].distorted>20 && !line[1].distorted && line[1].opened==1);
            sent=line[1].sent;
        }
        auto hold=Clock::now()+600ms;
        CHECK(until([&]{return Clock::now()>=hold && line[0].quietBlocks>=4;}));
        {
            // Let the ally play out the final damaged packets already queued
            // in its jitter buffer before the voice comes back.
            std::lock_guard lock(guard);
            CHECK(line[1].sent<=sent+1 && b.panel.enabled && line[1].opened==1 && line[1].connected);
            sent=line[1].sent;interference=line[0].distorted;allyHeard=line[0].heard;
        }
        // Back by itself, under the faint noise of an AC that is still down.
        CHECK(until([&]{return line[0].heard>=allyHeard+4;},back-tail+1500ms));
        const auto returned=std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-start);
        CHECK(returned>=back-100ms && returned<back+1000ms);
        {std::lock_guard lock(guard); CHECK(line[1].sent>sent && line[0].distorted>interference && line[1].opened==1 && !line[1].closed);}
        auto list=guest.roster();
        CHECK(list);
        auto restart=wire::restart(lobby,*list,account[1],1,1);
        wire::RestartInbox inbox;
        CHECK(inbox.receive(host,account[1],1,restart) && !inbox.receive(host,account[1],1,restart));
        CHECK(host.standby(deployment,plan,account[1],1,account[0])); // host REBOOT READY
        CHECK(publish(inbox.events(host)));
        inbox.clear();
        CHECK(!wire::receiveRecovery(guest,account[0],*down) && guest.status()==host.status());
        // A restart consumes no kit.
        CHECK(!host.session().pilot(account[1])->down && host.session().pilot(account[0])->kits==2);
        auto end=wire::garage(host);
        CHECK(end && wire::receiveGarage(guest,account[0],*end) && !wire::receiveGarage(guest,account[0],*end));
        CHECK(host.returnToGarage(deployment));
        a.publish(VoiceSquad::from(host,account[0],now(),1));
        b.publish(VoiceSquad::from(guest,account[1],now(),1));
        CHECK(!a.panel.enabled && !b.panel.enabled);
        auto deadline=Clock::now()+1s;
        for(;;){
            {std::lock_guard lock(guard); if(!line[0].connected && !line[1].connected) break;}
            CHECK(Clock::now()<deadline);
            std::this_thread::sleep_for(5ms);
        }
        {
            std::lock_guard lock(guard);
            quietFixture=true;
            for(unsigned i=0;i<2;++i){
                CHECK(line[i].first);
                line[i].heard=0;
                line[1-i].inbox.push_back(*line[i].first);
            }
        }
        CHECK(launch(501));
        CHECK(!wire::receiveGarage(guest,account[0],*end) && !inbox.receive(host,account[1],1,restart));
        CHECK(!a.panel.enabled && !b.panel.enabled && a.arm() && b.arm());
        CHECK(until([]{return line[0].opened==2 && line[1].opened==2;}));
        auto fresh=VoiceRoom::from(host.roster(),account[0],host.lobbyId());
        CHECK(fresh);
        auto after=Clock::now()+220ms;
        {
            std::lock_guard lock(guard);
            // Repeat after startup draining, while new audio is silent.
            for(unsigned i=0;i<2;++i){
                CHECK(line[i].oldReads==1 && !VoiceLink::packetNumber(*fresh,*line[i].first));
                line[1-i].inbox.push_back(*line[i].first);
            }
        }
        CHECK(until([&]{return Clock::now()>=after;}));
        {
            std::lock_guard lock(guard);
            CHECK(line[0].connected && line[1].connected && !line[0].heard && !line[1].heard &&
                  line[0].oldReads==2 && line[1].oldReads==2);
        }
        std::cout<<"Two stations: guest cutoff "<<duration.count()
                 <<" ms, back by itself after "<<returned.count()<<" ms (faint radio), REBOOT READY, no kit, no previous-sortie audio\n";
        return true;
    }
};
} // namespace
int main(){return Sortie{}.exercise()?0:1;}
