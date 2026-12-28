#pragma once
// How loud a friend is heard (BACKLOG 198). Three microphones, three loudnesses: one friend spoke at a hundredth of full scale, another at
// a third. Here each voice is brought to the loudness of a call before the volumes of the pilot count, so that those say what they mean:
// 200 % is twice as loud, also for a voice that was loud already.
//   VoicePeak  only the peaks that do not fit are rounded off, a millisecond at a time; the voice around them stays as loud as it is
//   VoiceGain  a plain factor that glides, for the volumes
//   VoiceEven  one voice: a quiet one is lifted and a loud one lowered, slowly and by what is speech alone; between the words the room is not
//              lifted with it; and what is suddenly much louder than speech is held down at once, by itself
//   VoiceMark  it is done before the voice is sent, under the own volume and what a hit or a shutdown does to it. Then it says so, and is not
//              evened again where it is heard. The voice of a version that does not do it is evened there
// All in place, on the one audio thread, in blocks of 20 ms at 48 kHz. Nothing is allocated.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

namespace ac6 {
class VoicePeak {
    static constexpr size_t kPieces=20;             // of a block: 1 ms each
    static constexpr float kDown=.70f,kUp=1.006f;   // for each of them: down within a few, and back by 3 dB in 60 ms
    float last=1;
public:
    // `wide`: values that belong together, 2 for left and right. The loudest value that is left.
    float apply(std::span<float> x,float top,size_t wide=1){
        const size_t frames=x.size()/wide,piece=frames/kPieces;
        if(!piece) return 0;
        std::array<float,kPieces> need;
        std::array<float,kPieces+1> gain;
        float most=0;
        const auto end=[&](size_t k){return (k+1==kPieces?frames:(k+1)*piece)*wide;};
        for(size_t k=0;k<kPieces;++k){
            float loud=0;
            for(size_t i=k*piece*wide;i<end(k);++i) loud=std::max(loud,std::abs(x[i]));
            need[k]=loud>top?top/loud:1.f;
            most=std::max(most,loud);
        }
        if(most<=top && last==1) return most;
        gain[0]=last;
        for(size_t k=1;k<=kPieces;++k) gain[k]=k<kPieces?std::min(need[k-1],need[k]):need[k-1];
        for(size_t k=kPieces;k-->1;) gain[k]=std::min(gain[k],gain[k+1]/kDown);         // it is on its way before the peak comes
        for(size_t k=1;k<=kPieces;++k) gain[k]=std::min(gain[k],gain[k-1]*kUp);
        most=0;
        for(size_t k=0;k<kPieces;++k){
            const size_t from=k*piece,to=end(k)/wide;
            for(size_t i=from;i<to;++i){
                const float g=std::lerp(gain[k],gain[k+1],float(i-from+1)/float(to-from));
                for(size_t c=0;c<wide;++c){
                    float& v=x[i*wide+c];
                    v=std::clamp(v*g,-top,top);
                    most=std::max(most,std::abs(v));
                }
            }
        }
        last=gain[kPieces];
        return most;
    }
};

class VoiceGain {
    static constexpr size_t kGlide=240;     // values, 5 ms of one voice
    float last=-1;                          // -1: nothing was played yet, the first block begins at its own factor
public:
    static constexpr float kMost=4;
    static float sane(float wanted){return std::isfinite(wanted)?std::clamp(wanted,0.f,kMost):1.f;}
    bool silent(float wanted) const {return sane(wanted)<=0 && last<=0;}
    void apply(std::span<float> x,float wanted){
        const float to=sane(wanted),from=last<0?to:last;
        last=to;
        if(from==1 && to==1) return;
        for(size_t i=0;i<x.size();++i) x[i]*=std::lerp(from,to,std::min(1.f,float(i+1)/kGlide));
    }
};

class VoiceEven {
public:
    // Of full scale. kSpeech: where the loud part of the syllables is brought to (rms of 20 ms); the voice as a whole is then some 20 dB
    // below full scale, as in a call. kSudden: no 20 ms are louder than that, whatever comes. kTop: nor any peak.
    static constexpr float kSpeech=.135f,kSudden=.27f,kTop=.5f;
    static constexpr float kLift=12,kLower=.3f;     // the most and the least
    static constexpr float kRoom=.016f;             // the noise of a room is not lifted over that
    static constexpr float kQuiet=.001f;            // below it nobody speaks
    // How loud the voice is that comes in, and what it is multiplied by. For the log.
    float level() const {return speech;}
    float gain() const {return lift;}
    void apply(std::span<float> x){
        if(x.empty()) return;
        double sum=0,square=0,steps=0;
        for(size_t i=0;i<x.size();++i){
            sum+=x[i];square+=double(x[i])*x[i];
            if(i){const double d=double(x[i])-x[i-1];steps+=d*d;}
        }
        const double n=double(x.size()),mean=sum/n;
        const float here=float(std::sqrt(std::max(0.,square/n-mean*mean)));
        // How fast it goes up and down: a voice hums, static and the click of a key do not.
        const float edge=here>0?float(std::sqrt(steps/n))/here:0;
        // The quietest there was lately is the noise of the room. A microphone that is closed says nothing about it, and a tone that is held
        // for long is still louder than kNoisy.
        if(here>1e-5f) room=here<room?std::max(here,kStill):std::min(room*kRises,kNoisy);
        if(here>std::max(kQuiet,3*room) && edge>.01f && edge<.30f){
            // The loud part of the syllables: quickly up to it, slowly down from it. The first second of a friend counts more.
            const float share=here>speech?(heard<25?.30f:.10f):(heard<50?.05f:.008f);
            speech=heard?speech+(here-speech)*share:here;
            if(heard<100000) ++heard;
            const float want=std::clamp(kSpeech/speech,kLower,std::clamp(kRoom/room,1.f,kLift));
            lift=want>lift?std::min(want,lift*(heard<50?1.15f:1.014f)):std::max(want,lift*.90f);
        }
        // Between the words. Nothing of a word is lost: the block that begins it is open from its first value on.
        still=here>std::max(kQuiet,2.2f*room)?0:std::min(still+1,1000u);
        gate=still>kHolds?std::max(kShut,gate*.85f):1.f;
        play(x,here,lift*gate,1);
    }
    // A voice that was evened before it was sent (VoiceMark), and then made up to twice as loud by its own pilot, or broken by a hit: only
    // what is too loud is held down.
    void hold(std::span<float> x){
        if(x.empty()) return;
        double square=0;
        for(const float v:x) square+=double(v)*v;
        play(x,float(std::sqrt(square/double(x.size()))),1,2);
    }
private:
    static constexpr float kRises=1.0093f;                  // the noise is looked for again: 4 dB in a second
    static constexpr float kStill=.0005f,kNoisy=.008f;      // the least and the most that is taken for noise
    static constexpr unsigned kHolds=20;                    // 0.4 s
    static constexpr float kShut=.12f;
    float room=.003f,speech{},lift=1,gate=1,was=-1;
    unsigned heard{},still{};
    VoicePeak peak;
    void play(std::span<float> x,float here,float to,float rest){
        if(here*to>kSudden*rest) to=kSudden*rest/here;
        const float from=was<0?to:was;
        was=to;
        if(from!=1 || to!=1) for(size_t i=0;i<x.size();++i) x[i]*=std::lerp(from,to,std::min(1.f,float(i+1)/240));
        peak.apply(x,kTop*rest);
    }
};

// This voice was evened before it was sent: in the lowest bit of the first samples of a packet, 90 dB below full scale. Nobody hears it, and
// a version that does not know it plays the voice as ever. In a packet of such a version the 32 bits are not there.
struct VoiceMark {
    static constexpr uint32_t kWord=0x5AC6198Bu;
    static void put(std::span<int16_t> pcm){
        for(size_t i=0;i<32 && pcm.size()>=32;++i) pcm[i]=int16_t((pcm[i]&~1)|int(kWord>>i&1));
    }
    static bool on(std::span<const int16_t> pcm){
        uint32_t word=0;
        for(size_t i=0;i<32 && pcm.size()>=32;++i) word|=uint32_t(pcm[i]&1)<<i;
        return word==kWord;
    }
};
} // namespace ac6
