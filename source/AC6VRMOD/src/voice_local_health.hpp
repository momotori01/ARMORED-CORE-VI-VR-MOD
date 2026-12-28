#pragma once
#include "voice_damage.hpp"
#include <optional>

namespace ac6 {
// Simulation thread only. Obtain the expected binding from the current voice
// room and local actor independently of the simulation record. No HUD input,
// QPC-to-XR conversion, network decoding or implicit "ACS normal" default.
class VoiceLocalHealth {
public:
    using Id=std::uint64_t;
    using Time=std::int64_t;
    struct Binding {
        Id lease{},owner{},actor{};
        bool operator==(const Binding&) const=default;
    };
    struct Stamp {
        Id frame{};
        Time qpc{},xrNs{};
        bool operator==(const Stamp&) const=default;
    };
    enum class Posture { Unknown, Stable, Staggered };
    struct Reading {
        Binding binding;
        Stamp stamp;
        int ap{},maxAp{};
        Posture posture{};
    };
    struct Decision {
        bool advance{}; // false for old or repeated callbacks
        std::optional<VoiceDamage::Sample> sample;
    };
    // One tracker per local voice exchange. A missing observation at a new
    // frame explicitly clears prior health. A duplicate cannot rewrite it.
    Decision observe(Binding expected,Stamp current,Time now,
                     const std::optional<Reading>& value) noexcept {
        if(!expected.lease || expected.lease<lease || now<=0) return {};
        if(lease!=expected.lease){
            lease=expected.lease;
            last={};
            latest=0;
        }
        if(now<latest || (current.frame && current.frame<=last.frame)) return {};
        latest=now;
        if(!current.frame) return {true,{}};
        last.frame=current.frame;
        if(current.qpc<=last.qpc || current.xrNs<=last.xrNs || current.xrNs>now)
            return {true,{}};
        last=current;
        if(!expected.owner || !expected.actor || !value || value->binding!=expected ||
           value->stamp!=current || now-current.xrNs>=VoiceDamage::Config{}.freshnessNs ||
           value->ap<=0 || value->ap>value->maxAp ||
           (value->posture!=Posture::Stable && value->posture!=Posture::Staggered))
            return {true,{}};
        return {true,VoiceDamage::Sample{current.xrNs,expected.actor,value->ap,value->maxAp,
                                         value->posture==Posture::Staggered}};
    }
private:
    Id lease{};
    Stamp last{};
    Time latest{};
};
} // namespace ac6
