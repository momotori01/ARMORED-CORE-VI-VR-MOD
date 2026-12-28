#pragma once
#include "voice_radio.hpp"
#include "voice_lobby.hpp"
#include "cabin_damage.hpp"
#include "cabin_emergency.hpp"
#include <chrono>

namespace ac6 {
// Present-thread transitions shared with the CPU fixture. Discard the old shutdown and the previous hit burst. The
// switches of the cabin stay: the voice is the one of the lobby and goes on (voice_lobby.hpp).
inline void switchVoiceRoom(const std::optional<VoiceRoom>& prior,const std::optional<VoiceRoom>& next,
                            VoicePower& power,CabinDamage& damage){
    if(prior==next) return;
    // Somebody came or went on the same sortie.
    if(prior && next && next->voiceLease && next->continues(*prior)) return;
    power={};
    // On exit preserve a solo frame already staged for this eye pair.
    // CabinDamage::present resets cooperative effects on the domain change.
    if(next) damage.reset();
}

// When the AC has stopped, as the cabin shows it. 0: it does not show a shutdown.
inline XrTime stopOf(const EmergencyCamera& cabin){
    using Phase=EmergencyCamera::Phase;
    return cabin.phase==Phase::Blackout || cabin.phase==Phase::Camera?cabin.stopped:0;
}
// `stopped`, `waits`: VoicePower::step.
inline VoiceStatus cockpitVoice(const VoicePanel& panel,VoicePower& power,XrTime now,
                                std::optional<VoicePlace> place,bool allowed,bool down,
                                const CabinDamage::Output& damage,XrTime stopped=0,bool waits=false){
    power.step(now,down,stopped,waits);
    const auto effect=damage.event.radio;
    VoiceStatus out{0,panel.volume,panel.enabled && allowed && place.has_value(),
            effect.heavy,effect.staggered,power.stopped!=0,power.since(now),power.stopped};
    out.place=place.value_or(VoicePlace{});
    return out;
}

// What is wrong with the own AC, for both voices of the lobby: once per presented frame, by a clock of its own (steady,
// ns). The pairs of eyes come and go: with the headset off, in a film and in a stutter there is none, and an AC that is
// shot down then is off the air all the same. Where the cabin shows the shutdown, its lamps go by the cabin's clock and
// the voice takes that one; where the cabin comes to it later, the voice stays where it is.
class CabinVoice {
    VoiceStatus pair;             // of the last pair of eyes: cockpitVoice
    XrTime seen{};                // its shutdown, by the clock here. 0: that pair showed none
    XrTime stopped{};
    uint64_t which{};
    std::int64_t number{};
    bool joined{};
public:
    static constexpr XrTime together=500'000'000;      // the cabin is that much behind at most, where it sees the stop itself
    static XrTime clock(){return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();}
    void drawn(const VoiceStatus& s,XrTime now){pair=s;seen=s.down?now-s.since:0;}
    void rest(){pair.heavy=pair.staggered=false;}      // no pair of eyes: a hit is seen and heard, or neither
    // Another AC, the garage, a load, the page of a mission's end: nothing of the old one is left.
    void reset(){pair={};seen=stopped=0;which=0;joined=false;}
    // `fell`: the number of the own shutdown as long as the AC lies there, 0: it is up.
    void step(XrTime now,uint64_t fell){
        if(!fell || fell!=which){
            // Not the stop of the one before, which no pair has taken back.
            if(!fell || which) seen=0;
            stopped=0;joined=false;which=fell;
            if(!fell) return;
        }
        const bool begins=!stopped;
        if(begins){stopped=now;++number;}
        if(joined || !seen) return;
        joined=true;
        if(begins || seen<stopped+together) stopped=(std::min)(seen,now);
    }
    LobbyCabin lend(const VoicePanel& panel,const VoicePlace& place,XrTime now) const {
        return {panel.enabled,panel.mute,panel.volume,place,pair.heavy,pair.staggered,stopped!=0,gone(now),stopped?number:0};
    }
    // How long the AC has been down, 0: it is up.
    XrTime gone(XrTime now) const {return stopped && now>stopped?now-stopped:0;}
    // The same for a cabin that stops only now. 0: the voice will go by the cabin's clock (step).
    XrTime ahead(XrTime now) const {const auto t=gone(now);return t<together?0:t;}
};
} // namespace ac6
