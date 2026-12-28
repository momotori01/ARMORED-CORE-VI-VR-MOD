#pragma once
// The radio out of the two speakers of the panel (src/voice_place.hpp, BACKLOG 212).
#include "voice_link.hpp"
#include "voice_loudness.hpp"
#include <cstdio>
#include <random>
#include <vector>

// Something like speech: a hum that wanders and hisses between, louder and softer.
inline std::vector<float> placeSpeech(size_t n){
    std::mt19937 dice(212);
    std::normal_distribution<float> any(0,1);
    std::vector<float> x(n);
    float low=0,phase=0;
    for(size_t i=0;i<n;++i){
        const float t=float(i)/48000,hz=130+25*std::sin(t*7);
        phase+=6.2831853f*hz/48000;
        float v=0;
        for(int k=1;k<20;++k) v+=std::sin(phase*float(k))/float(k)*(k*hz<900?1.f:.5f);
        low+=.3f*(any(dice)-low);
        x[i]=(std::fmod(t,.5f)<.38f?.05f*v:.03f*low);
    }
    return x;
}
struct PlaceEars {double left{},right{};double all() const {return left+right;}};
// What both ears get of it, by power, after the first tenth of a second.
inline PlaceEars placeHear(const std::vector<float>& mono,const ac6::VoicePlace& place,float pan=0){
    ac6::VoiceSpeakers out;
    PlaceEars e;
    for(size_t at=0;at+960<=mono.size();at+=960){
        std::vector<float> b(1920);
        for(size_t i=0;i<960;++i) if(place.on) b[2*i]=b[2*i+1]=mono[at+i]*std::sqrt(.5f);
            else{b[2*i]=mono[at+i]*std::sqrt(.5f*(1-pan));b[2*i+1]=mono[at+i]*std::sqrt(.5f*(1+pan));}
        out.apply(b,place);
        if(at>=4800) for(size_t i=0;i<960;++i){e.left+=double(b[2*i])*b[2*i];e.right+=double(b[2*i+1])*b[2*i+1];}
    }
    return e;
}
#define PLACE(x) do{if(!(x)){std::printf("voice place line %d: %s\n",__LINE__,#x);return false;}}while(0)
inline bool voicePlaceCases(){
    using namespace ac6;
    const auto speech=placeSpeech(48000*4);
    const auto db=[](double a,double b){return 10*std::log10(a/b);};
    // Straight ahead a voice is no quieter than up to 42w, when it came out of the left speaker alone (-.45), and as loud in both ears.
    const auto was=placeHear(speech,{},-.45f),ahead=placeHear(speech,VoicePlace::seated());
    std::printf("the radio straight ahead: %+.2f dB to 42w, left to right %+.2f dB\n",db(ahead.all(),was.all()),db(ahead.left,ahead.right));
    PLACE(db(ahead.all(),was.all())>=0 && db(ahead.all(),was.all())<2 && std::abs(db(ahead.left,ahead.right))<.05);
    // The head turns: the speakers stay. Louder and earlier at the ear that is on their side, and about as loud in all.
    for(int turn=-90;turn<=90;turn+=15){
        const float a=float(turn)*3.14159265f/180;          // to the right
        const auto p=VoicePlace::of(eyePoint,{std::cos(a),0,-std::sin(a)},{std::sin(a),0,std::cos(a)});
        PLACE(p);
        const auto e=placeHear(speech,*p);
        const double side=db(e.left,e.right);
        if(turn%45==0) std::printf("  the head %+3d degrees to the right: left to right %+.1f dB, in all %+.2f dB\n",turn,side,db(e.all(),ahead.all()));
        PLACE(turn>=30?side>1.5:turn<=-30?side<-1.5:std::abs(side)<3);
        PLACE(db(e.all(),ahead.all())>-1 && db(e.all(),ahead.all())<3);
        // One click: which ear hears it first.
        VoiceSpeakers one;
        std::vector<float> b(1920);
        b[0]=b[1]=1;
        one.apply(b,*p);
        int first[2]{-1,-1};
        for(int i=0;i<960;++i) for(int s=0;s<2;++s) if(first[s]<0 && std::abs(b[size_t(2*i+s)])>.02f) first[s]=i;
        PLACE(first[0]>=0 && first[1]>=0 && (turn>=30?first[1]-first[0]>8:turn<=-30?first[0]-first[1]>8:true) && std::abs(first[0]-first[1])<40);
    }
    // The two speakers do not put each other out: no tone of a voice is lost, wherever the head looks.
    {double least=9,most=-9,home=9;
     for(int turn=-90;turn<=90;turn+=15) for(const float hz:{200.f,400.f,800.f,1000.f,1300.f,1700.f,2000.f,2500.f,3200.f,4000.f,5000.f,7000.f}){
         const float a=float(turn)*3.14159265f/180;
         std::vector<float> tone(14400);
         for(size_t i=0;i<tone.size();++i) tone[i]=.2f*float(std::sin(6.283185307*hz*double(i)/48000));
         const double d=db(placeHear(tone,*VoicePlace::of(eyePoint,{std::cos(a),0,-std::sin(a)},{std::sin(a),0,std::cos(a)})).all(),placeHear(tone,{}).all());
         least=std::min(least,d);most=std::max(most,d);if(!turn) home=std::min(home,d);
     }
     std::printf("  tones of 200 to 7000 Hz against the middle of the head: %+.1f to %+.1f dB, straight ahead at the least %+.1f dB\n",least,most,home);
     PLACE(home>-2.5 && least>-3.5 && most<7);}
    // Nearer is louder, up to a limit, and nothing that is not a number comes out of it, wherever the head is said to be.
    {auto near_=VoicePlace::seated();for(auto& s:near_.from) s.away=.3f;
     PLACE(std::abs(db(placeHear(speech,near_).all(),ahead.all())-20*std::log10(1.6))<.3);
     auto odd=VoicePlace::seated();odd.from[0]={NAN,INFINITY};odd.from[1]={9,-3};
     PLACE(std::isfinite(placeHear(speech,odd).all()) && !VoicePlace::of({},{},{}) && !VoicePlace::of({NAN,0,0},{1,0,0},{0,0,1}));}
    // Without a place, the garage, not a bit of it changes; and from the one to the other there is no jump.
    {VoiceSpeakers out;std::vector<float> b(1920),c;float last=0,most=0;
     for(size_t i=0;i<1920;++i) b[i]=speech[i/2+9600]*(i&1?.4f:.7f);
     c=b;out.apply(b,{});PLACE(b==c);
     double phase=0;
     for(int n=0;n<200;++n){
         for(size_t i=0;i<960;++i){phase+=6.283185307*200/48000;b[2*i]=b[2*i+1]=float(.3*std::sin(phase));}
         auto p=VoicePlace::seated();
         const float a=1.4f*std::sin(float(n)*.12f);
         p=*VoicePlace::of(eyePoint,{std::cos(a),0,-std::sin(a)},{std::sin(a),0,std::cos(a)});
         out.apply(b,n/25%2?p:VoicePlace{});
         for(size_t i=0;i<960;++i){if(n) most=std::max(most,std::abs(b[2*i]-last));last=b[2*i];}
     }
     std::printf("  a tone of .3 while the head turns and the cabin comes and goes: steps of %.4f at the most\n",most);
     PLACE(most<.3f*1.8f*6.2831853f*200/48000+.004f);}
    return true;
}
#undef PLACE
