// No Steam client, capture, playback, or real user input in this target.
#include "voice_radio.hpp"
#include "voice_damage.hpp"
#include "coop_lobby.hpp"
#include "voice_squad_cases.hpp"
#include "voice_place_cases.hpp"
#include <fstream>
#include <iostream>
#include <string>
using namespace ac6;
using Link=VoiceLink;
// In blocks of 20 ms: an AC that is shot down is cut off after the first number, and back after the second.
constexpr unsigned tailBlocks=VoiceTx::cutoff/(VoiceTx::sampleRate/50),backBlocks=VoiceTx::returns/(VoiceTx::sampleRate/50);
#define REQUIRE(x) do { if(!(x)){std::cerr<<__LINE__<<" "<<#x<<"\n";return 1;} }while(0)
struct MockDevice {
    bool armed{};
    bool open(){return armed=true;}
    void close(){armed=false;}
    bool read(std::span<float> in){std::fill(in.begin(),in.end(),.1f);return armed;}
    bool write(std::span<const float>){return armed;}
};
struct MockChannel {
    bool online{};
    unsigned sent{};
    bool open(uint64_t local,std::span<const uint64_t> ids){
        return online=local==10 && ids.size()==1 && ids[0]==20;
    }
    bool connected()const{return online;}
    void close(){online=false;}
    bool send(uint64_t user,std::span<const uint8_t> bytes){
        if(user!=20 || bytes.size()!=Link::Packet{}.size()) return false;
        ++sent;return true;
    }
    size_t receive(uint64_t&,std::span<uint8_t>){return 0;}
};
int main(int argc,char** argv){
    REQUIRE(voiceSquadCases());
    CoopLobby lobby(10,100);
    using Member=CoopLobby::Member;
    Member list[]={{10,true,true},{20,true,true}};
    REQUIRE(lobby.sync(100,10,10,true,std::span(list).first(1)));
    REQUIRE(lobby.invited(20,true,true) && lobby.sync(100,10,10,true,list));
    auto& team=lobby.session();
    REQUIRE(lobby.selectMission(1) && lobby.equipHost(52,2));
    REQUIRE(lobby.equipGuest(20,{100,20,team.revision(),1},53,3));
    REQUIRE(lobby.ready(20,{100,20,team.revision(),2},true));
    REQUIRE(!VoiceRoom::from(lobby.roster(),20));
    REQUIRE(lobby.launch(team.revision(),77));
    auto roster=lobby.roster();
    REQUIRE(roster && !VoiceRoom::from(roster,30) && !VoiceRoom::from(roster,0));
    auto host=VoiceRoom::from(roster,10,lobby.lobbyId());
    CoopGuest receiver(20,100,10);
    REQUIRE(receiver.sync(100,20,10,true,list));
    REQUIRE(!receiver.accept(20,100,77,team.revision(),*roster));
    REQUIRE(receiver.accept(10,100,77,team.revision(),*roster));
    auto guest=VoiceRoom::from(receiver.roster(),20,receiver.lobbyId());
    REQUIRE(host && guest);
    Pair eyes{1};
    const auto place=VoicePlace::of(eyes);
    REQUIRE(place && place->on && place->from[0].side<-.3f && place->from[0].side>-.45f && place->from[1].side==-place->from[0].side);
    REQUIRE(place->from[0].away==place->from[1].away && std::abs(place->from[0].away-1.02f)<.01f);
    // The head is turned to the left: both speakers are at its right.
    for(auto& eye:eyes.eye) eye.cabin={{0,0,1},{0,1,0},{-1,0,0},{}};
    {const auto turned=VoicePlace::of(eyes);REQUIRE(turned && turned->from[0].side>.6f && turned->from[1].side>.6f);}
    REQUIRE(voicePlaceCases());
    // One shutdown, one clock: the one of the cabin where it runs, and no second beginning while the AC lies there.
    VoicePower power;
    power.step(10,true);
    REQUIRE(power.stopped==10 && power.since(10)==0 && power.since(1'000'000'010)==1'000'000'000);
    power.step(2'000'000'000,true);
    REQUIRE(power.stopped==10);
    power.step(3'000'000'000,false);
    REQUIRE(!power.stopped && !power.since(4'000'000'000));
    power.step(5'000'000'000,true,4'500'000'000);
    REQUIRE(power.since(5'000'000'000)==500'000'000);
    power.step(6'000'000'000,true,5'900'000'000,true);
    REQUIRE(power.since(6'000'000'000)==1'500'000'000);
    power.step(7'000'000'000,false);
    power.step(8'000'000'000,true,0,true);         // a film: the cabin has not begun yet
    REQUIRE(!power.stopped);
    power.step(9'000'000'000,true,9'000'000'000);
    REQUIRE(power.stopped==9'000'000'000 && !power.since(8'000'000'000));
    VoiceStatus on{-.45f,.65f,true};
    auto down=on;down.down=true;
    MockDevice d;
    MockChannel ch;
    auto yes=[](){return true;};
    {
        VoiceRadio radio(*host,0,d,ch);
        REQUIRE(!radio.start({}) && !d.armed);
        REQUIRE(radio.start(on) && d.armed);
        // Everything stays open in the cut; only nothing is sent.
        for(unsigned i=0;i<backBlocks+5;++i){
            REQUIRE(radio.tick(down,yes) && d.armed && ch.online);
            REQUIRE(ch.sent==(i<tailBlocks?i+1:i<backBlocks?tailBlocks:tailBlocks+i+1-backBlocks));
            REQUIRE(radio.cut()==(i+1>=tailBlocks && i+1<backBlocks));
        }
    }
    {
        VoiceRadio radio(*host,160,d,ch);
        REQUIRE(radio.start(down) && radio.tick(down,yes));
        ch.online=false;
        REQUIRE(!radio.tick(down,yes) && !d.armed);
    }
    {
        VoiceRadio radio(*host,180,d,ch);
        REQUIRE(radio.start(on));
        int n=0;
        REQUIRE(!radio.tick(on,[&]{return ++n<2;}) && !d.armed && ch.sent==tailBlocks+6);
    }
    Link a(*host),b(*guest);
    Link::Packet msg{},scratch{};
    Link::Mono input{};
    Link::Stereo out{};
    input.fill(.23f);
    REQUIRE(a.transmit(input,on,msg));
    REQUIRE(!b.ingest(10,msg));
    REQUIRE(b.transmit(input,on,scratch));
    REQUIRE(!b.ingest(20,msg) && !b.ingest(30,msg));
    REQUIRE(!b.ingest(10,std::span(msg).first(msg.size()-1)));
    auto legacy=msg;
    legacy[3]=1;
    REQUIRE(!b.ingest(10,std::span(legacy).first(Link::pcmEnd)) && !b.ingest(10,legacy));
    auto old=*host;
    old.lobby^=uint64_t(1)<<56;
    Link previous(old,100);
    REQUIRE(previous.transmit(input,on,scratch) && !b.ingest(10,scratch));
    for(auto at:{0u,4u,12u,Link::pcmEnd}){
        auto bad=msg;bad[at]^=1;
        REQUIRE(!b.ingest(10,bad));
    }
    REQUIRE(b.ingest(10,msg) && !b.ingest(10,msg));
    b.mix(out,on);b.mix(out,on);
    REQUIRE(out[900]>out[901] && out[901]>.01f);
    REQUIRE(!b.transmit(input,{},scratch) && !b.ingest(10,msg));
    b.mix(out,on);
    for(auto v:out) REQUIRE(v==0);
    // A friend who is shot down and says nothing: the static for four seconds, a good deal quieter than a voice, and then not a sound of him, neither
    // with a dead microphone nor with one that hears the room. When he speaks, the noise is there with the words and gone with them (BACKLOG 212).
    for(const float room:{0.f,.004f}){
        Link sender(*host),listener(*guest);
        auto lost=on;lost.lobby=lost.down=lost.heavy=true;lost.stop=1;
        auto hears=on;hears.lobby=true;hears.place=VoicePlace::seated();
        unsigned seed=1;
        float loudest=0,came=0,words=0,peak=0,plain=0;
        double power=0;
        for(int i=-100;i<900;++i){
            Link::Mono says{},none{};
            const bool speaks=(i>=650 && i<700) || (i>=-80 && i<-40);
            for(size_t k=0;k<says.size();++k){
                seed=seed*1664525u+1013904223u;
                says[k]=room*(float(seed>>16)/32768.f-1)+(speaks?.2f*float(std::sin(6.283185307*700*double(size_t(i)*960+k)/48000)):0.f);
            }
            lost.down=i>=0;lost.since=(std::max)(i,0)*20'000'000ll;
            REQUIRE(listener.transmit(none,hears,scratch));
            if(sender.transmit(says,lost,msg)){REQUIRE(listener.ingest(10,msg));}
            listener.mix(out,hears);
            float most=0;for(const float v:out) most=(std::max)(most,std::abs(v));
            if(i>=10 && i<190){peak=(std::max)(peak,most);for(const float v:out) power+=double(v)*v/(180.*out.size());}
            if(i>=215 && (i<650 || i>=750)) loudest=(std::max)(loudest,most);   // the last of it has come out of the queue
            if(i>=-70 && i<-40) plain=(std::max)(plain,most);
            if(i<0 && i>-20) came=(std::max)(came,most);
            if(i>=660 && i<700) words=(std::max)(words,most);
        }
        std::cout<<"shot down, microphone at "<<room<<": static "<<std::sqrt(power)<<", at the most "<<peak<<"; then silent at most "<<loudest<<", before it "<<came<<", his words "<<words<<", before it "<<plain<<"\n";
        REQUIRE(std::sqrt(power)>.006 && std::sqrt(power)<.04 && peak<.15f);
        REQUIRE(loudest<=(std::max)(came,.0003f)*1.05f && loudest<.01f && plain>.05f && words>.8f*plain && words<1.4f*plain);
    }
    if(argc==4 && std::string(argv[1])=="--audition"){
        std::ifstream src(argv[2],std::ios::binary);
        std::ofstream dest(argv[3],std::ios::binary);
        REQUIRE(src && dest);
        for(unsigned mode=0;mode<5;++mode){
            src.clear();src.seekg(0);
            Link sender(*host),listener(*guest);
            VoiceStatus state=on;
            VoiceDamage damage;
            for(unsigned tick=0;tick<310;++tick){
                input.fill(0);
                src.read(reinterpret_cast<char*>(input.data()),sizeof(input));
                if(!tick) REQUIRE(src);
                int64_t now=1+int64_t(tick)*20000000;
                int ap=((mode==1 || mode==2) && tick>=2)?8000:10000;
                if(mode==2 && tick>=90) --ap;
                REQUIRE(damage.submit({now,1,ap,10000,mode==3}));
                auto effect=damage.at(now);
                REQUIRE(effect.heavy==((mode==1 || mode==2) && tick>=2 && tick<(mode==2?240u:152u)));
                state.heavy=effect.heavy;
                state.staggered=effect.staggered;
                state.down=mode==4;
                Link::Mono blank{};
                REQUIRE(listener.transmit(blank,on,scratch));
                bool sent=sender.transmit(input,state,msg);
                REQUIRE(sent==(mode!=4 || tick<tailBlocks));
                if(sent) REQUIRE(listener.ingest(10,msg));
                listener.mix(out,on);
                dest.write(reinterpret_cast<const char*>(out.data()),sizeof(out));
            }
        }
        REQUIRE(dest);
    }else REQUIRE(argc==1);
    REQUIRE(lobby.returnToGarage(77) && !VoiceRoom::from(lobby.roster(),10));
    std::cout<<"Voice: roster, pan, payload, "<<tailBlocks<<"-block cutoff, switch, disconnect OK\n";
}
