#pragma once
#include "voice_device.hpp"
#include "voice_steam.hpp"
#include "voice_link.hpp"
#include <atomic>
#include <chrono>
#include <cmath>
#include <deque>
#include <vector>

namespace ac6 {
// Both ends of the radio, for a check on one PC (AC6VR_COOP_PARTNER=2): what is sent comes back from the second pilot a
// moment later, and Steam is not touched. `Quiet` does not touch the microphone and the speakers either: a made-up
// voice goes in, and what would be heard is only measured. Off, the real ones (the default).
struct VoiceLoop {
    enum class Mode : int { Off, Echo, Quiet };
    static inline std::atomic<Mode> mode{Mode::Off};           // before the first switch of the radio
    static constexpr std::chrono::milliseconds later{100};
    static inline std::atomic<unsigned> opened{},sent{},heard{};  // heard: blocks that were not silent
    static inline std::atomic<float> loudest{};
};
class VoiceMouth {
    VoiceDevice real;
    bool open_{},mic_{};
    unsigned block{};
    const bool quiet=VoiceLoop::mode.load()==VoiceLoop::Mode::Quiet;
public:
    bool openWhile(const std::function<bool()>& active,bool mic=true){
        VoiceLoop::opened+=mic;
        return quiet?(mic_=mic,open_=active && active()):real.openWhile(active,mic);
    }
    bool microphone(bool wanted){
        if(!quiet) return real.microphone(wanted);
        VoiceLoop::opened+=wanted && !mic_;
        return mic_=wanted;
    }
    bool open(){return openWhile([]{return true;});}
    bool available() const noexcept {return quiet?open_:real.available();}
    bool clearPlayback(){return quiet?open_:real.clearPlayback();}
    void close(){open_=mic_=false;real.close();}
    // Syllables of a buzzing tone, four in a second.
    bool read(std::span<float> mono){
        if(!quiet) return real.read(mono);
        for(size_t i=0;i<mono.size();++i){
            const double t=double(block*mono.size()+i)/48000;
            const double buzz=std::sin(6.2831853*140*t)+.6*std::sin(6.2831853*280*t)+.5*std::sin(6.2831853*700*t);
            mono[i]=float(.12*buzz*std::max(0.,std::sin(6.2831853*4*t)));
        }
        ++block;
        if(!mic_) std::fill(mono.begin(),mono.end(),0.f);
        return open_ && mic_;
    }
    unsigned taken() const noexcept {return quiet?1:real.taken();}
    size_t rendered(std::span<float> stereo){return quiet?0:real.rendered(stereo);}
    bool plays() const noexcept {return !quiet && real.plays();}
    bool write(std::span<const float> stereo){
        float most=0;
        for(const float v:stereo) most=std::max(most,std::abs(v));
        if(most>.005f) ++VoiceLoop::heard;
        VoiceLoop::loudest=most;
        return quiet?open_:real.write(stereo);
    }
};
class VoiceLine {
    using Clock=std::chrono::steady_clock;
    struct Kept {Clock::time_point due;std::uint64_t from;std::vector<std::uint8_t> bytes;};
    VoiceSteam steam;
    std::deque<Kept> way;
    bool open_{};
    const bool loop=VoiceLoop::mode.load()!=VoiceLoop::Mode::Off;
public:
    bool open(std::uint64_t local,std::span<const std::uint64_t> peers){
        return loop?(open_=local && !peers.empty()):steam.open(local,peers);
    }
    bool connected() const {return loop?open_:steam.connected();}
    void close(){open_=false;way.clear();if(!loop) steam.close();}
    bool send(std::uint64_t target,std::span<const std::uint8_t> bytes){
        ++VoiceLoop::sent;
        if(!loop) return steam.send(target,bytes);
        if(way.size()<64) way.push_back({Clock::now()+VoiceLoop::later,target,{bytes.begin(),bytes.end()}});
        return open_;
    }
    std::size_t receive(std::uint64_t& source,std::span<std::uint8_t> bytes){
        if(!loop) return steam.receive(source,bytes);
        source=0;
        if(way.empty() || way.front().due>Clock::now() || way.front().bytes.size()>bytes.size()) return 0;
        source=way.front().from;
        const auto n=way.front().bytes.size();
        std::copy(way.front().bytes.begin(),way.front().bytes.end(),bytes.begin());
        way.pop_front();
        return n;
    }
};
} // namespace ac6
