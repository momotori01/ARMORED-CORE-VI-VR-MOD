#pragma once
#include "voice_tx.hpp"
#include <array>
#include <cstdio>
#include <limits>
#include <vector>

// Measure energy at a 1 kHz carrier and the residual after coherent detection.
// These are reproducible signal checks, not a score for speech intelligibility.
struct VoiceMeasurement {
    double rms{},snrDb{},peak{};
};
inline VoiceMeasurement measureVoice(std::span<const float> samples){
    double a=0,b=0,power=0,peak=0;
    unsigned i=0;
    for(double x:samples){
        double phase=6.283185307179586*(i++%48)/48;
        a+=std::sin(phase)*x;
        b+=std::cos(phase)*x;
        power+=x*x;
        peak=(std::max)(peak,std::abs(x));
    }
    double n=static_cast<double>(samples.size());
    double carrier=2*(a*a+b*b)/n;
    return {std::sqrt(power/n),10*std::log10((carrier+1.e-15)/((std::max)(0.,power-carrier)+1.e-15)),peak};
}

// The same voice twice, once turned over: what is the same in both is noise, the rest is voice, also where that is weaker for a moment.
inline double overNoise(std::span<const float> voice,std::span<const float> turned){
    double says=0,noise=0;
    for(size_t i=0;i<voice.size();++i){
        const double v=(double(voice[i])-turned[i])/2,n=(double(voice[i])+turned[i])/2;
        says+=v*v;noise+=n*n;
    }
    return 10*std::log10((says+1.e-15)/(noise+1.e-15));
}
// After the cut the radio is back by itself: the voice carries a faint hiss and rare short gaps until the restart, then it
// is dry again. The friends, as the one who is down hears them, have less of both, and both have less than in damage.
// With nobody speaking there is nothing at all, nor does the room around a microphone bring the hiss (BACKLOG 212).
inline bool downedRadioCases(double damageSnr){
    using Tx=ac6::VoiceTx;
    constexpr unsigned second=Tx::sampleRate;
    constexpr std::int64_t back=ac6::RadioDown::on;
    VoiceMeasurement clear[2];
    double hiss[2]{};
    for(int k=0;k<2;++k){
        const auto& kind=k?Tx::heard:Tx::sent;
        Tx down(kind),mirror(kind);
        std::vector<float> voice(24*second),inverted(voice.size());
        for(unsigned i=0;i<voice.size();++i){
            voice[i]=float(.2*std::sin(6.283185307179586*(i%48)/48));
            inverted[i]=-voice[i];
        }
        const auto dry=voice;
        // Heavy damage flags do not apply while down: the faint radio wins.
        down.process(voice,true,true,true,true,back);
        mirror.process(inverted,true,true,true,true,back);
        if(down.fall()!=ac6::VoiceFall::Faint || down.silent()) return false;
        unsigned gaps=0,quiet=0;
        for(size_t i=0;i<voice.size();++i){
            if(voice[i]==inverted[i]){++quiet;continue;}
            if(quiet>second/50){
                if(quiet>kind.gapMs[1]*48) return false;
                ++gaps;
            }
            quiet=0;
        }
        // Damage: a gap every 0.35..0.66 s. Here every 1.5..3.6 s, and for what is heard every 2.5..5.1 s.
        if(k?gaps<4 || gaps>9:gaps<6 || gaps>15) return false;
        clear[k]=measureVoice(std::span(voice).subspan(second/10,second));
        clear[k].snrDb=overNoise(std::span(voice).subspan(second/10,second),std::span(inverted).subspan(second/10,second));
        if(!(clear[k].snrDb>damageSnr+6 && clear[k].snrDb<40 && clear[k].rms>.1)) return false;
        std::vector<float> still(second);
        Tx idle(kind);idle.process(still,true,false,false,true,back);
        hiss[k]=measureVoice(still).peak;
        std::vector<float> quiet_(second);
        for(unsigned i=0;i<second;++i) quiet_[i]=float(.95*Tx::room*std::sin(6.283185307179586*(i%48)/48));
        auto turned=quiet_;
        for(auto& x:turned) x=-x;
        // It is nothing but itself in the band of that radio.
        Tx rests(kind),other(kind);rests.process(quiet_,true,false,false,true,back);other.process(turned,true,false,false,true,back);
        for(unsigned i=0;i<second;++i) if(quiet_[i]!=-turned[i] || std::abs(quiet_[i])>1.6f*Tx::room) return false;
        // The restart clears `down`: dry again after the 5 ms crossfade.
        std::vector<float> after(dry.begin(),dry.begin()+second/10);
        const auto copy=after;
        down.process(after,true,false,false,false);
        for(size_t i=480;i<after.size();++i) if(after[i]!=copy[i]) return false;
    }
    std::printf("down for long: the own voice %.1f dB over its noise, the friends %.1f dB; in damage %.1f dB. With nobody speaking %.4f and %.4f\n",
                clear[0].snrDb,clear[1].snrDb,damageSnr,hiss[0],hiss[1]);
    return clear[1].snrDb>clear[0].snrDb+2 && hiss[0]==0 && hiss[1]==0;
}
// A pilot who is hit and says nothing is not heard. In a shutdown the static is there for its four seconds with nobody speaking, as loud as it
// is told (Faint::alone for the one who is down, `idle` for the own radio), and then there is nothing until he speaks. In the second half
// it is all there is: the same to the last bit, whatever is said meanwhile.
inline bool silentShutdownCases(){
    using Tx=ac6::VoiceTx;
    constexpr unsigned second=Tx::sampleRate;
    const auto nothing=[](std::span<const float> v){return std::all_of(v.begin(),v.end(),[](float x){return x==0;});};
    std::vector<float> all(12*second);
    {Tx hit;hit.process(all,true,true,true,false);if(!nothing(all)) return false;}
    double loud[3]{};
    for(int k=0;k<3;++k){
        const float level=k?k==1?.32f:.16f:Tx::sent.alone;
        std::vector<float> still(12*second),talks(still.size());
        for(size_t i=0;i<talks.size();++i) talks[i]=float(.2*std::sin(6.283185307179586*double(i%48)/48));
        for(auto* x:{&still,&talks}){
            Tx radio(k?Tx::heard:Tx::sent);
            radio.process(*x,true,true,false,true,0,1,k?level:0);
            if(radio.fall()!=ac6::VoiceFall::Faint) return false;
        }
        const std::span<const float> v(still);
        const auto rough=measureVoice(v.subspan(second/10,Tx::rough-second/5)),last=measureVoice(v.subspan(Tx::rough+second/10,Tx::cutoff-Tx::rough-second*2/5));
        std::printf("a shutdown with nobody speaking, level %.3f: %.4f, then %.4f, at the most %.3f\n",level,rough.rms,last.rms,(std::max)(rough.peak,last.peak));
        // 0 LUFS of this static is .6 to 1.1 (rms), and one of the two halves is as loud as that.
        for(const auto& m:{rough,last}) if(!(m.rms>.15*level && m.rms<1.2*level && m.peak<8*level)) return false;
        if(!((std::max)(rough.rms,last.rms)>.5*level)) return false;
        if(!nothing(v.subspan(Tx::cutoff)) || std::abs(v[Tx::cutoff-1])>.05f*level) return false;
        if(!std::equal(still.begin()+Tx::rough+480,still.begin()+Tx::returns,talks.begin()+Tx::rough+480)) return false;
        if(nothing(std::span(talks).subspan(Tx::returns))) return false;
        loud[k]=last.rms;
    }
    // The own radio is as loud as it is told, and with 0 only the words break up.
    std::vector<float> x(4*second);Tx own(Tx::heard);own.process(x,true,false,false,true);
    return std::abs(loud[1]/loud[2]-2)<.01 && nothing(x);
}
// The whole shutdown by its clock (RadioDown), with every way out of it and everything that a hand can do meanwhile.
inline bool shutdownCases(){
    using Tx=ac6::VoiceTx;
    using Fall=ac6::VoiceFall;
    constexpr unsigned block=Tx::sampleRate/50;
    constexpr std::int64_t ms=1'000'000,step=20*ms;
    constexpr int off=int(Tx::cutoff/block),on=int(Tx::returns/block);
    static_assert(off==200 && on==400 && Tx::rough==100*block);         // 4 s and 8 s (the player, 2026-12-24)
    const auto speak=[](Tx& tx,bool on,bool down,std::int64_t since,std::int64_t stop=1){
        std::array<float,block> x;
        x.fill(.125f);
        tx.process(x,on,false,false,down,since,stop);
        return x;
    };
    const auto none=[](const auto& x){return std::all_of(x.begin(),x.end(),[](float v){return v==0;});};
    const auto dry=[](const auto& x,unsigned from=0){return std::all_of(x.begin()+from,x.end(),[](float v){return v==.125f;});};
    // Told of its time with every block, only of its beginning, and late by what a picture takes: the same.
    for(const int how:{0,1,2}){
        Tx tx;
        for(int i=0;i<on+150;++i){
            const bool silent=i>=off && i<on;
            const auto x=speak(tx,true,true,how==0?i*step:how==1?0:(std::max)(0ll,i*step-11*ms));
            if(tx.silent()!=silent || (silent && !none(x)) || (!silent && (none(x) || dry(x)))) return false;
            if(tx.fall()!=(i+1<off?Fall::Breaks:i+1<on?Fall::Cut:Fall::Faint)) return false;
        }
    }
    // The picture or the sound has stood still: never more than a tenth of a second behind the cabin, and never back.
    {Tx tx;(void)speak(tx,true,true,0);(void)speak(tx,true,true,5000*ms);if(tx.fall()!=Fall::Cut) return false;
     (void)speak(tx,true,true,40*ms);if(tx.fall()!=Fall::Cut) return false;
     (void)speak(tx,true,true,ac6::RadioDown::on);if(tx.fall()!=Fall::Faint || tx.silent()) return false;
     (void)speak(tx,true,true,60*ms);if(tx.fall()!=Fall::Faint) return false;}
    // Up again, at any moment: at once, with nothing but a 5 ms crossfade.
    for(const int at:{1,60,150,off-1,off,off+1,off+100,on-1,on,on+50}){
        Tx tx;
        for(int i=0;i<at;++i) (void)speak(tx,true,true,i*step);
        const auto x=speak(tx,true,false,0);
        if(!dry(x,480) || tx.silent() || tx.fall()!=Fall::None || !dry(speak(tx,true,false,0))) return false;
        // And down once more: all of it from the beginning.
        for(int i=0;i<on+10;++i){
            (void)speak(tx,true,true,i*step,2);
            if(tx.silent()!=(i>=off && i<on)) return false;
        }
    }
    // Another shutdown without a block in between.
    {Tx tx;for(int i=0;i<300;++i) (void)speak(tx,true,true,i*step,1);(void)speak(tx,true,true,0,2);if(tx.silent() || tx.fall()!=Fall::Breaks) return false;}
    // The switch moves in the middle: off is off, and on does not bring the voice back any sooner.
    for(const int down:{50,off+50}) for(const int up:{100,off+100,on-10,on+10}) if(down<up){
        Tx tx;
        for(int i=0;i<on+50;++i){
            const bool open=i<down || i>=up,cut=i>=off && i<on;
            const auto x=speak(tx,open,true,0);
            if(none(x)!=(!open || cut)) return false;
        }
    }
    return true;
}

inline bool voiceTxCases(){
    using Tx=ac6::VoiceTx;
    constexpr unsigned second=Tx::sampleRate;
    Tx tx;
    std::vector<float> raw(Tx::cutoff+517);
    for(unsigned i=0;i<raw.size();++i)
        raw[i]=float(.2*std::sin(6.283185307179586*(i%48)/48));
    auto silence=[](std::span<const float> v){
        return std::all_of(v.begin(),v.end(),[](float x){return x==0;});
    };
    auto normal=raw;
    tx.process(normal,true,false,false,false);
    if(normal!=raw || tx.silent() || tx.fall()!=ac6::VoiceFall::None) return false;
    auto hit=raw,acs=raw,lost=raw;
    Tx alternate;
    tx.process(hit,true,true,false,false);
    alternate.process(acs,true,false,true,false);
    if(acs!=hit) return false;
    // Inverting speech inverts the voice path but preserves the noise.
    // Identical output therefore isolates gaps without assuming silence.
    Tx invertedTx;
    auto inverted=raw;
    for(auto& x:inverted) x=-x;
    invertedTx.process(inverted,true,true,false,false);
    unsigned gaps=0,quiet=0;
    double gapPower=0;
    for(size_t k=0;k<hit.size();++k){
        if(hit[k]==inverted[k]){++quiet;gapPower+=double(hit[k])*hit[k];continue;}
        if(quiet>second/20){
            if(quiet<second/8 || quiet>second/4) return false;
            double rms=std::sqrt(gapPower/quiet);
            if(rms<.002 || rms>.015) return false;
            ++gaps;
        }
        quiet=0;
        gapPower=0;
    }
    if(gaps<4 || gaps>8) return false;
    std::vector<float> idle(second);
    Tx idleTx;
    idleTx.process(idle,true,true,false,false);
    if(!silence(idle)) return false;
    Tx split;
    auto fragmented=raw;
    for(size_t k=0;k<raw.size();k+=653)
        split.process(std::span(fragmented).subspan(k,(std::min)(size_t(653),raw.size()-k)),true,true,false,false);
    if(fragmented!=hit) return false;
    auto damage=measureVoice(std::span(hit).first(second));
    if(!(damage.snrDb<8 && damage.snrDb>-8 && damage.rms>.04 && damage.peak<.60)) return false;

    tx.reset();
    tx.process(lost,true,false,false,true);
    auto tail=std::span(lost);
    auto first=measureVoice(tail.first(second));
    // Rough stage, then static without speech (downStaticMs), up to the cutoff.
    static_assert(Tx::cutoff==Tx::rough+Tx::sampleRate/1000*Tx::downStaticMs);
    auto last=measureVoice(tail.subspan(Tx::rough+second/10,(Tx::cutoff-Tx::rough)/2));
    std::printf("a voice of .141: hit %.3f (%.1f dB over its noise, at the most %.2f), shot down %.3f (%.1f dB), static %.4f (%.1f dB, at the most %.2f)\n",
                damage.rms,damage.snrDb,damage.peak,first.rms,first.snrDb,last.rms,last.snrDb,last.peak);
    // The words stand over the static at first, sink further with each half second, and in the last one before the static are less clear than in damage.
    double clear[4];
    for(unsigned k=0;k<4;++k) clear[k]=measureVoice(tail.subspan(k*(second/2),second/2)).snrDb;
    std::printf("the words of a shutdown over its static, half a second each: %.1f %.1f %.1f %.1f dB\n",clear[0],clear[1],clear[2],clear[3]);
    if(!(clear[0]>2 && clear[1]<clear[0]-3 && clear[2]<clear[1]-3 && clear[3]<clear[2]-3 && clear[3]<damage.snrDb-3)) return false;
    // What takes the place of a word is a good deal quieter than the word was: a tone of .2 has .141.
    if(tx.fall()!=ac6::VoiceFall::Cut || !silence(tail.subspan(Tx::cutoff)) ||
       !(last.snrDb<clear[3]-3 && last.snrDb< -12 && first.peak<.35 && last.rms>.005 && last.rms<.141/4 && last.peak<.15)) return false;

    // Blocks of another length, told of the time as it goes on: the same to the last sample.
    auto chunks=raw;
    alternate.reset();
    for(unsigned i=0;i<raw.size();i+=653)
        alternate.process(std::span(chunks).subspan(i,(std::min)(size_t(653),raw.size()-i)),true,false,false,true,i*1'000'000'000ll/Tx::sampleRate);
    if(chunks!=lost) return false;

    std::array<float,480> block{};
    block.fill(.125f);
    tx.process(block,false,true,true,true);
    if(!silence(block) || !tx.silent()) return false;
    tx.reset();
    if(tx.silent() || tx.fall()!=ac6::VoiceFall::None) return false;
    block.fill(.125f);
    tx.process(block,true,false,false,true);
    if(measureVoice(block).rms<.01) return false;
    if(!shutdownCases()) return false;
    if(!silentShutdownCases()) return false;
    if(!downedRadioCases(overNoise(std::span(hit).first(second),std::span(inverted).first(second)))) return false;
    tx.reset();
    block.fill(std::numeric_limits<float>::infinity());
    block.front()=std::numeric_limits<float>::quiet_NaN();
    tx.process(block,true,true,true,false);
    return silence(block);
}
