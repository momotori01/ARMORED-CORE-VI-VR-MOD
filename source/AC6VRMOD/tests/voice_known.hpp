#pragma once
// Voices that a test knows to the last value. Every voice is evened before it is sent (voice_even.hpp), and what does not swing is no voice
// for that: a constant will not do. A steady tone that is as loud as a call already goes through it as it is, times one. Its pitch is a
// multiple of 50 Hz, so every block of 20 ms is the same block, and what has to be on the wire and in the ear can be written down here:
// the seven taps, one value of three, the mark in the lowest bits, and back again.
#include "voice_even.hpp"
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <span>

namespace ac6 {
struct KnownVoice {
    static constexpr unsigned pilots=4;
    static float at(unsigned who,int i){
        return VoiceEven::kSpeech*std::sqrt(2.f)*float(std::sin(6.283185307179586*(250.+150.*who)*i/48000.));
    }
    static void speak(unsigned who,std::span<float> mono){for(size_t i=0;i<mono.size();++i) mono[i]=at(who,int(i));}
    // The 320 values of a packet.
    static std::array<int16_t,320> sent(unsigned who){
        std::array<int16_t,320> out;
        for(int i=0;i<320;++i){
            constexpr int weight[]={1,6,15,20,15,6,1};
            float v=0;
            for(int k=0;k<7;++k) v+=weight[k]*at(who,std::min(std::max(3*i+k-2,0),959));
            out[size_t(i)]=int16_t(std::lround(v/64.f*32767.f));
        }
        VoiceMark::put(out);
        return out;
    }
    // The 960 values that are heard of it, before any volume.
    static std::array<float,960> heard(unsigned who){
        const auto pcm=sent(who);
        std::array<float,960> out;
        for(int i=0;i<320;++i){
            const float a=pcm[size_t(i)]/32768.f,b=i?pcm[size_t(i-1)]/32768.f:a,c=i<319?pcm[size_t(i+1)]/32768.f:a;
            out[size_t(3*i)]=(2*a+b)/3;out[size_t(3*i+1)]=a;out[size_t(3*i+2)]=(2*a+c)/3;
        }
        return out;
    }
};
} // namespace ac6
