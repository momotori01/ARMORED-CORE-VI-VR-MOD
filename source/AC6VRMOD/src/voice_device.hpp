#pragma once
#include <functional>
#include <span>

namespace ac6 {
// How many blocks of 20 ms may wait at the headphones. Three are enough for most. A device that takes its sound in larger portions (one PC of
// the test on 12-26: every fifth block found no room, all evening) gets one more each time it refuses three within a second. Where the last two
// were never needed for ten seconds, one goes again: what waits there is heard later.
class VoiceQueue {
    unsigned allowed=kFirst,refused{},since{},least=kMost,watched{};
public:
    static constexpr unsigned kFirst=3,kMost=8,kSecond=50;
    unsigned ahead() const {return allowed;}
    // Once for each block. `waiting`: those the device still has.
    bool takes(unsigned waiting){
        least=waiting<least?waiting:least;
        if(++watched>=10*kSecond){
            if(least>=2 && allowed>kFirst) --allowed;
            watched=0;least=kMost;
        }
        if(++since>kSecond) since=refused=0;
        if(waiting<allowed) return true;
        if(++refused<3 || allowed==kMost) return false;
        ++allowed;
        since=refused=0;
        return true;
    }
};

// Owned and polled by one audio thread. Construction never opens a device.
class VoiceDevice {
public:
    VoiceDevice()=default;
    VoiceDevice(const VoiceDevice&)=delete;
    VoiceDevice& operator=(const VoiceDevice&)=delete;
    ~VoiceDevice();
    bool open();
    // Called synchronously on the audio worker. Never retain the callback.
    // Without `mic` only the headphones are opened: Windows shows no use of the microphone.
    bool openWhile(const std::function<bool()>& active,bool mic=true);
    // Opens or closes the microphone alone, the headphones go on. Returns whether it is open now.
    bool microphone(bool wanted);
    bool clearPlayback();
    // A temporary lack of completed buffers is different from device loss.
    bool available() const noexcept {return state!=nullptr;}
    void close();
    // Exactly one 20 ms block at 48 kHz. No wait for the next microphone
    // block or for a free playback buffer. A failed read yields silence.
    bool read(std::span<float> mono);
    bool write(std::span<const float> stereo);
    // How many blocks of the microphone the last read took: after a stall more than the one it gives.
    unsigned taken() const noexcept {return blocks;}
    // All that this PC plays where the voices go, as Windows mixes it: left and right, what has come since the last call. For VoiceClean
    // alone, which takes it off the microphone: it is kept for a second in memory, never written down and never sent. Only while the
    // microphone is open. The values that were written; plays(): whether Windows gives it at all.
    size_t rendered(std::span<float> stereo);
    bool plays() const noexcept;
private:
    struct State;
    State* state{};
    unsigned blocks{};
};
}
