#pragma once
// Two to four PCs with the voice of a lobby, in one process and in real time: the real audio workers, their packets over a
// line with delay and losses, and what is heard. The microphones are made-up tones of different pitch, the headphones are
// memory. No Steam, no audio device, no game. For voice_lobby.cpp and coop_voice_air.cpp.
#include "voice_lobby.hpp"
#include "voice_cabin.hpp"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <random>
#include <string_view>
#include <utility>

namespace {
using namespace ac6;
using namespace std::chrono_literals;
using Clock=std::chrono::steady_clock;
using Id=uint64_t;
using Place=LobbyVoice::Place;
using Mic=LobbyEar::Mic;
constexpr unsigned kMost=4;
constexpr Id kLobby=0x186000000000077ULL,kPilot=0x110000100000001ULL;
const auto begun=Clock::now();
double seconds(){return std::chrono::duration<double>(Clock::now()-begun).count();}
unsigned wrong=0;
std::atomic<unsigned> twoOwners{};     // of one channel of Steam: never excused
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"voice line %d (%.2f s): %s\n",__LINE__,seconds(),#x);++wrong;}}while(0)
constexpr double pitch[kMost]{450,750,1150,1650};

std::mutex guard;
struct Ear {
    bool speaker{},mic{},plugged=true,talks=true,phones=true;
    unsigned starts{};                     // how often the headphones were asked for
    float loud=.15f;                       // of the made-up voice
    unsigned opened{};                     // how often the microphone was opened
    Clock::time_point micSince{},talksSince{};
    unsigned long long phase{};
    std::vector<float> heard;              // mono, everything that was played
    std::vector<Clock::time_point> at;     // when each block of 960 was handed over
};
Ear ear[kMost];
struct Post {Clock::time_point due;Id from;std::vector<uint8_t> bytes;};
std::deque<Post> box[kMost];
unsigned channel[kMost]{};
unsigned sentTo[kMost][kMost]{};
bool broken[kMost][kMost]{};            // the way from one PC to another is gone
std::mt19937 dice(7);
bool micOpen(unsigned i){std::lock_guard l(guard);return ear[i].mic;}
unsigned opened(unsigned i){std::lock_guard l(guard);return ear[i].opened;}

template<unsigned I> struct Mouth {
    bool openWhile(const std::function<bool()>& active,bool mic=true){
        if(!active()) return false;
        std::this_thread::sleep_for(30ms);       // what Windows takes for it
        std::lock_guard l(guard);++ear[I].starts;
        if((mic && !ear[I].plugged) || !ear[I].phones) return false;
        ear[I].speaker=true;set(mic);
        return true;
    }
    bool microphone(bool wanted){std::lock_guard l(guard);set(wanted && ear[I].plugged);return ear[I].mic;}
    void close(){
        bool was;{std::lock_guard l(guard);was=std::exchange(ear[I].speaker,false);set(false);}
        if(was) std::this_thread::sleep_for(20ms);       // and for this
    }
    bool available() const {std::lock_guard l(guard);return ear[I].speaker;}
    bool clearPlayback(){return true;}
    bool read(std::span<float> mono){
        std::lock_guard l(guard);
        const float a=ear[I].talks?ear[I].loud:0;
        for(auto& v:mono) v=a*float(std::sin(6.283185307*pitch[I]*double(ear[I].phase++)/48000));
        return ear[I].mic;
    }
    bool write(std::span<const float> s){
        std::lock_guard l(guard);
        for(size_t i=0;i<s.size();i+=2) ear[I].heard.push_back(s[i]+s[i+1]);
        ear[I].at.push_back(Clock::now());
        return true;
    }
private:
    static void set(bool on){
        if(on && !ear[I].mic){++ear[I].opened;ear[I].micSince=Clock::now();}
        ear[I].mic=on;
    }
};
template<unsigned I> struct Line {
    bool mine{};
    ~Line(){close();}
    bool open(Id self,std::span<const Id> peers){
        if(self!=kPilot+I || peers.empty()) return false;
        std::lock_guard l(guard);twoOwners+=channel[I]!=0;++channel[I];return mine=true;     // one owner of the channel at a time
    }
    bool connected() const {return mine;}
    void close(){std::lock_guard l(guard);if(mine) --channel[I];mine=false;}
    bool send(Id to,std::span<const uint8_t> b){
        std::lock_guard l(guard);
        const auto k=size_t(to-kPilot);if(k>=kMost || k==I) return false;
        ++sentTo[I][k];
        if(!broken[I][k] && dice()%100>=3) box[k].push_back({Clock::now()+40ms+std::chrono::milliseconds(dice()%12),kPilot+I,{b.begin(),b.end()}});
        return true;
    }
    size_t receive(Id& from,std::span<uint8_t> b){
        std::lock_guard l(guard);
        for(auto i=box[I].begin();i!=box[I].end();++i) if(i->due<=Clock::now()){
            from=i->from;const auto n=i->bytes.size();std::copy(i->bytes.begin(),i->bytes.end(),b.begin());box[I].erase(i);return n;
        }
        return 0;
    }
};

// A finger moves the switch over, as in the cabin.
void flick(VoicePanel& panel){
    GlovePose hands[2]{};
    auto& hand=hands[0];
    hand.visible=true;hand.grip=hand.index=.15f;
    const auto offset=Ignition::fingertip(hand,0),pin=panel.tip();
    for(auto p:{plus(pin,scale(panel.out,.06f)),pin,plus(pin,scale(panel.up,panel.enabled?-.015f:.015f))}){
        hand.basis.position=minus(p,offset);
        panel.update(hands,.011f,true);
    }
    panel.release();
}
// One PC: the lobby's list as it is set, the cabin, and what addon.cpp and Display do with them in a frame.
struct Pc {
    LobbyVoice list;
    LobbyBox<LobbyVoice> put;
    LobbyEar lamp;
    bool puts=true;                                       // the lobby writes its list
    bool told=true;                                       // its word on what it hears reaches the others
    bool eyes=true;                                       // a pair of eyes: not in a load, a flat film, or with the headset off
    bool down{};Id shutdown{};int ap=10000;
    VoicePanel panel;VoicePower power;CabinDamage damage;CabinVoice hurt;
    std::optional<VoiceRoom> room;
    TwoHandled com{true},deaf;bool mute{};                // MUTE of the lobby
    VoiceExchange exchange;VoiceAir air{exchange};
    Pc(){panel.set(true);}
    virtual ~Pc()=default;
    virtual LobbyEar lobby(Clock::time_point,const LobbyVoice&,const LobbyCabin&)=0;
    virtual VoiceFall fall()=0;
    EmergencyCamera camera;                               // the clock of a shutdown in the cabin
    bool ended{};                                         // the page of the mission's end is up
    void hand(bool on){flick(panel);CHECK(panel.enabled==on);}
    void go(Place at,int mission=0){list.place=at;list.mission=mission;}
    bool newAc{};
    void sortie(){camera.reset();power={};hurt.reset();newAc=true;down=ended=false;ap=10000;}  // Display::follow
    void frame(){
        // placeCoopRow
        if(com.step(!list.sendMuted,panel.enabled)==list.sendMuted) list.sendMuted=!list.sendMuted;
        panel.set(com.on);
        if(puts) put.put(list);
        // speakInLobby, with Display::lobbyCabin
        panel.mute=mute=deaf.step(mute,panel.mute);
        const auto [v,at]=put.dated();
        uint64_t fell=down?shutdown+1:0;
        if(const bool fresh=std::exchange(newAc,false);fresh || !v.room || v.place!=Place::Mission || ended){hurt.reset();fell=0;}
        hurt.step(CabinVoice::clock(),fell);
        lamp=lobby(at,v,hurt.lend(panel,VoicePlace::seated(),CabinVoice::clock()));
        // CoopAir::voice, and Display with the next pair of eyes
        const auto now=std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-begun).count()+1;
        if(v.room && v.count && v.place==Place::Mission) air.publish(roomOf(v,Id(v.mission)),now,down,shutdown,down?0:5,VoiceDamage::Sample{now,5,ap,10000,false});
        else air.stop();
        if(!eyes){damage.reset();hurt.rest();return;}
        const auto squad=exchange.frame(now);
        std::optional<VoiceRoom> next;if(squad) next=squad->room;
        switchVoiceRoom(room,next,power,damage);room=next;
        const bool lost=room?squad->down:down;
        if(room){
            damage.stage({now,room->sortie,squad->localActor,squad->health,true,squad->down},room->session);
        }
        const auto effect=damage.present(now,true,room?room->session:0);
        camera.step(now,lost);
        hurt.drawn(cockpitVoice(panel,power,now,VoicePlace::seated(),true,lost,effect,stopOf(camera)),CabinVoice::clock());
    }
};
template<unsigned I> struct Real final : Pc {
    LobbyRadioOf<VoiceWorker<Mouth<I>,Line<I>>> radio{exchange};
    LobbyEar lobby(Clock::time_point at,const LobbyVoice& v,const LobbyCabin& c) override {return radio.step(v,at,c);}
    VoiceFall fall() override {return radio.fall();}
};
struct Party {
    std::vector<std::unique_ptr<Pc>> pc;
    explicit Party(unsigned n){
        {std::lock_guard l(guard);for(unsigned i=0;i<kMost;++i){ear[i]={};box[i].clear();for(auto& s:sentTo[i]) s=0;for(auto& s:broken[i]) s=false;}}
        pc.push_back(std::make_unique<Real<0>>());pc.push_back(std::make_unique<Real<1>>());
        if(n>2) pc.push_back(std::make_unique<Real<2>>());
        if(n>3) pc.push_back(std::make_unique<Real<3>>());
        for(unsigned i=0;i<n;++i){pc[i]->list.self=kPilot+i;pc[i]->list.room=kLobby;}
        for(unsigned i=0;i<n;++i) for(unsigned k=0;k<n;++k) if(i!=k) join(i,k);
    }
    Pc& operator[](unsigned i){return *pc[i];}
    void join(unsigned at,unsigned who){auto& l=pc[at]->list;l.others[l.count++].id=kPilot+who;}
    void leave(unsigned at,unsigned who){
        auto& l=pc[at]->list;const auto e=std::remove_if(l.others.begin(),l.others.begin()+l.count,[&](auto& o){return o.id==kPilot+who;});
        l.count=unsigned(e-l.others.begin());for(auto i=e;i!=l.others.end();++i) *i={};
    }
    LobbyVoice::Pilot& row(unsigned at,unsigned who){
        for(auto& o:pc[at]->list.others) if(o.id==kPilot+who) return o;
        std::abort();
    }
    void run(double s,unsigned frozen=kMost){
        for(const auto end=Clock::now()+std::chrono::duration<double>(s);Clock::now()<end;std::this_thread::sleep_for(11ms))
            for(unsigned i=0;i<pc.size();++i){
                if(i==frozen) continue;
                std::vector<Id> off;                    // what SteamSquad says: whose radio does not listen
                for(auto& b:pc) if(b!=pc[i] && !b->lamp.listens && b->told) off.push_back(b->list.self);
                pc[i]->exchange.mute(off);
                pc[i]->frame();
            }
    }
};
std::vector<float> last(unsigned who,double s){
    std::lock_guard l(guard);const auto n=std::min(ear[who].heard.size(),size_t(s*48000));
    return {ear[who].heard.end()-ptrdiff_t(n),ear[who].heard.end()};
}
double toneIn(const float* x,size_t n,unsigned of){
    double c=0,s=0;
    for(size_t i=0;i<n;++i){const double a=6.283185307*pitch[of]*double(i)/48000;c+=x[i]*std::cos(a);s+=x[i]*std::sin(a);}
    return std::hypot(c,s)*2/double(n);
}
double level(const float* x,size_t n){double e=0;for(size_t i=0;i<n;++i) e+=double(x[i])*x[i];return std::sqrt(2*e/double(n));}
// The middle one of the pieces of 40 ms: a lost block or a late thread of a busy PC does not count.
struct Heard {double tone{},rest{};};
Heard middle(const std::vector<float>& x,unsigned of){
    std::vector<double> t,r;
    for(size_t k=0;k+1920<=x.size();k+=1920){
        t.push_back(toneIn(&x[k],1920,of));const double l=level(&x[k],1920);r.push_back(std::sqrt(std::max(0.,l*l-t.back()*t.back())));
    }
    if(t.empty()) return {};
    std::sort(t.begin(),t.end());std::sort(r.begin(),r.end());
    return {t[t.size()/2],r[r.size()/2]};
}
double loud(unsigned who,unsigned whom,double s=.4){return middle(last(who,s),whom).tone;}
bool hears(unsigned who,unsigned whom,double s=.4){return loud(who,whom,s)>.02;}
bool about(double a,double b,double by=.15){return a>b*(1-by) && a<b*(1+by);}
float top(unsigned who,double s){float m=0;for(float v:last(who,s)) m=std::max(m,std::abs(v));return m;}

size_t blocks(unsigned who){std::lock_guard l(guard);return ear[who].heard.size()/960;}
// What `who` heard between two moments, in seconds from `from` on: by the clock, block by block as they were handed over. A
// shutdown goes by the clock of the cabin. An audio thread that is late by more than a block leaves that block out
// (VoiceWorker), so on a busy PC the sound itself is shorter than the time: 0.5 s of 10 on 12-24, and then the voices that
// were back in time seemed to be back too early.
std::vector<float> between(unsigned who,Clock::time_point from,double a,double b){
    std::lock_guard l(guard);const auto& e=ear[who];std::vector<float> out;
    for(size_t k=0;k<e.at.size();++k) if(const double t=std::chrono::duration<double>(e.at[k]-from).count();t>=a && t<b)
        out.insert(out.end(),e.heard.begin()+ptrdiff_t(k*960),e.heard.begin()+ptrdiff_t((k+1)*960));
    return out;
}
// The longest time without a block for the headphones of `who` in there, and by how much the sound is shorter than the time.
struct Late {double longest{},shorter{};};
Late late(unsigned who,Clock::time_point from,double a,double b){
    std::lock_guard l(guard);const auto& e=ear[who];Late r;double then=a;size_t n=0;
    for(const auto at:e.at) if(const double t=std::chrono::duration<double>(at-from).count();t>=a && t<b){r.longest=std::max(r.longest,t-then);then=t;++n;}
    r.longest=std::max(r.longest,b-then);r.shorter=(b-a)-double(n)*.02;
    return r;
}
float most(const std::vector<float>& x){float m=0;for(float v:x) m=std::max(m,std::abs(v));return m;}
// What is there besides the voices of all four, in the middle one of the blocks of 20 ms. The line loses blocks, one in
// 20 to 30: each spoils itself and the start of the next one, and nothing more. (In pieces of 40 ms with two voices that
// was one piece in five, and five of the ten of 0.4 s now and then: "noise" where there was none, 12-24.)
double noise(const std::vector<float>& x){
    std::vector<double> r;
    for(size_t k=0;k+960<=x.size();k+=960){
        const double l=level(&x[k],960);double e=l*l;
        for(unsigned i=0;i<kMost;++i){const double t=toneIn(&x[k],960,i);e-=t*t;}
        r.push_back(std::sqrt(std::max(0.,e)));
    }
    if(r.empty()) return 0;
    std::sort(r.begin(),r.end());return r[r.size()/2];
}
// Nothing but voices for the last `s` seconds; it says how much there was, if not.
bool clean(unsigned who,double plain,double s=1,double share=.1){
    const double n=noise(last(who,s));
    if(n<plain*share) return true;
    std::fprintf(stderr,"%c hears %.4f besides the voices, less than %.4f is right\n",'A'+who,n,plain*share);
    return false;
}
// The longest time without the voice of `whom` in the ears of `who`, from block `from` on: between the blocks as they were
// handed over, so a radio that is closed counts, too. A block has 20 ms.
struct Hole {double longest{};unsigned without{},all{};};
Hole hole(unsigned who,unsigned whom,size_t from){
    // A copy: the audio threads need the lock every 20 ms, and the sums below take longer.
    struct {std::vector<float> heard;std::vector<Clock::time_point> at;} e;
    Clock::time_point then,end;Hole h;
    {std::lock_guard l(guard);const auto& all=ear[who];
     if(!from || from>=all.at.size()) return {999,0,0};
     then=all.at[from-1];end=Clock::now();
     e.at.assign(all.at.begin()+ptrdiff_t(from),all.at.end());e.heard.assign(all.heard.begin()+ptrdiff_t(from*960),all.heard.end());}
    const auto until=[&](Clock::time_point t){h.longest=std::max(h.longest,std::chrono::duration<double>(t-then).count()-.02);then=t;};
    for(size_t i=0;i<e.at.size();++i,++h.all) if(toneIn(&e.heard[i*960],960,whom)>.02) until(e.at[i]);else ++h.without;
    until(end);
    return h;
}
// All of this is in real time. A PC that is busy with something else can leave the threads of a test standing for longer
// than a check allows for. Eight threads that only sleep notice it, and the scene is played again, twice at the most. A
// scene that fails while the PC kept up has failed. Two of them are as urgent as the threads of the voice: they tell a
// voice that was not given a processor from one that did not use it.
class Watch {
    std::atomic<bool> done{};
    std::atomic<long long> most{},urgent{};
    std::vector<std::thread> all;
public:
    Watch(){for(unsigned i=0;i<10;++i) all.emplace_back([this,i]{
        if(i>=8) SetThreadPriority(GetCurrentThread(),2);
        auto& most=i<8?this->most:urgent;
        for(auto then=Clock::now();!done;){
            std::this_thread::sleep_for(5ms);const auto now=Clock::now();
            const long long ms=std::chrono::duration_cast<std::chrono::milliseconds>(now-then).count();then=now;
            for(auto was=most.load();ms>was && !most.compare_exchange_weak(was,ms);){}
        }});}
    ~Watch(){done=true;for(auto& t:all) t.join();}
    long long stood(){urgent=0;return most.exchange(0);}
    long long urgentStood() const {return urgent;}
    // Until the PC keeps up again for two seconds, half a minute at the most.
    void quiet(){
        (void)stood();
        for(int good=0,n=0;good<8 && n<120;++n){std::this_thread::sleep_for(250ms);good=stood()<40?good+1:0;}
    }
};
template<class F> auto scene(Watch& watch,const char* name,F play){
    for(unsigned n=1;;++n){
        const unsigned was=wrong;watch.stood();
        const auto result=play();
        const auto high=watch.urgentStood(),ms=watch.stood();
        if(wrong==was) return result;
        const bool again=ms>=80 && n<3;
        std::fprintf(stderr,"%s: the threads of the test stood still for up to %lld ms, the urgent ones %lld ms%s\n",name,ms,high,again?", so it is played again":"");
        if(!again) return result;
        wrong=was;
        watch.quiet();
    }
}
}  // namespace
