// The voice of a lobby (voice_lobby.hpp): the garage, its list, AC TEST, what can go wrong. Two to four PCs in real time
// (voice_party.hpp), and the radio by itself, block by block. The mission is in coop_voice_air.cpp.
#include "voice_party.hpp"
#include "master_volume.hpp"
#include <new>

namespace {
// The garage: on by itself, told first, the volumes and mutes of the list, the own row.
double garage(){
    Party p(4);
    // Nothing is open before the lamp and the sound. Then everybody hears everybody, without a switch.
    p.run(.9);
    for(unsigned i=0;i<4;++i){CHECK(!opened(i));CHECK(p[i].lamp.mic==Mic::Soon && p[i].lamp.listens);CHECK(top(i,.9)>.05);}
    const auto told=Clock::now();
    while(p[0].lamp.mic!=Mic::Open && Clock::now()-told<3s) p.run(.02);
    CHECK(p[0].lamp.mic==Mic::Open && micOpen(0));
    p.run(1.);
    for(unsigned i=0;i<4;++i){CHECK(p[i].lamp.mic==Mic::Open);for(unsigned k=0;k<4;++k) CHECK(hears(i,k)==(k!=i));}
    // The lamp is of the block that was played last, and the network loses three of a hundred: each is alight within a tenth of a second.
    float own=0,first=0,third=0;
    for(int i=0;i<5;++i){own=std::max(own,p[0].lamp.own);first=std::max(first,p[0].lamp.others[0]);third=std::max(third,p[0].lamp.others[2]);p.run(.02);}
    CHECK(own>.1f && first>.1f && third>.1f);
    const double plain=loud(0,1);CHECK(about(loud(0,2),plain) && about(loud(1,2),plain));

    // The list of A alone: B louder, C softer, D not at all. The others hear all as before.
    p.row(0,1).volume=2;p.row(0,2).volume=.3f;p.row(0,3).muted=true;p.run(2.1);
    CHECK(about(loud(0,1),plain*2,.2));CHECK(about(loud(0,2),plain*.3));CHECK(loud(0,3,1.6)<1e-3);     // forty pieces: the cuts of lost blocks have a little of each pitch
    CHECK(about(loud(1,2),plain) && about(loud(1,3),plain) && about(loud(2,1),plain));
    CHECK(p[0].lamp.others[2]<.01f && p[0].lamp.mic==Mic::Open);
    first=0;for(int i=0;i<5;++i){first=std::max(first,p[0].lamp.others[0]);p.run(.02);}      // a lost block is dark here, too
    CHECK(first>.25f);

    // D goes, C moves up in the list: the volume and the mute stay with the person, not with the row.
    p.row(0,2).muted=true;p.row(0,3).muted=false;p.run(1.8);CHECK(loud(0,2,1.6)<1e-3 && hears(0,3));
    p.leave(0,1);p.leave(2,1);p.leave(3,1);p[1].list.room=0;p[1].list.count=0;p[1].list.others={};p.run(.9);
    CHECK(loud(0,2,1.6)<1e-3 && hears(0,3) && !hears(0,1) && hears(2,0) && hears(2,3) && p[1].lamp.mic==Mic::Closed && !micOpen(1));
    p.row(0,2).muted=false;p.row(0,2).volume=1;p.run(.5);CHECK(about(loud(0,2),plain));

    // The own row: how loud the others get this pilot. Its mute closes the microphone itself; the others are heard on.
    p[0].list.send=.3f;p.run(.6);CHECK(about(loud(2,0),plain*.3) && about(loud(3,0),plain*.3) && about(loud(0,2),plain));
    p[0].list.send=1;p[0].list.sendMuted=true;p.run(.6);
    CHECK(!micOpen(0) && p[0].lamp.mic==Mic::Muted && !hears(2,0) && hears(0,2) && hears(0,3) && p[0].lamp.own==0);
    p[0].list.sendMuted=false;p.run(.45);CHECK(micOpen(0) && p[0].lamp.mic==Mic::Open);p.run(.3);CHECK(hears(2,0));   // at once
    p[0].list.send=0;p.run(.4);CHECK(!micOpen(0) && p[0].lamp.mic==Mic::Muted && hears(0,2));
    p[0].list.send=1;p.run(.5);CHECK(hears(2,0));

    // The headset is taken off, or another window comes to the front: no pair of eyes, and that is all. Not a block is lost,
    // and the microphone is not opened anew.
    {const unsigned count=opened(0);const size_t at=blocks(2);
     p[0].eyes=false;p.run(2.);CHECK(micOpen(0) && opened(0)==count && p[0].lamp.mic==Mic::Open && hears(3,0) && hears(0,2));
     p[0].eyes=true;p.run(.3);CHECK(hole(2,0,at).longest<.15);}

    // The host has closed the lobby.
    for(auto& x:p.pc) x->list.room=0;
    p.run(.15);for(unsigned i=0;i<4;++i) CHECK(!micOpen(i) && !channel[i] && p[i].lamp.mic==Mic::Closed && !p[i].lamp.listens);
    return plain;
}
// Loud voices at 200 %, all at once: nothing is clipped, and one voice stays clean.
void loudest(){
    Party p(4);{std::lock_guard l(guard);for(auto& e:ear) e.loud=.5f;}
    for(auto& x:p.pc){x->list.send=2;x->panel.volume=1;for(auto& o:x->list.others) o.volume=2;}
    p.run(3.);
    for(unsigned i=0;i<4;++i) CHECK(top(i,1.)<2*voiceloud::kMost+1e-4 && top(i,1.)>.6f);     // the sum of both ears, each stays under the top (voice_loudness.hpp)
    for(unsigned k:{2u,3u}) p[k].list.sendMuted=true;p.run(.8);
    const auto one=middle(last(0,.5),1);std::printf("200 %% twice, a loud voice: %.3f, besides it %.3f\n",one.tone,one.rest);
    CHECK(one.rest<one.tone*.1);
    p[0].list.send=p[1].list.send=1;p.row(0,1).volume=p.row(1,0).volume=1;p.run(.8);
    const auto plain=middle(last(0,.5),1);std::printf("100 %% twice, the same voice: %.3f, besides it %.3f\n",plain.tone,plain.rest);
    CHECK(plain.tone<=one.tone*1.02);
}
// AC TEST: the voice of the garage goes on, whatever happens to the cabin; only a hand ends the own one.
void test(double plain){
    Party p(2);auto& a=p[0];
    p.run(2.2);CHECK(hears(1,0) && hears(0,1));const unsigned before=opened(0);
    size_t from;{std::lock_guard l(guard);from=ear[0].heard.size();}
    a.list.place=Place::Test;a.list.mission=7970;p.run(1.);
    CHECK(a.panel.enabled && a.lamp.mic==Mic::Open && opened(0)==before);
    // Shot down and without power for longer than the four seconds of a mission: nothing on the voice, no tail.
    a.down=true;a.shutdown=1;p.run(5.);
    CHECK(a.panel.enabled && a.lamp.mic==Mic::Open && opened(0)==before);
    {const auto m=middle(last(1,1.),0);CHECK(about(m.tone,plain) && m.rest<m.tone*.15);}
    a.down=false;
    // Without a hole: every piece of 100 ms since the garage has the voice in it.
    {std::lock_guard l(guard);unsigned holes=0,all=0;
     for(size_t k=from;k+4800<=ear[0].heard.size();k+=4800,++all) holes+=toneIn(&ear[0].heard[k],1920,1)<.02 && toneIn(&ear[0].heard[k+1920],1920,1)<.02;
     std::printf("into AC TEST: %u of %u pieces without the voice\n",holes,all);CHECK(!holes && all>50);}
    // The knob of the cabin counts for all together.
    a.panel.volume=.65f/2;p.run(.5);CHECK(about(loud(0,1),plain/2));a.panel.volume=.65f;
    // COM off and on by hand: the own voice alone. No sound for it, the cabin has its lamp.
    a.hand(false);p.run(.5);CHECK(!micOpen(0) && channel[0]==1 && a.lamp.mic==Mic::Muted && a.lamp.listens && a.list.sendMuted && !hears(1,0,.2) && hears(0,1));
    const auto sent=sentTo[0][1];p.run(.3);CHECK(sentTo[0][1]==sent && hears(0,1));     // the friend is heard on
    a.hand(true);p.run(1.);CHECK(micOpen(0) && !a.list.sendMuted && hears(1,0) && hears(0,1));
    // Home, and there again: COM is where the hand has left it, and so is the own row.
    a.hand(false);p.run(.4);const unsigned count=opened(0);
    a.go(Place::Garage);p.run(2.);CHECK(!a.panel.enabled && a.list.sendMuted && a.lamp.mic==Mic::Muted && opened(0)==count && hears(0,1));
    a.list.sendMuted=false;p.run(.8);CHECK(a.panel.enabled && a.lamp.mic==Mic::Open && hears(1,0));
    a.go(Place::Test,7970);p.run(.5);CHECK(a.panel.enabled && a.lamp.mic==Mic::Open && hears(1,0) && hears(0,1));
}
// The picture stands still, the lobby stops telling, a microphone is missing, the headphones are.
void trouble(){
    Party p(2);auto& a=p[0];
    p.run(2.2);CHECK(hears(1,0));const unsigned count=opened(0);
    // For longer than any load that was seen (1.7 s): nobody notices. A game that hangs does not keep its microphone open.
    {const size_t at=blocks(1),own=blocks(0);p.run(6.,0);const auto out=hole(1,0,at),in=hole(0,1,own);
     std::printf("the picture stands still for 6 s: longest hole %.0f ms at the friend's, %.0f ms here\n",out.longest*1000,in.longest*1000);
     CHECK(out.longest<.15 && in.longest<.15 && micOpen(0) && opened(0)==count);}
    p.run(.3);
    {const auto still=Clock::now();while(micOpen(0) && Clock::now()-still<35s) p.run(.05,0);
     const double closed=std::chrono::duration<double>(Clock::now()-still).count();
     std::printf("it hangs: the microphone is closed after %.1f s\n",closed);CHECK(closed>29 && closed<31);
     p.run(.2,0);CHECK(!channel[0]);}
    p.run(.5);CHECK(!micOpen(0) && a.lamp.mic==Mic::Soon);p.run(1.4);CHECK(micOpen(0) && hears(1,0) && hears(0,1));       // told like the first time
    // The microphone goes and comes, as with a headset that sleeps: COM stays, and it is looked for.
    {std::lock_guard l(guard);ear[0].plugged=false;ear[0].mic=false;}
    p.run(1.2);CHECK(a.lamp.mic==Mic::Missing && a.panel.enabled && !a.list.sendMuted && hears(0,1) && a.lamp.listens);
    {std::lock_guard l(guard);ear[0].plugged=true;}
    p.run(5.8);CHECK(a.lamp.mic==Mic::Open && a.panel.enabled && hears(1,0) && hears(0,1));
    // The headphones: tried again, ever later. COM stays.
    {std::lock_guard l(guard);ear[0].phones=ear[0].speaker=ear[0].mic=false;}
    p.run(1.2);CHECK(!channel[0] && a.panel.enabled && !a.lamp.listens);
    {std::lock_guard l(guard);ear[0].phones=true;}
    p.run(2.4);CHECK(a.panel.enabled && a.lamp.mic==Mic::Open && hears(0,1) && hears(1,0));
    // No microphone from the beginning.
    a.list.room=0;p.run(.3);{std::lock_guard l(guard);ear[0].plugged=false;}
    a.list.room=kLobby;p.run(2.);CHECK(a.lamp.mic==Mic::Missing && hears(0,1) && !hears(1,0));
}
// Somebody comes: how long the others lose the voice of each other for it.
void comes(){
    Party p(3);for(unsigned i:{0u,1u}) p.leave(i,2);p[2].list.room=0;p.run(2.4);CHECK(hears(0,1) && hears(1,0));
    size_t from;{std::lock_guard l(guard);from=ear[0].at.size();}
    for(unsigned i:{0u,1u}) p.join(i,2);p[2].list.room=kLobby;p.run(.8);
    CHECK(p[0].lamp.mic==Mic::Open && p[2].lamp.mic==Mic::Soon);
    double hole=0;{std::lock_guard l(guard);auto then=ear[0].at[from-1];
     for(size_t i=from;i<ear[0].at.size();++i) if(toneIn(&ear[0].heard[i*960],960,1)>.02){
         hole=std::max(hole,std::chrono::duration<double>(ear[0].at[i]-then).count());then=ear[0].at[i];}}
    std::printf("a third pilot comes: the longest hole in the voice of the second is %.0f ms\n",hole*1000);CHECK(hole<.35);
    p.run(1.4);for(unsigned i=0;i<3;++i) for(unsigned k=0;k<3;++k) CHECK(hears(i,k)==(k!=i));
}
// Block by block, without threads and without a clock.
struct Phones {
    std::vector<float> played;                      // the loudest of each block
    bool open(){return true;}
    void close(){}
    bool read(std::span<float> m){std::fill(m.begin(),m.end(),.2f);return true;}
    bool write(std::span<const float> s){float t=0;for(float v:s) t=std::max(t,std::abs(v));played.push_back(t);return true;}
};
struct Flood {
    std::deque<VoiceLink::Packet> in;unsigned out{};
    bool open(Id,std::span<const Id>){return true;}
    bool connected() const {return true;}
    void close(){}
    bool send(Id,std::span<const uint8_t>){++out;return true;}
    size_t receive(Id& from,std::span<uint8_t> b){
        if(in.empty()) return 0;
        from=2;std::copy(in.front().begin(),in.front().end(),b.begin());in.pop_front();return VoiceLink::Packet{}.size();
    }
};
struct Bench {
    VoiceRoom here{1,77,3,{2},1},there{2,77,3,{1},1};
    Phones phones;Flood wire;VoiceRadio<Phones,Flood> radio{here,0,phones,wire};VoiceLink other{there,0};
    VoiceStatus s{0,1,true};
    unsigned long long spoken{};
    static constexpr double plain=VoiceEven::kSpeech*voiceloud::kCall;     // VOL up, the speaker in the middle: how high a tone of that loudness goes
    explicit Bench(bool com=true,bool down=false){s.lobby=true;s.listen=!com;s.down=down;CHECK(radio.start(s,[]{return true;}));}
    void says(unsigned n){while(n--){VoiceLink::Mono m;for(float& v:m) v=.4f*float(std::sin(6.283185307*500*double(spoken++%48000)/48000));VoiceLink::Packet p{};CHECK(other.transmit(m,{0,1,true},p));wire.in.push_back(p);}}
    float tick(){CHECK(radio.tick(s,[]{return true;}));return phones.played.empty()?-1.f:phones.played.back();}
};
void bench(){
    {   // MUTE. The block of that moment fades out, then nothing. The own voice goes out as before, the headphones stay in use.
        Bench t;float now=0;for(int i=0;i<6;++i){t.says(1);now=t.tick();}CHECK(now>.1f);
        const auto sent=t.wire.out;const auto played=t.phones.played.size();
        t.s.mute=true;t.says(1);(void)t.tick();for(int i=0;i<30;++i){t.says(1);CHECK(t.tick()==0);}
        CHECK(t.wire.out==sent+31 && t.phones.played.size()==played+31 && t.wire.in.empty());
        // A flood, and the button let go in the middle of it: not a block of what was said before, then the friend again.
        t.says(100);CHECK(t.tick()==0 && t.tick()==0 && t.wire.in.size()==76);
        t.s.mute=false;while(!t.wire.in.empty()) CHECK(t.tick()==0);
        CHECK(t.tick()==0);for(int i=0;i<4;++i){t.says(1);now=t.tick();}CHECK(now>.1f);
        // Nobody speaks when it is pressed, and somebody begins while it is on.
        for(int i=0;i<10;++i) (void)t.tick();
        t.s.mute=true;(void)t.tick();for(int i=0;i<6;++i){t.says(1);CHECK(t.tick()==0);}
    }
    {   // COM off: nothing is sent, the friend is heard. On and off again.
        Bench t(false);float now=0;for(int i=0;i<6;++i){t.says(1);now=t.tick();}CHECK(now>.1f && !t.wire.out && !t.radio.open());
        t.s.listen=false;for(int i=0;i<5;++i){t.says(1);now=t.tick();}CHECK(now>.1f && t.wire.out==5 && t.radio.open());
        t.s.listen=true;for(int i=0;i<5;++i){t.says(1);now=t.tick();}CHECK(now>.1f && t.wire.out==5 && !t.radio.open());
    }
    // Shot down, with COM and without, with MUTE and without: 200 blocks of breakup and static, 200 of nothing, then the
    // friend under a faint noise. The own voice goes the same way, and nothing opens or closes for it.
    constexpr int off=int(RadioDown::off/20'000'000),on=int(RadioDown::on/20'000'000),all=on+160;
    static_assert(off==200 && on==400);
    for(const bool com:{true,false}) for(const int mode:{0,1,2}){            // 0: as it is, 1: MUTE, 2: VOL at 0 until the friend is back
        Bench t(com);t.s.mute=mode==1;t.s.volume=mode==2?0.f:1.f;
        for(int i=0;i<10;++i){t.says(1);(void)t.tick();}
        const auto sent=t.wire.out;t.s.down=true;t.s.stop=77;
        std::vector<float> x;
        for(int i=0;i<all;++i){
            if(mode==2 && i==on+10) t.s.volume=1;
            if(mode!=1) t.s.since=i*20'000'000ll;                           // told of the time, or of the beginning alone
            const auto before=t.phones.played.size();const auto out=t.wire.out;
            t.says(1);const float v=t.tick();x.push_back(t.phones.played.size()>before?v:0.f);
            CHECK(t.wire.out-out==unsigned(com && (i<off || i>=on)));
            CHECK(t.radio.fall()==(i+1<off?VoiceFall::Breaks:i+1<on?VoiceFall::Cut:VoiceFall::Faint) && t.radio.open()==com);
        }
        CHECK(t.wire.out==(com?sent+unsigned(all-on+off):0u));
        if(mode==1){for(const float v:x) CHECK(v==0);}
        else{
            unsigned rough=0,hiss=0,back=0;for(int i=0;i<100;++i) rough+=x[i]>.005f;for(int i=100;i<off-1;++i) hiss+=x[i]>.02f;for(int i=on+15;i<all;++i) back+=x[i]>.1f;
            if(mode==0) CHECK(rough>50 && hiss>90);      // the breakup has gaps
            for(int i=off;i<on;++i) CHECK(x[i]==0);
            CHECK(back>120);
            if(mode==0) CHECK(x[on]>.1f);
        }
        // And up again.
        t.s.down=false;t.s.mute=false;for(int i=0;i<20;++i){t.says(1);(void)t.tick();}
        t.says(1);CHECK(about(t.tick(),Bench::plain,.03));
    }
    // COM, MUTE and VOL are moved while both voices are cut off: they count, and nothing is heard any sooner.
    for(const bool com:{true,false}){
        Bench t(com);t.s.down=true;
        for(int i=0;i<all;++i){
            if(i==off+40) t.s.listen=com;                   // the other way, and back
            if(i==off+90 && com) t.s.listen=false;
            if(i==off+60) t.s.mute=true;
            if(i==off+80) t.s.mute=false;
            if(i==off+100) t.s.volume=.5f;
            const auto out=t.wire.out;t.says(1);const float v=t.tick();
            if(i>=off && i<on) CHECK(v==0 && t.wire.out==out);
            if(i>=on) CHECK(t.wire.out==out+1 && t.radio.open());
            if(i==on+30) CHECK(v>.05f && v<.2f);
        }
    }
    // Up again in the middle of the breakup, in the static, in the cut and after it: over at once, both ways. And down once
    // more: all of it from the beginning.
    for(const int at:{40,150,230,on+50}){
        Bench t;for(int i=0;i<10;++i){t.says(1);(void)t.tick();}
        t.s.down=true;t.s.stop=1;for(int i=0;i<at;++i){t.says(1);(void)t.tick();}
        t.s.down=false;auto was=t.wire.out;for(int i=0;i<6;++i){t.says(1);(void)t.tick();}
        CHECK(t.wire.out==was+6 && t.radio.fall()==VoiceFall::None);t.says(1);CHECK(about(t.tick(),Bench::plain,.03));
        t.s.down=true;t.s.stop=2;was=t.wire.out;for(int i=0;i<on+5;++i){t.says(1);(void)t.tick();}CHECK(t.wire.out==was+unsigned(off)+5);
    }
    {   // A voice that nothing is wrong with is the same with and without a cabin around it.
        Bench a,b;b.s.since=9'000'000'000;b.s.stop=5;for(int i=0;i<30;++i){a.says(1);b.says(1);CHECK(a.tick()==b.tick());}CHECK(a.phones.played.back()>.1f);
    }
    // A radio that opens while the AC is down (a new pilot, a picture that stood still) is where the cabin is: still cut
    // off, or the friend under the noise at once.
    {Bench t(true,true);t.s.since=6'000'000'000;for(int i=0;i<on-300;++i){t.says(1);CHECK(t.tick()==0 && !t.wire.out);}t.says(1);CHECK(t.tick()>.1f && t.wire.out==1);}
    {Bench t(false,true);t.s.since=30'000'000'000;unsigned back=0;for(int i=0;i<60;++i){t.says(1);back+=t.tick()>.1f;}CHECK(back>40);}
}
// The delay from mouth to ear and the holes.
struct Quality {double delay{};unsigned holes{},blocks{};};
Quality quality(){
    Party p(2);
    p.run(2.2);CHECK(hears(1,0) && hears(0,1));
    Quality q;
    size_t from;{std::lock_guard l(guard);from=ear[1].at.size();}
    p.run(8.);
    {std::lock_guard l(guard);for(size_t i=from;i<ear[1].at.size();++i,++q.blocks) q.holes+=toneIn(&ear[1].heard[i*960],960,0)<.05;}
    std::vector<double> all;
    for(unsigned n=0;n<9;++n){
        {std::lock_guard l(guard);ear[0].talks=false;}p.run(.3);
        size_t i;const auto t=Clock::now();{std::lock_guard l(guard);ear[0].talks=true;i=ear[1].at.size();}p.run(.3+.007*n);
        std::lock_guard l(guard);
        for(;i<ear[1].at.size();++i) if(toneIn(&ear[1].heard[i*960],960,0)>.05){all.push_back(std::chrono::duration<double>(ear[1].at[i]-t).count());break;}
    }
    CHECK(all.size()==9);std::sort(all.begin(),all.end());if(!all.empty()) q.delay=all[all.size()/2];
    return q;
}
}  // namespace

int main(int argc,char** argv){
    std::setvbuf(stdout,nullptr,_IONBF,0);
    // A volume, by itself: 100 % changes nothing at all, and 200 % is twice as loud, whatever it was.
    {VoiceGain b;std::vector<float> x(960);for(size_t i=0;i<x.size();++i) x[i]=.9f*float(std::sin(.05*double(i)));const auto was=x;
     b.apply(x,1);CHECK(x==was);b.apply(x,2);CHECK(x[500]==was[500]*2);VoiceGain c;auto y=was;for(auto& v:y) v*=.2f;c.apply(y,2);CHECK(std::abs(y[500]-was[500]*.4f)<1e-6f);
     c.apply(y,NAN);CHECK(std::isfinite(y[500]));VoiceGain d;y=was;d.apply(y,0);CHECK(level(y.data(),y.size())==0 && d.silent(0) && !d.silent(.1f));}
    {LobbyVoice v;v.self=1;v.room=2;CHECK(!roomOf(v,1).sound());v.count=1;v.others[0]={5,1.5f,false};CHECK(roomOf(v,1).sound() && levelsOf(v).of(5)==1.5f && levelsOf(v).of(6)==1);}
    // One switch with two handles: whichever is moved counts, one that comes or goes changes nothing.
    {TwoHandled s{true};using O=std::optional<bool>;
     CHECK(s.step(O{},O{}) && s.step(O{},false) && s.step(O{},true) && !s.step(O{},false));          // the cabin alone, from its second look on
     CHECK(!s.step(true,false) && !s.step(false,false) && s.step(true,false) && s.step(true,true));  // the list has come, and is moved
     CHECK(!s.step(true,false) && !s.step(false,false) && !s.step(O{},false) && !s.step(O{},O{}) && !s.step(true,true) && s.step(true,false));}
    {   // VOL at 0: nothing of the friend, and the tone that tells of the microphone. The headphones get nothing else.
        struct Clears : Phones { unsigned cleared{}; bool clearPlayback(){++cleared;return true;} } phones;
        Flood wire;VoiceRadio<Clears,Flood> radio{VoiceRoom{1,77,3,{2},1},0,phones,wire};VoiceLink other{VoiceRoom{2,77,3,{1},1},0};
        VoiceStatus s{0,1,true};s.lobby=true;const auto yes=[]{return true;};CHECK(radio.start(s,yes));
        const auto block=[&]{VoiceLink::Mono m;for(size_t i=0;i<m.size();++i) m[i]=.4f*float(std::sin(6.283185307*500*double(i)/48000));VoiceLink::Packet p{};CHECK(other.transmit(m,{0,1,true},p));wire.in.push_back(p);CHECK(radio.tick(s,yes));};
        for(int i=0;i<10;++i) block();
        s.volume=0;const auto n=phones.played.size();for(int i=0;i<10;++i) block();CHECK(phones.played.size()==n && phones.cleared==1);
        s.chime=1;s.chimeKind=VoiceChime::Kind::Opens;for(int i=0;i<40;++i) block();
        const auto tones=phones.played.size()-n;float most=0;for(size_t i=n;i<phones.played.size();++i) most=std::max(most,phones.played[i]);
        CHECK(tones>3 && tones<30 && most>.02f && most<.13f && phones.cleared==1);
        s.volume=1;for(int i=0;i<10;++i) block();CHECK(phones.played.back()>.1f);
    }
    {   // The clock of a shutdown: the game's word, and the cabin's stop where it shows one.
        constexpr std::int64_t ms=1'000'000,s=1000*ms;
        const VoicePanel panel;const auto pair=[&](std::int64_t since){VoiceStatus v;v.down=since>=0;v.since=std::max<std::int64_t>(since,0);v.stop=v.down;return v;};
        const auto gone=[&](CabinVoice& c,std::int64_t now,uint64_t fell){c.step(now,fell);const auto l=c.lend(panel,VoicePlace{},now);CHECK(l.down==(fell!=0) && (l.stop!=0)==l.down);return l.since;};
        {CabinVoice c;CHECK(gone(c,10*s,0)==0);CHECK(gone(c,11*s,3)==0);c.drawn(pair(0),11*s+30*ms);        // the cabin is a pair behind: its clock counts
         CHECK(gone(c,13*s,3)==2*s-30*ms);c.drawn(pair(1970*ms),13*s);CHECK(gone(c,14*s,3)==3*s-30*ms);
         CHECK(gone(c,15*s,0)==0);CHECK(gone(c,16*s,4)==0);CHECK(gone(c,17*s,4)==s);}                       // and the next one is not that stop
        {CabinVoice c;CHECK(gone(c,10*s,3)==0 && c.ahead(10*s+400*ms)==0);CHECK(gone(c,16*s,3)==6*s && c.ahead(16*s)==6*s);c.drawn(pair(0),16*s);             // the headset comes on after 6 s
         CHECK(gone(c,17*s,3)==7*s);c.drawn(pair(2*s),18*s);CHECK(gone(c,19*s,3)==9*s);
         const auto was=c.lend(panel,VoicePlace{},19*s).stop;CHECK(gone(c,20*s,4)==0 && c.lend(panel,VoicePlace{},20*s).stop!=was);}   // down again without a frame in between
        {CabinVoice c;c.drawn(pair(5*s),10*s);CHECK(gone(c,10*s,3)==5*s);c.reset();CHECK(gone(c,11*s,0)==0);   // back from the game's own view: where the cabin is
         CHECK(gone(c,12*s,3)==0);c.drawn(pair(20*s),12*s+20*ms);CHECK(gone(c,13*s,3)==21*s-20*ms);}
    }
    {   // The volume of everything: over VOL, over a voice and over a tone, and never on what goes out.
        auto& lever=mastervolume::output();static float set=1;
        lever.~Output();new(&lever) mastervolume::Output([](uint64_t,float v){set=v;return 1;},[]{return true;});
        uint64_t ms=1000;const auto turn=[&](float to){for(int i=0;i<40;++i) (void)lever.frame(to,ms+=10);CHECK(mastervolume::gain()==to && set==to);};
        Bench t;t.s.volume=.5f;const auto next=[&]{t.says(1);(void)t.tick();t.says(1);return t.tick();};for(int i=0;i<10;++i) (void)next();
        const float full=next();CHECK(full>.05f && full<.5f);
        for(const float to:{mastervolume::factor(-1),mastervolume::factor(1),1.f}){const auto out=t.wire.out;turn(to);CHECK(about(next(),full*to,.004) && t.wire.out==out+2);}
        const auto tone=[]{Bench b;(void)b.tick();b.s.chime=1;b.s.chimeKind=VoiceChime::Kind::Opens;const auto n=b.phones.played.size();
            for(int i=0;i<10;++i) (void)b.tick();float most=0;for(size_t i=n;i<b.phones.played.size();++i) most=std::max(most,b.phones.played[i]);return most;};
        const float one=tone();turn(mastervolume::factor(-1));CHECK(one>.05f && about(tone(),one*mastervolume::factor(-1),.003));turn(1);
    }
    // COM: nothing but a hand and the row of the settings moves it.
    {VoicePanel p;p.set(true);CHECK(p.enabled && p.lampSignal()==1);flick(p);CHECK(!p.enabled && p.lampSignal()==0);p.set(false);CHECK(!p.enabled);flick(p);CHECK(p.enabled);}
    bench();
    if(argc>1 && std::string_view(argv[1])=="bench"){std::printf("block by block: %s\n",wrong?"failed":"ok");return wrong!=0;}
    Watch watch;
    const double plain=scene(watch,"garage",garage);
    scene(watch,"loud voices",[]{loudest();return 0;});
    scene(watch,"AC TEST",[&]{test(plain);return 0;});
    scene(watch,"trouble",[]{trouble();return 0;});
    scene(watch,"a third pilot",[]{comes();return 0;});
    scene(watch,"mouth to ear",[]{
        const auto q=quality();
        std::printf("mouth to ear: %.0f ms, %u of %u blocks lost\n",q.delay*1000,q.holes,q.blocks);
        CHECK(q.delay<.14 && double(q.holes)/std::max(1u,q.blocks)<.09);        // 3 % are lost on the line
        return 0;});
    CHECK(!twoOwners);
    if(wrong){std::fprintf(stderr,"voice of the lobby: %u checks failed\n",wrong);return 1;}
    std::printf("voice of the lobby: garage, volumes, mutes, AC TEST, trouble ok (%.0f s)\n",seconds());
}
