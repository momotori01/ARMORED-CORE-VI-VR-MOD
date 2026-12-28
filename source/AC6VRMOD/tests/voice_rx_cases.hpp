#pragma once
#include "../src/voice_rx.hpp"

inline bool voiceRxCases(){
    ac6::VoiceRx rx;
    std::array<float,960> samples{};
    std::array<float,1920> out{};
    auto send=[&](unsigned slot,uint32_t seq,float sample){
        samples.fill(sample);
        return rx.push(slot,seq,samples);
    };
    auto render=[&](float pan=-1.f,float volume=1.f,bool on=true){
        rx.render(out,pan,volume,on);
    };
    auto silent=[&]{return std::all_of(out.begin(),out.end(),[](float v){return v==0;});};
    auto last=[&](float l,float r){
        return std::abs(out[1918]-l)<1e-6f && std::abs(out[1919]-r)<1e-6f;
    };
    // Reordered pair over sequence wrap. Reject duplicates before and after playback.
    if(!send(0,0,.2f) || !send(0,UINT32_MAX,.1f) || send(0,0,.4f)) return false;
    render();
    if(!last(.1f,0) || send(0,UINT32_MAX,.1f)) return false;
    render();
    if(!last(.2f,0) || !send(0,2,.3f)) return false;
    render();
    if(!last(0,0) || out[0]<=0 || out[192]!=0 || send(0,1,.2f)) return false;
    render(1);
    if(!last(0,.3f) || out[1]>.01f) return false;
    rx.reset();
    if(!send(0,5,.2f)) return false;
    render();
    if(!silent() || !send(0,4,.1f)) return false;
    render();
    if(!last(.1f,0)) return false;
    rx.reset();
    if(!send(1,50,.1f)) return false;
    render();
    if(!silent() || !send(1,51,.2f)) return false;
    render();
    if(!last(.1f,0)) return false;
    render(-1,1,false);
    if(!silent() || send(1,52,.25f)) return false;
    render();
    if(!silent()) return false;
    // Three independent streams, then a single pilot leaves and rejoins.
    for(unsigned i=0;i<3;++i)
        if(!send(i,5,.1f) || !send(i,6,.1f)) return false;
    render(0);
    if(!last(.3f*std::sqrt(.5f),.3f*std::sqrt(.5f))) return false;
    rx.disconnect(1);
    render(-1,.5f);
    if(!last(.1f,0) || !send(1,0,.1f)) return false;
    rx.reset();
    if(!send(0,1,.1f) || !send(0,2,.1f) || !send(0,8,.4f) || !send(0,9,.5f)) return false;
    render();
    if(!last(.4f,0)) return false;
    render(-1,0);
    if(!silent()) return false;
    rx.reset();
    if(send(3,1,.1f) || send(1,2,NAN) || send(0,1,INFINITY) ||
       rx.push(1,2,std::span(samples).first(959))) return false;
    for(unsigned i=0;i<3;++i)
        if(!send(i,1,1e30f) || !send(i,2,-1e30f)) return false;
    for(int sign:{1,-1}){
        render(-9,20);
        if(sign*out[1918]<=.5f || out[1919]!=0 ||
           !std::all_of(out.begin(),out.end(),[](float v){return std::abs(v)<.95f;})) return false;
    }
    render(NAN);
    if(!silent()) return false;
    out.fill(1);
    rx.render(std::span(out).first(1919),-1,1,true);
    return out.front()==0 && out[1918]==0 && out.back()==1;
}
