#include "voice_device.hpp"
#include "voice_tally.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <new>
#include <windows.h>
#include <mmsystem.h>

namespace ac6 {
namespace {
constexpr unsigned frames=960;
WAVEFORMATEX pcm(WORD channels){
    WAVEFORMATEX f{};
    f.wFormatTag=WAVE_FORMAT_PCM;
    f.nChannels=channels;
    f.nSamplesPerSec=48000;
    f.wBitsPerSample=16;
    f.nBlockAlign=WORD(channels*2);
    f.nAvgBytesPerSec=f.nSamplesPerSec*f.nBlockAlign;
    return f;
}
template<unsigned channels>
struct Buffer {
    WAVEHDR header{};
    std::array<int16_t,frames*channels> samples{};
    Buffer(){fresh();}
    Buffer(const Buffer&)=delete;
    Buffer& operator=(const Buffer&)=delete;
    void fresh(){
        header={};
        header.lpData=reinterpret_cast<LPSTR>(samples.data());
        header.dwBufferLength=DWORD(samples.size()*sizeof(int16_t));
    }
    bool done() const volatile {return (header.dwFlags&WHDR_DONE)!=0;}
    bool queued() const volatile {return (header.dwFlags&WHDR_INQUEUE)!=0;}
};
}

struct VoiceDevice::State {
    HWAVEIN mic{};
    HWAVEOUT speaker{};
    std::array<Buffer<1>,4> input;
    std::array<Buffer<2>,VoiceQueue::kMost> output;
    VoiceQueue queue;
    size_t head{};
    bool stuck{};   // a driver still holds a header: its storage stays for good

    // For the log: what Windows said when it was not "yes".
    static bool well(MMRESULT said,VoiceTally::Trouble what){
        if(said!=MMSYSERR_NOERROR) voiceTally().trouble(what,int(said));
        return said==MMSYSERR_NOERROR;
    }
    bool start(const std::function<bool()>& active,bool capture){
        using Trouble=VoiceTally::Trouble;
        auto stereo=pcm(2),mono=pcm(1);
        // Query only after manual activation, without acquiring a handle.
        // The real opens can still fail e.g. on permission/device changes.
        if(!active() ||
           !well(waveOutOpen(nullptr,WAVE_MAPPER,&stereo,0,0,WAVE_FORMAT_QUERY),Trouble::Headphones) ||
           !active() ||
           (capture && !well(waveInOpen(nullptr,WAVE_MAPPER,&mono,0,0,WAVE_FORMAT_QUERY),Trouble::Microphone)) ||
           !active()) return false;
        if(!well(waveOutOpen(&speaker,WAVE_MAPPER,&stereo,0,0,CALLBACK_NULL),Trouble::Headphones)) return false;
        for(auto& b:output)
            if(!active() || !well(waveOutPrepareHeader(speaker,&b.header,sizeof(WAVEHDR)),Trouble::Headphones)) return false;
        if(!active()) return false;
        return !capture || listen(active);
    }
    bool listen(const std::function<bool()>& active){
        auto mono=pcm(1);
        head=0;
        constexpr auto deaf=VoiceTally::Trouble::Microphone;
        if(!well(waveInOpen(&mic,WAVE_MAPPER,&mono,0,0,CALLBACK_NULL),deaf)) return false;
        for(auto& b:input){
            if(!active() || !well(waveInPrepareHeader(mic,&b.header,sizeof(WAVEHDR)),deaf) ||
               !well(waveInAddBuffer(mic,&b.header,sizeof(WAVEHDR)),deaf)) return false;
        }
        return active() && well(waveInStart(mic),deaf) && active();
    }
    bool deafen(){
        if(mic){
            waveInReset(mic);
            for(auto& b:input)
                if(b.header.dwFlags&WHDR_PREPARED)
                    stuck|=waveInUnprepareHeader(mic,&b.header,sizeof(WAVEHDR))!=MMSYSERR_NOERROR;
            waveInClose(mic);
            mic=nullptr;
        }
        return !stuck;
    }
    bool stop(){
        // WinMM returns pending headers on reset. Do not release backing
        // storage while a failed driver could still be using it.
        deafen();
        if(speaker){
            waveOutReset(speaker);
            for(auto& b:output)
                if(b.header.dwFlags&WHDR_PREPARED)
                    stuck|=waveOutUnprepareHeader(speaker,&b.header,sizeof(WAVEHDR))!=MMSYSERR_NOERROR;
            waveOutClose(speaker);
        }
        return !stuck;
    }
};

VoiceDevice::~VoiceDevice(){close();}
bool VoiceDevice::open(){
    return openWhile([]{return true;});
}
bool VoiceDevice::openWhile(const std::function<bool()>& active,bool mic){
    if(!active || !active()){close();return false;}
    if(state) return true;
    state=new(std::nothrow) State{};
    if(state && state->start(active,mic)) return true;
    close();
    return false;
}
bool VoiceDevice::microphone(bool wanted){
    if(!state) return false;
    if(wanted==(state->mic!=nullptr)) return wanted;
    const bool any=!wanted || waveInGetNumDevs();
    if(!any) voiceTally().trouble(VoiceTally::Trouble::Microphone,MMSYSERR_NODRIVER);
    if(wanted && any && state->listen([]{return true;})) return true;
    // Closed on purpose, or it did not open. Fresh headers for the next time, unless a driver still holds the old ones.
    if(!state->deafen()){close();return false;}
    for(auto& b:state->input) b.fresh();
    return false;
}
bool VoiceDevice::clearPlayback(){
    return state && waveOutReset(state->speaker)==MMSYSERR_NOERROR;
}
void VoiceDevice::close(){
    if(state && state->stop()) delete state;
    state=nullptr;
}
bool VoiceDevice::read(std::span<float> mono){
    std::fill(mono.begin(),mono.end(),0.f);
    if(!state || !state->mic || mono.size()!=frames) return false;
    auto& ring=state->input;
    size_t ready=0;
    while(ready<ring.size() && ring[(state->head+ready)%ring.size()].done()) ++ready;
    if(!ready) return false;
    // Keep packet order during normal scheduling jitter. After a long
    // stall, skip stale capture instead of transmitting a delayed burst.
    size_t drain=ready>2?ready:1;
    bool valid=false;
    for(size_t i=0;i<drain;++i){
        auto& b=ring[state->head];
        if(i+1==drain && b.header.dwBytesRecorded==b.header.dwBufferLength){
            for(size_t n=0;n<frames;++n) mono[n]=float(b.samples[n])/32768.f;
            valid=true;
        }
        b.header.dwBytesRecorded=0;
        if(!State::well(waveInAddBuffer(state->mic,&b.header,sizeof(WAVEHDR)),VoiceTally::Trouble::Lost)){
            std::fill(mono.begin(),mono.end(),0.f);
            close();
            return false;
        }
        state->head=(state->head+1)%ring.size();
    }
    return valid;
}
bool VoiceDevice::write(std::span<const float> stereo){
    if(!state || stereo.size()!=frames*2) return false;
    unsigned waiting=0;
    for(const auto& b:state->output) waiting+=b.queued();
    const bool room=state->queue.takes(waiting);
    voiceTally().note([&](VoiceNumbers& n){n.ahead=std::max(n.ahead,state->queue.ahead());});
    for(auto& b:state->output){
        if(!room) break;
        if(b.queued()) continue;
        for(size_t i=0;i<stereo.size();++i){
            float v=std::isfinite(stereo[i])?std::clamp(stereo[i],-1.f,1.f):0.f;
            b.samples[i]=int16_t(std::lround(v*32767.f));
        }
        if(State::well(waveOutWrite(state->speaker,&b.header,sizeof(WAVEHDR)),VoiceTally::Trouble::Lost)) return true;
        close();
        return false;
    }
    return false;
}
}
