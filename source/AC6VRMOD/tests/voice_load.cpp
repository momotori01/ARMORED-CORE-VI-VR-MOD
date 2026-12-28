// CPU only. No audio endpoints, Steam API, files, game or wall-clock sleeps.
#include "voice_radio.hpp"
#include "voice_local_health.hpp"
#include "voice_tx_cases.hpp"
#include "voice_rx_cases.hpp"
#include <cstring>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string_view>

namespace {
using namespace ac6;
using Packet=VoiceLink::Packet;
using Mono=VoiceLink::Mono;
using Clock=std::chrono::steady_clock;
using Id=std::uint64_t;
constexpr VoiceRoom squad{10,71,82,{20,30,40},3,99,5};
constexpr VoiceStatus on{-.4f,.75f,true};
#define CHECK(c) do{if(!(c)){std::fprintf(stderr,"load line %d: %s\n",__LINE__,#c);std::exit(1);}}while(0)
struct Mic {
    bool deny{},opened{},lose{},gap{},full{};
    unsigned reads{},writes{},stops{},silent{};
    Mono tone{};
    Mic(){for(unsigned i=0;i<tone.size();++i) tone[i]=.12f*std::sin(6.283185307f*(i%48)/48);}
    bool open(){return opened=!deny;}
    bool available()const{return opened;}
    void close(){opened=false;++stops;}
    bool read(std::span<float> dst){
        ++reads;
        // A rejected read may contain private, nonzero partial samples.
        if(gap || lose) std::fill(dst.begin(),dst.end(),.6875f);
        else std::copy(tone.begin(),tone.end(),dst.begin());
        if(lose) opened=false;
        return opened && !gap;
    }
    bool write(std::span<const float> out){
        ++writes;
        double l=0,r=0;
        for(unsigned i=0;i<out.size();i+=2){
            CHECK(std::isfinite(out[i]) && std::isfinite(out[i+1]));
            CHECK(std::abs(out[i])<1 && std::abs(out[i+1])<1);
            l+=out[i]*out[i];
            r+=out[i+1]*out[i+1];
        }
        if(l+r<.01) ++silent;
        else CHECK(l>r);
        return !full;
    }
};
struct Wire {
    Packet tx{},rx{};
    unsigned sends{},polls{},pending{},stops{};
    bool online{},flood{};
    bool open(Id self,std::span<const Id> peers){return online=self==10 && peers.size()==3;}
    bool connected()const{return online;}
    void close(){online=false;++stops;}
    bool send(Id peer,std::span<const std::uint8_t> data){
        CHECK(online && squad.slot(peer) && data.size()==tx.size());
        ++sends;
        std::copy(data.begin(),data.end(),tx.begin());
        return true;
    }
    std::size_t receive(Id& peer,std::span<std::uint8_t> dst){
        ++polls;
        if(flood) return SIZE_MAX;
        if(!pending) return 0;
        peer=squad.peers[--pending];
        std::copy(rx.begin(),rx.end(),dst.begin());
        return rx.size();
    }
};
auto active=[](){return true;};

void faults(bool before){
    Mic mic;Wire wire;
    VoiceRadio radio(squad,1,mic,wire);
    mic.deny=true;
    CHECK(!radio.start(on) && !mic.reads && !wire.online && !wire.sends);
    mic.deny=false;
    CHECK(radio.start(on));
    mic.gap=true;
    wire.flood=true;
    for(unsigned i=1;i<=25;++i) CHECK(radio.tick(on,active)==(i<25));
    CHECK(!mic.opened && !wire.online && mic.writes==25 && wire.polls==25*12);
    std::printf("25 invalid reads: %u peer sends, %u bounded polls\n",wire.sends,wire.polls);
    if(!before) CHECK(!wire.sends);
    Mic unplug;Wire bus;
    VoiceRadio lost(squad,0,unplug,bus);
    CHECK(lost.start(on));
    unplug.lose=true;
    bool running=lost.tick(on,active);
    std::printf("device lost: tick continued=%u peer sends=%u\n",unsigned(running),bus.sends);
    if(!before) CHECK(!running && !bus.sends && !unplug.writes && !bus.online);
    Mic muted;Wire ch;
    VoiceRadio off(squad,0,muted,ch);
    CHECK(!off.start({}) && !muted.opened && !ch.online);
    CHECK(off.start(on) && !off.tick({},active) && !muted.reads && !ch.sends && !muted.opened);
    Mic blocked;Wire out;
    VoiceRadio playback(squad,0,blocked,out);
    CHECK(playback.start(on));blocked.full=true;
    for(unsigned i=1;i<=25;++i) CHECK(playback.tick(on,active)==(i<25));
    CHECK(!blocked.opened && !out.online);
    Mic tail;Wire air;
    VoiceRadio down(squad,0,tail,air);
    auto state=on;state.down=true;
    CHECK(down.start(on));
    unsigned missed=0;
    // 20 ms blocks: broken for the first of these two numbers, silent up to the second. The device and the line stay.
    constexpr unsigned tailBlocks=VoiceTx::cutoff/(VoiceTx::sampleRate/50),backBlocks=VoiceTx::returns/(VoiceTx::sampleRate/50);
    for(unsigned i=1;i<=backBlocks+10;++i){
        tail.gap=(i%17==0 || i==tailBlocks);
        missed+=tail.gap && (i<=tailBlocks || i>backBlocks);
        CHECK(down.tick(state,active) && tail.opened && air.online);
        if(i>tailBlocks && i<=backBlocks) CHECK(air.sends==3*(tailBlocks-missed));
    }
    CHECK(air.sends==3*(tailBlocks+10-missed));
    std::printf("PASS shutdown for %u ticks and back after %u, including %u missing blocks, OFF, startup denial, playback full\n",
                tailBlocks,backBlocks,missed);
}

void burst(bool before){
    unsigned silent=0,stale=0;
    for(unsigned phase=0;phase<256;++phase){
        VoiceRx rx;
        Mono m{};
        VoiceLink::Stereo out{};
        const auto first=UINT32_MAX-phase%5;
        for(unsigned n=0;n<5;++n){
            m.fill(.0625f*(n+1));
            CHECK(rx.push(0,first+n,m));
            if(!n) rx.render(out,-1,1,true); // ordinary one-block prime
        }
        for(unsigned i=0;i<4;++i){
            rx.render(out,-1,1,true);
            if(out[1918]==0) ++silent;
            else if(out[1918]!=.0625f*(i+2)) ++stale;
        }
        if(!before) CHECK(!rx.push(0,first+4,m));
    }
    std::printf("256 one-plus-four bursts across wrap: silent=%u wrong-position=%u of 1024\n",silent,stale);
    if(!before) CHECK(!silent && !stale);
}

// What is in a packet beside the tone of the microphone (1 kHz, 16 samples of the wire), as a part of its power. How high the tone
// is there is the business of the evening (voice_even.hpp), which goes on for a while: here only whether it is still that tone.
double beside(const Packet& p){
    double c=0,z=0,power=0;
    for(unsigned i=0;i<320;++i){
        std::int16_t v;
        std::memcpy(&v,p.data()+24+2*i,2);
        c+=v*std::cos(6.283185307179586*(i%16)/16);z+=v*std::sin(6.283185307179586*(i%16)/16);power+=double(v)*v;
    }
    return power>0?1-(c*c+z*z)*2/(320*power):1;
}
void stress(bool before){
    constexpr unsigned ticks=12000;
    std::vector<double> elapsed;
    elapsed.reserve(ticks);
    Mic mic;Wire wire;
    VoiceRadio sender(squad,UINT32_MAX-100,mic,wire);
    VoiceLink source(squad,UINT32_MAX-10);
    VoiceLink monitor(VoiceRoom{20,71,82,{10,30,40},3,99,6});
    Mono quiet{};
    Packet scratch{};
    CHECK(monitor.transmit(quiet,on,scratch));
    std::vector<double> damageCost;
    double minPower=1e9;
    VoiceLocalHealth local;
    VoiceDamage damage;
    unsigned lost=0,leaks=0,wet=0,deadlines=0;
    CHECK(sender.start(on));
    double plain=0,harmed=1;
    for(unsigned i=0;i<ticks;++i){
        auto mono=mic.tone;
        CHECK(source.transmit(mono,on,wire.rx));
        wire.pending=3;
        mic.gap=i>350 && (i%47==0 || i%47==1);
        lost+=mic.gap;
        auto now=1+std::int64_t(i)*20'000'000;
        using H=VoiceLocalHealth;
        H::Binding id{squad.voiceLease,squad.self,333};
        H::Stamp at{i+1,123+i*200'000,now};
        H::Reading reading{id,at,i<2?1000:i<147?850:849,1000,
                            i==310?H::Posture::Staggered:H::Posture::Stable};
        auto sample=local.observe(id,at,now,reading);
        CHECK(sample.sample && damage.submit(*sample.sample));
        auto e=damage.at(now);
        CHECK(e.heavy==(i>=2 && i<297) && e.staggered==(i==310));
        auto state=on;
        state.heavy=e.heavy;state.staggered=e.staggered;
        auto previous=wire.sends;
        auto start=Clock::now();
        CHECK(sender.tick(state,active));
        double us=std::chrono::duration<double,std::micro>(Clock::now()-start).count();
        elapsed.push_back(us);
        if(state.heavy) damageCost.push_back(us);
        deadlines+=us>=20000.;
        CHECK(wire.pending==0);
        if(mic.gap){leaks+=wire.sends-previous;continue;}
        CHECK(wire.sends==previous+3);
        CHECK(VoiceLink::packetNumber(squad,wire.tx)==UINT32_MAX-100+i);
        if(i<=315){
            // Decode the actual sender's distorted packets as a remote
            // listener, separate from the three dry peers mixed locally.
            CHECK(monitor.ingest(10,wire.tx));
            VoiceLink::Stereo out{};
            monitor.mix(out,on);
            double power=0;
            for(float v:out) power+=double(v)*v;
            CHECK(std::isfinite(power));
            if(i>=3 && i<=297) minPower=(std::min)(minPower,power);
            if(i>=299 && i<=310) CHECK(power>1.);
        }
        const double other=beside(wire.tx);
        if(state.heavy || state.staggered){harmed=(std::min)(harmed,other);++wet;}
        else if(i<2) CHECK(other<.01);                  // the level of the voice is being found: it glides within the block
        else if(i!=297 && i!=311) plain=(std::max)(plain,other);
    }
    std::printf("beside the tone: at most %.7f of the power in an undamaged block, at least %.5f in a damaged one\n",plain,harmed);
    // The noise on a word is .3 of what it was up to 42w (BACKLOG 212), so a tenth of its power: every damaged block still has it.
    CHECK(plain<1e-5 && harmed>.005 && harmed>1000*plain);
    CHECK(wet==296 && mic.silent==1 && mic.writes==ticks);
    CHECK(damageCost.size()==295 && minPower>0);
    std::sort(damageCost.begin(),damageCost.end());
    std::printf("295 damage blocks, hit extended 2.9s after first, no zero remote blocks, damage tick us median %.2f p99 %.2f max %.2f\n",
                damageCost[147],damageCost[292],damageCost.back());
    std::sort(elapsed.begin(),elapsed.end());
    std::printf("4 users %u ticks, %u missing reads, %u sends during gaps, %u silent output (prime), %u distorted blocks\n",
                ticks,lost,leaks,mic.silent,wet);
    std::printf("radio.tick us: median %.2f p99 %.2f max %.2f >=20ms %u\n",
                elapsed[ticks/2],elapsed[ticks*99/100],elapsed.back(),deadlines);
    if(!before) CHECK(!leaks);
    sender.stop();
    CHECK(mic.stops==1 && wire.stops==1);
}
}
int main(int argc,char** argv){
    bool before=argc==2 && std::string_view(argv[1])=="baseline";
    CHECK(voiceTxCases() && voiceRxCases());
    faults(before);burst(before);stress(before);
    std::puts("PASS synthetic radio checks");
}
