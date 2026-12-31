// What the loudspeaker plays, and the noise of the room, do not go out with the own voice (voice_clean.hpp): made-up speech and game, a room, two
// clocks, and the whole radio with a device that hears what the PC plays.
#include "voice_radio.hpp"
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <limits>
#include <random>
#include <vector>

using namespace ac6;
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"voice clean line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)

namespace {
constexpr size_t kBlock=960;
using Sound=std::vector<float>;
Sound speech(unsigned seed,double seconds,float loud,double from,double to){
    std::mt19937 dice(seed);
    std::uniform_real_distribution<double> u(0,1);
    Sound s(size_t(seconds*48000));
    double at=from,phase=0;
    while(at<to){
        const double lasts=.08+.24*u(dice),pitch=95+130*u(dice),power=loud*(.35+1.1*u(dice)),bright=.2+.6*u(dice);
        for(size_t i=size_t(at*48000);i<size_t((at+lasts)*48000) && i<s.size();++i){
            const double t=(i/48000.-at)/lasts,shape=std::pow(std::max(0.,std::sin(3.14159265*t)),.6);
            phase+=6.2831853*pitch/48000;
            s[i]+=float(power*shape*(std::sin(phase)+bright*std::sin(3*phase)+.4*bright*std::sin(7*phase)+.2*std::sin(13*phase)));
        }
        at+=lasts+(u(dice)<.25?.12*u(dice):.01);
    }
    return s;
}
// Left and right: engines, shots and music, not the same on both sides, and the voice of a friend.
Sound game(unsigned seed,double seconds){
    const size_t n=size_t(seconds*48000);
    const auto voice=speech(seed+7,seconds,.12f,1,seconds);
    std::mt19937 dice(seed);
    std::uniform_real_distribution<float> u(-1,1);
    Sound s(2*n);
    float low[2]{},boom=0;
    for(size_t i=0;i<n;++i){
        if(dice()%28800==0) boom=.35f;
        boom*=.9998f;
        for(int w=0;w<2;++w){
            low[w]+=.12f*(u(dice)-low[w]);
            const double t=double(i)/48000;
            s[2*i+w]=.25f*low[w]*(.5f+boom*4)+.05f*float(std::sin(6.2831853*(w?330:220)*t)*(.6+.4*std::sin(3*t)))+(w?.8f:1.f)*voice[i];
        }
    }
    return s;
}
// Both speakers into the microphone, `late` seconds, with a room behind; the clock of the microphone is off by `ppm`.
Sound room(const Sound& lr,float strength,double late=.05,double ppm=0,float bent=0){
    std::mt19937 dice(5);
    std::uniform_real_distribution<float> u(-1,1);
    const size_t n=lr.size()/2;
    Sound y(n),x(n);
    for(int w=0;w<2;++w){
        for(size_t i=0;i<n;++i){
            const double at=double(i)*(1+ppm*1e-6);
            const size_t j=size_t(at);
            const float t=float(at-double(j)),a=j<n?lr[2*j+w]:0,b=j+1<n?lr[2*j+2+w]:0;
            x[i]=a+(b-a)*t;
            if(bent>0) x[i]=std::tanh(x[i]*bent)/bent;
        }
        const size_t d=size_t(late*48000)+w*13;
        for(size_t i=d;i<n;++i) y[i]+=.8f*strength*x[i-d];
        for(int k=1;k<60;++k){
            const size_t to=d+size_t(k*150)+dice()%140;
            const float g=.3f*strength*std::exp(-k*.08f)*u(dice);
            for(size_t i=to;i<n;++i) y[i]+=g*x[i-to];
        }
    }
    return y;
}
double loud(const Sound& s,double from,double to){
    double p=0;size_t n=0;
    for(size_t i=size_t(from*48000);i<size_t(to*48000) && i<s.size();++i,++n) p+=double(s[i])*s[i];
    return 10*std::log10(p/double(std::max<size_t>(n,1))+1e-14);
}
// How well `out` is `in`, 10 ms later: signal against everything else, dB.
double same(const Sound& in,const Sound& out,double from,double to){
    double ii=0,io=0,oo=0;
    for(size_t i=size_t(from*48000);i<size_t(to*48000) && i+480<out.size();++i){const double a=in[i],b=out[i+480];ii+=a*a;io+=a*b;oo+=b*b;}
    const double is=io*io/(ii*oo+1e-30);
    return 10*std::log10(is/(1-is+1e-9));
}
struct Way { float hiss=.0004f; bool plays=true; int stall=0; };
Sound run(const Sound& lr,const Sound& own,const Sound& back,Way how={}){
    auto clean=std::make_unique<VoiceClean>();
    std::mt19937 dice(3);
    std::normal_distribution<float> n(0,how.hiss);
    Sound out;
    size_t fed=0;
    for(size_t at=0;at+kBlock<=own.size();at+=kBlock){
        std::array<float,kBlock> mic;
        for(size_t i=0;i<kBlock;++i) mic[i]=own[at+i]+(back.empty()?0:back[at+i])+n(dice);
        // The sound of the PC comes in packets of 10 ms, sooner or later.
        const size_t to=std::min(at+kBlock+480*(dice()%3),lr.size()/2);
        if(how.plays) for(;fed+480<=to;fed+=480) clean->played(std::span(lr).subspan(2*fed,960));
        // A stall: the device gives the last of three blocks.
        if(how.stall && at/kBlock==size_t(how.stall)){out.resize(out.size()+2*kBlock);at+=2*kBlock;for(size_t i=0;i<kBlock;++i) mic[i]=own[at+i]+back[at+i];
            for(;fed+480<=at+kBlock;fed+=480) clean->played(std::span(lr).subspan(2*fed,960));
            clean->apply(mic,3);}
        else clean->apply(mic);
        for(const float v:mic) CHECK(std::isfinite(v) && std::abs(v)<=1);
        out.insert(out.end(),mic.begin(),mic.end());
    }
    return out;
}
template<size_t N> void transform(){
    auto f=std::make_unique<fourier::Real<N>>();
    std::mt19937 dice(1);
    std::uniform_real_distribution<float> u(-1,1);
    std::vector<float> x(N),y(N);
    std::vector<fourier::C> X(N/2+1);
    for(auto& v:x) v=u(dice);
    f->forward(x.data(),X.data(),X.size());
    for(const size_t k:{size_t(0),size_t(1),size_t(7),N/6,N/2-1,N/2}){
        double r=0,i=0;
        for(size_t n=0;n<N;++n){const double w=-6.283185307179586*double(k*n%N)/double(N);r+=x[n]*std::cos(w);i+=x[n]*std::sin(w);}
        CHECK(std::abs(r-X[k].r)<2e-3 && std::abs(i-X[k].i)<2e-3);
    }
    f->back(X.data(),y.data(),X.size());
    for(size_t n=0;n<N;++n) CHECK(std::abs(x[n]-y[n])<1e-5f);
}
// The radio of the pilot with the loudspeaker, and what goes out of it.
struct Pc {
    const Sound *lr{},*mic{};
    bool gives=true,open_=false;
    size_t at=0,fed=0;
    Sound heard;
    bool openWhile(const std::function<bool()>& a,bool){return open_=a();}
    bool microphone(bool w){return w;}
    bool available() const {return open_;}
    void close(){open_=false;}
    unsigned taken() const {return 1;}
    bool plays() const {return gives;}
    size_t rendered(std::span<float> to){
        if(!gives) return 0;
        const size_t end=std::min(2*(at+kBlock),lr->size()),n=std::min(to.size(),end>fed?end-fed:0);
        std::copy_n(lr->begin()+std::ptrdiff_t(fed),n,to.begin());
        fed+=n;
        return n;
    }
    bool read(std::span<float> x){
        for(size_t i=0;i<x.size();++i) x[i]=at+i<mic->size()?(*mic)[at+i]:0;
        at+=x.size();
        return true;
    }
    bool write(std::span<const float> x){heard.insert(heard.end(),x.begin(),x.end());return true;}
};
struct Line {
    Sound* out;
    bool open(uint64_t,std::span<const uint64_t>){return true;}
    bool connected() const {return true;}
    void close(){}
    bool send(uint64_t,std::span<const uint8_t> b){
        for(size_t i=0;i<320;++i) out->push_back(float(int16_t(uint16_t(b[24+2*i])|uint16_t(b[25+2*i])<<8))/32768.f);
        return true;
    }
    size_t receive(uint64_t& from,std::span<uint8_t>){from=0;return 0;}
};
// How loud it goes out between two times, by the radio's own 16 kHz.
double sent(const Sound& s,double from,double to){Sound w;for(const float v:s) for(int i=0;i<3;++i) w.push_back(v);return loud(w,from,to);}
Sound through(const Sound& lr,const Sound& mic,bool gives,int* source=nullptr,float* by=nullptr){
    Sound out;
    Pc pc;pc.lr=&lr;pc.mic=&mic;pc.gives=gives;
    Line line{&out};
    VoiceRadio radio(VoiceRoom{10,3,1,{20},1,9},1,pc,line);
    VoiceStatus s{};
    s.enabled=s.lobby=true;s.volume=.65f;
    const auto yes=[]{return true;};
    CHECK(radio.start(s));
    (void)voiceTally().tell(1);
    for(size_t t=0;t<mic.size()/kBlock;++t) CHECK(radio.tick(s,yes));
    (void)voiceTally().tell(2);
    if(const auto n=voiceTally().tell(20000)){if(source)*source=n->source;if(by)*by=n->cleaned();}
    return out;
}
}
int main(){
    transform<1920>();transform<960>();
    const double end=20;
    const auto lr=game(1,end);
    const auto silent=Sound(size_t(end*48000)),own=speech(40,end,.16f,8,12);
    // An open headset; a loudspeaker that overdrives, and two clocks that drift; a stall of the audio thread.
    struct { float strength;double late,ppm;float bent;int stall;double least; } const ways[]{{.1f,.05,0,0,0,30},{.4f,.12,0,0,0,30},{.4f,.05,60,2,0,24},{.1f,.05,0,0,350,26}};
    for(const auto& w:ways){
        const auto back=room(lr,w.strength,w.late,w.ppm,w.bent);
        const auto alone=run(lr,silent,back,{.0002f,true,w.stall}),both=run(lr,own,back,{.0002f,true,w.stall});
        const double before=loud(back,14,20),after=loud(alone,14,20),first=loud(alone,1.5,4);
        std::printf("speaker x%.1f, %3.0f ms late, %3.0f ppm: %.1f dB in the microphone, %.1f left (%.1f in the first seconds); beside a voice %.1f; the voice is itself by %.1f dB (%.1f without)\n",
            w.strength,w.late*1000,w.ppm,before,after,first,loud(both,14,20),same(own,both,8,12),[&]{Sound m=own;for(size_t i=0;i<m.size();++i) m[i]+=back[i];m.insert(m.begin(),480,0.f);return same(own,m,8,12);}());
        CHECK(after<before-w.least && loud(both,14,20)<before-w.least+4);
        CHECK(first<loud(back,1.5,4)-(w.ppm>0?8:12));
        CHECK(same(own,both,8,12)>(w.strength>.2f?9:14));
        const double lost=loud(own,8,12)-loud(both,8,12);
        std::printf("  of the voice itself %.1f dB are lost\n",lost);
        CHECK(lost>-1 && lost<(w.strength>.2f?2.5:1));     // the loud one is nearly as loud as the voice
    }
    // Headphones: nothing of the PC is in the microphone, and nothing gets into the voice, however loud it plays. Nor with nothing playing at all.
    for(const bool plays:{true,false}){
        const auto out=run(lr,own,{},{.0002f,plays,0});
        std::printf("headphones, %s: the voice is itself by %.1f dB, without it %.1f dB\n",plays?"the game plays":"nothing plays",same(own,out,8,12),loud(out,14,20));
        CHECK(same(own,out,8,12)>18 && loud(out,14,20)<-78);
    }
    {   // A microphone that gives nothing at all: silence, not a trace of what is played.
        const auto out=run(lr,silent,{},{0.f,true,0});
        for(const float v:out) CHECK(v==0 || std::abs(v)<1e-9f);
    }
    {   // The fan of the room, 45 dB below full scale: gone between the words and quieter in them.
        const auto out=run(lr,own,{},{.0056f,false,0});
        std::printf("a fan at -45 dB: %.1f left, the voice is itself by %.1f dB\n",loud(out,14,20),same(own,out,8,12));
        CHECK(loud(out,14,20)<-62 && same(own,out,8,12)>14);
    }
    {   // Values that no sound has.
        auto clean=std::make_unique<VoiceClean>();
        std::array<float,kBlock> x;
        for(int i=0;i<60;++i){
            x.fill(i%3?std::numeric_limits<float>::quiet_NaN():std::numeric_limits<float>::infinity());
            clean->played(x);clean->played(x);clean->apply(x);
            for(const float v:x) CHECK(std::isfinite(v) && std::abs(v)<=1);
        }
    }
    {   // The whole radio: the game does not go out beside the voice. Where Windows does not give its sound, nothing is broken.
        auto mic=room(lr,.3f);
        for(size_t i=0;i<mic.size();++i) mic[i]+=own[i];
        int source=0;float by=0;
        const auto with=through(lr,mic,true,&source,&by);
        const auto none=through(lr,mic,false);
        std::printf("radio: speech %.1f, between %.1f (by the voices alone %.1f), source=%d, %.0f dB taken off\n",sent(with,8,12),sent(with,14,20),sent(none,14,20),source,by);
        CHECK(source==2 && by>8);
        CHECK(sent(with,8,12)>-26 && sent(with,14,20)<sent(with,8,12)-30 && sent(with,14,20)<sent(none,14,20)-15);
    }
    std::puts("voice clean: ok");
}
