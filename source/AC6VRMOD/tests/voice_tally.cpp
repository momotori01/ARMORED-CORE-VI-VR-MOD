// The numbers of the voice in the log (voice_tally.hpp): each way in which a voice can be lost has to look different.
#include "voice_service.hpp"
#include <cstdio>
#include <deque>
using namespace ac6;
using namespace std::chrono_literals;
static int failures=0;
#define CHECK(c) do{if(!(c)){++failures;std::printf("line %d: %s\n",__LINE__,#c);}}while(0)
namespace {
using Trouble=VoiceTally::Trouble;
constexpr uint64_t me=10,you=20;
VoiceRoom roomOf(uint64_t self,uint64_t other,uint64_t lobby=77){
    VoiceRoom r{self,lobby,1,{other},1};
    r.lobby=lobby;r.air=VoiceRoom::wholeLobby;
    return r;
}
float tone(unsigned i,float level){return level*float(std::sin(6.2831853*400*i/48000.));}
// What the worker and the radio ask for, without Windows and without Steam.
struct World {
    std::mutex lock;
    float mic=.1f;
    bool gives=true,takes=true;             // the microphone has blocks, Steam takes them
    float plays=0;
    unsigned block{};
    std::deque<VoiceLink::Packet> way;
    bool feeds{};
    std::optional<VoiceLink> friendly;      // speaks once per tick of this side
    float says=.2f;
    unsigned said{};
    void speak(){
        VoiceLink::Mono voice{};
        for(unsigned i=0;i<voice.size();++i) voice[i]=tone(said*960+i,says);
        ++said;
        VoiceStatus s{0,1,true};
        s.lobby=true;
        VoiceLink::Packet p{};
        if(friendly->transmit(voice,s,p)) way.push_back(p);
    }
} world;
struct Ears {
    bool open(){return true;}
    bool openWhile(const std::function<bool()>& still,bool){return still();}
    bool microphone(bool wanted){return wanted;}
    void close(){}
    bool read(std::span<float> mono){
        std::scoped_lock hold(world.lock);
        for(unsigned i=0;i<mono.size();++i) mono[i]=tone(world.block*960+i,world.gives?world.mic:0);
        ++world.block;
        if(world.feeds) world.speak();
        return world.gives;
    }
    bool write(std::span<const float> out){std::scoped_lock hold(world.lock);world.plays=VoiceTally::loudest(out);return true;}
};
struct Wire {
    bool open(uint64_t,std::span<const uint64_t>){return true;}
    bool connected() const {return true;}
    void close(){}
    bool send(uint64_t,std::span<const uint8_t>){std::scoped_lock hold(world.lock);return world.takes;}
    size_t receive(uint64_t& from,std::span<uint8_t> bytes){
        std::scoped_lock hold(world.lock);
        if(world.way.empty()) return 0;
        from=you;
        std::copy(world.way.front().begin(),world.way.front().end(),bytes.begin());
        world.way.pop_front();
        return bytes.size();
    }
};
VoiceNumbers take(){VoiceNumbers n;voiceTally().note([&](VoiceNumbers& now){n=std::exchange(now,{});});return n;}
// So many ticks of one radio, without waiting. `line`: what is done to the friend's packets of a tick.
template<class Line> VoiceNumbers fly(unsigned ticks,VoiceStatus s,float says,float mic,Line line){
    (void)take();
    Ears ears;Wire wire;
    VoiceRadio radio(roomOf(me,you),1,ears,wire);
    s.enabled=s.lobby=true;
    {
        std::scoped_lock hold(world.lock);
        world.way.clear();world.feeds=false;world.says=says;world.mic=mic;
        world.friendly.emplace(roomOf(you,me),5);
    }
    CHECK(radio.start(s));
    for(unsigned i=0;i<ticks;++i){
        {
            std::scoped_lock hold(world.lock);
            world.speak();
            line(i,world.way);
        }
        CHECK(radio.tick(s,[]{return true;}));
    }
    return take();
}
void nothing(unsigned,std::deque<VoiceLink::Packet>&){}
bool about(double is,double want,double part=.05){return std::abs(is-want)<=want*part;}

const double spoken=VoiceEven::kSpeech*std::sqrt(2.);        // the height of a tone after it was evened, however it came in
void volumes(){
    VoiceStatus s{0,.65f,true};
    voiceloud::gameLevel=.04f;
    const auto good=fly(500,s,.2f,.1f,nothing);
    const auto& f=good.friends[0];
    CHECK(good.ticks==500 && good.mic==500 && good.none==0 && good.full==0);
    CHECK(f.id==you && f.came==500 && f.played>=497 && f.gaps==0 && f.late==0 && f.other==0);
    CHECK(about(good.raw,.1) && about(good.out,spoken) && about(f.raw,spoken) && about(f.heard,spoken) && about(good.lift,spoken/.1) && f.lift==1);
    // Each step can be read, and together they are what is heard: raw x volume of the list x VOL x half of the power per ear x kCall. Not x the game's.
    CHECK(about(good.volume,.65) && about(good.game,.04) && about(good.lever,1) && f.gain==1);
    CHECK(about(good.all,spoken*.65*std::sqrt(.5)*voiceloud::kCall,.06));
    // Too quiet since the friend's microphone is: raw says so, and here nothing is turned down.
    const auto far_=fly(200,s,.004f,.1f,nothing);
    CHECK(far_.friends[0].came==200 && about(far_.friends[0].raw,.004,.1) && far_.friends[0].played>=197);
    // The microphone of the friend gives silence: all blocks come and are played.
    const auto silent=fly(200,s,0,.1f,nothing);
    CHECK(silent.friends[0].came==200 && silent.friends[0].played>=197 && silent.friends[0].raw<.00005f);      // 0.0000 in the log: nothing but VoiceMark is in it
    // Muted in the list, and VOL at 0, and MUTE.
    s.gains={0,1,1};
    const auto listed=fly(200,s,.2f,.1f,nothing);
    CHECK(listed.friends[0].came==200 && listed.friends[0].gain==0 && listed.friends[0].heard<.001f && listed.friends[0].played<=1 && about(listed.friends[0].raw,spoken));
    s.gains={2,1,1};
    const auto twice=fly(200,s,.1f,.1f,nothing);
    CHECK(twice.friends[0].gain==2 && about(twice.friends[0].raw,spoken) && about(twice.friends[0].heard,2*spoken));
    s.gains={1,1,1};s.volume=0;
    const auto off=fly(200,s,.2f,.1f,nothing);
    CHECK(off.friends[0].came==200 && off.volume==0 && off.all==0);
    s.volume=.65f;s.mute=true;
    const auto mute=fly(200,s,.2f,.1f,nothing);
    CHECK(mute.friends[0].came==200 && mute.mute && mute.all==0);
    s.mute=false;
    voiceloud::gameLevel=1;
    // The own microphone: silent, without blocks, and COM off.
    const auto own=fly(200,s,.2f,0,nothing);
    CHECK(own.mic==200 && own.raw==0 && own.out==0);
    {std::scoped_lock hold(world.lock);world.gives=false;}
    const auto dry=fly(20,s,.2f,.1f,nothing);
    CHECK(dry.mic==0 && dry.none==20);
    {std::scoped_lock hold(world.lock);world.gives=true;}
    s.listen=true;
    const auto com=fly(200,s,.2f,.1f,nothing);
    CHECK(com.mic==0 && com.none==0 && com.friends[0].came==200);
}
void gaps(){
    VoiceStatus s{0,1,true};
    // One block in fifty is lost on the way.
    const auto lost=fly(500,s,.2f,.1f,[](unsigned i,auto& way){if(i%50==25 && !way.empty()) way.pop_back();});
    CHECK(lost.friends[0].came==490 && lost.friends[0].gaps==10 && lost.friends[0].played>=486);
    // Everything stands still for 0.4 s, five times, and what waited comes at once.
    std::deque<VoiceLink::Packet> kept;
    const auto held=fly(500,s,.2f,.1f,[&](unsigned i,auto& way){
        if(i%100>=60 && i%100<80){while(!way.empty()){kept.push_back(way.front());way.pop_front();}}
        else if(!kept.empty()){for(auto& p:way) kept.push_back(p);way=std::move(kept);kept.clear();}
    });
    CHECK(held.friends[0].came==500 && held.friends[0].gaps>=5 && held.friends[0].played<440);
    // Everything comes twice.
    const auto twice=fly(200,s,.2f,.1f,[](unsigned,auto& way){if(!way.empty()) way.push_back(way.back());});
    CHECK(twice.friends[0].came>=398 && twice.friends[0].late>=198 && twice.friends[0].gaps==0);
}
// The worker, in real time: what goes out, and why it ends.
VoiceNumbers work(std::chrono::milliseconds time,uint64_t theirs,bool takes,bool listens){
    (void)take();
    {
        std::scoped_lock hold(world.lock);
        world.way.clear();world.feeds=true;world.says=.2f;world.mic=.1f;world.takes=takes;
        world.friendly.emplace(roomOf(you,me,theirs),5);
    }
    VoiceExchange exchange;
    const uint64_t deaf[]{you};
    if(!listens) exchange.mute(deaf);
    VoiceWorker<Ears,Wire> worker(exchange,{1000ms,true});
    VoicePanel panel;
    VoiceStatus s{0,1,false};
    s.lobby=true;
    worker.update(roomOf(me,you),s,panel);
    const auto end=std::chrono::steady_clock::now()+time;
    while(std::chrono::steady_clock::now()<end){
        s.enabled=panel.enabled=true;
        worker.update(roomOf(me,you),s,panel);
        std::this_thread::sleep_for(5ms);
    }
    return take();
}
void worker(){
    const auto good=work(1500ms,77,true,true);
    CHECK(good.ticks>20 && good.friends[0].id==you && good.friends[0].sent>20 && good.friends[0].refused==0 && good.friends[0].came>10 && good.friends[0].other==0);
    // The friend is in another lobby, or has another version: nothing comes, and it is not Steam's fault.
    const auto other=work(1000ms,78,true,true);
    CHECK(other.friends[0].came==0 && other.friends[0].other>10 && other.friends[0].sent>10);
    // The radio of the friend is off.
    const auto off=work(1000ms,77,true,false);
    CHECK(off.friends[0].off>10 && off.friends[0].sent==0 && off.friends[0].refused==0);
    // Steam takes nothing: that ends the worker after half a second, and the log says so.
    (void)voiceTally().fault(1);
    voiceTally().refused(25);
    const auto refused=work(2500ms,77,false,true);
    CHECK(refused.friends[0].refused>=25 && refused.friends[0].sent==0);
    const auto why=voiceTally().fault(100000);
    CHECK(why && why->what==Trouble::Unsent && why->code==25 && why->times>=1);
}
void telling(){
    VoiceTally t;
    CHECK(!t.tell(1000));
    t.note([](VoiceNumbers& n){n.ticks=1;});
    CHECK(!t.tell(5000) && !t.tell(14999));
    t.note([](VoiceNumbers& n){n.ticks+=2;});
    const auto n=t.tell(15000);
    CHECK(n && n->ticks==3 && !t.tell(15001) && !t.tell(40000));    // nothing new: no line
    t.friendly(0,[](auto& f){f.sent=9;});
    for(const uint64_t id:{1,2,3,4,2}) t.friendly(id,[](auto& f){++f.sent;});
    t.note([](VoiceNumbers& now){CHECK(now.friends[0].sent==1 && now.friends[1].sent==2 && now.friends[2].id==3);});
    CHECK(!t.fault(1));
    t.trouble(Trouble::Headphones,2);t.trouble(Trouble::Headphones,2);
    auto f=t.fault(1000);
    CHECK(f && f->what==Trouble::Headphones && f->code==2 && f->times==2);
    t.trouble(Trouble::Headphones,2);
    CHECK(!t.fault(2000) && !t.fault(30999));
    f=t.fault(31000);
    CHECK(f && f->times==1 && !t.fault(99999));
    t.trouble(Trouble::Microphone,6);
    f=t.fault(100000);
    CHECK(f && f->what==Trouble::Microphone && f->code==6);
    for(int i=0;i<=int(Trouble::Unplayed);++i) CHECK(VoiceTally::name(Trouble(i))[0]);
}
}
int main(){
    telling();
    volumes();
    gaps();
    worker();
    std::printf(failures?"voice_tally: %d wrong\n":"voice_tally: all right\n",failures);
    return failures!=0;
}
