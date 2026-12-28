#include "switch_feel.hpp"
#include <cstdio>
#include <vector>
#define CHECK(x) do{if(!(x)){std::printf("FAILED %d: %s\n",__LINE__,#x);return 1;}}while(0)
using namespace ac6;
int main(){
    using F=SwitchFeel;
    std::int64_t now=5'000'000'000;
    // One for each hand, the stronger one where two come together, gone with the next picture.
    F f;
    f.begin(now);f.give(0,F::push);f.give(1,F::notch);f.give(1,F::start);f.give(1,F::push);f.give(-1,F::start);f.give(2,F::start);
    CHECK(f.out[0].strength==F::push.strength && f.out[1].strength==F::start.strength && f.out[1].ms==F::start.ms);
    f.begin(now+=11'111'111);
    CHECK(!f.out[0].ms && !f.out[1].ms);
    // Clearly there, all of them weaker than the ring in the hand (.8), short as a click is, and none a buzz.
    for(auto t:{F::push,F::notch,F::start}) CHECK(t.strength<.8f && t.ms>=10 && t.ms<=50);
    CHECK(F::push.strength>=.5f && F::push.ms>=12 && F::push.ms<=30 && F::notch.strength<.5f*F::push.strength);
    {   // What is pressed is felt and heard once: a serial, the place, the time; a hand that is none does nothing.
        F k;
        struct At {float x,y,z;};
        k.begin(now+=11'111'111);k.press(0,At{-.4f,.5f,.3f});k.press(1,At{.2f,.4f,.4f},F::start);k.press(-1,At{9,9,9});k.press(2,At{9,9,9});
        CHECK(k.click[0].serial==1 && k.click[0].x==-.4f && k.click[0].at==now && !k.click[0].big);
        CHECK(k.click[1].serial==1 && k.click[1].z==.4f && k.click[1].big);
        CHECK(k.out[0].strength==F::push.strength && k.out[1].strength==F::start.strength);
        k.begin(now+=11'111'111);
        CHECK(!k.out[0].ms && !k.out[1].ms && k.click[0].serial==1);
        k.give(0,F::push);k.knob(1,.3f,At{});k.knob(1,.5f,At{0,.7f,0});
        // The lever of the seat makes no sound, a line of the knob a faint one.
        CHECK(k.click[0].serial==1 && k.click[1].serial==2 && k.click[1].faint && k.click[1].y==.7f && k.out[1].strength==F::notch.strength);
        k.press(0,At{0,.6f,.4f});
        CHECK(k.click[0].serial==2 && k.click[0].y==.6f);
    }
    CHECK(F::notch.strength<F::push.strength && F::push.strength<F::start.strength);
    {   // A button that comes up is no push: fainter, and neither the ticks nor the clicks that are counted know of it.
        F k;
        struct At {float x,y,z;};
        k.begin(now+=11'111'111);k.press(0,At{-.4f,.5f,.3f});
        k.begin(now+=11'111'111);k.comesUp(0,At{-.4f,.5f,.31f});k.comesUp(2,At{});k.comesUp(-1,At{});
        CHECK(k.click[0].serial==1 && !k.out[0].ms && k.undo[0].serial==1 && k.undo[0].z==.31f && k.undo[0].at==now && !k.undo[1].serial);
        CHECK(k.soft[0].ms && k.soft[0].strength<.5f*F::push.strength && !k.soft[1].ms);
        k.begin(now+=11'111'111);
        CHECK(!k.soft[0].ms);
        // The click of a fast push is louder than that of a slow one, 3 dB either way at the most; a hand of which nobody knows, as ever.
        k.press(1,At{});
        CHECK(k.click[1].loud==1);
        float before=0;
        for(float v:{.01f,.15f,.25f,.35f,.6f,.8f,3.f}){
            k.speed[1]=v;k.press(1,At{});
            CHECK(k.click[1].loud>=before && k.click[1].loud>.705f && k.click[1].loud<1.415f);
            before=k.click[1].loud;
        }
        CHECK(before>1.40f && std::abs(F::louder(.3464f)-1)<.01f);
    }
    // The knob. `turn` returns the ticks of a way from a to b in the time.
    struct Place {float x,y,z;};
    const auto turn=[&](F& k,float a,float b,float seconds,int hand=0){
        std::vector<std::int64_t> at;
        const int n=std::max(1,int(seconds*90));
        for(int i=0;i<=n;++i){
            k.begin(now+=11'111'111);
            k.knob(hand,a+(b-a)*float(i)/float(n),Place{});
            if(k.out[hand].ms) at.push_back(now);
            if(k.out[1-hand].ms) at.push_back(-1);
        }
        return at;
    };
    for(int hand:{0,1}){
        F k;
        CHECK(turn(k,.65f,1.f,2,hand).size()==4);           // .7 .8 .9 1
        CHECK(turn(k,1.f,0.f,4,hand).size()==10);
        CHECK(turn(k,0.f,0.f,1,hand).empty());              // against the stop
        k.begin(now+=11'111'111);k.knob(-1,0,Place{});
        CHECK(turn(k,.31f,.39f,1,hand).empty());            // no mark on the way
    }
    {   // Trembling on a mark: once.
        F k;
        CHECK(turn(k,.45f,.503f,.5f).size()==1);
        size_t more=0;
        for(int i=0;i<20;++i) more+=turn(k,i%2?.497f:.503f,i%2?.503f:.497f,.05f).size();
        CHECK(!more);
        CHECK(turn(k,.503f,.61f,.5f).size()==1 && turn(k,.61f,.49f,.5f).size()==1);      // .6 was the last one
    }
    {   // From end to end in 0.1 s: never closer than the gap.
        F k;
        const auto t=turn(k,0,1,.1f);
        CHECK(!t.empty() && t.size()<=2);
        const auto s=turn(k,1,0,.45f);
        for(size_t i=1;i<s.size();++i) CHECK(s[i]-s[i-1]>=F::gap);
        CHECK(s.size()>=4);
    }
    {   // Two lines 33 ms apart, then rest: both felt and heard, the second one as soon as the gap is over. Let go of before that: only one.
        for(bool stays:{true,false}){
            F k;
            const unsigned heard=k.click[0].serial;
            std::vector<std::int64_t> at;
            for(int i=0;i<30;++i){
                k.begin(now+=11'111'111);
                k.knob(stays || i<8?0:-1,i<3?.35f:i<6?.41f:.51f,Place{});
                if(k.out[0].ms) at.push_back(now);
            }
            CHECK(at.size()==(stays?2u:1u) && k.click[0].serial-heard==at.size());
            CHECK(!stays || (at[1]-at[0]>=F::gap && at[1]-at[0]<F::gap+11'111'112));
        }
    }
    {   // Volume that changes without a hand (the menu) is not felt, nor where the hand takes hold of it.
        F k;
        for(float v:{.2f,.5f,.9f}){k.begin(now+=11'111'111);k.knob(-1,v,Place{});CHECK(!k.out[0].ms && !k.out[1].ms);}
        k.begin(now+=11'111'111);k.knob(1,.3f,Place{});CHECK(!k.out[1].ms);
        // The clock was set back: the next mark is felt all the same.
        now-=3'000'000'000;
        k.begin(now);k.knob(1,.41f,Place{});CHECK(k.out[1].ms==F::notch.ms);
    }
    {   // What the cabin does by itself is heard and not felt, and it takes no click away from a hand.
        F k;
        k.begin(now+=11'111'111);k.press(0,Place{});k.relay(0,Place{});
        CHECK(k.out[0].ms==F::push.ms && !k.out[1].ms && k.click[0].serial==1 && !k.click[0].faint && k.click[1].serial==1 && k.click[1].faint);
        k.press(1,Place{});
        CHECK(k.click[1].serial==2 && !k.click[1].faint);
        k.relay(1,Place{});
        CHECK(k.click[0].serial==1 && k.click[1].serial==2);        // both hands work: they go first
        k.begin(now+=11'111'111);k.relay(1,Place{});
        CHECK(k.click[1].serial==3 && k.click[1].faint && !k.out[0].ms && !k.out[1].ms);
    }
    std::puts("PASS one tick a hand, knob by tenths, no trembling, no buzz");
    return 0;
}
