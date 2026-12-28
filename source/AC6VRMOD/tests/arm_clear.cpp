// CPU only: how far from the eye the own arms are left out while the torso turns under a steadied seat.
#include "arm_clear.hpp"
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <string>
using namespace ac6::armclear;
#define REQUIRE(x) do {if(!(x)) throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)

int main() try {
    REQUIRE(distance(0)==0 && distance(9.9f)==0 && distance(kFrom)==0);   // the ordinary seat: nothing is left out
    REQUIRE(distance(kTo)==kMost && distance(179)==kMost && distance(20.f)>1.8f && distance(20.f)<2.f);
    REQUIRE(distance(std::numeric_limits<float>::quiet_NaN())==0 && distance(std::numeric_limits<float>::infinity())==0 && distance(-40)==0);
    float last=0;
    for(float d=0;d<60;d+=.25f){
        const float now=distance(d);
        REQUIRE(now>=last && (now==0 || now>=kLeast) && now-last<.31f);   // never back, and no step of more than its beginning
        if(now>0) REQUIRE(now-kBand>0);
        last=now;
    }
    // The covers over the roots of the arms are there without it, and gone before the shoulder behind them is.
    REQUIRE(sockets(0)==1 && sockets(kLeast)==1 && sockets(1)>.49f && sockets(1)<.51f && sockets(1.4f)==0 && sockets(kMost)==0);
    // Not the head, the core or the legs; the arms, the weapons and the booster.
    for(unsigned s:{0u,1u,3u}) REQUIRE(!(kSlots>>s&1));
    for(unsigned s:{2u,4u,7u,21u,31u}) REQUIRE(kSlots>>s&1);
    // Whole motions, 90 frames a second: a turn of 100 degrees and back.
    constexpr int64_t frame=11'111'111;
    const auto turned=[](int i){return i<0||i>=90?0.f:100*std::sin(3.14159265f*float(i)/90);};
    const auto play=[&](Clear& c,int64_t& t,Cause during,auto wanted,float& most,float& jump){
        float was=0;most=jump=0;
        for(int i=0;i<120;++i){
            t+=frame;
            const float now=c.apply(t,turned(i),i<60?during:Cause::keep,wanted(i));   // the motion is over before the seat is back
            most=std::max(most,now);
            if(turned(i)>kTo && turned(i-1)>kTo) jump=std::max(jump,std::abs(now-was));   // distance() stands still there: what moves is the easing
            was=now;
        }
        REQUIRE(was==0);
    };
    Clear c;
    int64_t t=1000*frame;
    float most,jump;
    const auto on=[](int){return true;};
    play(c,t,Cause::blow,on,most,jump);
    REQUIRE(most==kMost && jump==0);                         // the first frame on, no easing on top of the turn itself
    {
        Clear d;int64_t u=5;                                 // the same as the distance alone
        for(int i=0;i<120;++i) REQUIRE(d.apply(u+=frame,turned(i),i<60?Cause::blow:Cause::keep,true)==distance(turned(i)));
    }
    play(c,t,Cause::other,on,most,jump);
    REQUIRE(most==0);                                        // a stance: all of the arm stays, also on the way back
    play(c,t,Cause::keep,on,most,jump);
    REQUIRE(most==0);                                        // and what comes after it, until the next blow
    play(c,t,Cause::blow,[](int){return false;},most,jump);
    REQUIRE(most==0);                                        // the setting
    play(c,t,Cause::blow,[](int i){return i>=40;},most,jump);
    REQUIRE(most==kMost && jump>.2f && jump<=kMost*.0111112f/kEase+1.e-4f); // chosen in the middle of a blow: there after 0.12 s, not in one frame
    play(c,t,Cause::blow,[](int i){return i<40;},most,jump);
    REQUIRE(most==kMost && jump>.2f && jump<kLeast+kMost*.0111112f/kEase); // the last step on the way out may be larger by kLeast: nothing of the arms is as near as that
    {
        Clear d;int64_t u=5;
        for(int i=0;i<45;++i) d.apply(u+=frame,turned(i),Cause::blow,true);
        const float before=d.apply(u,turned(44),Cause::blow,false);
        REQUIRE(before==kMost);                              // asked twice in one frame: the same answer
        int n=0;
        while(d.apply(u+=frame,90,Cause::blow,false)>0) REQUIRE(++n<20);
        REQUIRE(n>=8 && n<=12);
        for(int i=0;i<12;++i) d.apply(u+=frame,90,Cause::blow,true);
        REQUIRE(d.apply(u+=frame,90,Cause::other,true)<kMost && d.apply(u+=frame,90,Cause::other,true)>0); // out of a blade straight into a stance
        for(int i=0;i<12;++i) d.apply(u+=frame,90,Cause::keep,true);
        REQUIRE(d.apply(u+=frame,90,Cause::keep,true)==0);
    }
    std::puts("arm_clear ok");
    return 0;
} catch(const std::exception& e){
    std::fprintf(stderr,"arm_clear FAILED: %s\n",e.what());
    return 1;
}
