#pragma once
// What the voice of a lobby did, in numbers, for the log. The lines of two PCs from the same time say where a voice is lost:
// at the microphone (raw), on the way out (sent, refused), on the way in (came), in the playing (played, gaps) or in the
// volumes (heard, plays). It changes nothing. Nothing of what was said is in it, and no name of a device: there can be the
// name of a person in one.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <optional>
#include <span>
#include <utility>

namespace ac6 {
// A block is 20 ms: 500 in ten seconds. Loudness is the highest sample, 1 = full scale.
struct VoiceNumbers {
    struct Friend {
        std::uint64_t id{};
        unsigned sent{},refused{},off{};    // to this friend: taken by Steam, not taken, kept back since the radio there is off
        int result{};                       // Steam's answer to the last one it did not take (EResult)
        unsigned came{},other{};            // from this friend; and what is of another lobby or version, or of another size
        unsigned played{},gaps{},late{};    // heard; was due and not there; came too late or twice
        float raw{},heard{},gain{1};        // as it came, after the volume of the list, and that volume
        float level{},lift{1};              // how loud the speech comes in, and what it is multiplied by before that volume (VoiceEven)
    };
    std::array<Friend,3> friends{};
    unsigned ticks{},slow{};                // of the audio thread, and how many began more than a block too late
    float longest{};                        // the latest of them, ms
    unsigned mic{},none{};                  // blocks from the open microphone, and times it had none ready
    float raw{},out{};                      // the microphone before and after the own volume and what a hit does to it
    float level{},lift{1};                  // how loud the own speech is, and what it is multiplied by before the own volume (VoiceEven)
    unsigned back{},delay{};                // blocks left out because they were the friends' own voices, and the way of those: ms, strength (VoiceEcho)
    float path{};
    int source{};                           // what is taken off the microphone (VoiceClean): 0 nothing, 1 the voices alone, 2 all that the PC plays
    unsigned echoes{};                      // blocks in which it was heard and nobody spoke
    double echo{},rest{};                   // how much it was in them, and how much is left (power)
    float cleaned() const {return echo>0?float(10*std::log10(echo/(std::max)(rest,echo*1e-9))):0;}
    unsigned full{};                        // the headphones took no more
    unsigned ahead{};                       // blocks that may wait there (VoiceQueue)
    float volume{},lever{1},game{1},all{};  // VOL, MASTER, the game's settings, and what went to the headphones in the end
    bool mute{};
};
class VoiceTally {
public:
    // Why there is no voice, or no microphone. With a code: see note() of each.
    enum class Trouble : unsigned char {
        None,
        Steam,          // a function of Steam is not there: which one, counted from 1 (voice_steam.cpp)
        SignedOff,      // 1 no user, 2 not connected to Steam, 3 somebody else
        Backlog,        // what had been waiting on the line had no end
        Headphones,     // Windows does not open them: MMRESULT
        Microphone,     // the same; 6: there is none, 0: it is open and gives nothing
        Lost,           // a device that was open is gone: MMRESULT
        Unsent,         // Steam took nothing for half a second: EResult of the last one
        Unplayed        // the headphones took nothing for half a second
    };
    struct Fault { Trouble what{}; int code{}; unsigned times{}; };
    static constexpr std::uint64_t every=10000,again=30000;     // ms: between two lines, and between two of the same trouble
    static const char* name(Trouble t){
        static constexpr const char* names[]{"none","a function of Steam is missing","Steam is signed off","the line is not empty","the headphones do not open",
            "the microphone does not open","a device is gone","Steam takes nothing","the headphones take nothing"};
        return names[unsigned(t)];
    }
    static float loudest(std::span<const float> of){
        float most=0;
        for(const float v:of) if(std::isfinite(v)) most=(std::max)(most,std::abs(v));
        return most;
    }
    // From the audio thread. The lock is held for a few additions, and by the picture once in ten seconds.
    template<class F> void note(F f){std::scoped_lock hold(lock);f(now);}
    template<class F> void friendly(std::uint64_t id,F f){
        std::scoped_lock hold(lock);
        if(id) for(auto& one:now.friends) if(!one.id || one.id==id){one.id=id;f(one);return;}
    }
    void refused(int result){std::scoped_lock hold(lock);last=result;}
    int refused(){std::scoped_lock hold(lock);return last;}
    void trouble(Trouble what,int code=0){
        std::scoped_lock hold(lock);
        if(is.what!=what || is.code!=code) is={what,code,0};
        ++is.times;
    }
    // From the picture's thread, once per frame: what is to be written down now.
    std::optional<VoiceNumbers> tell(std::uint64_t ms){
        std::scoped_lock hold(lock);
        if(!now.ticks){begun=0;return {};}
        if(!begun) begun=ms;
        if(ms-begun<every) return {};
        begun=ms;
        return std::exchange(now,{});
    }
    std::optional<Fault> fault(std::uint64_t ms){
        std::scoped_lock hold(lock);
        if(!is.times || (is.what==told.what && is.code==told.code && ms-said<again)) return {};
        said=ms;
        told=is;
        is.times=0;
        return told;
    }
private:
    std::mutex lock;
    VoiceNumbers now{};
    std::uint64_t begun{},said{};
    Fault is{},told{};
    int last{};
};
inline VoiceTally& voiceTally(){static VoiceTally tally;return tally;}
} // namespace ac6
