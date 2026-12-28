// The friends' voices do not go back to them (voice_echo.hpp): made-up speech, a room with a loudspeaker, and the voice as it is sent.
#include "voice_echo.hpp"
#include "voice_even.hpp"
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

using namespace ac6;
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"voice echo line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)

namespace {
constexpr size_t kBlock=960;
using Sound=std::vector<float>;
// Syllables of 80 to 320 ms with a hum of their own, words, and pauses between the sentences.
Sound speech(unsigned seed,double seconds,float loud,double from=0,double says=2.5,double rests=1.2){
    std::mt19937 dice(seed);
    std::uniform_real_distribution<double> u(0,1);
    Sound s(size_t(seconds*48000));
    double at=from+u(dice)*.4,phase=0;
    while(at<seconds){
        for(const double end=at+says*(.5+u(dice));at<end && at<seconds;){
            const double lasts=.08+.24*u(dice),pitch=95+130*u(dice),power=loud*(.35+1.1*u(dice)),bright=.2+.6*u(dice);
            for(size_t i=size_t(at*48000);i<size_t((at+lasts)*48000) && i<s.size();++i){
                const double t=(i/48000.-at)/lasts,shape=std::pow(std::max(0.,std::sin(3.14159265*t)),.6);
                phase+=6.2831853*pitch/48000;
                s[i]+=float(power*shape*(std::sin(phase)+bright*std::sin(3*phase)+.4*bright*std::sin(7*phase)+.25*(u(dice)-.5)));
            }
            at+=lasts+(u(dice)<.25?.12*u(dice):.01);
        }
        at+=rests*(.4+1.2*u(dice));
    }
    return s;
}
// The way out of the speaker, through the room and into the microphone.
Sound room(const Sound& x,double delay,float strength,unsigned seed=5){
    std::mt19937 dice(seed);
    std::uniform_real_distribution<float> u(-1,1);
    Sound y(x.size());
    const size_t d=size_t(delay*48000);
    std::vector<std::pair<size_t,float>> ways{{d,1.f}};
    for(int n=1;n<24;++n) ways.push_back({d+size_t(n*n*37+n*211),.55f*std::exp(-n*.16f)*u(dice)});
    for(const auto& [k,g]:ways) for(size_t i=k;i<x.size();++i) y[i]+=strength*g*x[i-k];
    return y;
}
double power(const Sound& s,size_t from,size_t to){double p=0;for(size_t i=from;i<to && i<s.size();++i) p+=double(s[i])*s[i];return p;}
struct Run { Sound out,even; unsigned back{}; bool found{}; unsigned delay{},first{}; };   // first: the block in which a way was found
// `heard`: what the speaker plays. `own`: what the microphone hears of its own pilot. `back`: and what of the speaker.
Run run(const Sound& heard,const Sound& own,const Sound& back,float hiss=.0004f,unsigned seed=3,bool with=true){
    VoiceEcho echo;
    VoiceEven even;
    std::mt19937 dice(seed);
    std::normal_distribution<float> n(0,hiss);
    Run r;
    r.out.reserve(own.size());
    for(size_t at=0;at+kBlock<=own.size();at+=kBlock){
        std::array<float,kBlock> mic;
        for(size_t i=0;i<kBlock;++i) mic[i]=own[at+i]+back[at+i]+n(dice);
        if(with) r.back+=echo.apply(mic);
        if(!r.first && echo.found()) r.first=unsigned(at/kBlock);
        r.out.insert(r.out.end(),mic.begin(),mic.end());
        even.apply(mic);
        r.even.insert(r.even.end(),mic.begin(),mic.end());
        std::array<float,2*kBlock> plays;
        for(size_t i=0;i<kBlock;++i) plays[2*i]=plays[2*i+1]=heard[at+i];
        echo.played(plays);
    }
    r.found=echo.found();r.delay=echo.delay();
    return r;
}
constexpr size_t s(double t){return size_t(t*48000);}

// Headphones: not one sample of the own voice is touched, whoever speaks, however long, also with the same words at nearly the same time.
void headphones(){
    int wrong=0;
    for(unsigned seed=1;seed<=30;++seed){
        const auto friends=speech(seed,60,.12f),own=speech(100+seed,60,.05f);
        const Sound none(friends.size());
        const auto r=run(friends,own,none,.0004f,seed),raw=run(friends,own,none,.0004f,seed,false);
        if(r.first || r.out!=raw.out) ++wrong,std::fprintf(stderr,"headphones: seed %u found a way at %.1f s, %u blocks\n",seed,r.first*.02,r.back);
    }
    CHECK(!wrong);
    // They take turns, as people do.
    Sound a=speech(40,60,.12f,0,2,2),b(a.size());
    const auto talk=speech(41,60,.08f,0,3,.2);
    for(size_t at=0;at<a.size();at+=kBlock) if(power(a,at>s(.3)?at-s(.3):0,at+kBlock)<1e-3) for(size_t i=at;i<std::min(at+kBlock,a.size());++i) b[i]=talk[i];
    const auto r=run(a,b,Sound(a.size()));
    CHECK(!r.back);
}
// Tones that are held on both sides and began at the same time, once or a few times, with breaks at the same moment: a hum, music, a test.
void tones(){
    int wrong=0;
    for(const int breaks:{0,1,3,4}) for(const float own:{.02f,.1f,.4f}){
        Sound a(s(30)),b(a.size());
        for(size_t i=0;i<a.size();++i){
            const double t=i/48000.;
            bool on=t>.5;
            for(int n=1;n<=breaks;++n) on=on && (t<6.*n || t>6.*n+.4);
            if(on) a[i]=float(.2*std::sin(6.2831853*500*t)),b[i]=float(own*std::sin(6.2831853*440*t));
        }
        const Sound none(a.size());
        const auto r=run(a,b,none,.0001f,9),raw=run(a,b,none,.0001f,9,false);
        if(r.first || r.out!=raw.out) ++wrong,std::fprintf(stderr,"tones: %d breaks, own %.2f: a way at %.1f s, %u blocks\n",breaks,own,r.first*.02,r.back);
    }
    CHECK(!wrong);
}
// An open speaker, and the pilot there says nothing: after a few seconds nothing of the friends goes back, at any delay and loudness.
void speaker(){
    int wrong=0;
    for(const double delay:{.05,.137,.26,.41,.6}) for(const float strength:{.012f,.05f,.3f}){
        const auto friends=speech(7,40,.12f);
        const Sound quiet(friends.size());
        const auto back=room(friends,delay,strength);
        const auto with=run(friends,quiet,back),without=run(friends,quiet,back,.0004f,3,false);

        const double a=power(with.even,s(12),s(40)),b=power(without.even,s(12),s(40));
        std::fprintf(stderr,"speaker: %3.0f ms x%.3f, found %u ms at %.1f s, sent %.1f dB below what went back before\n",delay*1000,strength,with.delay,with.first*.02,10*std::log10(b/std::max(a,1e-9)));
        wrong+=!with.found || !(b>1 && a<.02*b);               // 17 dB at the least
    }
    CHECK(!wrong);
}
// He speaks himself: while nobody else does, not a word is lost. While a friend speaks he is heard, too, as long as he is the louder one.
void both(){
    const auto friends=speech(9,60,.12f);
    const auto back=room(friends,.18,.05f);
    auto own=speech(77,60,.09f,0,2.5,2.5);
    for(size_t i=0;i<s(12);++i) own[i]=0;
    const auto r=run(friends,own,back);
    CHECK(r.found);
    double said=0,kept=0;
    for(size_t at=s(12);at+kBlock<=r.out.size();at+=kBlock){
        const double o=power(own,at,at+kBlock);
        if(o/kBlock<4e-4) continue;                            // the words themselves
        said+=o;kept+=power(r.out,at,at+kBlock);
    }
    std::fprintf(stderr,"both speak: %.1f %% of the own words go out\n",100*kept/said);
    CHECK(said>1 && kept>.97*said);
}
// Then he puts headphones on and speaks quietly.
void after(){
    const auto friends=speech(15,60,.12f);
    auto back=room(friends,.2,.2f);
    for(size_t i=s(25);i<back.size();++i) back[i]=0;
    auto own=speech(78,60,.02f,0,2.5,1);
    for(size_t i=0;i<s(36);++i) own[i]=0;
    const auto r=run(friends,own,back);
    CHECK(!r.found);
    CHECK(power(r.out,s(36),s(60))>.95*power(own,s(36),s(60)));
}
void small(){
    VoiceEcho e;
    std::array<float,kBlock> mic{};
    mic.fill(.3f);
    const auto was=mic;
    CHECK(!e.apply(mic) && mic==was);
    e.played({});
    std::vector<float> none;
    CHECK(!e.apply(none));
    mic.fill(std::numeric_limits<float>::quiet_NaN());
    std::array<float,2*kBlock> bad;bad.fill(std::numeric_limits<float>::infinity());
    e.played(bad);
    CHECK(!e.apply(mic) && !e.found());
}
}
int main(){
    small();
    headphones();
    tones();
    speaker();
    both();
    after();
    std::puts("voice echo: ok");
}
