#pragma once
#include "voice_damage.hpp"
#include "voice_tx.hpp"
#include <array>
#include <limits>

inline bool voiceDamageCases(){
    using Damage=ac6::VoiceDamage;
    using Time=std::int64_t;
    constexpr Time ms=1'000'000;
    Damage damage;
    auto check=[&](Time now,bool heavy=false,bool stagger=false){
        auto effect=damage.at(now*ms);
        return effect.heavy==heavy && effect.staggered==stagger;
    };
    auto send=[&](Time now,int ap,bool acs=false,std::uint64_t actor=42,int maxAp=10000){
        return damage.submit({now*ms,actor,ap,maxAp,acs});
    };

    // No event on initial low AP, repairs, sustained low AP or several
    // separate hits that cumulatively pass the single-hit threshold.
    if(!check(0) || !send(1,700) || !check(1) || !send(10,10000) || !check(10)) return false;
    for(int i=1;i<=6;++i)
        if(!send(10+i*10,10000-1499*i) || !check(10+i*10)) return false;
    if(!send(80,10000) || !send(90,8500) || !check(90,true)) return false;
    if(send(90,500) || send(89,100,true) || !check(90,true)) return false;
    if(!send(100,8500,true) || !check(100,true,true) || !check(99)) return false;
    for(int t=200;t<=3000;t+=100) if(!send(t,8500,true)) return false;
    if(!check(3089,true,true) || !check(3090,false,true) || !send(3091,8500) || !check(3091)) return false;
    damage.reset();

    // A second large hit can refresh the burst. Never bridge actor,
    // loadout, zero AP, invalid data, stale samples or a clock reset.
    if(!send(510,8500) || !send(550,6800) || !send(660,5000)) return false;
    for(int t=760;t<3660;t+=100) if(!send(t,5000) || !check(t,true)) return false;
    if(!check(3659,true) || !check(3660)) return false;
    damage.reset();
    // Two 1 AP hits, each just before the three-second boundary, prolong
    // the noise. A repair does not. Damage at the exact cutoff stays clean.
    if(!send(1,10000) || !send(10,8000)) return false;
    int ap=8000;
    for(int t=110;t<=8810;t+=100){
        if(t==2910 || t==5810) --ap;
        if(t==7910) ap+=100;
        if(t==8810) --ap;
        if(!send(t,ap) || !check(t,t<8810)) return false;
    }
    damage.reset();
    if(!send(1,9000,true) || !send(11,8999,true) || !send(21,8999) ||
       !check(21,true)) return false;
    for(int t=121;t<3011;t+=100) if(!send(t,8999) || !check(t,true)) return false;
    if(!check(3010,true) || !check(3011)) return false;
    damage.reset();
    if(!send(1000,5000)) return false;
    if(!send(1120,1000,false,43) || !check(1120) ||
       !send(1130,200,false,43,1000) || !check(1130)) return false;
    if(!send(1140,0,true,43,1000) || !check(1140) || !send(1150,9500) || !check(1150)) return false;
    if(!send(1300,100,true) || !check(1300,false,true) || !check(1450)) return false;
    if(!send(1460,9900,true) || !check(1460,false,true)) return false;
    for(auto bad:{Damage::Sample{1470*ms,0,30,100,false},Damage::Sample{1480*ms,42,-1,100,false},
                  Damage::Sample{1490*ms,42,101,100,true},Damage::Sample{1500*ms,42,0,0,true}})
        if(damage.submit(bad) || !check(bad.timeNs/ms)) return false;
    if(send(1465,9500) || !send(1510,100) || !check(1510)) return false;
    damage.reset();
    if(!send(1,9500) || !check(1)) return false;

    // Custom thresholds, fractional boundaries and the upper clock limit.
    Damage tuned({25,20*ms,50*ms});
    constexpr auto end=(std::numeric_limits<Time>::max)();
    if(!tuned.submit({end-30*ms,1,1001,1001,false}) ||
       !tuned.submit({end-25*ms,1,751,1001,false}) || tuned.at(end-25*ms).heavy ||
       !tuned.submit({end-20*ms,1,500,1001,false}) || !tuned.at(end-1).heavy ||
       tuned.at(end).heavy) return false;
    auto maxAp=(std::numeric_limits<int>::max)();
    if(!send(2,maxAp,false,1,maxAp) || !send(3,1,false,1,maxAp) || !check(3,true)) return false;

    // Exercise the actual sender DSP on synthetic speech, without a device.
    auto changed=[&](Time now){
        std::array<float,480> samples{};
        samples.fill(.125f);
        auto dry=samples;
        ac6::VoiceTx tx;
        auto effect=damage.at(now*ms);
        tx.process(samples,true,effect.heavy,effect.staggered,false);
        return samples!=dry && !tx.silent() && tx.fall()==ac6::VoiceFall::None;
    };
    if(!changed(3)) return false;
    damage.reset();
    return send(5,20,true) && changed(5) && send(6,20,false) && !changed(6);
}
