#pragma once
#include "../src/ac_test_strafe.hpp"
#include "../src/ac_test_strafe_qpc.hpp"
#include <cassert>
#include <initializer_list>

inline void strafeQpcCases(){
    using namespace ac6::actest;
    {
        StrafeStale trace;
        trace.stop(12,13,14);
        assert(!trace.closed);
        trace.update(9648,0);
        trace.stop(12,13,14);
        assert(!trace.closed);
        trace.update(9649,100);
        trace.stop(99,120,125);
        trace.stop(115,110,125);
        trace.stop(115,120,119);
        assert(!trace.closed);
        trace.stop(215,220,225);
        trace.update(9650,300);
        trace.stop(305,310,315);
        assert(trace.frame==9649 && trace.updated==100 && trace.begin==215 &&
               trace.checked==220 && trace.closed==225);
        for(unsigned delay:{100u,101u,125u}){
            Strafe trial;
            trial.update(100000,0,9454,8070,true,true,0,0);
            trial.update(104953,4953,9649,8070,true,true,0,0);
            assert(!trial.read(104953+delay,true));
            assert(trial.closed==(delay>100) && !trial.consumed);
        }
    }
    constexpr uint64_t base=100000, origin=1234567890123ULL;
    constexpr unsigned from[]{5000,5600,6800,7400},until[]{5140,5950,6940,7750};
    // Keep a completely uninstrumented trial alongside the measured one.
    for(unsigned period:{1u,8u,11u,16u,25u,33u,50u,66u}){
        Strafe baseline,trial;
        StrafeQpc timing;
        unsigned clockReads=0,nonzero=0,lines=0;
        for(unsigned t=0;t<8100;t+=period){
            const float x=t>=5500 && t<7200?5.f:0.f;
            for(auto* s:{&trial,&baseline})
                s->update(base+t,t,1+t/period,8070,true,t<5000,x,x);
            const int direction=trial.read(base+t,true);
            if(!trial.closed)timing.observe(trial.consumed,direction,[&](){
                ++clockReads;
                return origin+10000ULL*t;
            });
            if(direction)++nonzero;
            assert(direction==baseline.read(base+t,true));
            assert(trial.closed==baseline.closed && trial.consumed==baseline.consumed);
        }
        assert(trial.closed && trial.consumed==15 && clockReads==nonzero+4);
        auto stamp=[&](unsigned ms){return origin+10000ULL*((ms+period-1)/period)*period;};
        auto report=[&](unsigned phase,int direction,uint64_t begin,uint64_t end,uint64_t neutral){
            const auto i=lines++;
            assert(i<4 && phase==i+1 && direction==(i<2?-1:1));
            assert(begin==stamp(from[i]) && neutral==stamp(until[i]));
            assert(end+10000ULL*period==neutral && begin<=end);
        };
        timing.finish(report);
        timing.finish(report);
        assert(lines==4);
    }
    // One observed synthetic response, then denial at each of the four phases.
    for(unsigned i=0;i<4;++i){
        Strafe s;
        StrafeQpc timing;
        for(unsigned t=0;t<=from[i]+25;t+=25){
            const float x=t>=5500 && t<7200?5.f:0.f;
            s.update(base+t,t,1+t/25,8070,true,t<5000,x,x);
            const int direction=s.read(base+t,t<=from[i]);
            if(!s.closed)timing.observe(s.consumed,direction,[&](){return origin+t;});
            else assert(!direction && t==from[i]+25);
        }
        assert(s.closed && !s.read(base+from[i]+50,true));
        unsigned lines=0;
        timing.finish([&](unsigned phase,int,uint64_t begin,uint64_t end,uint64_t neutral){
            assert(++lines==phase && phase<=i+1);
            if(phase==i+1)assert(begin==origin+from[i] && begin==end && !neutral);
            else assert(neutral>end);
        });
        assert(lines==i+1);
    }
    {
        StrafeQpc none;
        auto unused=[]()->uint64_t{assert(false);return 0;};
        none.observe(0,0,unused);
        none.observe(1,0,unused);
        none.finish([](auto...){assert(false);});
        none.observe(1,-1,unused);
    }
    {
        StrafeQpc missed;
        missed.observe(1,-1,[]{return 1;});
        missed.observe(3,-1,[]{return 2;}); // no zero response between phases
        missed.observe(3,0,[]{return 3;});
        unsigned lines=0;
        missed.finish([&](unsigned phase,int direction,uint64_t begin,uint64_t end,uint64_t neutral){
            assert(++lines==phase && direction==-1 && begin==phase && end==phase);
            assert(neutral==(phase==1?0u:3u));
        });
        assert(lines==2);
    }
    for(int fault=0;fault<4;++fault){
        StrafeQpc bad;
        bad.observe(1,-1,[]{return 100;});
        bad.observe(1,fault==2?1:0,[&](){return fault==0?0:fault==1?99:101;});
        if(fault==3)bad.observe(1,-1,[]{return 102;});
        bad.finish([](auto...){assert(false);});
    }
}
