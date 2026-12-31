#pragma once
// What the loudspeaker plays does not go out with the own voice (BACKLOG 243; the user, 2026-12-31: "with VC on, my own voice and the sound of
// the game come in, too"). An open headset or a loudspeaker is heard by the microphone beside it: the voices of the friends, and the whole game.
//
//   the echo    The PC knows what it plays: the sound of its output, left and right, as Windows mixes it (VoiceDevice::rendered), or where that
//               is not to be had what the radio itself plays. A filter as long as the room answers (0.4 s) learns the way from there to the
//               microphone and takes it off: a Kalman filter in parts, in the frequency domain (Enzner and Vary; Kuech, Mabande and Enzner).
//               It learns while the pilot speaks, too, since it knows how sure it is of each part of the way
//   the rest    What is left of the echo, by what the filter is not sure of, and the steady noise of the room (fan, air; Gerkmann and Hendriks)
//               are turned down in each band of 50 Hz by how much of it they are
//
// Nothing that is played can get into the voice this way: in no band is more left than the microphone gave.
// VoiceEcho stands behind it for what it does not find. The band of the radio is all there is afterwards (8 kHz). 10 ms later than it came in.
// The one audio thread. Nothing is allocated; 0.7 MB, so not on a stack.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

namespace ac6 {
namespace fourier {
struct C { float r{},i{}; };
inline C operator+(C a,C b){return {a.r+b.r,a.i+b.i};}
inline C operator-(C a,C b){return {a.r-b.r,a.i-b.i};}
inline C operator*(C a,C b){return {a.r*b.r-a.i*b.i,a.r*b.i+a.i*b.r};}
inline C operator*(float s,C a){return {s*a.r,s*a.i};}
inline C with(C a){return {a.r,-a.i};}
inline float power(C a){return a.r*a.r+a.i*a.i;}
// `N` real values, N/2 of 2, 3, 4 and 5. Forward: N/2+1 bins. Back: divided by N.
template<size_t N> class Real {
    static constexpr size_t H=N/2;
    std::array<C,H> turn,twist;
    std::array<C,H> a,b;
    void step(const C* in,C* out,size_t n,size_t stride) const {
        if(n==1){out[0]=in[0];return;}
        const size_t p=n%4==0?4:n%2==0?2:n%3==0?3:5,m=n/p;
        for(size_t j=0;j<p;++j) step(in+j*stride,out+j*m,m,stride*p);
        for(size_t k=0;k<m;++k){
            C t[5];
            t[0]=out[k];
            for(size_t j=1;j<p;++j) t[j]=out[j*m+k]*turn[j*k*stride];
            if(p==4){
                const C s=t[0]+t[2],d=t[0]-t[2],u=t[1]+t[3],v=t[1]-t[3],w{v.i,-v.r};
                out[k]=s+u;out[m+k]=d+w;out[2*m+k]=s-u;out[3*m+k]=d-w;
            }else for(size_t q=0;q<p;++q){
                C s=t[0];
                for(size_t j=1;j<p;++j) s=s+t[j]*turn[(j*q%p)*(H/p)];
                out[q*m+k]=s;
            }
        }
    }
public:
    Real(){
        for(size_t k=0;k<H;++k){
            const double w=-6.283185307179586*double(k)/double(H);
            turn[k]={float(std::cos(w)),float(std::sin(w))};
            twist[k]={float(std::cos(w/2)),float(std::sin(w/2))};
        }
    }
    void forward(const float* x,C* X,size_t bins){
        for(size_t k=0;k<H;++k) a[k]={x[2*k],x[2*k+1]};
        step(a.data(),b.data(),H,1);
        for(size_t k=0;k<bins;++k){
            const C z=b[k%H],y=with(b[(H-k)%H]),e=.5f*(z+y),o=.5f*(z-y),t=(k<H?twist[k]:C{-1,0})*C{o.i,-o.r};
            X[k]=e+t;
        }
    }
    // Bins from `bins` on are nothing.
    void back(const C* X,float* x,size_t bins){
        const auto at=[&](size_t k){return k<bins?X[k]:C{};};
        for(size_t k=0;k<H;++k){
            const C z=at(k),y=with(at(H-k)),e=.5f*(z+y),o=.5f*(z-y)*with(twist[k]);
            a[k]=with(C{e.r-o.i,e.i+o.r});
        }
        step(a.data(),b.data(),H,1);
        for(size_t k=0;k<H;++k){x[2*k]=b[k].r/float(H);x[2*k+1]=-b[k].i/float(H);}
    }
};
} // namespace fourier

class VoiceClean {
public:
    static constexpr size_t kBlock=960,kWays=2,kParts=20;
    using C=fourier::C;
    VoiceClean(){
        for(size_t i=0;i<kWindow;++i) window[i]=float(std::sin(3.141592653589793*(double(i)+.5)/double(kWindow)));
        reset();
    }
    // What is played, left and right, as it comes: any number of values, in one go or in many.
    void played(std::span<const float> stereo){
        for(size_t i=0;i+1<stereo.size();i+=2){
            for(size_t w=0;w<kWays;++w){
                const float v=stereo[i+w];
                ring[w][written%kRing]=std::isfinite(v)?std::clamp(v,-1.f,1.f):0.f;
            }
            ++written;
        }
    }
    // The microphone, 20 ms. `taken`: how many blocks it has given since the last call, this one among them.
    void apply(std::span<float> mic,unsigned taken=1){
        if(mic.size()!=kBlock) return;
        for(unsigned n=std::clamp(taken,1u,8u);n;--n) follow();
        for(float& v:mic) v=std::isfinite(v)?std::clamp(v,-1.f,1.f):0.f;
        is={};
        cancel(mic);
        for(size_t half=0;half<2;++half) polish(mic.subspan(half*kHop,kHop),half);
    }
    void reset(){
        for(auto& w:way) for(auto& p:w) p.fill({});
        for(auto& w:doubt) for(auto& p:w) p.fill(kBegin);
        for(auto& w:given) for(auto& p:w) p.fill({});
        heard_.fill(1e-6f);rest.fill(0);before.fill(0);
        noise.fill(1e-6f);sure.fill(.5f);last.fill(0);
        micWas.fill(0);errorWas.fill(0);guessWas.fill(0);tail.fill(0);
        open=1;is={};
        ring[0].fill(0);ring[1].fill(0);
        written=used=kRing;
        lowest=kRing;watched=0;still=0;came=written;
        head=turn=0;
    }
    // For the log: in this block the microphone heard the PC and nobody spoke, and what it gave then and what is left of it (power).
    struct Took { bool heard{}; float before{},after{}; };
    Took took() const {return is;}
private:
    static constexpr size_t kFull=2*kBlock,kBand=kFull/6+1;     // 25 Hz apart, up to 8 kHz
    static constexpr size_t kWindow=960,kHop=480,kBins=kWindow/6+1;     // 50 Hz apart
    static constexpr size_t kRing=48000;
    static constexpr std::int64_t kAhead=480;       // so much more is there than is needed when a block of the microphone comes
    static constexpr float kBegin=.006f;            // how strong each part of the way can be, before anything is known
    static constexpr float kStays=.98f;              // of a way, from one block to the next: two clocks drift, a head turns
    static constexpr float kNear=.35f;              // how fast it is noticed that somebody speaks
    static constexpr size_t kTurns=4;               // parts that are cut to their own length, each block
    static constexpr float kDoubt=1,kBent=.05f;     // what is left of the echo: by the doubt, and by what a loudspeaker adds to it
    static constexpr float kSpeaks=2.5f;            // so much more than that and the noise: a voice
    static constexpr float kQuiet=.16f,kNone=.02f;  // no less is left of the noise, and of the echo
    using Band=std::array<C,kBand>;
    using Level=std::array<float,kBand>;
    fourier::Real<kFull> whole;
    fourier::Real<kWindow> brief;
    std::array<std::array<Band,kParts>,kWays> given,way;
    std::array<std::array<Level,kParts>,kWays> doubt;
    Level heard_,rest,before;                                     // of the block, and of the one before
    std::array<float,kBins> noise,sure,last;
    std::array<float,kWindow> window;
    std::array<float,kHop> micWas,errorWas,guessWas,tail;
    std::array<float,kBlock> error,guess;
    std::array<std::array<float,kRing>,kWays> ring;
    std::array<float,kFull> line;
    std::int64_t written{},used{},lowest{},came{};
    unsigned watched{},still{};
    size_t head{},turn{};
    std::array<float,kParts*kBlock> answer;
    float open=1;               // of what goes through, while somebody speaks
    Took is;

    void load(size_t w,std::int64_t end,Band& to){
        for(size_t i=0;i<kFull;++i){
            const std::int64_t at=end-std::int64_t(kFull)+std::int64_t(i);
            line[i]=at<written && at>=written-std::int64_t(kRing) && at>=0?ring[w][size_t(at)%kRing]:0.f;
        }
        whole.forward(line.data(),to.data(),kBand);
    }
    // One more block of what was played, beside the block of the microphone. The two clocks are never quite the same.
    void follow(){
        still=written==came?still+1:0;
        // Windows says nothing while nothing plays.
        if(still>5) while(written<used+std::int64_t(kBlock)+kAhead){for(auto& r:ring) r[size_t(written)%kRing]=0;++written;}
        came=written;
        used+=kBlock;
        head=(head+kParts-1)%kParts;
        for(size_t w=0;w<kWays;++w) load(w,used,given[w][head]);
        const std::int64_t over=written-used;
        lowest=std::min(lowest,over);
        if(over<0) shift(over-kAhead);
        else if(++watched>=50){
            if(lowest>kAhead+960 || lowest<kAhead/4) shift(lowest-kAhead);
            watched=0;lowest=kRing;
        }
    }
    // The sound of the PC is read `by` values further on from now on, and the way that was learned goes along.
    void shift(std::int64_t by){
        used+=by;
        watched=0;lowest=kRing;
        for(size_t w=0;w<kWays;++w){
            for(size_t p=0;p<kParts;++p) load(w,used-std::int64_t(p*kBlock),given[w][(head+p)%kParts]);
            for(size_t p=0;p<kParts;++p){
                whole.back(way[w][p].data(),line.data(),kBand);
                std::copy_n(line.begin(),kBlock,answer.begin()+p*kBlock);
            }
            for(size_t p=0;p<kParts;++p){
                line.fill(0);
                for(size_t i=0;i<kBlock;++i){
                    const std::int64_t from=std::int64_t(p*kBlock+i)-by;
                    if(from>=0 && from<std::int64_t(answer.size())) line[i]=answer[size_t(from)];
                }
                whole.forward(line.data(),way[w][p].data(),kBand);
                for(auto& v:doubt[w][p]) v=std::max(v,kBegin*.1f);
            }
        }
    }
    void cancel(std::span<const float> mic){
        Band sum{};
        before=rest;rest.fill(0);
        for(size_t w=0;w<kWays;++w) for(size_t p=0;p<kParts;++p){
            const auto& X=given[w][(head+p)%kParts];
            const auto& W=way[w][p];
            const auto& P=doubt[w][p];
            for(size_t k=0;k<kBand;++k){sum[k]=sum[k]+W[k]*X[k];rest[k]+=P[k]*fourier::power(X[k]);}
        }
        whole.back(sum.data(),line.data(),kBand);
        for(size_t i=0;i<kBlock;++i){guess[i]=line[kBlock+i];error[i]=mic[i]-guess[i];}
        std::fill_n(line.begin(),kBlock,0.f);
        std::copy(error.begin(),error.end(),line.begin()+kBlock);
        whole.forward(line.data(),sum.data(),kBand);
        Level against;
        for(size_t k=0;k<kBand;++k){
            heard_[k]+=(fourier::power(sum[k])-heard_[k])*kNear+1e-14f;
            against[k]=1/(.5f*rest[k]+heard_[k]+1e-7f);
        }
        for(size_t w=0;w<kWays;++w) for(size_t p=0;p<kParts;++p){
            const auto& X=given[w][(head+p)%kParts];
            auto& W=way[w][p];
            auto& P=doubt[w][p];
            for(size_t k=0;k<kBand;++k){
                const float g=P[k]*against[k];
                W[k]=W[k]+g*(fourier::with(X[k])*sum[k]);
                P[k]=kStays*(1-.5f*g*fourier::power(X[k]))*P[k]+(1-kStays)*fourier::power(W[k])+1e-10f;
            }
        }
        // Each part answers for its own 20 ms alone. By turns, that is enough.
        for(size_t n=0;n<kTurns;++n){
            auto& W=way[turn%kWays][turn/kWays];
            whole.back(W.data(),line.data(),kBand);
            std::fill(line.begin()+kBlock,line.end(),0.f);
            whole.forward(line.data(),W.data(),kBand);
            turn=(turn+1)%(kWays*kParts);
        }
    }
    void polish(std::span<float> mic,size_t half){
        std::array<float,kWindow> x;
        std::array<C,kBins> D,E,Y;
        const auto take=[&](std::array<float,kHop>& past,const float* now,std::array<C,kBins>& to){
            for(size_t i=0;i<kHop;++i){x[i]=past[i]*window[i];x[kHop+i]=now[i]*window[kHop+i];past[i]=now[i];}
            brief.forward(x.data(),to.data(),kBins);
        };
        take(micWas,mic.data(),D);
        take(errorWas,error.data()+half*kHop,E);
        take(guessWas,guess.data()+half*kHop,Y);
        std::array<float,kBins> echo,here;
        float voice=0,other=0,heard=0,air=0,gave=0,after=0;
        for(size_t k=0;k<kBins;++k){
            here[k]=std::min(fourier::power(E[k]),fourier::power(D[k]));       // never more than the microphone gave
            float r=0;
            for(size_t j=k?2*k-1:0;j<=std::min(2*k+1,kBand-1);++j) r=std::max(r,half?rest[j]:std::max(rest[j],before[j]));
            echo[k]=kDoubt*.25f*r+kBent*fourier::power(Y[k]);
            // The noise of the room, where nothing is played over it.
            const float snr=here[k]/(noise[k]+1e-12f),speech=1/(1+32.6f*std::exp(-std::min(snr,60.f)*.96935f));
            sure[k]=.9f*sure[k]+.1f*speech;
            const float spoken=sure[k]>.99f?std::min(speech,.99f):speech;
            if(echo[k]<noise[k]) noise[k]=std::max(.8f*noise[k]+.2f*(spoken*noise[k]+(1-spoken)*here[k]),1e-14f);
            if(k>=6 && k<=80){voice+=here[k];other+=1.5f*echo[k]+noise[k];heard+=echo[k];air+=noise[k];}
        }
        // Nobody speaks in it: what goes through between the bands is turned down as well.
        const float pass=voice>kSpeaks*other?1.f:voice>1.2f*other?std::sqrt(voice/(kSpeaks*other)):.25f;
        open+=(pass-open)*(pass>open?.7f:.12f);
        for(size_t k=0;k<kBins;++k){
            const float bad=echo[k]+noise[k]+1e-12f,post=here[k]/bad;
            const float prior=std::max(.94f*last[k]/bad+.06f*std::max(post-1,0.f),1e-4f);
            const float floor=(kQuiet*noise[k]+kNone*echo[k])/bad;
            const float g=std::max(prior/(1+prior),floor);
            const float e=fourier::power(E[k]);
            last[k]=g*g*here[k];
            gave+=fourier::power(D[k]);after+=last[k]*open*open;
            E[k]=(g*open*(e>here[k]?std::sqrt(here[k]/e):1.f))*E[k];
        }
        if(heard>4*air && voice<kSpeaks*other){is.heard=true;is.before+=gave;is.after+=after;}
        brief.back(E.data(),x.data(),kBins);
        for(size_t i=0;i<kHop;++i){
            mic[i]=std::clamp(tail[i]+x[i]*window[i],-1.f,1.f);
            tail[i]=x[kHop+i]*window[kHop+i];
        }
    }
};
} // namespace ac6
