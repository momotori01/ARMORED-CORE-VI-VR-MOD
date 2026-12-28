#pragma once
// Where the radio is heard from (BACKLOG 212): the two speakers of the panel, beside SYSTEM and MUTE and beside the levers at the right.
// They stay where they are when the head turns: what comes out of each reaches both ears, later and duller at the ear that is turned away
// from it, as around a ball of the size of a head (the ear is told from the angle between it and the speaker alone).
//   VoicePlace     where they are from the head, told once per picture. Off: a voice in the middle of the head, as in the garage
//   VoiceSpeakers  one sound out of both of them, on the audio thread
// Straight ahead a voice is no quieter than it was out of the middle: kFull, held by tests/voice.cpp.
#include "stereo.hpp"
#include "voice_panel.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <optional>
#include <span>

namespace ac6 {
struct VoicePlace {
    struct One {float side{},away{1};};     // -1 beside the left ear, 1 beside the right one; metres
    std::array<One,2> from{};               // the left speaker and the right one
    bool on{};
    static constexpr float neck=.08f;       // the ears are that much behind the eyes
    // `eyes`: between them, in the cabin.
    static std::optional<VoicePlace> of(Vec eyes,Vec right,Vec ahead){
        const float r=dot(right,right),a=dot(ahead,ahead);
        if(!(r>1e-6f) || !(a>1e-6f) || !std::isfinite(r+a)) return {};
        const Vec head=minus(eyes,scale(ahead,neck/std::sqrt(a)));
        VoicePlace out;
        for(size_t i=0;i<out.from.size();++i){
            Vec at=VoicePanel::speaker;
            if(i) at.x=-at.x;
            const Vec d=minus(at,head);
            const float away=std::sqrt(dot(d,d));
            if(!(away>.001f) || !std::isfinite(away)) return {};
            out.from[i]={std::clamp(dot(d,right)/(away*std::sqrt(r)),-1.f,1.f),away};
        }
        out.on=true;
        return out;
    }
    static std::optional<VoicePlace> of(const Pair& pair){
        const auto& l=pair.eye[0].cabin;
        const auto& r=pair.eye[1].cabin;
        if(!pair.time || !l.usable() || !r.usable()) return {};
        return of(plus(eyePoint,scale(plus(l.position,r.position),.5f)),plus(l.right,r.right),plus(l.forward,r.forward));
    }
    // The pilot in the seat, looking ahead.
    static VoicePlace seated(){return *of(eyePoint,{1,0,0},{0,0,1});}
};

class VoiceSpeakers {
    static constexpr float kRate=48000,kSound=343,kHead=.0875f;     // metres in a second; half of a head
    // Two speakers with the same sound put each other out at an ear: straight ahead a voice lost up to 8 dB between 1 and 3 kHz, where the
    // consonants are. So only the deep part, below 600 Hz, arrives from both as it does in a room, each with its way; that is what the ears
    // tell the side by. Of the rest only how strong it is counts, both speakers together, and it comes with the nearer one.
    static constexpr float kDeep=.0756f;        // one pole at 600 Hz
    static constexpr float kHigh=1.5f;          // so that both parts are about as loud, straight ahead
    static constexpr float kHome=1.02f;         // metres from the head in the seat to each speaker
    static constexpr float kNear=1.6f,kAway=.6f;                    // no louder and no quieter than that, wherever the head is
    static constexpr float kTurn=.35f;          // the ear at its side hears all of it louder, more than a ball would make it: 6 dB at the most
    static constexpr float kFull=1.11f;
    static constexpr float kMost=2.2f;          // metres: the longest way that is counted
    static constexpr size_t kLine=512;
    struct Way {float late{},loud{};};          // samples
    struct Ear {std::array<Way,2> deep{};Way high{};};
    using Ears=std::array<Ear,2>;
    std::array<float,kLine> low{},rest{};
    Ears was{};
    float soft{},part{};
    size_t at{};
    bool begun{},placed{};
    static Ears ears(const VoicePlace& p){
        constexpr float pi=std::numbers::pi_v<float>;
        Ears out;
        for(size_t e=0;e<2;++e){
            float power=0,when=0;
            for(size_t s=0;s<2;++s){
                const auto& one=p.from[s];
                const float away=std::isfinite(one.away)?std::clamp(one.away,.05f,kMost):kHome;
                const float side=std::isfinite(one.side)?std::clamp(one.side,-1.f,1.f):0.f;
                const float angle=std::acos(e?side:-side);          // between the ear and the speaker, 0: it is beside it
                const float round=angle<pi/2?-std::cos(angle):angle-pi/2;
                const float bright=1.05f+.95f*std::cos((std::min)(angle*1.2f,pi));       // what the head leaves of the high part
                const float loud=.5f*kFull*std::clamp(kHome/away,kAway,kNear)*(1+kTurn*std::cos(angle));
                const float late=(away+kHead*(1+round))*(kRate/kSound),high=loud*bright*loud*bright;
                out[e].deep[s]={late,loud};
                power+=high;
                when+=high*late;
            }
            out[e].high={when/power,kHigh*std::sqrt(power)};
        }
        return out;
    }
    static Way between(const Way& a,const Way& b,float t){return {std::lerp(a.late,b.late,t),std::lerp(a.loud,b.loud,t)};}
    float heard(const std::array<float,kLine>& line,const Way& w) const {
        const size_t whole=size_t(w.late);
        return w.loud*std::lerp(line[(at-whole)%kLine],line[(at-whole-1)%kLine],w.late-float(whole));
    }
public:
    // `stereo`: the same at the left and at the right. Out of the speakers it is as loud, without a jump whatever the head does.
    void apply(std::span<float> stereo,const VoicePlace& p){
        const size_t n=stereo.size()/2;
        if(!n) return;
        const Ears to=p.on?ears(p):was;
        if(!begun) part=p.on;               // the first block ever comes at once from where it is to come
        if(p.on && !placed) was=to;
        begun=true;placed|=p.on;
        const float goal=p.on?1.f:0.f,from=part;
        for(size_t i=0;i<n;++i){
            const float x=stereo[2*i],t=float(i+1)/float(n);
            soft+=kDeep*(x-soft);
            low[at%kLine]=soft;rest[at%kLine]=x-soft;
            if(from>0 || goal>0) for(size_t e=0;e<2;++e){
                float y=heard(rest,between(was[e].high,to[e].high,t));
                for(size_t s=0;s<2;++s) y+=heard(low,between(was[e].deep[s],to[e].deep[s],t));
                stereo[2*i+e]=std::lerp(stereo[2*i+e],y,std::lerp(from,goal,t));
            }
            ++at;
        }
        if(std::abs(soft)<1e-20f) soft=0;
        was=to;
        part=goal;
    }
};
} // namespace ac6
