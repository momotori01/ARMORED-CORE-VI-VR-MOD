#pragma once
// The voices of the friends do not go back to them (BACKLOG 211; the user, 2026-12-27: "I hear my own voice echo"). They come out of a
// loudspeaker or an open headset, the microphone there hears them, and since a quiet voice is lifted up to twelve times (voice_even.hpp),
// what was a whisper in the room comes back as loud as speech.
//
// This PC knows what it plays. For each block of 20 ms the loudness of what was played in the last 0.7 s is held against the loudness of the
// microphone: where one follows the other at the same distance for a while, the way through the room is known, with its delay and its
// strength. Before it counts it has to prove itself: for three seconds of what is played, all of it has to come. Two people who speak at
// the same time never do that. From then on a block of the microphone that is no louder than what comes back that way is left out. Whoever
// speaks himself is louder than that and is heard, also while a friend speaks. With headphones no way is ever found, and nothing is touched.
//
// Before the voice is evened, so that the echo does not count as speech there. The one audio thread, nothing is allocated.
// Not by Windows' own echo cancelling: a stream for calls makes Windows turn all other sounds of the PC down.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>

namespace ac6 {
class VoiceEcho {
public:
    static constexpr size_t kLags=35;                   // blocks of 20 ms
    // The microphone, 20 ms. True: it was nothing but what the speaker plays, and is silent now.
    bool apply(std::span<float> mic){
        const float m=level(mic,1);
        const bool plays=std::any_of(past.begin(),past.end(),[](float r){return r>kPlays;});
        const float beat=m-base;
        base+=beat*kSlow;
        if(plays && m>1e-6f) learn(m,beat);
        const bool was=shut;
        shut=false;
        if(known || sure>=kSure){
            // The room goes on for a moment after the word.
            float now=0;
            for(size_t k=lag?lag-1:0;k<=std::min(lag+1,kLags-1);++k) now=std::max(now,past[k]);
            const float direct=now*strength;
            comes=std::max(direct,comes*.75f);
            if(!known){
                if(direct>kLeast){
                    ++tried;
                    missed+=m<.25f*past[lag]*strength;
                    if(missed>kMisses) forget();
                    else if(tried>=kTries) known=true;
                }
            }else if(comes>kLeast){
                const float ratio=m/comes;
                // How far above the usual a syllable of the echo goes: nearly the loudest that was seen.
                if(ratio<kMost) most=std::clamp(most+(ratio>most?.95f:-.05f)*.05f*most,1.f,kMost);
                louder=ratio>std::clamp(1.4f*most,1.8f,kMost)?louder+1:0;
                shut=louder<(was?2u:1u);
                // Something was played, and nothing of it comes: headphones now.
                gone=ratio<.25f?gone+1:gone-std::min(gone,2u);
                if(gone>100) forget();
            }else louder=0;
        }
        const float to=shut?0.f:1.f;
        if(gain!=1 || to!=1) for(size_t i=0;i<mic.size();++i) mic[i]*=std::lerp(gain,to,std::min(1.f,float(i+1)/240));
        gain=to;
        return shut && was;
    }
    // What went to the headphones in the same tick, or nothing. Left and right.
    void played(std::span<const float> stereo){
        std::copy_backward(past.begin(),past.end()-1,past.end());
        std::copy_backward(beats.begin(),beats.end()-1,beats.end());
        past[0]=level(stereo,2);
        beats[0]=past[0]-ground;
        ground+=beats[0]*kSlow;
    }
    // For the log: whether a way was found, its delay in ms, its strength, and how many blocks were left out since the last time.
    bool found() const {return known;}
    unsigned delay() const {return unsigned(lag+1)*20;}
    float path() const {return known?strength:0;}
private:
    static constexpr float kPlays=.004f;                // rms of what is played: a voice, not the end of one
    static constexpr float kLeast=.0004f;               // what comes back and is quieter than that is no echo
    static constexpr float kMost=4;
    static constexpr float kKeeps=.996f;                // of the sums, for each block: five seconds
    static constexpr float kSlow=.08f;                  // the syllables count, not that two people begin and end a sentence together
    static constexpr float kFollows=.7f;                // the correlation of them
    static constexpr float kEnough=100;                 // blocks behind it
    static constexpr float kMany=30;                    // and so many of them at the least with a beat; one beginning or end counts 12
    static constexpr float kMoves=.35f;                 // how much a voice goes up and down, of its loudness
    static constexpr unsigned kSure=25,kTries=150,kMisses=7;
    std::array<float,kLags> past{},beats{},r{},rr{},rm{},r4{};
    float weight{},ms{},mm{},m4{},loudness{},base{},ground{};
    float gain=1,strength{},comes{},most=1.3f;
    size_t lag{},guess{};
    unsigned sure{},louder{},gone{},tried{},missed{};
    bool known{},shut{};

    static float level(std::span<const float> x,size_t wide){
        double sum=0,square=0;
        const size_t n=x.size()/wide;
        if(!n) return 0;
        for(size_t i=0;i<n;++i){
            double v=0;
            for(size_t c=0;c<wide;++c) v+=x[i*wide+c];
            v/=double(wide);
            sum+=v;square+=v*v;
        }
        const double l=std::sqrt(std::max(0.,square/double(n)-sum*sum/double(n)/double(n)));
        return std::isfinite(l)?float(std::min(l,1.)):0;
    }
    void learn(float loud,float m){
        // Whoever speaks over it says nothing about the way.
        if(known && comes>kLeast && loud>kMost*comes) return;
        weight=weight*kKeeps+1;ms=ms*kKeeps+m;mm=mm*kKeeps+m*m;m4=m4*kKeeps+m*m*m*m;loudness=loudness*kKeeps+past[lag];
        size_t best=0;
        float top=-1,slope=0;
        const float mean=ms/weight,vm=mm/weight-mean*mean;
        for(size_t k=0;k<kLags;++k){
            const float b=beats[k];
            r[k]=r[k]*kKeeps+b;rr[k]=rr[k]*kKeeps+b*b;rm[k]=rm[k]*kKeeps+b*m;r4[k]=r4[k]*kKeeps+b*b*b*b;
            const float mr=r[k]/weight,vr=rr[k]/weight-mr*mr,c=rm[k]/weight-mr*mean;
            const float follows=vr>1e-9f && vm>1e-12f?c/std::sqrt(vr*vm):0;
            if(follows>top) top=follows,best=k,slope=vr>1e-9f?c/vr:0;
        }
        if(weight<kEnough) return;
        const size_t apart=best>guess?best-guess:guess-best;
        // Many syllables have to say so. That two sounds began together once says nothing, nor does a tone that is only held.
        const bool many=rr[best]*rr[best]>kMany*r4[best] && mm*mm>kMany*m4 && rr[best]*weight>kMoves*kMoves*loudness*loudness;
        sure=many && top>kFollows && slope>.0005f && slope<3 && apart<=1?sure+1:0;
        guess=best;
        if(sure<kSure){if(!known) tried=missed=0;return;}
        lag=best;strength=slope;
    }
    void forget(){
        known=false;sure=gone=louder=tried=missed=0;comes=0;most=1.3f;weight=ms=mm=m4=loudness=0;
        r.fill(0);rr.fill(0);rm.fill(0);r4.fill(0);
    }
};
} // namespace ac6
