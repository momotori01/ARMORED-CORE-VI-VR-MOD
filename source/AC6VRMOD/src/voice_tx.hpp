#pragma once
#include "radio_down.hpp"
#include "voice_static.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <span>

namespace ac6 {
// What a shutdown is doing to a voice.
enum class VoiceFall : unsigned char { None, Breaks, Cut, Faint };
// In-place processing of one local sender, on one audio thread. No device
// access, codec, playback, allocation or network traffic in the callback.
class VoiceTx {
public:
    static constexpr unsigned sampleRate=48000;
    // Shot down (RadioDown has the times): the radio breaks up, the words sink into the static, only static remains, and that is cut off. For these
    // four seconds it is there with nobody speaking, too, and always as loud (the player, 2026-12-27). Later the radio is back by itself: until the
    // restart a faint hiss rides on the words, with short gaps that are rarer than in damage, and of a pilot who is silent nothing is heard, as
    // of one who is hit (words()). Up to 42w it hissed all the time, and the static was four times as loud as a voice.
    // The sounds are those of voice_static.hpp. All levels here are of a sound of 0 LUFS. The own radio is as loud as `idle` of process() says.
    static constexpr unsigned downStaticMs=2000;  // static only ("zaa"), the last part before the cut
    static constexpr unsigned cutoff=unsigned(RadioDown::off/1'000'000)*(sampleRate/1000);
    static constexpr unsigned returns=unsigned(RadioDown::on/1'000'000)*(sampleRate/1000);
    static constexpr unsigned rough=cutoff-sampleRate/1000*downStaticMs;     // heavy damage on the voice
    static constexpr unsigned apart=sampleRate/10;     // the clock of the cabin is followed when it is ahead by more
    struct Faint {
        float hiss;              // this x speech level
        float alone;             // the static of the four seconds, whether somebody speaks or not
        unsigned gapMs[2];       // one gap
        unsigned clearMs[2];     // clear speech between gaps
    };
    static constexpr Faint sent{.052f,.0186f,{60,140},{1500,3500}};    // the voice of the one who is down
    static constexpr Faint heard{.036f,0.f,{40,90},{2500,5000}};       // the friends, as that one hears them: lighter
    static constexpr float hit=.122f,hitGap=.044f;                       // damage, x speech level: with the voice, and in its gaps
    static constexpr float room=.02f;            // no louder than that: the room around a microphone, not a word
    static constexpr float words(float peak) noexcept {return std::clamp(peak-room,0.f,.29f);}

    explicit VoiceTx(const Faint& noise=sent) noexcept:how(&noise) {}
    void reset() noexcept {*this=VoiceTx{*how};}
    static constexpr VoiceFall phase(std::int64_t at) noexcept {
        return at<0?VoiceFall::None:at<cutoff?VoiceFall::Breaks:at<returns?VoiceFall::Cut:VoiceFall::Faint;
    }
    // Where the shutdown is after the last block, and whether that block was in the cut from its first sample to the last.
    VoiceFall fall() const noexcept {return phase(at);}
    bool silent() const noexcept {return quiet;}

    // `down`: the AC lies there. `since`: for how many nanoseconds, by the clock of the cabin; `stop`: which shutdown that
    // is, any number. Between two words of the cabin the samples count the time, and with the switch off, too: a load
    // or a slow picture holds nothing up. As soon as the AC is up, wherever the shutdown was, the voice is the ordinary one.
    // `idle`: how loud the static of the four seconds is, beside Faint::alone.
    void process(std::span<float> mono,bool enabled,bool heavyDamage,bool staggered,
                 bool down,std::int64_t since=0,std::int64_t stop=0,float idle=0) noexcept {
        if(!down) at=-1;
        else{
            const std::int64_t told=(std::max)(since,std::int64_t{})/1000*(sampleRate/1000)/1000;
            if(at<0 || stop!=which || told>at+apart) at=told;
            which=stop;
        }
        quiet=!mono.empty();
        idle=std::isfinite(idle)?std::clamp(idle,0.f,1.f):0.f;
        if(!enabled){
            if(at>=0) at+=std::int64_t(mono.size());
            radio={};
            open=1;
            std::fill(mono.begin(),mono.end(),0.f);
            return;
        }
        for(float& sample:mono){
            const auto is=phase(at);
            const unsigned left=is==VoiceFall::Breaks?cutoff-unsigned(at):0;
            if(at>=0) ++at;
            if(is==VoiceFall::Cut){
                if(open>0){radio={};open=0;}
                sample=0;
                continue;
            }
            quiet=false;
            const float x=std::isfinite(sample)?std::clamp(sample,-1.f,1.f):0.f;
            // The faint radio replaces the damage effect until the restart.
            const bool faint=is==VoiceFall::Faint;
            sample=radio.tick(x,(heavyDamage || staggered) && !faint,left,faint,*how,idle);
            if(open<1) sample*=open=(std::min)(1.f,open+1.f/240.f);
        }
    }
private:
    struct Radio {
        float mix{},peak{},speechLow{},speechBand{};
        unsigned turn{};         // where the loop is
        float under=1;           // and what it leaves of the words there
        float burst{},target{};
        unsigned hold{};
        std::uint32_t seed=0x60aca781u;
        // Losses belong to the transmission, not the network. Keep sending
        // timestamped blocks during gaps so the receiver never fills them
        // with stale speech. Durations count samples, not callback blocks.
        unsigned gateSamples{};
        bool gap{},carrier{};
        float gain=1;
        std::uint32_t pattern=0x731243abu;
        void gate(bool noisy) noexcept {
            if(noisy && !carrier){
                gap=false;
                gateSamples=sampleRate*(340u+pattern%94u)/1000;
            }
            carrier=noisy;
            if(!noisy) gap=false;
            else if(!gateSamples){
                gap=!gap;
                pattern=pattern*1664525u+1013904223u;
                unsigned ms=gap?130u+(pattern>>16)%121u:220u+(pattern>>16)%191u;
                gateSamples=sampleRate*ms/1000;
            }
            if(gateSamples) --gateSamples;
            gain=std::clamp(gain+(gap?-1.f:1.f)/144.f,0.f,1.f);
        }
        float noise() noexcept {
            seed^=seed<<13;
            seed^=seed>>17;
            seed^=seed<<5;
            return float(seed>>8)*(1.f/8388608.f)-1.f;
        }
        // One of voice_static.hpp, 16 kHz, in the three steps that VoiceLink::ingest takes: the own radio sounds like that of a friend.
        template<size_t N> static float read(const std::int16_t (&s)[N],unsigned at,bool round) noexcept {
            const unsigned i=at/3,step=at%3;
            if(i>=N) return 0;
            const float a=s[i];
            if(step==1) return a;
            const float b=step?i+1<N?s[i+1]:round?s[0]:a:i?s[i-1]:round?s[N-1]:a;
            return (2*a+b)/3;
        }
        float loop() noexcept {
            static_assert(std::size(radiostatic::loop)*3==(std::size(radiostatic::along)-1)*(sampleRate/100));
            const float v=read(radiostatic::loop,turn,true);
            under=along(radiostatic::along,turn)*radiostatic::kLift;
            if(++turn>=std::size(radiostatic::loop)*3) turn=0;
            return v*(radiostatic::kLoopUnit/32768.f);
        }
        // The static of a shutdown, `done` samples after it began. The last of it is the cut, blended in over 5 ms.
        static float falls(unsigned done) noexcept {
            constexpr unsigned last=cutoff-unsigned(std::size(radiostatic::cut))*3;
            static_assert(std::size(radiostatic::sinks)==201 && std::size(radiostatic::rough)*3==rough && std::size(radiostatic::still)*3==cutoff-rough && last>rough);
            float v=done<rough?read(radiostatic::rough,done,false):read(radiostatic::still,done-rough,false);
            if(done>=last) v+=(std::min)(1.f,float(done-last)/240.f)*(read(radiostatic::cut,done-last,false)-v);
            return v*(std::min)(1.f,float(cutoff-done)/48.f)*(radiostatic::kDownUnit/32768.f);
        }
        // A table of voice_static.hpp, a value each 10 ms.
        template<size_t N> static float along(const std::uint8_t (&table)[N],unsigned at) noexcept {
            constexpr unsigned step=sampleRate/100;
            const unsigned i=at/step;
            if(i+1>=N) return table[N-1]/255.f;
            const float a=table[i],b=table[i+1];
            return (a+(b-a)*float(at%step)/float(step))/255.f;
        }
        float tick(float x,bool damaged,unsigned tail,bool faint,const Faint& how,float idle) noexcept {
            return downed(damage(x,damaged,tail,idle+how.alone),faint,how);
        }
        float soft{},softGain=1,softPeak{},backLow{},backBand{};
        unsigned softGate{};
        bool softGap=true;
        std::uint32_t softPattern=0x2f6b1c39u;
        // Faint radio of a downed AC. Crossfades in over 5 ms like damage.
        float downed(float y,bool on,const Faint& how) noexcept {
            soft=std::clamp(soft+(on?1.f:-1.f)/240.f,0.f,1.f);
            if(!soft){softGain=1;softPeak=backLow=backBand=0;softGate=0;softGap=true;return y;}
            if(!softGate){
                // Begins with clear speech, then alternates gap and clear.
                softGap=!softGap;
                softPattern=softPattern*1664525u+1013904223u;
                const auto& range=softGap?how.gapMs:how.clearMs;
                unsigned ms=range[0]+(softPattern>>16)%(range[1]-range[0]+1);
                softGate=sampleRate/1000*ms;
            }
            --softGate;
            softGain=std::clamp(softGain+(softGap?-1.f:1.f)/96.f,0.f,1.f);
            softPeak=(std::max)(std::abs(y),softPeak*.99955f);
            float hiss=how.hiss*words(softPeak);
            const float n=loop();
            backLow+=.033f*(y-backLow);
            backBand+=.36f*(y-backLow-backBand);
            y+=radiostatic::kBack*soft*(1.45f*backBand-y);     // narrower, and as loud as it was
            return std::clamp(y*(1.f-soft+soft*softGain*under)+n*hiss*soft,-1.f,1.f);
        }
        float damage(float x,bool damaged,unsigned tail,float loud) noexcept {
            // Crossfade the radio path over 5 ms. Keep normal voice dry.
            mix=std::clamp(mix+((tail || damaged)?1.f:-1.f)/240.f,0.f,1.f);
            if(!mix){speechLow=speechBand=peak=0;return x;}
            gate(damaged && !tail);
            // Shot down, the words can be followed at first, and sink into the static within two seconds: in its second half there are none.
            const float left=tail?cutoff-tail<rough?along(radiostatic::sinks,cutoff-tail):0.f:1.f,weak=1.f-left;
            // Short, irregular losses of carrier.
            if(!hold){
                hold=720+unsigned((noise()+1.f)*1800.f);
                target=noise()>(tail?-.18f:.37f)?1.f:.12f;
            }
            --hold;
            burst+=.012f*(target-burst);
            speechLow+=(.033f+.06f*radiostatic::kNarrow*weak)*(x-speechLow);
            speechBand+=(.36f-.20f*radiostatic::kNarrow*weak)*(x-speechLow-speechBand);
            peak=(std::max)(std::abs(x),peak*.99955f);
            // The static goes on in a gap of the voice: the same in a shutdown, less of it in damage, and there on words alone.
            const float hiss=tail?falls(cutoff-tail)*loud:loop()*words(peak)*(hitGap+(hit-hitGap)*gain);
            const float voice=tail?left/(1.f+8.f*radiostatic::kCrush*weak*std::abs(speechBand)):(.87f-.56f*burst)*under;
            const float wet=std::clamp(speechBand*voice,-.88f,.88f);
            return (x*(1.f-mix)+wet*mix)*gain+hiss*mix;
        }
    } radio;
    const Faint* how;
    std::int64_t at=-1,which{};          // samples since the stop, -1: the AC is up
    float open=1;                        // 5 ms from the cut back to a voice
    bool quiet{};
};
} // namespace ac6
