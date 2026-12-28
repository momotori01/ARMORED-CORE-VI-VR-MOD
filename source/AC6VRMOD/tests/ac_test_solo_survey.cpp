// Header-only schedule tests. No loader, game or rendering calls.
#include "ac_test_draw_cadence.hpp"
#include <limits>
#include <vector>
using namespace std::chrono;
using namespace ac6::actest;
static SoloSurvey oneMatch(){
    SoloSurvey s;
    s.record(84,1,2.172177f,true);
    s.record(90,1,2.172174f,true);
    s.record(159,2,2.163939f,false);
    s.record(160,2,2.167116f,false);
    s.record(161,2,2.164010f,true);
    return s;
}
int main(){
    if(soloWait(true,1,19,19,200,1200)!=1 || soloWait(true,1,19,20,200,1200)!=2)return 1;
    for(unsigned s=0;s<14;++s)
        if(s!=1 && soloWait(true,s,19,19,200,1200))return 2;
    if(soloWait(false,1,19,19,200,1200) || soloWait(true,1,19,21,200,1200) ||
       soloWait(true,1,19,18,200,1200) || soloWait(true,1,19,19,981,1200) ||
       soloWait(true,1,19,19,149,1200) || soloWait(true,1,19,19,1201,1200))return 3;
    const SoloSurvey::Point origin{};
    auto due=origin+500ms;
    auto s=oneMatch();
    if(s.offer(0,161,origin+250ms,due) || s.offer(1,162,origin+250ms,due) ||
       s.offer(1,161,origin+220ms,due) || s.offer(1,161,origin+301ms,due) ||
       !s.offer(1,161,origin+250ms,due) || s.offer(1,161,origin+260ms,due))return 4;
    s.record(162,2,2.169089f,true);
    if(s.offer(2,162,origin+250ms,due))return 5;
    for(float h:{1.164682f,2.5192f,std::numeric_limits<float>::quiet_NaN()}){
        auto bad=oneMatch();
        bad.record(162,2,h,false);
        if(bad.offer(1,162,origin+250ms,due))return 6;
    }
    auto gap=oneMatch();
    gap.record(163,2,2.1601f,false);
    if(gap.offer(1,163,origin+250ms,due))return 7;
    auto foreign=oneMatch();
    foreign.record(162,3,2.172f,false);
    if(foreign.offer(1,162,origin+250ms,due))return 8;
    for(unsigned step:{8u,17u,22u,33u,44u,67u}){
        std::vector<unsigned> regular,baseline;
        for(bool enabled:{false,true}){
            auto state=oneMatch();
            auto next=origin;
            unsigned sample=161,extra=0;
            bool sampled=false;
            for(unsigned ms=0;ms<=5000;ms+=step){
                auto now=origin+milliseconds(ms);
                if(sampled)state.record(++sample,2,2.162f,false);
                unsigned wait=ms<1200?1:(ms>=1600 && ms<2800?2:0);
                if(now>=next){
                    (enabled?regular:baseline).push_back(ms);
                    next=now+surveyPeriod;
                    sampled=true;
                }else if(!sampled && enabled && state.offer(wait,sample,now,next)){
                    ++extra;sampled=true;
                }else sampled=false;
            }
            if(extra!=(enabled?2u:0u))return 9;
        }
        if(regular!=baseline)return 10;
    }
    return 0;
}
