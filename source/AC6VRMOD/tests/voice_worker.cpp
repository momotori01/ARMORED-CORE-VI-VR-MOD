// Exercise the production audio worker without linking either real backend.
#include "voice_service.hpp"
#include "voice_cabin.hpp"
#include <string_view>
#include <deque>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <vector>

namespace {
using namespace ac6;
using namespace std::chrono_literals;
using Clock=std::chrono::steady_clock;
using Packet=VoiceLink::Packet;
#define CHECK(c) do{if(!(c)){std::cerr<<"Voice worker line "<<__LINE__<<" "<<#c<<"\n";return false;}}while(0)

// How much of a packet is not the tone that was said, of its power: from here on it is distorted.
constexpr double kOff=.003;
// The static of a shutdown (voice_static.hpp, E) swells from nothing over its first 80 ms: what is not the tone in the first four packets,
// of full scale. In the first one there is too little of it to be called distorted, so these are looked at together.
constexpr double kSwell[]{.0042,.0078,.0134,.0163};

struct Probe {
    struct Sent {uint64_t peer;uint32_t sequence;Clock::time_point time;bool distorted;double all,off;};
    std::mutex mutex;
    std::condition_variable changed;
    unsigned microphones{},micClosed{},channels{},channelClosed{};
    std::vector<Sent> sent;
    std::vector<float> played;
    std::deque<Packet> incoming;
    std::deque<Packet> duringOpen;
    bool failStart{},disconnected{},throwRead{},holdRead{},reading{},dropAll{};
    bool holdOpen{},opening{};
    unsigned skippedBatches{};
    Clock::time_point opened{},closed{};
    template<class F> bool wait(F pred,std::chrono::milliseconds limit=1500ms){
        std::unique_lock lock(mutex);
        return changed.wait_for(lock,limit,pred);
    }
} probe;
double staticOf(const Probe::Sent& s){return std::sqrt(s.off/200);}
// With the lock: the static begins with the first sample of packet `n`, neither a packet later nor in its middle, and as loud as it has to be.
bool swells(size_t n){
    for(size_t i=0;i<std::size(kSwell);++i){
        if(n+i>=probe.sent.size() || std::abs(staticOf(probe.sent[n+i])/kSwell[i]-1)>.15) return false;
        if(i && !probe.sent[n+i].distorted) return false;
    }
    return true;
}

struct Audio {
    bool open(){
        std::lock_guard lock(probe.mutex);
        if(probe.failStart) return false;
        while(!probe.duringOpen.empty()){
            probe.incoming.push_back(probe.duringOpen.front());
            probe.duringOpen.pop_front();
        }
        probe.opened=Clock::now();
        ++probe.microphones;
        probe.changed.notify_all();
        return true;
    }
    void close(){
        std::lock_guard lock(probe.mutex);
        ++probe.micClosed;
        probe.closed=Clock::now();
        probe.changed.notify_all();
    }
    bool read(std::span<float> samples){
        std::unique_lock lock(probe.mutex);
        if(probe.throwRead) throw std::runtime_error("test capture fault");
        probe.reading=true;
        probe.changed.notify_all();
        probe.changed.wait_for(lock,1s,[]{return !probe.holdRead;});
        probe.reading=false;
        // 500 Hz, ten periods in a block.
        for(size_t i=0;i<samples.size();++i) samples[i]=.25f*float(std::sin(6.283185307*double(i%96)/96));
        return true;
    }
    bool write(std::span<const float> samples){
        std::lock_guard lock(probe.mutex);
        probe.played.push_back(samples[900]);
        probe.changed.notify_all();
        return true;
    }
};
struct Channel {
    bool open(uint64_t id,std::span<const uint64_t> peers){
        if(id!=10 || peers.size()!=1) return false;
        std::unique_lock lock(probe.mutex);
        ++probe.channels;
        probe.opening=true;
        probe.changed.notify_all();
        probe.changed.wait_for(lock,2s,[]{return !probe.holdOpen;});
        probe.opening=false;
        return true;
    }
    bool connected()const{
        std::lock_guard lock(probe.mutex);
        return !probe.disconnected;
    }
    void close(){
        std::lock_guard lock(probe.mutex);
        ++probe.channelClosed;
        probe.changed.notify_all();
    }
    bool send(uint64_t peer,std::span<const uint8_t> data){
        if(data.size()!=Packet{}.size()) throw std::runtime_error("bad frame size");
        uint32_t seq{};
        for(unsigned i=0;i<4;++i) seq|=uint32_t(data[20+i])<<(8*i);
        std::lock_guard lock(probe.mutex);
        // The dry input is a tone: half a period later (16 samples at 16 kHz) it is the same upside down, however loud it was made
        // (voice_even.hpp). With a hiss on it, and in a gap, it is not. The first 5 ms may glide.
        double all=0,off=0;
        const auto at=[&](unsigned i){return double(int16_t(data[24+2*i]|data[25+2*i]<<8))/32768;};
        for(unsigned i=100;i<300;++i){all+=at(i)*at(i);off+=(at(i)+at(i+16))*(at(i)+at(i+16));}
        const bool distorted=all<200*.0025 || off>all*kOff;
        probe.sent.push_back({peer,seq,Clock::now(),distorted,all,off});
        probe.changed.notify_all();
        return !probe.dropAll;
    }
    size_t receive(uint64_t& peer,std::span<uint8_t> data){
        std::lock_guard lock(probe.mutex);
        if(probe.skippedBatches){
            --probe.skippedBatches;
            return (std::numeric_limits<size_t>::max)();
        }
        if(probe.incoming.empty()) return 0;
        peer=20;
        auto& p=probe.incoming.front();
        std::copy(p.begin(),p.end(),data.begin());
        probe.incoming.pop_front();
        return p.size();
    }
};

bool exercise(){
    VoicePanel panel;
    VoiceRoom room{10,77,3,{20},1};
    VoiceWorker<Audio,Channel> service;
    auto publish=[&]{service.update(room,{0,1,panel.enabled},panel);};
    auto on=[&]{panel.enabled=true;publish();};
    auto off=[&]{panel.enabled=false;publish();};
    auto closed=[](unsigned n){return probe.wait([=]{return probe.channelClosed>=n;});};
    auto silent=[](unsigned sends){
        return !probe.wait([=]{return probe.sent.size()>sends;},55ms);
    };
    auto dark=[&]{
        auto limit=Clock::now()+1s;
        while(panel.enabled && Clock::now()<limit){
            publish();
            if(panel.enabled) std::this_thread::sleep_for(2ms);
        }
        return !panel.enabled;
    };

    // A stale ON cannot subscribe to a room. Both the panel and the
    // published status must agree after the user returned the switch to OFF.
    panel.enabled=true;
    service.update({}, {0,1,true},panel);
    CHECK(panel.enabled && silent(0));
    on();
    CHECK(!panel.enabled);
    on();
    CHECK(!panel.enabled);
    off();
    service.update(room,{0,1,true},panel);
    CHECK(silent(0));
    CHECK(probe.wait([]{return probe.channels==0 && probe.microphones==0;}));
    auto stamp=Clock::now();
    on();
    CHECK(panel.enabled && probe.wait([]{return probe.played.size()>=3;}));
    off();off();off();
    CHECK(closed(1));
    unsigned sentCount{};
    {
        std::lock_guard lock(probe.mutex);
        CHECK(probe.micClosed==1 && probe.channelClosed==1);
        CHECK(probe.sent.size()>=3 && probe.sent[0].peer==20);
        CHECK(probe.sent[0].time>=stamp+18ms && probe.sent[2].time>=stamp+55ms);
        CHECK(probe.sent[1].sequence==probe.sent[0].sequence+1);
        sentCount=unsigned(probe.sent.size());
    }
    CHECK(silent(sentCount));

    // No further render publications. The worker must close by itself.
    stamp=Clock::now();
    on();
    CHECK(closed(2));
    {
        std::lock_guard lock(probe.mutex);
        CHECK(probe.microphones==2 && probe.micClosed==2 && probe.sent.size()>sentCount);
        CHECK(probe.closed>=stamp+240ms && probe.closed<stamp+1s);
        CHECK(probe.sent.back().time<stamp+260ms);
    }
    CHECK(dark());
    off();on();
    CHECK(probe.wait([]{return probe.microphones==3;}));
    room.peers[0]=30;
    publish();
    CHECK(!panel.enabled && closed(3));
    off();on();
    CHECK(probe.wait([]{return probe.sent.back().peer==30;}));
    service.update(room,{},panel);
    CHECK(!panel.enabled && closed(4));

    // Failed start, loss of connection and a thrown backend exception
    // must extinguish the lamp on the next publication and allow retry.
    {
        std::lock_guard lock(probe.mutex);
        probe.failStart=true;
    }
    off();on();
    CHECK(closed(5) && dark());
    {
        std::lock_guard lock(probe.mutex);
        probe.failStart=false;
        probe.disconnected=true;
    }
    off();on();
    CHECK(closed(6) && dark());
    {
        std::lock_guard lock(probe.mutex);
        probe.disconnected=false;
        probe.throwRead=true;
    }
    off();on();
    CHECK(closed(7) && dark());
    {
        std::lock_guard lock(probe.mutex);
        probe.throwRead=false;
        sentCount=unsigned(probe.sent.size());
    }
    off();on();
    CHECK(probe.wait([=]{return probe.sent.size()>sentCount;}));
    service.update({}, {},panel);
    CHECK(!panel.enabled && closed(8));
    panel.enabled=true;
    service.update({}, {0,1,true},panel);
    CHECK(panel.enabled && probe.wait([]{return probe.channels==8;}));
    // Same pilots, session and plan in another lobby still require manual ON.
    room.lobby=1234;
    off();on();
    CHECK(probe.wait([]{return probe.channels==9;}));
    room.lobby=1235;
    publish();
    CHECK(!panel.enabled && closed(9));
    on();
    CHECK(!panel.enabled && !probe.wait([]{return probe.channels>9;},55ms));
    return true;
}
// Reuse the same authenticated sortie and the same worker. Frames queued
// before startup and a duplicate that arrives after startup must stay silent.
bool replay(){
    VoiceRoom room{10,77,3,{20},1};
    VoicePanel panel;
    VoiceWorker<Audio,Channel> worker;
    auto set=[&](bool on){
        panel.enabled=on;
        worker.update(room,{0,1,on},panel);
    };
    auto packet=[&](uint32_t seq,float sample){
        VoiceLink tx(room,seq);
        Packet data{};
        VoiceLink::Mono mono;
        mono.fill(sample);
        tx.transmit(mono,{0,1,true},data);
        return data;
    };
    auto queue=[&](Packet data){
        std::lock_guard lock(probe.mutex);
        probe.incoming.push_back(data);
    };
    size_t played,sent;
    unsigned closed,opened;
    {
        std::lock_guard lock(probe.mutex);
        played=probe.played.size();
        closed=probe.channelClosed;
        opened=probe.microphones;
    }
    set(false);
    set(true);
    CHECK(probe.wait([&]{return probe.played.size()>played;}));
    // The second block can arrive before the first within an activation.
    {
        std::lock_guard lock(probe.mutex);
        probe.incoming.push_back(packet(0xfffffffeu,-.25f));
        probe.incoming.push_back(packet(0xfffffffdu,.25f));
    }
    CHECK(probe.wait([&]{return probe.played.size()>=played+4;}));
    set(false);
    CHECK(probe.wait([&]{return probe.channelClosed==closed+1;}));
    {
        std::lock_guard lock(probe.mutex);
        auto first=std::find_if(probe.played.begin()+played,probe.played.end(),
                                [](float x){return std::abs(x)>.01f;});
        CHECK(first!=probe.played.end() && *first>0);
        CHECK(first+1!=probe.played.end() && *(first+1)<0);
        played=probe.played.size();
    }
    queue(packet(0xffffffffu,.3f));
    set(true);
    CHECK(probe.wait([&]{return probe.played.size()>played;}));
    queue(packet(0xfffffffeu,-.25f));
    CHECK(probe.wait([&]{return probe.played.size()>=played+4;}));
    {
        std::lock_guard lock(probe.mutex);
        CHECK(std::all_of(probe.played.begin()+played,probe.played.end(),[](float v){return v==0;}));
        played=probe.played.size();
    }
    queue(packet(0,.25f));
    CHECK(probe.wait([&]{return probe.played.size()>=played+3;}));
    set(false);
    CHECK(probe.wait([&]{return probe.channelClosed==closed+2;}));
    {
        std::lock_guard lock(probe.mutex);
        CHECK(std::any_of(probe.played.begin()+played,probe.played.end(),[](float v){return v>.01f;}));
        probe.holdRead=true;
        sent=probe.sent.size();
        played=probe.played.size();
    }
    // The worker can be blocked in an old generation when OFF and ON
    // are published in adjacent frames. Discard that generation's capture.
    set(true);
    CHECK(probe.wait([]{return probe.reading;}));
    set(false);
    set(true);
    {
        std::lock_guard lock(probe.mutex);
        probe.holdRead=false;
        probe.changed.notify_all();
    }
    CHECK(probe.wait([&]{return probe.channelClosed==closed+3 && probe.played.size()>played;}));
    set(false);
    CHECK(probe.wait([&]{return probe.channelClosed==closed+4;}));
    {
        std::lock_guard lock(probe.mutex);
        CHECK(probe.microphones==opened+4 && probe.sent.size()>sent);
        CHECK(probe.sent[sent].time>=probe.opened+18ms);
        for(size_t i=1;i<probe.sent.size();++i){
            auto step=probe.sent[i].sequence-probe.sent[i-1].sequence;
            CHECK(step && step<0x80000000u);
        }
        probe.holdRead=true;
        sent=probe.sent.size();
    }
    // If rendering resumes before a blocked backend returns, the new
    // publication must not refresh a capture from before the pause.
    set(true);
    CHECK(probe.wait([]{return probe.reading;}));
    std::this_thread::sleep_for(260ms);
    set(true);
    CHECK(!panel.enabled);
    {
        std::lock_guard lock(probe.mutex);
        probe.holdRead=false;
        probe.changed.notify_all();
    }
    CHECK(probe.wait([&]{return probe.channelClosed==closed+5;}));
    {
        std::lock_guard lock(probe.mutex);
        CHECK(probe.sent.size()==sent);
        probe.dropAll=true;
    }
    // Keep presenting while the transport appears connected but cannot
    // deliver to anyone. A transient drop must not abort the first frame.
    set(false);set(true);
    auto limit=Clock::now()+2s;
    while(panel.enabled && Clock::now()<limit){
        std::this_thread::sleep_for(10ms);
        set(true);
    }
    CHECK(!panel.enabled && probe.wait([&]{return probe.channelClosed==closed+6;}));
    {
        std::lock_guard lock(probe.mutex);
        CHECK(probe.sent.size()==sent+25);
        probe.dropAll=false;
    }
    set(false);set(true);
    CHECK(probe.wait([&]{return probe.sent.size()>sent+25;}));
    // Leave ON to test joining an active worker in the destructor.
    return true;
}

bool cancelStartup(){
    VoiceRoom room{10,77,4,{20},1};
    VoicePanel panel;
    // Direct radio checks isolate the start guard from the worker's own
    // cancellation checks during its initial receive-queue drain.
    {
        auto channels=probe.channels;
        auto microphones=probe.microphones;
        Audio device;
        Channel channel;
        VoiceRadio radio(room,0,device,channel);
        VoiceStatus on{0,1,true};
        CHECK(!radio.start(on,[&]{return probe.channels==channels;}));
        CHECK(probe.microphones==microphones && probe.channelClosed==channels+1);
        CHECK(!radio.start(on,[&]{return probe.microphones==microphones;}));
        CHECK(probe.micClosed==microphones+1 && probe.channelClosed==channels+2);
    }
    VoiceWorker<Audio,Channel> worker;
    auto set=[&](bool on){
        panel.enabled=on;
        worker.update(room,{0,1,on},panel);
    };
    unsigned opened,closed;
    size_t sent;
    {
        std::lock_guard lock(probe.mutex);
        opened=probe.microphones;
        closed=probe.channelClosed;
        sent=probe.sent.size();
    }
    for(int cause=0;cause<4;++cause){
        {
            std::lock_guard lock(probe.mutex);
            probe.holdOpen=true;
        }
        set(false);
        set(true);
        CHECK(probe.wait([]{return probe.opening;}));
        if(cause==0) set(false);
        if(cause==1) worker.update({}, {},panel);
        if(cause==2) std::this_thread::sleep_for(260ms);
        {
            std::lock_guard lock(probe.mutex);
            // Invalid-only polls are not evidence of an empty channel.
            if(cause==3) probe.skippedBatches=VoiceWorker<Audio,Channel>::drainMost;
            probe.holdOpen=false;
            probe.changed.notify_all();
        }
        ++closed;
        CHECK(probe.wait([&]{return probe.channelClosed==closed;}));
        {
            std::lock_guard lock(probe.mutex);
            CHECK(probe.microphones==opened && probe.sent.size()==sent && !probe.skippedBatches);
        }
    }
    set(false);
    set(true);
    CHECK(probe.wait([&]{return probe.sent.size()>sent;}));
    set(false);
    CHECK(probe.wait([&]{return probe.channelClosed==closed+1 && probe.microphones==opened+1;}));
    return true;
}

// Use the same worker and mocks. Block the worker inside capture to
// deterministically publish several control changes before the next tick.
bool connectionWindows(){
    VoiceRoom room{10,78,5,{20},1};
    VoicePanel panel;
    VoiceWorker<Audio,Channel> worker;
    auto publish=[&](bool enabled,float volume=1,bool down=false){
        panel.enabled=enabled;
        worker.update(room,{0,volume,enabled,false,false,down},panel);
    };
    auto packet=[&](uint32_t seq){
        VoiceLink tx(room,seq);
        Packet data{};
        VoiceLink::Mono mono;
        mono.fill(.3f);
        tx.transmit(mono,{0,1,true},data);
        return data;
    };
    auto block=[](){
        {std::lock_guard lock(probe.mutex);probe.holdRead=true;}
        return probe.wait([]{return probe.reading;});
    };
    auto release=[](){
        std::lock_guard lock(probe.mutex);
        probe.holdRead=false;probe.changed.notify_all();
    };
    auto played=[](size_t n){return probe.wait([=]{return probe.played.size()>=n;});};
    auto sent=[](size_t n){return probe.wait([=]{return probe.sent.size()>=n;});};
    auto audible=[](size_t from){
        std::lock_guard lock(probe.mutex);
        return std::any_of(probe.played.begin()+from,probe.played.end(),[](float x){return std::abs(x)>.01f;});
    };
    size_t p,n;
    unsigned closed;
    {
        std::lock_guard lock(probe.mutex);
        CHECK(probe.incoming.empty());
        probe.duringOpen={packet(10),packet(11)};
        p=probe.played.size();
        closed=probe.channelClosed;
    }
    publish(false);publish(true);
    CHECK(played(p+3));
    {
        std::lock_guard lock(probe.mutex);
        probe.incoming={packet(11),packet(10)}; // delayed copies
    }
    publish(true);
    CHECK(played(p+6));
    bool startupLeak=audible(p);
    {
        std::lock_guard lock(probe.mutex);
        p=probe.played.size();
        probe.incoming={packet(12),packet(13)};
    }
    publish(true);
    CHECK(played(p+3) && audible(p));
    CHECK(block());
    {
        std::lock_guard lock(probe.mutex);
        p=probe.played.size();
        for(unsigned i=14;i<36;++i) probe.incoming.push_back(packet(i));
    }
    publish(true,0);publish(true);
    release();
    CHECK(played(p+3));
    bool muteLeak=audible(p);
    {
        std::lock_guard lock(probe.mutex);
        CHECK(probe.incoming.empty());
        p=probe.played.size();
        probe.incoming={packet(36),packet(37)};
    }
    publish(true);
    CHECK(played(p+3) && audible(p));

    // OFF/ON while an old worker is still returning, and a shutdown then: it is on the first block.
    CHECK(block());
    {std::lock_guard lock(probe.mutex);n=probe.sent.size();}
    publish(false);publish(true);publish(true,1,true);
    release();
    CHECK(sent(n+std::size(kSwell)));
    bool missedDown;
    {std::lock_guard lock(probe.mutex);missedDown=!swells(n);}
    publish(false);
    CHECK(probe.wait([&]{return probe.channelClosed==closed+2;}));
    {std::lock_guard lock(probe.mutex);n=probe.sent.size();}
    publish(true,1,true);
    CHECK(sent(n+std::size(kSwell)));
    // A radio that opens while the AC is down has the noise, too.
    bool openedClean;
    {std::lock_guard lock(probe.mutex);openedClean=!swells(n);}
    publish(true);
    CHECK(block());
    {std::lock_guard lock(probe.mutex);n=probe.sent.size();}
    publish(true,1,true);publish(true);
    release();
    CHECK(sent(n+3));
    // Down and up between two blocks: the cabin has not shown it either, and nothing of it is on the voice.
    bool ghost;
    {
        std::lock_guard lock(probe.mutex);
        // Also not the little that is in the first packet of a shutdown.
        ghost=std::any_of(probe.sent.begin()+n,probe.sent.begin()+n+3,[](const auto& s){return s.distorted || staticOf(s)>kSwell[0]/8;});
    }
    publish(false);
    CHECK(probe.wait([&]{return probe.channelClosed==closed+3;}));
    {
        std::lock_guard lock(probe.mutex);
        n=probe.sent.size();
        // As many as it takes at most: the line never came to an end, so nothing is started.
        for(unsigned i=0;i<VoiceWorker<Audio,Channel>::drainMost;++i) probe.duringOpen.push_back(packet(50+i));
    }
    publish(true);
    CHECK(probe.wait([&]{return probe.channelClosed==closed+4 || probe.sent.size()>n;}));
    publish(false);
    CHECK(probe.wait([&]{return probe.channelClosed==closed+4;}));
    bool fullStartup;
    {
        std::lock_guard lock(probe.mutex);
        fullStartup=probe.sent.size()!=n;
        probe.incoming.clear();
    }
    std::cout<<"Voice connection: startup leak="<<startupLeak<<" mute leak="<<muteLeak
             <<" missed crash="<<missedDown<<" opened clean="<<openedClean<<" ghost of a shutdown="<<ghost
             <<" full startup="<<fullStartup<<std::endl;
    CHECK(!startupLeak && !muteLeak && !missedDown && !openedClean && !ghost && !fullStartup);
    return true;
}

// The cut of a shutdown in the real worker: nothing goes out for longer than a line that takes nothing is kept, and still
// the microphone and the channel stay open, COM stays on, and the voice is back by itself.
bool cutAndBack(){
    VoiceRoom room{10,91,8,{20},1};
    VoicePanel panel;
    VoiceWorker<Audio,Channel> worker;
    // The cabin tells the time since the stop with every picture, -1: the AC is up.
    const auto show=[&](std::int64_t since,std::chrono::milliseconds length){
        for(const auto from=Clock::now();;std::this_thread::sleep_for(10ms)){
            const auto gone=Clock::now()-from;
            if(gone>=length) return;
            VoiceStatus s{0,1,panel.enabled};
            s.down=since>=0;
            if(s.down){s.since=since+std::chrono::duration_cast<std::chrono::nanoseconds>(gone).count();s.stop=5;}
            worker.update(room,s,panel);
        }
    };
    const auto sent=[]{std::lock_guard lock(probe.mutex);return probe.sent.size();};
    const auto closed=[]{std::lock_guard lock(probe.mutex);return probe.channelClosed+probe.micClosed;};
    show(-1,20ms);
    panel.enabled=true;
    const auto n=sent();
    show(-1,300ms);
    CHECK(sent()>n+5);
    const auto before=closed();
    {std::lock_guard lock(probe.mutex);CHECK(!probe.sent.back().distorted);}
    const auto last=sent();
    show(RadioDown::off-200'000'000,400ms);
    const auto cut=sent();
    // No word is left there, so a packet without anything would be called distorted as well: the static itself has to be in them.
    {
        std::lock_guard lock(probe.mutex);
        CHECK(probe.sent.back().distorted);
        CHECK(std::count_if(probe.sent.begin()+last,probe.sent.end(),[](const auto& s){return staticOf(s)>.012;})>=2);
    }
    show(RadioDown::off+300'000'000,1200ms);
    CHECK(sent()==cut && closed()==before && panel.enabled && panel.lampSignal()==1 && worker.now().open && worker.now().fall==VoiceFall::Cut);
    show(RadioDown::on-100'000'000,500ms);
    CHECK(sent()>cut+10 && closed()==before && worker.now().fall==VoiceFall::Faint);
    // The hiss on the words, over eight packets: in a single one it is now more and now less.
    {
        std::lock_guard lock(probe.mutex);
        double all=0,off=0;
        for(size_t i=cut+2;i<cut+10;++i){all+=probe.sent[i].all;off+=probe.sent[i].off;}
        std::cout<<"the hiss after the return: "<<off/all/kOff<<" times what it takes\n";
        CHECK(all>8*200*.0025 && off>all*kOff);
    }
    show(-1,300ms);
    CHECK(closed()==before && worker.now().fall==VoiceFall::None);
    {std::lock_guard lock(probe.mutex);CHECK(!probe.sent.back().distorted);}
    std::cout<<"PASS the cut of a shutdown: one microphone, one channel, COM as it stands, back by itself\n";
    return true;
}
}
int main(int argc,char** argv){
    if(argc==2 && std::string_view(argv[1])=="--counter") return cutAndBack()?0:1;
    if(!exercise() || !replay() || !cancelStartup() || !connectionWindows() || !cutAndBack()) return 1;
    if(probe.micClosed!=probe.microphones || probe.channelClosed!=probe.channels) return 1;
    std::cout<<"Voice worker mock lifecycle, recovery and packet order OK\n";
}
