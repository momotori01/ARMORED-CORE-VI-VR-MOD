#include "../src/ac_test_strafe.hpp"
#include "ac_test_strafe_qpc.hpp"
#include "../src/ac_test_idle.hpp"
#include <cassert>
#include <initializer_list>
#include <cstdio>
#include <limits>
#include <string_view>
using ac6::actest::Strafe;

int main(int argc,char** argv){
    if(argc==1){
        strafeQpcCases();
        using ac6::actest::idleDenial;
        auto matches=[](const char* code,std::string_view expected){return code && code==expected;};
        assert(matches(idleDenial(3000,0,0),"idle-unavailable"));
        assert(matches(idleDenial(3000,1001,0),"recent-input"));
        assert(!idleDenial(3000,1000,0) && !idleDenial(3000,1000,1000));
        assert(matches(idleDenial(3000,1000,999),"input-changed"));
        assert(matches(idleDenial(3000,3001,0),"idle-clock"));
        assert(matches(idleDenial(0x80000001u,1,0),"idle-clock"));
        assert(!idleDenial(0x7d0u,0xfffffff0u,0xfffffff0u));
        assert(matches(idleDenial(0x100u,0xfffffff0u,0),"recent-input"));
        for(unsigned stamp:{1u,0x80000000u,0xfffffff0u}){
            for(unsigned age=0;age<65536;++age){
                const auto now=stamp+age;
                assert(!idleDenial(now,stamp,0)==(age>=2000));
                assert(!idleDenial(now,stamp,stamp)==(age>=2000));
                assert(idleDenial(now,stamp,stamp+1));
            }
        }
        // A valid seat at 3328 ms cannot override a denial. Test both
        // possible call sites; no later update or poll reopens the trial.
        for(bool inPoll:{false,true}){
            Strafe s;
            constexpr unsigned t=100000,stamp=t-4000;
            assert(!idleDenial(t,stamp,0));
            s.update(t,0,9336,8070,true,false,0,0);
            const char* reason=idleDenial(t+3328,t+3000,stamp);
            assert(matches(reason,"recent-input"));
            if(inPoll)assert(!s.read(t+3328,!reason));
            s.update(t+3328,3328,9419,8070,!reason,true,0,0);
            assert(s.closed && !s.consumed);
            for(unsigned u=3350;u<8100;u+=25){
                s.update(t+u,u,9420+u/25,8070,true,true,0,0);
                assert(!s.read(t+u,true) && s.closed && !s.consumed);
            }
        }
    }
    constexpr uint64_t base=100000;
    {
        ac6::actest::StrafeSeat gate;
        assert(gate.accept(4500,9826,0,false));
        assert(gate.accept(4765,9831,0,false));
        assert(gate.accept(4828,9832,9831,true));
        assert(gate.accept(5000,9835,9834,true));
        assert(!gate.accept(5020,9836,0,false));
        assert(!gate.accept(5020,9836,9834,true));
        assert(!gate.accept(5020,9836,9835,false));
        ac6::actest::StrafeSeat late;
        assert(!late.accept(5000,9835,0,false));
        assert(!late.accept(5000,9835,9834,true));
    }
    {
        Strafe t;
        t.update(base+3000,3000,20,8070,true,true,0,0);
        assert(t.warm==1 && !t.read(base+3150,true));
        t.update(base+3175,3175,21,8070,true,true,0,0);
        assert(!t.closed && t.warm==1);
        t.update(base+3325,3325,23,8070,true,true,0,0);
        assert(t.closed); // discontinuous frame
        Strafe stale;
        stale.update(base+3950,3950,31,8070,true,true,0,0);
        assert(!stale.read(base+4051,true) && stale.closed);
    }
    for(unsigned ms:{16u,25u,50u,66u}){
        Strafe mode;
        unsigned frame=2000,left=0,right=0;
        for(unsigned elapsed=0;elapsed<9500;elapsed+=ms){
            const float x=elapsed>=5500 && elapsed<7200?5.f:0.f;
            mode.update(base+elapsed,elapsed,++frame,8070,true,elapsed<5000,x,x);
            int result=mode.read(base+elapsed,true);
            const int wanted=(elapsed>=5000 && elapsed<5140)||(elapsed>=5600 && elapsed<5950)?-1:
                             (elapsed>=6800 && elapsed<6940)||(elapsed>=7400 && elapsed<7750)?1:0;
            assert(result==wanted);
            if(result<0)++left;
            if(result>0)++right;
        }
        assert(mode.closed && mode.consumed==15 && left && right);
    }
    // No Present is counted while the display probe is pending. DirectInput
    // may keep polling, but must remain neutral until 32 valid Presents.
    for(unsigned ready:{2625u,3400u,3500u}){
        Strafe trial;
        for(unsigned t=0;t<=5000;t+=25){
            if(t<2500 || t>=ready)
                trial.update(base+t,t,100+t/25,8070,t<3500 || ready<3500,true,0,0);
            assert(trial.read(base+t,true)==(t==5000 && ready<3500?-1:0));
        }
        assert(trial.closed==(ready==3500));
        assert(trial.warm==(ready==3500?0:(5000-ready)/25));
    }
    Strafe lost;
    lost.update(base,0,1,8070,true,true,0,0);
    assert(lost.read(base+2750,false)==0 && lost.closed);
    Strafe warm;
    for(unsigned n=0;n<=200;++n){
        warm.update(base+n*25,n*25,100+n,8070,true,true,0,0);
        assert(warm.read(base+n*25,true)==(n==200?-1:0));
    }
    for(int fault=0;fault<12;++fault){
        auto trial=warm;
        if(fault<2)assert(!trial.read(base+(fault?5101:5001),bool(fault)));
        else for(unsigned n=201;n<=280;++n){
            unsigned t=25*n;
            trial.update(base+t+(fault==2),t,100+n+(fault==3),fault==4?1010:8070,
                fault!=5,true,fault==6?std::numeric_limits<float>::quiet_NaN():
                fault==7?30.f:fault==8?4.f:fault==9?-1.f:fault==10?0.f:1.f,
                fault==9?-1.f:fault==10?0.f:1.f);
            if(fault!=11)assert(trial.read(base+t,true)<=0);
        }
        assert(trial.closed && !trial.read(base+7010,true));
    }
    Strafe absent;
    for(float right:{0.f,1.f,2.f}){
        auto trial=warm;
        for(unsigned n=201;n<=315;++n){
            auto t=25*n;
            float x=t>=7050?right:1.f;
            trial.update(base+t,t,100+n,8070,true,false,x,x);
            int key=trial.read(base+t,true);
            if(t>=7400)assert(key==(right==0 && t<7750?1:0));
        }
        assert(trial.consumed==(right==0?15u:7u));
        assert(trial.closed==(right!=0));
    }
    absent.update(base+5000,5000,1,8070,true,true,0,0);
    assert(absent.closed);
    Strafe spawn;
    spawn.update(base+2500,2500,1,8070,true,false,0,0);
    assert(spawn.closed);
    if(argc==1)return 0;
    if(argc!=2 || std::string_view(argv[1])!="--replay")return 2;
    unsigned frame,ms,model,valid,atSpawn;
    float camera,seat;
    Strafe replay;
    unsigned seen=0;
    while(std::scanf("%u %u %u %u %u %f %f",&frame,&ms,&model,&valid,&atSpawn,&camera,&seat)==7){
        replay.update(base+ms,ms,frame,model,valid!=0,atSpawn!=0,camera,seat);
        int direction=replay.read(base+ms,true);
        if(direction<0)seen|=1;
        if(direction>0)seen|=2;
    }
    std::printf("PASS synthetic faults, replay mask=%u consumed=%u closed=%d\n",seen,replay.consumed,replay.closed);
}
