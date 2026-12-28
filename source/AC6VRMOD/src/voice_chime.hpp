#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>

namespace ac6 {
// Two short tones in the own headphones: up, the microphone opens in a moment; down, it has closed. Made here, never
// sent. One audio thread, blocks of stereo at 48 kHz.
class VoiceChime {
public:
    enum class Kind : uint8_t {None,Opens,Closed};
    static constexpr unsigned tone=48000*8/100,length=2*tone;
    void play(Kind k){kind=k;at=0;}
    bool playing() const {return kind!=Kind::None;}
    void add(std::span<float> stereo){
        if(!playing()) return;
        for(size_t i=0;i+1<stereo.size();i+=2,++at){
            if(at>=length){kind=Kind::None;return;}
            const bool second=at>=tone;
            const float hz=second==(kind==Kind::Opens)?880.f:587.f;
            const float t=float(at%tone)/48000,shape=std::sin(3.14159265f*float(at%tone)/tone);
            const float v=.11f*shape*shape*std::sin(6.2831853f*hz*t);
            stereo[i]=std::clamp(stereo[i]+v,-1.f,1.f);
            stereo[i+1]=std::clamp(stereo[i+1]+v,-1.f,1.f);
        }
    }
private:
    Kind kind{Kind::None};
    unsigned at{};
};
} // namespace ac6
